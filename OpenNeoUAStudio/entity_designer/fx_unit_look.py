"""Weapon and unit look specs read from scripts: tracers, decorations, motion, clusters, debuffs, lasers, weapon definitions and unit phases."""

from __future__ import annotations

import math
import re
from dataclasses import dataclass, field, replace
from entity_designer import crater_preview, decal_smoke
from entity_designer.fx_values import (
    MAX_COUNT as MAX_COUNT,
    _disable_genesis_value as _disable_genesis_value,
    _full_float as _full_float,
    _non_negative_int as _non_negative_int,
    _positive_scale as _positive_scale,
    _stof as _stof,
    _stol as _stol,
    debuff_link as debuff_link,
    parse_float_range as parse_float_range,
    parse_int_list as parse_int_list,
    parse_int_range as parse_int_range,
    parse_tint as parse_tint,
    script_int as script_int,
    split_tuple as split_tuple,
)
from studio.formats.script_numbers import parse_bool
from studio.rendering.particles import _rotate_vector
from entity_designer.destruction_fx import (
    BLAST_RADIUS_MAX,
    CONTEXT_WEAPON,
    FxBlock,
    FxDocument,
    IDENTITY,
    LegacyFxVehicle,
    Matrix3,
    SPIN_MAX,
    SoundSpec,
    VEHICLE_SOUND_EVENTS,
    VisualRef,
    WEAPON_SOUND_EVENTS,
    _mat_mul,
    _rot_x,
    _scope_token,
    extract_fx_document,
    interpret_block,
    sound_specs,
    spin_matrix,
    top_level_values,
)


Tint = tuple[int, int, int, int]


WHITE: Tint = (255, 255, 255, 255)


DECORATION_PERIODIC = "periodic"


DECORATION_PERSISTENT = "persistent"


# Preview windows that let slow decorations show up before the unit dies.
DECORATION_PERSISTENT_PREVIEW_MS = 1500.0


DECORATION_PERIODIC_PREVIEW_MAX_MS = 12000.0


DECORATION_PERIODIC_PREVIEW_MIN_MS = 1200.0


# Death plasma (genesis VP) left by a destroyed vehicle: it lasts 70% of the
# vehicle energy, clamped to 10..25 s, and the preview plays its first part.
PLASMA_SCALE = 0.75


PLASMA_MIN_MS = 10000.0


PLASMA_MAX_MS = 25000.0


PLASMA_PREVIEW_MS = 6000.0


# Smallest radius the follow camera frames, so tiny or empty projectile
# models (DUMMY, tracer-only weapons) do not zoom the scene to a point.
FOLLOW_MIN_RADIUS = 80.0


def _tint_value(values: dict[str, str], key: str, default: Tint) -> Tint:
    """Absent key keeps ``default``; a malformed value is neutral white."""

    text = values.get(key)
    if text is None:
        return default
    return parse_tint(text) or WHITE


def _spin_strength(values: dict[str, str], prefix: str) -> tuple[float, float, float]:
    """ParseVPSpinParam: Spin::ClampStrength, 0..10."""

    parts = split_tuple(values.get(f"{prefix}spin_xyz"), 3)
    if parts is None:
        return (0.0, 0.0, 0.0)
    result = []
    for text in parts:
        value = _stof(text)
        result.append(max(0.0, min(SPIN_MAX, value)) if math.isfinite(value) else 0.0)
    return tuple(result)


@dataclass(frozen=True)
class TracerSpec:
    """tracer_* of a weapon (TWeaponTracerConfig)."""

    mesh: str
    tint: Tint = (255, 210, 80, 180)
    tint_head: Tint | None = None
    tint_tail: Tint | None = None
    size_x: float = 3.0
    size_y: float = 3.0
    size_z: float = 300.0
    pos: tuple[float, float, float] = (0.0, 0.0, 0.0)
    head_size: float | None = None
    tail_size: float | None = None
    glow_rate: float = 0.0
    pulse_rate: float = 0.0
    pulse_speed: float = 0.0
    noise_rate: float = 0.0


def parse_tracer(values: dict[str, str], prefix: str = "tracer_") -> TracerSpec | None:
    """Tracer the engine would start (ConfigureWeaponTracer), else None."""

    if not values.get(prefix + "3ds"):
        return None

    def bounded(text: str | None, maximum: float, default: float) -> float:
        if text is None:
            return default
        value = _full_float(text)
        if value is None or value <= 0:
            return 0.0
        return min(value, maximum)

    def non_negative(key: str, maximum: float, default: float | None) -> float | None:
        text = values.get(prefix + key)
        value = _full_float(text) if text is not None else None
        if value is None or value < 0:
            return default
        return min(value, maximum)

    def signed(text: str) -> float:
        value = _full_float(text)
        return 0.0 if value is None else max(-6000.0, min(6000.0, value))

    # size_xyz / pos_xyz are x|y|z; a malformed tuple keeps the engine defaults.
    size_parts = split_tuple(values.get(prefix + "size_xyz"), 3) or (None, None, None)
    pos_parts = split_tuple(values.get(prefix + "pos_xyz"), 3) or ("", "", "")
    size_x = bounded(size_parts[0], 100.0, 3.0)
    size_z = bounded(size_parts[2], 6000.0, 300.0)
    tint = _tint_value(values, prefix + "tint", (255, 210, 80, 180))
    size_y_value = _full_float(size_parts[1]) if size_parts[1] is not None else None
    size_y = (None if size_y_value is None or size_y_value < 0
              else min(size_y_value, 100.0))
    if size_z <= 0.01 or size_x <= 0.01 or tint[3] <= 0:
        return None
    return TracerSpec(
        mesh=values[prefix + "3ds"], tint=tint,
        tint_head=(_tint_value(values, prefix + "head_tint", WHITE)
                   if prefix + "head_tint" in values else None),
        tint_tail=(_tint_value(values, prefix + "tail_tint", WHITE)
                   if prefix + "tail_tint" in values else None),
        size_x=size_x, size_y=size_x if size_y is None else size_y,
        size_z=size_z,
        pos=tuple(signed(part) for part in pos_parts),
        head_size=non_negative("head_size", 100.0, None),
        tail_size=non_negative("tail_size", 100.0, None),
        glow_rate=non_negative("glow_rate", 10.0, 0.0),
        pulse_rate=non_negative("pulse_rate", 10.0, 0.0),
        pulse_speed=non_negative("pulse_speed", 10.0, 0.0),
        noise_rate=non_negative("noise_rate", 10.0, 0.0))


