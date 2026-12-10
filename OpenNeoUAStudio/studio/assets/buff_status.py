"""Reusable Buff profiles and the status visuals of one Vehicle.

A Vehicle is born with the Buffs named by ``buff_id``. Studio shows their
Status Icons and the Buff glow in the 3D preview, like the game HUD. This
module is plain data: no Qt import, so browsers and viewports can share it.
"""

from __future__ import annotations

from dataclasses import dataclass
import math
from pathlib import Path
import re

from map_editor.core.script_catalog import script_texts

_HEADER = re.compile(r"new_buff\s+(\d+)\b", re.I)
_COMMENT = re.compile(r";|//|#")
_MAX_LINKS = 16
_MAX_GLOW_PULSE_SECONDS = 60.0
_NEUTRAL_GLOW = (255, 255, 255, 255)


@dataclass(frozen=True)
class BuffProfile:
    """One ``new_buff`` profile, as the engine resolves it."""

    profile_id: int
    name: str = ""
    icon: str = ""
    stacks: int = 0
    invisible: bool = False
    invulnerable: bool = False
    glow_intensity: float = 0.0
    glow_tint: tuple[int, int, int, int] = _NEUTRAL_GLOW
    glow_pulse_seconds: float = 0.0


@dataclass(frozen=True)
class BuffIcon:
    """One Status Icon of a Vehicle, with the stack badge of the game HUD."""

    path: Path
    badge: int = 0
    name: str = ""


@dataclass(frozen=True)
class BuffGlow:
    """The full-model glow of the first working Buff that defines one."""

    intensity: float
    tint: tuple[int, int, int, int] = _NEUTRAL_GLOW
    pulse_seconds: float = 0.0


def _value_bool(text: str | None) -> bool:
    value = (text or "").strip().casefold()
    if not value or value in {"0", "no", "false", "off"}:
        return False
    if value in {"1", "yes", "true", "on"}:
        return True
    try:
        return float(value) != 0.0
    except ValueError:
        return False


def _value_float(text: str | None) -> float:
    try:
        value = float(text or "")
    except (TypeError, ValueError, OverflowError):
        return 0.0
    return value if math.isfinite(value) else 0.0


def _value_int(text: str | None) -> int:
    try:
        return int((text or "").strip(), 0)
    except (TypeError, ValueError, OverflowError):
        return 0


def _glow_tint(text: str | None) -> tuple[int, int, int, int]:
    parts = [part for part in (text or "").split("|") if part.strip()]
    if len(parts) not in (3, 4):
        return _NEUTRAL_GLOW
    values = []
    for part in parts:
        try:
            value = int(part.strip(), 10)
        except ValueError:
            return _NEUTRAL_GLOW
        values.append(max(0, min(255, value)))
    while len(values) < 4:
        values.append(255)
    return tuple(values)


def _block_values(text: str, start: int, end: int) -> dict[str, str]:
    """Top-level key/value pairs of one ``new_buff`` block."""

    lines = text.splitlines()
    depth = 1
    values: dict[str, str] = {}
    for line in lines[start + 1:end]:
        code = _COMMENT.split(line, maxsplit=1)[0].strip()
        if not code:
            continue
        token = code.split(None, 1)[0].casefold()
        if token == "begin" or token.startswith("begin_"):
            depth += 1
            continue
        if token == "end":
            depth -= 1
            continue
        if depth != 1 or "=" not in code:
            continue
        name, value = code.split("=", 1)
        values[name.strip().casefold()] = value.strip().strip('"')
    return values


def _profile(profile_id: int, values: dict[str, str]) -> BuffProfile:
    stacks = _value_int(values.get("stacks"))
    intensity = max(0.0, min(_value_float(values.get("glow_intensity")), 1.0))
    pulse = _value_float(values.get("glow_pulse_seconds"))
    pulse = min(pulse, _MAX_GLOW_PULSE_SECONDS) if pulse > 0.0 else 0.0
    return BuffProfile(
        profile_id=profile_id,
        name=values.get("name", "").strip(),
        icon=values.get("icon", "").strip(),
        stacks=min(stacks, 99) if stacks > 0 else 0,
        invisible=_value_bool(values.get("invisible")),
        invulnerable=_value_bool(values.get("invulnerable")),
        glow_intensity=intensity,
        glow_tint=_glow_tint(values.get("glow_tint")),
        glow_pulse_seconds=pulse,
    )


