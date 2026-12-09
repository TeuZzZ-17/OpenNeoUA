"""Local copies of set resources for external sectors (``<sector folder>/Original/``).

An external sector stays independent of the set it is loaded in when everything it takes from a
set travels with it. Those files are original game data or derived from it: they are made only
from the user's own installation, only inside ``Original/``, which git ignores and every archive
or package export leaves out. The engine and Studio search that folder after the sector's own
files and before the active set.

Layout, per resource a sector needs::

    Original/NAME.BASE                       standalone copy of a SET.BAS model named in .sector
    Original/<skeleton or animation path>    as written in the BASE or .sector (Skeleton/X.sklt)
    Original/Textures/Set<N>/<texture>       one copy per installed set, in that set's colours

A texture that only one set has (a texture derived from that set's originals) is recoloured for
the other sets with the colour mapping the sets themselves use: all sets share one palette and
draw the same images recoloured, so an RGB fit on the textures every set has, weighted towards
those whose hues match the texture, gives one palette index table per pair of sets.
"""

from __future__ import annotations

import re
import tempfile
from functools import lru_cache
from pathlib import Path, PurePosixPath

from map_editor import bootstrap
from studio.assets.family import load_asset_family
from studio.assets.mapping import export_base_object_bytes
from studio.formats.images import encode_ilbm, parse_ilbm_bytes, parse_pal_file
from studio.formats.sector_file import read_sector, resolve_sector_file
from studio.formats.setbas import SetBasArchive, read_setbas

ORIGINAL_FOLDER = "Original"
SET_NUMBERS = range(1, 8)
RESOURCE_KINDS = ("skeleton", "texture", "animation")


def is_original_path(relative: str | Path) -> bool:
    """True for a path inside an ``Original/`` folder (compared case-insensitively)."""
    return any(part.casefold() == ORIGINAL_FOLDER.casefold() for part in PurePosixPath(str(relative).replace("\\", "/")).parts)


@lru_cache(maxsize=None)
def _set_archive(set_number: int, setbas_path: str) -> SetBasArchive:
    return read_setbas(setbas_path)


def installed_set_archives() -> dict[int, SetBasArchive]:
    """SET.BAS of every installed set, by set number."""
    archives = {}
    for number in SET_NUMBERS:
        try:
            folder = bootstrap.set_dir(number)
        except RuntimeError:
            return archives
        objects = bootstrap.find_ci(folder, "objects") if folder.is_dir() else None
        setbas = bootstrap.find_ci(objects, "set.bas") if objects else None
        if setbas is not None and setbas.is_file():
            archives[number] = _set_archive(number, str(setbas))
    return archives


def _safe_relative(raw_ref: str) -> PurePosixPath | None:
    path = PurePosixPath(raw_ref.replace("\\", "/").split(":")[-1].lstrip("/"))
    if not path.parts or any(part in ("", ".", "..") for part in path.parts):
        return None
    return path


def _payload(archive: SetBasArchive, name: str) -> bytes | None:
    found = archive.find(name)
    if not found or found[0].error or found[0].payload_source == "none":
        return None
    return archive.payload_bytes(found[0])


def texture_copies(name: str, archives: dict[int, SetBasArchive]) -> dict[str, bytes]:
    """``Textures/Set<N>/<name>`` from every set archive that has the texture."""
    file_name = PurePosixPath(name.replace("\\", "/")).name
    copies = {}
    for number, archive in sorted(archives.items()):
        data = _payload(archive, file_name)
        if data is not None:
            copies[f"Textures/Set{number}/{file_name}"] = data
    return copies


def _ilbm_textures(archive: SetBasArchive) -> dict[str, object]:
    textures = {}
    for resource in archive.resources:
        if resource.class_id.lower() != "ilbm.class" or resource.error or resource.payload_source == "none":
            continue
        try:
            image = parse_ilbm_bytes(archive.payload_bytes(resource))
        except Exception:      # a resource the reader does not decode is no colour sample
            continue
        if image.pixels is not None:
            textures.setdefault(PurePosixPath(resource.resource_name.replace("\\", "/")).name.casefold(), image)
    return textures