@dataclass(frozen=True)
class DecorationSpec:
    """particle_fx_* of a vehicle or weapon (TParticleFXConfig)."""

    visual: VisualRef
    mode: str = DECORATION_PERIODIC
    interval: tuple[int, int] = (0, 0)
    count: tuple[int, int] = (0, 0)
    duration: tuple[int, int] = (1000, 1000)
    random_pos: float = 0.0
    offset: tuple[float, float, float] = (0.0, 0.0, 0.0)
    scale: tuple[float, float, float] = (1.0, 1.0, 1.0)
    spin: tuple[float, float, float] = (0.0, 0.0, 0.0)
    tint: Tint = WHITE
    fade_in: int = 0
    fade_out: int = 0
    trail_tint: Tint = WHITE
    trail_scale: tuple[float, float, float] = (1.0, 1.0, 1.0)
    trail_fade_in: int = 0
    trail_fade_out: int = 0

    @property
    def persistent(self) -> bool:
        return self.mode == DECORATION_PERSISTENT

    @property
    def spawns(self) -> bool:
        """Periodic mode needs a positive interval and count (engine rule)."""

        return self.persistent or (min(self.interval) > 0 and min(self.count) > 0)


def parse_decoration(values: dict[str, str]) -> DecorationSpec | None:
    """Particle FX the engine would spawn in periodic/persistent mode, else None."""

    vp = _non_negative_int(values.get("particle_fx_vp"))
    mesh = values.get("particle_fx_3ds", "")
    base = values.get("particle_fx_base", "")
    if vp <= 0 and not mesh and not base:
        return None

    def int_range(key: str, clamp: int | None) -> tuple[int, int]:
        parsed = parse_int_range(values.get(key, ""))
        if parsed is None:
            return (0, 0)
        if clamp is not None:
            parsed = tuple(max(0, min(clamp, value)) for value in parsed)
        return parsed

    def vector(key: str) -> tuple[float, float, float]:
        parts = split_tuple(values.get(key), 3)
        if parts is None:
            return (0.0, 0.0, 0.0)
        return tuple(_stof(part) for part in parts)

    def fades(key: str) -> tuple[int, int]:
        parts = split_tuple(values.get(key), 2)
        if parts is None:
            return (0, 0)
        return (_non_negative_int(parts[0]), _non_negative_int(parts[1]))

    fade = fades("particle_fx_fade_inout")
    trail_fade = fades("particle_fx_vp_trail_fade_inout")

    raw_offset = values.get("particle_fx_random_max_offset", "0").strip()
    random_pos = 0.0 if raw_offset.endswith("%") else _stof(raw_offset)
    dur_range = parse_int_range(values.get("particle_fx_duration", ""))
    duration = (max(1, dur_range[0]), max(1, dur_range[1])) if dur_range else (1000, 1000)
    mode_val = values.get("particle_fx_mode", "").casefold()
    if mode_val == "rise":
        return None
    return DecorationSpec(
        visual=VisualRef(vp=vp, mesh3ds=mesh, base_path=base),
        mode=(DECORATION_PERSISTENT
              if mode_val == "persistent"
              else DECORATION_PERIODIC),
        interval=int_range("particle_fx_interval", None),
        count=int_range("particle_fx_count", MAX_COUNT),
        duration=duration,
        random_pos=random_pos if math.isfinite(random_pos) and random_pos > 0 else 0.0,
        offset=vector("particle_fx_offset_xyz"),
        scale=_positive_scale(values, "particle_fx_"),
        spin=_spin_strength(values, "particle_fx_"),
        tint=_tint_value(values, "particle_fx_tint", WHITE),
        fade_in=fade[0],
        fade_out=fade[1],
        trail_tint=_tint_value(values, "particle_fx_vp_trail_tint", WHITE),
        trail_scale=_positive_scale(values, "particle_fx_vp_trail_"),
        trail_fade_in=trail_fade[0],
        trail_fade_out=trail_fade[1])


