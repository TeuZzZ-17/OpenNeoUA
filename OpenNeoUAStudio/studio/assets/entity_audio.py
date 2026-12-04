"""Shared entity state sound resolution and playback for Studio editors.

Reuses ``FxSoundPlayer`` and ``sound_specs`` from Entity Designer so every
editor with an Entity List and Play control (Model Editor, Snapshot Studio,
Entity Designer) plays the unit's state sound identically to the engine.
"""

from __future__ import annotations

from dataclasses import dataclass
import math
from pathlib import Path
import random

from entity_designer.destruction_fx import (
    LOOPING_VEHICLE_SOUNDS,
    SoundEvent,
    SoundSpec,
    VEHICLE_SOUND_EVENTS,
    WEAPON_SOUND_EVENTS,
    parse_effect_settings,
    sound_specs,
)
from entity_designer.fx_audio import FxSoundPlayer, MAX_VOLUME
from entity_designer.script_model import _data_root_for_path
from studio.exchange.portable import find_existing_path


def normalize_entity_kind(kind: str) -> str:
    """Normalize ``new_vehicle`` / ``modify_weapon`` / ``vehicle`` to a base kind."""

    value = str(kind or "").strip().casefold()
    for prefix in ("new_", "modify_"):
        if value.startswith(prefix):
            return value[len(prefix):]
    return value


def automatic_genesis_pitch(energy: float) -> int:
    """Match ``yw_GetAutomaticGenesisPitch`` for ``snd_genesis_pitch = auto``."""

    points = ((9500.0, -100.0), (18000.0, -800.0), (28000.0, -2000.0))
    low, high = (points[0], points[1]) if energy <= points[1][0] else (points[1], points[2])
    t = (energy - low[0]) / (high[0] - low[0])
    return int(round(low[1] + t * (high[1] - low[1])))


def state_sound_event(
        kind: str, state: str, values: dict[str, str]) -> tuple[str, bool] | None:
    """Return ``(snd_event, loops)`` for ``(kind, state)`` when a sample is set."""

    base_kind = normalize_entity_kind(kind)
    state_key = str(state or "").strip().casefold()
    if not state_key:
        return None

    event: str | None = None
    loops = False
    if base_kind == "building":
        if state_key in ("intact", "normal"):
            event, loops = "normal", True
        elif state_key == "genesis":
            event, loops = "genesis", True
    elif base_kind == "weapon":
        if state_key == "normal":
            event, loops = "normal", True
        elif state_key in ("dead", "megadeth"):
            event, loops = "hit", False
        elif state_key == "fire":
            event = "fire" if _has_sample(values, "fire") else "launch"
            loops = False
        elif state_key in WEAPON_SOUND_EVENTS:
            event, loops = state_key, False
    elif base_kind in ("vehicle", "bruch"):
        if state_key in ("dead", "megadeth"):
            event, loops = "explode", False
        elif state_key in VEHICLE_SOUND_EVENTS:
            event, loops = state_key, state_key in LOOPING_VEHICLE_SOUNDS

    if event is None or not _has_sample(values, event):
        return None
    return event, loops


def _has_sample(values: dict[str, str], event: str) -> bool:
    sample = str(values.get(f"snd_{event}_sample", "")).strip().strip('"')
    return bool(sample) and sample != "0"


def resolve_entity_sound_path(
        sample: str, *source_paths: str | Path | None) -> Path | None:
    """Resolve a ``snd_*_sample`` path across Windows and Linux Data folders."""

    raw = str(sample or "").strip().strip('"').replace("\\", "/")
    if not raw or raw == "0":
        return None
    relative = raw[5:] if raw.casefold().startswith("data/") else raw

    roots: list[Path] = []
    from map_editor import bootstrap

    install = bootstrap.installation()
    if install is not None:
        roots.append(Path(install.data))
    for source in source_paths:
        root = _data_root_for_path(source)
        if root is not None and root not in roots:
            roots.append(root)

    for folder in roots:
        if not folder.is_dir():
            continue
        found = find_existing_path(folder, relative)
        if found is not None and found.is_file():
            return found
    return None


def read_master_audio_volume(*source_paths: str | Path | None) -> int:
    """Read ``audio.volume`` (0..127) from ``OpenNeoUA.ini`` if present."""

    from map_editor import bootstrap

    candidates: list[Path] = []
    install = bootstrap.installation()
    if install is not None:
        found = bootstrap.find_ci(Path(install.data), "OpenNeoUA.ini")
        if found is not None:
            candidates.append(found)
    for source in source_paths:
        root = _data_root_for_path(source)
        if root is not None:
            found = bootstrap.find_ci(root, "OpenNeoUA.ini")
            if found is not None:
                candidates.append(found)

    for ini in candidates:
        try:
            text = ini.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        return parse_effect_settings(text).volume
    return MAX_VOLUME