def recolor_table(archives: dict[int, SetBasArchive], source: int, target: int,
                  sample: bytes = b"") -> bytes:
    """Palette index table that redraws ``source``-set pixels in the colours of set ``target``.

    The textures every set has are recoloured copies of each other. A linear RGB transform is
    fitted on their pixel pairs; with ``sample`` (the pixels to recolour) each texture counts by
    how much its hues overlap the sample, brightness aside, so a texture derived from one
    original (even darkened) follows that original's recolour.
    """
    import numpy as np
    textures, palette = _texture_pairs(archives[source], archives[target])
    if palette is None or not textures:
        return bytes(range(256))
    colours = np.array(palette[:256], dtype=np.float64)
    wanted = _hue_histogram(colours[np.frombuffer(sample, dtype=np.uint8)]) if sample else None
    rows, values, weights = [], [], []
    for one, two in textures.values():
        weight = float(np.minimum(wanted, _hue_histogram(colours[one])).sum()) if wanted is not None else 1.0
        if weight > 0.02:
            rows.append(colours[one]); values.append(colours[two])
            weights.append(np.full(len(one), weight))
    if not rows:
        return bytes(range(256))
    x = np.hstack((np.vstack(rows), np.ones((sum(len(r) for r in rows), 1))))
    w = np.sqrt(np.concatenate(weights))[:, None]
    matrix, *_ = np.linalg.lstsq(x * w, np.vstack(values) * w, rcond=None)
    mapped = np.clip(np.hstack((colours, np.ones((len(colours), 1)))) @ matrix, 0, 255)
    distance = ((mapped[:, None, :] - colours[None, :, :]) ** 2).sum(axis=2)
    table = bytearray(range(256))
    table[:len(colours)] = bytes(int(i) for i in distance.argmin(axis=1))
    return bytes(table)


def _hue_histogram(rgb):
    """Normalised 8 x 8 histogram of the chromaticity of ``rgb`` pixels (brightness ignored)."""
    import numpy as np
    total = rgb.sum(axis=1) + 1e-6
    r = np.minimum((rgb[:, 0] / total * 8).astype(int), 7)
    g = np.minimum((rgb[:, 1] / total * 8).astype(int), 7)
    histogram = np.bincount(r * 8 + g, minlength=64).astype(np.float64)
    return histogram / max(1.0, histogram.sum())


_TEXTURE_PAIRS: dict[tuple[str, str], tuple] = {}


