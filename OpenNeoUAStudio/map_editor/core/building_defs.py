"""Script building definitions (new_building blocks).

The modern installation stores them in ``Scripts/Buildings.cfg`` while the
original game used ``.scr`` files with the same block syntax. Both suffixes
(plus ``.ini``) are parsed so custom installations keep working.
"""

from __future__ import annotations

import re
import math
from dataclasses import dataclass, field
from pathlib import Path
from studio.formats.script_numbers import parse_bounded_int

BUILDING_SUFFIXES = {".cfg", ".scr", ".ini"}

_BEGIN = re.compile(r"(?im)^\s*(new|modify)_building\s+(\d+)\b")
_ASSIGN = re.compile(r"(?im)^\s*([A-Za-z_0-9]+)\s*=\s*([^\n;]+)")


def parse_building_time(value: str) -> float | None:
    """Match the engine: explicit seconds in 0..100; invalid/missing means vanilla."""
    try:
        seconds = float(value)
    except (ValueError, TypeError):
        return None
    return seconds if math.isfinite(seconds) and 0.0 <= seconds <= 100.0 else None


@dataclass
class GunMount:
    vehicle: int
    pos: tuple[float, float, float] = (0.0, 0.0, 0.0)
    direction: tuple[float, float, float] = (0.0, 0.0, 1.0)


WHITE_TINT: tuple[int, int, int, int] = (255, 255, 255, 255)


@dataclass
class DecorationVisual:
    mode: str = ""
    vp: int = 0
    base: str = ""
    three_ds: str = ""
    scale: tuple[float, float, float] = (1.0, 1.0, 1.0)
    tint: tuple[int, int, int, int] = WHITE_TINT
    offset: tuple[float, float, float] = (0.0, 0.0, 0.0)


# Engine gun_type values (parsers_vehicle.cpp); an unknown value keeps the previous one.
GUN_TYPES = ("flak", "mg", "dummy", "radar", "power", "spawner")


def gun_subtype(model: str, gun_type: str = "") -> str:
    """Turret role of a vehicle as the engine runs it: a gun/module without gun_type is a flak."""
    if (model or "").casefold() not in ("gun", "module"):
        return ""
    kind = (gun_type or "").casefold()
    return kind if kind in GUN_TYPES else "flak"


def power_energy_levels(power: int) -> int:
    """Energy icons shown for a power value: 0 (none), 1 (<40), 2 (<100), 3 (<150), 4 (>=150)."""
    if power <= 0:
        return 0
    if power < 40:
        return 1
    if power < 100:
        return 2
    if power < 150:
        return 3
    return 4


@dataclass
class BuildingDef:
    id: int
    name: str = ""
    model: str = ""
    sec_type: int = 0          # SET sector; 0 when sector_file is set
    sector_file: str = ""      # OpenNeoUA external .sector (Data/... path)
    power: int = 0
    energy: int = 0
    production_cost: int = 0
    building_time: float | None = None
    description: str = ""
    script_class: str = ""
    type_icon: str = ""
    source: str = ""
    debug_note: str = ""
    guns: list[GunMount] = field(default_factory=list)
    enabled_factions: set = field(default_factory=set)
    tint: tuple[int, int, int, int] = WHITE_TINT
    decoration: DecorationVisual = field(default_factory=DecorationVisual)
    # Turret role of each mount (gun_subtype); empty when the vehicles are not known.
    gun_kinds: tuple[str, ...] = ()

    @property
    def is_radar(self) -> bool:
        return self.model.casefold() == "radar"

    @property
    def has_power(self) -> bool:
        return self.model.casefold() == "kraftwerk" and self.power > 0

    @property
    def has_guns(self) -> bool:
        return bool(self.guns)

    @property
    def is_debug(self) -> bool:
        if "debug" in self.debug_note.casefold():
            return True
        upper = self.name.upper()
        if upper.startswith(("GEM", "GATE")) and self.model.casefold() in ("building", "sector"):
            return True
        return (self.model.casefold() in ("building", "sector") and self.power == 0
                and not self.guns and self.energy == 0)

    @property
    def energy_levels(self) -> int:
        """Number of glowing energy icons above the building (1-4)."""
        return power_energy_levels(self.power) if self.has_power else 0

    @property
    def kinds(self) -> tuple[str, ...]:
        out = []
        if self.has_power:
            out.append("power")
        mounted = set(self.gun_kinds) or {"flak"}
        if self.has_guns and not self.is_radar and mounted & {"flak", "mg"}:
            out.append("flak")
        if self.has_guns and "spawner" in mounted:
            out.append("spawner")
        if self.is_radar:
            out.append("radar")
        if not out:
            out.append("system" if self.is_debug else "structure")
        return tuple(out)