def parse_particle_rise(
    values: dict[str, str],
) -> tuple[decal_smoke.SmokeSpec, tuple[float, float, float]] | None:
    """Particle FX the engine would emit in ``rise`` mode, plus local offset."""

    if values.get("particle_fx_mode", "").casefold() != decal_smoke.MODE_RISE:
        return None
    vp = _non_negative_int(values.get("particle_fx_vp"))
    raw_3ds = values.get("particle_fx_3ds", "").strip()
    mesh = "" if raw_3ds == "0" else raw_3ds
    raw_base = values.get("particle_fx_base", "").strip()
    base = "" if raw_base == "0" else raw_base
    if vp <= 0 and not mesh and not base:
        return None

    defaults = decal_smoke.SmokeSpec()

    def bounded_int_range(key: str, low: int, high: int,
                          default: tuple[int, int]) -> tuple[int, int]:
        parsed = parse_int_range(values.get(key, ""))
        if parsed is None:
            return default
        a = max(low, min(high, parsed[0]))
        b = max(low, min(high, parsed[1]))
        return (a, max(a, b))

    def bounded_float(key: str, low: float, high: float, default: float) -> float:
        val = _full_float(values.get(key, "").strip())
        return max(low, min(high, val)) if val is not None else default

    fade_parts = split_tuple(values.get("particle_fx_fade_inout"), 2)
    fade = ((_non_negative_int(fade_parts[0]), _non_negative_int(fade_parts[1]))
            if fade_parts is not None else (defaults.fade_in, defaults.fade_out))

    size_parsed = parse_float_range(values.get("particle_fx_size", ""))
    if size_parsed and all(math.isfinite(x) and x > 0.0 for x in size_parsed):
        size = (max(0.5, min(200.0, size_parsed[0])),
                max(0.5, min(200.0, size_parsed[1])))
    else:
        size = defaults.size

    offset_parts = split_tuple(values.get("particle_fx_offset_xyz"), 3)
    offset = (tuple(_stof(part) for part in offset_parts)
              if offset_parts is not None else (0.0, 0.0, 0.0))

    raw_spread = values.get("particle_fx_random_max_offset", "").strip()
    if not raw_spread:
        spread = 100.0
    elif raw_spread.endswith("%"):
        val = _full_float(raw_spread[:-1].rstrip())
        spread = max(0.0, min(100.0, val)) if val is not None else 100.0
    else:
        val = _full_float(raw_spread)
        spread = max(0.0, val) if val is not None else 0.0

    tint_val = _tint_value(values, "particle_fx_tint", defaults.tint)
    chance_val = _non_negative_int(values.get("particle_fx_chance"), defaults.chance)
    chance_val = max(0, min(100, chance_val))

    spec = decal_smoke.SmokeSpec(
        enabled=True,
        mesh3ds=mesh,
        base_model=base,
        mode=decal_smoke.MODE_RISE,
        pulse_vp=vp,
        chance=chance_val,
        active_time=bounded_int_range("particle_fx_active_time", 0, 3600000, (0, 0)),
        retrigger=bounded_int_range("particle_fx_retrigger_interval", 0, 3600000, (0, 0)),
        fade_in=fade[0],
        fade_out=fade[1],
        count=bounded_int_range("particle_fx_count", 0, decal_smoke.MAX_PUFFS, defaults.count),
        size=size,
        growth=bounded_float("particle_fx_growth", 1.0, 10.0, defaults.growth),
        rise_speed=bounded_float("particle_fx_rise_speed", 0.0, 200.0, defaults.rise_speed),
        puff_time=bounded_int_range("particle_fx_duration", 200, 60000, defaults.puff_time),
        drift=bounded_float("particle_fx_drift", 0.0, 300.0, defaults.drift),
        spread=spread,
        intensity=bounded_float("particle_fx_intensity", 0.0, 300.0, defaults.intensity),
        tint=tint_val,
    )
    return (spec, offset)


def _manual_decal_size(value):
    size=parse_float_range(value)
    return size if size and all(math.isfinite(n) and 0<=n<=12000 for n in size) else (0.0,0.0)


def _blast_radius(value: str | None) -> float:
    """blast_radius as the engine reads it: finite, 0..BLAST_RADIUS_MAX, else 0."""

    radius = _stof(value) if value else 0.0
    return radius if math.isfinite(radius) and 0.0 < radius <= BLAST_RADIUS_MAX else 0.0


# ypagun::UsesContinuousRotation: these gun types turn around their own axis
# all the time, at maxrot radians per second (engine default for vehicles).
TURNING_GUN_TYPES = ("radar", "spawner")
VEHICLE_DEFAULT_MAXROT = 0.8


def _gun_turn(values: dict[str, str], *, weapon: bool) -> float:
    if (weapon or values.get("model", "").strip().casefold() != "gun"
            or values.get("gun_type", "").strip().casefold() not in TURNING_GUN_TYPES):
        return 0.0
    speed = _stof(values["maxrot"]) if "maxrot" in values else VEHICLE_DEFAULT_MAXROT
    return speed if math.isfinite(speed) and speed > 0.0 else 0.0


def _energy_per_second(values: dict[str, str]) -> float:
    value = _stof(values.get("energy_per_second", "0"))
    return min(100000000.0, value) if math.isfinite(value) and value > 0.0 else 0.0


