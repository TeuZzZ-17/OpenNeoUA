"""Viewport context menu, edit action states and geometry/texture/UV history (undo/redo) of the workbench window."""

from __future__ import annotations

import copy
from PySide6.QtWidgets import QCheckBox, QDialog, QMenu, QMessageBox, QVBoxLayout
from studio.assets.catalog import classify_texture_assignment
from studio.assets.family import rebuild_materials
from studio.formats.animation import AnmParseError, export_anm_bytes
from studio.rendering.geometry import FxElementClipboard
from studio.workbench.effect_catalog import emitter_blocks


class _GeometryHistoryMixin:
    def _static_texture_polygons(self) -> set[int]:
        mapping = self._mapping_index
        obj = self._workbench_obj
        if mapping is None or obj is None or self.viewport.edit_owner != obj.owner_path:
            return set()
        animated = {poly_id for element in self._fx_elements
                    if element.owner_path == obj.owner_path
                    for poly_id in element.poly_ids}
        return {
            poly_id for poly_id, refs in mapping.refs.items()
            if 0 <= poly_id < mapping.poly_count and len(refs) == 1
            and refs[0].block.texture is not None
            and refs[0].block.texture.kind == "ilbm"
            and poly_id not in animated
        }

    def _select_static_textures(self, select: bool) -> None:
        session, owner, obj = self._geometry_context()
        if (session is None or session.modal_active or self.viewport.paste_preview_active
                or not self._editing_allowed()):
            return
        textures = self._static_texture_polygons()
        selected = self._resolved_geometry_polys()
        remaining = textures if select else selected - textures
        extra_vertices = (set() if select else session.selection
                          - self._polygon_vertices(session.model, selected & textures))
        if select:
            self._clear_emitter_selection()
        self._mirror_select_source_polys = set(remaining)
        self._set_mirror_polygon_selection(
            owner, obj, remaining, remaining, extra_vertices=extra_vertices)

    def _viewport_emitter_anchors(self) -> set[int]:
        session = self.viewport.edit_session
        obj = self._workbench_obj
        if session is None or obj is None or self.viewport.edit_owner != obj.owner_path:
            return set()
        return {block.ade_point_id for _, block in emitter_blocks(obj)
                if 0 <= block.ade_point_id < len(session.model.points)}

    def _create_viewport_context_menu(self, position=None) -> QMenu:
        menu = QMenu(self.viewport)
        self._populate_model_edit_menu(menu, position)
        return menu

    def _populate_model_edit_menu(self, menu: QMenu, position=None) -> None:
        session = self.viewport.edit_session
        active = session is not None
        mode_text = "View Mode" if active else "Edit Mode"
        menu.addAction(
            mode_text,
            lambda: self.edit_toggle_action.setChecked(
                not self.edit_toggle_action.isChecked()))
        menu.addSeparator()
        editing = self._editing_allowed()
        undo = menu.addAction("Undo", self._undo_edit)
        undo.setEnabled(editing and bool(self._edit_undo_stack))
        redo = menu.addAction("Redo", self._redo_edit)
        redo.setEnabled(editing and bool(self._edit_redo_stack))
        reset = menu.addAction("Reset Model", self._reset_model)
        reset.setEnabled(getattr(self, "edit_reset_action", None) is not None
                         and self.edit_reset_action.isEnabled())
        menu.addSeparator()
        menu.addAction(self.edit_select_all_action)
        menu.addAction(self.edit_select_none_action)
        active_emitter = self._selected_emitter()
        deselect = menu.addAction(
            "Deselect",
            self._clear_model_selection if active_emitter is not None else
            lambda: self.viewport.deselect_at(position) if position is not None
            else self.viewport.select_no_edit_vertices())
        selected = self._resolved_geometry_polys()
        has_selection = bool(self._selected_polys or selected or (active and session.selection)
                             or active_emitter is not None)
        deselect.setEnabled(has_selection)
        can_edit_selection = (editing and active and not session.modal_active
                              and not self.viewport.paste_preview_active)
        active_fx = self._active_fx_selection()
        if editing and self._mapping_index is not None:
            classification = classify_texture_assignment(self._mapping_index, selected)
            kinds = {group.binding_kind for group in classification.groups}
        else:
            kinds = set()

        menu.addSeparator()
        menu.addAction(self.select_all_fx_action)
        menu.addAction(self.deselect_all_fx_action)
        add_fx = menu.addAction(self.add_fx_action.text(), self.add_fx_action.trigger)
        add_fx.setEnabled(self.add_fx_action.isEnabled() and not has_selection)
        if active_fx is not None:
            menu.addAction(self.clone_fx_action)
            menu.addAction(self.mirror_fx_action)
            menu.addAction(self.rename_fx_action)
            delete_anm = menu.addAction(
                "Delete ANM",
                self._delete_geometry
                if len(self._active_fx_elements()) > 1 else
                self._delete_selected_fx_element)
            delete_anm.setEnabled(self.can_delete_geometry())
        if kinds == {"bmpanim"} or (active_fx is not None and kinds == {"ilbm"}):
            menu.addAction("Replace ANM", self._load_model_texture)

        menu.addSeparator()
        textures = self._static_texture_polygons()
        select_textures = menu.addAction(
            "Select All Texture", lambda: self._select_static_textures(True))
        deselect_textures = menu.addAction(
            "Deselect All Texture", lambda: self._select_static_textures(False))
        select_textures.setEnabled(can_edit_selection and bool(textures))
        deselect_textures.setEnabled(can_edit_selection and bool(textures & selected))
        add_texture = menu.addAction(
            "Add Texture", lambda: self._add_textured_face(position))
        add_texture.setEnabled(can_edit_selection and not has_selection
                               and not self._geometry_writer_reason(
                                   self.viewport.edit_owner, self._workbench_obj))
        texture_selection = (active_emitter is None and bool(selected)
                             and selected.issubset(textures))
        clone_texture = menu.addAction("Clone Texture", self._copy_geometry)
        clone_texture.setEnabled(
            can_edit_selection and texture_selection
            and self.copy_geometry_action.isEnabled())
        mirror_texture = menu.addAction("Mirror Texture", self._mirror_texture)
        mirror_texture.setEnabled(
            texture_selection and not self._mirror_texture_reason())
        delete_texture = menu.addAction("Delete Texture", self._delete_geometry)
        delete_texture.setEnabled(
            can_edit_selection and texture_selection and self.can_delete_geometry())
        if kinds == {"ilbm"} and active_fx is None:
            menu.addAction("Replace Texture", self._load_model_texture)
        elif len(kinds) > 1:
            menu.addAction("Replace Texture / ANM", self._load_model_texture)
        if editing and self._mapping_index is not None and active_emitter is None:
            unify_reason = (self._uv_unify_reason() if texture_selection else
                            "Select static textured faces.")
            unify_action = menu.addAction(
                "Separate Texture UVs" if self._is_current_uv_unified() else
                "Unify Texture", self._unify_selected_uvs)
            unify_action.setEnabled(not unify_reason)
            if unify_reason:
                unify_action.setToolTip(unify_reason)

        menu.addSeparator()
        anchors = self._viewport_emitter_anchors()
        select_emitters = menu.addAction(
            "Select All Emitters",
            lambda: self._select_viewport_emitter_anchors(anchors, True))
        deselect_emitters = menu.addAction(
            "Deselect All Emitters",
            lambda: self._select_viewport_emitter_anchors(anchors, False))
        select_emitters.setEnabled(can_edit_selection and bool(anchors))
        deselect_emitters.setEnabled(
            can_edit_selection and bool(anchors & session.selection))
        add_emitter = menu.addAction(
            self.add_emitter_action.text(), self.add_emitter_action.trigger)
        add_emitter.setEnabled(
            self.add_emitter_action.isEnabled()
            and (not has_selection or self._selected_emitter_anchor() is not None))
        if active_emitter is not None:
            menu.addAction(self.replace_emitter_action)
            menu.addAction(self.clone_emitter_action)
            menu.addAction(self.edit_emitter_action)
            menu.addAction(self.delete_emitter_action)

        menu.addSeparator()
        menu.addAction(self.edit_move_action)
        menu.addAction(self.edit_scale_action)
        menu.addAction(self.edit_rotate_action)
        menu.addSeparator()
        menu.addAction(self.edit_center_action)
        menu.addAction(self.edit_center_selection_action)
        menu.addSeparator()
        reset_camera = menu.addAction(
            "Reset Camera", self._reset_view_and_gizmo)
        reset_camera.setEnabled(self.viewport.can_reset_camera)

    def _show_viewport_context_menu(self, position) -> None:
        if self.viewport.consume_context_menu_suppression():
            return
        if self.viewport.paste_preview_active:
            self.viewport.cancel_paste_preview()
            return
        session = self.viewport.edit_session
        if session is not None:
            index = self.viewport._nearest_edit_vertex(position)
            if (index is not None
                    and (index not in session.selection or len(session.selection) == 1)
                    and any(block.ade_point_id == index
                            for _, block in emitter_blocks(self._workbench_obj))):
                self._select_emitter_from_vertex((index,))
                self._sync_emitter_actions()
        menu = self._create_viewport_context_menu(position)
        menu.exec(self.viewport.mapToGlobal(position))

    def _remember_geometry_original(self, owner: str | None) -> None:
        if owner is None or owner in self._geom_original:
            return
        fam_obj = self._owner_to_obj.get(owner)
        model = getattr(fam_obj, "skeleton", None)
        if model is not None:
            self._geom_original[owner] = list(model.points)

    def _show_model_editor(self) -> None:
        if self._selected_model_is_archive_read_only():
            self._notify(
                self._archive_read_only_message(), 9000)
        if hasattr(self, "_right_tabs") and hasattr(self, "_editor_tabs"):
            self._right_tabs.setCurrentWidget(self._editor_tabs)
            self._editor_tabs.setCurrentWidget(self._model_editor_panel)

    def _show_materials(self) -> None:
        """Open the Materials panel as one shared-state tool window."""

        self._show_model_editor()
        if self._mapping_dialog is None:
            dialog = QDialog(self)
            dialog.setWindowTitle("Materials")
            dialog.resize(520, 680)
            layout = QVBoxLayout(dialog)
            layout.setContentsMargins(4, 4, 4, 4)
            layout.addWidget(self._mapping_panel)
            self._mapping_dialog = dialog
        self._update_mapping_diagnostics_summary()
        self._update_material_buttons()
        self._mapping_dialog.show()
        self._mapping_dialog.raise_()
        self._mapping_dialog.activateWindow()

    def _set_global_edit_mode(self, enabled: bool) -> None:
        if enabled:
            if not self._has_editable_model():
                self.edit_toggle_action.blockSignals(True)
                self.edit_toggle_action.setChecked(False)
                self.edit_toggle_action.blockSignals(False)
                if self.viewport.is_edit_mode:
                    self.viewport.exit_edit_mode()
                self._notify(
                    "Edit Mode requires a decoded skeleton-bearing model.",
                    7000)
                return
            self._remember_geometry_original(self._selected_owner)
            self._sync_editor_context()
            if not self.viewport.is_edit_mode:
                self.edit_toggle_action.blockSignals(True)
                self.edit_toggle_action.setChecked(False)
                self.edit_toggle_action.blockSignals(False)
                return
            self.viewport.setFocus()
        else:
            self._cancel_live_transforms()
            if self.viewport.paste_preview_active:
                self.viewport.cancel_paste_preview()
            if self.viewport.is_edit_mode:
                self.viewport.exit_edit_mode()
            self._clear_model_selection()

    def _on_edit_mode_toggled(self, active: bool) -> None:
        button = getattr(self, "edit_toggle_action", None)
        if button is not None and button.isChecked() != active:
            button.blockSignals(True)
            button.setChecked(active)
            button.blockSignals(False)
        if active:
            if self._active_editor_panel() is not self._model_editor_panel:
                self._show_model_editor()
            # The viewport's central Edit Mode badge and the Tab shortcut can
            # enter Edit Mode directly. Reapply the same polygon-picking
            # interaction configured by the main switch so all entry paths
            # behave identically.
            self._sync_editor_context()
            if self.mirror_select_check.isChecked():
                session = self.viewport.edit_session
                if session is not None:
                    session.set_mirror_enabled(True)
                self._expand_current_mirror_selection()
        self._sync_gizmo_camera()
        self._sync_edit_action_states()
        self._notify("Edit Mode enabled." if active else
                     "View Mode enabled.", 4000)

    def _on_paste_preview_active_changed(self, active: bool) -> None:
        if active and hasattr(self, "model_gizmo"):
            self._set_transform_mode("move")
        for mode, button in getattr(
                self, "transform_mode_buttons", {}).items():
            button.setEnabled(not active or mode == "move")
        self.file_menu.setEnabled(not active)
        self.asset_tree.setEnabled(not active)
        self.edit_toggle_action.setEnabled(not active)
        self.toolbar_view_preset_combo.setEnabled(not active)
        self.edit_reset_action.setEnabled(
            not active and self.edit_reset_action.isEnabled())
        self._sync_geometry_save_controls()
        self._sync_edit_action_states()

    def _sync_edit_action_states(self) -> None:
        self._sync_emitter_actions()
        session = self.viewport.edit_session
        active = session is not None
        editing = self._editing_allowed()
        paste_preview = self.viewport.paste_preview_active
        preview_operation = self.viewport.paste_preview_operation
        archive_read_only = self._selected_model_is_archive_read_only()
        copy_reason = self._copy_geometry_reason()
        delete_reason = self._delete_geometry_reason()
        can_copy = not copy_reason
        can_delete = not delete_reason
        if hasattr(self, "edit_toggle_action"):
            self.edit_toggle_action.setText(
                "View Mode" if active else "Edit Mode")
            self.edit_toggle_action.setEnabled(not paste_preview)
        if hasattr(self, "edit_menu"):
            self.edit_menu.setEnabled(not paste_preview)
        if hasattr(self, "materials_action"):
            self.materials_action.setEnabled(not paste_preview)
        if hasattr(self, "_right_tabs") and hasattr(self, "_editor_tabs"):
            editor_index = self._right_tabs.indexOf(self._editor_tabs)
            if editor_index >= 0:
                # Archive-backed and loose models share the same in-memory
                # Edit Mode. Persistence remains constrained by the verified
                # export/overwrite paths, so SET.BAS itself stays read-only.
                self._right_tabs.setTabEnabled(editor_index, True)
                self._right_tabs.setTabToolTip(
                    editor_index,
                    self._archive_read_only_message()
                    if archive_read_only else "Edit the selected model.")
        for name in ("edit_select_all_action", "edit_select_none_action"):
            action = getattr(self, name, None)
            if action is not None:
                action.setEnabled(active and not paste_preview)
        if hasattr(self, "edit_undo_action"):
            self.edit_undo_action.setEnabled(
                editing and bool(self._edit_undo_stack)
                and not paste_preview)
        if hasattr(self, "edit_redo_action"):
            self.edit_redo_action.setEnabled(
                editing and bool(self._edit_redo_stack)
                and not paste_preview)
        if hasattr(self, "global_undo_button"):
            self.global_undo_button.setEnabled(
                editing and bool(self._edit_undo_stack)
                and not paste_preview)
        if hasattr(self, "global_redo_button"):
            self.global_redo_button.setEnabled(
                editing and bool(self._edit_redo_stack)
                and not paste_preview)
        active_fx = self._active_fx_selection()
        fx_descriptor = (
            f"{active_fx.fx_name} "
            f"{'VANM ' if active_fx.source_kind == 'VANM' else ''}Element"
            if active_fx is not None else "")
        if hasattr(self, "mirror_select_check"):
            base_enabled = bool(
                editing and session is not None and not paste_preview)
            self.mirror_select_check.setEnabled(base_enabled)
            self.mirror_select_check.setToolTip(
                "Keep selected geometry and automatically add every matching "
                "X, Y and Z counterpart."
                if base_enabled else
                "Enable Edit Mode to use automatic mirrored selection.")
        if hasattr(self, "copy_geometry_action"):
            self.copy_geometry_action.setEnabled(can_copy)
            copy_tip = (
                f"Copy {fx_descriptor} and start Paste ANM Preview."
                if active_fx is not None else
                "Copy the selected geometry and start Copy Preview.")
            self.copy_geometry_action.setToolTip(copy_tip)
            self.copy_geometry_action.setStatusTip(copy_tip)
        if hasattr(self, "cut_geometry_action"):
            can_cut = editing and can_copy and can_delete
            self.cut_geometry_action.setEnabled(can_cut)
            cut_tip = (
                "Cut the selected geometry: copy it and remove it in one "
                "undoable step."
                if can_cut else
                f"Cut unavailable: {copy_reason or delete_reason}.")
            self.cut_geometry_action.setToolTip(cut_tip)
            self.cut_geometry_action.setStatusTip(cut_tip)
        if hasattr(self, "paste_geometry_action"):
            has_clipboard = self._geometry_clipboard is not None
            self.paste_geometry_action.setEnabled(
                editing and (has_clipboard or paste_preview))
            fx_clipboard = isinstance(
                self._geometry_clipboard, FxElementClipboard)
            paste_reason = (
                f"Confirm the current {(preview_operation or 'copy').title()} "
                f"{'ANM ' if fx_clipboard else ''}Preview."
                if paste_preview else self._preview_geometry_reason())
            if not paste_reason and not self.can_commit_geometry():
                paste_reason = (
                    "Preview is available; confirmation will be refused: "
                    f"{self._commit_geometry_reason()}.")
            if not paste_reason:
                paste_reason = (
                    "Start a Paste ANM Preview."
                    if fx_clipboard else "Start a Copy Preview.")
            self.paste_geometry_action.setToolTip(paste_reason)
            self.paste_geometry_action.setStatusTip(paste_reason)
        if hasattr(self, "delete_geometry_action"):
            self.delete_geometry_action.setEnabled(
                editing and can_delete)
            delete_tip = (
                f"Delete the complete {fx_descriptor}."
                if active_fx is not None else
                "Delete selected geometry and compact unused vertices.")
            self.delete_geometry_action.setToolTip(delete_tip)
            self.delete_geometry_action.setStatusTip(delete_tip)
        can_select_all_fx = bool(self._fx_elements) and not paste_preview
        if hasattr(self, "select_all_fx_action"):
            self.select_all_fx_action.setEnabled(can_select_all_fx)
        if hasattr(self, "deselect_all_fx_action"):
            self.deselect_all_fx_action.setEnabled(can_select_all_fx)
        can_add_fx = editing and self._can_add_fx_element()
        if hasattr(self, "add_fx_action"):
            self.add_fx_action.setEnabled(can_add_fx)
        if hasattr(self, "add_fx_button"):
            self.add_fx_button.setEnabled(can_add_fx)
        if hasattr(self, "clone_fx_action"):
            can_clone = editing and can_copy and bool(self._active_fx_elements())
            self.clone_fx_action.setEnabled(can_clone)
            self.clone_fx_button.setEnabled(can_clone)
            can_mirror = (editing and not paste_preview
                          and bool(self._active_fx_elements())
                          and not self._mirror_fx_reason())
            self.mirror_fx_action.setEnabled(can_mirror)
            self.mirror_fx_button.setEnabled(can_mirror)
            can_rename = editing and self._selected_fx_element() is not None and not paste_preview
            self.rename_fx_action.setEnabled(can_rename)
        if hasattr(self, "delete_fx_button"):
            element = self._selected_fx_element()
            multi_fx = self._active_fx_elements()
            can_delete_fx = (
                editing
                and can_delete
                and ((element is not None
                      and element.shared_state != "invalid")
                     or bool(multi_fx)))
            self.delete_fx_button.setEnabled(can_delete_fx)
            if element is None:
                delete_fx_tip = (
                    f"Delete the {len(multi_fx)} selected ANM elements. "
                    "The operation can be undone."
                    if multi_fx else
                    "Select an ANM element from the list first.")
            elif element.shared_state == "invalid":
                delete_fx_tip = (
                    f"{element.fx_name} is structurally invalid and "
                    "cannot be deleted safely.")
            else:
                delete_fx_tip = (
                    f"Delete unavailable: {delete_reason}."
                    if delete_reason else
                    f"Delete the complete {element.fx_name} ANM element. "
                    "The operation can be undone.")
            self.delete_fx_button.setToolTip(delete_fx_tip)
        if hasattr(self, "model_gizmo"):
            can_transform = bool(
                editing and session is not None and session.selection)
            can_use_gizmo = bool(
                paste_preview if self._transform_mode == "move"
                else can_transform)
            if self._transform_mode == "move":
                can_use_gizmo = paste_preview or can_transform
            self.model_gizmo.setEnabled(can_use_gizmo)
            self.gizmo_intensity_slider.setEnabled(can_use_gizmo)
            self.gizmo_intensity_spin.setEnabled(can_use_gizmo)
        if hasattr(self, "edit_move_action"):
            self.edit_move_action.setEnabled(
                editing and session is not None
                and (can_copy or self._emitter_anchors_selected())
                and not session.modal_active and not paste_preview)
        if hasattr(self, "edit_scale_action"):
            self.edit_scale_action.setEnabled(
                editing and self._family is not None and not paste_preview)
        if hasattr(self, "edit_center_action"):
            can_center = bool(
                editing and session is not None
                and not session.modal_active and not paste_preview)
            self.edit_center_action.setEnabled(can_center)
            if hasattr(self, "center_origin_button"):
                self.center_origin_button.setEnabled(can_center)
            can_center_selection = bool(can_center and session.selection)
            self.edit_center_selection_action.setEnabled(can_center_selection)
            if hasattr(self, "center_selection_button"):
                self.center_selection_button.setEnabled(can_center_selection)
        if hasattr(self, "edit_rotate_action"):
            self.edit_rotate_action.setEnabled(
                editing and self._family is not None and not paste_preview)
        if hasattr(self, "load_texture_button"):
            classification = (
                classify_texture_assignment(
                    self._mapping_index, self._selected_polys)
                if self._mapping_index is not None else None)
            self.load_texture_button.setEnabled(bool(
                editing and classification is not None
                and (classification.groups or classification.skipped)))
        # This synchronizer is also used while the window is being built.
        # Keep it safe before the later editor widgets exist.
        if hasattr(self, "material_copy_button"):
            self._update_material_buttons()
        if hasattr(self, "uv_add_vertex_button"):
            self._sync_uv_add_vertex_button()

    def _owner_has_unsaved_changes(self, owner: str | None) -> bool:
        """True when Overwrite would write something new for ``owner``."""

        if owner is None:
            return False
        if (owner in self._geom_dirty or owner in self._pending_origin_deltas
                or any(key[0] == owner for key in self._texture_original)
                or any(key[0] == owner for key in self._uv_original)
                or self._owner_vanm_uv_keys(owner)):
            return True
        family = self._family
        return bool(family is not None and getattr(family, "animations", None)
                    and self._changed_animation_names(family) & self._owner_animation_names(owner))

    def _sync_geometry_save_controls(self) -> None:
        family_export_enabled = self.can_save_as_geometry()
        overwrite_enabled = self.can_overwrite_geometry() and self._owner_has_unsaved_changes(
            self.viewport.edit_owner or self._selected_owner)
        self.model_save_button.setEnabled(overwrite_enabled)
        self.model_save_as_button.setEnabled(family_export_enabled)
        self.save_asset_family_action.setEnabled(family_export_enabled)
        onua_enabled = bool(
            self._onua_export_object() is not None
            and not self.viewport.paste_preview_active)
        self.export_onua_action.setEnabled(onua_enabled)
        self.overwrite_action.setEnabled(overwrite_enabled)
        owner = self._selected_owner
        can_reset = bool(
            self._editing_allowed()
            and not self.viewport.paste_preview_active
            and (
                owner in self._geom_dirty
                or any(key[0] == owner for key in self._texture_original)
                or any(key[0] == owner for key in self._uv_original)
                or bool(self._owner_vanm_uv_keys(owner))))
        reset_action = getattr(self, "edit_reset_action", None)
        if reset_action is not None:
            reset_action.setEnabled(can_reset)
        reset_button = getattr(self, "toolbar_reset_model_button", None)
        if reset_button is not None:
            reset_button.setEnabled(can_reset)
        self._sync_edit_action_states()

    def _on_geometry_edited(self, owner: str) -> None:
        fam_obj = self._owner_to_obj.get(owner)
        if fam_obj is not None and getattr(fam_obj, "skeleton", None) \
                is not None:
            self._remember_geometry_original(owner)
            self._geom_dirty[owner] = fam_obj
        self._sync_geometry_save_controls()
        self._update_editor_status()
        self._sync_uv_add_vertex_button()

    def _on_geometry_command_committed(self, owner: str, before,
                                       after, origin_offset=None) -> None:
        self._record_edit_command({
            "kind": "geometry",
            "owner": owner,
            "before": [tuple(point) for point in before],
            "after": [tuple(point) for point in after],
            "label": "Set Origin" if origin_offset is not None
                     else "geometry edit",
            "origin_offset": origin_offset,
            "origin_delta": (tuple(b - a for a, b in zip(before[0], after[0]))
                             if origin_offset is not None else None),
        })

    def _track_origin_delta(self, command, direction=1):
        delta = command.get("origin_delta")
        if delta is None:
            return
        owner = command["owner"]
        previous = self._pending_origin_deltas.get(owner, (0.0, 0.0, 0.0))
        total = tuple(a + direction * b for a, b in zip(previous, delta))
        if any(abs(value) > 1e-6 for value in total):
            self._pending_origin_deltas[owner] = total
        else:
            self._pending_origin_deltas.pop(owner, None)

    def _record_edit_command(self, command: dict) -> None:
        if self._history_replaying or (
                command.get("before") == command.get("after")
                and command.get("resource_before") == command.get("resource_after")):
            return
        self._edit_undo_stack.append(command)
        self._track_origin_delta(command)
        del self._edit_undo_stack[:-100]
        self._edit_redo_stack.clear()
        self._sync_geometry_save_controls()   # also syncs the edit actions; Overwrite follows the edit

    def _apply_geometry_history(self, owner: str, points) -> bool:
        values = [tuple(point) for point in points]
        if self.viewport.apply_geometry_snapshot(owner, values):
            applied = True
        else:
            fam_obj = self._owner_to_obj.get(owner)
            model = getattr(fam_obj, "skeleton", None)
            if model is None or len(model.points) != len(values):
                return False
            model.points[:] = values
            self.viewport.refresh_family_materials()
            applied = True
        original = self._geom_original.get(owner)
        fam_obj = self._owner_to_obj.get(owner)
        if original is not None and values == original:
            self._geom_dirty.pop(owner, None)
        elif fam_obj is not None:
            self._geom_dirty[owner] = fam_obj
        return applied

    def _apply_texture_history(self, snapshot: dict) -> bool:
        resolved = []
        affected = set()
        for key, target in snapshot.items():
            owner, block_index, binding_slot = key
            fam_obj = self._owner_to_obj.get(owner)
            if fam_obj is None or not (
                    0 <= block_index < len(fam_obj.base_object.ades)):
                return False
            block = fam_obj.base_object.ades[block_index]
            if binding_slot not in ("texture", "tracy_texture"):
                return False
            texture = getattr(block, binding_slot)
            if texture is None:
                return False
            current = texture.name
            resolved.append((key, texture, current, str(target)))
            affected.add(owner)
        tracker_before = dict(self._texture_original)
        try:
            for key, texture, current, target in resolved:
                if key not in self._texture_original \
                        and current.casefold() != target.casefold():
                    self._texture_original[key] = current
                texture.name = target
                original = self._texture_original.get(key)
                if original is not None \
                        and target.casefold() == original.casefold():
                    self._texture_original.pop(key, None)
            for owner in affected:
                fam_obj = self._owner_to_obj.get(owner)
                if fam_obj is not None and self._family is not None:
                    rebuild_materials(fam_obj, self._family)
        except Exception:
            for _key, texture, current, _target in resolved:
                texture.name = current
            self._texture_original = tracker_before
            for owner in affected:
                fam_obj = self._owner_to_obj.get(owner)
                if fam_obj is not None and self._family is not None:
                    try:
                        rebuild_materials(fam_obj, self._family)
                    except Exception:
                        pass
            return False
        self.viewport.refresh_family_materials()
        self._refresh_fx_elements()
        return True

    def _animation_for_name(self, name: str):
        if self._family is None:
            return None
        return next((
            (canonical, animation)
            for canonical, animation in self._family.animations.items()
            if canonical.casefold() == str(name).casefold()
        ), None)

    def _animation_uv_writable(self, name: str, group_index: int) -> bool:
        entry = self._animation_for_name(name)
        if entry is None:
            return False
        animation = entry[1]
        if not (0 <= int(group_index) < len(animation.texcoord_groups)):
            return False
        try:
            export_anm_bytes(animation)
        except AnmParseError:
            return False
        return True

    def _owner_animation_names(self, owner: str | None) -> set[str]:
        fam_obj = self._owner_to_obj.get(owner) if owner else None
        base_object = getattr(fam_obj, "base_object", None)   # standalone SKLT: no BASE blocks
        if base_object is None:
            return set()
        names = set()
        blocks = list(base_object.ades)
        while blocks:
            block = blocks.pop()
            blocks.extend(block.particle_stages)
            texture = block.texture
            if texture is None or texture.kind != "bmpanim":
                continue
            entry = self._animation_for_name(texture.name)
            if entry is not None:
                names.add(entry[0].casefold())
        return names

    def _owner_vanm_uv_keys(self, owner: str | None):
        names = self._owner_animation_names(owner)
        return {
            key for key in self._vanm_uv_original
            if key[0].casefold() in names}

    def _uv_storage(self, key):
        if not isinstance(key, tuple) or len(key) < 3 or key[0] == "@UNIFIED":
            return None
        owner, block_index, atts_index = key[:3]
        if owner == "@VANM":
            entry = self._animation_for_name(block_index)
            if entry is None:
                return None
            canonical, animation = entry
            group_index = int(atts_index)
            if not (0 <= group_index < len(animation.texcoord_groups)):
                return None
            return "vanm", canonical, animation, group_index
        fam_obj = self._owner_to_obj.get(owner)
        if fam_obj is None or block_index >= len(fam_obj.base_object.ades):
            return None
        block = fam_obj.base_object.ades[block_index]
        if atts_index >= len(block.olpl):
            return None
        return "olpl", fam_obj, block, atts_index

    @staticmethod
    def _uv_storage_points(storage):
        kind, _owner, container, index = storage
        groups = (
            container.texcoord_groups if kind == "vanm"
            else container.olpl)
        return [tuple(uv) for uv in groups[index]]

    def _uv_original_tracker(self, key):
        if key[0] == "@VANM":
            entry = self._animation_for_name(key[1])
            canonical = entry[0] if entry is not None else str(key[1])
            return self._vanm_uv_original, (canonical, int(key[2]))
        return self._uv_original, key

    def _apply_uv_histories(self, snapshot: dict,
                            *, refresh: bool = True) -> bool:
        """Apply several OLPL groups as one rollback-safe history step."""

        resolved = {}
        before = {}
        for key, target in snapshot.items():
            storage = self._uv_storage(key)
            if storage is None:
                return False
            current = self._uv_storage_points(storage)
            updated = [tuple(uv) for uv in target]
            if len(updated) != len(current) or any(
                    len(uv) != 2
                    or any(value < 0 or value > 255 for value in uv)
                    for uv in updated):
                return False
            resolved[key] = updated
            before[key] = current

        dirty_before = {}
        for key in resolved:
            tracker, tracked_key = self._uv_original_tracker(key)
            dirty_before[key] = (
                tracker, tracked_key, tracked_key in tracker,
                copy.deepcopy(tracker.get(tracked_key)))
        try:
            for key, updated in resolved.items():
                current = before[key]
                tracker, tracked_key = self._uv_original_tracker(key)
                if tracked_key not in tracker and current != updated:
                    tracker[tracked_key] = current
                self._restore_uv(key, updated)
                if tracker.get(tracked_key) == updated:
                    tracker.pop(tracked_key, None)
        except Exception:
            for key, current in before.items():
                self._restore_uv(key, current)
            for _key, (tracker, tracked_key, existed, value) \
                    in dirty_before.items():
                if existed:
                    tracker[tracked_key] = value
                else:
                    tracker.pop(tracked_key, None)
            return False
        if refresh:
            self.viewport.refresh_family_materials()
        return True

    def _apply_uv_history(self, key, target) -> bool:
        return self._apply_uv_histories({key: target})

    def _apply_topology_history(self, owner: str, target: dict) -> bool:
        if not self._restore_topology_state(owner, target):
            return False
        original = self._topology_original.get(owner)
        fam_obj = self._owner_to_obj.get(owner)
        if self._topology_content(target) == self._topology_content(original):
            self._geom_dirty.pop(owner, None)
        elif fam_obj is not None:
            self._geom_dirty[owner] = fam_obj
        return True

    def _apply_material_topology_history(
            self, command: dict, target: dict, *, redo: bool) -> bool:
        family = self._family
        if family is None:
            return False
        previous = self._capture_family_resource_state(family)
        resources = command[
            "resource_after" if redo else "resource_before"]
        try:
            # Resources must be present before rebuilding material groups for
            # the restored ADES state.
            self._restore_family_resource_state(family, resources)
            if not self._apply_topology_history(command["owner"], target):
                self._restore_family_resource_state(family, previous)
                return False
        except Exception:
            self._restore_family_resource_state(family, previous)
            return False
        self._sync_animation_controls()   # undo/redo may add or remove animated materials
        if self._selected_emitter() is not None:
            self._show_emitter_stage()
        return True

    def _apply_edit_command(self, command: dict, redo: bool) -> bool:
        target = command["after" if redo else "before"]
        kind = command.get("kind")
        self._history_replaying = True
        try:
            if kind == "geometry":
                applied = self._apply_geometry_history(command["owner"], target)
                offset = command.get("origin_offset")
                if (applied and offset is not None
                        and self.viewport.edit_owner == command["owner"]):
                    self.viewport.shift_origin_view(
                        offset if redo else tuple(-value for value in offset))
            elif kind == "topology":
                applied = self._apply_topology_history(
                    command["owner"], target)
            elif kind == "material_topology":
                applied = self._apply_material_topology_history(
                    command, target, redo=redo)
            elif kind == "texture":
                applied = self._apply_texture_history(target)
            elif kind == "uv":
                applied = self._apply_uv_history(command["key"], target)
            elif kind == "uv_multi":
                applied = self._apply_uv_histories(target)
            elif kind == "model_state":
                applied = True
                topology = target.get("topology")
                geometry = target.get("geometry")
                if topology is not None:
                    applied = self._apply_topology_history(
                        command["owner"], topology) and applied
                elif geometry is not None:
                    applied = self._apply_geometry_history(
                        command["owner"], geometry) and applied
                if target.get("textures"):
                    applied = self._apply_texture_history(
                        target["textures"]) and applied
                for key, uvs in target.get("uvs", {}).items():
                    applied = self._apply_uv_history(key, uvs) and applied
                for key, uvs in target.get("vanm_uvs", {}).items():
                    applied = self._apply_uv_history(
                        ("@VANM", key[0], key[1]), uvs) and applied
            else:
                applied = False
        finally:
            self._history_replaying = False
        if not applied:
            return False
        self._track_origin_delta(command, 1 if redo else -1)
        if kind in ("uv", "uv_multi") and self._selected_emitter() is not None:
            self._refresh_selected_uvs()
        self._fill_polygon_inspector(self._selected_poly)
        self._sync_geometry_save_controls()
        self._update_editor_status()
        self._sync_uv_add_vertex_button()
        self._sync_editor_context()
        return True

    def _undo_edit(self) -> None:
        if not self._require_editing("Undo"):
            return
        if not self._edit_undo_stack:
            self._notify("Undo: no edit is available.", 3000)
            return
        command = self._edit_undo_stack.pop()
        if self._apply_edit_command(command, False):
            self._edit_redo_stack.append(command)
            self._notify(f"Undo: {command.get('label', 'edit')}.", 4500)
        else:
            self._edit_undo_stack.append(command)
            self._notify("Undo failed: the edited model is no longer available.",
                         6000)
        self._sync_edit_action_states()

    def _redo_edit(self) -> None:
        if not self._require_editing("Redo"):
            return
        if not self._edit_redo_stack:
            self._notify("Redo: no edit is available.", 3000)
            return
        command = self._edit_redo_stack.pop()
        if self._apply_edit_command(command, True):
            self._edit_undo_stack.append(command)
            self._notify(f"Redo: {command.get('label', 'edit')}.", 4500)
        else:
            self._edit_redo_stack.append(command)
            self._notify("Redo failed: the edited model is no longer available.",
                         6000)
        self._sync_edit_action_states()

    @staticmethod
    def _onua_model_state(obj):
        model = obj.skeleton
        geometry = (model.points, model.polygons, model.sensors) if model else None
        return geometry, obj.base_object.ades

    def _has_unsaved_model_changes(self) -> bool:
        owners = (self._geom_dirty.keys()
                  | {key[0] for key in self._texture_original}
                  | {key[0] for key in self._uv_original})
        animations = {key[0].casefold() for key in self._vanm_uv_original}
        family_animations = {
            name.casefold(): animation for name, animation in
            getattr(self._family, "animations", {}).items()}
        animations.update(name for name, animation in family_animations.items()
                          if animation.timeline_dirty)
        if not owners and not animations:
            return False
        if self._onua_saved_state is None:
            return True

        # A complete archive can preserve edits while Overwrite still has work
        # to do in the original model folder.
        owner, saved_model, saved_animations = self._onua_saved_state
        obj = self._owner_to_obj.get(owner)
        return bool(
            owners - {owner}
            or (owner in owners and (
                obj is None or self._onua_model_state(obj) != saved_model))
            or any(name not in saved_animations
                   or family_animations.get(name) != saved_animations[name]
                   for name in animations))

    def _confirm_discard_geometry(self) -> bool:
        """Confirm switching away from unsaved in-memory model edits."""

        if not self._has_unsaved_model_changes():
            return True
        if self._skip_model_switch_warning:
            return True
        if self._selected_model_is_archive_read_only():
            message = (
                "This SET.BAS model has unsaved in-memory changes.\n"
                "SET.BAS has not been modified. Export Asset Family first if "
                "you want to keep the changes.\n\n"
                "Switching models will discard them. Continue?")
        else:
            message = (
                "This model has unsaved changes.\n"
                "Switching models will discard them. Continue?")
        box = QMessageBox(QMessageBox.Icon.Question, "Unsaved changes",
                          message,
                          QMessageBox.StandardButton.Yes
                          | QMessageBox.StandardButton.No, self)
        box.setDefaultButton(QMessageBox.StandardButton.No)
        skip = QCheckBox("Don't show this again during this session")
        box.setCheckBox(skip)
        accepted = box.exec() == QMessageBox.StandardButton.Yes
        if accepted and skip.isChecked():
            self._skip_model_switch_warning = True
        return accepted