@dataclass(frozen=True)
class EntitySoundTarget:
    """Resolved state sound ready to be played while Play is active."""

    key: tuple
    event_name: str
    spec: SoundSpec
    loops: bool
    source_paths: tuple[str, ...] = ()
    auto_pitch: int | None = None

    def make_event(self, rng: random.Random | None = None) -> SoundEvent:
        if self.auto_pitch is not None:
            pitch = self.auto_pitch
        else:
            low, high = self.spec.pitch
            if low > high:
                low, high = high, low
            pitch = low if low == high else (rng or random).randint(low, high)
        return SoundEvent(
            start=0.0,
            end=math.inf if self.loops else None,
            spec=self.spec,
            event=self.event_name,
            pitch=pitch,
        )


def entity_sound_target(
        kind: str,
        object_id: int | None,
        state: str,
        values: dict[str, str],
        *,
        source_paths: tuple[str | Path | None, ...] = (),
) -> EntitySoundTarget | None:
    """Build the playable state sound for an entity + state, or None."""

    if not values:
        return None
    normalized = {str(k).casefold(): str(v).strip().strip('"') for k, v in values.items()}
    mapped = state_sound_event(kind, state, normalized)
    if mapped is None:
        return None
    event_name, loops = mapped
    spec = sound_specs(normalized, (event_name,)).get(event_name)
    if spec is None or not spec.sample or spec.sample.strip() == "0":
        return None

    clean_sources = tuple(
        str(Path(path)) for path in source_paths if path is not None and str(path)
    )
    if resolve_entity_sound_path(spec.sample, *clean_sources) is None:
        return None

    auto_pitch = None
    if (event_name == "genesis"
            and normalized.get("snd_genesis_pitch", "").strip().casefold() == "auto"):
        try:
            energy = float(normalized.get("energy", "0") or "0")
        except ValueError:
            energy = 0.0
        auto_pitch = automatic_genesis_pitch(energy) if energy > 0 else 0

    key = (
        normalize_entity_kind(kind),
        object_id,
        str(state or "").strip().casefold(),
        event_name,
        spec.sample,
        spec.volume,
        spec.pitch,
        spec.fade,
        auto_pitch,
    )
    return EntitySoundTarget(
        key=key,
        event_name=event_name,
        spec=spec,
        loops=loops,
        source_paths=clean_sources,
        auto_pitch=auto_pitch,
    )


class EntityStateSoundController:
    """Synchronizes state sound playback with the editor's Play/Pause state."""

    def __init__(self, voice_factory=None) -> None:
        self.player = FxSoundPlayer(
            resolver=self._resolve_sample,
            voice_factory=voice_factory,
        )
        self._source_paths: tuple[str, ...] = ()
        self._playing = False
        self._active_key: tuple | None = None
        self._active_target: EntitySoundTarget | None = None

    def _resolve_sample(self, name: str) -> Path | None:
        return resolve_entity_sound_path(name, *self._source_paths)

    def sync(self, playing: bool, target: EntitySoundTarget | None) -> None:
        """Start, switch or stop state sound to match ``(playing, target)``."""

        if not playing or target is None:
            self.stop()
            return
        if self._playing and self._active_key == target.key:
            return
        self.stop()
        self._start(target)

    def _start(self, target: EntitySoundTarget) -> None:
        self._source_paths = target.source_paths
        self.player.master_volume = read_master_audio_volume(*target.source_paths)
        event = target.make_event()
        # Looping state previews do not run a 60 Hz FX clock, so advance past
        # fade_in to avoid starting at gain == 0.0.
        now = float(event.spec.fade[0]) if event.loops and event.spec.fade[0] > 0 else 0.0
        self.player.step([event], -1.0, now)
        self._playing = True
        self._active_key = target.key
        self._active_target = target

    def set_speed(self, speed: float) -> None:
        """Update playback speed and restart an active looping state sound."""

        previous_speed = self.player.speed
        self.player.set_speed(speed)
        if (abs(self.player.speed - previous_speed) > 1e-9
                and self._playing and self._active_target is not None
                and self._active_target.loops):
            self._start(self._active_target)

    def set_audio(self, gain: float, muted: bool) -> None:
        """Update UI volume gain (0..1) and mute state, resuming loops on unmute."""

        was_muted = self.player.muted
        self.player.set_user_gain(gain)
        self.player.set_muted(muted)
        if (was_muted and not muted and self._playing
                and self._active_target is not None and self._active_target.loops
                and not self.player._active):
            self._start(self._active_target)

    def stop(self) -> None:
        self.player.stop_all()
        self._playing = False
        self._active_key = None
        self._active_target = None

    def close(self) -> None:
        self.stop()
        self.player.close()
