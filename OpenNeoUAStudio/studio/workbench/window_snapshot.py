"""Animation playback, editor context sync, right-panel tabs and snapshot/figurine/contact-sheet export of the workbench window."""

from __future__ import annotations

from pathlib import Path
import re
from PySide6.QtCore import QSize, Qt
from PySide6.QtGui import QAction, QColor, QImage, QPixmap
from PySide6.QtWidgets import (
    QApplication,
    QColorDialog,
    QDialog,
    QDialogButtonBox,
    QFileDialog,
    QLabel,
    QMessageBox,
    QProgressDialog,
    QTabWidget,
    QVBoxLayout,
)
from studio.assets.visproto import normalize_base_name
from studio.rendering.asset_viewport import VIEW_PRESET_ANGLES
from studio.rendering.snapshot_export import (
    CONTACT_SHEET_BACKGROUND,
    CONTACT_SHEET_VIEWS,
    AnimationExportCancelled,
    animation_frame_count,
    compose_contact_sheet,
    export_animation_atomic,
    is_animated_format,
    output_extension,
    write_static_image_atomic,
)


class _SnapshotMixin:
    def _entity_sound_controller(self):
        controller = getattr(self, "_entity_sound", None)
        if controller is None:
            from studio.assets.entity_audio import EntityStateSoundController
            from studio.ui.playback_controls import studio_audio_state
            controller = EntityStateSoundController()
            if hasattr(self, "speed_spin"):
                controller.player.set_speed(self.speed_spin.value())
            if hasattr(self, "audio_control"):
                controller.set_audio(self.audio_control.effective_gain(), self.audio_control.is_muted())
            else:
                state = studio_audio_state()
                controller.set_audio(state.effective_gain(), state.muted)
            self._entity_sound = controller
        return controller

    def _on_audio_changed(self, gain: float, muted: bool) -> None:
        controller = getattr(self, "_entity_sound", None)
        if controller is not None:
            controller.set_audio(gain, muted)

    def _current_entity_sound_target(self):
        getter = getattr(self, "_active_entity_sound_target", None)
        return getter() if getter is not None else None

    def _has_entity_state_sound(self) -> bool:
        return self._current_entity_sound_target() is not None

    def _sync_entity_state_sound(self) -> None:
        target = self._current_entity_sound_target()
        playing = bool(self.play_button.isChecked())
        if not playing and getattr(self, "_entity_sound", None) is None:
            return
        if target is None and getattr(self, "_entity_sound", None) is None:
            return
        self._entity_sound_controller().sync(playing, target)

    def _clear_entity_sound_context(self) -> None:
        if not getattr(self, "_entity_loading", False):
            self._entity_model_active = False
            self._loaded_entity_choice = None
            controller = getattr(self, "_entity_sound", None)
            if controller is not None:
                controller.stop()

    def _close_entity_sound(self) -> None:
        controller = getattr(self, "_entity_sound", None)
        if controller is not None:
            controller.close()
            self._entity_sound = None

    def _toggle_play(self, playing: bool) -> None:
        self.viewport.play_animation(playing)
        self.play_button.setText("Pause" if playing else "Play")
        self._sync_entity_state_sound()
        if playing:
            message = ("Animation playing." if self.viewport.has_animation
                       else "Playing state sound.")
        else:
            message = ("Animation paused." if self.viewport.has_animation
                       else "Sound paused.")
        self._notify(message, 3500)

    def _on_animation_speed_changed(self, speed: float) -> None:
        self.viewport.set_animation_speed(speed)
        controller = getattr(self, "_entity_sound", None)
        if controller is not None:
            controller.set_speed(speed)
        self._notify(f"Animation speed set to {speed:.2f}x.", 3000)

    def _on_view_mode_changed(self, _index: int) -> None:
        mode = self.mode_combo.currentData()
        self.viewport.set_mode(mode)
        self._notify(
            f"Viewport mode changed to {self.mode_combo.currentText()}.",
            3500)

    def _sync_animation_controls(self) -> None:
        """Match controls and playback to the rendered selected subtree.

        Rebuilding the selected subtree recreates viewport materials and stops
        its timer.  When the toolbar still says Pause, resume the timer instead
        of leaving a false playing state in the UI.
        """

        has_anim = self.viewport.has_animation
        has_sound = self._has_entity_state_sound()
        can_play = has_anim or has_sound
        self.play_button.setEnabled(can_play)
        self.step_button.setEnabled(has_anim)
        self.speed_spin.setEnabled(can_play)
        self._update_snapshot_frame_text()
        if not can_play:
            if self.play_button.isChecked():
                self.play_button.setChecked(False)
            self.play_button.setText("Play")
            self.viewport.play_animation(False)
            self._sync_entity_state_sound()
            return
        self.play_button.setText(
            "Pause" if self.play_button.isChecked() else "Play")
        self.viewport.play_animation(self.play_button.isChecked() and has_anim)
        self._sync_entity_state_sound()

    def _on_nested_tab_changed(self, _index: int) -> None:
        self._on_right_tab_changed(self._right_tabs.currentIndex())

    def _active_editor_panel(self):
        if self._right_tabs.currentWidget() is not self._editor_tabs:
            return None
        return self._editor_tabs.currentWidget()

    def _has_editable_model(self) -> bool:
        """Return whether the selected model can enter in-memory Edit Mode.

        SET.BAS ownership controls where data may be written, not whether the
        decoded model may be edited in memory.  Archive-backed models therefore
        use the same GeometryEditSession as loose models; verified export paths
        remain the only way to persist those edits.
        """

        if self._family is None:
            return False
        owner = self._selected_owner
        obj = self._owner_to_obj.get(owner) if owner else None
        return bool(
            obj is not None and getattr(obj, "skeleton", None) is not None)

    def _family_entry_is_setbas_archive(self) -> bool:
        """True only for a model whose BASE entry still lives in SET.BAS."""

        family = self._family
        archive = self._setbas
        if family is None or archive is None or family.base_path is None:
            return False
        try:
            return (Path(family.base_path).resolve()
                    == Path(archive.path).resolve())
        except OSError:
            return False

    @staticmethod
    def _archive_read_only_message(action: str = "edited") -> str:
        return (
            "SET.BAS is a read-only archive provider. The selected model may "
            f"be {action} in memory, but SET.BAS is never overwritten. Use "
            "Export Asset Family (or an explicit BASE/SKLT export) to keep "
            "the changes.")

    def _selected_model_is_archive_read_only(self) -> bool:
        """Return True only when the selected model comes from SET.BAS."""

        if self._family is None:
            return False
        owner = self._selected_owner
        obj = self._owner_to_obj.get(owner) if owner else None
        return bool(
            obj is not None and getattr(obj, "skeleton", None) is not None
            and self._is_embedded_geometry_source(obj))

    def _editing_allowed(self) -> bool:
        """Single source of truth for every model-mutating operation."""

        button = getattr(self, "edit_toggle_action", None)
        return bool(
            button is not None and button.isChecked()
            and self.viewport.is_edit_mode
            and not self._snapshot_mode_active
            and self._has_editable_model())

    def _require_editing(self, action: str) -> bool:
        if self._editing_allowed():
            return True
        self._notify(
            f"{action} is available only in Edit Mode. View Mode is "
            "strictly read-only.", 6000)
        return False

    def _selected_polygon_vertices(self) -> tuple[str, list[int]] | None:
        obj = self._workbench_obj
        poly_id = self._selected_poly
        if obj is None or obj.skeleton is None or poly_id is None \
                or not (0 <= poly_id < len(obj.skeleton.polygons)):
            return None
        element = next(
            (candidate for candidate in self._fx_elements
             if candidate.owner_path == obj.owner_path
             and poly_id in candidate.poly_ids),
            None)
        if element is not None and not element.editable:
            return None
        selected = self._resolved_geometry_polys() or {poly_id}
        vertices = {
            vertex
            for selected_poly in selected
            if 0 <= selected_poly < len(obj.skeleton.polygons)
            for vertex in obj.skeleton.polygons[selected_poly]
        }
        return obj.owner_path, sorted(vertices)

    def _sync_editor_context(self) -> None:
        edit_button = getattr(self, "edit_toggle_action", None)
        if edit_button is None or not edit_button.isChecked():
            if self.viewport.is_edit_mode:
                self.viewport.exit_edit_mode()
            return
        panel = self._active_editor_panel()
        if panel is self._model_editor_panel:
            self.viewport.set_highlight_polys(set())
            owner = self._selected_owner
            saved_selection = self._tab_edit_selection.pop(
                owner, None) if owner else None
            if saved_selection is not None:
                self._remember_geometry_original(owner)
                entered = (
                    self.viewport.enter_edit_mode_with_vertices(
                        owner, saved_selection, pick_polygons=True)
                    if saved_selection
                    else self.viewport.enter_edit_mode(owner))
                if entered:
                    self.viewport.configure_edit_interaction(
                        selected_only=False, pick_polygons=True)
                    return
            target = self._selected_polygon_vertices()
            if target is not None:
                owner, vertices = target
                self._remember_geometry_original(owner)
                self.viewport.enter_edit_mode_with_vertices(
                    owner, vertices, pick_polygons=True,
                    include_protected=True)
                self.viewport.configure_edit_interaction(
                    selected_only=False, pick_polygons=True)
                return

        owner = self._selected_owner
        self._remember_geometry_original(owner)
        if self.viewport.is_edit_mode and self.viewport.edit_owner != owner:
            self.viewport.exit_edit_mode()
        if not self.viewport.is_edit_mode:
            self.viewport.enter_edit_mode(owner)
        self.viewport.configure_edit_interaction(
            selected_only=False, pick_polygons=True)

    def _sync_tab_edit_mode(self) -> None:
        """Apply the Editor=Edit / other tabs=View contract without data loss."""

        if self.viewport.paste_preview_active:
            return
        active = (
            self._active_editor_panel() is self._model_editor_panel
            and self._has_editable_model()
            and not self._snapshot_mode_active)
        button = self.edit_toggle_action
        if active:
            if not button.isChecked():
                button.blockSignals(True)
                button.setChecked(True)
                button.blockSignals(False)
            self._sync_editor_context()
            return
        session = self.viewport.edit_session
        if session is not None and self.viewport.edit_owner is not None:
            self._tab_edit_selection[self.viewport.edit_owner] = set(
                session.selection)
        if button.isChecked():
            button.blockSignals(True)
            button.setChecked(False)
            button.blockSignals(False)
        self._cancel_live_transforms()
        if self.viewport.is_edit_mode:
            self.viewport.exit_edit_mode()

    def _snapshot_panel_is_active(self) -> bool:
        """Return whether the shared Snapshot panel is currently visible.

        The standard workbench keeps Snapshot inside the nested Visuals tabs.
        Focused workspaces can override this small routing hook while reusing
        the same Snapshot-mode lifecycle and renderer.
        """

        tabs = getattr(self, "_right_tabs", None)
        snapshot_panel = getattr(self, "_snapshot_panel", None)
        visuals_tabs = getattr(self, "_visuals_tabs", None)
        return bool(
            tabs is not None and visuals_tabs is not None
            and snapshot_panel is not None
            and tabs.currentWidget() is visuals_tabs
            and visuals_tabs.currentWidget() is snapshot_panel)

    def _on_right_tab_changed(self, index: int) -> None:
        if self.viewport.paste_preview_active:
            self._right_tabs.blockSignals(True)
            self._editor_tabs.blockSignals(True)
            self._right_tabs.setCurrentWidget(self._editor_tabs)
            self._editor_tabs.setCurrentWidget(self._model_editor_panel)
            self._editor_tabs.blockSignals(False)
            self._right_tabs.blockSignals(False)
            self._notify(
                "Finish or cancel Paste Geometry before changing panels.",
                5000)
            return
        self._sync_animation_controls()
        tabs = getattr(self, "_right_tabs", None)
        entering = self._snapshot_panel_is_active()
        if entering and not self._snapshot_mode_active:
            self._snapshot_mode_active = True
            self.viewport.begin_snapshot_mode(self._snapshot_background())
            self._snapshot_zoom_percent = 100
            for widget in (self.snapshot_zoom_spin,
                           self.snapshot_zoom_slider):
                widget.blockSignals(True)
                widget.setValue(100)
                widget.blockSignals(False)
            self._snapshot_zoom_reference = self.viewport.camera_zoom
            self._enter_snapshot_view_profile()
            snapshot_mode = "textured"
            self.viewport.set_mode(snapshot_mode)
            self.mode_combo.blockSignals(True)
            self.mode_combo.setCurrentIndex(
                self.mode_combo.findData(snapshot_mode))
            self.mode_combo.blockSignals(False)
            self.mode_combo.setEnabled(False)
            self.edit_toggle_action.setEnabled(False)
            self.toolbar_view_preset_combo.setEnabled(False)
            self._on_snapshot_preset_changed(
                self.snapshot_view_combo.currentText())
        elif not entering and self._snapshot_mode_active:
            self._snapshot_mode_active = False
            restored_mode = self.viewport.end_snapshot_mode()
            restored_index = self.mode_combo.findData(restored_mode)
            if restored_index >= 0:
                self.mode_combo.blockSignals(True)
                self.mode_combo.setCurrentIndex(restored_index)
                self.mode_combo.blockSignals(False)
            self.mode_combo.setEnabled(True)
            self.edit_toggle_action.setEnabled(True)
            self.toolbar_view_preset_combo.setEnabled(True)
            self._leave_snapshot_view_profile()
            self._snapshot_zoom_reference = None
        self._sync_tab_edit_mode()
        if self._right_tabs.currentWidget() is self._editor_tabs \
                and self._selected_model_is_archive_read_only():
            self._notify(self._archive_read_only_message(), 9000)
        if tabs is not None:
            outer_index = tabs.currentIndex()
            outer = tabs.tabText(outer_index)
            nested = tabs.currentWidget()
            if isinstance(nested, QTabWidget):
                inner = nested.tabText(nested.currentIndex())
                self._notify(f"Opened {outer} > {inner}.", 3500)
            else:
                self._notify(f"Opened {outer}.", 3500)

    def _set_snapshot_custom_size_visible(self, visible: bool) -> None:
        for widget in (
                self.snapshot_width_label, self.snapshot_width_spin,
                self.snapshot_height_label, self.snapshot_height_spin):
            widget.setVisible(visible)

    def _snapshot_output_size(self) -> QSize:
        choice = self.snapshot_size_combo.currentText()
        if choice == "Current Viewport":
            return QSize(max(1, self.viewport.width()),
                         max(1, self.viewport.height()))
        if choice == "Custom":
            return QSize(self.snapshot_width_spin.value(),
                         self.snapshot_height_spin.value())
        width, height = choice.lower().split(" x ", 1)
        return QSize(int(width), int(height))

    def _on_snapshot_size_changed(self, _value=None) -> None:
        custom = self.snapshot_size_combo.currentText() == "Custom"
        self._set_snapshot_custom_size_visible(custom)

    def _on_snapshot_zoom_changed(self, value: int) -> None:
        value = max(25, min(300, int(value)))
        for widget in (self.snapshot_zoom_spin, self.snapshot_zoom_slider):
            if widget.value() != value:
                widget.blockSignals(True)
                widget.setValue(value)
                widget.blockSignals(False)
        previous = self._snapshot_zoom_percent
        self._snapshot_zoom_percent = value
        if self._snapshot_mode_active and previous > 0:
            self.viewport.adjust_snapshot_zoom(value / previous)
        self._update_export_zoom_display()

    def _sync_snapshot_zoom_from_viewport(self) -> None:
        """Reflect wheel/gesture zoom in the shared Snapshot controls."""

        reference = self._snapshot_zoom_reference
        if not self._snapshot_mode_active or not reference or reference <= 0:
            return
        value = round(self.viewport.camera_zoom / reference * 100.0)
        value = max(25, min(300, value))
        self._snapshot_zoom_percent = value
        for widget in (self.snapshot_zoom_spin, self.snapshot_zoom_slider):
            if widget.value() != value:
                widget.blockSignals(True)
                widget.setValue(value)
                widget.blockSignals(False)

    def _view_option_actions(self) -> tuple[QAction, ...]:
        """Return the one shared View-option set used by every workspace."""

        return (
            self.wire_check, self.cull_check, self.axes_check,
            self.grid_check, self.overlay_check, self.mapping_diag_check,
            self.retail_distance_fade_check,
        )

    def _enter_snapshot_view_profile(self) -> None:
        """Use shared View actions with Snapshot-specific clean defaults."""

        actions = self._view_option_actions()
        if self._snapshot_view_action_state is None:
            self._snapshot_view_action_state = {
                action: action.isChecked() for action in actions}
        defaults = {
            self.wire_check: False,
            self.cull_check: True,
            self.axes_check: False,
            self.grid_check: False,
            self.overlay_check: False,
            self.mapping_diag_check: False,
            self.retail_distance_fade_check: False,
        }
        for action in actions:
            action.setVisible(True)
            action.setEnabled(True)
            action.setChecked(defaults[action])
        self._sync_snapshot_view_render_mode()

    def _leave_snapshot_view_profile(self) -> None:
        state = self._snapshot_view_action_state
        if not state:
            return
        self._snapshot_view_action_state = None
        for action, checked in state.items():
            action.setEnabled(True)
            action.setChecked(checked)

    def _snapshot_include_guides(self) -> bool:
        return any(action.isChecked() for action in (
            self.wire_check, self.axes_check, self.grid_check,
            self.overlay_check, self.mapping_diag_check))

    def _sync_snapshot_view_render_mode(self, _checked: bool = False) -> None:
        """Make the Snapshot preview honor the shared View QAction state."""

        if not self._snapshot_mode_active:
            return
        self.viewport.set_snapshot_shared_overlays_enabled(
            self._snapshot_include_guides())

    def _on_snapshot_preset_changed(self, preset: str) -> None:
        if not self._snapshot_mode_active:
            return
        if preset == "Current View" and self._snapshot_zoom_percent != 100:
            self._snapshot_zoom_percent = 100
            for widget in (self.snapshot_zoom_spin,
                           self.snapshot_zoom_slider):
                widget.blockSignals(True)
                widget.setValue(100)
                widget.blockSignals(False)
        self.viewport.apply_snapshot_preset(
            preset, self._snapshot_output_size(),
            self._snapshot_zoom_percent)
        if self._snapshot_zoom_percent > 0:
            self._snapshot_zoom_reference = (
                self.viewport.camera_zoom
                / (self._snapshot_zoom_percent / 100.0))
        self._update_export_zoom_display()

    def _on_toolbar_view_preset_changed(self, preset: str) -> None:
        if self._snapshot_mode_active:
            return
        self.viewport.apply_view_preset(
            preset,
            QSize(max(1, self.viewport.width()),
                  max(1, self.viewport.height())))
        self._sync_gizmo_camera()
        self._update_reset_camera_action()
        self._notify(f"View preset changed to {preset}.", 3500)

    def _on_manual_camera_changed(self) -> None:
        """Mark the active preset as Current View after user navigation."""

        self._sync_gizmo_camera()
        self._update_reset_camera_action()
        if self._snapshot_mode_active:
            self._sync_snapshot_zoom_from_viewport()
            self._update_export_zoom_display()
        combo = (self.snapshot_view_combo if self._snapshot_mode_active
                 else self.toolbar_view_preset_combo)
        if combo.currentText() == "Current View":
            return
        combo.blockSignals(True)
        combo.setCurrentText("Current View")
        combo.blockSignals(False)

    def _sync_gizmo_camera(self) -> None:
        gizmo = getattr(self, "model_gizmo", None)
        if gizmo is not None:
            yaw, pitch = self.viewport.camera_orientation
            gizmo.set_camera_orientation(yaw, pitch)
            gizmo.set_model_matrix(self.viewport.edit_model_matrix)

    def _update_reset_camera_action(self) -> None:
        action = getattr(self, "reset_camera_action", None)
        enabled = self.viewport.can_reset_camera
        if action is not None:
            action.setEnabled(enabled)
        button = getattr(self, "toolbar_reset_view_button", None)
        if button is not None:
            button.setEnabled(enabled)

    def _reset_view_and_gizmo(self) -> None:
        if not self.viewport.can_reset_camera:
            self._update_reset_camera_action()
            return
        self.viewport.reset_view()
        combo = (self.snapshot_view_combo if self._snapshot_mode_active
                 else self.toolbar_view_preset_combo)
        combo.blockSignals(True)
        combo.setCurrentText("Current View")
        combo.blockSignals(False)
        if self._snapshot_mode_active:
            self._sync_snapshot_zoom_from_viewport()
            self._update_export_zoom_display()
        self._sync_gizmo_camera()
        self._update_reset_camera_action()

    def _snapshot_background(self) -> QColor | None:
        if self._snapshot_custom_color is None:
            return None
        color = QColor(self._snapshot_custom_color)
        color.setAlpha(255)
        return color

    def _update_snapshot_color_button(self) -> None:
        if not hasattr(self, "snapshot_color_button"):
            return
        color = self._snapshot_custom_color
        if color is None:
            self.snapshot_color_button.setText("None")
            self.snapshot_color_button.setStyleSheet("")
            self.snapshot_clear_color_button.setEnabled(False)
            return
        self.snapshot_color_button.setText("")
        self.snapshot_color_button.setStyleSheet(
            f"background-color: {color.name()}; border: 1px solid #b0b0b0;")
        self.snapshot_clear_color_button.setEnabled(True)

    def _choose_snapshot_color(self) -> None:
        initial = (self._snapshot_custom_color
                   if self._snapshot_custom_color is not None
                   else QColor(96, 96, 96))
        color = QColorDialog.getColor(
            initial, self, "Snapshot background",
            QColorDialog.ColorDialogOption.DontUseNativeDialog)
        if not color.isValid():
            return
        self._snapshot_custom_color = color
        self._update_snapshot_color_button()
        self.viewport.set_snapshot_background(self._snapshot_background())

    def _clear_snapshot_color(self) -> None:
        self._snapshot_custom_color = None
        self._update_snapshot_color_button()
        self.viewport.set_snapshot_background(None)

    def _update_snapshot_frame_text(self, _text: str = "") -> None:
        if not hasattr(self, "snapshot_frame_label"):
            return
        has_animation = self.viewport.has_animation
        if has_animation:
            # The viewport may animate several materials at once. Snapshot
            # Studio only needs one compact visual reference; keep the full
            # multi-animation state in the viewport and display its first
            # active animation instead of duplicating every material instance.
            full_text = self.viewport.current_frame_text()
            text = full_text.split("; ", 1)[0] if full_text else "No animation"
        else:
            text = "No animation"
        self.snapshot_frame_label.setText(
            f"Current Animation Frame: {text}")
        self.snapshot_next_frame_button.setEnabled(has_animation)
        self.snapshot_reset_frame_button.setEnabled(has_animation)
        self.snapshot_previous_frame_button.setEnabled(has_animation)

    def _on_animation_frame_changed(self, text: str = "") -> None:
        self._update_snapshot_frame_text(text)
        element = self._fx_element_for_polygon(self._selected_poly)
        if element is not None and element.source_kind == "VANM":
            self._refresh_uv_timeline()
            return
        if self._mapping_index is not None and self._selected_poly is not None:
            refs = self._mapping_index.refs.get(self._selected_poly, [])
            if len(refs) == 1 and refs[0].block.texture is not None \
                    and refs[0].block.texture.kind == "bmpanim":
                self._update_uv_editor(self._selected_poly)
                return
        context = getattr(self, "_uv_ctx", None)
        if context is None:
            return
        _fam_obj, block, _block_index, _atts_index, poly_id = context
        if block.texture is not None \
                and block.texture.kind == "bmpanim" and not block.olpl:
            self._update_uv_editor(poly_id)

    def _on_snapshot_format_changed(self, _index: int) -> None:
        format_id = self.snapshot_format_combo.currentData()
        self.snapshot_quality_box.setEnabled(
            format_id in ("jpg", "webp", "webp_anim"))
        animated = is_animated_format(format_id)
        self.snapshot_animation_rows.set_expanded(animated)
        self.snapshot_fps_box.setEnabled(animated)
        self.snapshot_export_speed_box.setEnabled(animated)
        self.snapshot_duration_check.setEnabled(animated)
        self.snapshot_duration_box.setEnabled(
            animated and self.snapshot_duration_check.isChecked())

    def _snapshot_export_options(self) -> dict[str, object]:
        return {
            "format_id": self.snapshot_format_combo.currentData(),
            "quality": self.snapshot_quality_box.value(),
            "fps": self.snapshot_fps_box.value(),
            "speed": self.snapshot_export_speed_box.value(),
            "duration_seconds": (
                self.snapshot_duration_box.value()
                if self.snapshot_duration_check.isChecked() else None),
            "name_mode": self.snapshot_naming_combo.currentData(),
        }

    def _snapshot_source_info(self) -> tuple[int | None, str]:
        obj = self._owner_to_obj.get(self._selected_owner)
        base_object = getattr(obj, "base_object", None)
        resource_name = str(
            self._base_entry_names.get(self._selected_owner)
            or getattr(base_object, "name", "")
            or getattr(base_object, "skeleton_name", "") or "")
        if not resource_name:
            display_name = str(getattr(obj, "display_name", "") or "")
            if not display_name and self._family is not None:
                source_path = (self._family.base_path
                               or self._family.setbas_path)
                display_name = source_path.stem if source_path else ""
            resource_name = display_name or "Snapshot"

        resource_stem = Path(resource_name.replace("\\", "/")).stem
        resource_stem = re.sub(
            r'[<>:"/\\|?*\x00-\x1f]+', "_", resource_stem).strip(" ._")
        resource_stem = resource_stem or "Snapshot"
        vp_id = None
        table = getattr(self, "_vp_table", None)
        if resource_name and table is not None:
            key = normalize_base_name(resource_name)
            entry = next((
                item for item in table.entries
                if normalize_base_name(item.base_name) == key
            ), None)
            if entry is not None:
                vp_id = int(entry.index)
        return vp_id, resource_stem

    def _snapshot_name(self, name_mode: str | None = None) -> str:
        vp_id, resource_name = self._snapshot_source_info()
        if name_mode is None:
            combo = getattr(self, "snapshot_naming_combo", None)
            name_mode = combo.currentData() if combo is not None else "resource"
        if name_mode == "vp_id" and vp_id is not None:
            return f"VP_{vp_id:04d}"
        return resource_name

    def _restore_snapshot_export_state(
            self, camera_state: dict,
            animation_state: dict | None = None) -> None:
        """Restore the viewport even if camera or animation cleanup fails."""

        try:
            self.viewport._set_camera_state(camera_state)
        finally:
            try:
                if animation_state is not None:
                    self.viewport.restore_animation_state(animation_state)
            finally:
                self.viewport.update()

    def _export_snapshot(self) -> None:
        if not self.viewport.has_model:
            QMessageBox.information(self, "No model loaded",
                                    "Load a model before exporting an image.")
            return
        options = self._snapshot_export_options()
        format_id = str(options["format_id"])
        animated = is_animated_format(format_id)
        if animated and not self.viewport.has_animation:
            QMessageBox.warning(
                self, "No animation to export",
                "The selected animated format requires an animated model.")
            return
        extension = output_extension(format_id)
        preset = self.snapshot_view_combo.currentText().replace(" ", "")
        suggested = self._last_directory / (
            f"{self._snapshot_name(str(options['name_mode']))}_"
            f"{preset}.{extension}")
        if not self._confirm_single_preview(
                "Export Image", "Continue", suggested.name):
            return
        labels = {
            "png": "PNG (*.png)",
            "jpg": "JPEG (*.jpg)",
            "webp": "WebP (*.webp)",
            "gif": "GIF animation (*.gif)",
            "webp_anim": "WebP animation (*.webp)",
        }
        path_text, _selected_filter = QFileDialog.getSaveFileName(
            self, "Export Snapshot", str(suggested), labels[format_id],
            options=QFileDialog.Option.DontConfirmOverwrite)
        if not path_text:
            return
        path = Path(path_text)
        if path.suffix.lower() != f".{extension}":
            path = path.with_suffix(f".{extension}")
        if path.exists():
            answer = QMessageBox.question(
                self, "Replace existing file?",
                f"The file already exists:\n{path}\n\nReplace it?",
                QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
                QMessageBox.StandardButton.No)
            if answer != QMessageBox.StandardButton.Yes:
                return
        background = self._snapshot_background()
        if format_id == "jpg" and background is None:
            background = QColor(96, 96, 96)
        size = self._snapshot_output_size()
        if animated:
            progress = QProgressDialog(
                "Rendering animation frames...", "Cancel", 0, 1, self)
            progress.setWindowModality(Qt.WindowModality.WindowModal)
            progress.setMinimumDuration(0)
            camera = self.viewport._camera_state()
            animation_state = self.viewport.capture_animation_state()

            def cancelled() -> bool:
                QApplication.processEvents()
                return progress.wasCanceled()

            def update_progress(current: int, total: int) -> None:
                progress.setRange(0, total)
                progress.setValue(current)
                progress.setLabelText(
                    f"Rendering animation frame {current}/{total}...")

            try:
                progress.show()
                self.viewport.play_animation(False)
                frame_count = export_animation_atomic(
                    self.viewport, path, format_id, size, background,
                    self._snapshot_include_guides(),
                    fps=int(options["fps"]),
                    speed=float(options["speed"]),
                    quality=int(options["quality"]),
                    duration_seconds=options["duration_seconds"],
                    cancelled=cancelled,
                    progress=update_progress)
            except AnimationExportCancelled:
                self.statusBar().showMessage(
                    "Animation export cancelled; no file was written.", 8000)
                return
            except Exception as exc:
                QMessageBox.warning(self, "Export failed", str(exc))
                return
            finally:
                try:
                    self._restore_snapshot_export_state(
                        camera, animation_state)
                finally:
                    progress.close()
        else:
            try:
                image = self.viewport.render_snapshot(
                    size, background,
                    include_guides=self._snapshot_include_guides())
                write_static_image_atomic(
                    image, path, format_id, int(options["quality"]))
                frame_count = 1
            except Exception as exc:
                QMessageBox.warning(self, "Export failed", str(exc))
                return
        self._last_directory = path.parent
        self.statusBar().showMessage(
            f"Snapshot written to {path} ({size.width()} x {size.height()}, "
            f"{frame_count} frame(s)).")

    def _image_set_file_names(
            self, extension: str, name_mode: str) -> list[tuple[str, str]]:
        """Return (view, file name) for every image of an Image Set."""

        model_name = self._snapshot_name(name_mode)
        names = []
        for index, view in enumerate(VIEW_PRESET_ANGLES, 1):
            slug = re.sub(r"[^A-Za-z0-9_.-]+", "_", view).strip("._")
            names.append((view, f"{model_name}_{index:02d}_{slug}.{extension}"))
        return names

    def _export_figurine_set(self) -> None:
        """Export the current model from every canonical Snapshot angle."""

        if not self.viewport.has_model:
            QMessageBox.information(
                self, "No model loaded",
                "Load a model before exporting an Image Set.")
            return
        options = self._snapshot_export_options()
        format_id = str(options["format_id"])
        animated = is_animated_format(format_id)
        if animated and not self.viewport.has_animation:
            QMessageBox.warning(
                self, "No animation to export",
                "The selected animated format requires an animated model.")
            return
        extension = output_extension(format_id)
        file_names = self._image_set_file_names(
            extension, str(options["name_mode"]))
        if not self._confirm_multi_view_preview(
                "Image Set",
                tuple((view, view) for view in VIEW_PRESET_ANGLES),
                "Continue", [f"{view}  >  {name}" for view, name in file_names]):
            return
        output = QFileDialog.getExistingDirectory(
            self, "Choose Image Set destination folder",
            str(self._last_directory))
        if not output:
            return
        root = Path(output)
        root.mkdir(parents=True, exist_ok=True)
        targets = [(view, root / name) for view, name in file_names]
        existing = [path for _view, path in targets if path.exists()]
        if existing:
            answer = QMessageBox.question(
                self, "Replace existing Image Set images?",
                f"{len(existing)} destination image(s) already exist. "
                "Replace them?",
                QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
                QMessageBox.StandardButton.No)
            if answer != QMessageBox.StandardButton.Yes:
                return

        camera = self.viewport._camera_state()
        preset = self.snapshot_view_combo.currentText()
        zoom_percent = self._snapshot_zoom_percent
        zoom_reference = self._snapshot_zoom_reference
        export_zoom = self._snapshot_export_zoom_percent()
        size = self._snapshot_output_size()
        background = self._snapshot_background()
        if format_id == "jpg" and background is None:
            background = QColor(96, 96, 96)
        include_guides = self._snapshot_include_guides()
        written = []
        progress = None
        animation_state = None
        frames_per_view = 1
        if animated:
            try:
                frames_per_view = animation_frame_count(
                    self.viewport.animation_duration_ms,
                    int(options["fps"]),
                    float(options["speed"]),
                    options["duration_seconds"])
            except (TypeError, ValueError) as exc:
                QMessageBox.warning(self, "Image Set export failed", str(exc))
                return
            progress = QProgressDialog(
                "Rendering Image Set animation...", "Cancel", 0,
                frames_per_view * len(targets), self)
            progress.setWindowModality(Qt.WindowModality.WindowModal)
            progress.setMinimumDuration(0)
            animation_state = self.viewport.capture_animation_state()
        try:
            if animated:
                progress.show()
                self.viewport.play_animation(False)
            for view_index, (view, path) in enumerate(targets):
                self.viewport.apply_snapshot_preset(
                    view, size, export_zoom)
                if animated:
                    offset = view_index * frames_per_view

                    def cancelled() -> bool:
                        QApplication.processEvents()
                        return progress.wasCanceled()

                    def update_progress(current: int, total: int) -> None:
                        progress.setValue(offset + current)
                        progress.setLabelText(
                            f"{view}: frame {current}/{total}")

                    export_animation_atomic(
                        self.viewport, path, format_id, size, background,
                        include_guides,
                        fps=int(options["fps"]),
                        speed=float(options["speed"]),
                        quality=int(options["quality"]),
                        duration_seconds=options["duration_seconds"],
                        cancelled=cancelled,
                        progress=update_progress)
                else:
                    image = self.viewport.render_snapshot(
                        size, background, include_guides=include_guides)
                    write_static_image_atomic(
                        image, path, format_id, int(options["quality"]))
                written.append(path)
        except AnimationExportCancelled:
            self.statusBar().showMessage(
                f"Image Set export cancelled; {len(written)} completed file(s) "
                "were kept.", 8000)
            return
        except Exception as exc:
            QMessageBox.warning(
                self, "Image Set export failed",
                f"{exc}\n\n{len(written)} image(s) were written before "
                "the failure.")
            return
        finally:
            try:
                self._restore_snapshot_export_state(
                    camera, animation_state)
            finally:
                if progress is not None:
                    progress.close()
                self._restore_snapshot_view_controls(
                    preset, zoom_percent, zoom_reference)

        self._last_directory = root
        background_label = (
            "transparent" if background is None
            else f"background {background.name()}")
        self.statusBar().showMessage(
            f"Image Set exported: {len(written)} {extension.upper()} file(s), "
            f"{background_label}.", 10000)

    def _confirm_multi_view_preview(
            self, title: str, views: tuple[tuple[str, str], ...],
            confirm_text: str, file_names: list[str]) -> bool:
        """Show a small preview of a multi-view export before it is written.

        The preview uses the same zoom, background, size ratio and guides as
        the real export, only with smaller cells.
        """

        size = self._snapshot_output_size()
        cell_long_side = 200
        scale = cell_long_side / max(size.width(), size.height(), 1)
        cell_size = QSize(max(1, round(size.width() * scale)),
                          max(1, round(size.height() * scale)))
        background = self._snapshot_background() or CONTACT_SHEET_BACKGROUND
        include_guides = self._snapshot_include_guides()
        export_zoom = self._snapshot_export_zoom_percent()
        camera = self.viewport._camera_state()
        try:
            cells = []
            for label, view in views:
                self.viewport.apply_snapshot_preset(
                    view, cell_size, export_zoom)
                cells.append((label, self.viewport.render_snapshot(
                    cell_size, background, include_guides=include_guides)))
            sheet = compose_contact_sheet(cells, background)
        except Exception as exc:
            QMessageBox.warning(self, f"{title} preview failed", str(exc))
            return False
        finally:
            self._restore_snapshot_export_state(camera)
        return self._show_export_preview(
            title, sheet, confirm_text, file_names)

    def _confirm_single_preview(
            self, title: str, confirm_text: str,
            file_name: str) -> bool:
        """Preview the single image of Export Image (current view and zoom)."""

        size = self._snapshot_output_size()
        scale = 480 / max(size.width(), size.height(), 1)
        preview_size = QSize(max(1, round(size.width() * scale)),
                             max(1, round(size.height() * scale)))
        background = self._snapshot_background() or CONTACT_SHEET_BACKGROUND
        try:
            image = self.viewport.render_snapshot(
                preview_size, background,
                include_guides=self._snapshot_include_guides())
        except Exception as exc:
            QMessageBox.warning(self, f"{title} preview failed", str(exc))
            return False
        return self._show_export_preview(
            title, image, confirm_text, [file_name])

    def _show_export_preview(
            self, title: str, image: QImage, confirm_text: str,
            file_names: list[str]) -> bool:
        """Show the preview with zoom, size, format and the files to write."""

        size = self._snapshot_output_size()
        format_label = self.snapshot_format_combo.currentText()
        dialog = QDialog(self)
        dialog.setWindowTitle(f"{title} preview")
        layout = QVBoxLayout(dialog)
        header = QLabel(
            f"Export Zoom: {round(self._snapshot_export_zoom_percent())}%"
            f"   |   Output: {size.width()} x {size.height()}"
            f"   |   Format: {format_label}")
        header_font = header.font()
        header_font.setBold(True)
        header.setFont(header_font)
        layout.addWidget(header)
        picture = QLabel()
        picture.setPixmap(QPixmap.fromImage(image))
        layout.addWidget(picture)
        files = QLabel("Contents:\n" + "\n".join(file_names))
        files.setTextInteractionFlags(
            Qt.TextInteractionFlag.TextSelectableByMouse)
        layout.addWidget(files)
        buttons = QDialogButtonBox(
            QDialogButtonBox.StandardButton.Ok
            | QDialogButtonBox.StandardButton.Cancel)
        buttons.button(
            QDialogButtonBox.StandardButton.Ok).setText(confirm_text)
        buttons.accepted.connect(dialog.accept)
        buttons.rejected.connect(dialog.reject)
        layout.addWidget(buttons)
        return dialog.exec() == QDialog.DialogCode.Accepted

    def _update_export_zoom_display(self) -> None:
        """Show the zoom Image Set and Contact Sheet would use right now."""

        label = getattr(self, "snapshot_export_zoom_label", None)
        if label is None or not self._snapshot_mode_active:
            return
        label.setText(f"{round(self._snapshot_export_zoom_percent())}%")

    def _snapshot_export_zoom_percent(self) -> float:
        """Zoom to give every canonical view of a multi-view export.

        It is the zoom seen in the viewport (relative to a 100% fit), not
        the Snapshot control value, which is clamped to 25-300%.
        """

        return self.viewport.snapshot_zoom_ratio(
            QSize(max(1, self.viewport.width()),
                  max(1, self.viewport.height()))) * 100.0

    def _restore_snapshot_view_controls(
            self, preset: str, zoom_percent: int,
            zoom_reference: float | None) -> None:
        """Put the view and zoom controls back after a multi-view export."""

        self.snapshot_view_combo.blockSignals(True)
        self.snapshot_view_combo.setCurrentText(preset)
        self.snapshot_view_combo.blockSignals(False)
        self._snapshot_zoom_percent = zoom_percent
        self._snapshot_zoom_reference = zoom_reference
        for widget in (self.snapshot_zoom_spin, self.snapshot_zoom_slider):
            widget.blockSignals(True)
            widget.setValue(zoom_percent)
            widget.blockSignals(False)

    def _export_contact_sheet(self) -> None:
        """Export the canonical views of the current model as one PNG sheet."""

        if not self.viewport.has_model:
            QMessageBox.information(
                self, "No model loaded",
                "Load a model before exporting a Contact Sheet.")
            return
        suggested = self._last_directory / (
            f"{self._snapshot_name()}_ContactSheet.png")
        if not self._confirm_multi_view_preview(
                "Contact Sheet", CONTACT_SHEET_VIEWS, "Continue",
                [suggested.name,
                 "Views: " + ", ".join(label for label, _view in
                                       CONTACT_SHEET_VIEWS)]):
            return
        path_text, _selected_filter = QFileDialog.getSaveFileName(
            self, "Export Contact Sheet", str(suggested), "PNG (*.png)",
            options=QFileDialog.Option.DontConfirmOverwrite)
        if not path_text:
            return
        path = Path(path_text)
        if path.suffix.lower() != ".png":
            path = path.with_suffix(".png")
        if path.exists():
            answer = QMessageBox.question(
                self, "Replace existing file?",
                f"The file already exists:\n{path}\n\nReplace it?",
                QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
                QMessageBox.StandardButton.No)
            if answer != QMessageBox.StandardButton.Yes:
                return

        camera = self.viewport._camera_state()
        preset = self.snapshot_view_combo.currentText()
        zoom_percent = self._snapshot_zoom_percent
        zoom_reference = self._snapshot_zoom_reference
        export_zoom = self._snapshot_export_zoom_percent()
        size = self._snapshot_output_size()
        background = self._snapshot_background() or CONTACT_SHEET_BACKGROUND
        include_guides = self._snapshot_include_guides()
        try:
            cells = []
            for label, view in CONTACT_SHEET_VIEWS:
                self.viewport.apply_snapshot_preset(view, size, export_zoom)
                cells.append((label, self.viewport.render_snapshot(
                    size, background, include_guides=include_guides)))
            sheet = compose_contact_sheet(cells, background)
            write_static_image_atomic(sheet, path, "png")
        except Exception as exc:
            QMessageBox.warning(self, "Contact Sheet export failed", str(exc))
            return
        finally:
            try:
                self._restore_snapshot_export_state(camera)
            finally:
                self._restore_snapshot_view_controls(
                    preset, zoom_percent, zoom_reference)

        self._last_directory = path.parent
        self.statusBar().showMessage(
            f"Contact Sheet written to {path} "
            f"({sheet.width()} x {sheet.height()}).", 10000)
