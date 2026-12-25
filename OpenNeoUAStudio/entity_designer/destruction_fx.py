"""Destruction FX preview: script reading, engine rules and simulation.

The Visuals & FX tab previews effects and provides live script-text editing
through the same parser. Two effect systems are read:

* OpenNeoUA ``begin_fx ... end`` blocks (Chain FX). Parsing and validation
  mirror ``ParseChainFXBlock`` in ``world/parsers_fx.cpp``; the visual timeline
  mirrors ``SpawnChainFX`` and the transient VP update in ``yw_game.cpp``.
* Vanilla ``dest_fx = type_vehicle_x_y_z[_accel]`` lines. Each line spawns an
  FX *vehicle*; that vehicle either runs its own ``scale_fx`` animation
  (``CrashOrLand__sub0``) or falls with the dead-state physics of
  ``NC_STACK_ypabact::Move`` before its megadeth VP.

The preview replays the whole death of the definition: unit or projectile
models (VP, BASE or 3DS, as the engine resolves them), chain effects,
fragments, decals, FX vehicles and their particle emitters. The module has
no Qt dependency: the tab and the viewport only consume its plain data.
"""

from __future__ import annotations

from studio.formats.script_numbers import parse_bool
from studio.rendering.particles import EmitterSpec as EmitterSpec

import math
import random
import re
from dataclasses import dataclass, field, replace

from entity_designer import decal_smoke
from entity_designer.fx_values import (
    MAX_COUNT as MAX_COUNT,
    _disable_genesis_value as _disable_genesis_value,
    _full_float as _full_float,
    _full_int as _full_int,
    _key as _key,
    _non_negative_int as _non_negative_int,
    _positive_scale as _positive_scale,
    _stof as _stof,
    _stol as _stol,
    debuff_link as debuff_link,
    engine_tokens as engine_tokens,
    format_number as format_number,
    format_range as format_range,
    parse_float_range as parse_float_range,
    parse_int_list as parse_int_list,
    parse_int_range as parse_int_range,
    parse_tint as parse_tint,
    script_int as script_int,
    split_tuple as split_tuple,
)

CONTEXT_VEHICLE = "vehicle"
CONTEXT_WEAPON = "weapon"

MODE_VISUAL = "visual"
MODE_PHYSICAL = "physical"
MODE_BRUCH = "bruch"
# Ground decals are not a begin_fx mode: they come from the reusable
# ``new_decal`` profiles that vehicles/weapons link with ground_decal_id.
MODE_DECAL = "ground_decal"
MODES = (MODE_VISUAL, MODE_PHYSICAL)

TRIGGERS = {
    CONTEXT_VEHICLE: ("destroyed", "air_destroyed"),
    CONTEXT_WEAPON: ("detonate", "impact_world", "launch"),
}
LEGACY_TRIGGERS = ("death", "megadeth", "create", "beam")
DEST_FX_KEYS = ("dest_fx", "ext_dest_fx", "extended_dest_fx")

MAX_SCALE_FX_VPS = 32
SPIN_MAX = 10.0

# Dead-state gravity and position factor of NC_STACK_ypabact::Move.
DEAD_GRAVITY = 39.2266
MOVE_POSITION_FACTOR = 6.0
# Non-inline dead vehicles end after 5 s without ground contact
# (ChangeSectorEnergy deadLifetimeMs).
LEGACY_DEAD_LIFETIME_MS = 5000
# The engine shows the impact/megadeth VP on the terminal frame of a dead
# vehicle. The preview keeps it visible briefly so it can be inspected.
IMPACT_PREVIEW_MS = 600
# Damage overlay of weapons (area sphere and numbers): shown for a short
# time after the hit, with a soft fade in and fade out.
DAMAGE_MARK_MS = 2200.0
DAMAGE_FADE_IN_MS = 180.0
DAMAGE_FADE_OUT_MS = 700.0
# The game shows combat values as the script value / 100 (F9 DMG row).
DAMAGE_DISPLAY_DIVISOR = 100.0
# Largest blast_radius the engine accepts.
BLAST_RADIUS_MAX = 12000.0
# Decal smoke lasts minutes in the engine; the preview plays only its first part
# so the timeline stays usable.
SMOKE_PREVIEW_MS = 20000.0
SIMULATION_STEP_MS = 10.0
# The engine keeps the four strongest shakes; the preview draws a new random
# turn of the view about 60 times a second.
MAX_SHAKES = 4
SHAKE_FRAME_MS = 16.0
# Most frames a painted preview frame looks back over for the strongest shake.
SHAKE_SCAN_FRAMES = 12
# Source id of the profile decal in timeline rows (not an item of the document).
PROFILE_DECAL_SOURCE = -5
# Source id of the weapon crater in timeline rows.
CRATER_SOURCE = -8
LEGACY_NESTING_LIMIT = 3

_SOUND_PREFIXES = ("snd_", "pal_", "shk_")  # shk_ is read by the game, never previewed
_VISUAL_KEYS = ("vp_model", "base_model", "3ds_model", "tint")

SEVERITY_FATAL = "fatal"      # the whole script file stops loading
SEVERITY_IGNORED = "ignored"  # the engine silently drops this block/line
SEVERITY_WARNING = "warning"  # loads, but with a fallback value
SEVERITY_UNKNOWN = "unknown"  # key not known to Studio (maybe a newer engine)


@dataclass(frozen=True)
class FxIssue:
    severity: str
    message: str


# -- engine tokenizer --------------------------------------------------------


# -- sounds --------------------------------------------------------------------

VEHICLE_SOUND_EVENTS = (
    "normal", "fire", "wait", "genesis", "explode", "crashland", "crashvhcl",
    "goingdown", "cockpit", "beamin", "beamout", "build", "airexplode", "spawn")
# launch_player only has a shake package (shk_launch_player_*): the view shake
# of the player's own launches. cluster plays where a cluster weapon splits.
WEAPON_SOUND_EVENTS = ("normal", "launch", "hit", "launch_player", "cluster")
PHYSICAL_SOUND_EVENTS = ("normal", "goingdown", "explode")
# Sounds that keep playing while their state lasts (TVhclProto::IsLoopingSnd).
LOOPING_VEHICLE_SOUNDS = frozenset({
    "normal", "fire", "wait", "genesis", "goingdown", "cockpit", "spawn"})


@dataclass(frozen=True)
class ScreenFx:
    """``pal_<event>_*``: a palette flash of the whole view.

    The strength goes from ``mag0`` to ``mag1`` over ``time`` ms; a looping
    event holds ``mag0`` for as long as it loops.
    """

    slot: int
    mag0: float = 0.0
    mag1: float = 0.0
    time: int = 0
    # pal_<event>_fade_inout = in|out (ms): fade of the strength, 0 = none.
    fade: tuple[int, int] = (0, 0)


@dataclass(frozen=True)
class ShakeFx:
    """``shk_<event>_*``: the whole view shakes while the event plays.

    The strength goes from ``mag0`` to ``mag1`` over ``time`` ms (a looping event
    holds ``mag0``). Every frame the engine turns the view by random angles
    ``rnd * strength * pos`` around X, Y and Z (radians). ``radius`` and ``mute``
    only weaken the shake with the distance from the listener; the preview plays
    the event at the listener, so they are not applied.
    """

    slot: int
    mag0: float = 1.0
    mag1: float = 0.0
    time: int = 1000
    pos: tuple[float, float, float] = (0.2, 0.2, 0.2)
    # shk_<event>_fade_inout = in|out (ms): fade of the strength, 0 = none.
    fade: tuple[int, int] = (0, 0)


@dataclass(frozen=True)
class SoundSpec:
    """The ``snd_``, ``pal_`` and ``shk_`` packages of one event.

    ``sample`` may be empty when the event only flashes the palette. The
    engine plays the sample at (sample rate + pitch), a random whole pitch of
    the inclusive range for every play.
    """

    sample: str = ""
    volume: int = 0
    pitch: tuple[int, int] = (0, 0)
    palette: ScreenFx | None = None
    shake: ShakeFx | None = None
    # snd_<event>_fade_inout = in|out (ms): fade of the sample volume. The
    # preview keeps and writes the key but plays the sample at full volume.
    fade: tuple[int, int] = (0, 0)


def parse_fade_inout(value: str | None) -> tuple[int, int]:
    """``<snd|pal|shk>_<event>_fade_inout = in|out`` in ms, like the engine.

    A wrong shape means no fade; a negative part becomes 0.
    """

    parts = split_tuple(value, 2)
    if parts is None:
        return (0, 0)
    return (max(0, script_int(parts[0])), max(0, script_int(parts[1])))


def _palette_fx(values: dict[str, str], event: str) -> ScreenFx | None:
    slot = script_int(values.get(f"pal_{event}_slot"))
    if slot == 0:
        return None
    return ScreenFx(
        slot=slot, mag0=_stof(values.get(f"pal_{event}_mag0", "0")),
        mag1=_stof(values.get(f"pal_{event}_mag1", "0")),
        time=script_int(values.get(f"pal_{event}_time")),
        fade=parse_fade_inout(values.get(f"pal_{event}_fade_inout")))