def _texture_pairs(source: SetBasArchive, target: SetBasArchive):
    """{texture: (source pixels, target pixels)} of the textures both sets have, and the palette."""
    import numpy as np
    key = (str(source.path), str(target.path))
    if key not in _TEXTURE_PAIRS:
        a, b = _ilbm_textures(source), _ilbm_textures(target)
        pairs, palette = {}, None
        for name in a.keys() & b.keys():
            one, two = a[name], b[name]
            if (one.width, one.height) != (two.width, two.height):
                continue
            palette = palette or one.palette or two.palette
            step = max(1, len(one.pixels) // 8192)      # an even sample keeps the fit fast
            pairs[name] = (np.frombuffer(one.pixels, dtype=np.uint8)[::step],
                           np.frombuffer(two.pixels, dtype=np.uint8)[::step])
        if palette is None:
            # SET.BAS textures are VBMP without colours: the set palette (the same in every set).
            from studio.assets.setbas_export import find_external_palette
            pal = find_external_palette(Path(source.path))
            palette = parse_pal_file(pal) if pal is not None else None
        _TEXTURE_PAIRS[key] = (pairs, palette)
    return _TEXTURE_PAIRS[key]


def recolor_ilbm(data: bytes, table: bytes) -> bytes:
    image = parse_ilbm_bytes(data)
    image.pixels = image.pixels.translate(table)
    return encode_ilbm(image, image.palette, image.source_name)


def _set_of(path: Path) -> int:
    for part in path.parts:
        match = re.fullmatch(r"set(\d+)", part, re.IGNORECASE)
        if match:
            return int(match[1])
    return 0


def sector_original_files(folder: Path, archives: dict[int, SetBasArchive],
                          prefer_set: int = 3, extra_bases: dict[str, Path] | None = None) -> dict[str, bytes]:
    """Everything a sector folder still takes from a set, for every installed set ({path: bytes}).

    Our BASE files are resolved once per set: SET.BAS resources come from that set's archive,
    files outside the folder (a set's Loose folder, shared texture pools) are copied, and a
    texture missing in a set is recoloured from the copy of ``prefer_set`` (else any set).
    Collision skeletons named in the .sector that the folder lacks come from SET.BAS.
    The sector's own transitions (``slurp``) are resolved the same way; ``extra_bases``
    ({name: file}) are set files copied as ``name`` (the transitions of the set it comes from).
    """
    folder = Path(folder).resolve()
    sector = read_sector(next(p for p in folder.iterdir() if p.suffix.casefold() == ".sector"))
    copies: dict[str, bytes] = {}
    textures: dict[str, dict[int, bytes]] = {}
    needed: dict[str, set[int]] = {}

    def local(path: Path) -> bool:
        path = path.resolve()
        return path.is_relative_to(folder) and not is_original_path(path.relative_to(folder))

    bases = [folder / model.visual for model in sector.models
             if model.visual.casefold().endswith(".base") and (folder / model.visual).is_file()]
    for file in sector.slurps.values():
        found = resolve_sector_file(folder, file)
        if file not in (extra_bases or {}) and found.is_file():
            bases.append(found)
    for name, source in (extra_bases or {}).items():
        copies[name] = Path(source).read_bytes()
        bases.append(Path(source))
    for base in bases:
        for number, archive in sorted(archives.items()):
            family = load_asset_family(base, [], {}, archive, active_set=number)
            for dependency in family.dependencies:
                relative = _safe_relative(dependency.raw_ref)
                if dependency.kind not in RESOURCE_KINDS or relative is None:
                    continue
                name = relative.name
                resolved = Path(dependency.resolved_path) if dependency.resolved_path else None
                texture = dependency.kind == "texture"
                if texture and resolved is not None and local(resolved):
                    # Our own texture: only a copy made for another set needs a recolour.
                    owner = _set_of(resolved.relative_to(folder))
                    if owner and owner != number:
                        textures.setdefault(name.casefold(), {}).setdefault(owner, resolved.read_bytes())
                        needed.setdefault(name.casefold(), set()).add(number)
                    continue
                if resolved is not None and local(resolved):
                    continue
                if dependency.resolution_source == "SET.BAS":
                    data = _payload(archive, dependency.raw_ref)
                elif resolved is not None and resolved.is_file():
                    data = resolved.read_bytes()
                else:
                    data = None
                if texture:
                    if data is not None:
                        textures.setdefault(name.casefold(), {}).setdefault(number, data)
                        copies[f"Textures/Set{number}/{name}"] = data
                    else:
                        needed.setdefault(name.casefold(), set()).add(number)
                elif data is not None:
                    copies.setdefault(relative.as_posix(), data)
    for key, sets in needed.items():
        sources = textures.get(key, {})
        if not sources:
            continue
        source = prefer_set if prefer_set in sources else min(sources)
        name = next((Path(n).name for n in (f for f in copies) if Path(n).name.casefold() == key), None)
        for number in sorted(sets - set(sources)):
            if number in archives and source in archives:
                pixels = parse_ilbm_bytes(sources[source]).pixels or b""
                data = recolor_ilbm(sources[source], recolor_table(archives, source, number, pixels))
                copies[f"Textures/Set{number}/{name or key.upper()}"] = data
    for model in sector.models:
        collision = model.collision
        relative = _safe_relative(collision) if collision else None
        if relative is None or any(bootstrap.find_ci(folder, p) for p in (relative.as_posix(), relative.name)):
            continue
        for number in sorted(archives, key=lambda n: (n != prefer_set, n)):
            data = _payload(archives[number], collision)
            if data is not None:
                copies.setdefault(relative.as_posix(), data)
                break
    return copies


def set_model_copies(base_object, source: SetBasArchive, base_name: str,
                     archives: dict[int, SetBasArchive]) -> dict[str, bytes]:
    """A SET.BAS model as a standalone BASE plus its skeletons, animations and textures of every set."""
    data = export_base_object_bytes(source.data, base_object)
    copies = {base_name: data}
    with tempfile.TemporaryDirectory(prefix="original-copy-") as directory:
        base_file = Path(directory) / base_name
        base_file.write_bytes(data)
        family = load_asset_family(base_file, [], {}, source)
        for dependency in family.dependencies:
            relative = _safe_relative(dependency.raw_ref)
            if dependency.resolution_source != "SET.BAS" or relative is None:
                continue
            if dependency.kind == "texture":
                copies.update(texture_copies(relative.name, archives))
            else:
                payload = _payload(source, dependency.raw_ref)
                if payload is not None:
                    copies.setdefault(relative.as_posix(), payload)
    return copies
