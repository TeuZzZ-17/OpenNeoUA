"""Faction special ability definitions (new_ability blocks, OpenNeoUA only).

Only the scripts the game really loads are read, so an installation without
ability scripts yields an empty catalogue and the editor offers nothing new.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from pathlib import Path

from studio.exchange.portable import find_existing_path

from .script_catalog import script_texts

_BEGIN = re.compile(r"(new|modify)_ability\s*=?\s*(\d+)", re.I)
MAX_ABILITY_ID = 255  # SPECIAL_ABILITY_ID_MAX in the engine
_ASSIGN = re.compile(r"([A-Za-z_0-9]+)\s*=\s*(.+)")


@dataclass
class AbilityDef:
    ability_id: int
    script_name: str = ""
    icon: str = ""
    enabled_factions: set[int] = field(default_factory=set)
    description: str = ""

    @property
    def name(self) -> str:
        """Readable name; scripts write underscores instead of spaces."""
        return self.script_name.replace("_", " ")


def parse_ability_text(text: str, merged: dict[int, AbilityDef] | None = None) -> dict[int, AbilityDef]:
    """Read the new_ability blocks of one script text; a repeated ID replaces the earlier one."""
    abilities = {} if merged is None else merged
    current, nested = None, 0
    for line in text.splitlines():
        # The engine reads the rest of a ';#!' line as active code.
        code = line.split(";#!", 1)[-1].split(";", 1)[0].strip()
        begin = _BEGIN.fullmatch(code)
        if begin:
            ability_id, nested = int(begin[2]), 0
            current = abilities.get(ability_id)
            if begin[1].casefold() == "new" and 1 <= ability_id <= MAX_ABILITY_ID:
                current = abilities[ability_id] = AbilityDef(ability_id)
        elif code.casefold() == "begin_fx":
            nested += 1
        elif code.casefold() == "end":
            if nested:
                nested -= 1
            else:
                current = None
        elif current is not None and not nested and (assign := _ASSIGN.fullmatch(code)):
            key, value = assign[1].casefold(), assign[2].strip().strip('"')
            if key == "name":
                current.script_name = value
            elif key == "description":
                current.description = value
            elif key == "icon":
                current.icon = value
            elif key in ("enable", "disable") and value.isdecimal():
                (current.enabled_factions.add if key == "enable"
                 else current.enabled_factions.discard)(int(value))
    return abilities


def ability_icon_path(scripts_dir: Path, ability: AbilityDef | None) -> Path | None:
    """Icon file of an ability, written relative to the Data folder."""
    if ability is None or not ability.icon:
        return None
    return find_existing_path(Path(scripts_dir).parent, ability.icon.replace("\\", "/"))


def load_ability_files(scripts_dir: Path, extra: str = "") -> dict[int, AbilityDef]:
    abilities: dict[int, AbilityDef] = {}
    for text in script_texts(Path(scripts_dir), extra):
        parse_ability_text(text, abilities)
    return dict(sorted(abilities.items()))