def _decode(data: bytes) -> str:
    try:
        return data.decode("utf-8")
    except UnicodeDecodeError:
        return data.decode("cp1252", errors="replace")


def _number(raw: str, default: int = 0) -> int:
    try:
        value = raw.strip().split()[0]
        return int(value, 0) if value.lower().startswith(('0x', '-0x', '+0x')) else int(float(value))
    except (ValueError, OverflowError, IndexError):
        return default


def _sector_fields(raw: str) -> dict:
    """sec_type = <SET sector> or <Data/....sector>; invalid values keep 0 like the engine."""
    from studio.formats.sector_file import sector_reference
    sector_file, number = sector_reference(raw)
    return {"sec_type": number, "sector_file": sector_file}


def parse_building_text(text: str, source: str = "", result=None) -> dict[int, BuildingDef]:
    result = {} if result is None else result
    for match in _BEGIN.finditer(text):
        bid = int(match.group(2))
        previous = result.get(bid) if match.group(1).casefold() == 'modify' else None
        tail = text[match.end():]
        lines = []
        depth = 0
        for raw in tail.splitlines():
            code = raw.split(';', 1)[0].strip().lower()
            if code.startswith('begin_'):
                depth += 1
            elif code == 'end':
                if depth:
                    depth -= 1
                else:
                    break
            elif not depth:
                lines.append(raw)
        body = '\n'.join(lines)
        values: dict[str, str] = {}
        last_values: dict[str, str] = {}
        debug_note = ""
        for assign in _ASSIGN.finditer(body):
            key = assign.group(1).strip().lower()
            raw = assign.group(2).strip()
            comment = ""
            semi = raw.find(";")
            if semi >= 0:
                comment = raw[semi + 1:]
                raw = raw[:semi]
            cleaned = raw.strip()
            values[key] = cleaned
            last_values[key] = cleaned
            if "debug" in comment.casefold():
                debug_note += comment.strip() + " "
        guns: dict[int, dict] = {}
        slot = None
        for line in body.splitlines():
            code = line.split(";", 1)[0]
            if "=" not in code:
                continue
            key, _, raw = code.partition("=")
            key, raw = key.strip().lower(), raw.strip()
            if not key.startswith("sbact_"):
                continue
            # sbact_act selects the current gun slot.
            if key == "sbact_act":
                slot = parse_bounded_int(raw, 0, 65535)
                continue
            if slot is None:
                continue
            if key == "sbact_vehicle" and parse_bounded_int(raw, 0, 255) is None:
                continue
            entry = guns.setdefault(slot, {})
            entry[key[6:]] = raw
        mounts: list[GunMount] = []
        inherited = previous.guns if previous is not None else []
        for slot in range(max(max(guns, default=-1), len(inherited) - 1) + 1):
            entry = guns.get(slot, {})
            old = inherited[slot] if slot < len(inherited) else GunMount(0)
            vehicle = parse_bounded_int(str(entry.get("vehicle", old.vehicle)), 0, 255)
            if vehicle <= 0:
                break

            def triplet(prefix: str, fallback: tuple[float, float, float]):
                try:
                    return (float(str(entry.get(f"{prefix}_x", fallback[0])).split()[0]),
                            float(str(entry.get(f"{prefix}_y", fallback[1])).split()[0]),
                            float(str(entry.get(f"{prefix}_z", fallback[2])).split()[0]))
                except (ValueError, IndexError):
                    return fallback

            mounts.append(GunMount(
                vehicle, triplet("pos", old.pos),
                triplet("dir", old.direction)))
        from .vehicle_defs import _positive_scale, _script_int, _script_tuple, parse_tint

        prev_dec = previous.decoration if previous is not None else DecorationVisual()
        decoration = DecorationVisual(
            mode=(last_values["particle_fx_mode"].strip('"').strip().lower()
                  if "particle_fx_mode" in last_values else prev_dec.mode),
            vp=(_script_int(last_values["particle_fx_vp"], prev_dec.vp)
                if "particle_fx_vp" in last_values else prev_dec.vp),
            base=(last_values["particle_fx_base"].strip('"')
                  if "particle_fx_base" in last_values else prev_dec.base),
            three_ds=(last_values["particle_fx_3ds"].strip('"')
                      if "particle_fx_3ds" in last_values else prev_dec.three_ds),
            scale=(_positive_scale(last_values["particle_fx_scale_xyz"], prev_dec.scale)
                   if "particle_fx_scale_xyz" in last_values else prev_dec.scale),
            tint=(parse_tint(last_values["particle_fx_tint"])
                  if "particle_fx_tint" in last_values else prev_dec.tint),
            offset=(_script_tuple(last_values["particle_fx_offset_xyz"], prev_dec.offset)
                    if "particle_fx_offset_xyz" in last_values else prev_dec.offset),
        )
        tint = (parse_tint(last_values["tint"])
                if "tint" in last_values else (previous.tint if previous is not None else WHITE_TINT))
        definition = BuildingDef(
            id=bid,
            name=values.get("name", f"Building {bid}"),
            model=values.get("model", ""),
            **_sector_fields(values.get("sec_type", "0")),
            power=_number(values.get("power", "0")),
            energy=_number(values.get("energy", "0")),
            production_cost=_number(values.get("production_cost", "0")),
            building_time=parse_building_time(values.get("building_time", "")),
            description=values.get("building_description", values.get("description", "")),
            script_class=values.get("model", ""),
            type_icon=values.get("type_icon", "").strip(),
            source=source,
            debug_note=debug_note.strip(),
            guns=mounts,
            tint=tint,
            decoration=decoration,
        )
        if previous is not None:
            for key in ('name', 'model', 'sec_type', 'power', 'energy', 'production_cost', 'building_time', 'type_icon'):
                if key not in values:
                    setattr(definition, key, getattr(previous, key))
            if 'sec_type' not in values:    # one key sets both the sector number and the sector file
                definition.sector_file = previous.sector_file
            if "building_description" not in values and "description" not in values:
                definition.description = previous.description
            if "model" not in values:
                definition.script_class = previous.script_class
            if not guns:
                definition.guns = previous.guns
            definition.enabled_factions = set(previous.enabled_factions)
        for key, raw in _ASSIGN.findall(body):
            faction = parse_bounded_int(raw, 0, 7)
            if faction is None:
                continue
            if key.casefold() == 'enable':
                definition.enabled_factions.add(faction)
            elif key.casefold() == 'disable':
                definition.enabled_factions.discard(faction)
        result[bid] = definition
    return result


