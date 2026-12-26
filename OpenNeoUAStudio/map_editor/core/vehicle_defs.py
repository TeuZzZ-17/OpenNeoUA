"""Visual references used by building mounts in original and modern scripts."""
from __future__ import annotations

from dataclasses import dataclass, field
import math
from pathlib import Path
from studio.formats.script_numbers import parse_bounded_int
import re

from .building_defs import GUN_TYPES, DecorationVisual, GunMount, WHITE_TINT, gun_subtype, parse_building_time

ROBO_GUN_MAX_COUNT = 20


def parse_tint(value: str) -> tuple[int, int, int, int]:
    """Parse an engine R|G|B[|A] tint clamped to 0..255; invalid values keep WHITE_TINT."""
    parts = value.strip().split()
    if not parts:
        return WHITE_TINT
    pieces = parts[0].split('|')
    if len(pieces) not in (3, 4):
        return WHITE_TINT
    comp = [255, 255, 255, 255]
    for index, piece in enumerate(pieces):
        if not re.fullmatch(r'[+-]?\d+', piece):
            return WHITE_TINT
        comp[index] = max(0, min(255, int(piece, 10)))
    return (comp[0], comp[1], comp[2], comp[3])


def _positive_scale(value: str, fallback: tuple[float, float, float]) -> tuple[float, float, float]:
    """Match ParseVPScaleParam: 3 floats separated by '|', each finite and > 0 else 1.0."""
    parts = value.strip().split()
    pieces = parts[0].split('|') if parts else []
    if len(pieces) != 3:
        return fallback
    result = []
    for piece in pieces:
        try:
            num = float(piece)
        except ValueError:
            return fallback
        result.append(num if math.isfinite(num) and num > 0.0 else 1.0)
    return (result[0], result[1], result[2])


def _script_int(value: str, default: int | None = 0) -> int | None:
    """Read the integer forms accepted by ScriptParser::stol."""
    parts = value.strip().split()
    if not parts:
        return default
    token = parts[0]
    try:
        return int(token, 0)
    except ValueError:
        # C strtol with base zero also treats a leading zero as octal, while
        # Python's int(..., 0) accepts that form only with an explicit 0o.
        if re.fullmatch(r"[+-]?0[0-7]+", token):
            sign = -1 if token.startswith("-") else 1
            digits = token.lstrip("+-")[1:]
            return sign * int(digits, 8)
        try:
            return int(float(token))
        except (ValueError, OverflowError):
            return default


def _script_float(value: str, default: float = 0.0) -> float:
    parts = value.strip().split()
    if not parts:
        return default
    try:
        return float(parts[0])
    except ValueError:
        return default


def _script_tuple(value: str, default: tuple) -> tuple:
    """Read an OpenNeoUA compact ``x|y|z`` value; a malformed one keeps the default."""
    parts = value.strip().split()
    pieces = parts[0].split('|') if parts else []
    if len(pieces) != len(default):
        return default
    try:
        return tuple(float(piece) for piece in pieces)
    except ValueError:
        return default


@dataclass
class VehicleVisual:
    vp_normal: int = 0
    base_normal: str = ""
    name: str = ""
    model: str = ""
    three_ds_normal: str = ""
    enabled_factions: set = field(default_factory=set)
    energy: int = 0
    building_time: float | None = None
    guns: list[GunMount] = field(default_factory=list)
    viewer: tuple[float, float, float] = (0.0, 0.0, 0.0)
    type_icon: str = ""
    scale: tuple[float, float, float] = (1.0, 1.0, 1.0)
    rotation: tuple[float, float, float] = (0.0, 0.0, 0.0)
    tint: tuple[int, int, int, int] = WHITE_TINT
    decoration: DecorationVisual = field(default_factory=DecorationVisual)
    gun_type: str = ""

    @property
    def gun_subtype(self) -> str:
        """Turret role (flak, mg, dummy, radar, power, spawner); empty for non-gun vehicles."""
        return gun_subtype(self.model, self.gun_type)


