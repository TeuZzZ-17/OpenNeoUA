"""CollisionEditorWindow mixin: what the Genesis tab needs from the loaded definition."""

from __future__ import annotations

import re
from pathlib import Path

from entity_designer import fx_visuals
from entity_designer.script_model import VEHICLE, _data_root_for_path


class _GenesisMixin:
    """Part of CollisionEditorWindow; `self` is always the CollisionEditorWindow."""

    def _genesis_values(self) -> dict[str, str]:
        """Effective model-state keys of the loaded definition (``modify_*`` included)."""

        session = getattr(self.fx_panel, "state_session", None)
        return dict(session.values) if session is not None else {}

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
        """Suggested file: <Name>_Genesis beside a <Name>_Normal folder, else the BASE folder.

        A SET model gets a new folder under Data/Models/Base; the last folder is the
        fallback when no Data folder is known.
        """

        obj = self._genesis_object()
        base_path = getattr(self.family, "base_path", None)
        loose = base_path is not None and Path(base_path).suffix.casefold() == ".base"
        stem = Path(base_path).stem if loose else (obj.base_object.name if obj else "") or "MODEL"
        stem = re.sub(r"(?i)_normal$", "", re.sub(r"[^\w.-]+", "_", stem))
        name = f"{stem}_GENESIS.BASE"
        if loose:
            folder = Path(base_path).parent
            if folder.name.casefold().endswith("_normal"):
                return folder.parent / (folder.name[:-len("_normal")] + "_Genesis") / name
            # One folder for all states (Normal, Dead, Spawn...): the Genesis joins them
            # and finds the same Textures/Set<N>/ and loose resources.
            return folder / name
        else:
            # A SET model has no folder of ours: a new one under Data/Models/Base.
            root = _data_root_for_path(self._active_script_path, self._active_base_path)
            if root is not None:
                return Path(root) / "Models" / "Base" / f"{stem}_Genesis" / name
        return Path(self._last_directory or ".") / name

    def genesis_exported(self, path: Path) -> str:
        """Point ``base_genesis`` of the definition to a newly exported BASE."""

        data_root = _data_root_for_path(self._active_script_path, self._active_base_path, path)
        try:
            value = "Data/" + path.resolve().relative_to(data_root.resolve()).as_posix()
        except (AttributeError, ValueError):
            return (f"Genesis exported to {path}. It is outside the game Data folder, "
                    "so base_genesis was not changed.")
        if any(character.isspace() for character in value):
            return (f"Genesis exported to {path}. Its path has spaces, so "
                    "base_genesis was not changed.")
        if self._active_script_path is None:
            return f"Genesis exported: {value}."
        panel = self.fx_panel
        session = panel.state_session
        if session.is_dirty(fx_visuals.MODEL_INDEX) or panel.text_session.dirty:
            return (f"Genesis exported to {path}. Visuals & FX has unsaved drafts, so "
                    f"base_genesis was not written: set base_genesis = {value} there.")
        values = fx_visuals.parse_model_text(session.drafts.get(fx_visuals.MODEL_INDEX, ""))
        values = {key: item for key, item in values.items() if item}
        values["base_genesis"] = value
        values.pop("3ds_genesis", None)   # it would win over the new BASE
        try:
            session.set_draft(fx_visuals.MODEL_INDEX, fx_visuals.model_text(values))
            panel.save_rows([fx_visuals.MODEL_INDEX])
        except (OSError, ValueError) as exc:
            session.revert(fx_visuals.MODEL_INDEX)
            return f"Genesis exported to {path}, but base_genesis was not written: {exc}"
        return f"Genesis exported: base_genesis = {value} written to the script."

    def _genesis_tab_active(self) -> bool:
        return (hasattr(self, "genesis_tab_index")
                and self.properties_tabs.currentIndex() == self.genesis_tab_index)
