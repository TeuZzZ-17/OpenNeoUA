"""CollisionEditorWindow mixin: the Genesis tab's side of the loaded definition.

The Genesis is one more script field, like ``wireframe``: the tab only changes
``project.genesis_base`` / ``genesis_3ds`` (undoable), and Overwrite to Existing
Script / Apply to Script write them under the "; [Tab: Genesis]" section.
"""

from __future__ import annotations

import re
from pathlib import Path

from entity_designer.fx_values import script_int
from entity_designer.script_model import (
    VEHICLE, _SCRIPT_TAB_GENESIS, _data_root_for_path,
)
from studio.formats.sector_file import resolve_data_path

# A script value cannot hold these.
_UNWRITABLE = re.compile(r"[\s;#=]")


class _GenesisMixin:
    """Part of CollisionEditorWindow; `self` is always the CollisionEditorWindow."""

    def _genesis_object(self):
        """The loaded normal model: the object the Model state "Normal" shows."""

        family = self.family
        if family is None:
            return None
        owner = getattr(self, "_normal_state_owner", None) or self._current_owner
        objects = [obj for obj in family.all_objects() if obj.skeleton is not None]
        return next((obj for obj in objects if obj.owner_path == owner),
                    objects[0] if objects and owner in (None, "root") else None)

    def genesis_camera_scope(self):
        reference = self._active_model_reference
        if reference is None:
            return self.family.base_path if self.family is not None else None
        return self._active_script_path, reference.block.kind, reference.block.object_id

    def _genesis_selected_state(self) -> str:
        panel = getattr(self, "genesis_panel", None)
        return panel.source_state if panel is not None else "normal"

    def genesis_source(self):
        """(family, state object, SET.BAS) the new Genesis is built from.

        None when nothing is loaded; (None, None, reason) when it cannot be converted.
        """

        if self.family is None:
            return None
        if self.project.target_category != VEHICLE:
            return None, None, "Only vehicles have a Genesis."
        state = self._genesis_selected_state()
        family = self.family
        if state == "normal":
            obj = self._genesis_object()
        else:
            unit = getattr(self, "_fx_base_unit", None)
            visuals = unit.main_visuals if unit is not None else ()
            index = 1 if state == "fire" else 2
            obj = None
            if len(visuals) > index:
                visual = visuals[index]
                for path in (visual.mesh3ds, visual.base_path):
                    if path and (external := self._load_fx_external_model(path)) is not None:
                        family = external
                        obj = next((item for item in family.all_objects()
                                    if item.skeleton is not None), None)
                        break
                else:
                    owner = self._owner_for_vp(visual.vp)
                    if owner is None:
                        source = self._fx_set_vp_source(visual.vp)
                        if source is not None:
                            family, owner = source
                    if owner is not None:
                        obj = next((item for item in family.all_objects()
                                    if item.owner_path == owner and item.skeleton is not None), None)
        if str(getattr(family, "base_path", "")).casefold().endswith(".3ds"):
            return None, None, f"The {state} model is a 3DS and has no BASE to convert."
        if obj is None:
            return None, None, f"The {state} model of this definition was not found."
        return family, obj, self._resource_set_bas_path()

    def genesis_export_path(self) -> Path:
        """First suggestion for a definition: a fresh code in its Genesis folder.

        ``<Name>_Genesis`` beside ``<Name>_Normal`` (``Genesis`` beside ``Normal``), the
        BASE folder when it holds every state, and a new folder under Data/Models/Base
        for a SET model.
        """

        from studio.exchange.export_codes import new_code

        base_path = getattr(self.family, "base_path", None)
        if base_path is not None and Path(base_path).suffix.casefold() == ".base":
            folder = Path(base_path).parent
            name = folder.name.casefold()
            if name.endswith("_normal"):
                folder = folder.parent / (folder.name[:-len("_normal")] + "_Genesis")
            elif name == "normal":
                folder = folder.parent / "Genesis"
        else:
            root = _data_root_for_path(self._active_script_path, self._active_base_path)
            if root is not None:
                obj = self._genesis_object()
                stem = (obj.base_object.name if obj else "") or "MODEL"
                stem = re.sub(r"(?i)_normal$", "", re.sub(r"[^\w.-]+", "_", stem))
                folder = Path(root) / "Models" / "Base" / f"{stem}_Genesis"
            else:
                folder = Path(self._last_directory or ".")
        return folder / f"{new_code(folder)}.BASE"

    def genesis_status(self) -> tuple[str, str | None]:
        """(what the loaded script uses, what waits to be written or None).

        An empty pending value means the reference is waiting to be removed.
        """

        baseline = self._baseline_project()
        written = baseline.genesis_3ds or baseline.genesis_base
        if not written and self._active_model_reference is not None:
            written = f"VP {self._genesis_vp()}"
        if (self._script_tab_state(self.project, _SCRIPT_TAB_GENESIS)
                == self._script_tab_state(baseline, _SCRIPT_TAB_GENESIS)):
            return written, None
        return written, self.project.genesis_3ds or self.project.genesis_base

    def _genesis_vp(self) -> int:
        session = getattr(self.fx_panel, "state_session", None)
        return script_int(session.values.get("vp_genesis") if session is not None else None, 5)

    def genesis_loaded_preview(self):
        """(family, owner, warning) for the Genesis of the loaded script."""

        if self.project.target_category != VEHICLE or self._active_model_reference is None:
            return None, None, "Load a vehicle definition to view its current Genesis."
        baseline = self._baseline_project()
        paths = (baseline.genesis_3ds, baseline.genesis_base)
        for path in paths:
            if path and (family := self._load_fx_external_model(path)) is not None:
                # The path identifies a standalone visual, including any child objects.
                return family, None, ""
        vp = self._genesis_vp()
        owner = self._owner_for_vp(vp)
        source = (self.family, owner) if owner is not None else self._fx_set_vp_source(vp)
        if source is not None:
            family, owner = source
            warning = f"External Genesis unavailable. Showing VP {vp}." if any(paths) else ""
            return family, owner, warning
        return None, None, "The current Genesis model could not be loaded."

    def genesis_file(self) -> Path | None:
        """The external Genesis on disk: the pending one, else the one the script uses.

        None for an internal VP, or when not even its folder exists.
        """

        value = self.project.genesis_3ds or self.project.genesis_base
        if not value:
            baseline = self._baseline_project()
            value = baseline.genesis_3ds or baseline.genesis_base
        root = _data_root_for_path(self._active_script_path, self._active_base_path)
        if not value or root is None:
            return None
        try:
            path = resolve_data_path(Path(root), value)
        except ValueError:
            return None
        return path if path.parent.is_dir() else None

    def genesis_can_delete(self) -> bool:
        return bool(self.project.genesis_base or self.project.genesis_3ds)

    def genesis_exported(self, path: Path) -> tuple[bool, str]:
        """Point the definition's ``base_genesis`` at a freshly exported BASE.

        Returns (referenced, message). Nothing is written to the script here.
        """

        data_root = _data_root_for_path(self._active_script_path, self._active_base_path, path)
        try:
            value = "Data/" + path.resolve().relative_to(data_root.resolve()).as_posix()
        except (AttributeError, ValueError):
            return False, (f"Genesis exported to {path}. It is outside the game Data "
                           "folder, so a script cannot use it.")
        if _UNWRITABLE.search(value):
            return False, (f"Genesis exported to {path}. Its path has spaces or ; # =, "
                           "so a script cannot use it.")
        self._set_genesis(value, "")
        return True, f"Genesis exported: base_genesis = {value}"

    def genesis_deleted(self) -> None:
        self._set_genesis("", "")

    def _set_genesis(self, base: str, mesh: str) -> None:
        if (base, mesh) == (self.project.genesis_base, self.project.genesis_3ds):
            return
        self._push_undo()
        self.project.genesis_base = base
        self.project.genesis_3ds = mesh
        self._set_modified()
        self._sync_all()

    def _genesis_tab_active(self) -> bool:
        return (hasattr(self, "genesis_tab_index")
                and self.properties_tabs.currentIndex() == self.genesis_tab_index)