def parse_buff_profiles(installation) -> dict[int, BuffProfile]:
    """Every ``new_buff N ... end`` profile of the installed scripts.

    Scripts are read in the same manifest/include order as the engine; a
    definition read again replaces the previous profile with the same ID.
    """

    if installation is None:
        return {}
    scripts = installation.folder("scripts")
    profiles: dict[int, BuffProfile] = {}
    try:
        chunks = list(script_texts(scripts))
    except (OSError, ValueError):
        return profiles
    for text in chunks:
        lines = text.splitlines()
        index = 0
        while index < len(lines):
            code = _COMMENT.split(lines[index], maxsplit=1)[0].strip()
            match = _HEADER.fullmatch(code)
            if match is None:
                index += 1
                continue
            depth, cursor = 1, index + 1
            while cursor < len(lines) and depth:
                token = _COMMENT.split(lines[cursor], maxsplit=1)[0].strip()
                word = token.split(None, 1)[0].casefold() if token else ""
                if word == "begin" or word.startswith("begin_"):
                    depth += 1
                elif word == "end":
                    depth -= 1
                cursor += 1
            end = cursor - 1 if depth == 0 else len(lines)
            profile_id = int(match[1])
            profiles[profile_id] = _profile(profile_id, _block_values(text, index, end))
            index = cursor
    return profiles


def linked_buff_ids(values: dict[str, str]) -> tuple[int, ...]:
    """The Buff IDs authored by ``buff_id``, in order and without repeats."""

    lookup = {str(key).casefold(): value for key, value in values.items()}
    raw = str(lookup.get("buff_id") or "")
    result: list[int] = []
    for part in raw.split("|"):
        try:
            number = int(part.strip(), 0)
        except ValueError:
            continue
        if number <= 0 or number in result:
            continue
        result.append(number)
        if len(result) >= _MAX_LINKS:
            break
    return tuple(result)


def is_buff_active(profile: BuffProfile) -> bool:
    """Whether a Buff born with the unit shows its icon and glow.

    Mirrors the engine: a Buff that provides something shows while that
    property works (born Deflect starts with its charges, invisibility is
    unrevealed, invulnerability is on); a Buff with only a look is always on.
    """

    if profile.stacks > 0 or profile.invisible or profile.invulnerable:
        return profile.stacks > 0 or profile.invisible or profile.invulnerable
    return bool(profile.name or profile.icon or profile.glow_intensity > 0.0)


def _resolve_icon(icon: str, source: Path | None, installation) -> Path | None:
    if not icon or icon.strip().casefold() == "0":
        return None
    try:
        from entity_designer.script_model import _resolve_data_asset_path
        return _resolve_data_asset_path(icon, source, installation.data)
    except (ImportError, OSError, ValueError, RuntimeError):
        return None


def buff_status_for_vehicle(
        values: dict[str, str], source: Path | None,
        installation) -> tuple[tuple[BuffIcon, ...], BuffGlow | None]:
    """Status Icons and glow of the Buffs a Vehicle is born with."""

    if installation is None:
        return (), None
    profiles = parse_buff_profiles(installation)
    icons: list[BuffIcon] = []
    by_path: dict[str, int] = {}
    glow: BuffGlow | None = None
    for profile_id in linked_buff_ids(values):
        profile = profiles.get(profile_id)
        if profile is None or not is_buff_active(profile):
            continue
        if profile.icon:
            path = _resolve_icon(profile.icon, source, installation)
            if path is not None:
                key = str(path).casefold()
                index = by_path.get(key)
                if index is None:
                    index = len(icons)
                    by_path[key] = index
                    icons.append(BuffIcon(path, 0, profile.name))
                if profile.stacks > 0:
                    entry = icons[index]
                    icons[index] = BuffIcon(
                        entry.path, entry.badge + profile.stacks, entry.name)
        if glow is None and profile.glow_intensity > 0.0:
            glow = BuffGlow(
                profile.glow_intensity, profile.glow_tint,
                profile.glow_pulse_seconds)
    return tuple(icons), glow


def glow_multiplier(
        glow: BuffGlow | None, clock_ms: float,
        playing: bool) -> tuple[float, float, float] | None:
    """Per-channel RGB multiplier of the engine Buff glow.

    Paused shows the steady full glow; Play follows the visible pulse exactly
    like the game (``0.5 - 0.5*cos`` over ``glow_pulse_seconds``).
    """

    if glow is None or glow.intensity <= 0.0:
        return None
    pulse = 1.0
    if playing and glow.pulse_seconds > 0.0:
        period = glow.pulse_seconds * 1000.0
        phase = (max(0.0, float(clock_ms)) % period) / period
        pulse = 0.5 - 0.5 * math.cos(phase * 2.0 * math.pi)
    alpha = glow.tint[3] / 255.0
    strength = glow.intensity * pulse * alpha
    if strength <= 0.0:
        return None
    return tuple(
        1.0 + strength * (component / 255.0)
        for component in glow.tint[:3]
    )
