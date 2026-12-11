"""Geometry edit operations of the workbench window: move/paste placement, delete, cut, move, scale and rotate."""

from __future__ import annotations

import copy
import math
from PySide6.QtWidgets import QMessageBox
from studio.assets.mapping import MappingIndex, transfer_material_resources
from studio.ui.widgets import LiveRotateDialog, LiveScaleDialog
from studio.rendering.geometry import (
    append_bilateral_faces,
    append_fx_bilateral_twins,
    fx_has_bilateral_twin,
    append_fx_element_clipboard,
    append_geometry_clipboard,
    apply_delete_geometry,
    FxElementClipboard,
    GeometryClipboardError,
    ImportedFxClipboard,
    plan_delete_geometry,
    stage_fx_clipboard,
)


class _GeometryOpsMixin:
    def _confirm_move_placement(self, clipboard, delta) -> None:
        """Commit Move using the exact same preview/controller as Copy."""

        owner = self.viewport.edit_owner
        fam_obj = self._owner_to_obj.get(owner) if owner else None
        model = getattr(fam_obj, "skeleton", None)
        session = self.viewport.edit_session
        if clipboard is None or delta is None or fam_obj is None \
                or model is None or session is None:
            self._notify("Move refused: the target context changed.", 8000)
            return
        if owner != getattr(clipboard, "owner", None) \
                or id(model) != getattr(clipboard, "model_identity", None):
            self._notify("Move refused: the source model changed.", 8000)
            return
        if not all(math.isfinite(float(value)) for value in delta):
            self._notify("Move refused: invalid movement delta.", 8000)
            return

        pairs = tuple(getattr(clipboard, "original_to_local", ()))
        points = tuple(getattr(clipboard, "points", ()))
        if not pairs:
            self._notify("Move refused: no source vertices are available.", 8000)
            return
        before = [tuple(point) for point in model.points]
        previous_selected_owner = self._selected_owner
        previous_selected_polys = set(self._selected_polys)
        previous_selected_poly = self._selected_poly
        try:
            self._remember_geometry_original(owner)
            for original, local in pairs:
                if not (0 <= original < len(model.points)
                        and 0 <= local < len(points)):
                    raise GeometryClipboardError(
                        "the Move source vertex mapping is no longer valid")
                source = tuple(points[local])
                # A placement preview never edits live geometry.  If another
                # path changed the source underneath it, fail closed instead
                # of moving unrelated data.
                if tuple(model.points[original]) != source:
                    raise GeometryClipboardError(
                        "the Move source geometry changed during preview")
                model.points[original] = tuple(
                    source[axis] + delta[axis] for axis in range(3))

            moved_polys = self._clipboard_source_polygon_ids(clipboard)
            moved_vertices = self._clipboard_source_vertex_ids(clipboard)
            self.viewport.finish_paste_preview()
            self._refresh_object_material_faces(fam_obj)
            self._selected_owner = owner
            self._selected_polys = moved_polys
            self._selected_poly = min(moved_polys, default=None)
            # Same-owner geometry refresh must preserve the exact viewport
            # framing.  Only the selected vertices change coordinates.
            self.viewport.refresh_family_materials()
            self._rebuild_workbench(self._family, owner)
            self._refresh_fx_elements()
            self.viewport.set_selected_owner(owner)
            self.viewport.set_selected_polygon(self._selected_poly)
            self.viewport.set_highlight_polys(moved_polys)
            if moved_vertices:
                self.viewport.enter_edit_mode_with_vertices(
                    owner, moved_vertices, pick_polygons=True)
            self._on_geometry_edited(owner)
            after = [tuple(point) for point in model.points]
            self._record_edit_command({
                "kind": "geometry",
                "owner": owner,
                "before": before,
                "after": after,
                "label": "Move Geometry",
            })
            self._fill_polygon_inspector(self._selected_poly)
            self._sync_editor_context()
            self._notify(
                f"Moved {len(moved_polys)} polygon(s) with "
                f"{len(moved_vertices)} source vertex/vertices.", 8000)
        except Exception as exc:
            model.points[:] = before
            self._selected_owner = previous_selected_owner
            self._selected_polys = previous_selected_polys
            self._selected_poly = previous_selected_poly
            self.viewport.cancel_paste_preview()
            try:
                self._refresh_object_material_faces(fam_obj)
                self.viewport.refresh_family_materials()
                self._rebuild_workbench(self._family, owner)
                self._refresh_fx_elements()
                self.viewport.set_selected_owner(previous_selected_owner)
                self.viewport.set_selected_polygon(previous_selected_poly)
                self.viewport.set_highlight_polys(previous_selected_polys)
                self._sync_editor_context()
            except Exception as refresh_exc:
                self._log(f"Move rollback UI refresh failed: {refresh_exc}")
            self._notify(f"Move failed and was rolled back: {exc}.", 10000)

    def _confirm_paste_geometry(self) -> None:
        operation = self.viewport.paste_preview_operation or "copy"
        action_label = "Move Geometry" if operation == "move" else "Paste Geometry"
        if not self._require_editing(action_label):
            if self.viewport.paste_preview_active:
                self.viewport.cancel_paste_preview()
            return
        clipboard = (
            self.viewport.paste_preview_clipboard
            if self.viewport.paste_preview_active
            else self._geometry_clipboard)
        delta = self.viewport.paste_preview_delta
        if operation == "move":
            self._confirm_move_placement(clipboard, delta)
            return
        owner = self.viewport.edit_owner
        fam_obj = self._owner_to_obj.get(owner) if owner else None
        model = getattr(fam_obj, "skeleton", None)
        reason = self._commit_geometry_reason()
        if clipboard is None or delta is None or fam_obj is None \
                or model is None or reason:
            self._notify(
                f"Paste refused: {reason or 'the target context changed'}.",
                8000)
            return
        before = self._capture_topology_state(owner)
        if before is None:
            return
        had_topology_original = owner in self._topology_original
        had_geom_original = owner in self._geom_original
        previous_geom_original = copy.deepcopy(
            self._geom_original.get(owner))
        had_dirty = owner in self._geom_dirty
        previous_dirty = self._geom_dirty.get(owner)
        previous_undo = list(self._edit_undo_stack)
        previous_redo = list(self._edit_redo_stack)
        previous_selected_owner = self._selected_owner
        previous_selected_polys = set(self._selected_polys)
        previous_selected_poly = self._selected_poly
        try:
            self._topology_original.setdefault(owner, copy.deepcopy(before))
            self._remember_geometry_original(owner)
            resources_before = self._capture_family_resource_state(self._family)
            if isinstance(clipboard, ImportedFxClipboard):
                staged_family, staged, result = stage_fx_clipboard(
                    self._family, fam_obj, clipboard, delta)
                model.points[:] = staged.skeleton.points
                model.polygons[:] = staged.skeleton.polygons
                model.parsed_polygon_count = staged.skeleton.parsed_polygon_count
                fam_obj.base_object.ades[:] = staged.base_object.ades
                self._restore_family_resource_state(
                    self._family, self._capture_family_resource_state(staged_family))
            elif isinstance(clipboard, FxElementClipboard):
                result = append_fx_element_clipboard(
                    fam_obj, clipboard, delta,
                    self._family.animations if self._family else {})
            else:
                for material in clipboard.materials:
                    transfer_material_resources(self._family, material)
                result = append_geometry_clipboard(
                    model, fam_obj.base_object.ades, clipboard, delta)

            self._refresh_object_material_faces(fam_obj)
            self.viewport.finish_paste_preview()
            self._selected_owner = owner
            self._selected_polys = set(result.polygon_indices)
            self._selected_poly = (
                result.polygon_indices[0]
                if result.polygon_indices else None)
            self.viewport.refresh_family_materials()
            self._rebuild_workbench(self._family, owner)
            self._refresh_fx_elements()
            if isinstance(clipboard, FxElementClipboard):
                pasted_ids = set(result.polygon_indices)
                pasted_fx = next(
                    (element for element in self._fx_elements
                     if set(element.poly_ids) == pasted_ids
                     and element.fx_name == clipboard.fx_name
                     and element.source_kind == clipboard.source_kind),
                    None)
                if pasted_fx is not None:
                    self.fx_combo.blockSignals(True)
                    self.fx_combo.setCurrentIndex(
                        self._fx_combo_index(pasted_fx.identity))
                    self.fx_combo.blockSignals(False)
            self.viewport.set_selected_owner(owner)
            self.viewport.set_selected_polygon(self._selected_poly)
            self.viewport.set_highlight_polys(self._selected_polys)
            self.viewport.enter_edit_mode_with_vertices(
                owner, result.point_indices, pick_polygons=True)
            session = self.viewport.edit_session
            if session is not None:
                session._undo.clear()
                session._redo.clear()
            self._on_geometry_edited(owner)
            after = self._capture_topology_state(owner)
            if after is None:
                raise GeometryClipboardError(
                    "the committed topology could not be verified")
            self._record_edit_command({
                "kind": "material_topology" if getattr(clipboard, "materials", ()) else "topology",
                "owner": owner,
                "before": before,
                "after": after,
                "resource_before": resources_before,
                "resource_after": self._capture_family_resource_state(self._family),
                "label": (
                    f"Paste {clipboard.fx_name} ANM"
                    if isinstance(clipboard, FxElementClipboard)
                    else "Paste Geometry"),
            })
            self._fill_polygon_inspector(self._selected_poly)
            self._sync_editor_context()
            pasted_label = (
                f"Pasted {clipboard.fx_name} "
                f"{'VANM ' if clipboard.source_kind == 'VANM' else ''}"
                "ANM Element"
                if isinstance(clipboard, FxElementClipboard)
                else f"Pasted {len(result.polygon_indices)} polygon(s)")
            self._notify(
                f"{pasted_label} with "
                f"{len(result.point_indices)} independent vertex/vertices."
                + (
                    " Embedded source: use Export Asset Family to export the "
                    "edited model."
                    if self._is_embedded_geometry_source(fam_obj) else ""
                ),
                10000)
        except Exception as exc:
            if getattr(clipboard, "materials", ()) and 'resources_before' in locals():
                self._restore_family_resource_state(self._family, resources_before)
            try:
                rolled_back = self._restore_topology_state(owner, before)
            except Exception as rollback_exc:
                rolled_back = (
                    self._topology_content(
                        self._capture_topology_state(owner))
                    == self._topology_content(before))
                self._log(
                    "Paste rollback UI refresh failed after data restore: "
                    f"{rollback_exc}")
            if not had_topology_original:
                self._topology_original.pop(owner, None)
            if had_geom_original:
                self._geom_original[owner] = previous_geom_original
            else:
                self._geom_original.pop(owner, None)
            if had_dirty:
                self._geom_dirty[owner] = previous_dirty
            else:
                self._geom_dirty.pop(owner, None)
            self._edit_undo_stack[:] = previous_undo
            self._edit_redo_stack[:] = previous_redo
            self._selected_owner = previous_selected_owner
            self._selected_polys = previous_selected_polys
            self._selected_poly = previous_selected_poly
            self.viewport.cancel_paste_preview()
            try:
                self._refresh_object_material_faces(fam_obj)
                self.viewport.refresh_family_materials()
                self._rebuild_workbench(self._family, owner)
                self._refresh_fx_elements()
                self.viewport.set_selected_owner(previous_selected_owner)
                self.viewport.set_selected_polygon(previous_selected_poly)
                self.viewport.set_highlight_polys(previous_selected_polys)
                self._sync_editor_context()
            except Exception as refresh_exc:
                self._log(
                    "Paste rollback UI refresh failed: "
                    f"{refresh_exc}")
            self._notify(
                "Paste Geometry failed and "
                f"{'was rolled back' if rolled_back else 'rollback failed'}: "
                f"{exc}.", 9000)

    def _mirror_fx_targets(self) -> list:
        """Selected ANM elements that show on one side only."""

        fam_obj = self._workbench_obj
        return [element for element in self._active_fx_elements()
                if element.shared_state == "exclusive" and len(element.poly_ids) == 1
                and not (fam_obj is not None and fx_has_bilateral_twin(fam_obj, element))]

    def _mirror_fx_reason(self) -> str:
        reason = self._mirror_faces_reason()
        if reason:
            return reason
        if not self._active_fx_elements():
            return "select an ANM first"
        if not self._mirror_fx_targets():
            return "the selected ANM already shows on both sides"
        return ""

    def _mirror_faces_reason(self) -> str:
        if not self._editing_allowed():
            return "enable Edit Mode on one model"
        if self.viewport.paste_preview_active:
            return "finish or cancel the active placement preview first"
        session, owner, fam_obj = self._geometry_context()
        if session is None or session.modal_active or owner is None:
            return "enable Edit Mode on one model"
        if fam_obj is None or fam_obj is not self._workbench_obj:
            return "the active owner is not the editable model"
        model = fam_obj.skeleton
        if model is None or model.poo2_payload_offset is None \
                or model.pol2_payload_offset is None:
            return "decoded data has no structural POO2/POL2 writer"
        writer_reason = self._geometry_writer_reason(owner, fam_obj)
        if writer_reason:
            return writer_reason
        mapping = MappingIndex(fam_obj)
        if mapping.invalid:
            return "the model contains invalid ATTS polygon references"
        if mapping.duplicates:
            return "the model contains duplicate polygon mappings"
        return ""

    def _mirror_fx_elements(self) -> None:
        """Mirror ANM: add the opposite-winding face so the ANM shows from both sides."""

        reason = self._mirror_fx_reason()
        if reason:
            self._notify(f"Mirror ANM refused: {reason}.", 9000)
            return
        elements = self._mirror_fx_targets()
        self._mirror_faces(
            "Mirror ANM", {pid for element in elements for pid in element.poly_ids},
            lambda obj: append_fx_bilateral_twins(obj, elements))

    def _mirror_texture_targets(self):
        return [
            (pid, ref.block_index, ref.atts_index)
            for pid in sorted(self._resolved_geometry_polys())
            if self._smart_polygon_selection(pid) == {pid}
            for ref in self._mapping_index.refs[pid]
        ]

    def _mirror_texture_reason(self) -> str:
        reason = self._mirror_faces_reason()
        if reason:
            return reason
        selected = self._resolved_geometry_polys()
        if not selected or not selected.issubset(self._static_texture_polygons()):
            return "select static textured faces"
        if not self._mirror_texture_targets():
            return "the selected textures already have a back face"
        return ""

    def _mirror_texture(self) -> None:
        reason = self._mirror_texture_reason()
        if reason:
            self._notify(f"Mirror Texture refused: {reason}.", 9000)
            return
        faces = self._mirror_texture_targets()
        self._mirror_faces(
            "Mirror Texture", {pid for pid, _, _ in faces},
            lambda obj: append_bilateral_faces(obj, faces))

    def _mirror_faces(self, label, source_polys, append) -> None:
        owner = self.viewport.edit_owner
        fam_obj = self._owner_to_obj.get(owner)
        before = self._capture_topology_state(owner)
        if before is None:
            return
        had_topology_original = owner in self._topology_original
        had_geom_original = owner in self._geom_original
        previous_geom_original = copy.deepcopy(self._geom_original.get(owner))
        had_dirty = owner in self._geom_dirty
        previous_dirty = self._geom_dirty.get(owner)
        previous_undo = list(self._edit_undo_stack)
        previous_redo = list(self._edit_redo_stack)
        previous_selected_owner = self._selected_owner
        previous_selected_polys = set(self._selected_polys)
        previous_selected_poly = self._selected_poly
        try:
            self._topology_original.setdefault(owner, copy.deepcopy(before))
            self._remember_geometry_original(owner)
            resources_before = self._capture_family_resource_state(self._family)
            result = append(fam_obj)
            self._refresh_object_material_faces(fam_obj)
            self._selected_owner = owner
            self._selected_polys = set(result.polygon_indices) | source_polys
            self._selected_poly = min(self._selected_polys)
            self.viewport.refresh_family_materials()
            self._rebuild_workbench(self._family, owner)
            self._refresh_fx_elements()
            self.viewport.set_selected_owner(owner)
            self.viewport.set_selected_polygon(self._selected_poly)
            self.viewport.set_highlight_polys(self._selected_polys)
            vertices = sorted(self._polygon_vertices(
                fam_obj.skeleton, self._selected_polys))
            self.viewport.enter_edit_mode_with_vertices(
                owner, vertices, pick_polygons=True)
            session = self.viewport.edit_session
            if session is not None:
                session._undo.clear()
                session._redo.clear()
            self._on_geometry_edited(owner)
            after = self._capture_topology_state(owner)
            if after is None:
                raise GeometryClipboardError(
                    "the mirrored topology could not be verified")
            self._record_edit_command({
                "kind": "topology",
                "owner": owner,
                "before": before,
                "after": after,
                "resource_before": resources_before,
                "resource_after": self._capture_family_resource_state(self._family),
                "label": label,
            })
            self._fill_polygon_inspector(self._selected_poly)
            self._sync_editor_context()
            self._notify(
                f"{label}: {len(source_polys)} face(s) now show from both sides."
                + (" Embedded source: use Export Asset Family to export the edited model."
                   if self._is_embedded_geometry_source(fam_obj) else ""),
                10000)
        except Exception as exc:
            try:
                rolled_back = self._restore_topology_state(owner, before)
            except Exception as rollback_exc:
                rolled_back = (
                    self._topology_content(self._capture_topology_state(owner))
                    == self._topology_content(before))
                self._log(f"{label} rollback UI refresh failed: {rollback_exc}")
            if not had_topology_original:
                self._topology_original.pop(owner, None)
            if had_geom_original:
                self._geom_original[owner] = previous_geom_original
            else:
                self._geom_original.pop(owner, None)
            if had_dirty:
                self._geom_dirty[owner] = previous_dirty
            else:
                self._geom_dirty.pop(owner, None)
            self._edit_undo_stack[:] = previous_undo
            self._edit_redo_stack[:] = previous_redo
            self._selected_owner = previous_selected_owner
            self._selected_polys = previous_selected_polys
            self._selected_poly = previous_selected_poly
            try:
                self._refresh_object_material_faces(fam_obj)
                self.viewport.refresh_family_materials()
                self._rebuild_workbench(self._family, owner)
                self._refresh_fx_elements()
                self.viewport.set_selected_owner(previous_selected_owner)
                self.viewport.set_selected_polygon(previous_selected_poly)
                self.viewport.set_highlight_polys(previous_selected_polys)
                self._sync_editor_context()
            except Exception as refresh_exc:
                self._log(f"{label} rollback UI refresh failed: {refresh_exc}")
            self._notify(
                f"{label} failed and "
                f"{'was rolled back' if rolled_back else 'rollback failed'}: {exc}.", 9000)

    def _delete_geometry_plan(self):
        reason = self._delete_geometry_reason()
        if reason:
            raise GeometryClipboardError(reason)
        owner = self.viewport.edit_owner
        fam_obj = self._owner_to_obj[owner]
        element = self._active_fx_selection()
        selected = self._resolved_geometry_polys()
        mapping = MappingIndex(fam_obj)
        return plan_delete_geometry(
            fam_obj, selected, mapping,
            self._unsafe_fx_geometry_polys(owner, selected), allow_empty=bool(element))

    def _delete_geometry_reason(self) -> str:
        if not self._editing_allowed():
            return "enable Edit Mode on one model"
        session, owner, fam_obj = self._geometry_context()
        if self.viewport.paste_preview_active:
            return "cancel the active placement preview first"
        if session is None or owner is None:
            return "enable Edit Mode on one model"
        if fam_obj is None or fam_obj is not self._workbench_obj:
            return "the active owner is not the editable model"
        element = self._active_fx_selection()
        mixed_reason = self._mixed_fx_selection_reason(element)
        if mixed_reason:
            return mixed_reason
        if element is not None and element.shared_state == "invalid":
            return (
                f"{element.fx_name} is structurally invalid")
        selected = self._resolved_geometry_polys()
        if not selected:
            return "select one or more complete polygons first"
        if any(key[0] == owner for key in self._texture_original):
            return (
                "save or reset pending material previews before changing "
                "topology")
        try:
            mapping = MappingIndex(fam_obj)
            plan_delete_geometry(
                fam_obj, selected, mapping,
                self._unsafe_fx_geometry_polys(
                    owner, selected), allow_empty=bool(element))
        except GeometryClipboardError as exc:
            return str(exc)
        return ""

    def can_delete_geometry(self) -> bool:
        return not self._delete_geometry_reason()

    def _apply_delete_plan(self, owner: str, fam_obj, plan,
                           *, label: str,
                           preserve_polygons=(),
                           preserve_vertices=()) -> int:
        model = fam_obj.skeleton
        before = self._capture_topology_state(owner)
        if before is None:
            raise GeometryClipboardError(
                "the topology snapshot could not be created")
        had_topology_original = owner in self._topology_original
        previous_geom_original = self._geom_original.get(owner)
        previous_dirty = self._geom_dirty.get(owner)
        try:
            self._topology_original.setdefault(owner, copy.deepcopy(before))
            self._remember_geometry_original(owner)
            result = apply_delete_geometry(
                model, fam_obj.base_object.ades, plan)
            polygon_remap = dict(result.old_to_new_polygon)
            self._remap_uv_tracking(owner, before, polygon_remap)
            self._fx_aliases = {
                ((key[0], tuple(polygon_remap[p] for p in key[1])) if key[0] == owner else key): value
                for key, value in self._fx_aliases.items()
                if key[0] != owner or all(p in polygon_remap for p in key[1])}
            point_remap = dict(result.old_to_new_point)
            remapped_polygons = {
                polygon_remap[poly_id]
                for poly_id in preserve_polygons
                if poly_id in polygon_remap}
            remapped_vertices = {
                point_remap[point_id]
                for point_id in preserve_vertices
                if point_id in point_remap}
            active_session = self.viewport.edit_session
            if active_session is not None:
                active_session.select_none()
            self._refresh_object_material_faces(fam_obj)
            self._selected_owner = owner
            self._selected_polys = remapped_polygons
            self._selected_poly = min(
                remapped_polygons, default=None)
            self.viewport.refresh_family_materials()
            self._rebuild_workbench(self._family, owner)
            self._refresh_fx_elements()
            self.viewport.set_selected_owner(owner)
            self.viewport.set_selected_polygon(self._selected_poly)
            self.viewport.set_highlight_polys(remapped_polygons)
            if remapped_vertices:
                self.viewport.enter_edit_mode_with_vertices(
                    owner, remapped_vertices, pick_polygons=True)
            else:
                self.viewport.enter_edit_mode(owner)
                self.viewport.configure_edit_interaction(
                    selected_only=True, pick_polygons=True)
            session = self.viewport.edit_session
            if session is not None:
                if remapped_vertices:
                    session.set_selection(remapped_vertices)
                else:
                    session.select_none()
                session._undo.clear()
                session._redo.clear()
            self._on_geometry_edited(owner)
            after = self._capture_topology_state(owner)
            if after is None:
                raise GeometryClipboardError(
                    "the committed topology could not be verified")
            self._fill_polygon_inspector(self._selected_poly)
            self._sync_editor_context()
            self._record_edit_command({
                "kind": "topology",
                "owner": owner,
                "before": before,
                "after": after,
                "label": label,
            })
            return len(result.deleted_polygon_indices)
        except Exception as exc:
            self._restore_topology_state(owner, before)
            if not had_topology_original:
                self._topology_original.pop(owner, None)
            if previous_geom_original is None:
                self._geom_original.pop(owner, None)
            else:
                self._geom_original[owner] = previous_geom_original
            if previous_dirty is None:
                self._geom_dirty.pop(owner, None)
            else:
                self._geom_dirty[owner] = previous_dirty
            if isinstance(exc, GeometryClipboardError):
                raise
            raise GeometryClipboardError(
                f"the topology commit failed and was rolled back: {exc}") \
                from exc

    def _delete_geometry(self) -> None:
        if not self._require_editing("Delete Geometry"):
            return
        element = self._active_fx_selection()
        fx_elements = self._active_fx_elements()
        try:
            plan = self._delete_geometry_plan()
        except GeometryClipboardError as exc:
            self._notify(f"Delete refused: {exc}.", 8000)
            return
        count = len(plan.deleted_polygon_indices)
        question = (
            f"Delete {len(fx_elements)} complete ANM elements "
            f"({count} polygon(s))?\n"
            if len(fx_elements) > 1 else
            f"Delete the complete {element.fx_name} "
            f"{'VANM ' if element.source_kind == 'VANM' else ''}"
            f"ANM element ({count} polygon(s))?\n"
            if element is not None else
            f"Delete {count} selected polygon(s)?\n"
        ) + "This operation can be undone."
        answer = QMessageBox.question(
            self,
            f"Delete {element.fx_name} ANM?"
            if element is not None else "Delete geometry?",
            question,
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
            QMessageBox.StandardButton.No)
        if answer != QMessageBox.StandardButton.Yes:
            self._notify("Delete cancelled.", 3000)
            return
        owner = self.viewport.edit_owner
        fam_obj = self._owner_to_obj[owner]
        try:
            deleted = self._apply_delete_plan(
                owner, fam_obj, plan,
                label=(
                    "Delete ANM elements"
                    if len(fx_elements) > 1 else
                    f"Delete {element.fx_name} ANM"
                    if element is not None else "Delete Geometry"))
        except GeometryClipboardError as exc:
            self._notify(f"Delete refused: {exc}.", 8000)
            return
        deleted_message = (
            f"Deleted {len(fx_elements)} complete ANM elements. "
            if len(fx_elements) > 1 else
            f"Deleted complete {element.fx_name} ANM element. "
            if element is not None else
            f"Deleted {deleted} selected polygon(s). "
        ) + "This operation can be undone."
        self._notify(deleted_message, 8000)

    def _cut_geometry(self) -> None:
        """Cut the selection: clipboard copy plus one undoable removal."""

        if not self._require_editing("Cut Geometry"):
            return
        if self.viewport.paste_preview_active:
            self.viewport.cancel_paste_preview()
        reason = self._copy_geometry_reason()
        if reason:
            self._notify(f"Cut refused: {reason}.", 7000)
            return
        try:
            plan = self._delete_geometry_plan()
        except GeometryClipboardError as exc:
            self._notify(f"Cut refused: {exc}.", 9000)
            return
        try:
            clipboard, descriptor = self._build_geometry_placement_clipboard()
        except GeometryClipboardError as exc:
            self._notify(f"Cut refused: {exc}.", 9000)
            return
        owner = self.viewport.edit_owner
        fam_obj = self._owner_to_obj.get(owner) if owner else None
        if fam_obj is None:
            self._notify(
                "Cut refused: the editable model is unavailable.", 7000)
            return
        try:
            self._apply_delete_plan(owner, fam_obj, plan, label="Cut Geometry")
        except GeometryClipboardError as exc:
            self._notify(f"Cut refused: {exc}.", 9000)
            return
        # Store the clipboard only after the removal succeeded: a failed cut
        # keeps the previous clipboard and leaves the geometry untouched.
        self._geometry_clipboard = clipboard
        self._sync_edit_action_states()
        self._notify(
            f"Cut {descriptor}. The copy is ready for Paste.", 8000)

    def _set_origin_to_model_center(self) -> None:
        if not self._require_editing("Set Origin to Model Center"):
            return
        if self.viewport.paste_preview_active:
            self._notify(
                "Center refused: finish or cancel the active placement first.",
                7000)
            return
        owner = self.viewport.edit_owner
        fam_obj = self._owner_to_obj.get(owner) if owner else None
        if not self.viewport.center_edit_model_at_origin():
            self._notify("The model's origin is already at its center.", 4500)
            return
        children = bool(fam_obj is not None and fam_obj.kids)
        self._notify(
            "Origin set to the model's center. Undo restores it."
            + (" Child BASE objects keep their own offset." if children
               else ""), 7000)

    def _set_selection_as_origin(self) -> None:
        """Set the selection as local zero while keeping its view position."""

        if not self._require_editing("Set Selection as Origin"):
            return
        if self.viewport.paste_preview_active:
            self._notify(
                "Set Origin refused: finish or cancel the active placement "
                "first.", 7000)
            return
        session = self.viewport.edit_session
        if session is None or not session.selection:
            self._notify("Set Origin: select an element first.", 5000)
            return
        if not self.viewport.center_edit_model_at_origin(selection_only=True):
            self._notify("The selection is already the origin.", 4500)
            return
        self._notify(
            "Selection set as the model's origin. Undo restores it.", 7000)

    def _move_selected_geometry(self) -> None:
        if not self._require_editing("Move"):
            return
        if self.viewport.paste_preview_active:
            self._notify(
                "Move refused: finish or cancel the active placement first.",
                7000)
            return
        session = self.viewport.edit_session
        if session is None or session.modal_active:
            return
        if self._emitter_anchors_selected():
            self.viewport._begin_modal("grab")
            return
        reason = self._copy_geometry_reason()
        if reason:
            self._notify(f"Move refused: {reason}.", 7000)
            return
        try:
            clipboard, descriptor = self._build_geometry_placement_clipboard()
        except GeometryClipboardError as exc:
            self._notify(f"Move refused: {exc}.", 9000)
            return
        self._start_geometry_placement(
            "move", clipboard, descriptor, store_copy=False)

    def _scale_selected_geometry(self) -> None:
        if not self._require_editing("Scale"):
            return
        if self._family is None:
            self._notify("Scale: load a model first.")
            return
        if self._live_rotate_dialog is not None \
                and self._live_rotate_dialog.isVisible():
            self._live_rotate_dialog.raise_()
            self._live_rotate_dialog.activateWindow()
            self._notify("Finish the active Rotate preview first.")
            return
        if self._live_scale_dialog is not None \
                and self._live_scale_dialog.isVisible():
            self._live_scale_dialog.raise_()
            self._live_scale_dialog.activateWindow()
            return
        if not self.viewport.is_edit_mode:
            self._notify("Scale: the current model is not in Edit Mode.")
            return
        if not self.viewport.begin_scale_preview(select_all_if_empty=True):
            self._notify("Scale: no editable vertices are available.")
            return
        dialog = LiveScaleDialog(self)
        self._live_scale_dialog = dialog
        dialog.factorChanged.connect(self.viewport.update_scale_preview)
        def finish(accepted: bool) -> None:
            if self._live_scale_dialog is not dialog:
                return
            if accepted:
                self.viewport.update_scale_preview(dialog.factor())
            changed = self.viewport.finish_scale_preview(accepted)
            self._live_scale_dialog = None
            self._notify(
                f"Scale applied at {dialog.factor():.2f}x."
                if changed else
                "Scale cancelled." if not accepted else
                "Scale unchanged.", 4500)
            self.viewport.setFocus()

        dialog.accepted.connect(lambda: finish(True))
        dialog.rejected.connect(lambda: finish(False))
        dialog.show()

    def _rotate_selected_geometry(self) -> None:
        if not self._require_editing("Rotate"):
            return
        if self._family is None:
            self._notify("Rotate: load a model first.")
            return
        if self._live_scale_dialog is not None \
                and self._live_scale_dialog.isVisible():
            self._live_scale_dialog.raise_()
            self._live_scale_dialog.activateWindow()
            self._notify("Finish the active Scale preview first.")
            return
        if self._live_rotate_dialog is not None \
                and self._live_rotate_dialog.isVisible():
            self._live_rotate_dialog.raise_()
            self._live_rotate_dialog.activateWindow()
            return
        if not self.viewport.is_edit_mode:
            self._notify("Rotate: the current model is not in Edit Mode.")
            return
        if not self.viewport.begin_rotate_preview(select_all_if_empty=True):
            self._notify("Rotate: no editable vertices are available.")
            return
        dialog = LiveRotateDialog(self)
        self._live_rotate_dialog = dialog
        dialog.rotationChanged.connect(
            self.viewport.update_rotate_preview)

        def finish(accepted: bool) -> None:
            if self._live_rotate_dialog is not dialog:
                return
            if accepted:
                self.viewport.update_rotate_preview(
                    dialog.axis(), dialog.angle_degrees())
            changed = self.viewport.finish_rotate_preview(accepted)
            self._live_rotate_dialog = None
            self._notify(
                f"Rotate applied: {dialog.angle_degrees():+.2f}° around "
                f"{dialog.axis()}."
                if changed else
                "Rotate cancelled." if not accepted else
                "Rotate unchanged.", 4500)
            self.viewport.setFocus()

        dialog.accepted.connect(lambda: finish(True))
        dialog.rejected.connect(lambda: finish(False))
        dialog.show()

    def _cancel_live_scale(self) -> None:
        """Cancel a non-modal scale preview before its model disappears."""

        dialog = self._live_scale_dialog
        if dialog is None:
            return
        if dialog.isVisible():
            dialog.reject()
        else:
            self.viewport.finish_scale_preview(False)
            self._live_scale_dialog = None

    def _cancel_live_rotate(self) -> None:
        """Cancel a non-modal rotation preview before its model disappears."""

        dialog = self._live_rotate_dialog
        if dialog is None:
            return
        if dialog.isVisible():
            dialog.reject()
        else:
            self.viewport.finish_rotate_preview(False)
            self._live_rotate_dialog = None

    def _cancel_live_transforms(self) -> None:
        self._cancel_live_scale()
        self._cancel_live_rotate()

    def _emitter_anchors_selected(self) -> bool:
        session = self.viewport.edit_session
        return bool(session is not None and session.selection
                    and session.selection.issubset(self._viewport_emitter_anchors())
                    and not self._selected_polys)

    def _select_viewport_emitter_anchors(self, anchors, select: bool) -> None:
        session = self.viewport.edit_session
        if session is None or session.modal_active or self.viewport.paste_preview_active:
            return
        vertices = anchors if select else session.selection - anchors
        if select:
            self._clear_model_selection()
        else:
            self._clear_emitter_selection()
            self._selected_polys.intersection_update(
                index for index in self._selected_polys
                if 0 <= index < len(session.model.polygons)
                and set(session.model.polygons[index]).issubset(vertices))
            self._mirror_select_source_polys.intersection_update(self._selected_polys)
        self.viewport.select_edit_vertices(sorted(vertices), include_protected=True)
        if select and len(vertices) == 1:
            self._select_emitter_from_vertex(vertices)
