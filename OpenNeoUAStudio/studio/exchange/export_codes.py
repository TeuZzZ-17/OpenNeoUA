"""One random code per exported model.

Every export (Lite, Full, .ONUA archive, Genesis) names the BASE, its skeletons and its
animations with the same fresh code, e.g. ``A24721.BASE``, ``A24721.sklt``, ``A24721.ANM``.
With several skeletons or animations the code gets a number: ``A24721_1.ANM``, ``A24721_2.ANM``.
Textures, REMAP and PALETTE keep their names. The BASE cites the new names.
"""

from __future__ import annotations

import secrets
import string
import struct
from pathlib import Path

_LETTERS = string.ascii_uppercase
_ALNUM = string.ascii_uppercase + string.digits
_NAME_CHUNKS = (b"NAME", b"STRC")


def new_code(folder: Path | None = None) -> str:
    """A letter and five letters/digits ("A24721"); never one a file in ``folder`` already uses."""

    taken = set()
    if folder is not None and Path(folder).is_dir():
        taken = {item.stem.casefold().split("_")[0] for item in Path(folder).iterdir()}
    while True:
        code = secrets.choice(_LETTERS) + "".join(secrets.choice(_ALNUM) for _ in range(5))
        if code.casefold() not in taken:
            return code


def _parse(data: bytes, offset: int, end: int) -> list:
    nodes = []
    while offset < end:
        chunk_id = data[offset:offset + 4]
        size = struct.unpack(">I", data[offset + 4:offset + 8])[0]
        body = data[offset + 8:offset + 8 + size]
        if chunk_id == b"FORM":
            nodes.append(["F", body[:4], _parse(data, offset + 12, offset + 8 + size)])
        else:
            nodes.append(["C", chunk_id, body])
        offset += 8 + size + (size & 1)
    return nodes


def _build(node: list) -> bytes:
    if node[0] == "C":
        body = node[2]
        return node[1] + struct.pack(">I", len(body)) + body + (b"\0" if len(body) & 1 else b"")
    body = node[1] + b"".join(_build(child) for child in node[2])
    return b"FORM" + struct.pack(">I", len(body)) + body + (b"\0" if len(body) & 1 else b"")


def _leaves(nodes: list):
    for node in nodes:
        if node[0] == "F":
            yield from _leaves(node[2])
        elif node[1] in _NAME_CHUNKS:
            yield node


def _replace_name(body: bytes, old: bytes, new: bytes) -> bytes:
    """``old`` as a whole file name in ``body``: after a folder or a header byte, before the end."""

    lower, wanted, start = body.lower(), old.lower(), 0
    while True:
        index = lower.find(wanted, start)
        if index < 0:
            return body
        end = index + len(old)
        before_ok = index == 0 or body[index - 1:index] in (b"/", b"\\", b":") or body[index - 1] < 0x20
        after_ok = end == len(body) or body[end] == 0
        if before_ok and after_ok:
            body = body[:index] + new + body[end:]
            lower = body.lower()
            start = index + len(new)
        else:
            start = index + 1


def rename_references(base_bytes: bytes, renames: dict[str, str]) -> bytes:
    """BASE bytes whose citations of the files in ``renames`` (old name -> new name) are replaced.

    The folder part of a citation ("Skeleton/") stays; chunk sizes are rebuilt, so any length works.
    """

    nodes = _parse(base_bytes, 0, len(base_bytes))
    if b"".join(_build(node) for node in nodes) != base_bytes:
        raise ValueError("BASE chunk layout is not reproducible; names left unchanged")
    for node in _leaves(nodes):
        for old, new in renames.items():
            node[2] = _replace_name(node[2], old.encode("latin-1"), new.encode("latin-1"))
    return b"".join(_build(node) for node in nodes)


def _numbered(code: str, files: list[Path]) -> dict[Path, str]:
    names = {}
    for index, path in enumerate(files, 1):
        stem = code if len(files) == 1 else f"{code}_{index}"
        names[path] = stem + path.suffix
    return names


def codify_stage(base_file: Path, skeletons: list[Path], animations: list[Path],
                 code: str | None = None) -> dict[Path, Path]:
    """Rename a staged BASE, its skeletons and animations to one code and fix the BASE.

    All files sit in one staging folder. Returns ``{old path: new path}`` for every file
    renamed, the BASE included. Textures, REMAP and PALETTE are not passed in and stay.
    """

    base_file = Path(base_file)
    code = code or new_code(base_file.parent)
    skeletons = list(dict.fromkeys(skeletons))
    animations = list(dict.fromkeys(animations))
    new_names = {base_file: code + base_file.suffix}
    new_names.update(_numbered(code, skeletons))
    new_names.update(_numbered(code, animations))
    cited = {path.name: name for path, name in new_names.items() if path != base_file}
    rewritten = rename_references(base_file.read_bytes(), cited)
    base_file.write_bytes(rewritten)
    mapping = {}
    for path, name in new_names.items():
        target = path.with_name(name)
        if target != path:
            path.rename(target)
        mapping[path] = target
    return mapping