def unit_look(values: dict[str, str], *, weapon: bool) -> dict:
    """UnitPhases keyword values read from the top-level keys of a definition."""

    vertical_barrage = (weapon and values.get("model", "").casefold() == "artillery_shell"
                        and values.get("artillery_shell_mode", "").casefold() == "vertical_barrage")
    transfer_fade = (0, 0)
    if vertical_barrage:
        parts = split_tuple(values.get("artillery_shell_transfer_fade_inout"), 2)
        if parts is not None:
            parsed = [_stol(part) for part in parts]
            if all(used == len(part) and 0 <= value <= 32767
                   for (value, used), part in zip(parsed, parts)):
                transfer_fade = parsed[0][0], parsed[1][0]

    return {
        "tint": parse_tint(values["tint"]) if "tint" in values else None,
        "spin": _spin_strength(values, ""),
        "turn": _gun_turn(values, weapon=weapon),
        "trail_tint": (parse_tint(values["vp_trail_tint"])
                       if weapon and "vp_trail_tint" in values else None),
        "trail_scale": (_positive_scale(values, "vp_trail_")
                        if weapon else (1.0, 1.0, 1.0)),
        "tracer": parse_tracer(values) if weapon else None,
        "decoration": parse_decoration(values),
        "particle_rise": parse_particle_rise(values),
        # Projectiles never leave plasma; vehicles do (vp_genesis defaults to 5).
        "sounds": sound_specs(
            values, WEAPON_SOUND_EVENTS if weapon else VEHICLE_SOUND_EVENTS),
        "motion": parse_motion(values) if weapon else None,
        "cluster": parse_cluster(values) if weapon else None,
        "laser": parse_laser(values) if weapon else None,
        "delay_time": (_non_negative_int(values.get("delay_time"))
                       if weapon else 0),
        "debuff_id": debuff_link(values.get("debuff_id"), -1)[0] if weapon else -1,
        "debuff_name": debuff_link(values.get("debuff_id"), -1)[1] if weapon else "",
        "delay_debuff_id": (script_int(values.get("delay_time_debuff_id"), -1)
                            if weapon else -1),
        "blast_debuff_id": (max(0, debuff_link(values.get("blast_debuff_id"), 0)[0])
                            if weapon else 0),
        "blast_debuff_name": (debuff_link(values.get("blast_debuff_id"), 0)[1]
                              if weapon else ""),
        # Vertical barrage rounds fall from the configured vertical height.
        "fixed_speed": (_stof(values.get("artillery_shell_speed", "0"))
                        if vertical_barrage else 0.0),
        "artillery_transfer_fade": transfer_fade,
        # An airburst artillery shell never marks the ground (TWeapProto::LeavesGroundMarks).
        "ground_marks": not (weapon and values.get("model", "").casefold() == "artillery_shell"
                             and parse_bool(values.get("artillery_shell_airburst", "1")) is True),
        "start_speed": max(0.0, _stof(values.get("start_speed", "0"))),
        "genesis": VisualRef() if weapon else VisualRef(
            vp=script_int(values.get("vp_genesis"), 5),
            mesh3ds=values.get("3ds_genesis", ""),
            base_path=values.get("base_genesis", "")),
        "energy": max(0.0, _stof(values.get("energy", "0"))),
        "energy_per_second": _energy_per_second(values) if weapon else 0.0,
        "blast_energy": (max(0, min(100000000, script_int(values.get("blast_energy"), 0)))
                         if weapon else 0),
        "blast_radius": (_blast_radius(values.get("blast_radius")) if weapon else 0.0),
        "maxrot": _stof(values.get("maxrot", "0")),
        "ground_decal_id": (lambda decal_id: decal_id if decal_id >= 0 else -1)(
            script_int(values.get("ground_decal_id"), -1)),
        # The unit's own size, written in its script; a bad value is ignored.
        "decal_size": _manual_decal_size(values.get("ground_decal_size", "0_0")),
        "crater": crater_preview.config_from_values(values),
        "disable_genesis": ("" if weapon
                            else _disable_genesis_value(values.get("disable_genesis", ""))),
        "air_dead": (not weapon) and parse_bool(values.get("air_dead", "")) is True,
    }


@dataclass(frozen=True)
class MotionSpec:
    """Render-only chaos motion of a projectile (chaos_*)."""

    kind: str          # "chaos"
    rate: float        # random targets per second
    radius: float
    # Chaos picks its random targets from a per-projectile seed.
    seed: int = 0x9E3779B9 ^ 1

    def offset(self, age_ms: float) -> tuple[float, float, float]:
        """Local X/Y offset from the flight line (Z is the forward axis)."""

        age = max(age_ms, 0.0)
        motion = age * 0.001 * self.rate
        segment = math.floor(motion)
        fraction = motion - segment
        smooth = fraction * fraction * (3.0 - 2.0 * fraction)
        current = self._target(int(segment))
        following = self._target(int(segment) + 1)
        return tuple(a + (b - a) * smooth for a, b in zip(current, following))

    def _target(self, segment: int) -> tuple[float, float, float]:
        mask = 0xFFFFFFFF

        def unit(value: int) -> float:
            value &= mask
            value ^= value >> 16
            value = (value * 0x7FEB352D) & mask
            value ^= value >> 15
            value = (value * 0x846CA68B) & mask
            value ^= value >> 16
            return (value & 0x00FFFFFF) / 16777215.0

        seed = self.seed ^ ((segment * 0x85EBCA6B) & mask)
        angle = unit(seed ^ 0xA341316C) * 2.0 * math.pi
        radius = self.radius * math.sqrt(unit(seed ^ 0xC8013EA4))
        return (math.cos(angle) * radius, math.sin(angle) * radius, 0.0)

    def tilt(self, age_ms: float, speed: float) -> Matrix3:
        """Model rotation that follows the rendered curve.

        ``speed`` is the projectile speed in units per second.
        """

        now, later = self.offset(age_ms), self.offset(age_ms + 1.0)
        velocity = tuple((b - a) * 1000.0 for a, b in zip(now, later))
        tangent = (velocity[0], velocity[1], speed + velocity[2])
        length = math.sqrt(sum(value * value for value in tangent))
        rotation = IDENTITY
        if length > 1e-6:
            tangent = tuple(value / length for value in tangent)
            axis = (-tangent[1], tangent[0], 0.0)            # z x tangent
            sine = math.sqrt(axis[0] ** 2 + axis[1] ** 2)
            if sine > 1e-6:
                rotation = _axis_rotation(
                    tuple(value / sine for value in axis), math.atan2(sine, tangent[2]))
            elif tangent[2] < 0:
                rotation = _rot_x(math.pi)
        return rotation