def _shake_fx(values: dict[str, str], event: str) -> ShakeFx | None:
    slot = script_int(values.get(f"shk_{event}_slot"))
    has_mag0 = f"shk_{event}_mag0" in values
    has_mag1 = f"shk_{event}_mag1" in values
    mag0 = _stof(values.get(f"shk_{event}_mag0", "0"))
    mag1 = _stof(values.get(f"shk_{event}_mag1", "0"))
    if event == "launch_player":
        # The player launch shake reads only these keys; negatives become 0.
        mag0 = mag0 if math.isfinite(mag0) and mag0 >= 0 else 0.0
        mag1 = mag1 if math.isfinite(mag1) and mag1 >= 0 else 0.0
        if slot > 0 and not has_mag0 and not has_mag1:
            mag0 = 1.0
        if mag0 == 0.0 and mag1 == 0.0:
            return None
        time = max(0, script_int(values.get(f"shk_{event}_time"), 1000))
        return ShakeFx(
            slot=slot, time=time, mag0=mag0, mag1=mag1,
            fade=parse_fade_inout(values.get(f"shk_{event}_fade_inout")))
    if slot > 0 and not has_mag0 and not has_mag1:
        mag0 = 1.0
    if mag0 == 0.0 and mag1 == 0.0:
        return None
    if event == "cluster":
        # One compact key; an invalid group keeps the 0.2 defaults like the engine.
        axes = split_tuple(values.get("shk_cluster_xyz"), 3)
        pos = tuple(_stof(axis) for axis in axes) if axes else (0.2, 0.2, 0.2)
    else:
        pos = tuple(_stof(values.get(f"shk_{event}_{axis}", "0.2")) for axis in "xyz")
    return ShakeFx(
        slot=slot, mag0=mag0, mag1=mag1,
        time=script_int(values.get(f"shk_{event}_time"), 1000),
        pos=pos, fade=parse_fade_inout(values.get(f"shk_{event}_fade_inout")))


def sound_specs(values: dict[str, str], events) -> dict[str, SoundSpec]:
    """Every event of ``events`` with a sample, a palette flash or a shake."""

    specs: dict[str, SoundSpec] = {}
    for event in events:
        sample = values.get(f"snd_{event}_sample", "")
        palette = _palette_fx(values, event)
        shake = _shake_fx(values, event)
        if not (sample or palette or shake):
            continue
        pitch = parse_int_range(values.get(f"snd_{event}_pitch", "")) or (0, 0)
        specs[event] = SoundSpec(
            sample=sample, volume=script_int(values.get(f"snd_{event}_volume")),
            pitch=pitch, palette=palette, shake=shake,
            fade=parse_fade_inout(values.get(f"snd_{event}_fade_inout")))
    return specs


# Palette slots 0..7 of the engine (GFXEngine::_clrEff); 4, 5 and 7 invert.
CLASSIC_PALETTE = (
    (1.0, 1.0, 1.0), (1.21, 0.0, 0.29), (0.13, 0.43, 2.17), (0.0, 1.60, 1.60),
    (1.0, 1.0, 1.0), (0.57, 0.59, 0.59), (1.4, 1.08, 1.12), (0.3, 0.60, 0.7))
INVERSE_PALETTE_SLOTS = frozenset({4, 5, 7})
MAX_PALETTE_EFFECTS = 8


@dataclass(frozen=True)
class EffectSettings:
    """Game-wide OpenNeoUA.ini values that shape sounds, palette flashes and shakes."""

    # gfx.color_effects: 0 switches every palette flash off.
    color_effects: int = 1
    # audio.num_palfx: how many palette flashes play at once (0..8, 0 = none).
    num_palfx: int = 4
    # audio.volume: master volume of the samples (0..127).
    volume: int = 127


def parse_effect_settings(text: str) -> EffectSettings:
    """The effect-related keys of OpenNeoUA.ini, with the engine's defaults."""

    values: dict[str, str] = {}
    for line in text.splitlines():
        code = line.split(";", 1)[0].strip()
        key, _sep, value = code.partition("=")
        if key.strip():
            values[key.strip().casefold()] = value.strip()

    def integer(key: str, default: int, low: int, high: int) -> int:
        parsed = _full_int(values.get(key, ""))
        return default if parsed is None else max(low, min(parsed, high))

    return EffectSettings(
        color_effects=integer("gfx.color_effects", 1, 0, 99),
        num_palfx=integer("audio.num_palfx", 4, 0, 8),
        volume=integer("audio.volume", 127, 0, 127))


def parse_color_settings(text: str) -> tuple[dict[int, tuple], dict[int, float]]:
    """Custom palette colors (slots 8..16) and slot powers from OpenNeoUA.ini."""

    custom: dict[int, tuple] = {}
    powers: dict[int, float] = {}
    for line in text.splitlines():
        code = line.split(";", 1)[0].strip()
        key, _sep, value = code.partition("=")
        key, value = key.strip().casefold(), value.strip()
        match = re.fullmatch(r"gfx\.color_eff\[(\d+)\]", key)
        if match and 8 <= int(match[1]) <= 16:
            parts = [part for part in re.split(r"[|,\s]+", value) if part]
            if len(parts) == 3 and all(p.isdigit() and int(p) <= 255 for p in parts):
                custom[int(match[1])] = tuple(int(p) / 255.0 for p in parts)
            continue
        match = re.fullmatch(r"gfx\.color_eff_pwr\[(\d+)\]", key)
        if match and 1 <= int(match[1]) <= 7 and _full_float(value) is not None:
            powers[int(match[1])] = max(0.0, min(100.0, _full_float(value))) / 100.0
    return custom, powers


def palette_colors(effects, custom=None, powers=None):
    """(normclr, invclr) of the active palette effects, like the engine.

    ``effects`` is [(slot, strength)]. The screen becomes
    ``scene * normclr + (1 - scene) * invclr``. None when nothing is active.
    """

    if not effects:
        return None
    custom, powers = custom or {}, powers or {}
    remaining = 1.0
    chosen = []
    for slot, strength in sorted(effects, key=lambda entry: -entry[1])[:MAX_PALETTE_EFFECTS]:
        power = (powers.get(slot, 1.0) if 1 <= slot <= 7
                 else 1.0 if slot in custom else 0.0)
        chosen.append((slot, strength * power))
        remaining -= strength * power
    if remaining > 0:
        chosen.append((0, remaining))
    norm, inv, applied = [0.0] * 3, [0.0] * 3, False
    for slot, power in chosen:
        if 0 <= slot < len(CLASSIC_PALETTE):
            color, inverse = CLASSIC_PALETTE[slot], slot in INVERSE_PALETTE_SLOTS
        elif slot in custom:
            color, inverse = custom[slot], False
        else:
            continue
        applied = True
        target = inv if inverse else norm
        for axis in range(3):
            target[axis] += color[axis] * power
    return (tuple(norm), tuple(inv)) if applied else ((1.0, 1.0, 1.0), (0.0, 0.0, 0.0))


@dataclass(frozen=True)
class SoundEvent:
    """A sound the preview plays: one-shot at ``start`` or a loop until ``end``."""

    start: float
    end: float | None          # None = plays once to its end
    spec: SoundSpec
    event: str                 # normal, launch, explode ...
    pitch: int = 0
    label: str = ""

    @property
    def loops(self) -> bool:
        return self.end is not None


# -- script blocks (read only) -----------------------------------------------

@dataclass
class FxBlock:
    """One ``begin_fx ... end`` block as its original script lines."""

    lines: list[str]

    @property
    def comment(self) -> str:
        """Comment on the begin_fx line, without changing the source text."""

        return self.lines[0].partition(";")[2].strip() if self.lines else ""

    def rows(self) -> list[tuple[int, str, str]]:
        """Active (line index, lowercase key, value) rows of the body."""

        rows = []
        for index in range(1, max(1, len(self.lines) - 1)):
            tokens = engine_tokens(self.lines[index])
            if tokens is not None:
                rows.append((index, tokens[0].casefold(), tokens[1]))
        return rows

    def value(self, key: str) -> str | None:
        found = None
        for _index, row_key, value in self.rows():
            if row_key == key:
                found = value
        return found

    @property
    def mode(self) -> str:
        return (self.value("mode") or MODE_VISUAL).casefold()

    @property
    def trigger(self) -> str:
        return (self.value("trigger") or "").casefold()


@dataclass(frozen=True)
class DestFx:
    """One vanilla ``dest_fx`` line: spawn FX vehicle ``vehicle_id``."""

    kind: str
    vehicle_id: int
    x: float
    y: float
    z: float
    accel: bool = False


def parse_dest_fx(value: str) -> DestFx | None:
    """Parse the ``Stok(p2, " _")`` dest_fx value; None = RESULT_BAD_DATA."""

    parts = [part for part in re.split(r"[ _]+", value) if part]
    if len(parts) < 5 or parts[0].casefold() not in LEGACY_TRIGGERS:
        return None
    vehicle_id = _stol(parts[1])[0]
    x, y, z = (_stof(part) for part in parts[2:5])
    accel = len(parts) > 5 and _stol(parts[5])[0] != 0
    return DestFx(parts[0].casefold(), vehicle_id, x, y, z, accel)


@dataclass
class DestFxLine:
    """Raw ``dest_fx`` script line plus its parsed value."""

    line: str

    @property
    def parsed(self) -> DestFx | None:
        # dest_fx values can contain spaces (" _" separators): keep the whole
        # right-hand side, not only the first engine token.
        code = re.split(r";", self.line, maxsplit=1)[0]
        return parse_dest_fx(code.partition("=")[2].strip())


