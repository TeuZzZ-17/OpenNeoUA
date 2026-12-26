"""AssemblyWindow mixin: geometry editing: transform gizmo, mirror selection, copy/paste/move/
delete of geometry, viewport context menu and the edit history (undo/redo)."""

from __future__ import annotations

import copy
import math
from pathlib import Path

from PySide6.QtGui import (
    QCursor,
)
from PySide6.QtWidgets import QMessageBox

from studio.assets.family import (
    _is_setbas_family,
    rebuild_materials,
)
from studio.assets.mapping import export_base_object_bytes, MappingEditError, MappingIndex
from studio.formats.sklt import (
    parse_sklt_bytes,
    SkltParseError,
)
from studio.rendering.geometry import (
    build_fx_elements_clipboard,
    build_geometry_clipboard,
    FxElement,
    FxElementClipboard,
    GeometryClipboardError,
    ImportedFxClipboard,
    match_mirror_points,
    match_mirror_polygons,
    stage_fx_clipboard,
    unsafe_fx_geometry_polys,
    validate_fx_element_clipboard,
)
from studio.workbench.window_geometry_ops import _GeometryOpsMixin
from studio.workbench.window_geometry_history import _GeometryHistoryMixin


class _GeometryEditMixin(_GeometryOpsMixin, _GeometryHistoryMixin):
    """Part of AssemblyWindow; `self` is always the AssemblyWindow."""

    # -- Models and Textures ------------------------------------------------------

    def _apply_transform_mode_colors(self) -> None:
        colors = {
            "move": ("#8f2530", "#ef3f50"),
            "rotate": ("#244f99", "#4b86ff"),
            "scale": ("#28783f", "#43c96c"),
        }
        for mode, button in self.transform_mode_buttons.items():
            base, border = colors[mode]
            button.setStyleSheet(
                "QPushButton:checked {"
                f"background: {base}; border: 2px solid {border};"
                "color: white; font-weight: bold; }")

    def _set_transform_mode(self, mode: str) -> None:
        mode = str(mode).lower()
        if mode not in ("move", "rotate", "scale"):
            return
        if self.viewport.paste_preview_active and mode != "move":
            mode = "move"
        spin = getattr(self, "gizmo_intensity_spin", None)
        if spin is not None:
            self._transform_steps[self._transform_mode] = float(spin.value())
        self._transform_mode = mode
        for name, button in self.transform_mode_buttons.items():
            button.blockSignals(True)
            button.setChecked(name == mode)
            button.blockSignals(False)
        self.model_gizmo.set_mode(mode)
        self._apply_transform_mode_colors()
        settings = {
            "move": {
                "label": "Move step",
                "help": (
                    "UA axes: -Y = Up, +Y = Down. Diagonal handles apply "
                    "the full step on every active axis."),
                "range": (0.001, 1000.0),
                "step": 0.1,
                "suffix": " model units",
                "tip": (
                    "Type the exact movement distance applied by each gizmo "
                    "nudge."),
            },
            "rotate": {
                "label": "Rotate step",
                "help": (
                    "Positive and negative rotation use the right-hand rule "
                    "around the selected model-space X, Y or Z axis."),
                "range": (0.1, 360.0),
                "step": 1.0,
                "suffix": "°",
                "tip": "Set the angle applied by each rotation action.",
            },
            "scale": {
                "label": "Scale step",
                "help": (
                    "Scale X, Y, Z or all axes. Minus handles apply the safe "
                    "inverse and never use a zero or negative factor."),
                "range": (0.1, 95.0),
                "step": 1.0,
                "suffix": "%",
                "tip": "Set the percentage applied by each scale action.",
            },
        }[mode]
        self.transform_step_label.setText(settings["label"])
        self.model_gizmo.setToolTip(settings["help"])
        self.auto_align_check.setVisible(mode == "move")
        self._transform_options_layout.removeWidget(
            self.mirror_select_check)
        self._transform_options_layout.addWidget(
            self.mirror_select_check, 0, 0)
        spin.blockSignals(True)
        spin.display_mode = mode
        spin.setRange(*settings["range"])
        spin.setDecimals(4)
        spin.setSingleStep(settings["step"])
        spin.setSuffix(settings["suffix"])
        spin.setValue(self._transform_steps[mode])
        spin.setToolTip(settings["tip"])
        spin.blockSignals(False)
        slider = self.gizmo_intensity_slider
        slider.blockSignals(True)
        if mode == "move":
            slider.setRange(0, 1000)
            slider.setValue(self._gizmo_intensity_to_slider(spin.value()))
        elif mode == "rotate":
            slider.setRange(1, 3600)
            slider.setValue(round(spin.value() * 10.0))
        else:
            slider.setRange(1, 950)
            slider.setValue(round(spin.value() * 10.0))
        slider.setToolTip(settings["tip"])
        slider.blockSignals(False)
        self.viewport.set_direct_transform(mode, spin.value())

    def _mirror_axes(self) -> tuple[int, ...]:
        return (0, 1, 2)

    def _on_mirror_select_toggled(self, enabled: bool) -> None:
        session = self.viewport.edit_session
        if enabled:
            if session is not None:
                session.set_mirror_enabled(True)
            self._expand_current_mirror_selection()
        else:
            source_vertices = (
                set(session.mirror_source_selection)
                if session is not None else set())
            context = self._mirror_selection_context()
            if context is not None and self._mirror_select_source_polys:
                _session, owner, fam_obj = context
                self._set_mirror_polygon_selection(
                    owner, fam_obj,
                    self._mirror_select_source_polys)
            elif session is not None and source_vertices:
                session.set_selection(source_vertices)
                self._selected_polys.clear()
                self._selected_poly = None
                self._on_edit_selection_details_changed(
                    source_vertices, "programmatic")
            self._mirror_select_source_polys.clear()
            if session is not None:
                session.set_mirror_enabled(False)
                session.set_mirror_source_selection(())
        self._sync_edit_action_states()

    def _begin_gizmo_nudge(self, direction) -> None:
        if not self._editing_allowed():
            return
        if self.viewport.paste_preview_active:
            return
        if self._transform_mode == "move":
            self.viewport.begin_model_nudge()
        else:
            self.viewport.begin_model_transform(
                self._transform_mode, direction)

    @staticmethod
    def _slider_to_gizmo_intensity(value: int) -> float:
        normalized = max(0.0, min(1.0, int(value) / 1000.0))
        return 10.0 ** (-3.0 + normalized * 6.0)

    @staticmethod
    def _gizmo_intensity_to_slider(value: float) -> int:
        safe = max(0.001, min(1000.0, float(value)))
        normalized = (math.log10(safe) + 3.0) / 6.0
        return max(0, min(1000, round(normalized * 1000.0)))

    def _gizmo_intensity(self) -> float:
        spin = getattr(self, "gizmo_intensity_spin", None)
        return float(spin.value()) if spin is not None else 1.0

    def _set_gizmo_intensity_from_slider(self, value: int) -> None:
        spin = getattr(self, "gizmo_intensity_spin", None)
        if spin is None:
            return
        if self._transform_mode == "move":
            step = self._slider_to_gizmo_intensity(value)
        else:
            step = float(value) / 10.0
        spin.blockSignals(True)
        spin.setValue(step)
        spin.blockSignals(False)
        self._transform_steps[self._transform_mode] = float(spin.value())
        self.viewport.set_direct_transform(
            self._transform_mode, spin.value())

    def _set_gizmo_slider_from_intensity(self, value: float) -> None:
        slider = getattr(self, "gizmo_intensity_slider", None)
        if slider is None:
            return
        slider.blockSignals(True)
        if self._transform_mode == "move":
            slider.setValue(self._gizmo_intensity_to_slider(value))
        else:
            slider.setValue(round(float(value) * 10.0))
        slider.blockSignals(False)
        self._transform_steps[self._transform_mode] = float(value)
        self.viewport.set_direct_transform(
            self._transform_mode, value)

    def _apply_gizmo_nudge(self, direction) -> None:
        # ModelSpaceGizmo is normally disabled in View Mode, but guard the
        # callback too so programmatic signals/shortcuts cannot mutate data.
        if not self._editing_allowed():
            return
        step = self._gizmo_intensity()
        if self.viewport.paste_preview_active:
            dx, dy, dz = (component * step for component in direction)
            self.viewport.nudge_paste_preview_model(dx, dy, dz)
        elif self._transform_mode == "move":
            dx, dy, dz = (component * step for component in direction)
            self.viewport.nudge_edit_selection_model(dx, dy, dz)
        elif self._transform_mode == "rotate":
            self.viewport.rotate_edit_selection_model(math.radians(step))
        elif self._transform_mode == "scale":
            self.viewport.scale_edit_selection_model(step / 100.0)

    def _finish_gizmo_nudge(self) -> None:
        if not self.viewport.paste_preview_active \
                and self._transform_mode == "move":
            self.viewport.end_model_nudge()
        elif not self.viewport.paste_preview_active:
            self.viewport.end_model_transform()
        self.viewport.setFocus()

    def _mirror_selection_context(self):
        session, owner, fam_obj = self._geometry_context()
        if not self._editing_allowed() or session is None or owner is None:
            return None
        if fam_obj is None or fam_obj is not self._workbench_obj:
            return None
        if self.viewport.paste_preview_active:
            return None
        return session, owner, fam_obj

    def _mirror_select_active(self) -> bool:
        check = getattr(self, "mirror_select_check", None)
        return bool(
            check is not None and check.isChecked()
            and self._mirror_selection_context() is not None)

    def _complete_fx_polygon_selection(self, polygon_ids) -> set[int]:
        """Keep every detected FX1/FX2 element structurally atomic."""

        selected = {int(poly_id) for poly_id in polygon_ids}
        for element in self._fx_elements:
            if element.owner_path == self.viewport.edit_owner \
                    and selected.intersection(element.poly_ids):
                selected.update(element.poly_ids)
        return selected

    def _mirrored_fx_element_polygons(
            self, selected_polys, point_match) -> set[int]:
        """Resolve atomic ANM counterparts hidden by bilateral POL2 ambiguity.

        A bilateral FX1/FX2 element is stored as two opposite-winding POL2
        faces that share one vertex set.  The generic polygon matcher correctly
        treats the two mirrored target faces as ambiguous, but at ANM-element
        level they are one unique editable object.  Match those complete
        elements by their reflected POO2 vertex sets without guessing between
        genuinely distinct overlapping ANM elements.
        """

        owner = self.viewport.edit_owner
        selected = {int(poly_id) for poly_id in selected_polys}
        if owner is None or not selected:
            return set()
        elements = [
            element for element in self._fx_elements
            if element.owner_path == owner
            and element.shared_state != "invalid"
            and element.vertex_indices
        ]
        sources = [
            element for element in elements
            if set(element.poly_ids).issubset(selected)
        ]
        if not sources:
            return set()

        by_vertices: dict[tuple[str, str, frozenset[int]], list[FxElement]] = {}
        for element in elements:
            key = (
                element.fx_name,
                element.source_kind,
                frozenset(element.vertex_indices),
            )
            by_vertices.setdefault(key, []).append(element)

        axis_maps = {
            axis: dict(pairs) for axis, pairs in point_match.axis_pairs
        }
        axes = tuple(point_match.axes)
        recipients: set[int] = set()
        for source in sources:
            source_vertices = tuple(source.vertex_indices)
            source_key = frozenset(source_vertices)
            for mask in range(1, 1 << len(axes)):
                target_vertices = list(source_vertices)
                valid = True
                for bit, axis in enumerate(axes):
                    if not (mask & (1 << bit)):
                        continue
                    axis_map = axis_maps.get(axis, {})
                    remapped = []
                    for vertex in target_vertices:
                        target = axis_map.get(vertex)
                        if target is None:
                            valid = False
                            break
                        remapped.append(target)
                    if not valid:
                        break
                    target_vertices = remapped
                if not valid:
                    continue
                target_key = frozenset(target_vertices)
                if target_key == source_key:
                    continue
                matches = by_vertices.get((
                    source.fx_name, source.source_kind, target_key), ())
                # One logical FX element may contain two bilateral faces, but
                # two separate elements at the same coordinates remain truly
                # ambiguous and must not be selected automatically.
                if len(matches) == 1:
                    recipients.update(matches[0].poly_ids)
        return recipients

    def _mirrored_polygon_selection(self, polygon_ids) -> set[int]:
        context = self._mirror_selection_context()
        if context is None:
            return {int(poly_id) for poly_id in polygon_ids}
        session, _owner, _fam_obj = context
        selected = self._complete_fx_polygon_selection({
            int(poly_id) for poly_id in polygon_ids
            if 0 <= int(poly_id) < len(session.model.polygons)})
        if not selected:
            return set()
        result = match_mirror_polygons(
            session.model.points, session.model.polygons,
            selected, self._mirror_axes())
        recipients = set(result.recipient_indices)
        recipients.update(self._mirrored_fx_element_polygons(
            selected, result.point_match))
        return self._complete_fx_polygon_selection(selected | recipients)

    def _mirrored_vertex_selection(self, vertex_ids) -> set[int]:
        context = self._mirror_selection_context()
        if context is None:
            return {int(vertex_id) for vertex_id in vertex_ids}
        session, _owner, _fam_obj = context
        selected = {
            int(vertex_id) for vertex_id in vertex_ids
            if 0 <= int(vertex_id) < len(session.model.points)}
        if not selected:
            return set()
        result = match_mirror_points(
            session.model.points, selected, self._mirror_axes())
        return selected | set(result.recipient_indices)

    @staticmethod
    def _polygon_vertices(model, polygon_ids) -> set[int]:
        return {
            vertex
            for poly_id in polygon_ids
            if 0 <= poly_id < len(model.polygons)
            for vertex in model.polygons[poly_id]}

    def _set_mirror_transform_source(self, vertex_ids) -> None:
        session = self.viewport.edit_session
        if session is None:
            return
        session.set_mirror_enabled(
            bool(self.mirror_select_check.isChecked()))
        session.set_mirror_source_selection(vertex_ids)

    def _set_mirror_polygon_selection(
            self, owner: str, fam_obj, polygon_ids,
            source_polygon_ids=(), *, extra_vertices=()) -> None:
        selected = {
            int(poly_id) for poly_id in polygon_ids
            if 0 <= int(poly_id) < len(fam_obj.skeleton.polygons)}
        vertices = {
            index for poly_id in selected
            for index in fam_obj.skeleton.polygons[poly_id]}
        vertices.update(extra_vertices)
        self._selected_owner = owner
        self._selected_polys = selected
        self._selected_poly = min(selected, default=None)
        session = self.viewport.edit_session
        if session is not None and session.model is fam_obj.skeleton:
            session.set_selection(vertices)
            self._set_mirror_transform_source(
                self._polygon_vertices(
                    fam_obj.skeleton, source_polygon_ids))
        self.viewport.set_selected_owner(owner)
        self.viewport.set_selected_polygon(self._selected_poly)
        self.viewport.set_highlight_polys(selected)
        element = next((
            candidate for candidate in self._fx_elements
            if candidate.owner_path == owner
            and set(candidate.poly_ids).issubset(selected)
        ), None)
        self.fx_combo.blockSignals(True)
        self.fx_combo.setCurrentIndex(
            self._fx_combo_index(element.identity) if element else 0)
        self.fx_combo.blockSignals(False)
        self._sync_poly_id_control()
        self._fill_polygon_inspector(self._selected_poly)
        self._update_material_buttons()
        self._sync_edit_action_states()
        self.viewport.setFocus()

    def _expand_current_mirror_selection(self) -> None:
        context = self._mirror_selection_context()
        if context is None:
            return
        session, owner, fam_obj = context
        explicit_polys = {
            poly_id for poly_id in self._selected_polys
            if 0 <= poly_id < len(session.model.polygons)}
        if explicit_polys:
            sources = (
                set(self._mirror_select_source_polys)
                if self._mirror_select_source_polys
                and self._mirror_select_source_polys.issubset(explicit_polys)
                else set(explicit_polys))
            sources = self._complete_fx_polygon_selection(sources)
            self._mirror_select_source_polys = sources
            expanded = self._mirrored_polygon_selection(sources)
            if self._editing_allowed():
                mirrored_polys = set(expanded)
                self._detach_mirrored_shared_fx(expanded)
                sources = self._complete_fx_polygon_selection(sources)
                self._mirror_select_source_polys = sources
                expanded = self._complete_fx_polygon_selection(
                    mirrored_polys)
            self._set_mirror_polygon_selection(
                owner, fam_obj, expanded, sources)
            return
        selected_vertices = set(session.selection)
        expanded = self._mirrored_vertex_selection(selected_vertices)
        session.set_selection(expanded)
        self._set_mirror_transform_source(selected_vertices)
        self._selected_polys.clear()
        self._on_edit_selection_details_changed(
            expanded, "programmatic")

    def _unsafe_fx_geometry_polys(
            self, owner: str, selected_polys) -> set[int]:
        return unsafe_fx_geometry_polys(
            self._fx_elements, owner, selected_polys)

    def _build_geometry_placement_clipboard(self, elements=None):
        """Build the one immutable source used by both Copy and Move."""

        explicit_elements = tuple(elements) if elements is not None else None
        fx_elements = (
            explicit_elements if explicit_elements is not None
            else tuple(self._active_fx_elements()))
        if fx_elements:
            element = fx_elements[0]
            family = self._family
            fam_obj = self._owner_to_obj.get(element.owner_path)
            if family is None or fam_obj is None:
                raise GeometryClipboardError(
                    "the source ANM model is unavailable")
            clipboard = build_fx_elements_clipboard(
                fam_obj, fx_elements, family.animations)
            self._selected_polys = {
                poly_id for selected in fx_elements
                for poly_id in selected.poly_ids}
            self.viewport.set_highlight_polys(self._selected_polys)
            descriptor = (
                f"{len(fx_elements)} mirrored {element.fx_name} "
                f"{'VANM ' if element.source_kind == 'VANM' else ''}elements"
                if len(fx_elements) > 1 else
                f"{element.fx_name} "
                f"{'VANM ' if element.source_kind == 'VANM' else ''}Element")
            return clipboard, descriptor

        owner = self.viewport.edit_owner
        fam_obj = self._owner_to_obj.get(owner) if owner else None
        if fam_obj is None:
            raise GeometryClipboardError(
                "the editable source model is unavailable")
        selected = self._resolved_geometry_polys()
        mapping = MappingIndex(fam_obj)
        clipboard = build_geometry_clipboard(
            fam_obj, owner, selected, mapping,
            self._unsafe_fx_geometry_polys(owner, selected),
            require_writable_chunks=False)
        return clipboard, f"{len(clipboard.polygons)} polygon(s)"

    def _start_geometry_placement(
            self, operation: str, clipboard, descriptor: str,
            *, position=None, store_copy: bool = False) -> bool:
        """Start the shared placement controller used by Move and Copy."""

        operation = str(operation).casefold()
        if operation not in ("copy", "move"):
            operation = "copy"
        if store_copy:
            self._geometry_clipboard = clipboard
        if position is None or not hasattr(position, "x"):
            position = self._current_viewport_position()
        # Placement is a translation operation in both modes.  This also makes
        # keyboard arrows and gizmo handles use the visible Move-step value.
        self._set_transform_mode("move")
        started = self.viewport.begin_paste_preview(
            clipboard, position, operation=operation)
        self._sync_edit_action_states()
        self.viewport.setFocus()
        if not started:
            self._notify(
                f"{operation.title()} {descriptor} could not start.", 9000)
            return False
        action = ("Moving" if operation == "move" else
                  "Placing" if getattr(clipboard, "materials", ()) else "Copied")
        self._notify(
            f"{action} {descriptor}. Move the transparent preview; "
            "LMB/Enter confirms, RMB/Esc cancels.", 12000)
        return True

    def _copy_geometry(self) -> None:
        if self.viewport.paste_preview_active:
            self.viewport.cancel_paste_preview()
        reason = self._copy_geometry_reason()
        if reason:
            self._notify(f"Copy refused: {reason}.", 7000)
            return
        try:
            clipboard, descriptor = self._build_geometry_placement_clipboard()
        except GeometryClipboardError as exc:
            self._notify(f"Copy refused: {exc}.", 9000)
            return
        self._start_geometry_placement(
            "copy", clipboard, descriptor, store_copy=True)

    def _geometry_context(self):
        owner = self.viewport.edit_owner
        fam_obj = self._owner_to_obj.get(owner) if owner else None
        return self.viewport.edit_session, owner, fam_obj

    def _resolved_geometry_polys(self) -> set[int]:
        """Return the one canonical geometry selection for edit actions.

        An explicit polygon pick is authoritative.  Some UA assets contain
        overlapping or duplicate POL2 faces which reuse the exact same POO2
        vertices; deriving polygons again from the vertex selection would make
        a normal click appear to select several areas.  Vertex-derived polygon
        selection remains available for genuine vertex/box gestures, because
        those gestures clear ``_selected_polys`` first.
        """

        session, owner, fam_obj = self._geometry_context()
        model = getattr(fam_obj, "skeleton", None)
        if session is None or owner is None or model is None \
                or session.model is not model \
                or getattr(fam_obj, "owner_path", None) != owner:
            return set()
        resolved = {
            poly_id for poly_id in self._selected_polys
            if 0 <= poly_id < len(model.polygons)
        }
        if resolved:
            return resolved
        selected_vertices = set(session.selection)
        if selected_vertices:
            resolved.update(
                poly_id
                for poly_id, polygon in enumerate(model.polygons)
                if polygon and set(polygon).issubset(selected_vertices)
            )
        return resolved

    def _on_edit_selection_details_changed(
            self, _vertices, source: str) -> None:
        if source == "vertex":
            # A vertex gesture replaces the older direct polygon-pick intent.
            # Complete polygons are then re-derived from the POO2 selection.
            self._selected_polys.clear()
            self._mirror_select_source_polys.clear()
            session = self.viewport.edit_session
            if session is not None and self._mirror_select_active():
                source_vertices = set(_vertices)
                session.set_selection(
                    self._mirrored_vertex_selection(source_vertices))
                self._set_mirror_transform_source(source_vertices)
        resolved = self._resolved_geometry_polys()
        if self._selected_poly not in resolved:
            self._selected_poly = min(resolved, default=None)
        self.viewport.set_selected_polygon(self._selected_poly)
        self.viewport.set_highlight_polys(resolved)
        if source == "vertex":
            active_elements = self._active_fx_elements()
            if len(active_elements) > 1:
                # More than one complete FX is selected: the list cannot name a
                # single one, so it stays on the neutral multi entry.
                self.fx_combo.blockSignals(True)
                self.fx_combo.setCurrentIndex(0)
                self.fx_combo.blockSignals(False)
            else:
                element = active_elements[0] if active_elements else next(
                    (candidate for candidate in self._fx_elements
                     if candidate.owner_path == self.viewport.edit_owner
                     and set(candidate.poly_ids).issubset(resolved)),
                    None)
                self.fx_combo.blockSignals(True)
                self.fx_combo.setCurrentIndex(
                    self._fx_combo_index(element.identity) if element else 0)
                self.fx_combo.blockSignals(False)
            self._select_emitter_from_vertex(_vertices)
        if self._mapping_index is not None:
            self._fill_polygon_inspector(self._selected_poly)
        self._update_material_buttons()
        self._sync_fx_combo_label()
        self._sync_edit_action_states()

    def _copy_geometry_reason(self) -> str:
        session, owner, fam_obj = self._geometry_context()
        if self.viewport.paste_preview_active:
            return "finish or cancel the active placement preview first"
        if session is None or owner is None:
            return "enable Edit Mode on one model"
        if fam_obj is None or fam_obj is not self._workbench_obj:
            return "the active owner is not the editable model"
        element = self._active_fx_selection()
        if element is not None:
            mixed_reason = self._mixed_fx_selection_reason(element)
            if mixed_reason:
                return mixed_reason
            if element.shared_state == "invalid":
                return (
                    f"{element.fx_name} is structurally invalid")
            try:
                build_fx_elements_clipboard(
                    fam_obj, self._active_fx_elements(),
                    self._family.animations if self._family else {})
            except GeometryClipboardError as exc:
                return str(exc)
            return ""
        if not self._resolved_geometry_polys():
            return "select one or more complete polygons first"
        return ""

    def _preview_geometry_reason(self) -> str:
        clipboard = self._geometry_clipboard
        session, owner, fam_obj = self._geometry_context()
        if clipboard is None:
            return "no copied geometry is available"
        if session is None or owner is None or fam_obj is None:
            return "activate the source model in Edit Mode"
        if owner != clipboard.owner:
            return "the clipboard belongs to a different owner"
        if id(session.model) != clipboard.model_identity:
            return "the clipboard belongs to a different in-memory model"
        if session.modal_active:
            return "finish the current modal transform first"
        return ""

    def can_preview_geometry(self) -> bool:
        return not self._preview_geometry_reason()

    def _commit_geometry_reason(self) -> str:
        reason = self._preview_geometry_reason()
        if reason:
            return reason
        clipboard = self._geometry_clipboard
        session, _owner, fam_obj = self._geometry_context()
        model = getattr(fam_obj, "skeleton", None)
        if model is None or session is None or clipboard is None:
            return "the editable model is no longer available"
        if model.poo2_payload_offset is None \
                or model.pol2_payload_offset is None:
            return "decoded data has no structural POO2/POL2 writer"
        writer_reason = self._geometry_writer_reason(
            self.viewport.edit_owner, fam_obj)
        if writer_reason:
            return writer_reason
        if isinstance(clipboard, FxElementClipboard):
            mapping = MappingIndex(fam_obj)
            if mapping.invalid:
                return "the model contains invalid ATTS polygon references"
            if mapping.duplicates:
                return "the model contains duplicate polygon mappings"
            try:
                if isinstance(clipboard, ImportedFxClipboard):
                    stage_fx_clipboard(self._family, fam_obj, clipboard)
                else:
                    validate_fx_element_clipboard(
                        fam_obj, clipboard,
                        self._family.animations if self._family else {})
            except (GeometryClipboardError, MappingEditError) as exc:
                return str(exc)
            return ""
        if len(model.points) + len(clipboard.points) > 0x10000:
            return "the paste would exceed the uint16 POO2 index limit"
        if len(model.polygons) + len(clipboard.polygons) > 0x8000:
            return "the paste would exceed the signed ATTS polyID limit"
        mapping = MappingIndex(fam_obj)
        if mapping.invalid:
            return "the model contains invalid ATTS polygon references"
        if mapping.duplicates:
            return "the model contains duplicate polygon mappings"
        blocks = fam_obj.base_object.ades
        for copied in clipboard.polygons:
            if copied.block_class_id == "area.class":
                template = copied.block_template
                if template is None \
                        or (template.class_id or "").lower() != "area.class" \
                        or template.ade_strc_chunk_offset < 0 \
                        or not template.source_objt_bytes:
                    return (
                        f"polygon #{copied.source_poly_id} area.class has no "
                        "typed FORM ADE/STRC writer")
                continue
            if not (0 <= copied.block_index < len(blocks)):
                return f"material block #{copied.block_index} no longer exists"
            block = blocks[copied.block_index]
            if (block.class_id or "").lower() != "amesh.class":
                return f"material block #{copied.block_index} is not amesh"
            if len(block.atts) != len(block.olpl):
                return (
                    f"material block #{copied.block_index} has ambiguous "
                    "ATTS/OLPL counts")
            if block.atts_chunk_offset < 0 or block.olpl_chunk_offset < 0:
                return (
                    f"material block #{copied.block_index} has no structural "
                    "ATTS/OLPL writer")
        return ""

    def can_commit_geometry(self) -> bool:
        return not self._commit_geometry_reason()

    def _geometry_writer_reason(self, owner: str | None, fam_obj) -> str:
        family = self._family
        model = getattr(fam_obj, "skeleton", None)
        tree = getattr(getattr(family, "base_asset", None), "tree", None)
        tree_data = getattr(tree, "data", None)
        standalone = (
            self._bundle_base_snapshots.get(owner) if owner is not None
            else None)
        source_data = standalone if standalone is not None else tree_data
        cache_key = (
            owner, id(model), id(getattr(model, "original_data", None)),
            id(source_data),
            len(getattr(model, "points", ())),
            len(getattr(model, "polygons", ())),
            tuple(
                (
                    block.class_id, block.ade_poly_id,
                    tuple(entry.poly_id for entry in block.atts),
                    len(block.olpl),
                )
                for block in getattr(
                    getattr(fam_obj, "base_object", None), "ades", ())),
        )
        cached = self._geometry_writer_capability_cache.get(cache_key)
        if cached is not None:
            return cached
        reason = ""
        try:
            if model is None or not model.original_data:
                raise MappingEditError(
                    "decoded SKLT source bytes are unavailable")
            parsed_sklt = parse_sklt_bytes(
                model.original_data, "<geometry-writer-preflight>")
            if parsed_sklt.poo2_payload_offset is None \
                    or parsed_sklt.pol2_payload_offset is None:
                raise MappingEditError(
                    "decoded SKLT bytes have no structural POO2/POL2 chunks")
            if standalone is None:
                if not isinstance(tree_data, bytes):
                    raise MappingEditError(
                        "decoded BASE source bytes are unavailable")
                standalone = export_base_object_bytes(
                    tree_data, fam_obj.base_object)
            self._bundle_topology_states(standalone, fam_obj)
        except (MappingEditError, SkltParseError, OSError) as exc:
            reason = str(exc)
        self._geometry_writer_capability_cache[cache_key] = reason
        return reason

    def can_save_as_geometry(self) -> bool:
        """Whether a complete BASE + SKLT asset family can be exported."""

        owner = self.viewport.edit_owner or self._selected_owner
        fam_obj = self._owner_to_obj.get(owner) if owner else None
        family = self._family
        basic = bool(
            owner is not None and fam_obj is not None
            and getattr(fam_obj, "skeleton", None) is not None
            and getattr(getattr(family, "base_asset", None), "tree", None)
            is not None
            and not self.viewport.paste_preview_active)
        return bool(
            basic and not self._geometry_writer_reason(owner, fam_obj))

    def _sklt_save_context(self, *, notify: bool = False):
        """Return the selected writable skeleton without requiring BASE data."""

        owner = self.viewport.edit_owner or self._selected_owner
        family = self._family
        fam_obj = self._owner_to_obj.get(owner) if owner else None
        model = getattr(fam_obj, "skeleton", None)
        if owner is None or family is None or fam_obj is None or model is None:
            if notify:
                QMessageBox.information(
                    self, "Export unavailable",
                    "Select a decoded SKLT model first.")
            return None
        if not getattr(model, "original_data", None):
            if notify:
                QMessageBox.information(
                    self, "Export unavailable",
                    "The selected model has no source SKLT bytes to rewrite.")
            return None
        return owner, family, fam_obj, model

    def can_export_sklt(self) -> bool:
        context = self._sklt_save_context()
        return bool(
            context is not None and not self.viewport.paste_preview_active)

    def _standalone_sklt_source(self, fam_obj) -> Path | None:
        """Loose source used only by a manual SKLT-only editing session."""

        family = self._family
        if family is None or getattr(family, "base_asset", None) is not None:
            return None
        ref = getattr(fam_obj, "skeleton_ref", None)
        path = getattr(ref, "path", None)
        if path is None:
            return None
        source = Path(path)
        return source if (
            source.suffix.casefold() in (".sklt", ".skl")
            and source.is_file()
        ) else None

    def _loose_base_targets(self, fam_obj) -> tuple[Path, Path] | None:
        """Skeleton and BASE files of a loose BASE opened from disk (not SET.BAS).

        Overwrite replaces exactly these two files (with .bak copies when the Backup
        option is enabled), so a model opened from the game folder can be saved
        without exporting a new package.
        """

        family = self._family
        if family is None or family.base_path is None or fam_obj is None:
            return None
        base = Path(family.base_path)
        if (base.suffix.casefold() not in (".base", ".bas") or not base.is_file()
                or _is_setbas_family(family)):
            return None
        ref = getattr(fam_obj, "skeleton_ref", None)
        skeleton = Path(ref.path) if getattr(ref, "path", None) else None
        if skeleton is None or not skeleton.is_file():
            return None
        return skeleton, base

    def can_overwrite_geometry(self) -> bool:
        archive = getattr(self, "_workspace_model_archive", None)
        path = getattr(self._family, "base_path", None)
        if archive is not None and path is not None and Path(path).is_relative_to(archive.name):
            return False
        owner = self.viewport.edit_owner or self._selected_owner
        fam_obj = self._owner_to_obj.get(owner) if owner else None
        if self.can_save_as_geometry() and owner in self._bundle_targets:
            return True
        if self.can_save_as_geometry() and self._loose_base_targets(fam_obj):
            return True
        return bool(
            self.can_export_sklt() and fam_obj is not None
            and self._standalone_sklt_source(fam_obj) is not None)

    def _is_embedded_geometry_source(self, fam_obj) -> bool:
        # A skeleton may legitimately have no loose path because it was
        # decoded from a standalone BASE/self-provider. That model is still
        # editable through the existing verified BASE + SKLT export path.
        # Read-only follows the BASE entry point, never a stale ResolvedFile.
        return bool(fam_obj is not None and
                    self._family_entry_is_setbas_archive())

    def _current_viewport_position(self):
        cursor = self.viewport.mapFromGlobal(QCursor.pos())
        return (cursor if self.viewport.rect().contains(cursor)
                else self.viewport.rect().center())

    def _paste_geometry(self, position=None) -> None:
        if not self._require_editing("Paste Geometry"):
            return
        if self.viewport.paste_preview_active:
            self._confirm_paste_geometry()
            return
        reason = self._preview_geometry_reason()
        if reason:
            self._notify(f"Paste refused: {reason}.", 8000)
            return
        if position is None or not hasattr(position, "x"):
            position = self._current_viewport_position()
        if self.viewport.begin_paste_preview(
                self._geometry_clipboard, position, operation="copy"):
            self.viewport.setFocus()
            label = (
                "Paste ANM Preview"
                if isinstance(self._geometry_clipboard, FxElementClipboard)
                else "Copy Preview")
            self._notify(
                f"{label}: move the transparent copy; Paste/LMB/Enter "
                "confirms; RMB/Esc cancels.", 12000)

    def _remap_uv_tracking(self, owner, before, polygon_remap=None):
        mapping = MappingIndex(self._owner_to_obj[owner])
        self._uv_original = {key: value for key, value in self._uv_original.items() if key[0] != owner}
        for key, original in before.get("uv_original", {}).items():
            block = before["blocks"][key[1]]
            poly = block.atts[key[2]].poly_id
            if polygon_remap is not None:
                poly = polygon_remap.get(poly)
            refs = mapping.refs.get(poly, [])
            if len(refs) == 1:
                ref = refs[0]
                # A new animated material takes its UVs from VANM, so an old
                # fixed OLPL edit no longer belongs to the current mapping.
                if ref.atts_index >= len(ref.block.olpl):
                    continue
                self._uv_original[(owner, ref.block_index, ref.atts_index)] = copy.deepcopy(original)

    def _capture_topology_state(self, owner: str, animation_name: str | None = None) -> dict | None:
        fam_obj = self._owner_to_obj.get(owner)
        model = getattr(fam_obj, "skeleton", None)
        if model is None:
            return None
        session = self.viewport.edit_session
        selected_vertices = (
            tuple(sorted(session.selection))
            if session is not None and self.viewport.edit_owner == owner
            else ())
        animation_names = set(self._topology_original.get(owner, {}).get("animations", {}))
        if animation_name is not None:
            animation_names.add(animation_name)
        return {
            "animations": {
                name: copy.deepcopy(animation)
                for name, animation in getattr(self._family, "animations", {}).items()
                if name in animation_names
            },
            "vanm_uv_original": {
                key: copy.deepcopy(uvs) for key, uvs in self._vanm_uv_original.items()
                if key[0] in animation_names
            },
            "uv_original": {key: copy.deepcopy(value) for key, value in self._uv_original.items() if key[0] == owner},
            # Pending texture previews are keyed by block index: they travel with the blocks.
            "texture_original": {key: value for key, value in self._texture_original.items() if key[0] == owner},
            "fx_aliases": {key: value for key, value in self._fx_aliases.items() if key[0] == owner},
            "points": [tuple(point) for point in model.points],
            "polygons": [list(polygon) for polygon in model.polygons],
            "parsed_polygon_count": model.parsed_polygon_count,
            "blocks": copy.deepcopy(fam_obj.base_object.ades),
            "selected_polys": set(self._selected_polys),
            "selected_poly": self._selected_poly,
            "selected_vertices": selected_vertices,
            "edit_active": session is not None,
        }

    def _refresh_object_material_faces(self, fam_obj) -> None:
        model = getattr(fam_obj, "skeleton", None)
        if model is None:
            return
        blocks = fam_obj.base_object.ades
        if self._family is not None and (
                len(fam_obj.materials) != len(blocks)
                or any(
                    group.block is not block
                    or (group.texture_name, group.kind) != (
                        (block.texture.name, block.texture.kind)
                        if block.texture is not None else ("", ""))
                    for group, block in zip(fam_obj.materials, blocks))):
            rebuild_materials(fam_obj, self._family)
        for group in fam_obj.materials:
            block = group.block
            if block is None:
                continue
            group.faces[:] = [
                (
                    entry.poly_id,
                    list(block.olpl[index])
                    if index < len(block.olpl) else [],
                    entry.shade_val,
                )
                for index, entry in enumerate(block.atts)
                if 0 <= entry.poly_id < len(model.polygons)
            ]

    @staticmethod
    def _topology_content(state: dict | None):
        if state is None:
            return None
        return (
            state["points"],
            state["polygons"],
            state["blocks"],
        )

    def _restore_topology_state(self, owner: str, state: dict) -> bool:
        fam_obj = self._owner_to_obj.get(owner)
        model = getattr(fam_obj, "skeleton", None)
        blocks = getattr(getattr(fam_obj, "base_object", None), "ades", [])
        if model is None:
            return False
        if self.viewport.paste_preview_active:
            self.viewport.cancel_paste_preview()
        keep_global_edit = self.edit_toggle_action.isChecked()
        if self.viewport.is_edit_mode:
            self.viewport.blockSignals(True)
            self.viewport.exit_edit_mode()
            self.viewport.blockSignals(False)
        model.points[:] = [tuple(point) for point in state["points"]]
        model.polygons[:] = [list(polygon) for polygon in state["polygons"]]
        model.parsed_polygon_count = state["parsed_polygon_count"]
        if self._family is not None:
            animations = state.get("animations", {})
            self._family.animations.update(copy.deepcopy(animations))
            for key in list(self._vanm_uv_original):
                if key[0] in animations:
                    del self._vanm_uv_original[key]
            self._vanm_uv_original.update(copy.deepcopy(state.get("vanm_uv_original", {})))
        self._fx_aliases = {key: value for key, value in self._fx_aliases.items() if key[0] != owner}
        self._fx_aliases.update(state.get("fx_aliases", {}))
        self._uv_original = {key: value for key, value in self._uv_original.items() if key[0] != owner}
        self._uv_original.update(copy.deepcopy(state.get("uv_original", {})))
        self._texture_original = {key: value for key, value in self._texture_original.items() if key[0] != owner}
        self._texture_original.update(state.get("texture_original", {}))
        saved_blocks = copy.deepcopy(state["blocks"])
        if len(blocks) == len(saved_blocks) and all(
                (current.class_id or "").lower()
                == (saved.class_id or "").lower()
                for current, saved in zip(blocks, saved_blocks)):
            for current, saved in zip(blocks, saved_blocks):
                current.__dict__.clear()
                current.__dict__.update(copy.deepcopy(saved.__dict__))
        else:
            blocks[:] = saved_blocks
        self._refresh_object_material_faces(fam_obj)
        self._selected_owner = owner
        self._selected_polys = set(state["selected_polys"])
        self._selected_poly = state["selected_poly"]
        self.viewport.refresh_family_materials()
        self._rebuild_workbench(self._family, owner)
        self._refresh_fx_elements()
        self.viewport.set_selected_owner(owner)
        self.viewport.set_selected_polygon(self._selected_poly)
        self.viewport.set_highlight_polys(self._selected_polys)
        self._sync_poly_id_control()
        if keep_global_edit and not self.edit_toggle_action.isChecked():
            self.edit_toggle_action.blockSignals(True)
            self.edit_toggle_action.setChecked(True)
            self.edit_toggle_action.blockSignals(False)
        if state["edit_active"] and keep_global_edit:
            selected_vertices = state["selected_vertices"]
            if selected_vertices:
                self.viewport.enter_edit_mode_with_vertices(
                    owner, selected_vertices, pick_polygons=True)
            else:
                self.viewport.enter_edit_mode(owner)
                self.viewport.configure_edit_interaction(
                    selected_only=False, pick_polygons=True)
            session = self.viewport.edit_session
            if session is not None:
                session._undo.clear()
                session._redo.clear()
        return True

    @staticmethod
    def _clipboard_source_polygon_ids(clipboard) -> set[int]:
        source = getattr(clipboard, "source_poly_ids", None)
        if source is not None:
            return {int(poly_id) for poly_id in source}
        return {
            int(copied.source_poly_id)
            for copied in getattr(clipboard, "polygons", ())}

    @staticmethod
    def _clipboard_source_vertex_ids(clipboard) -> tuple[int, ...]:
        return tuple(sorted(
            int(original)
            for original, _local in getattr(
                clipboard, "original_to_local", ())))

















































