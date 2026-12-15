"""Genesis of a loaded model as a standalone BASE, shared by the Entity Designer.

``prepare_genesis`` converts a copy of one model (a loose BASE or a SET.BAS object)
without touching the loaded one. ``write_genesis`` saves it as a BASE beside the
files it needs that are ours: loose skeletons and the new .ANM files, all named after the BASE the user
chose. Resources of
the installed SET (skeletons, GENES3-1.ANM, FX2.ILBM...) stay references and are
never copied.
"""

from __future__ import annotations

import copy
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

from studio.assets.family import (
    AssetFamily, FamilyObject, _external_texture_files, load_asset_family,
    rebuild_materials,
)
from studio.assets.mapping import (
    MappingEditError, export_base_object_bytes, save_model_base_copy,
)
from studio.exchange.export_codes import codify_stage
from studio.exchange.portable import backup_existing_file, commit_verified_files
from studio.formats.animation import export_anm_bytes
from studio.rendering.geometry import build_topology_states

from .genesis_generator import generate_genesis


@dataclass
class GenesisDraft:
    """A generated Genesis held in memory, ready to preview or write."""

    family: AssetFamily
    obj: FamilyObject
    base_bytes: bytes
    setbas: Path | None
    # Loose skeleton files of the source (ours): written beside the new BASE.
    skeletons: dict[str, Path] = field(default_factory=dict)
    # Files the source model is read from: the export never overwrites them.
    sources: frozenset[Path] = frozenset()
    folder: tempfile.TemporaryDirectory | None = None

    def close(self) -> None:
        if self.folder is not None:
            self.folder.cleanup()
            self.folder = None


def _is_set_resource(family: AssetFamily, name: str, class_id: str) -> bool:
    archive = family.setbas_archive
    return archive is not None and bool(archive.find(name, class_id))


def _source_files(family: AssetFamily) -> dict[str, Path | str]:
    """Resources of the source as it resolved them: the copy is loaded from a temporary
    folder, where the model's own folder (Textures/Set<N>/...) is out of reach."""

    files: dict[str, Path | str] = dict(family.overrides)
    for refs in (family.texture_refs, family.animation_refs):
        for name, ref in refs.items():
            if ref.path is not None and ref.source != "SET.BAS":
                files.setdefault(name, Path(ref.path))
    return files


def prepare_genesis(family: AssetFamily, fam_obj: FamilyObject,
                    setbas: str | Path | None = None) -> GenesisDraft:
    """Genesis of ``fam_obj`` (with its KIDS), built from a copy of its BASE object."""

    if family is None or family.base_asset is None or family.base_asset.tree is None:
        raise MappingEditError("Load a BASE model first: a 3DS model has no BASE to convert.")
    if fam_obj is None or fam_obj.skeleton is None:
        raise MappingEditError("The model has no skeleton to convert.")
    base_bytes = export_base_object_bytes(family.base_asset.tree.data, fam_obj.base_object)
    roots = []
    for obj in fam_obj.iter_tree():
        ref = obj.skeleton_ref
        if ref is not None and ref.path is not None:
            roots.append(Path(ref.path).parent)
    if family.base_path is not None and Path(family.base_path).suffix.casefold() != ".bas":
        roots.append(Path(family.base_path).parent)
    folder = tempfile.TemporaryDirectory(prefix="onua_genesis_")
    try:
        stem = (fam_obj.base_object.name or "MODEL").replace("/", "_").replace("\\", "_")
        # The resolver also searches the parent folder: keep it empty, never the system temp.
        staged = Path(folder.name) / "model" / f"{stem}.BASE"
        staged.parent.mkdir()
        staged.write_bytes(base_bytes)
        setbas = setbas if setbas is not None else family.setbas_path
        draft_family = load_asset_family(staged, extra_roots=list(dict.fromkeys(roots)),
                                         overrides=_source_files(family), setbas=setbas)
        obj = draft_family.root_object
        if obj is None or obj.skeleton is None:
            raise MappingEditError(
                "This model keeps its surfaces in sub-objects only: generate its Genesis "
                "in the Model Editor.")
        generate_genesis(draft_family, obj)
        # The preview draws the material groups: they must follow the new blocks.
        rebuild_materials(obj, draft_family)
    except Exception:
        folder.cleanup()
        raise
    skeletons = {}
    for current in obj.iter_tree():
        ref = current.skeleton_ref
        if ref is not None and ref.path is not None and ref.source == "loose":
            skeletons[Path(str(current.base_object.skeleton_name).replace("\\", "/")).name] = Path(ref.path)
    sources = [family.base_path, *_source_files(family).values(), *skeletons.values()]
    sources += [current.skeleton_ref.path for current in fam_obj.iter_tree()
                if current.skeleton_ref is not None]
    return GenesisDraft(draft_family, obj, base_bytes,
                        Path(setbas) if setbas is not None else None, skeletons,
                        frozenset(Path(path).resolve() for path in sources if path), folder)