def load_building_files(scripts_dir: Path, extra: str = '', vehicles=None) -> dict[int, BuildingDef]:
    """Merge prototypes in the installation's manifest/include order.

    ``vehicles`` (``load_vehicle_files``) resolves the role of each mounted turret; it is read
    from the same scripts when not given.
    """
    from .script_catalog import script_texts
    merged: dict[int, BuildingDef] = {}
    for text, source in script_texts(scripts_dir, extra, with_source=True):
        parse_building_text(text, source, merged)
    if any(definition.guns for definition in merged.values()):
        if vehicles is None:
            from .vehicle_defs import load_vehicle_files
            vehicles = load_vehicle_files(scripts_dir, extra)
        for definition in merged.values():
            # Only actual GUN prototypes become mounted actors in the engine.
            definition.guns = [mount for mount in definition.guns
                               if mount.vehicle in vehicles and vehicles[mount.vehicle].gun_subtype]
            definition.gun_kinds = tuple(vehicles[mount.vehicle].gun_subtype for mount in definition.guns)
    return merged




def is_special_building(definition) -> bool:
    """Use the same optional-building filter in placement and Tech palettes."""
    return not (getattr(definition, 'has_power', False) or
                getattr(definition, 'is_radar', False) or
                getattr(definition, 'has_guns', False))
