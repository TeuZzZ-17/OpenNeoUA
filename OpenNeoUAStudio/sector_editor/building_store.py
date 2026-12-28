"""Vanilla- and OpenNeoUA-compatible loader and saver for ``new_building`` scripts.

Reads building definitions through ``map_editor.core.script_catalog.script_texts``
so both OpenNeoUA (``Startup.cfg`` -> ``Buildings.cfg``) and vanilla
(``startup.scr`` -> ``.scr``) installations work without hardcoding filenames.
Saves edits back into each building's own source file without touching comments
or unrelated blocks, and never creates a new ``.cfg`` file in ``Data/Scripts``.
"""

from __future__ import annotations

from dataclasses import dataclass, field
import difflib
from pathlib import Path
import re

from entity_designer.script_model import (
    patch_script_family,
    rename_script_block_id,
    script_block_exists,
    script_block_top_level_keys,
)
from map_editor.core.building_defs import GUN_TYPES, WHITE_TINT, gun_subtype, parse_building_time
from map_editor.core.script_catalog import script_texts
from studio.exchange.portable import find_existing_path
from studio.formats.script_numbers import parse_bool, parse_bounded_int
from studio.formats.sector_file import sector_reference

# The 8 ``sbact_*`` keys of one mounted flak/turret slot: a positional family,
# repeated once per gun, patched as a single unit like Entity Designer's own
# "gun points" family for vehicles and weapons.
GUN_KEYS = frozenset({
    "sbact_act", "sbact_vehicle",
    "sbact_pos_x", "sbact_pos_y", "sbact_pos_z",
    "sbact_dir_x", "sbact_dir_y", "sbact_dir_z",
})

BUILDING_MODELS = ("building", "sector", "kraftwerk", "radar", "defcenter")
# The engine holds 256 building prototypes (IDs 0-255, one blg_map byte); vanilla stops at 127.
# 0 cannot be placed on a map.
MAX_BUILDING_ID = 255
VANILLA_MAX_BUILDING_ID = 127

_BLOCK_HEAD = re.compile(r"^\s*(new_building|modify_building)\s+(\d+)\b", re.I)
_BLOCK_END = re.compile(r"^\s*end\b", re.I)
_ASSIGN = re.compile(r"^\s*([A-Za-z_0-9]+)\s*=\s*(.+?)\s*$")
_VEHICLE_HEAD = re.compile(r"(?im)^\s*new_vehicle\s+(\d+)\b")


@dataclass
class VehicleInfo:
    """Summary of a vehicle prototype for flak selection, icons and firing arcs."""
    id: int
    name: str = ""
    model: str = ""
    gun_type: str = ""
    gun_side_angle: float = 0.0
    gun_up_angle: float = 0.0
    gun_down_angle: float = 0.0
    height: float = 150.0          # reach of the support ray of a building turret
    gun_levitate: bool = False     # levitating guns never lose their base

    @property
    def is_gun(self) -> bool:
        return self.model.casefold() in {"gun", "module"}

    @property
    def effective_gun_type(self) -> str:
        """Turret role as the engine runs it; ``vehicle`` for a non-gun unit."""
        return gun_subtype(self.model, self.gun_type) or "vehicle"

    @property
    def display_name(self) -> str:
        return self.name.replace("_", " ").strip() or f"Vehicle {self.id}"


@dataclass
class BuildingGun:
    """One mounted flak/turret slot (``sbact_*``)."""
    vehicle: int = 0
    pos: tuple[float, float, float] = (0.0, -80.0, 0.0)
    direction: tuple[float, float, float] = (0.0, 0.0, 1.0)