@dataclass(frozen=True)
class ScaleFx:
    """Vanilla ``scale_fx = start_speed_accel_duration_vp1_vp2...``."""

    start: float
    speed: float
    accel: float
    duration: int
    vps: tuple[int, ...]


def parse_scale_fx(value: str) -> ScaleFx | None:
    # Vanilla key: "_" stays valid, "|" is the OpenNeoUA separator.
    parts = [part for part in re.split(r"[_|]", value) if part != ""]
    if len(parts) < 4:
        return None
    vps = []
    for part in parts[4:]:
        vp = _stol(part)[0]
        # The runtime stops at the first zero entry.
        if vp == 0:
            break
        vps.append(vp)
    return ScaleFx(_stof(parts[0]), _stof(parts[1]), _stof(parts[2]),
                   _stol(parts[3])[0], tuple(vps[:MAX_SCALE_FX_VPS]))


# Top-level snd_/pal_/shk_ keys of a definition, grouped by effect: every key
# group of one kind and event is a row of the effects list.
KEY_GROUP_KINDS = {"snd": "sound", "pal": "palette", "shk": "shake"}
KEY_GROUP_FIELDS = {
    "sound": ("sample", "volume", "pitch", "fade_inout", "ext"),
    "palette": ("slot", "mag0", "mag1", "time", "fade_inout"),
    "shake": ("slot", "mag0", "mag1", "time", "mute", "x", "y", "z",
              "fade_inout"),
}
# Events whose package differs from the generic one (WeaponProtoParser keys).
# launch_player is a shake only; cluster is an OpenNeoUA block: no ext sample
# and one compact shk_cluster_xyz = x|y|z instead of the vanilla x / y / z keys.
EVENT_GROUP_FIELDS = {
    "launch_player": {"shake": ("slot", "time", "mag0", "mag1", "fade_inout")},
    "cluster": {
        "sound": ("sample", "volume", "pitch", "fade_inout"),
        "palette": KEY_GROUP_FIELDS["palette"],
        "shake": ("slot", "mag0", "mag1", "time", "mute", "xyz", "fade_inout"),
    },
}


# Compact fields hold a fixed number of "|" parts (all numbers).
_TUPLE_FIELDS = {"fade_inout": 2, "xyz": 3}


def group_fields(kind: str, event: str) -> tuple[str, ...]:
    """Field names the engine reads after ``<kind prefix>_<event>_``."""

    special = EVENT_GROUP_FIELDS.get(event)
    if special is not None:
        return special.get(kind, ())
    return KEY_GROUP_FIELDS[kind]


def key_group_of(key: str) -> tuple[str, str] | None:
    """(kind, event) of a snd_/pal_/shk_ key of a known sound event, else None."""

    prefix, _sep, rest = key.casefold().partition("_")
    kind = KEY_GROUP_KINDS.get(prefix)
    if kind is None:
        return None
    # The longest event name wins: launch_player is not the launch event.
    known = sorted(set(VEHICLE_SOUND_EVENTS) | set(WEAPON_SOUND_EVENTS),
                   key=len, reverse=True)
    for event in known:
        if rest.startswith(event + "_") and len(rest) > len(event) + 1:
            return kind, event
    return None


@dataclass
class FxKeyGroup:
    """The consecutive ``snd_`` / ``pal_`` / ``shk_`` lines of one sound event.

    ``lines`` keeps the comments and blank lines between the keys.
    """

    lines: list[str]

    def rows(self) -> list[tuple[int, str, str]]:
        rows = []
        for index, line in enumerate(self.lines):
            tokens = engine_tokens(line)
            if tokens is not None:
                rows.append((index, tokens[0].casefold(), tokens[1]))
        return rows

    @property
    def values(self) -> dict[str, str]:
        """Last value of every key of the group."""

        return {key: value for _index, key, value in self.rows()}

    @property
    def group(self) -> tuple[str, str]:
        for _index, key, _value in self.rows():
            found = key_group_of(key)
            if found is not None:
                return found
        return ("sound", "")

    @property
    def kind(self) -> str:
        return self.group[0]

    @property
    def event(self) -> str:
        return self.group[1]


@dataclass
class FxBlank:
    """A new, still empty effect: what is written in it decides what it becomes."""

    lines: list[str] = field(default_factory=list)


FxItem = FxBlock | DestFxLine | FxKeyGroup | FxBlank


@dataclass
class FxDocument:
    """Every Destruction FX item of one script definition, in source order."""

    items: list[FxItem] = field(default_factory=list)


def _scope_token(line: str) -> str:
    code = re.split(r";|//|#", line.lstrip(), maxsplit=1)[0].strip()
    return code.split(None, 1)[0].casefold() if code else ""


def _fx_item_ranges(lines: list[str], start_line: int, end_line: int):
    """Yield (first, last, kind) for every FX item inside one definition.

    Nesting follows the script grammar: ``begin``/``begin_*`` opens a scope
    and ``end`` closes it. Only direct children of the definition count.
    Consecutive snd_/pal_/shk_ lines of the same event form one "keys" item.
    """

    depth = 1
    index = start_line + 1
    run = None   # [first, last, (kind, event)] of the key group being read
    while index < end_line:
        token = _scope_token(lines[index])
        keys = key_group_of(token_key) if depth == 1 and (
            token_key := _key(lines[index])) else None
        if run is not None and keys != run[2] and token:
            yield run[0], run[1], "keys"
            run = None
        if keys is not None:
            if run is None:
                run = [index, index, keys]
            else:
                run[1] = index
        elif depth == 1 and token == "begin_fx":
            first = index
            index += 1
            nested = 1
            while index < end_line:
                inner = _scope_token(lines[index])
                if inner == "begin" or inner.startswith("begin_"):
                    nested += 1
                elif inner == "end":
                    nested -= 1
                    if nested == 0:
                        break
                index += 1
            yield first, min(index, end_line - 1), "block"
        elif token == "begin" or token.startswith("begin_"):
            depth += 1
        elif token == "end":
            depth -= 1
        elif depth == 1 and token in DEST_FX_KEYS:
            yield index, index, "dest"
        index += 1
    if run is not None:
        yield run[0], run[1], "keys"


def extract_fx_document(text: str, start_line: int, end_line: int) -> FxDocument:
    """Read the Destruction FX items of one definition."""

    lines = text.splitlines()
    items: list[FxItem] = []
    for first, last, kind in _fx_item_ranges(lines, start_line, end_line):
        if kind == "block":
            items.append(FxBlock(lines[first:last + 1]))
        elif kind == "keys":
            items.append(FxKeyGroup(lines[first:last + 1]))
        else:
            items.append(DestFxLine(lines[first]))
    return FxDocument(items)


def top_level_value(text: str, start_line: int, end_line: int,
                    key: str) -> str | None:
    """Last top-level value of ``key`` inside one definition."""

    lines = text.splitlines()
    depth = 1
    found = None
    for index in range(start_line + 1, end_line):
        token = _scope_token(lines[index])
        if token == "begin" or token.startswith("begin_"):
            depth += 1
        elif token == "end":
            depth -= 1
        elif depth == 1 and token == key:
            code = re.split(r";", lines[index], maxsplit=1)[0]
            found = code.partition("=")[2].strip()
    return found


# -- engine-equivalent interpretation ----------------------------------------

@dataclass(frozen=True)
class VisualRef:
    vp: int = 0
    mesh3ds: str = ""
    base_path: str = ""
    tint: tuple[int, int, int, int] | None = None

    @property
    def label(self) -> str:
        if self.mesh3ds:
            return f"3DS {self.mesh3ds}"
        if self.base_path:
            return f"BASE {self.base_path}"
        return f"VP {self.vp}"


@dataclass(frozen=True)
class FxSpec:
    """Effective configuration the engine would build from one block."""

    mode: str
    trigger: str
    active: bool
    issues: tuple[FxIssue, ...]
    count: tuple[int, int] = (1, 1)
    offset_min: tuple[float, float, float] = (0.0, 0.0, 0.0)
    offset_max: tuple[float, float, float] = (0.0, 0.0, 0.0)
    random_rotation: bool = False
    spin: tuple[float, float, float] = (0.0, 0.0, 0.0)
    start_size: float = 1.0
    mid_size: float | None = None
    end_size: float = 0.0
    duration: int = 0
    fade_in: int = 0
    fade_out: int = 0
    visuals: tuple[VisualRef, ...] = ()
    # Physical (inline)
    launch_min: tuple[float, float, float] = (0.0, 0.0, 0.0)
    launch_max: tuple[float, float, float] = (0.0, 0.0, 0.0)
    physical_vehicle: int = 0
    bruch_id: int = 0
    has_launch: bool = False
    vp_models: tuple[int, ...] = ()
    vp_impacts: tuple[int, ...] = ()
    mass: float = 0.0
    airconst: float = 0.0
    force: float = 0.0
    maxrot: float = 0.0
    radius: float = 0.0
    lifetime: tuple[int, int] = (30000, 30000)
    visual_scale: float = 1.0
    physical_tint: tuple[int, int, int, int] | None = None
    physical_model: VisualRef | None = None
    # follow_carcass: the fragment mirrors the falling wreck of the unit.
    follow_carcass: bool = False
    # Ground decal
    texture: str = ""
    size: tuple[float, float] = (0.0, 0.0)
    stretch_x: tuple[float, float] = (1.0, 1.0)
    stretch_z: tuple[float, float] = (1.0, 1.0)
    decal_tint: tuple[int, int, int, int] = (255, 255, 255, 255)
    edge_fade: tuple[float, float] = (0.0, 0.0)
    permanent: bool = False
    # Smoke rising from the decal (None = the block has no smoke).
    smoke: decal_smoke.SmokeSpec | None = None
    # Physical fragments: normal / goingdown / explode sounds.
    sounds: dict = field(default_factory=dict)

    @property
    def fatal(self) -> bool:
        return any(issue.severity == SEVERITY_FATAL for issue in self.issues)