def _new_animations(draft: GenesisDraft) -> dict[str, bytes]:
    """The .ANM files the Genesis blocks play that the installed SET does not hold."""

    names = {block.texture.name for block in draft.obj.base_object.ades
             if block.texture is not None and block.texture.kind == "bmpanim"}
    files = {}
    for name in sorted(names, key=str.casefold):
        animation = next((anm for key, anm in draft.family.animations.items()
                          if key.casefold() == name.casefold()), None)
        if animation is None:
            raise MappingEditError(f"The Genesis animation {name} is missing.")
        if not _is_set_resource(draft.family, name, "bmpanim.class"):
            files[Path(name.replace("\\", "/")).name] = export_anm_bytes(animation)
    return files


def write_genesis(draft: GenesisDraft, target: str | Path) -> list[Path]:
    """Write the Genesis BASE at ``target`` plus the files of ours it needs; returns them.

    The BASE keeps the chosen name and its own files follow it (ABC.BASE, ABC.sklt,
    ABC_1.ANM...). The returned list starts with the BASE.

    Everything is staged and reloaded first: if the new model does not load with all its
    resources, no file is written.
    """

    target = Path(target)
    if target.suffix.casefold() != ".base":
        target = target.with_name(target.name + ".BASE")
    target.parent.mkdir(parents=True, exist_ok=True)
    states = build_topology_states(draft.base_bytes, draft.obj, draft.family.animations)
    with tempfile.TemporaryDirectory(prefix=".genesis_", dir=target.parent) as folder:
        stage = Path(folder)
        save_model_base_copy(draft.base_bytes, [], [], stage / target.name,
                             structural_blocks=states)
        staged_base = stage / target.name
        staged_skeletons, staged_animations = [], []
        for name, source in draft.skeletons.items():
            (stage / name).write_bytes(source.read_bytes())
            staged_skeletons.append(stage / name)
        for name, data in _new_animations(draft).items():
            (stage / name).write_bytes(data)
            staged_animations.append(stage / name)
        code_map = codify_stage(staged_base, staged_skeletons, staged_animations,
                                code=target.stem)
        names = [path.name for path in code_map.values()]
        check = load_asset_family(stage / target.name, setbas=draft.setbas)
        root = check.root_object
        if root is None or root.skeleton is None:
            raise MappingEditError("The new Genesis did not reload with its skeleton; nothing was written.")
        if len(root.base_object.ades) != len(draft.obj.base_object.ades):
            raise MappingEditError("The new Genesis did not reload with all its materials; nothing was written.")
        # The check loads from a staging subfolder: a loose texture is searched from
        # where the BASE will be, in the engine order (Textures/Set<N>/, subfolders...).
        placed = copy.copy(check)
        placed.base_path = target
        missing = [name for name, ref in check.texture_refs.items() if not ref.found
                   and next(iter(_external_texture_files(placed, name)), None) is None]
        missing += [name for name, ref in check.animation_refs.items() if not ref.found]
        missing += [obj.display_name for obj in check.all_objects()
                    if obj.base_object.skeleton_name and obj.skeleton is None]
        if missing:
            raise MappingEditError(
                "The new Genesis would miss these resources, so nothing was written: "
                + ", ".join(sorted(set(missing))[:6]))
        pairs = [(stage / name, target.parent / name) for name in names]
        replaced = [destination.name for _source, destination in pairs
                    if destination.resolve() in draft.sources]
        if replaced:
            raise MappingEditError(
                "This name would overwrite the model the Genesis is made from ("
                + ", ".join(replaced[:4]) + "). Choose another name.")
        for _source, destination in pairs:
            backup_existing_file(destination)
        commit_verified_files(pairs)
    return [destination for _source, destination in pairs]