@dataclass
class BuildingRecord:
    """Complete editable representation of a ``new_building`` prototype."""
    id: int
    source: str = ""
    name: str = ""
    model: str = "building"
    sec_type: int = 0
    sector_file: str = ""
    enabled_factions: list[int] = field(default_factory=list)
    type_icon: str = ""
    production_cost: int = 0
    upgrade_cost: int = -1
    max_placements: int = 0
    building_time: float | None = None
    building_description: str = ""
    energy: int = 0
    power: int = 0
    shield: int = -1
    radar: int = -1
    briefing_size: float = 0.0
    briefing_xyz: tuple[float, float, float] = (0.0, 0.0, 0.0)
    tint: tuple[int, int, int, int] = WHITE_TINT
    particle_fx: dict[str, str] = field(default_factory=dict)
    snd_normal_sample: str = ""
    snd_normal_volume: int | None = None
    snd_normal_pitch: str = ""
    snd_normal_fade_inout: str = ""
    snd_genesis_sample: str = ""
    snd_genesis_volume: int | None = None
    snd_genesis_pitch: str = ""
    snd_genesis_fade_inout: str = ""
    pal_genesis_slot: int = 0
    pal_genesis_mag0: float = 0.0
    pal_genesis_mag1: float = 0.0
    pal_genesis_fade_inout: str = ""
    shk_genesis_mag0: float = 0.0
    shk_genesis_mag1: float = 0.0
    shk_genesis_fade_inout: str = ""
    guns: list[BuildingGun] = field(default_factory=list)
    extra_lines: list[tuple[str, str]] = field(default_factory=list)

    @property
    def display_name(self) -> str:
        return self.name.replace("_", " ").strip() or f"Building {self.id}"


def _int(raw: str, default: int = 0) -> int:
    try:
        return int(float(raw.strip()))
    except (ValueError, TypeError):
        return default


def _float(raw: str, default: float = 0.0) -> float:
    try:
        return float(raw.strip())
    except (ValueError, TypeError):
        return default


def _parse_tint(raw: str) -> tuple[int, int, int, int]:
    parts = [p.strip() for p in raw.split("|")]
    if len(parts) not in (3, 4):
        return WHITE_TINT
    vals = [max(0, min(255, _int(p, 255))) for p in parts]
    if len(vals) == 3:
        vals.append(255)
    return (vals[0], vals[1], vals[2], vals[3])


def _parse_vec3(raw: str) -> tuple[float, float, float]:
    parts = [p.strip() for p in raw.split("|")]
    if len(parts) != 3:
        return (0.0, 0.0, 0.0)
    return (_float(parts[0]), _float(parts[1]), _float(parts[2]))


def _fmt_num(value: float) -> str:
    if abs(value - round(value)) < 1e-6:
        return str(int(round(value)))
    return f"{value:.4f}".rstrip("0").rstrip(".")


