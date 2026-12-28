"""Read-only lookups for assistants: parameter guide, script definitions and level files.

One small answer instead of a 200-500 KB file: Vehicles.cfg alone is far larger than any question about it.
"""

from __future__ import annotations

import re
from collections import Counter
from pathlib import Path

from studio_mcp import core

GUIDE_NAME = "OpenNeoUA_Parameter_Guide_EN.md"
_GUIDE_LINE = re.compile(r"^- (?P<marker>[🔵🟢]+) (?P<syntax>[^*].*?) — (?P<text>.*)$")
_DEFINITION = re.compile(r"^\s*(?P<verb>new|modify)_(?P<kind>[a-z][a-z0-9_]*)\s+(?P<id>-?\d+)\b", re.IGNORECASE)
_ASSIGNMENT = re.compile(r"^\s*(?P<key>\w+)(?:\s*=\s*(?P<value>.*?))?\s*$")

# Definition kind -> script under Data/Scripts that holds it.
SCRIPTS = {"vehicle": "Vehicles.cfg", "weapon": "Weapons.cfg", "building": "Buildings.cfg", "buff": "Buffs.cfg",
           "debuff": "Debuffs.cfg", "field": "Fields.cfg", "atmospheric_effect": "Atmospheric_Effects.cfg", "superitem": "SuperItems.cfg",
           "ability": "Abilities.cfg", "decal": "Ground_Decals.cfg"}


# --- parameter guide ---------------------------------------------------------


def _guide_path() -> Path:
    for folder in (core.data_root().parent, core.STUDIO_ROOT.parent):
        if (folder / GUIDE_NAME).is_file():
            return folder / GUIDE_NAME
    raise core.McpToolError(f"{GUIDE_NAME} not found next to the Data folder")


def parse_guide(text: str) -> list[dict]:
    """Every documented parameter with the '## chapter > ### paragraph' it belongs to."""
    chapter = paragraph = ""
    entries = []
    for number, line in enumerate(text.splitlines(), 1):
        if line.startswith("## "):
            chapter, paragraph = line[3:].strip(), ""
        elif line.startswith("### "):
            paragraph = line[4:].strip()
        elif match := _GUIDE_LINE.match(line):
            entries.append({"line": number, "section": " > ".join(filter(None, (chapter, paragraph))),
                            "marker": match["marker"], "syntax": match["syntax"].replace("`", ""),
                            "text": match["text"]})
    return entries


def find_params(query: str, section: str = "", limit: int = 12) -> dict:
    """Parameters whose name matches come first, then those that only mention the words in the description."""
    words = query.lower().split()
    if not words and not section:
        raise core.McpToolError("Give a parameter name, some words, or a section")
    ranked = []
    for entry in parse_guide(_guide_path().read_text(encoding="utf-8")):
        if section.lower() not in entry["section"].lower():
            continue
        names = [part.split("=")[0].strip().lower() for part in re.split(r"[/,]", entry["syntax"])]
        haystack = f"{entry['syntax']} {entry['text']}".lower()
        if not all(word in haystack for word in words):
            continue
        joined = "_".join(words)
        rank = 0 if joined in names else 1 if all(any(w in n for n in names) for w in words) else 2
        ranked.append((rank, entry["line"], entry))
    ranked.sort(key=lambda item: item[:2])
    limit = max(1, limit)
    return {"found": len(ranked), "shown": min(len(ranked), limit), "legend": "🔵 vanilla, 🟢 OpenNeoUA, 🔵🟢 extended",
            "parameters": [entry for _rank, _line, entry in ranked[:limit]]}


# --- script definitions ------------------------------------------------------


def _code(line: str) -> str:
    """The active part of a script line (comments start with ; # or //)."""
    return re.split(r";|//|#", line, maxsplit=1)[0].strip()


def parse_definitions(text: str, kind: str) -> list[dict]:
    """new_/modify_ blocks of one kind: id, verb, name, line span and the raw lines between them."""
    lines = text.splitlines()
    found, index = [], 0
    while index < len(lines):
        match = _DEFINITION.match(_code(lines[index]))
        if match is None or match["kind"].lower() != kind:
            index += 1
            continue
        depth, end = 1, index + 1
        while end < len(lines):
            token = (_code(lines[end]).split(None, 1) or [""])[0].lower()
            if token == "begin" or token.startswith("begin_"):
                depth += 1
            elif token == "end":
                depth -= 1
                if depth == 0:
                    break
            end += 1
        block = {"id": int(match["id"]), "verb": match["verb"].lower(), "first": index + 1,
                 "last": min(end, len(lines) - 1) + 1, "lines": lines[index:end + 1]}
        block["values"] = _top_values(block["lines"])
        block["name"] = next((value for key, value in block["values"] if key == "name"), "")
        found.append(block)
        index = end + 1
    return found


