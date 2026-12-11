"""AssemblyWindow mixin: Polygon Mapping Workbench."""

from __future__ import annotations

import copy

from PySide6.QtCore import Qt
from PySide6.QtGui import (
    QColor,
    QImage,
    QPainter,
    QPen,
    QPixmap,
)
from PySide6.QtWidgets import (
    QListWidgetItem,
    QMessageBox,
)

from studio.assets.catalog import classify_texture_assignment
from studio.assets.shade import SHADE_MAX, apply_polygon_shade, shadable_entries
from studio.assets.family import (
    AssetFamily,
)
from studio.assets.mapping import (
    build_material_block_clipboard,
    delete_material_block,
    MappingEditError,
    MappingIndex,
    paste_material_block,
)
from studio.ui.widgets import (
    draw_uv_polygon as _draw_uv_polygon,
)
from studio.ui.uv_editor import UVLoop
from studio.rendering.asset_viewport_common import _image_from_effect_png
from studio.rendering.geometry import (
    FxElement,
    textured_back_face,
)


class _PolygonMappingMixin:
    """Part of AssemblyWindow; `self` is always the AssemblyWindow."""

    # -- Polygon Mapping Workbench -------------------------------------------------

    def _set_mapping_diagnostics(self, enabled: bool) -> None:
        self.viewport.set_mapping_diagnostics(enabled)
        self._update_mapping_diagnostics_summary()
        if enabled and self._mapping_index is not None:
            unmapped = self._mapping_index.unmapped
            duplicates = self._mapping_index.duplicates
            self.statusBar().showMessage(
                f"Mapping diagnostics: {len(unmapped)} unmapped "
                f"{unmapped if unmapped else ''}, "
                f"{len(duplicates)} duplicate-mapped, "
                f"{len(self._mapping_index.invalid)} invalid"
            )

    def _update_mapping_diagnostics_summary(self) -> None:
        """Refresh the Materials mapping summary from the shared index only."""

        label = getattr(self, "mapping_diagnostics_label", None)
        if label is None:
            return
        index = self._mapping_index
        if index is None:
            label.setText("No editable skeleton selected.")
            return
        label.setText(
            f"Unmapped: {len(index.unmapped)}   |   "
            f"Duplicate: {len(index.duplicates)}   |   "
            f"Invalid: {len(index.invalid)}"
        )

    def _sync_poly_id_control(self) -> None:
        """Keep the compact poly selector aligned with the active owner."""

        spin = getattr(self, "poly_id_spin", None)
        if spin is None:
            return
        count = (self._mapping_index.poly_count
                 if self._mapping_index is not None else 0)
        enabled = count > 0
        spin.blockSignals(True)
        spin.setRange(0, max(0, count - 1))
        if self._selected_poly is not None and \
                0 <= self._selected_poly < count:
            spin.setValue(self._selected_poly)
        elif enabled:
            spin.setValue(0)
        spin.blockSignals(False)
        spin.setEnabled(enabled)

    def _on_poly_id_changed(self, poly_id: int) -> None:
        if self._mapping_index is None \
                or not (0 <= poly_id < self._mapping_index.poly_count):
            return
        self._on_polygon_picked(poly_id, False)

    def _rebuild_workbench(self, family: AssetFamily,
                           owner: str | None = None) -> None:
        self._workbench_obj = None
        if owner is not None:
            candidate = self._owner_to_obj.get(owner)
            if candidate is not None and candidate.skeleton is not None:
                self._workbench_obj = candidate
        if self._workbench_obj is None:
            self._workbench_obj = next(
                (o for o in family.all_objects() if o.skeleton is not None),
                None,
            )
        self._mapping_index = (MappingIndex(self._workbench_obj)
                               if self._workbench_obj else None)
        self._update_mapping_diagnostics_summary()
        self._fill_blocks_list(family)
        if self._selected_poly is not None and self._mapping_index is not None \
                and self._selected_poly < self._mapping_index.poly_count:
            self.viewport.set_selected_polygon(self._selected_poly)
            self._fill_polygon_inspector(self._selected_poly)
        else:
            self._selected_poly = None
            self._fill_polygon_inspector(None)
        self._sync_poly_id_control()
        self._update_material_buttons()

    def _fill_blocks_list(self, family: AssetFamily) -> None:
        self.blocks_list.clear()
        if self._workbench_obj is None:
            return
        for index, block in enumerate(self._workbench_obj.base_object.ades):
            tex = block.texture.name if block.texture else block.class_id
            ids = [e.poly_id for e in block.atts]
            rng = f"{min(ids)}..{max(ids)}" if ids else "none"
            ref = (family.texture_refs.get(tex)
                   or family.animation_refs.get(tex))
            source = ref.source if ref and ref.source else "?"
            item = QListWidgetItem(
                f"#{index}  {tex}  —  {len(ids)} polygons")
            item.setData(Qt.ItemDataRole.UserRole, index)
            item.setToolTip(
                f"Source: {source}\npolyID range: {rng}\n"
                f"{block.describe_polflags()}")
            self.blocks_list.addItem(item)

    def _on_block_selected(self, row: int) -> None:
        if row < 0 or self._workbench_obj is None:
            self.viewport.set_highlight_polys(set())
            self._update_material_buttons()
            return
        item = self.blocks_list.item(row)
        index = item.data(Qt.ItemDataRole.UserRole)
        block = self._workbench_obj.base_object.ades[index]
        ids = {e.poly_id for e in block.atts}
        self.viewport.set_highlight_polys(ids)
        tex = block.texture.name if block.texture else block.class_id
        self.statusBar().showMessage(
            f"Block #{index} {tex}: {len(ids)} polygon(s) highlighted"
        )
        self._draw_block_uv_islands(index)
        self._update_material_buttons()

    def _current_material_block_index(self) -> int | None:
        item = self.blocks_list.currentItem()
        if item is None:
            return None
        value = item.data(Qt.ItemDataRole.UserRole)
        return int(value) if value is not None else None

    @staticmethod
    def _capture_family_resource_state(family: AssetFamily) -> dict:
        return {
            "textures": dict(family.textures),
            "texture_refs": dict(family.texture_refs),
            "animations": dict(family.animations),
            "animation_refs": dict(family.animation_refs),
        }

    @staticmethod
    def _restore_family_resource_state(
            family: AssetFamily, state: dict) -> None:
        for name in (
                "textures", "texture_refs", "animations", "animation_refs"):
            mapping = getattr(family, name)
            mapping.clear()
            mapping.update(state[name])

    def _material_structure_reason(self) -> str:
        if not self._editing_allowed():
            return "Edit Mode is required"
        if self.viewport.paste_preview_active:
            return "finish or cancel the geometry Paste Preview first"
        owner = self._selected_owner
        if self._workbench_obj is None or self._family is None \
                or owner != self._workbench_obj.owner_path:
            return "select an editable model owner first"
        return ""

    @staticmethod
    def _topology_without_texture_previews(state: dict) -> dict:
        """Copy of a topology state with pending texture previews put back to their original names."""

        baseline = copy.deepcopy(state)
        for (_owner, block_index, slot), original in baseline.get("texture_original", {}).items():
            texture = getattr(baseline["blocks"][block_index], slot, None)
            if texture is not None:
                texture.name = original
        baseline["texture_original"] = {}
        return baseline

    def _apply_material_structure(self, label: str, operation):
        reason = self._material_structure_reason()
        if reason:
            raise MappingEditError(reason)
        owner = self._selected_owner
        family = self._family
        fam_obj = self._workbench_obj
        before = self._capture_topology_state(owner)
        if before is None:
            raise MappingEditError("the topology snapshot could not be created")
        resources_before = self._capture_family_resource_state(family)
        had_topology_original = owner in self._topology_original
        previous_geom_original = self._geom_original.get(owner)
        previous_dirty = self._geom_dirty.get(owner)
        previous_undo = list(self._edit_undo_stack)
        previous_redo = list(self._edit_redo_stack)
        try:
            if owner not in self._topology_original:
                self._topology_original[owner] = self._topology_without_texture_previews(before)
            self._remember_geometry_original(owner)
            result = operation()
            # Pending texture previews become part of this edit: Undo restores them with the
            # blocks, Reset Model restores the original names from the baseline.
            self._texture_original = {
                key: value for key, value in self._texture_original.items() if key[0] != owner}
            self._remap_uv_tracking(owner, before)
            self._refresh_object_material_faces(fam_obj)
            self._selected_owner = owner
            self.viewport.refresh_family_materials()
            self._rebuild_workbench(family, owner)
            self._refresh_fx_elements()
            # New or removed animated materials (Genesis): Play must follow.
            self._sync_animation_controls()
            self.viewport.set_selected_owner(owner)
            self.viewport.set_selected_polygon(self._selected_poly)
            self.viewport.set_highlight_polys(self._selected_polys)
            self._on_geometry_edited(owner)
            after = self._capture_topology_state(owner)
            if after is None:
                raise MappingEditError(
                    "the committed ADES topology could not be verified")
            resources_after = self._capture_family_resource_state(family)
            self._record_edit_command({
                "kind": "material_topology",
                "owner": owner,
                "before": before,
                "after": after,
                "resource_before": resources_before,
                "resource_after": resources_after,
                "label": label,
            })
            block_index = getattr(result, "block_index", None)
            if block_index is not None:
                for row in range(self.blocks_list.count()):
                    item = self.blocks_list.item(row)
                    if item.data(Qt.ItemDataRole.UserRole) == block_index:
                        self.blocks_list.setCurrentRow(row)
                        break
            self._fill_polygon_inspector(self._selected_poly)
            self._sync_geometry_save_controls()
            self._sync_editor_context()
            return result
        except Exception as exc:
            self._restore_family_resource_state(family, resources_before)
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
            self._edit_undo_stack[:] = previous_undo
            self._edit_redo_stack[:] = previous_redo
            if isinstance(exc, MappingEditError):
                raise
            raise MappingEditError(
                f"{label} failed and was rolled back: {exc}") from exc

    def _copy_material_block(self) -> None:
        block_index = self._current_material_block_index()
        if self._family is None or self._workbench_obj is None \
                or block_index is None:
            self._notify("Copy Material: select a material block first.", 5000)
            return
        try:
            self._material_clipboard = build_material_block_clipboard(
                self._family, self._workbench_obj, block_index)
        except MappingEditError as exc:
            QMessageBox.warning(self, "Cannot copy material", str(exc))
            return
        block = self._workbench_obj.base_object.ades[block_index]
        texture = block.texture.name if block.texture else block.class_id
        self._notify(
            f"Copied material #{block_index} {texture} with "
            f"{len(self._material_clipboard.resources)} dependency snapshot(s).",
            7000)
        self._update_material_buttons()

    def _paste_material_block(self) -> None:
        if not self._require_editing("Paste Material"):
            return
        clipboard = self._material_clipboard
        if clipboard is None or self._family is None \
                or self._workbench_obj is None:
            self._notify("Paste Material: the material clipboard is empty.", 5000)
            return
        target_poly_id = None
        if clipboard.class_id == "area.class":
            selected = set(self._selected_polys)
            if not selected and self._selected_poly is not None:
                selected = {self._selected_poly}
            if len(selected) != 1:
                self._notify(
                    "AREA paste refused: select exactly one unmapped target "
                    "polygon.", 7000)
                return
            target_poly_id = next(iter(selected))
        try:
            result = self._apply_material_structure(
                "paste material block",
                lambda: paste_material_block(
                    self._family, self._workbench_obj, clipboard,
                    target_poly_id=target_poly_id))
        except MappingEditError as exc:
            QMessageBox.warning(self, "Cannot paste material", str(exc))
            return
        assigned = (
            f" and mapped it to polygon #{result.assigned_poly_id}"
            if result.assigned_poly_id is not None else
            "; AMESH polygon mappings remain intentionally empty")
        imported = (
            f" Imported {len(result.imported_resources)} missing "
            "dependency snapshot(s)."
            if result.imported_resources else "")
        self._notify(
            f"Pasted material block #{result.block_index}{assigned}."
            f"{imported} Undo is available.", 9000)

    def _add_material_slot(self) -> None:
        if not self._require_editing("Add Compatible Material Slot"):
            return
        block_index = self._current_material_block_index()
        if self._family is None or self._workbench_obj is None \
                or block_index is None:
            self._notify("Add Slot: select an AMESH template first.", 5000)
            return
        try:
            clipboard = build_material_block_clipboard(
                self._family, self._workbench_obj, block_index)
            if clipboard.class_id != "amesh.class":
                raise MappingEditError(
                    "AREA is a one-polygon typed block; use Copy/Paste AREA "
                    "with an explicit unmapped target polygon")
            result = self._apply_material_structure(
                "add compatible material slot",
                lambda: paste_material_block(
                    self._family, self._workbench_obj, clipboard))
        except MappingEditError as exc:
            QMessageBox.warning(self, "Cannot add material slot", str(exc))
            return
        self._notify(
            f"Added empty compatible AMESH slot #{result.block_index}. "
            "Undo is available.", 9000)

    def _delete_material_block(self) -> None:
        if not self._require_editing("Delete Material"):
            return
        block_index = self._current_material_block_index()
        if self._workbench_obj is None or block_index is None:
            self._notify("Delete Material: select a block first.", 5000)
            return
        block = self._workbench_obj.base_object.ades[block_index]
        mapped = len(block.atts)
        answer = QMessageBox.warning(
            self, "Delete material block?",
            f"Delete ADES block #{block_index} ({block.class_id or 'unknown'})?\n\n"
            f"{mapped} polygon mapping(s) will be removed; POL2 geometry is "
            "kept and those polygons become unmapped. SET.BAS and source "
            "files are not modified until an explicit export.",
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
            QMessageBox.StandardButton.No)
        if answer != QMessageBox.StandardButton.Yes:
            return
        try:
            self._apply_material_structure(
                "delete material block",
                lambda: delete_material_block(
                    self._workbench_obj, block_index))
        except MappingEditError as exc:
            QMessageBox.warning(self, "Cannot delete material", str(exc))
            return
        self._notify(
            f"Deleted material block #{block_index}; {mapped} polygon(s) "
            "are now unmapped. Undo is available.", 9000)

    def _shade_target_polygons(self) -> list[int] | None:
        """Selected polygons (including full-vertex selections), or None (= all) when nothing is selected."""

        selected = set(self._selected_polys)
        if not selected:
            session = getattr(self.viewport, "edit_session", None)
            model = getattr(self._workbench_obj, "skeleton", None)
            if session is not None and session.selection and model is not None:
                verts = session.selection
                selected = {
                    pid for pid, poly in enumerate(model.polygons)
                    if poly and all(v in verts for v in poly)
                }
        if not selected and self._selected_poly is not None:
            selected = {self._selected_poly}
        return sorted(selected) if selected else None

    def _run_polygon_shade(self, label: str, **options) -> None:
        if not self._require_editing(label):
            return
        if self._workbench_obj is None or self._workbench_obj.skeleton is None:
            self._notify(f"{label}: no editable model is loaded.", 5000)
            return
        targets = self._shade_target_polygons()
        if targets is None and options.get("value") is not None:
            self._notify(f"{label}: select the polygons to shade first.", 5000)
            return
        try:
            result = self._apply_material_structure(
                label.lower(),
                lambda: apply_polygon_shade(
                    self._workbench_obj, targets, **options))
        except (MappingEditError, ValueError) as exc:
            QMessageBox.warning(self, f"Cannot {label.lower()}", str(exc))
            return
        if not result["shaded"]:
            self._notify(
                f"{label}: no plain textured polygon in the selection "
                "(flames, smoke and animated polygons keep their own shade).",
                7000)
            return
        low, high = result["range"]
        self._notify(
            f"{label}: {result['shaded']} polygon(s) shaded "
            f"({low}..{high}), {result['skipped']} skipped. Undo is available.",
            8000)

    def _auto_shade_polygons(self) -> None:
        self._run_polygon_shade("Auto Shade")

    # -- Shade group: Auto Shade toggle, live slider, numeric readout ---------

    def _style_shade_auto_button(self) -> None:
        """Glowing border while Auto Shade is on, like "Show current wireframe"."""

        from PySide6.QtGui import QColor, QPalette
        from PySide6.QtWidgets import QApplication
        from entity_designer.wireframe_panel import CURRENT_BUTTON_ACCENTS

        app = QApplication.instance()
        if app is None:
            return
        theme = str(app.property("studioThemeMode") or "dark")
        border, glow = CURRENT_BUTTON_ACCENTS.get(
            theme, CURRENT_BUTTON_ACCENTS["dark"])
        background = app.palette().color(QPalette.ColorRole.Highlight).name()
        self.shade_auto_button.setStyleSheet(
            "QPushButton:checked {"
            f" background-color: {background}; color: #ffffff;"
            f" border: 2px solid {border}; padding: 2px 6px;"
            "}")
        self._shade_glow_color = QColor(glow)
        self._update_shade_glow()

    def _update_shade_glow(self) -> None:
        from PySide6.QtGui import QColor

        active = self.shade_auto_button.isChecked()
        self._shade_glow.setBlurRadius(18 if active else 0)
        glow = QColor(getattr(self, "_shade_glow_color", QColor(94, 203, 255, 190)))
        glow.setAlpha(glow.alpha() if active else 0)
        self._shade_glow.setColor(glow)

    def _on_shade_auto_toggled(self, on: bool) -> None:
        self._update_shade_glow()
        self._update_material_buttons()
        if on:
            self._auto_shade_polygons()

    def _shade_current_values(self) -> dict[int, int]:
        if self._workbench_obj is None or self._workbench_obj.skeleton is None:
            return {}
        return {pid: entry.shade_val for pid, entry in shadable_entries(
            self._workbench_obj, self._shade_target_polygons())}

    @staticmethod
    def _format_shade_range(values: list[int], *, auto: bool = False) -> str:
        prefix = "Auto | " if auto else ""
        if not values:
            return "Auto" if auto else "Range: -"
        low, high = min(values), max(values)
        avg = int(round(sum(values) / len(values)))
        if low == high:
            return f"{prefix}Shade: {low}"
        return f"{prefix}Range: {low}-{high} | Avg: {avg}"

    def _set_shade_spin(self, value: int, *, auto: bool = False) -> None:
        self.shade_spin.blockSignals(True)
        if auto:
            self.shade_spin.setMinimum(-1)
            self.shade_spin.setValue(-1)
        else:
            self.shade_spin.setMinimum(0)
            self.shade_spin.setValue(min(max(value, 0), SHADE_MAX))
        self.shade_spin.blockSignals(False)

    def _refresh_shade_readout(self) -> None:
        """Slider, spinbox and range show the real UA shade (0..250), or 'Auto' while Auto Shade is on."""

        values = list(self._shade_current_values().values())
        avg = int(round(sum(values) / len(values))) if values else 0
        auto_on = self.shade_auto_button.isChecked()
        self.shade_slider.blockSignals(True)
        self.shade_slider.setValue(avg)
        self.shade_slider.blockSignals(False)
        self._shade_slider_last = avg
        self._set_shade_spin(avg, auto=auto_on)
        self.shade_range_label.setText(
            self._format_shade_range(values, auto=auto_on))

    def _reset_shade_auto(self) -> None:
        """A new selection starts in manual mode: Auto Shade is only a one-shot helper."""

        if self.shade_auto_button.isChecked():
            self.shade_auto_button.blockSignals(True)
            self.shade_auto_button.setChecked(False)
            self.shade_auto_button.blockSignals(False)
            self._update_shade_glow()
        self._update_material_buttons()

    def _on_shade_spin_changed(self, value: int) -> None:
        if value < 0:
            return
        self.shade_slider.setValue(value)     # the slider handler applies it

    def _shade_apply_live(self, delta: int) -> None:
        """Preview baseline + delta on the model without recording undo yet."""

        entries = dict(shadable_entries(
            self._workbench_obj, self._shade_baseline))
        shades: dict[int, int] = {}
        for pid, base in self._shade_baseline.items():
            val = min(max(base + delta, 0), SHADE_MAX)
            entries[pid].shade_val = val
            shades[pid] = val
        owner = getattr(self._workbench_obj, "owner_path", None) or self._selected_owner
        self.viewport.update_face_shades(owner, shades)
        self.shade_range_label.setText(
            self._format_shade_range(list(shades.values()), auto=False))

    def _on_shade_slider_pressed(self) -> None:
        if not self._require_editing("Shade"):
            return
        self._shade_baseline = self._shade_current_values()
        self._shade_origin = self.shade_slider.value()

    def _on_shade_slider_moved(self, value: int) -> None:
        self._set_shade_spin(value, auto=False)
        if not self._shade_baseline_active():
            # Keyboard, spinbox or mouse wheel: one step, committed at once.
            delta = value - self._shade_slider_last
            self._shade_slider_last = value
            if delta:
                self._run_polygon_shade(
                    "Darken" if delta > 0 else "Lighten", delta=delta)
            return
        self._shade_slider_last = value
        self._shade_apply_live(value - self._shade_origin)

    def _shade_baseline_active(self) -> bool:
        return self.shade_slider.isSliderDown()

    def _on_shade_slider_released(self) -> None:
        """Record the drag as one undo step, then leave the slider where it is."""

        delta = self.shade_slider.value() - self._shade_origin
        baseline = self._shade_baseline
        self._shade_baseline = {}
        if not baseline:
            return
        entries = dict(shadable_entries(self._workbench_obj, baseline))
        for pid, base in baseline.items():
            entries[pid].shade_val = base          # undo the preview, then commit properly
        if delta:
            self._run_polygon_shade(
                "Darken" if delta > 0 else "Lighten", delta=delta)

    def _on_polygon_structure_picked(
            self, owner: str, poly_id: int, block_index: int) -> None:
        self._picked_structure = (owner, poly_id, block_index)

    def _smart_polygon_selection(self, poly_id: int) -> set[int]:
        mapping = self._mapping_index
        if mapping is None or self._workbench_obj is None:
            return {poly_id}
        candidates = {
            index for index, refs in mapping.refs.items()
            if 0 <= index < mapping.poly_count and len(refs) == 1
            and refs[0].block.texture is not None
            and refs[0].block.texture.kind in ("ilbm", "bmpanim")
        }
        if poly_id not in candidates:
            return {poly_id}
        back = textured_back_face(self._workbench_obj.skeleton, poly_id, candidates)
        return {poly_id} if back is None else {poly_id, back}

    def _on_polygon_picked(self, poly_id: int,
                           additive: bool = False) -> None:
        self._clear_emitter_selection()
        mirror_active = self._mirror_select_active()
        # A box/drag selection only exists as vertices (the vertex gesture
        # clears _selected_polys).  Ctrl+click must extend it, so promote the
        # complete polygons it covers to the polygon selection first.
        stray_vertices: set[int] = set()
        if additive and not mirror_active and not self._selected_polys:
            session = self.viewport.edit_session
            if session is not None:
                stray_vertices = set(session.selection)
            self._selected_polys = set(self._resolved_geometry_polys())
        was_selected = poly_id in self._selected_polys
        # Both faces of a textured segment (front and back) are added
        # together.  Ctrl+click on an already selected face removes only that
        # face, so one side of the pair can still be edited on its own.
        group = self._smart_polygon_selection(poly_id)
        if additive and was_selected:
            self._selected_polys.discard(poly_id)
            self._mirror_select_source_polys.discard(poly_id)
        elif mirror_active:
            if additive:
                self._mirror_select_source_polys |= group
            else:
                self._mirror_select_source_polys = self._smart_polygon_selection(poly_id)
            self._mirror_select_source_polys = \
                self._complete_fx_polygon_selection(
                    self._mirror_select_source_polys)
            self._selected_polys = self._mirrored_polygon_selection(
                self._mirror_select_source_polys)
            if self._editing_allowed():
                mirrored_polys = set(self._selected_polys)
                self._detach_mirrored_shared_fx(self._selected_polys)
                self._mirror_select_source_polys = \
                    self._complete_fx_polygon_selection(
                        self._mirror_select_source_polys)
                self._selected_polys = self._complete_fx_polygon_selection(
                    mirrored_polys)
        else:
            self._mirror_select_source_polys.clear()
            if additive:
                self._selected_polys |= group
            else:
                self._selected_polys = set(group)
        self._selected_poly = (
            poly_id if poly_id in self._selected_polys else
            (min(self._selected_polys, default=None)))
        self.viewport.set_selected_polygon(self._selected_poly)
        self.viewport.set_highlight_polys(self._selected_polys)
        self._sync_poly_id_control()
        if self._mapping_index is not None:
            status = (self._mapping_index.status(self._selected_poly)
                      if self._selected_poly is not None else "none")
            self.statusBar().showMessage(
                f"Selected {len(self._selected_polys)} polygon(s); "
                f"current #{self._selected_poly}: {status}"
            )
        picked = self._picked_structure
        self._picked_structure = None
        block_index = (
            picked[2] if picked is not None
            and picked[0] == self._selected_owner
            and picked[1] == poly_id and picked[2] >= 0 else None)
        element = self._fx_element_for_polygon(poly_id, block_index)
        if poly_id not in self._selected_polys:
            element = self._fx_element_for_polygon(self._selected_poly)
        self.fx_combo.blockSignals(True)
        self.fx_combo.setCurrentIndex(
            self._fx_combo_index(element.identity) if element else 0)
        self.fx_combo.blockSignals(False)
        if self._mapping_index is not None:
            self._fill_polygon_inspector(self._selected_poly)
        self._reset_shade_auto()
        if element is not None and not additive and not mirror_active:
            if self._editing_allowed() \
                    and element.shared_state == "shared":
                element = self._detach_fx_for_editing(element) or element
        self._sync_edit_action_states()
        if self._active_editor_panel() is not self._model_editor_panel \
                or not self.edit_toggle_action.isChecked() \
                or not self.viewport.is_edit_mode:
            return
        target = self._selected_polygon_vertices()
        if target is not None:
            owner, vertices = target
            if stray_vertices:
                vertices = sorted(set(vertices) | stray_vertices)
            self.viewport.enter_edit_mode_with_vertices(
                owner, vertices, pick_polygons=True, include_protected=True)
            if mirror_active:
                self._set_mirror_transform_source(
                    self._polygon_vertices(
                        self.viewport.edit_session.model,
                        self._mirror_select_source_polys))
            self.viewport.configure_edit_interaction(
                selected_only=False, pick_polygons=True)
        elif mirror_active and self.viewport.edit_session is not None:
            self.viewport.edit_session.select_none()
        elif not self._selected_polys and self.viewport.edit_session is not None:
            self.viewport.edit_session.select_none()
        self._sync_edit_action_states()

    def _fx_element_for_polygon(
            self, poly_id: int | None,
            block_index: int | None = None) -> FxElement | None:
        if poly_id is None:
            return None
        def matches(element: FxElement) -> bool:
            return any(
                candidate_poly == poly_id
                and (block_index is None or candidate_block == block_index)
                for candidate_poly, candidate_block in zip(
                    element.poly_ids, element.block_indices))

        selected = self._selected_fx_element()
        if selected is not None and matches(selected):
            return selected
        return next((element for element in self._fx_elements
                     if element.owner_path == self._selected_owner
                     and matches(element)), None)

    def _fx_face_records(self, element: FxElement):
        obj = self._owner_to_obj.get(element.owner_path)
        if obj is None:
            return []
        records = []
        for index, poly_id in enumerate(element.poly_ids):
            if index >= len(element.block_indices) \
                    or index >= len(element.atts_indices):
                continue
            block_index = element.block_indices[index]
            atts_index = element.atts_indices[index]
            if not (0 <= block_index < len(obj.base_object.ades)):
                continue
            block = obj.base_object.ades[block_index]
            material = (
                element.material_names[index]
                if index < len(element.material_names)
                else block.texture.name if block.texture else "-")
            records.append((poly_id, block_index, atts_index, block, material))
        return records

    def _update_fx_uv_editor(self, element: FxElement) -> None:
        self._uv_ctx = None
        self._uv_contexts = {}
        self._uv_phase_links = {}
        obj = self._owner_to_obj.get(element.owner_path)
        model = getattr(obj, "skeleton", None)
        loops, keys = [], set()
        image = None
        selected = self._resolved_geometry_polys() or {self._selected_poly}
        records = sorted((record for record in self._fx_face_records(element)
                          if record[0] in selected),
                         key=lambda record: record[0] != self._selected_poly)
        for poly_id, block_index, atts_index, block, material in records:
            if model is None or not 0 <= poly_id < len(model.polygons):
                continue
            vertex_count = len(model.polygons[poly_id])
            entry = (self._animation_for_name(material)
                     if block.texture and block.texture.kind == "bmpanim" else None)
            if entry is not None:
                extra_animations = []
                seen_names = {entry[0].casefold()}
                for other in self._active_fx_elements():
                    for o_poly_id, _o_blk_idx, _o_atts, o_block, o_mat in self._fx_face_records(other):
                        if not (o_block.texture and o_block.texture.kind == "bmpanim"):
                            continue
                        o_entry = self._animation_for_name(o_mat)
                        if o_entry is None or o_entry[0].casefold() in seen_names:
                            continue
                        seen_names.add(o_entry[0].casefold())
                        extra_animations.append((*o_entry, o_poly_id))
                        break
                self._show_uv_timeline(
                    *entry, obj, poly_id,
                    lambda: self.viewport.current_animation_index(
                        element.owner_path, block_index),
                    extra_animations=extra_animations)
                return
            key = (element.owner_path, block_index, atts_index)
            if key in keys or not 0 <= atts_index < len(block.olpl):
                continue
            keys.add(key)
            uvs = list(block.olpl[atts_index])
            editable = bool(self._editing_allowed() and element.editable
                            and len(uvs) == vertex_count
                            and (block.class_id or "").casefold() in ("amesh.class", "area.class"))
            if image is None:
                image = self._texture_qimage(
                    self._ensure_model_texture_loaded(material, show_error=False)
                    or material)
            loops.append(UVLoop(key, poly_id, uvs, editable))
            if editable:
                context = (obj, block, block_index, atts_index, poly_id)
                self._uv_contexts[key] = context
                if self._uv_ctx is None:
                    self._uv_ctx = context
        self.uv_editor.set_loops(
            image, loops,
            f"{len(loops)} UV phases shown together by default. Use the phase "
            "selector to isolate one phase; drag to move, wheel to zoom, "
            "middle drag to pan. Use the phase selector to inspect the mapped loops.")
        self._uv_timeline_token = None
        self._sync_uv_add_vertex_button()

    def _fill_fx_inspector(self, element: FxElement, poly_id: int) -> None:
        labels = [material for _poly, _block_index, _atts_index, _block, material
                  in self._fx_face_records(element)]
        label = ", ".join(dict.fromkeys(value for value in labels if value))
        self.model_texture_label.setText(
            "Current ANM Texture: " + (label or "-"))
        self.poly_uv_label.setText(
            f"{element.fx_name} · Polygon {poly_id} · {element.uv_source}")
        self.load_texture_button.setToolTip(
            "Replace the selected ANM segment texture or VANM binding without "
            "changing its geometry, winding or animation data.")
        self.load_texture_button.setEnabled(
            self._editing_allowed() and bool(classify_texture_assignment(
                self._mapping_index, self._resolved_geometry_polys() or {poly_id}
            ).groups))

    def _fill_polygon_inspector(self, poly_id: int | None) -> None:
        if poly_id is None and self._selected_emitter() is not None:
            return
        self._update_uv_editor(poly_id)
        self.poly_uv_label.clear()
        self.poly_uv_label.setText("Select a polygon in the viewport.")
        self.model_texture_label.setText("Current Texture: -")
        self.load_texture_button.setEnabled(False)
        if poly_id is None or self._workbench_obj is None \
                or self._workbench_obj.skeleton is None:
            return
        obj = self._workbench_obj
        skeleton = obj.skeleton
        if not (0 <= poly_id < len(skeleton.polygons)):
            return

        element = self._fx_element_for_polygon(poly_id)
        if element is not None:
            self._fill_fx_inspector(element, poly_id)
            return

        requested = self._resolved_geometry_polys() or {poly_id}
        texture_selection = classify_texture_assignment(
            self._mapping_index, requested)
        self.load_texture_button.setEnabled(
            self._editing_allowed() and bool(
                texture_selection.groups or texture_selection.skipped))
        self.load_texture_button.setToolTip(
            "Replace the compatible ILBM or VANM binding only on the selected "
            "segment(s). Clicking the button explains any selected segment "
            "that has no replaceable texture binding.")

        if self._mapping_index.status(poly_id) == "unmapped":
            return

        texture_names = []
        for ref in self._mapping_index.refs.get(poly_id, []):
            block = ref.block
            tex = block.texture.name if block.texture else "-"
            texture_names.append(tex)
            uvs = (block.olpl[ref.atts_index]
                   if ref.atts_index < len(block.olpl) else [])
            self._draw_uv_overlay(tex, uvs, poly_id)
        self.model_texture_label.setText(
            "Current Texture: " + ", ".join(dict.fromkeys(texture_names)))

    def _texture_drawn_additive(self, family, tex_name: str, bitmap: str) -> bool:
        """Whether a material of the open models draws this texture additively (flat tracy).

        The 3D view takes the OpenNeoUA effect PNG only for those materials and the original
        ILBM for the others, so the preview follows the same rule.
        """

        wanted = {str(tex_name).casefold(), str(bitmap).casefold()}
        for name, anm in family.animations.items():
            if any(str(b).casefold() in wanted for b in anm.bitmap_names):
                wanted.add(str(name).casefold())
        for fam_obj in self._owner_to_obj.values():
            for block in getattr(getattr(fam_obj, "base_object", None), "ades", ()):
                for item in (block, *getattr(block, "particle_stages", ())):
                    texture = getattr(item, "texture", None)
                    if texture is not None and getattr(item, "tracy_mode", "") == "flat"                             and str(texture.name).casefold() in wanted:
                        return True
        return False

    def _texture_qimage(self, tex_name: str) -> QImage | None:
        family = self._family
        if family is None:
            return None
        loaded = next(
            (name for name in family.textures
             if name.casefold() == str(tex_name).casefold()), None)
        img = family.textures.get(loaded) if loaded is not None else None
        if img is None:
            anm = family.animations.get(tex_name)
            if anm and anm.bitmap_names:
                loaded = anm.bitmap_names[0]
                img = family.textures.get(loaded)
        if img is None or not img.has_body:
            return None
        # The effect atlases (FX1-3) are drawn in the game from the OpenNeoUA HI/ALPHA PNGs, the
        # way the 3D view shows them; the original ILBM colours would not match what is seen.
        override = (family.effect_override_paths.get(str(loaded).lower())
                    if loaded is not None and self._texture_drawn_additive(
                        family, tex_name, loaded) else None)
        if override is not None:
            override_key = (id(family), "effect", str(override))
            cached = self._texture_qimage_cache.get(override_key)
            if cached is None:
                decoded = _image_from_effect_png(override)
                if decoded is not None:
                    cached = decoded
                    self._texture_qimage_cache[override_key] = cached
            if cached is not None:
                return QImage(cached)
        external_palette = (
            family.external_palette if not img.palette else None)
        cache_key = (
            id(family),
            id(img),
            id(external_palette),
            str(tex_name).casefold(),
        )
        cached = self._texture_qimage_cache.get(cache_key)
        if cached is not None:
            return QImage(cached)
        rgba = img.to_rgba_bytes(
            external_palette, "chroma"
        )
        cached = QImage(
            rgba, img.width, img.height, img.width * 4,
            QImage.Format.Format_RGBA8888).copy()
        self._texture_qimage_cache[cache_key] = cached
        return QImage(cached)

    def _draw_uv_overlay(self, tex_name: str, uvs: list, poly_id: int,
                         extra_groups: list | None = None) -> None:
        qimage = self._texture_qimage(tex_name)
        available = min(
            max(0, self.poly_uv_label.width() - 16),
            max(0, self.poly_uv_label.height() - 16),
        )
        size = max(280, min(520, available if available > 0 else 360))
        pix = QPixmap(size, size)
        pix.fill(QColor(40, 42, 48))
        painter = QPainter(pix)
        if qimage is not None:
            painter.drawImage(
                0, 0,
                qimage.scaled(size, size,
                              Qt.AspectRatioMode.IgnoreAspectRatio,
                              Qt.TransformationMode.FastTransformation),
            )
        for group in (extra_groups or []):
            painter.setPen(QPen(QColor(90, 230, 255, 170), 1.0))
            _draw_uv_polygon(painter, group, size)
        if uvs:
            painter.setPen(QPen(QColor(255, 255, 90), 1.6))
            _draw_uv_polygon(painter, uvs, size)
            painter.setPen(QColor(255, 255, 255))
            for vi, (u, v) in enumerate(uvs):
                painter.drawText(int(u / 256 * size) + 3,
                                 int(v / 256 * size) - 3, str(vi))
        painter.end()
        self.poly_uv_label.setPixmap(pix)

    def _draw_block_uv_islands(self, block_index: int) -> None:
        if self._workbench_obj is None:
            return
        block = self._workbench_obj.base_object.ades[block_index]
        tex = block.texture.name if block.texture else ""
        if not tex or not block.olpl:
            return
        self._draw_uv_overlay(tex, [], -1, extra_groups=block.olpl)