def _apply_kv(record: BuildingRecord, key: str, value: str, gun_slot: list[int]) -> None:
    low = key.casefold()
    if low == "name":
        record.name = value.strip()
    elif low == "model":
        record.model = value.strip().casefold()
    elif low == "sec_type":
        record.sector_file, record.sec_type = sector_reference(value)
    elif low == "enable":
        faction = _int(value, 0)
        if 1 <= faction <= 7 and faction not in record.enabled_factions:
            record.enabled_factions.append(faction)
            record.enabled_factions.sort()
    elif low == "disable":
        faction = _int(value, 0)
        if faction in record.enabled_factions:
            record.enabled_factions.remove(faction)
    elif low == "type_icon":
        record.type_icon = value.strip()
    elif low == "production_cost":
        record.production_cost = max(0, _int(value, 0))
    elif low == "upgrade_cost":
        text = value.strip()
        record.upgrade_cost = int(text) if text.isdigit() else -1
    elif low == "max_placements":
        record.max_placements = max(0, _int(value, 0))
    elif low == "building_time":
        record.building_time = parse_building_time(value)
    elif low == "building_description":
        record.building_description = value.strip()
    elif low == "energy":
        record.energy = _int(value, 0)
    elif low == "power":
        record.power = _int(value, 0)
    elif low == "shield":
        val = _int(value, -1)
        record.shield = val if 0 <= val <= 100 else -1
    elif low == "radar":
        record.radar = max(0, _int(value, 0))
    elif low == "briefing_size":
        val = _float(value, 0.0)
        record.briefing_size = val if 1.0 <= val <= 10000.0 else 0.0
    elif low == "briefing_xyz":
        record.briefing_xyz = _parse_vec3(value)
    elif low == "tint":
        record.tint = _parse_tint(value)
    elif low.startswith("particle_fx_"):
        record.particle_fx[low] = value.strip()
    elif low == "snd_normal_sample":
        record.snd_normal_sample = value.strip()
    elif low == "snd_normal_volume":
        record.snd_normal_volume = _int(value, 0)
    elif low == "snd_normal_pitch":
        record.snd_normal_pitch = value.strip()
    elif low == "snd_normal_fade_inout":
        record.snd_normal_fade_inout = value.strip()
    elif low == "snd_genesis_sample":
        record.snd_genesis_sample = value.strip()
    elif low == "snd_genesis_volume":
        record.snd_genesis_volume = _int(value, 0)
    elif low == "snd_genesis_pitch":
        record.snd_genesis_pitch = value.strip()
    elif low == "snd_genesis_fade_inout":
        record.snd_genesis_fade_inout = value.strip()
    elif low == "pal_genesis_slot":
        record.pal_genesis_slot = max(0, _int(value, 0))
    elif low == "pal_genesis_mag0":
        record.pal_genesis_mag0 = _float(value, 0.0)
    elif low == "pal_genesis_mag1":
        record.pal_genesis_mag1 = _float(value, 0.0)
    elif low == "pal_genesis_fade_inout":
        record.pal_genesis_fade_inout = value.strip()
    elif low == "shk_genesis_mag0":
        record.shk_genesis_mag0 = _float(value, 0.0)
    elif low == "shk_genesis_mag1":
        record.shk_genesis_mag1 = _float(value, 0.0)
    elif low == "shk_genesis_fade_inout":
        record.shk_genesis_fade_inout = value.strip()
    elif low == "sbact_act":
        idx = parse_bounded_int(value, 0, 65535)
        gun_slot[0] = -1 if idx is None else idx
        if idx is None:
            return
        while len(record.guns) <= idx:
            record.guns.append(BuildingGun())
    elif low.startswith("sbact_") and 0 <= gun_slot[0] < len(record.guns):
        gun = record.guns[gun_slot[0]]
        if low == "sbact_vehicle":
            vid = parse_bounded_int(value, 0, 255)
            if vid is not None:
                gun.vehicle = vid
        elif low == "sbact_pos_x":
            gun.pos = (_float(value, gun.pos[0]), gun.pos[1], gun.pos[2])
        elif low == "sbact_pos_y":
            gun.pos = (gun.pos[0], _float(value, gun.pos[1]), gun.pos[2])
        elif low == "sbact_pos_z":
            gun.pos = (gun.pos[0], gun.pos[1], _float(value, gun.pos[2]))
        elif low == "sbact_dir_x":
            gun.direction = (_float(value, gun.direction[0]), gun.direction[1], gun.direction[2])
        elif low == "sbact_dir_y":
            gun.direction = (gun.direction[0], _float(value, gun.direction[1]), gun.direction[2])
        elif low == "sbact_dir_z":
            gun.direction = (gun.direction[0], gun.direction[1], _float(value, gun.direction[2]))
        else:
            record.extra_lines.append((key, value.strip()))
    else:
        record.extra_lines.append((key, value.strip()))


def parse_building_records(text: str, source: str, target: dict[int, BuildingRecord]) -> None:
    """Parse ``new_building`` / ``modify_building`` blocks into ``target``."""
    current: BuildingRecord | None = None
    gun_slot = [-1]
    for raw_line in text.splitlines():
        code = raw_line.split(";", 1)[0].strip()
        if not code:
            continue
        if current is None:
            m = _BLOCK_HEAD.match(code)
            if not m:
                continue
            kind = m.group(1).casefold()
            bid = int(m.group(2))
            if kind == "modify_building" and bid in target:
                current = target[bid]
            else:
                current = BuildingRecord(id=bid, source=source)
                target[bid] = current
            gun_slot = [-1]
            continue
        if _BLOCK_END.match(code):
            current = None
            gun_slot = [-1]
            continue
        m = _ASSIGN.match(code)
        if m:
            _apply_kv(current, m.group(1), m.group(2), gun_slot)


def load_buildings(scripts_dir: Path) -> tuple[dict[int, BuildingRecord], str]:
    """Load all building definitions and the default existing script relative path."""
    records: dict[int, BuildingRecord] = {}
    default_source = ""
    if not scripts_dir or not scripts_dir.is_dir():
        return records, default_source
    for text, source in script_texts(scripts_dir, with_source=True):
        before = len(records)
        parse_building_records(text, source, records)
        if not default_source and len(records) > before:
            default_source = source
    if not default_source:
        for candidate in ("Buildings.cfg", "build.scr", "Startup.cfg", "startup.scr"):
            found = find_existing_path(scripts_dir, candidate)
            if found is not None:
                default_source = str(found.relative_to(scripts_dir))
                break
    return records, default_source