def parse_vehicle_text(text: str, result=None):
    result = {} if result is None else result
    active = None
    depth = 0
    active_gun = -1
    for raw in text.splitlines():
        line = raw.split(';', 1)[0].strip()
        match = re.fullmatch(r'(new|modify)_vehicle\s+(\d+)', line, re.I)
        if match:
            key = int(match[2])
            active = (VehicleVisual() if match[1].lower() == 'new'
                      else result.get(key, VehicleVisual()))
            result[key] = active
            depth = 0
            active_gun = -1
        elif active is not None:
            if line.lower().startswith('begin_'):
                depth += 1
            elif line.lower() == 'end':
                if depth:
                    depth -= 1
                else:
                    active = None
            elif not depth and '=' in line:
                name, value = (s.strip() for s in line.split('=', 1))
                key = name.lower()
                if key == 'vp_normal':
                    try:
                        active.vp_normal = int(value, 0)
                    except ValueError:
                        pass
                elif key == 'base_normal':
                    active.base_normal = value.strip('"')
                elif key == '3ds_normal':
                    active.three_ds_normal = value.strip('"')
                elif key == 'scale_xyz':
                    active.scale = _positive_scale(value, active.scale)
                elif key == 'orientation_xyz':
                    active.rotation = _script_tuple(value, active.rotation)
                elif key == 'tint':
                    active.tint = parse_tint(value)
                elif key == 'particle_fx_mode':
                    active.decoration.mode = value.strip('"').strip().lower()
                elif key == 'particle_fx_vp':
                    active.decoration.vp = _script_int(value, active.decoration.vp)
                elif key == 'particle_fx_base':
                    active.decoration.base = value.strip('"')
                elif key == 'particle_fx_3ds':
                    active.decoration.three_ds = value.strip('"')
                elif key == 'particle_fx_scale_xyz':
                    active.decoration.scale = _positive_scale(value, active.decoration.scale)
                elif key == 'particle_fx_tint':
                    active.decoration.tint = parse_tint(value)
                elif key == 'particle_fx_offset_xyz':
                    active.decoration.offset = _script_tuple(value, active.decoration.offset)
                elif key == 'building_time':
                    active.building_time = parse_building_time(value)
                elif key == 'energy':
                    active.energy = _script_int(value, active.energy)
                elif key in ('enable', 'disable'):
                    faction = parse_bounded_int(value, 0, 7)
                    if faction is None:
                        continue
                    if key == 'enable':
                        active.enabled_factions.add(faction)
                    else:
                        active.enabled_factions.discard(faction)
                elif key in ('name', 'model', 'type_icon'):
                    setattr(active, key, value.strip('"'))
                elif key == 'gun_type':
                    # Like the engine: an unknown value keeps the previous type.
                    kind = value.strip('"').casefold()
                    if kind in GUN_TYPES:
                        active.gun_type = kind
                elif key in ('unit_num_guns', 'robo_num_guns'):
                    count = max(0, min(ROBO_GUN_MAX_COUNT,
                                       _script_int(value)))
                    active.guns[:] = active.guns[:count]
                    active.guns.extend(
                        GunMount(0, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0))
                        for _ in range(count - len(active.guns)))
                    if active_gun >= count and (
                            key == 'unit_num_guns' or
                            active.model.casefold() == 'robo'):
                        active_gun = count - 1
                elif key in ('unit_act_gun', 'robo_act_gun'):
                    active_gun = _script_int(value)
                    if key == 'unit_act_gun':
                        active_gun = max(0, min(ROBO_GUN_MAX_COUNT - 1,
                                                active_gun))
                        if active_gun >= len(active.guns):
                            active.guns.extend(
                                GunMount(0, (0.0, 0.0, 0.0),
                                         (0.0, 0.0, 0.0))
                                for _ in range(active_gun + 1 - len(active.guns)))
                elif key.startswith('robo_viewer_') and key[-1] in 'xyz':
                    viewer = list(active.viewer)
                    axis = 'xyz'.index(key[-1])
                    viewer[axis] = _script_float(value, viewer[axis])
                    active.viewer = tuple(viewer)
                elif 0 <= active_gun < len(active.guns):
                    mount = active.guns[active_gun]
                    if key in ('unit_gun_type', 'robo_gun_type'):
                        vehicle = _script_int(value) & 0xFF
                        mount.vehicle = vehicle
                    elif key == 'unit_gun_pos_xyz':
                        mount.pos = _script_tuple(value, mount.pos)
                    elif key == 'unit_gun_dir_xyz':
                        mount.direction = _script_tuple(value, mount.direction)
                    elif key.startswith('robo_gun_pos_'):
                        axis = key[-1]
                        if axis in 'xyz':
                            pos = list(mount.pos)
                            pos['xyz'.index(axis)] = _script_float(
                                value, pos['xyz'.index(axis)])
                            mount.pos = tuple(pos)
                    elif key.startswith('robo_gun_dir_'):
                        axis = key[-1]
                        if axis in 'xyz':
                            direction = list(mount.direction)
                            direction['xyz'.index(axis)] = _script_float(
                                value, direction['xyz'.index(axis)])
                            mount.direction = tuple(direction)
    return result


def load_vehicle_files(scripts: Path, extra: str = ''):
    from .script_catalog import script_texts
    result = {}
    for text in script_texts(scripts, extra):
        parse_vehicle_text(text, result)
    return result