def _top_values(lines: list[str]) -> list[tuple[str, str]]:
    """Top-level assignments and bare flags, excluding nested blocks."""
    depth, values = 0, []
    for line in lines[1:-1]:
        code = _code(line)
        token = (code.split(None, 1) or [""])[0].lower()
        if token == "begin" or token.startswith("begin_"):
            depth += 1
        elif token == "end":
            depth -= 1
        elif depth == 0 and (match := _ASSIGNMENT.match(code)):
            values.append((match["key"].lower(), match["value"] or ""))
    return values


def _matches(block: dict, which: str) -> bool:
    """which: an id, 'key' (has it), 'key=value', or part of the name."""
    which = which.strip().lower()
    if re.fullmatch(r"-?\d+", which):
        return block["id"] == int(which)
    if "=" in which:
        key, value = (part.strip() for part in which.split("=", 1))
        return any(k == key and value == v.lower() for k, v in block["values"])
    return which.replace(" ", "_") in block["name"].lower().replace(" ", "_") or \
        any(k == which for k, _v in block["values"])


def find_definitions(kind: str, which: str = "", keys: list[str] | None = None, full: bool = False,
                     limit: int = 60) -> dict:
    """List definitions (id and name), or show the chosen ones: a single match is shown whole."""
    kind = kind.strip().lower().removeprefix("new_").rstrip("s")
    kind = {"abilitie": "ability", "specialability": "ability", "ground_decal": "decal"}.get(kind, kind)
    if kind not in SCRIPTS:
        raise core.McpToolError(f"Unknown kind {kind!r}. Kinds: {', '.join(SCRIPTS)}")
    path = core.resolve_existing(f"Scripts/{SCRIPTS[kind]}")
    blocks = [b for b in parse_definitions(path.read_text(encoding="utf-8", errors="replace"), kind)
              if not which.strip() or _matches(b, which)]
    if not blocks:
        raise core.McpToolError(f"No {kind} matches {which!r} in {path.name}")
    whole = full or (len(blocks) == 1 and not keys)
    wanted = [key.lower() for key in keys or []]
    limit = max(1, limit)
    rows = []
    for block in blocks[:limit]:
        row = {"id": block["id"], "name": block["name"], "lines": f"{block['first']}-{block['last']}"}
        if block["verb"] == "modify":
            row["verb"] = "modify"
        if wanted:
            row["values"] = {key: [v for k, v in block["values"] if k == key] for key in wanted
                             if any(k == key for k, _v in block["values"])}
        if whole:
            row["text"] = "\n".join(line.rstrip() for line in block["lines"] if line.strip())
        rows.append(row)
    return {"file": str(path), "found": len(blocks), "shown": len(rows), "definitions": rows}


# --- levels ------------------------------------------------------------------


def _level_path(level: str) -> Path:
    """A path, or a level file name / number such as 'L0101' or '15' found under Data/Levels."""
    wanted = level.strip()
    if not wanted:
        raise core.McpToolError("Give a level: a path, or a name such as L0101")
    direct = Path(wanted) if Path(wanted).is_absolute() else core.data_root() / wanted
    if direct.is_file():
        return direct
    stem = Path(wanted).stem.lower()
    files = [p for p in sorted((core.data_root() / "Levels").rglob("*")) if p.suffix.lower() == ".ldf"]
    hits = [p for p in files if p.stem.lower() == stem] or \
        [p for p in files if stem.isdigit() and p.stem.lower() == f"l{int(stem):02d}{int(stem):02d}"]
    if len(hits) != 1:
        names = ", ".join(p.stem for p in (hits or files)[:20])
        raise core.McpToolError(f"{len(hits)} levels match {level!r}. Some names: {names}")
    return hits[0]


def level_report(level: str) -> dict:
    """What a level contains. The map checks need Qt and run in level_worker.py."""
    from map_editor.core.ldf_model import load_ldf
    path = _level_path(level)
    doc = load_ldf(path)
    owners = Counter(int(value) for row in doc.grids["own"] for value in row)
    buildings = Counter(int(str(value), 16) for row in doc.grids["blg"] for value in row)
    buildings.pop(0, None)
    return {"file": str(path), "title": doc.lvl_info["title"], "set": doc.set_number,
            "size": f"{doc.mw} x {doc.mh}", "sky": doc.lvl_info["sky"], "filter": doc.lvl_info["filter"],
            "atmospheric_effect_id": doc.lvl_info.get("atmospheric_effect_id", -1),
            "player_owner": doc.player_owner,
            "sectors_by_owner": dict(sorted(owners.items())), "buildings": dict(sorted(buildings.items())),
            "host_stations": [{"owner": h["owner"], "vehicle": h["veh"], "cell": [h["x"], h["y"]]}
                              for h in doc.host_stations],
            "squads": len(doc.squads), "gates": len(doc.gates), "superitems": len(doc.items), "gems": len(doc.gems)}