def load_vehicle_catalog(scripts_dir: Path) -> dict[int, VehicleInfo]:
    """Return ``{id: VehicleInfo}`` for all vehicles in ``scripts_dir``."""
    vehicles: dict[int, VehicleInfo] = {}
    if not scripts_dir or not scripts_dir.is_dir():
        return vehicles
    for text in script_texts(scripts_dir):
        cur: VehicleInfo | None = None
        for raw in text.splitlines():
            code = raw.split(";", 1)[0].strip()
            if not code:
                continue
            if cur is None:
                m = _VEHICLE_HEAD.match(code)
                if m:
                    vid = int(m.group(1))
                    cur = VehicleInfo(id=vid)
                continue
            if _BLOCK_END.match(code):
                vehicles[cur.id] = cur
                cur = None
                continue
            m = _ASSIGN.match(code)
            if m:
                k, v = m.group(1).casefold(), m.group(2).strip()
                if k == "name":
                    cur.name = v
                elif k == "model":
                    cur.model = v.casefold()
                elif k == "gun_type" and v.casefold() in GUN_TYPES:
                    # Like the engine: an unknown value keeps the previous type.
                    cur.gun_type = v.casefold()
                elif k == "gun_side_angle":
                    cur.gun_side_angle = _float(v, 0.0)
                elif k == "gun_up_angle":
                    cur.gun_up_angle = _float(v, 0.0)
                elif k == "gun_down_angle":
                    cur.gun_down_angle = _float(v, 0.0)
                elif k == "height":
                    cur.height = _float(v, 0.0)
                elif k == "gun_levitate":
                    cur.gun_levitate = bool(parse_bool(v))
    return vehicles


def load_vehicle_choices(scripts_dir: Path) -> list[tuple[int, str, bool]]:
    """Return ``(id, display_name, is_gun)`` for all vehicles in ``scripts_dir``."""
    catalog = load_vehicle_catalog(scripts_dir)
    return sorted(((v.id, v.display_name, v.is_gun) for v in catalog.values()),
                  key=lambda item: (not item[2], item[0]))