def _nonnegative_ms(text: str) -> int:
    value = _stof(text)
    if not math.isfinite(value) or value <= 0:
        return 0
    return int(value)


def _interpret_smoke(rows: dict[str, str], issue) -> decal_smoke.SmokeSpec:
    """The effect_* keys of a new_decal profile, with the engine's fallbacks.

    Mirrors ``ParseGroundDecalSmokeParam``: a bad value keeps the default of
    that key (with a warning), so a typo never removes the whole smoke.
    """

    defaults = decal_smoke.SmokeSpec()

    def bounded_int(key: str, low: int, high: int, default: int,
                    text: str | None = None) -> int:
        if text is None:
            if key not in rows:
                return default
            text = rows[key]
        if not re.fullmatch(r"[+-]?\d+", text):
            issue(SEVERITY_WARNING, f"Invalid {key} '{text}': using {default}.")
            return default
        return max(low, min(int(text), high))

    def int_range(key: str, low: int, high: int,
                  default: tuple[int, int]) -> tuple[int, int]:
        if key not in rows:
            return default
        parsed = parse_int_range(rows[key])
        if parsed is None:
            issue(SEVERITY_WARNING, f"Invalid {key} '{rows[key]}': "
                  f"using {default[0]}~{default[1]}.")
            return default
        return (max(low, min(parsed[0], high)), max(low, min(parsed[1], high)))

    def number(key: str, low: float, high: float, default: float) -> float:
        if key not in rows:
            return default
        parsed = _full_float(rows[key])
        if parsed is None:
            issue(SEVERITY_WARNING, f"Invalid {key} '{rows[key]}': "
                  f"using {format_number(default)}.")
            return default
        return max(low, min(parsed, high))

    size = defaults.size
    if "effect_size" in rows:
        parsed = parse_float_range(rows["effect_size"])
        if parsed and parsed[0] > 0 and parsed[1] > 0:
            size = (max(0.5, min(parsed[0], 200.0)), max(0.5, min(parsed[1], 200.0)))
        else:
            issue(SEVERITY_WARNING, f"Invalid effect_size '{rows['effect_size']}': "
                  f"using {format_range(*defaults.size)}.")

    tint = defaults.tint
    if "effect_tint" in rows:
        parsed_tint = parse_tint(rows["effect_tint"])
        if parsed_tint is None:
            issue(SEVERITY_WARNING, f"Invalid effect_tint '{rows['effect_tint']}': "
                  "using 255_255_255_255.")
            tint = (255, 255, 255, 255)
        else:
            tint = parsed_tint

    fade = (defaults.fade_in, defaults.fade_out)
    if "effect_fade_inout" in rows:
        parts = split_tuple(rows["effect_fade_inout"], 2)
        if parts is None:
            issue(SEVERITY_WARNING,
                  f"Invalid effect_fade_inout '{rows['effect_fade_inout']}': "
                  f"using {fade[0]}|{fade[1]}.")
        else:
            fade = tuple(
                bounded_int("effect_fade_inout", 0, 3600000, default, part)
                for part, default in zip(parts, fade))

    # effect_mode is mandatory; the engine logs the same problems when it loads the profile.
    mode = rows.get("effect_mode", "").lower()
    if mode not in decal_smoke.MODES:
        if "effect_mode" in rows:
            issue(SEVERITY_WARNING, f"Invalid effect_mode '{rows['effect_mode']}' "
                  "(use ground_pulse or rise): effect disabled.")
        else:
            issue(SEVERITY_WARNING, "effect_* keys without effect_mode "
                  "(ground_pulse or rise): effect disabled.")
        mode = ""
    else:
        ignored = (decal_smoke.RISE_KEYS if mode == decal_smoke.MODE_GROUND_PULSE
                   else decal_smoke.GROUND_PULSE_KEYS)
        for key in ignored:
            if key in rows:
                issue(SEVERITY_WARNING, f"{key} is ignored with effect_mode = {mode}.")

    spec = decal_smoke.SmokeSpec(
        enabled=True,
        mode=mode,
        pulse_vp=bounded_int("effect_vp", 0, 65535, 0),
        mesh3ds="" if rows.get("effect_3ds", "") == "0" else rows.get("effect_3ds", ""),
        base_model="" if rows.get("effect_base", "") == "0" else rows.get("effect_base", ""),
        pulse_interval=int_range("effect_pulse_interval", 200, 60000, defaults.pulse_interval),
        pulse_time=bounded_int("effect_pulse_time", 20, 1000, 120),
        mesh_scale=number("effect_scale", 0.001, 10.0, 0.1),
        chance=bounded_int("effect_chance", 0, 100, defaults.chance),
        active_time=int_range("effect_active_time", 0, 3600000, defaults.active_time),
        retrigger=int_range("effect_retrigger_interval", 0, 3600000, defaults.retrigger),
        fade_in=fade[0],
        fade_out=fade[1],
        count=int_range("effect_count", 0, decal_smoke.MAX_PUFFS, defaults.count),
        size=size,
        growth=number("effect_growth", 1.0, 10.0, defaults.growth),
        rise_speed=number("effect_rise_speed", 0.0, 200.0, defaults.rise_speed),
        puff_time=int_range("effect_puff_time", 200, 60000, defaults.puff_time),
        drift=number("effect_drift", 0.0, 300.0, defaults.drift),
        spread=number("effect_spread", 0.0, 100.0, defaults.spread),
        intensity=number("effect_intensity", 0.0, 300.0, defaults.intensity),
        tint=tint)
    if mode and not decal_smoke.emits(spec):
        need = ("effect_3ds" if mode == decal_smoke.MODE_RISE
                else "effect_3ds, effect_base or effect_vp")
        issue(SEVERITY_WARNING, f"effect_mode = {mode} needs {need}: effect disabled.")
    return spec