def _axis_rotation(axis, angle: float) -> Matrix3:
    """Rodrigues rotation of ``angle`` radians around a unit ``axis``."""

    x, y, z = axis
    c, s = math.cos(angle), math.sin(angle)
    k = 1.0 - c
    return ((c + x * x * k, x * y * k - z * s, x * z * k + y * s),
            (y * x * k + z * s, c + y * y * k, y * z * k - x * s),
            (z * x * k - y * s, z * y * k + x * s, c + z * z * k))


def parse_motion(values: dict[str, str]) -> MotionSpec | None:
    """Chaos motion the engine would apply, else None."""

    def strength(key: str) -> float:
        value = _stof(values.get(key, "0"))
        return max(0.0, min(SPIN_MAX, value)) if math.isfinite(value) else 0.0

    def radius(key: str) -> float:
        value = _stof(values.get(key, "0"))
        return min(value, 1000.0) if math.isfinite(value) and value > 0 else 0.0

    if strength("chaos_factor") > 0 and radius("chaos_radius") > 0:
        return MotionSpec("chaos", strength("chaos_factor"), radius("chaos_radius"))
    return None


@dataclass(frozen=True)
class _Flight:
    """Where a projectile (or a unit phase) is and how it is oriented in time."""

    path: list
    heading: Matrix3 = IDENTITY
    motion: MotionSpec | None = None
    speed: float = 0.0               # units per second, for the motion tilt
    frozen_at: float | None = None   # the visual motion stops at impact
    fade_in: int = 0

    def pose(self, time_ms: float):
        """(position, rotation) with the chaos motion applied."""

        base = _path_position(self.path, time_ms)
        if self.motion is None:
            return base, self.heading
        age = self.frozen_at if self.frozen_at is not None else time_ms
        offset = _rotate_vector(self.heading, self.motion.offset(age))
        rotation = _mat_mul(self.heading, self.motion.tilt(age, self.speed))
        return tuple(b + o for b, o in zip(base, offset)), rotation


@dataclass(frozen=True)
class ClusterSpec:
    """cluster_* of a weapon: it splits into ``weapon_id`` projectiles."""

    weapon_id: int
    count: tuple[int, int]
    # > 0: split after this many ms of flight; 0: split when it hits something.
    trigger_time: int = 0
    # How many split levels the children may add (0 = one split only).
    generations: int = 0
    horizontal: tuple[float, float] | None = None
    vertical: tuple[float, float] | None = None
    spread: tuple[float, float] = (0.0, 0.0)
    visual: VisualRef = VisualRef()
    sound: SoundSpec | None = None


CLUSTER_MAX_COUNT = 64


# The preview shows at most this many projectiles born from clusters.
CLUSTER_PREVIEW_LIMIT = 160


# A child that never reaches the ground is followed this long.
CLUSTER_FREE_FLIGHT_MS = 700.0


CLUSTER_MAX_FLIGHT_MS = 3000.0


# cluster_vp / 3ds / base is a transient visual of this length at the split.
CLUSTER_FLASH_MS = 1000.0


def parse_cluster(values: dict[str, str]) -> ClusterSpec | None:
    """The cluster the engine would split into (TryClusterSplit), else None."""

    count = parse_int_range(values.get("cluster_count", ""))
    weapon_id = script_int(values.get("cluster_weapon_id"))
    if count is None or min(count) < 1 or weapon_id <= 0:
        return None
    trigger_text = str(values.get("cluster_trigger_type", "")).strip().casefold()
    trigger_ms = (int(trigger_text[5:]) if trigger_text.startswith("time_")
                  and trigger_text[5:].isdigit() else 0)
    return ClusterSpec(
        weapon_id=weapon_id,
        count=tuple(min(CLUSTER_MAX_COUNT, value) for value in count),
        trigger_time=trigger_ms,
        generations=_non_negative_int(values.get("cluster_generations")),
        horizontal=parse_float_range(values.get("cluster_horizontal_angle", "")),
        vertical=parse_float_range(values.get("cluster_vertical_angle", "")),
        spread=tuple(max(0.0, _stof(part))
                     for part in (split_tuple(values.get("cluster_spread_xy"), 2)
                                  or ("0", "0"))),
        visual=VisualRef(vp=_non_negative_int(values.get("cluster_vp")),
                         mesh3ds=values.get("cluster_3ds", ""),
                         base_path=values.get("cluster_base", "")),
        sound=(lambda spec: None if spec is None else replace(
            spec, volume=spec.volume or 120))(
            sound_specs(values, ("cluster",)).get("cluster")))


@dataclass(frozen=True)
class DebuffSpec:
    """The visual side of a ``new_debuff`` profile hit units show."""

    debuff_id: int
    name: str = ""
    vps: tuple[int, ...] = ()
    mesh3ds: str = ""
    mesh_base: str = ""
    tint: Tint = WHITE
    trail_tint: Tint | None = None
    scale: float = 1.0
    max_offset: float = 0.0
    offset_percent: bool = False
    tick_time: int = 0
    duration: int = 0
    sound: SoundSpec | None = None