def _building_field_groups(record: BuildingRecord) -> list[tuple[str, frozenset[str], list[str]]]:
    """``(family name, keys, lines)`` for every managed ``new_building`` field but
    ``particle_fx_*`` (dynamic key vocabulary, patched separately) and the unknown
    ``extra_lines`` (never managed: left exactly as the script already has them).

    One entry per logical family — the unit a surgical patch replaces as a
    whole, the same grouping Entity Designer uses for a vehicle or weapon
    script. ``lines`` empty means the family has nothing to write (the field is
    unset or at its vanilla default); an empty family still removes any stale
    line the script already had for it.
    """
    groups: list[tuple[str, frozenset[str], list[str]]] = []

    def add(name: str, keys: set[str], lines: list[str]) -> None:
        groups.append((name, frozenset(keys), lines))

    add("model", {"model"}, [f"model = {record.model}"] if record.model else [])
    add("name", {"name"}, [f"name = {record.name.replace(' ', '_')}"] if record.name else [])
    add("building description", {"building_description"},
        [f"building_description = {record.building_description}"] if record.building_description else [])
    add("sector", {"sec_type"},
        [f"sec_type = {record.sector_file if record.sector_file else record.sec_type}"])
    add("factions", {"enable"},
        [f"enable = {faction}" for faction in sorted(set(record.enabled_factions)) if 1 <= faction <= 7])
    add("type icon", {"type_icon"}, [f"type_icon = {record.type_icon}"] if record.type_icon else [])
    add("energy", {"energy"}, [f"energy = {record.energy}"] if record.energy else [])
    add("power", {"power"}, [f"power = {record.power}"] if record.power else [])
    add("shield", {"shield"}, [f"shield = {record.shield}"] if 0 <= record.shield <= 100 else [])
    add("radar", {"radar"}, [f"radar = {record.radar}"] if record.radar >= 0 else [])
    add("production cost", {"production_cost"},
        [f"production_cost = {record.production_cost}"] if record.production_cost > 0 else [])
    add("upgrade cost", {"upgrade_cost"},
        [f"upgrade_cost = {record.upgrade_cost}"] if record.upgrade_cost >= 0 else [])
    add("max placements", {"max_placements"},
        [f"max_placements = {record.max_placements}"] if record.max_placements > 0 else [])
    add("building time", {"building_time"},
        [f"building_time = {_fmt_num(record.building_time)}"] if record.building_time is not None else [])
    briefing_lines = []
    if record.briefing_size >= 1.0:
        briefing_lines.append(f"briefing_size = {_fmt_num(record.briefing_size)}")
    if any(abs(v) > 1e-6 for v in record.briefing_xyz):
        bx, by, bz = record.briefing_xyz
        briefing_lines.append(f"briefing_xyz = {_fmt_num(bx)}|{_fmt_num(by)}|{_fmt_num(bz)}")
    add("briefing", {"briefing_size", "briefing_xyz"}, briefing_lines)
    tint_lines = []
    if record.tint != WHITE_TINT:
        r, g, b, a = record.tint
        tint_lines.append(f"tint = {r}|{g}|{b}|{a}")
    add("tint", {"tint"}, tint_lines)
    normal_sound_lines = []
    if record.snd_normal_sample:
        normal_sound_lines.append(f"snd_normal_sample = {record.snd_normal_sample}")
    if record.snd_normal_volume is not None:
        normal_sound_lines.append(f"snd_normal_volume = {record.snd_normal_volume}")
    if record.snd_normal_pitch:
        normal_sound_lines.append(f"snd_normal_pitch = {record.snd_normal_pitch}")
    if record.snd_normal_fade_inout:
        normal_sound_lines.append(f"snd_normal_fade_inout = {record.snd_normal_fade_inout}")
    add("normal sound", {"snd_normal_sample", "snd_normal_volume", "snd_normal_pitch", "snd_normal_fade_inout"},
        normal_sound_lines)
    genesis_sound_lines = []
    if record.snd_genesis_sample:
        genesis_sound_lines.append(f"snd_genesis_sample = {record.snd_genesis_sample}")
    if record.snd_genesis_volume is not None:
        genesis_sound_lines.append(f"snd_genesis_volume = {record.snd_genesis_volume}")
    if record.snd_genesis_pitch:
        genesis_sound_lines.append(f"snd_genesis_pitch = {record.snd_genesis_pitch}")
    if record.snd_genesis_fade_inout:
        genesis_sound_lines.append(f"snd_genesis_fade_inout = {record.snd_genesis_fade_inout}")
    add("genesis sound", {"snd_genesis_sample", "snd_genesis_volume", "snd_genesis_pitch", "snd_genesis_fade_inout"},
        genesis_sound_lines)
    pal_lines = []
    if record.pal_genesis_slot > 0:
        pal_lines.append(f"pal_genesis_slot = {record.pal_genesis_slot}")
        pal_lines.append(f"pal_genesis_mag0 = {_fmt_num(record.pal_genesis_mag0)}")
        pal_lines.append(f"pal_genesis_mag1 = {_fmt_num(record.pal_genesis_mag1)}")
        if record.pal_genesis_fade_inout:
            pal_lines.append(f"pal_genesis_fade_inout = {record.pal_genesis_fade_inout}")
    add("genesis palette flash",
        {"pal_genesis_slot", "pal_genesis_mag0", "pal_genesis_mag1", "pal_genesis_fade_inout"}, pal_lines)
    shk_lines = []
    if abs(record.shk_genesis_mag0) > 1e-6 or abs(record.shk_genesis_mag1) > 1e-6:
        shk_lines.append(f"shk_genesis_mag0 = {_fmt_num(record.shk_genesis_mag0)}")
        shk_lines.append(f"shk_genesis_mag1 = {_fmt_num(record.shk_genesis_mag1)}")
        if record.shk_genesis_fade_inout:
            shk_lines.append(f"shk_genesis_fade_inout = {record.shk_genesis_fade_inout}")
    add("genesis screen shake", {"shk_genesis_mag0", "shk_genesis_mag1", "shk_genesis_fade_inout"}, shk_lines)
    gun_lines = []
    for idx, gun in enumerate(record.guns):
        gun_lines.extend([
            f"sbact_act = {idx}",
            f"sbact_vehicle = {gun.vehicle}",
            f"sbact_pos_x = {_fmt_num(gun.pos[0])}",
            f"sbact_pos_y = {_fmt_num(gun.pos[1])}",
            f"sbact_pos_z = {_fmt_num(gun.pos[2])}",
            f"sbact_dir_x = {_fmt_num(gun.direction[0])}",
            f"sbact_dir_y = {_fmt_num(gun.direction[1])}",
            f"sbact_dir_z = {_fmt_num(gun.direction[2])}",
        ])
    add("flaks", GUN_KEYS, gun_lines)
    return groups