def interpret_block(block: FxBlock, context: str) -> FxSpec:
    """Interpret one block with the exact rules of ParseChainFXBlock."""

    issues: list[FxIssue] = []

    def issue(severity: str, message: str) -> None:
        issues.append(FxIssue(severity, message))

    mode = MODE_VISUAL
    trigger = ""
    has_trigger = bad_trigger = bad_mode = False
    start_size, mid_size, end_size = 1.0, None, 0.0
    has_end_size = False
    count = (1, 1)
    offset_min = [0.0, 0.0, 0.0]
    offset_max = [0.0, 0.0, 0.0]
    launch_min = [0.0, 0.0, 0.0]
    launch_max = [0.0, 0.0, 0.0]
    spin = [0.0, 0.0, 0.0]
    duration = 0
    fade_in = fade_out = 0
    visuals: list[VisualRef] = []
    visual_tint = None
    physical_vehicle = 0
    bruch_id = 0
    has_bruch_key = has_explicit_mode = has_launch = False
    has_physical_vehicle_key = has_inline = has_offset = False
    invalid_inline = False
    vp_models: list[int] = []
    vp_impacts: list[int] = []
    mesh3ds = base_model = ""
    physical_tint = None
    visual_scale = 1.0
    mass = airconst = force = maxrot = radius = 0.0
    lifetime = (30000, 30000)
    random_rotation = False
    follow_carcass = False
    sound_values: dict[str, str] = {}

    if not block.lines or _key(block.lines[-1]) != "end":
        issue(SEVERITY_FATAL,
              "Missing 'end': the rest of the script is read as part of this "
              "block (unexpected end of file).")

    for _index, key, value in block.rows():
        if key == "end":
            break
        if bad_mode:
            continue
        if key == "mode":
            has_explicit_mode = True
            if value.casefold() in MODES:
                mode = value.casefold()
            else:
                issue(SEVERITY_IGNORED,
                      f"Unknown mode '{value}': the whole block is ignored.")
                bad_mode = True
        elif key == "trigger":
            # "a|b" lists several triggers; one invalid name rejects the block.
            trigger = value.casefold()
            has_trigger = True
            if any(name not in TRIGGERS[context] for name in trigger.split("|")):
                allowed = " / ".join(TRIGGERS[context])
                issue(SEVERITY_IGNORED,
                      f"Trigger '{value}' is not valid for a {context} "
                      f"(use {allowed}, joined with | if needed): the block "
                      "is ignored.")
                bad_trigger = True
        elif key == "start_size":
            start_size = _stof(value)
        elif key == "mid_size":
            parsed = _full_float(value)
            if parsed is not None and parsed >= 0:
                mid_size = parsed
            else:
                issue(SEVERITY_WARNING,
                      f"Invalid mid_size '{value}': linear start -> end used.")
                mid_size = None
        elif key == "end_size":
            end_size = _stof(value)
            has_end_size = True
        elif key == "duration":
            duration = _stol(value)[0]
        elif key == "fade_inout":
            parts = split_tuple(value, 2)
            if parts is None:
                issue(SEVERITY_WARNING,
                      f"Invalid fade_inout '{value}': expected in|out.")
            else:
                fade_in, fade_out = _nonnegative_ms(parts[0]), _nonnegative_ms(parts[1])
        elif key == "count":
            parsed = parse_int_range(value)
            if parsed is None or parsed[0] <= 0 or parsed[1] <= 0:
                issue(SEVERITY_WARNING, f"Invalid count '{value}': using 1.")
                count = (1, 1)
            else:
                count = (min(parsed[0], MAX_COUNT), min(parsed[1], MAX_COUNT))
        elif key in ("offset_xyz", "launch_xyz"):
            has_launch |= key == "launch_xyz"
            if key == "offset_xyz":
                has_offset = True
                target_min, target_max = offset_min, offset_max
            else:
                has_inline = True
                target_min, target_max = launch_min, launch_max
            # x|y|z where every axis is a fixed value or a "min~max" range.
            parts = split_tuple(value, 3)
            axes = ([parse_float_range(part) for part in parts]
                    if parts is not None else None)
            if axes is None or any(axis is None for axis in axes):
                issue(SEVERITY_WARNING, f"Invalid {key} '{value}': using 0_0_0.")
                axes = [(0.0, 0.0)] * 3
            for axis, (low, high) in enumerate(axes):
                target_min[axis], target_max[axis] = low, high
        elif key == "spin_xyz":
            parts = split_tuple(value, 3)
            if parts is None:
                issue(SEVERITY_WARNING,
                      f"Invalid spin_xyz '{value}': expected x|y|z.")
            else:
                for axis, part in enumerate(parts):
                    raw = _stof(part)
                    spin[axis] = (
                        0.0 if not math.isfinite(raw) or raw <= 0 else min(raw, SPIN_MAX))
        elif key == "vp_model":
            has_inline = True
            if mode == MODE_PHYSICAL:
                if value == "0":
                    vp_models = [0]
                else:
                    parsed = parse_int_list(value, allow_zero=False)
                    if parsed is None:
                        vp_models = []
                        invalid_inline = True
                        issue(SEVERITY_WARNING,
                              f"Invalid vp_model list '{value}'.")
                    else:
                        vp_models = parsed
                continue
            visuals.append(VisualRef(vp=_stol(value)[0]))
        elif key == "3ds_model":
            has_inline = True
            mesh3ds = value
            last = visuals[-1] if visuals else None
            if (last is not None and (last.vp > 0 or last.base_path)
                    and not last.mesh3ds):
                visuals[-1] = VisualRef(last.vp, value, last.base_path, last.tint)
            else:
                visuals.append(VisualRef(mesh3ds=value))
        elif key == "base_model":
            has_inline = True
            base_model = value
            last = visuals[-1] if visuals else None
            if (last is not None and last.vp > 0 and not last.mesh3ds
                    and not last.base_path):
                visuals[-1] = VisualRef(last.vp, last.mesh3ds, value, last.tint)
            else:
                visuals.append(VisualRef(base_path=value))
        elif key == "tint":
            parsed = parse_tint(value)
            if mode == MODE_PHYSICAL:
                has_inline = True
                physical_tint = parsed or (255, 255, 255, 255)
                continue
            visual_tint = parsed or (255, 255, 255, 255)
        elif key == "vp_impact":
            has_inline = True
            parsed = parse_int_list(value, allow_zero=True)
            if parsed is None:
                vp_impacts = []
                invalid_inline = True
                issue(SEVERITY_WARNING, f"Invalid vp_impact list '{value}'.")
            else:
                vp_impacts = parsed
        elif key == "scale":
            has_inline = True
            parsed = _stof(value)
            visual_scale = parsed if math.isfinite(parsed) and parsed > 0 else 1.0
        elif key in ("impact_energy", "impact_energy_radius"):
            has_inline = True
        elif key == "follow_carcass":
            has_inline = True
            follow_carcass = parse_bool(value) is True
        elif key == "lifetime":
            has_inline = True
            parsed = parse_int_range(value)
            if parsed is not None and parsed[0] > 0 and parsed[1] > 0:
                lifetime = parsed
            else:
                lifetime = (30000, 30000)
                issue(SEVERITY_WARNING,
                      f"Invalid lifetime '{value}': using 30000 ms.")
        elif key in ("mass", "airconst", "force", "maxrot", "radius"):
            has_inline = True
            parsed = _full_float(value)
            zero_ok = key in ("airconst", "force", "maxrot")
            if parsed is None or not (parsed > 0 or (zero_ok and parsed == 0)):
                if key in ("mass", "radius"):
                    invalid_inline = True
                issue(SEVERITY_WARNING, f"Invalid {key} '{value}'.")
            elif key == "mass":
                mass = parsed
            elif key == "airconst":
                airconst = parsed
            elif key == "force":
                force = parsed
            elif key == "maxrot":
                maxrot = parsed
            else:
                radius = parsed
        elif key.startswith(_SOUND_PREFIXES):
            has_inline = True
            sound_values[key] = value
        elif key == "bruch_id":
            has_bruch_key = True
            parsed, used = _stol(value)
            bruch_id = parsed if used == len(value) and 0 < parsed <= 65535 else 0
        elif key == "physical_vehicle":
            has_physical_vehicle_key = True
            physical_vehicle = _stol(value)[0]
        elif key == "random_rotation":
            random_rotation = parse_bool(value) is True
        else:
            # Newer engines may add keys Studio does not know yet. The line
            # is kept verbatim and the preview continues without it.
            issue(SEVERITY_UNKNOWN,
                  f"Unknown key '{key}': Studio does not know it. If your "
                  "OpenNeoUA version does not support it either, the engine "
                  "stops loading the whole script file (PARSE ERROR unknown "
                  "keyword).")

    def build(active: bool, **values) -> FxSpec:
        if mode == MODE_PHYSICAL:
            values.setdefault("sounds", sound_specs(
                sound_values, PHYSICAL_SOUND_EVENTS))
        return FxSpec(mode=mode, trigger=trigger, active=active,
                      issues=tuple(issues), **values)

    common = dict(
        count=count, offset_min=tuple(offset_min),
        offset_max=tuple(offset_max), random_rotation=random_rotation)
    if any(item.severity == SEVERITY_FATAL for item in issues) \
            or bad_trigger or bad_mode:
        return build(False, **common)
    if not has_trigger:
        issue(SEVERITY_IGNORED, "No trigger: the block is ignored.")
        return build(False, **common)
    if not has_end_size:
        end_size = 0.0

    if has_bruch_key:
        mode = MODE_BRUCH
        emission_keys = {"trigger", "bruch_id", "count", "offset_xyz",
                         "launch_xyz", "random_rotation", "end"}
        valid = (not has_explicit_mode and bruch_id > 0
                 and all(key in emission_keys for _, key, _ in block.rows()))
        if not valid:
            issue(SEVERITY_IGNORED, "Bruch references need a valid bruch_id and emission fields only.")
        return build(valid, bruch_id=bruch_id, has_launch=has_launch,
                     launch_min=tuple(launch_min), launch_max=tuple(launch_max), **common)

    if mode == MODE_VISUAL:
        if duration <= 0 or not visuals:
            missing = []
            if duration <= 0:
                missing.append("a positive duration")
            if not visuals:
                missing.append("at least one vp_model/base_model/3ds_model")
            issue(SEVERITY_IGNORED,
                  "Visual block needs " + " and ".join(missing)
                  + ": it is ignored.")
            return build(False, **common)
        return build(
            True, spin=tuple(spin), start_size=start_size,
            mid_size=mid_size, end_size=end_size, duration=duration,
            fade_in=fade_in, fade_out=fade_out,
            visuals=tuple(VisualRef(v.vp, v.mesh3ds, v.base_path, visual_tint)
                          for v in visuals),
            **common)

    if mode == MODE_PHYSICAL:
        has_positive_vp = any(vp > 0 for vp in vp_models)
        pairs_valid = (not vp_impacts or len(vp_impacts) == len(vp_models)
                       or (not vp_models and len(vp_impacts) == 1))
        if physical_vehicle > 0 and not has_inline:
            return build(True, physical_vehicle=physical_vehicle, **common)
        if has_physical_vehicle_key or has_offset:
            issue(SEVERITY_IGNORED,
                  "Physical block mixes legacy keys (physical_vehicle / "
                  "offset_*) with inline fragment keys: it is ignored.")
            return build(False, **common)
        if not pairs_valid:
            issue(SEVERITY_IGNORED,
                  "vp_model and vp_impact lists have different sizes: the "
                  "block is ignored.")
            return build(False, **common)
        if (invalid_inline or mass <= 0 or radius <= 0
                or not (has_positive_vp or mesh3ds or base_model)):
            missing = []
            if mass <= 0:
                missing.append("mass > 0")
            if radius <= 0:
                missing.append("radius > 0")
            if not (has_positive_vp or mesh3ds or base_model):
                missing.append("a model")
            issue(SEVERITY_IGNORED,
                  "Incomplete physical fragment"
                  + (f" (needs {', '.join(missing)})" if missing else "")
                  + ": it is ignored.")
            return build(False, **common)
        model = VisualRef(mesh3ds=mesh3ds, base_path=base_model)
        return build(
            True, launch_min=tuple(launch_min), launch_max=tuple(launch_max),
            vp_models=tuple(vp_models), vp_impacts=tuple(vp_impacts),
            mass=mass, airconst=airconst, force=force, maxrot=maxrot,
            radius=radius, lifetime=lifetime, visual_scale=visual_scale,
            physical_tint=physical_tint, physical_model=model,
            follow_carcass=follow_carcass, **common)