# Size the preview assumes for a hit unit when a debuff offset is a percentage.
DEBUFF_UNIT_SIZE = 60.0


DEBUFF_PREVIEW_MS = 5000.0


DELAY_PREVIEW_MAX_MS = 8000.0


def parse_debuff(debuff_id: int, values: dict[str, str]) -> DebuffSpec:
    """The visual and sound values of one debuff profile."""

    def pick(engine_key: str, legacy_key: str, default: str = "") -> str:
        if engine_key in values:
            return values[engine_key]
        return values.get(legacy_key, default)

    def tint_of(engine_key: str, legacy_key: str, default: Tint) -> Tint:
        if engine_key in values:
            return parse_tint(values[engine_key]) or WHITE
        return _tint_value(values, legacy_key, default)

    vps = parse_int_list(pick("vp", "debuff_vp"), allow_zero=False) or []
    offset_text = pick("random_max_offset", "debuff_random_max_offset")
    percent = offset_text.endswith("%")
    offset = _stof(offset_text.rstrip("%")) if offset_text else 0.0
    scale = _stof(pick("scale", "debuff_scale", "1"))
    sound_values = dict(values)
    for engine_key, legacy_key in (
        ("snd_sample", "snd_debuff_sample"),
        ("snd_pitch", "snd_debuff_pitch"),
        ("snd_volume", "snd_debuff_volume"),
        ("snd_fade_inout", "snd_debuff_fade_inout"),
        ("pal_slot", "pal_debuff_slot"),
        ("pal_mag0", "pal_debuff_mag0"),
        ("pal_mag1", "pal_debuff_mag1"),
        ("pal_time", "pal_debuff_time"),
        ("pal_fade_inout", "pal_debuff_fade_inout"),
        ("shk_slot", "shk_debuff_slot"),
        ("shk_mag0", "shk_debuff_mag0"),
        ("shk_mag1", "shk_debuff_mag1"),
        ("shk_time", "shk_debuff_time"),
        ("shk_fade_inout", "shk_debuff_fade_inout"),
        ("shk_mute", "shk_debuff_mute"),
        ("shk_x", "shk_debuff_x"),
        ("shk_y", "shk_debuff_y"),
        ("shk_z", "shk_debuff_z"),
    ):
        if engine_key in values:
            sound_values[legacy_key] = values[engine_key]
    return DebuffSpec(
        debuff_id=debuff_id, name=values.get("name", ""), vps=tuple(vps),
        mesh3ds=pick("3ds", "debuff_3ds"),
        mesh_base=pick("base", "debuff_base"),
        tint=tint_of("tint", "debuff_tint", WHITE),
        trail_tint=(tint_of("vp_trail_tint", "debuff_vp_trail_tint", WHITE)
                    if "vp_trail_tint" in values or "debuff_vp_trail_tint" in values
                    else None),
        scale=scale if math.isfinite(scale) and scale > 0 else 1.0,
        max_offset=max(0.0, offset) if math.isfinite(offset) else 0.0,
        offset_percent=percent,
        tick_time=_non_negative_int(pick("tick_time", "debuff_tick_time")),
        duration=_non_negative_int(pick("duration", "debuff_duration")),
        sound=sound_specs(sound_values, ("debuff",)).get("debuff"))


def resolved_debuff_id(number: int, name: str, debuffs: dict[int, DebuffSpec]) -> int:
    """Profile ID of a debuff link. Names ignore case and the lowest ID wins."""

    if not name:
        return number
    for debuff_id in sorted(debuffs):
        if debuffs[debuff_id].name.casefold() == name.casefold():
            return debuff_id
    return -1


def debuff_profiles_from_text(text: str) -> dict[int, DebuffSpec]:
    """Every ``new_debuff N ... end`` profile of a script text."""

    profiles: dict[int, DebuffSpec] = {}
    lines = text.splitlines()
    index = 0
    while index < len(lines):
        match = re.match(r"\s*new_debuff\s+(\d+)", lines[index], re.IGNORECASE)
        if match is None:
            index += 1
            continue
        depth, cursor = 1, index + 1
        while cursor < len(lines) and depth:
            token = _scope_token(lines[cursor])
            if token == "begin" or token.startswith("begin_"):
                depth += 1
            elif token == "end":
                depth -= 1
            cursor += 1
        end_line = cursor - 1 if depth == 0 else len(lines)
        profiles[int(match[1])] = parse_debuff(
            int(match[1]), top_level_values(text, index, end_line))
        index = cursor
    return profiles


@dataclass(frozen=True)
class LaserSpec:
    """model = laser: the beam is drawn instead of a flying projectile."""

    spacing: float = 40.0
    fade_in: float = 0.0
    fade_out: float = 0.0


def parse_laser(values: dict[str, str]) -> LaserSpec | None:
    if values.get("model", "").casefold() != "laser":
        return None
    parts = split_tuple(values.get("laser_fade_inout"), 2)
    fades = tuple(_full_float(part) for part in parts) if parts else (0.0, 0.0)
    if any(value is None or not math.isfinite(value) or value < 0 for value in fades):
        fades = (0.0, 0.0)
    fades = tuple(min(50000.0, value) for value in fades)
    spacing = _stof(values.get("laser_spacing", "40"))
    return LaserSpec(
        spacing=min(max(spacing, 20.0), 500.0) if math.isfinite(spacing) and spacing > 0 else 40.0,
        fade_in=fades[0], fade_out=fades[1])