def _building_particle_fx_lines(record: BuildingRecord) -> list[str]:
    return [f"{key} = {val.strip()}" for key, val in record.particle_fx.items() if val.strip()]


def format_building_block(record: BuildingRecord) -> str:
    """Serialize a ``BuildingRecord`` into a vanilla-safe ``new_building`` block."""
    lines = [f"new_building {record.id}"]
    for name, _keys, group_lines in _building_field_groups(record):
        lines.extend(f"    {line}" for line in group_lines)
        if name == "tint":
            lines.extend(f"    {line}" for line in _building_particle_fx_lines(record))
    for key, val in record.extra_lines:
        lines.append(f"    {key} = {val}")
    lines.append("end")
    return "\n".join(lines)


def _patch_building_block(text: str, record: BuildingRecord) -> str:
    """Surgically patch an existing ``new_building`` block: only changed fields move.

    Every comment, blank line and unrecognized/custom assignment already in the
    script (``record.extra_lines``) is left exactly as it is: Entity Designer
    never rewrites what it does not manage.
    """
    updated = text
    for name, keys, lines in _building_field_groups(record):
        updated = patch_script_family(updated, "new_building", record.id, name, keys, lines)
    existing_pfx = {key for key in script_block_top_level_keys(updated, "new_building", record.id)
                    if key.startswith("particle_fx_")}
    pfx_keys = frozenset(record.particle_fx) | existing_pfx
    updated = patch_script_family(
        updated, "new_building", record.id, "particle fx", pfx_keys, _building_particle_fx_lines(record))
    return updated


def _resolve_script_path(scripts_dir: Path, source: str) -> Path:
    if source:
        found = find_existing_path(scripts_dir, *Path(source).parts)
        if found is not None:
            return found
        return scripts_dir / Path(source)
    raise ValueError("No existing building script file found in Data/Scripts.")


def _find_block_span(lines: list[str], building_id: int) -> tuple[int, int] | None:
    start = None
    for i, raw in enumerate(lines):
        code = raw.split(";", 1)[0].strip()
        if start is None:
            m = _BLOCK_HEAD.match(code)
            if m and m.group(1).casefold() == "new_building" and int(m.group(2)) == building_id:
                start = i
        elif _BLOCK_END.match(code):
            return (start, i)
    return None


def _read_text_with_encoding(path: Path) -> tuple[str, str]:
    try:
        return path.read_text(encoding="utf-8-sig"), "utf-8"
    except UnicodeDecodeError:
        return path.read_text(encoding="cp1252", errors="replace"), "cp1252"


def suggest_free_building_id(records: dict[int, BuildingRecord] | set[int] | list[int], start: int = 1) -> int | None:
    """Lowest free building ID from ``start`` up to ``MAX_BUILDING_ID``; None when every slot is used."""
    used = set(records.keys()) if isinstance(records, dict) else set(records)
    for candidate in range(max(1, int(start)), MAX_BUILDING_ID + 1):
        if candidate not in used:
            return candidate
    return None


def read_existing_building_block(
    scripts_dir: Path, record: BuildingRecord, original_id: int | None = None
) -> tuple[Path, str]:
    """Return ``(script_path, existing_block_text)`` for ``record`` (empty string if new)."""
    path = _resolve_script_path(scripts_dir, record.source)
    if not path.is_file():
        raise FileNotFoundError(f"Building script file does not exist: {path}")
    text, _encoding = _read_text_with_encoding(path)
    lines = text.splitlines()
    target_id = record.id if original_id is None else original_id
    span = _find_block_span(lines, target_id)
    if span is None:
        return path, ""
    return path, "\n".join(lines[span[0]:span[1] + 1])