# -- reusable ground decal profiles (new_decal) ---------------------------------

@dataclass(frozen=True)
class DecalProfile:
    """One reusable ``new_decal`` profile with an authored world-unit size."""
    profile_id: int
    spec: FxSpec
    name: str = ""

    def resolve(self, trigger: str, size=(0.0, 0.0)) -> FxSpec:
        return replace(self.spec, trigger=trigger, size=size)

def parse_decal_profile(profile_id: int, values: dict[str, str]) -> DecalProfile | None:
    """Mirror of ``DecalProfileParser``; None when the engine drops the profile."""

    issues: list[FxIssue] = []

    def issue(severity: str, message: str) -> None:
        issues.append(FxIssue(severity, message))

    stretch = [(1.0, 1.0), (1.0, 1.0)]
    tint = (255, 255, 255, 255)
    edge_fade = (0.0, 0.0)
    duration, permanent, duration_valid = 0, False, False
    fade_in = fade_out = 0

    if "stretch_xz" in values:
        parts = split_tuple(values["stretch_xz"], 2)
        if parts is None:
            issue(SEVERITY_WARNING,
                  f"Invalid stretch_xz '{values['stretch_xz']}': expected x|z.")
        else:
            for axis, part in enumerate(parts):
                parsed = parse_float_range(part)
                if not parsed or parsed[0] <= 0 or parsed[1] <= 0:
                    issue(SEVERITY_WARNING,
                          f"Invalid stretch_xz '{values['stretch_xz']}': using 1.0.")
                    parsed = (1.0, 1.0)
                stretch[axis] = parsed
    if "tint" in values:
        tint = parse_tint(values["tint"]) or (255, 255, 255, 255)
    if "edge_fade" in values:
        text = values["edge_fade"]
        if "_" in text:
            parsed_range = parse_int_range(text)
            if parsed_range is None:
                issue(SEVERITY_WARNING, f"Invalid edge_fade range '{text}': using 0.")
            else:
                edge_fade = (float(max(0, min(parsed_range[0], 10))),
                             float(max(0, min(parsed_range[1], 10))))
        else:
            parsed_fade = _full_float(text)
            if parsed_fade is not None:
                fade = max(0.0, min(parsed_fade, 10.0))
                edge_fade = (fade, fade)
    if "duration" in values:
        text = values["duration"]
        if text.casefold() == "permanent":
            permanent, duration, duration_valid = True, 0, True
        else:
            duration, used = _stol(text)
            duration_valid = used == len(text) and duration > 0
    if "fade_inout" in values:
        parts = split_tuple(values["fade_inout"], 2)
        if parts is None:
            issue(SEVERITY_WARNING,
                  f"Invalid fade_inout '{values['fade_inout']}': expected in|out.")
        else:
            fade_in, fade_out = _nonnegative_ms(parts[0]), _nonnegative_ms(parts[1])

    # The engine ignores a profile without a valid duration or with a clear tint.
    if not duration_valid or (not permanent and duration <= 0) or tint[3] <= 0:
        return None
    if permanent:
        fade_out = 0
    else:
        fade_out = min(fade_out, duration)
        fade_in = min(fade_in, duration - fade_out)

    # Any effect_* key switches the smoke on (effect_count = 0 keeps it silent).
    smoke_rows = {key: value for key, value in values.items()
                  if key in decal_smoke.SMOKE_KEYS}
    smoke = _interpret_smoke(smoke_rows, issue) if smoke_rows else None

    spec = FxSpec(
        mode=MODE_DECAL, trigger="", active=True, issues=tuple(issues),
        random_rotation=parse_bool(values.get("random_rotation", "")) is True,
        duration=duration, fade_in=fade_in, fade_out=fade_out,
        texture=values.get("texture", ""), stretch_x=stretch[0],
        stretch_z=stretch[1], decal_tint=tint, edge_fade=edge_fade,
        permanent=permanent, smoke=smoke)
    return DecalProfile(profile_id, spec, values.get("name", ""))


def decal_profiles_from_text(text: str) -> dict[int, DecalProfile]:
    """Every valid ``new_decal N ... end`` profile of a script text."""

    profiles: dict[int, DecalProfile] = {}
    lines = text.splitlines()
    for index, line in enumerate(lines):
        match = re.match(r"\s*new_decal\s+(\d+)", line, re.IGNORECASE)
        if match is None:
            continue
        end_line = next((cursor for cursor in range(index + 1, len(lines))
                         if _scope_token(lines[cursor]) == "end"), len(lines))
        profile = parse_decal_profile(
            int(match[1]), top_level_values(text, index, end_line))
        if profile is not None:
            profiles[profile.profile_id] = profile
        else:
            profiles.pop(int(match[1]), None)
    return profiles


def key_group_issues(group: FxKeyGroup, context: str) -> tuple[FxIssue, ...]:
    """Problems the engine would have with the keys of one sound event."""

    issues: list[FxIssue] = []
    kind, event = group.group
    events = VEHICLE_SOUND_EVENTS if context == CONTEXT_VEHICLE else WEAPON_SOUND_EVENTS
    if event not in events:
        issues.append(FxIssue(
            SEVERITY_FATAL,
            f"'{event}' is not a sound event of a {context}: the script file stops loading."))
    for _index, key, value in group.rows():
        found = key_group_of(key)
        if found is None or found[0] != kind or found[1] != event:
            issues.append(FxIssue(
                SEVERITY_IGNORED,
                f"'{key}' does not belong to this effect: keep one event and one "
                "snd_ / pal_ / shk_ package here."))
            continue
        field = key[len(("snd" if kind == "sound" else "pal" if kind == "palette"
                         else "shk") + "_" + event) + 1:]
        if field not in group_fields(kind, event):
            issues.append(FxIssue(
                SEVERITY_UNKNOWN,
                f"Unknown key '{key}': if the engine does not know it either, "
                "it stops loading the whole script file."))
        elif field in ("sample", "ext", "pitch"):
            continue
        elif field in _TUPLE_FIELDS:
            parts = split_tuple(value, _TUPLE_FIELDS[field])
            if parts is None or any(_full_float(part.strip()) is None for part in parts):
                shape = "in|out" if field == "fade_inout" else "x|y|z"
                issues.append(FxIssue(
                    SEVERITY_WARNING, f"{key} = '{value}' is not {shape}: the key is ignored."))
        elif _full_float(value) is None:
            issues.append(FxIssue(
                SEVERITY_WARNING, f"{key} = '{value}' is not a number: 0 is used."))
    return tuple(issues)


def key_group_summary(group: FxKeyGroup) -> str:
    """One readable line, e.g. 'Shake · 0.8→0.5 · 250 ms'."""

    values = group.values
    kind, event = group.group
    if kind == "sound":
        sample = values.get(f"snd_{event}_sample", "")
        name = sample.replace("\\", "/").rsplit("/", 1)[-1] if sample else "no sample"
        extra = f"vol {values[f'snd_{event}_volume']}" if f"snd_{event}_volume" in values else ""
        return " · ".join(part for part in (name, extra) if part)
    prefix = "pal" if kind == "palette" else "shk"
    slot = values.get(f"{prefix}_{event}_slot", "0")
    mag0 = values.get(f"{prefix}_{event}_mag0", "1" if kind == "shake" else "0")
    mag1 = values.get(f"{prefix}_{event}_mag1", "0")
    time = values.get(f"{prefix}_{event}_time", "1000" if kind == "shake" else "0")
    return f"slot {slot} · {mag0}→{mag1} · {time} ms"


def dest_fx_issues(line: DestFxLine) -> tuple[FxIssue, ...]:
    if line.parsed is None:
        return (FxIssue(
            SEVERITY_FATAL,
            "Malformed dest_fx (expected type_vehicle_x_y_z with type "
            "death/megadeth/create/beam): the script file stops loading."),)
    return ()


# -- legacy FX vehicle catalog ----------------------------------------------

@dataclass(frozen=True)
class LegacyFxVehicle:
    """Fields of an FX vehicle used by the vanilla dest_fx simulation."""

    vehicle_id: int
    name: str = ""
    vp_dead: int = 0
    vp_megadeth: int = 0
    dead_visual: VisualRef = VisualRef()
    megadeth_visual: VisualRef = VisualRef()
    main_visuals: tuple[VisualRef, ...] = ()
    visual_scale: tuple[float, float, float] = (1.0, 1.0, 1.0)
    mass: float = 1.0
    airconst: float = 0.0
    maxrot: float = 0.0
    radius: float = 0.0
    scale_fx: ScaleFx | None = None
    scale_fx_text: str = ""
    dest_fx: tuple[DestFx, ...] = ()
    chain_fx: tuple[FxSpec, ...] = ()
    bruch_effects: tuple[FxSpec, ...] = ()
    source: str = ""
    sounds: dict = field(default_factory=dict)