@dataclass(frozen=True)
class WeaponDef:
    """Another weapon of the game, as a cluster child needs it."""

    weapon_id: int
    unit: "UnitPhases"
    document: "FxDocument"


def _body_values(text: str) -> tuple[dict[str, str], int]:
    """Top-level values and the closing line of one ``new_weapon ... end`` text."""

    lines = text.splitlines()
    last = len(lines) - 1 if lines and _scope_token(lines[-1]) == "end" else len(lines)
    return top_level_values(text, 0, last), last


def weapon_def_from_text(weapon_id: int, text: str) -> WeaponDef:
    """Read one weapon definition (header, body and ``end``) for the preview."""

    values, last = _body_values(text)

    def state(name: str, default: int) -> VisualRef:
        return VisualRef(vp=script_int(values.get(f"vp_{name}"), default),
                         mesh3ds=values.get(f"3ds_{name}", ""),
                         base_path=values.get(f"base_{name}", ""))

    from entity_designer.shape import visual_transform_point

    scale = _positive_scale(values, "")
    euler = tuple(
        (lambda v: v if v is not None else 0.0)(_full_float(part))
        for part in (split_tuple(values.get("orientation_xyz"), 3) or ("0", "0", "0")))
    columns = [visual_transform_point(axis, scale, euler)
               for axis in ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))]
    transform = tuple(tuple(columns[col][row] for col in range(3)) for row in range(3))
    unit = UnitPhases(
        normal=state("normal", 0), dead=state("dead", 4),
        megadeth=state("megadeth", 2), model=values.get("model", "").casefold(),
        weapon=True, transform=transform, scale=scale, euler=euler,
        **unit_look(values, weapon=True))
    return WeaponDef(weapon_id, unit, extract_fx_document(text, 0, last))


def cluster_chain(unit: "UnitPhases", weapons: dict) -> list[WeaponDef]:
    """The weapons a cluster can spawn, children of children included."""

    chain: list[WeaponDef] = []
    seen: set[int] = set()
    pending = [unit]
    while pending:
        cluster = pending.pop().cluster
        child = weapons.get(cluster.weapon_id) if cluster is not None else None
        if child is not None and child.weapon_id not in seen:
            seen.add(child.weapon_id)
            chain.append(child)
            pending.append(child.unit)
    return chain


def weapon_vps(unit: "UnitPhases", document: "FxDocument", weapons: dict,
               seen: set | None = None, debuffs: dict | None = None,
               catalog: dict[int, LegacyFxVehicle] | None = None) -> set[int]:
    """Every VP a weapon (and the weapons its cluster spawns) can show."""

    debuffs = debuffs or {}

    vps = {ref.vp for ref in (unit.normal, unit.dead, unit.megadeth)
           if ref.vp > 0}
    if unit.decoration is not None and unit.decoration.visual.vp > 0:
        vps.add(unit.decoration.visual.vp)
    for item in document.items:
        if isinstance(item, FxBlock):
            spec = interpret_block(item, CONTEXT_WEAPON)
            vps.update(visual.vp for visual in spec.visuals if visual.vp > 0)
            vps.update(vp for vp in spec.vp_models if vp > 0)
            vps.update(vp for vp in spec.vp_impacts if vp > 0)
            effect = catalog.get(spec.bruch_id) if catalog and spec.bruch_id else None
            if effect:
                if effect.scale_fx:
                    vps.update(effect.scale_fx.vps)
                for part in effect.bruch_effects:
                    vps.update(model.vp for model in part.visuals if model.vp > 0)
                    vps.update(vp for vp in (*part.vp_models, *part.vp_impacts) if vp > 0)
    for debuff_id in (resolved_debuff_id(unit.debuff_id, unit.debuff_name, debuffs),
                      unit.delay_debuff_id,
                      resolved_debuff_id(unit.blast_debuff_id, unit.blast_debuff_name, debuffs)):
        if debuff_id in debuffs:
            vps.update(vp for vp in debuffs[debuff_id].vps if vp > 0)
    cluster = unit.cluster
    if cluster is not None:
        if cluster.visual.vp > 0:
            vps.add(cluster.visual.vp)
        seen = set() if seen is None else seen
        child = weapons.get(cluster.weapon_id)
        if child is not None and cluster.weapon_id not in seen:
            seen.add(cluster.weapon_id)
            vps |= weapon_vps(child.unit, child.document, weapons, seen, debuffs, catalog)
    return vps


# Classes that fly: their preview starts in the air.
FLYING_MODELS = frozenset({
    "plane", "heli", "glider", "zeppelin", "cruiser", "ufo"})


DEFAULT_FLIGHT_ALTITUDE = 300.0