def building_block_diff(before_text: str, after_text: str, label: str = "building") -> str:
    """Return a readable unified diff between ``before_text`` and ``after_text``."""
    before_lines = before_text.splitlines() if before_text else []
    after_lines = after_text.splitlines() if after_text else []
    diff = list(difflib.unified_diff(
        before_lines,
        after_lines,
        fromfile=f"{label} (saved)",
        tofile=f"{label} (edited)",
        lineterm="",
    ))
    return "\n".join(diff)


def _validate_building_block_text(block_text: str, building_id: int) -> None:
    code_lines = [raw.split(";", 1)[0].strip() for raw in block_text.splitlines() if raw.split(";", 1)[0].strip()]
    if not code_lines:
        raise ValueError("Building block text is empty.")
    head_match = _BLOCK_HEAD.match(code_lines[0])
    if not head_match or head_match.group(1).casefold() != "new_building":
        raise ValueError("Building block must start with 'new_building <id>'.")
    if int(head_match.group(2)) != building_id:
        raise ValueError(f"Header ID ({head_match.group(2)}) does not match Building ID ({building_id}).")
    if not _BLOCK_END.match(code_lines[-1]):
        raise ValueError("Building block must end with 'end'.")


def save_building(scripts_dir: Path, record: BuildingRecord, original_id: int | None = None) -> Path:
    """Patch an existing ``new_building`` block in place, or append a new one.

    Only the lines whose field actually changed move; every comment and
    unrelated line already in the script (``record.extra_lines`` included)
    stays exactly as it is — the same surgical patch Entity Designer applies
    to a vehicle or weapon script through Overwrite Loaded Definition, instead
    of rewriting the whole block from scratch on every save.
    """
    path = _resolve_script_path(scripts_dir, record.source)
    if not path.is_file():
        raise FileNotFoundError(f"Building script file does not exist: {path}")
    text, encoding = _read_text_with_encoding(path)
    target_id = record.id if original_id is None else original_id
    if script_block_exists(text, "new_building", target_id):
        if target_id != record.id:
            text = rename_script_block_id(text, "new_building", target_id, record.id)
        text = _patch_building_block(text, record)
    else:
        lines = text.splitlines()
        if lines and lines[-1].strip():
            lines.append("")
        lines.extend(format_building_block(record).splitlines())
        text = "\n".join(lines) + "\n"
    path.write_text(text, encoding=encoding)
    return path


def apply_building_block_text(
    scripts_dir: Path,
    source: str,
    block_text: str,
    building_id: int,
    original_id: int | None = None,
) -> Path:
    """Validate an edited ``new_building`` script block, then patch it into ``source``.

    Parses ``block_text`` (the Overwrite Building editable preview, as the
    user left it) back into a record and saves it through ``save_building``,
    so a hand-edited preview is applied the same surgical way as any other
    building save: only the fields the text actually describes move.
    """
    _validate_building_block_text(block_text, building_id)
    parsed: dict[int, BuildingRecord] = {}
    parse_building_records(block_text, source, parsed)
    record = parsed.get(building_id)
    if record is None:
        raise ValueError("Building block could not be parsed.")
    record.source = source
    return save_building(scripts_dir, record, original_id=original_id)


def delete_building(scripts_dir: Path, record: BuildingRecord) -> Path:
    """Remove a ``new_building`` block from its script file."""
    path = _resolve_script_path(scripts_dir, record.source)
    if not path.is_file():
        raise FileNotFoundError(f"Building script file does not exist: {path}")
    text, encoding = _read_text_with_encoding(path)
    lines = text.splitlines()
    span = _find_block_span(lines, record.id)
    if span is None:
        raise ValueError(f"new_building {record.id} not found in {path.name}.")
    end = span[1] + 1
    if end < len(lines) and not lines[end].strip():
        end += 1
    del lines[span[0]:end]
    path.write_text("\n".join(lines) + ("\n" if lines else ""), encoding=encoding)
    return path