def legacy_vehicle_from_values(vehicle_id: int, values: dict[str, str],
                               dest_values: list[str],
                               source: str = "") -> LegacyFxVehicle:
    def number(key: str, default: float) -> float:
        value = values.get(key)
        if value is None:
            return default
        parsed = _stof(value)
        return parsed if math.isfinite(parsed) else default

    scale_text = values.get("scale_fx", "")
    dests = tuple(
        dest for dest in (parse_dest_fx(value) for value in dest_values)
        if dest is not None)
    dead_vp = int(number("vp_dead", 4))
    megadeth_vp = int(number("vp_megadeth", 2))
    main_visuals = tuple(
        VisualRef(
            int(number(f"vp_{state}", default)),
            values.get(f"3ds_{state}", ""),
            values.get(f"base_{state}", ""))
        for state, default in (("normal", 0), ("fire", 1), ("wait", 3), ("genesis", 5)))
    dead_visual = VisualRef(
        dead_vp, values.get("3ds_dead", ""), values.get("base_dead", ""))
    megadeth_visual = VisualRef(
        megadeth_vp, values.get("3ds_megadeth", ""), values.get("base_megadeth", ""))
    return LegacyFxVehicle(
        vehicle_id=vehicle_id,
        name=values.get("name", ""),
        vp_dead=dead_vp,
        vp_megadeth=megadeth_vp,
        dead_visual=dead_visual,
        megadeth_visual=megadeth_visual,
        main_visuals=main_visuals,
        visual_scale=_positive_scale(values, ""),
        mass=number("mass", 1.0),
        airconst=number("airconst", 0.0),
        maxrot=number("maxrot", 0.0),
        radius=number("radius", 0.0),
        scale_fx=parse_scale_fx(scale_text) if scale_text else None,
        scale_fx_text=scale_text,
        dest_fx=dests,
        source=source,
        sounds=sound_specs(values, VEHICLE_SOUND_EVENTS),
    )


def _bruch_parts(block: FxBlock) -> tuple[FxSpec, ...]:
    rows = [(key, value) for _, key, value in block.rows() if key != "end"]
    values = dict(rows)
    physical_keys = {"vp_impact", "scale", "impact_energy", "impact_energy_radius",
                     "lifetime", "follow_carcass", "mass", "airconst", "force",
                     "maxrot", "radius"}
    effects = []
    if _stol(values.get("duration", ""))[0] > 0:
        lines = ["begin_fx", "mode = visual", "trigger = destroyed"]
        for key, value in rows:
            if key == "vp_model":
                frames = parse_int_list(value, allow_zero=True)
                if frames:
                    lines.extend(f"vp_model = {vp}" for vp in frames)
            elif (key not in physical_keys
                  and not key.startswith(_SOUND_PREFIXES)):
                lines.append(f"{key} = {value}")
        spec = interpret_block(FxBlock(lines + ["end"]), CONTEXT_VEHICLE)
        if spec.active:
            effects.append(spec)
    if any(key in physical_keys or key.startswith(_SOUND_PREFIXES) for key in values):
        lines = ["begin_fx", "mode = physical", "trigger = destroyed"]
        lines.extend(f"{key} = {value}" for key, value in rows
                     if key in physical_keys or key in {"vp_model", "3ds_model", "base_model", "tint"}
                     or key.startswith(_SOUND_PREFIXES))
        spec = interpret_block(FxBlock(lines + ["end"]), CONTEXT_VEHICLE)
        if spec.active:
            effects.append(spec)
    return tuple(effects)


def legacy_vehicle_from_text(vehicle_id: int, text: str,
                             source: str = "") -> LegacyFxVehicle:
    """Read the top-level fields of one ``new_vehicle`` body text."""

    values: dict[str, str] = {}
    dests: list[str] = []
    chain_fx: list[FxSpec] = []
    bruch_effects = ()
    lines = text.splitlines()
    depth = 0
    index = 0
    while index < len(lines):
        line = lines[index]
        token = _scope_token(line)
        if depth == 0 and token in ("begin_fx", "begin_effect"):
            block_lines = [line]
            block_depth = 1
            index += 1
            while index < len(lines) and block_depth > 0:
                nested_line = lines[index]
                nested_token = _scope_token(nested_line)
                block_lines.append(nested_line)
                if nested_token == "begin" or nested_token.startswith("begin_"):
                    block_depth += 1
                elif nested_token == "end":
                    block_depth -= 1
                index += 1
            block = FxBlock(block_lines)
            if token == "begin_effect":
                bruch_effects = _bruch_parts(block)
            else:
                spec = interpret_block(block, CONTEXT_VEHICLE)
                if spec.active:
                    chain_fx.append(spec)
            continue
        if token == "begin" or token.startswith("begin_"):
            depth += 1
            index += 1
            continue
        if token == "end":
            depth = max(0, depth - 1)
            index += 1
            continue
        if depth or not token:
            index += 1
            continue
        code = re.split(r";", line, maxsplit=1)[0]
        key, _sep, value = code.partition("=")
        key = key.strip().casefold()
        value = value.strip()
        if key in DEST_FX_KEYS:
            dests.append(value)
        elif key:
            values[key] = value
        index += 1
    vehicle = legacy_vehicle_from_values(vehicle_id, values, dests, source)
    return replace(vehicle, chain_fx=tuple(chain_fx), bruch_effects=bruch_effects)


# -- preview simulation -------------------------------------------------------

Matrix3 = tuple[tuple[float, float, float], ...]
IDENTITY: Matrix3 = ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))


def _mat_mul(a: Matrix3, b: Matrix3) -> Matrix3:
    return tuple(
        tuple(sum(a[row][k] * b[k][col] for k in range(3)) for col in range(3))
        for row in range(3))


def _rot_x(angle: float) -> Matrix3:
    c, s = math.cos(angle), math.sin(angle)
    return ((1.0, 0.0, 0.0), (0.0, c, s), (0.0, -s, c))


def _rot_y(angle: float) -> Matrix3:
    c, s = math.cos(angle), math.sin(angle)
    return ((c, 0.0, -s), (0.0, 1.0, 0.0), (s, 0.0, c))


def _rot_z(angle: float) -> Matrix3:
    c, s = math.cos(angle), math.sin(angle)
    return ((c, s, 0.0), (-s, c, 0.0), (0.0, 0.0, 1.0))


def spin_matrix(strength: tuple[float, float, float], age_ms: float) -> Matrix3:
    """World::Spin::BuildMatrix: one strength point = one turn per second."""

    radians_per_ms = 360.0 * 0.001 * math.pi / 180.0
    matrix = IDENTITY
    for value, builder in zip(strength, (_rot_x, _rot_y, _rot_z)):
        if value:
            matrix = _mat_mul(matrix, builder(value * age_ms * radians_per_ms))
    return matrix


def _random_rotation(rng: random.Random, enabled: bool) -> Matrix3:
    if not enabled:
        return IDENTITY
    full = 2.0 * math.pi
    return _mat_mul(_mat_mul(_rot_x(rng.uniform(0, full)),
                             _rot_y(rng.uniform(0, full))),
                    _rot_z(rng.uniform(0, full)))


def temporal_envelope(elapsed: float, total: float,
                      fade_in: float, fade_out: float) -> float:
    """World::ComputeTemporalEnvelope (fade_in/fade_out alpha factor)."""

    elapsed = max(0.0, elapsed)
    fade_in = max(0.0, fade_in)
    fade_out = max(0.0, fade_out)
    if total <= 0:
        if fade_in <= 0:
            return 1.0
        return max(0.0, min(1.0, elapsed / fade_in))
    fade_sum = fade_in + fade_out
    if fade_sum > total and fade_sum > 0:
        scale = total / fade_sum
        fade_in *= scale
        fade_out *= scale
    factor = 1.0
    if fade_in > 0 and elapsed < fade_in:
        factor = elapsed / fade_in
    if fade_out > 0 and elapsed > total - fade_out:
        factor = min(factor, (total - elapsed) / fade_out)
    return max(0.0, min(1.0, factor))


def visual_chain_state(spec: FxSpec, age_ms: float):
    """(visual index, size, alpha, spin matrix) of a visual chain at ``age``.

    Mirrors the chainFX branch of the transient VP update: one shared
    0..1 timeline, start -> mid at the half, mid -> end in the second half,
    and the VP list split into equal time slices.
    """

    t = 1.0 if spec.duration <= 0 else age_ms / spec.duration
    t = max(0.0, min(1.0, t))
    start = spec.start_size if math.isfinite(spec.start_size) and spec.start_size >= 0 else 0.0
    end = spec.end_size if math.isfinite(spec.end_size) and spec.end_size >= 0 else 0.0
    if spec.mid_size is not None:
        mid = spec.mid_size
        if t < 0.5:
            size = start + (mid - start) * (t * 2.0)
        else:
            size = mid + (end - mid) * ((t - 0.5) * 2.0)
    else:
        size = start + (end - start) * t
    count = len(spec.visuals)
    index = min(int(t * count), count - 1) if count else 0
    alpha = 1.0
    if spec.fade_in > 0 or spec.fade_out > 0:
        alpha = temporal_envelope(age_ms, spec.duration,
                                  spec.fade_in, spec.fade_out)
    return index, size, alpha, spin_matrix(spec.spin, age_ms)