@dataclass(frozen=True)
class UnitPhases:
    """The previewed definition itself and its death models.

    Each state resolves like the engine: 3DS, then BASE, then the VP.
    Vehicles: tank/car go from normal straight to megadeth; every other
    class shows dead, falls as a wreck and switches to megadeth on ground
    contact. Weapons fly to the target and switch to dead (unit hit) or
    megadeth (ground hit).

    ``transform`` (scale/rotation), ``spin`` and the particle trail values
    belong to the main (normal) model only; ``tint`` colors every state.
    Weapons use ``altitude`` as the height they fall from.
    """

    normal: VisualRef = VisualRef()
    dead: VisualRef = VisualRef()
    megadeth: VisualRef = VisualRef()
    model: str = ""
    weapon: bool = False
    # Preview scale/rotation of the model (same as the static preview).
    transform: Matrix3 = IDENTITY
    overeof: float = 0.0
    altitude: float = 0.0
    # Main-model look read from the script.
    tint: Tint | None = None
    spin: tuple[float, float, float] = (0.0, 0.0, 0.0)
    scale: tuple[float, float, float] = (1.0, 1.0, 1.0)
    euler: tuple[float, float, float] = (0.0, 0.0, 0.0)
    trail_tint: Tint | None = None
    trail_scale: tuple[float, float, float] = (1.0, 1.0, 1.0)
    tracer: TracerSpec | None = None
    decoration: DecorationSpec | None = None
    particle_rise: tuple[decal_smoke.SmokeSpec, tuple[float, float, float]] | None = None
    motion: MotionSpec | None = None
    cluster: ClusterSpec | None = None
    laser: LaserSpec | None = None
    delay_time: int = 0
    debuff_id: int = -1
    delay_debuff_id: int = -1
    blast_debuff_id: int = 0
    debuff_name: str = ""
    blast_debuff_name: str = ""
    fixed_speed: float = 0.0
    artillery_transfer_fade: tuple[int, int] = (0, 0)
    ground_marks: bool = True
    start_speed: float = 0.0
    # snd_* packages of the definition, by event name.
    sounds: dict = field(default_factory=dict)
    # Genesis VP of the death plasma and the values that drive it.
    genesis: VisualRef = VisualRef()
    # States that share the runtime main-model scale rule.
    main_visuals: tuple[VisualRef, ...] = ()
    # Vehicles: energy of the unit. Weapons: damage of a direct hit.
    energy: float = 0.0
    # Weapons: continuous energy drained per second (0 = disabled).
    energy_per_second: float = 0.0
    # Weapons: area damage (blast_*), shown as a sphere with its value.
    blast_energy: int = 0
    blast_radius: float = 0.0
    maxrot: float = 0.0
    # Reusable decal, with a diameter authored on this source.
    ground_decal_id: int = -1
    # Manual world-space diameter range.
    decal_size: tuple[float, float] = (0.0, 0.0)
    # Terrain crater (crater_radius / crater_depth / crater_rim), None = none.
    # A weapon digs it where it hits the ground, a vehicle where its wreck ends.
    crater: "crater_preview.CraterConfig | None" = None
    # Vehicle only. "" / "1" / "at_death" / "at_birth" (see disable_genesis parsing).
    disable_genesis: str = ""
    # Vehicle only, Flyer/UFO classes: skip the falling wreck, DEATH2 in place.
    air_dead: bool = False
    # Radar / spawner guns: continuous rotation in radians per second, played
    # by the toolbar animation clock (not by the death sequence).
    turn: float = 0.0

    @property
    def is_gun(self) -> bool:
        return not self.weapon and self.model.casefold() == "gun"

    @property
    def plasma_ms(self) -> float:
        """GetPlasmaDurationMs: how long the plasma would last in game."""

        return max(PLASMA_MIN_MS, min(PLASMA_MAX_MS, self.energy * 0.7))

    @property
    def skips_dead_phase(self) -> bool:
        """Straight to DEATH2: the tank/car ground rule, guns, or air_dead on a Flyer/UFO."""

        return (not self.weapon and self.model.casefold() in ("tank", "car")) \
            or self.is_gun or (self.flies and self.air_dead)

    @property
    def flies(self) -> bool:
        return not self.weapon and self.model.casefold() in FLYING_MODELS

    def visual_matrix(self, age_ms: float) -> Matrix3:
        """Matrix of the main model: preview scale/rotation plus its spin.

        Engine order is rotation, then spin, then scale (``ypabact`` render).
        """

        if not any(self.spin):
            return self.transform
        from entity_designer.shape import visual_transform_point

        columns = [visual_transform_point(axis, (1.0, 1.0, 1.0), self.euler)
                   for axis in ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))]
        rotation = tuple(tuple(columns[col][row] for col in range(3))
                         for row in range(3))
        scale = tuple(tuple(self.scale[row] if row == col else 0.0
                            for col in range(3)) for row in range(3))
        return _mat_mul(_mat_mul(rotation, spin_matrix(self.spin, age_ms)), scale)

    def look_reach(self) -> float:
        """Radius needed to see the tracer and the decorations around the unit."""

        reach = 0.0
        if self.tracer is not None:
            reach = self.tracer.size_z * 0.6
        deco = self.decoration
        if deco is not None and deco.spawns:
            reach = max(reach, math.hypot(*deco.offset)
                        + deco.random_pos * 1.8 + 40.0 * max(deco.scale))
        return reach

    def particle_tint(self, main: bool) -> Tint | None:
        """Tint of the VP particles: weapons use vp_trail_tint on the main model."""

        return self.trail_tint if (self.weapon and main) else self.tint


def _path_position(path, time_ms: float) -> tuple[float, float, float]:
    """Interpolate a [(ms, position, landed)] path at ``time_ms``."""

    previous = path[0]
    for sample in path:
        if sample[0] >= time_ms:
            span = sample[0] - previous[0]
            if span <= 0:
                return sample[1]
            ratio = (time_ms - previous[0]) / span
            return tuple(a + (b - a) * ratio
                         for a, b in zip(previous[1], sample[1]))
        previous = sample
    return path[-1][1]