@dataclass(frozen=True)
class PreviewItem:
    """One model to draw at the current preview time."""

    source: int                 # item index in the FxDocument, -1 = the unit
    kind: str                   # visual | physical | impact | legacy | ground_decal | decal_smoke | unit | decoration | tracer
    vp: int                     # VP id to draw (0 is usually a marker)
    position: tuple[float, float, float]
    rotation: Matrix3
    scale: tuple[float, float, float]
    alpha: float = 1.0
    tint: tuple[int, int, int, int] | None = None
    label: str = ""
    # External 3DS/BASE models, in engine priority; the VP is the fallback.
    external: tuple[str, ...] = ()
    # Drawn with additive blending (tracer glow).
    additive: bool = False
    # Ground decal only.
    texture: str = ""
    decal_size: tuple[float, float] = (0.0, 0.0)
    decal_edge_fade: float = 0.0
    vp_zero_valid: bool = False


@dataclass(frozen=True)
class PreviewTrack:
    """Timeline bar of one source item, for the timeline widget."""

    source: int
    label: str
    start: float
    end: float
    fade_in: float = 0.0
    fade_out: float = 0.0
    marks: tuple[float, ...] = ()
    approximate: bool = False


DAMAGE_AREA = "area"
DAMAGE_DIRECT = "direct"
DAMAGE_RATE = "rate"


@dataclass(frozen=True)
class DamageMark:
    """Damage of a weapon hit, drawn over the scene (not an engine object).

    ``area`` is the blast sphere (``radius``) with its damage at the center;
    ``direct`` is the damage of the hit itself, next to the impact point;
    ``rate`` is continuous damage per second (energy_per_second) next to the target.
    ``amount`` is already in the game's display scale (script value / 100).
    """

    kind: str
    position: tuple[float, float, float]
    start: float
    amount: float
    radius: float = 0.0


@dataclass(frozen=True)
class DamageSample:
    """A DamageMark at one preview time: ``alpha`` is the fade, ``age`` the ms since the hit."""

    mark: DamageMark
    alpha: float
    age: float


def damage_text(amount: float) -> str:
    """Damage number as the player sees it: no needless decimals (150, 12.5)."""

    return f"{amount:.2f}".rstrip("0").rstrip(".")


def damage_rate_text(amount: float) -> str:
    """Continuous damage per second as the HUD shows it: 50/s, 12.5/s."""

    return f"{damage_text(amount)}/s"


# -- visual look of the definition itself --------------------------------------
# Main-model tint/spin, weapon mesh tracer and particle_fx. They are plain
# top-level keys of the vehicle/weapon, not begin_fx blocks.


def top_level_values(text: str, start_line: int, end_line: int) -> dict[str, str]:
    """Last value of every top-level key of one definition (engine tokens)."""

    lines = text.splitlines()
    depth = 1
    values: dict[str, str] = {}
    for index in range(start_line + 1, min(end_line, len(lines))):
        token = _scope_token(lines[index])
        if token == "begin" or token.startswith("begin_"):
            depth += 1
        elif token == "end":
            depth -= 1
        elif depth == 1:
            tokens = engine_tokens(lines[index])
            if tokens:
                values[tokens[0].casefold()] = tokens[1]
    return values


# -- summaries ---------------------------------------------------------------

def block_summary(block: FxBlock, context: str) -> str:
    """Summarize authored model IDs and file names alongside effect settings."""

    spec = interpret_block(block, context)
    if spec.bruch_id:
        label = f"Bruch {spec.bruch_id}"
        return label if spec.count == (1, 1) else f"{label} · ×{format_range(*spec.count)}"
    mode = (block.value("mode") or MODE_VISUAL).casefold()
    parts = [mode.replace("_", " ").title()]
    rows = block.rows()
    model_values = [value for _, key, value in rows if key == "vp_model"]
    if mode == MODE_PHYSICAL:
        # The physical parser replaces its VP list when the key is repeated.
        models = parse_int_list(model_values[-1], allow_zero=True) if model_values else []
    else:
        # A visual block adds one VP per line, in animation order.
        models = [_stol(value)[0] for value in model_values]
    if models:
        parts.append(f"{len(models)} VP: {', '.join(map(str, models))}")

    for key, label in (("base_model", "BASE"), ("3ds_model", "3DS")):
        paths = [value for _, name, value in rows if name == key and value != "0"]
        if mode == MODE_PHYSICAL:
            paths = paths[-1:]
        for path in paths:
            filename = path.replace("\\", "/").rsplit("/", 1)[-1]
            parts.append(f"{label} {filename}")

    if mode == MODE_PHYSICAL:
        impacts = block.value("vp_impact")
        if impacts:
            parts.append(f"Impact VP: {impacts.replace('|', ', ')}")
    if spec.mode == MODE_VISUAL and spec.visuals:
        sizes = [format_number(spec.start_size)]
        if spec.mid_size is not None:
            sizes.append(format_number(spec.mid_size))
        sizes.append(format_number(spec.end_size))
        parts.append("→".join(sizes))
        parts.append(f"{spec.duration} ms")
    if spec.count != (1, 1):
        parts.append(f"×{format_range(*spec.count)}")
    return " · ".join(parts)


def dest_summary(line: DestFxLine,
                 catalog: dict[int, LegacyFxVehicle] | None = None) -> str:
    dest = line.parsed
    if dest is None:
        return "dest_fx (invalid)"
    vehicle = (catalog or {}).get(dest.vehicle_id)
    name = f" {vehicle.name}" if vehicle and vehicle.name else ""
    kind = "scale_fx" if vehicle and vehicle.scale_fx else "falling"
    detail = f" · {kind}" if vehicle else " · not in catalog"
    return (f"Vanilla {dest.kind} · vehicle {dest.vehicle_id}{name}{detail}")


# Lazy re-exports: these modules import this one, so a top-level import would be circular.
_LAZY_EXPORTS = {
    "CLUSTER_FLASH_MS": "entity_designer.fx_unit_look",
    "CLUSTER_FREE_FLIGHT_MS": "entity_designer.fx_unit_look",
    "CLUSTER_MAX_FLIGHT_MS": "entity_designer.fx_unit_look",
    "CLUSTER_PREVIEW_LIMIT": "entity_designer.fx_unit_look",
    "ClusterSpec": "entity_designer.fx_unit_look",
    "DEBUFF_PREVIEW_MS": "entity_designer.fx_unit_look",
    "DEBUFF_UNIT_SIZE": "entity_designer.fx_unit_look",
    "DECORATION_PERIODIC_PREVIEW_MAX_MS": "entity_designer.fx_unit_look",
    "DECORATION_PERIODIC_PREVIEW_MIN_MS": "entity_designer.fx_unit_look",
    "DECORATION_PERSISTENT_PREVIEW_MS": "entity_designer.fx_unit_look",
    "DEFAULT_FLIGHT_ALTITUDE": "entity_designer.fx_unit_look",
    "DEFAULT_PROJECTILE_ALTITUDE": "entity_designer.fx_preview_sim",
    "DELAY_PREVIEW_MAX_MS": "entity_designer.fx_unit_look",
    "DebuffSpec": "entity_designer.fx_unit_look",
    "FLYING_MODELS": "entity_designer.fx_unit_look",
    "FOLLOW_MIN_RADIUS": "entity_designer.fx_unit_look",
    "KAMIKAZE_PAYLOAD_TRIGGER": "entity_designer.fx_preview_sim",
    "MotionSpec": "entity_designer.fx_unit_look",
    "PLASMA_PREVIEW_MS": "entity_designer.fx_unit_look",
    "PLASMA_SCALE": "entity_designer.fx_unit_look",
    "PreviewSimulation": "entity_designer.fx_preview_sim",
    "SEQUENCE_PREROLL_MS": "entity_designer.fx_preview_sim",
    "SEQUENCE_TRIGGER": "entity_designer.fx_preview_sim",
    "UnitPhases": "entity_designer.fx_unit_look",
    "WEAPON_FLIGHT_MS": "entity_designer.fx_preview_sim",
    "WEAPON_HIT_GROUND": "entity_designer.fx_preview_sim",
    "WEAPON_HIT_GROUND_NO_CLUSTER": "entity_designer.fx_preview_sim",
    "WEAPON_HIT_UNIT": "entity_designer.fx_preview_sim",
    "WEAPON_LAUNCH_HEIGHT": "entity_designer.fx_preview_sim",
    "WHITE": "entity_designer.fx_unit_look",
    "WeaponDef": "entity_designer.fx_unit_look",
    "_Flight": "entity_designer.fx_unit_look",
    "_path_position": "entity_designer.fx_unit_look",
    "_screen_fx_strength": "entity_designer.fx_preview_sim",
    "_shake_strength": "entity_designer.fx_preview_sim",
    "_spin_strength": "entity_designer.fx_unit_look",
    "_tint_value": "entity_designer.fx_unit_look",
    "cluster_chain": "entity_designer.fx_unit_look",
    "debuff_profiles_from_text": "entity_designer.fx_unit_look",
    "parse_cluster": "entity_designer.fx_unit_look",
    "parse_decoration": "entity_designer.fx_unit_look",
    "parse_laser": "entity_designer.fx_unit_look",
    "parse_motion": "entity_designer.fx_unit_look",
    "parse_tracer": "entity_designer.fx_unit_look",
    "resolved_debuff_id": "entity_designer.fx_unit_look",
    "unit_look": "entity_designer.fx_unit_look",
    "weapon_def_from_text": "entity_designer.fx_unit_look",
    "weapon_vps": "entity_designer.fx_unit_look",
}


def __getattr__(name: str):
    module = _LAZY_EXPORTS.get(name)
    if module is None:
        raise AttributeError(f"module {__name__!r} has no attribute {name!r}")
    import importlib

    return getattr(importlib.import_module(module), name)
