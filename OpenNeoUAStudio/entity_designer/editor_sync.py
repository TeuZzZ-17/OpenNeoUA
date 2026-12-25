"""Collision editor event filter, animation controls, full UI sync from the project and output validation."""

from __future__ import annotations

import math
from PySide6.QtCore import QEvent, QSignalBlocker, QTimer
from PySide6.QtWidgets import QApplication, QDoubleSpinBox, QMessageBox
from entity_designer.script_model import (
    _clamp_gun_angle,
    _normalized_vector3,
    _number,
    _project_num_weapons_range,
    _RADIUS_LOG_MAX,
    _RADIUS_LOG_MIN,
    _radius_number,
    _RADIUS_SLIDER_STEPS,
    _SCRIPT_TAB_LABELS,
    _SCRIPT_TAB_ORDER,
    CollisionProject,
    export_collision_text,
    fire_point_positions,
    gun_angle_degrees,
    GUN_FREE_SIDE_THRESHOLD,
    GUN_POINT_TABLE_BASE_WIDTHS,
    GUN_POINT_TABLE_GROWTH,
    LEGACY,
    OPENNEOUA,
    TYPE_LABELS,
    validate_project,
    BUILDING,
    VEHICLE,
    WINDOW_TITLE,
)
from entity_designer.sphere_generator import UNIT_COLL_MAX_COUNT
from entity_designer.widgets import CompactScaleSpinBox
from entity_designer.editor_common import _MODEL_VP_ROLE as _MODEL_VP_ROLE


class _EditorSyncMixin:
    def eventFilter(self, watched, event):
        if (hasattr(self, "gun_point_tree")
                and watched is self.gun_point_tree.viewport()
                and event.type() == QEvent.Type.Resize):
            self._layout_gun_point_columns(event.size().width())
        elif (event.type() == QEvent.Type.Resize
                and watched is getattr(self.properties_tabs, "_palette_strip", None)):
            # Palette rows changed: the capped Cockpit View height must follow.
            QTimer.singleShot(0, self._fit_cockpit_tab_height)
        return super().eventFilter(watched, event)

    def _layout_gun_point_columns(self, available_width: int) -> None:
        """Fit every Gun Point column while preserving useful proportions."""

        base_total = sum(GUN_POINT_TABLE_BASE_WIDTHS)
        available = max(base_total, int(available_width))
        extra = available - base_total
        widths = [
            base + extra * growth // 100
            for base, growth in zip(
                GUN_POINT_TABLE_BASE_WIDTHS, GUN_POINT_TABLE_GROWTH)
        ]
        widths[-1] += available - sum(widths)
        for column, width in enumerate(widths):
            self.gun_point_tree.setColumnWidth(column, width)

    def _fit_initial_window_to_screen(self) -> None:
        """Keep the initial editor window inside the usable desktop area."""

        screen = self.screen() or QApplication.primaryScreen()
        if screen is None:
            self.resize(1100, 720)
            return

        available = screen.availableGeometry()
        # Qt reports availableGeometry in device-independent pixels, so this
        # also fixes high-DPI setups where a fixed 1100px logical window can
        # otherwise extend beyond the physical desktop.
        target_width = min(1500, max(1100, int(available.width() * 0.96)))
        target_height = min(900, max(720, int(available.height() * 0.94)))
        target_width = min(target_width, available.width())
        target_height = min(target_height, available.height())
        self.resize(target_width, target_height)

    @staticmethod
    def _coordinate_spin() -> QDoubleSpinBox:
        spin = CompactScaleSpinBox()
        spin.setRange(-1000000.0, 1000000.0)
        spin.setDecimals(2)
        spin.setSingleStep(1.0)
        return spin

    @staticmethod
    def _radius_to_slider(radius: float) -> int:
        radius = max(10 ** _RADIUS_LOG_MIN, min(
            10 ** _RADIUS_LOG_MAX, float(radius)))
        ratio = (
            (math.log10(radius) - _RADIUS_LOG_MIN)
            / (_RADIUS_LOG_MAX - _RADIUS_LOG_MIN)
        )
        return round(ratio * _RADIUS_SLIDER_STEPS)

    @staticmethod
    def _slider_to_radius(value: int) -> float:
        ratio = max(0.0, min(1.0, value / _RADIUS_SLIDER_STEPS))
        exponent = (
            _RADIUS_LOG_MIN
            + ratio * (_RADIUS_LOG_MAX - _RADIUS_LOG_MIN)
        )
        return 10 ** exponent

    def _push_undo(self):
        state = self.project.snapshot()
        if not self._undo or self._undo[-1][0] != state:
            self._undo.append((state, self._sphere_selection_state()))
            if len(self._undo) > 100:
                del self._undo[0]
        self._redo.clear()

    def _sphere_selection_state(self) -> tuple[int, tuple[int, ...]]:
        return self._selected, tuple(sorted(self._selected_sphere_indices()))

    def _restore_sphere_selection_state(self, state) -> None:
        selected, indices = state
        count = len(self.project.spheres())
        valid = {
            int(index) for index in indices
            if isinstance(index, int) and 0 <= index < count
        }
        self._selected_spheres = valid
        self._selected = (
            int(selected) if selected in valid
            else min(valid, default=-1))

    def _active_internal_base_name(self) -> str:
        """Return the BASE backing the primary vehicle/model when known."""

        vp_id = None
        if self._active_model_reference is not None:
            vp_id = self._active_model_reference.vp_normal
        elif hasattr(self, "model_tree"):
            item = self.model_tree.currentItem()
            if item is not None:
                vp_ids = item.data(0, _MODEL_VP_ROLE) or ()
                if vp_ids:
                    vp_id = int(vp_ids[0])
        if self._vp_table is not None and vp_id is not None \
                and 0 <= vp_id < len(self._vp_table.entries):
            return self._vp_table.entry(vp_id).base_name
        if self._active_base_path is not None \
                and self._active_base_path.name.casefold() != "set.bas":
            return self._active_base_path.name
        return ""

    def _update_window_title(self) -> None:
        parts = [WINDOW_TITLE]
        if self._active_script_path is not None and self.project.name.strip():
            parts.append(self.project.name.strip())

        internal_base = self._active_internal_base_name()
        if internal_base:
            parts.append(internal_base)

        if self._active_base_path is not None:
            full_path = self._active_base_path.expanduser().resolve(
                strict=False)
            if (not internal_base
                    or internal_base.casefold() != full_path.name.casefold()):
                parts.append(full_path.name)
            parts.append(str(full_path))
        elif self._active_script_path is not None:
            full_script = self._active_script_path.expanduser().resolve(
                strict=False)
            parts.append(str(full_script))

        self.setWindowTitle(
            ("* " if self._modified else "") + " - ".join(parts))

    def _set_modified(self, modified=True):
        self._modified = bool(modified)
        if not self._modified:
            self._export_baseline = self.project.snapshot()
        self._update_window_title()
        browser = getattr(self, 'game_object_browser', None)
        if browser is not None:
            from studio.ui.browsers import GAME_OBJECT_ROLE
            from studio.ui.widgets import mark_resource_modified
            for index in range(browser.tree.topLevelItemCount()):
                item = browser.tree.topLevelItem(index)
                obj = item.data(0, GAME_OBJECT_ROLE)
                matching = (self._active_script_id == obj.object_id
                            and self._active_script_kind.endswith('_' + obj.kind)
                            and self._active_script_path == obj.source)
                mark_resource_modified(item, self._modified and matching)

    def _mark_collision_shape_exported(self) -> None:
        baseline = CollisionProject()
        baseline.restore(self._export_baseline)
        for name in (
                "source_model", "source_base",
                "collision_shape", "collision_shape_file_path",
                "collision_shape_owners", "collision_shape_components",
                "collision_shape_warnings",
                "collision_shape_wait", "collision_shape_wait_file_path",
                "collision_shape_wait_owners", "collision_shape_wait_components",
                "collision_shape_wait_warnings",
                "collision_shape_fire", "collision_shape_fire_file_path",
                "collision_shape_fire_owners", "collision_shape_fire_components",
                "collision_shape_fire_warnings",
                "model_scale_x", "model_scale_y", "model_scale_z",
                "model_rotation_x", "model_rotation_y", "model_rotation_z"):
            setattr(baseline, name, getattr(self.project, name))
        # File export does not apply a linked unit's shape path or sphere removal to its script.
        if self._active_model_reference is None:
            baseline.collision_shape_path = self.project.collision_shape_path
            baseline.collision_shape_wait_path = (
                self.project.collision_shape_wait_path)
            baseline.collision_shape_fire_path = (
                self.project.collision_shape_fire_path)
            if not self.project.spheres():
                baseline.legacy = None
                baseline.compound = []
                baseline.sphere_isolation_active = self.project.sphere_isolation_active
        self._export_baseline = baseline.snapshot()
        self._set_modified(self.project.snapshot() != self._export_baseline)

    def _has_unexported_work(self) -> bool:
        """True only when closing or switching unit would lose real edits.

        ``_modified`` is also raised by merely opening a model or picking one
        from the list. Those only change which model is shown (source_model /
        source_base) and can be redone with one click, so they do not count.
        """

        if not self._modified:
            return False
        baseline = CollisionProject()
        baseline.restore(self._export_baseline)
        baseline.source_model = self.project.source_model
        baseline.source_base = self.project.source_base
        return (self.project.snapshot() != baseline.snapshot()
                or bool(self._changed_script_tabs()))

    def _unsaved_changes_message(self, action) -> str:
        baseline = CollisionProject()
        baseline.restore(self._export_baseline)
        # Tabs whose values are not yet written to the script, so the user can see
        # what is still pending (e.g. Fire Area is never written by the shape export).
        pending = self._changed_script_tabs()
        names = ", ".join(_SCRIPT_TAB_LABELS[group]
                          for group in _SCRIPT_TAB_ORDER if group in pending)
        detail = f" Not written to the script yet: {names}." if names else ""
        if (self.project.collision_shape is not None
                and self.project.collision_shape == baseline.collision_shape
                and self.project.collision_shape_file_path):
            return ("The collision shape file is saved, but other project or script "
                    f"changes are unsaved.{detail} {action} anyway?")
        return f"The collision project has unexported changes.{detail} {action} anyway?"

    def undo(self):
        if self._is_building_bridge_active():
            self.building_bridge.flush_undo()
            if not self._building_undo:
                return
            label, before, after = self._building_undo.pop()
            self._building_redo.append((label, before, after))
            self.building_bridge.apply_undo_state(before)
            self._sync_building_undo_buttons()
            return
        if not self._undo:
            return
        self._radius_spin_active = False
        self._vehicle_preview_active_edits.clear()
        self._turret_slider_active_edits.clear()
        self._redo.append((
            self.project.snapshot(), self._sphere_selection_state()))
        state, selection_state = self._undo.pop()
        self.project.restore(state)
        self._restore_sphere_selection_state(selection_state)
        self._selected = min(
            self._selected, len(self.project.spheres()) - 1)
        self._selected_gun_point = min(
            self._selected_gun_point, len(self.project.gun_points) - 1)
        self._shape_preview_settings()
        self._set_modified(self.project.snapshot() != self._export_baseline)
        self._sync_all()

    def redo(self):
        if self._is_building_bridge_active():
            self.building_bridge.flush_undo()
            if not self._building_redo:
                return
            label, before, after = self._building_redo.pop()
            self._building_undo.append((label, before, after))
            self.building_bridge.apply_undo_state(after)
            self._sync_building_undo_buttons()
            return
        if not self._redo:
            return
        self._radius_spin_active = False
        self._vehicle_preview_active_edits.clear()
        self._turret_slider_active_edits.clear()
        self._undo.append((
            self.project.snapshot(), self._sphere_selection_state()))
        state, selection_state = self._redo.pop()
        self.project.restore(state)
        self._restore_sphere_selection_state(selection_state)
        self._selected = min(
            self._selected, len(self.project.spheres()) - 1)
        self._selected_gun_point = min(
            self._selected_gun_point, len(self.project.gun_points) - 1)
        self._shape_preview_settings()
        self._set_modified(self.project.snapshot() != self._export_baseline)
        self._sync_all()

    def _sync_gizmo_camera(self):
        if self._is_cockpit_tab_active():
            # Keep the cockpit *camera* fixed to OpenNeoUA semantics, but do not
            # force the gizmo into that front-on projection: +Z/-Z would sit
            # on top of each other and become awkward to click.  The gizmo is
            # only a control surface, so start from the familiar oblique view
            # and let the user orbit it independently by dragging empty space.
            self.gizmo.set_camera_orientation(-35.0, 20.0)
        else:
            self.gizmo.set_camera_orientation(
                self.viewport._yaw, self.viewport._pitch)

    def _on_manual_camera_changed(self):
        with QSignalBlocker(self.toolbar_view_preset_combo):
            self.toolbar_view_preset_combo.setCurrentText("Current View")
        self._sync_gizmo_camera()
        self._update_reset_view_controls()

    def _toolbar_camera_viewport(self):
        if self._genesis_tab_active():
            return self.genesis_panel.preview
        return self.viewport

    def _on_view_preset_changed(self, preset: str):
        if self._is_building_bridge_active():
            if preset != "Current View":
                self.building_bridge.apply_view_preset(preset)
            return
        if preset != "Current View":
            viewport = self._toolbar_camera_viewport()
            viewport.apply_view_preset(preset, viewport.size(), 100)
        self._sync_gizmo_camera()
        self._update_reset_view_controls()

    def _reset_view(self):
        if self._is_building_bridge_active():
            self.building_bridge.reset_camera()
            with QSignalBlocker(self.toolbar_view_preset_combo):
                self.toolbar_view_preset_combo.setCurrentText("Current View")
            return
        viewport = self._toolbar_camera_viewport()
        if not viewport.can_reset_camera:
            self._update_reset_view_controls()
            return
        viewport.reset_view()
        with QSignalBlocker(self.toolbar_view_preset_combo):
            self.toolbar_view_preset_combo.setCurrentText("Current View")
        self._sync_gizmo_camera()
        self._update_reset_view_controls()

    def _update_reset_view_controls(self) -> None:
        """Mirror Model Editor Reset View enable/disable semantics."""

        if self._is_building_bridge_active():
            enabled = True
        else:
            enabled = (
                self._toolbar_camera_viewport().can_reset_camera
                and not self._is_cockpit_tab_active()
            )
        if hasattr(self, "reset_view_action"):
            self.reset_view_action.setEnabled(enabled)
        if hasattr(self, "toolbar_reset_view_button"):
            self.toolbar_reset_view_button.setEnabled(enabled)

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

    def _active_entity_sound_target(self):
        if self._is_fx_tab_active() or self._is_fire_area_tab_active():
            return None
        context = getattr(self, "_active_entity_audio_context", None)
        if context is None:
            return None
        kind, object_id, values, source_paths = context
        state = getattr(self, "_model_state", "normal") or "normal"
        if (state == "normal" and self._is_cockpit_tab_active()
                and hasattr(self, "_cockpit_requested_vp")):
            _vp, state_name = self._cockpit_requested_vp()
            if state_name == "vp_wait":
                state = "wait"
        from studio.assets.entity_audio import entity_sound_target
        return entity_sound_target(
            kind, object_id, state, values, source_paths=source_paths)

    def _has_entity_state_sound(self) -> bool:
        return self._active_entity_sound_target() is not None

    def _sync_entity_state_sound(self) -> None:
        target = self._active_entity_sound_target()
        playing = bool(hasattr(self, "play_button") and self.play_button.isChecked())
        if not playing and getattr(self, "_entity_sound", None) is None:
            return
        if target is None and getattr(self, "_entity_sound", None) is None:
            return
        self._entity_sound_controller().sync(playing, target)

    def _toggle_play(self, playing: bool) -> None:
        """Use AssetViewport's shared VANM playback implementation."""

        if self._is_fx_tab_active() or self._is_fire_area_tab_active():
            self._play_before_fx_tab = bool(playing)
        self.viewport.play_animation(playing)
        self.play_button.setText("Pause" if playing else "Play")
        self._sync_entity_state_sound()
        if playing:
            message = ("Animation playing." if self.viewport.has_animation
                       else "Playing state sound.")
        else:
            message = ("Animation paused." if self.viewport.has_animation
                       else "Sound paused.")
        self.statusBar().showMessage(message, 3500)

    def _on_animation_speed_changed(self, speed: float) -> None:
        self.viewport.set_animation_speed(speed)
        controller = getattr(self, "_entity_sound", None)
        if controller is not None:
            controller.set_speed(speed)
        self.statusBar().showMessage(
            f"Animation speed set to {speed:.2f}x.", 3000)

    def _on_animation_frame_changed(self, text: str) -> None:
        # While playing, the per-frame detail only floods the status bar.
        if self.viewport._anim_playing:
            if self.statusBar().currentMessage() != "Animation playing.":
                self.statusBar().showMessage("Animation playing.")
        elif text:
            self.statusBar().showMessage(text, 2500)

    def _sync_animation_controls(self) -> None:
        """Keep Entity Designer animation controls honest after reloads."""

        if not hasattr(self, "play_button"):
            return
        in_fx_scene = self._is_fx_tab_active() or self._is_fire_area_tab_active()
        was_fx_scene = getattr(self, "_was_fx_scene_tab", False)
        if in_fx_scene and not was_fx_scene:
            self._play_before_fx_tab = self.play_button.isChecked()
        elif not in_fx_scene and was_fx_scene:
            with QSignalBlocker(self.play_button):
                self.play_button.setChecked(
                    bool(getattr(self, "_play_before_fx_tab", False)))
        self._was_fx_scene_tab = in_fx_scene

        # Radar and spawner guns turn all the time in game: Play shows it.
        self.viewport.set_turn_speed(
            self.fx_panel.unit.turn
            if hasattr(self, "fx_panel") and not self._is_building_bridge_active()
            else 0.0)
        has_frames = self.viewport.has_frame_animation
        if self._is_fx_tab_active():
            unit = self.fx_panel.unit
            owners = {self._owner_for_vp(ref.vp) for ref in (unit.normal, unit.dead, unit.megadeth)
                      if ref.vp > 0}
            owners.add(self._current_owner)
            # A loose BASE unit is not in the VP list: its owner comes from here.
            owners.add(self._collision_shape_root_owner())
            has_frames = any(self.viewport._materials[face.material].anim_frames
                             for face in self.viewport._faces if face.owner in owners)
        has_anim = has_frames or self.viewport._turn_speed > 0.0
        # Destruction FX: the animation starts playing by itself on entering
        # the tab or switching unit; the user may still pause it afterwards.
        if not self._is_fx_tab_active():
            self._fx_autoplay_key = None
        elif has_anim:
            key = (self._active_script_path, self._active_script_kind,
                   self._active_script_id, self._current_owner)
            if key != getattr(self, "_fx_autoplay_key", None):
                self._fx_autoplay_key = key
                # A file reload keeps the play state the user left.
                if not getattr(self, "_fx_reloading", False):
                    with QSignalBlocker(self.play_button):
                        self.play_button.setChecked(True)
        has_sound = self._has_entity_state_sound()
        can_play = has_anim or has_sound
        self.play_button.setEnabled(can_play)
        self.step_button.setEnabled(has_frames)
        self.speed_spin.setEnabled(can_play)
        if not can_play:
            with QSignalBlocker(self.play_button):
                self.play_button.setChecked(False)
            self.play_button.setText("Play")
            self.viewport.play_animation(False)
            self._sync_entity_state_sound()
            if self.statusBar().currentMessage() == "Animation playing.":
                self.statusBar().clearMessage()
            return
        self.play_button.setText(
            "Pause" if self.play_button.isChecked() else "Play")
        self.viewport.play_animation(self.play_button.isChecked() and has_anim)
        self._sync_entity_state_sound()

    def _sync_all(self):
        self._sync_move_strength_context()
        self._selected_sphere_indices()
        self._syncing = True
        blockers = [
            QSignalBlocker(widget) for widget in (
                self.radius_slider,
                self.radius_spin,
                self.model_scale_x_spin, self.model_scale_y_spin,
                self.model_scale_z_spin, self.overeof_check,
                self.overeof_spin,
                self.fire_x_spin, self.fire_y_spin, self.fire_z_spin,
                self.num_weapons_spin, self.num_weapons_max_spin,
                self.cockpit_camera_spins["x"],
                self.cockpit_camera_spins["y"],
                self.cockpit_camera_spins["z"],
                self.gun_point_spins["x"], self.gun_point_spins["y"],
                self.gun_point_spins["z"],
                self.gun_dir_spins["x"], self.gun_dir_spins["z"],
                self.gun_direction_slider, self.gun_type_spin,
                self.gun_name_edit, self.gun_point_type_combo,
                *self.turret_limit_sliders.values(),
                *self.turret_limit_spins.values())
        ]
        self.model_scale_x_spin.setValue(self.project.model_scale_x)
        self.model_scale_y_spin.setValue(self.project.model_scale_y)
        self.model_scale_z_spin.setValue(self.project.model_scale_z)
        self.viewport.set_model_preview_scale(
            self.project.model_scale_x, self.project.model_scale_y,
            self.project.model_scale_z)
        vehicle_mode = self.project.target_category == VEHICLE
        building_mode = self.project.target_category == BUILDING
        gun_mode = vehicle_mode or (building_mode and self._building_had_mounts)
        fire_count = (len(fire_point_positions(self.project))
                      if (vehicle_mode and self.project.fire_points_enabled)
                      else 0)
        if not (0 <= self._selected_fire_point < fire_count):
            self._selected_fire_point = -1
        gun_count = (len(self.project.gun_points)
                     if (gun_mode and self.project.gun_points_enabled)
                     else 0)
        if not (0 <= self._selected_gun_point < gun_count):
            self._selected_gun_point = -1
        self.viewport.set_ground_alignment(
            vehicle_mode, self.project.overeof_enabled,
            self.project.overeof)
        if (not vehicle_mode and not building_mode
                and self.properties_tabs.currentIndex()
                not in (self.collision_tab_index, self.collision_shape_tab_index,
                        self.fx_tab_index, self.wireframe_tab_index,
                        self.fire_area_tab_index)):
            self.properties_tabs.setCurrentIndex(self.collision_tab_index)
        for index in (self.ground_tab_index, self.fire_points_tab_index,
                      self.cockpit_tab_index, self.genesis_tab_index):
            self.properties_tabs.setTabEnabled(index, vehicle_mode)
        for index in (self.briefing_tab_index, self.icon_tab_index):
            self.properties_tabs.setTabEnabled(index, vehicle_mode or building_mode)
        self_gun = self._is_self_gun_vehicle()
        gun_points_tab_enabled = gun_mode and not self_gun
        if not gun_points_tab_enabled and self.properties_tabs.currentIndex() == self.gun_points_tab_index:
            self.properties_tabs.setCurrentIndex(
                self.fire_area_tab_index if self_gun else self.collision_tab_index)
        self.properties_tabs.setTabEnabled(self.gun_points_tab_index, gun_points_tab_enabled)
        self.properties_tabs.setTabToolTip(
            self.gun_points_tab_index,
            "Gun/module vehicles edit their Side/Up/Down limits in Fire Area."
            if self_gun else "")
        # ai_fire_trigger_* belong to the weapon; gun/module vehicles edit their
        # Side/Up/Down turret limits here instead. Non-gun vehicles disable it.
        vehicle_loaded = building_mode or (
            vehicle_mode and self._active_script_kind == "new_vehicle")
        mortar = self._is_mortar_weapon()
        kamikaze = self._is_kamikaze_weapon()
        fire_area_tab_enabled = (((not vehicle_loaded) or self_gun)
                                 and not mortar and not kamikaze)
        if not fire_area_tab_enabled and self.properties_tabs.currentIndex() == self.fire_area_tab_index:
            self.properties_tabs.setCurrentIndex(self.collision_tab_index)
        self.properties_tabs.setTabEnabled(self.fire_area_tab_index, fire_area_tab_enabled)
        self.properties_tabs.setTabToolTip(
            self.fire_area_tab_index,
            "Turret Side/Up/Down limits for this gun/module vehicle."
            if self_gun else
            "Mortar weapons never use a fire volume." if mortar else
            "Kamikaze weapons never use a fire volume." if kamikaze else "")
        if hasattr(self, "fire_area_turret_page"):
            self.fire_area_panel.setVisible(not self_gun)
            self.fire_area_turret_page.setVisible(self_gun)
            if self_gun:
                if self.turret_limits_group.parentWidget() is not self.fire_area_turret_page:
                    self.fire_area_turret_layout.insertWidget(0, self.turret_limits_group)
            elif hasattr(self, "gun_layout") and self.turret_limits_group.parentWidget() is not self.gun_points_box:
                idx = self.gun_layout.indexOf(self.gun_point_tree)
                self.gun_layout.insertWidget(max(0, idx), self.turret_limits_group)
        if building_mode and hasattr(self, "buildings_tab_index"):
            for index in range(self.properties_tabs.count()):
                is_buildings = index == self.buildings_tab_index
                self.properties_tabs.setTabVisible(index, is_buildings)
                self.properties_tabs.setTabEnabled(index, is_buildings)
            if self.properties_tabs.currentIndex() != self.buildings_tab_index:
                self.properties_tabs.setCurrentIndex(self.buildings_tab_index)
            self._properties_tab_changed(self.buildings_tab_index)
        else:
            if hasattr(self, "buildings_tab_index"):
                leaving_buildings = (
                    self.properties_tabs.currentIndex() == self.buildings_tab_index
                    or self.building_bridge.view.isVisible()
                )
                for index in range(self.properties_tabs.count()):
                    if index != self.buildings_tab_index:
                        self.properties_tabs.setTabVisible(index, True)
                self.properties_tabs.setTabVisible(self.buildings_tab_index, False)
                self.properties_tabs.setTabEnabled(self.buildings_tab_index, False)
                if leaving_buildings:
                    self.properties_tabs.setCurrentIndex(self.collision_tab_index)
                    self._properties_tab_changed(self.collision_tab_index)
            for index in (self.collision_tab_index, self.collision_shape_tab_index,
                          self.fx_tab_index, self.wireframe_tab_index):
                self.properties_tabs.setTabEnabled(index, True)
            if self._is_laser_weapon():
                if self.properties_tabs.currentIndex() == self.collision_shape_tab_index:
                    self.properties_tabs.setCurrentIndex(self.collision_tab_index)
                self.properties_tabs.setTabEnabled(self.collision_shape_tab_index, False)
            if mortar:
                if self.properties_tabs.currentIndex() == self.wireframe_tab_index:
                    self.properties_tabs.setCurrentIndex(self.collision_tab_index)
                self.properties_tabs.setTabEnabled(self.wireframe_tab_index, False)
        self.properties_tabs.setTabToolTip(
            self.wireframe_tab_index,
            "Mortar weapons are only commanded: they have no HUD wireframe."
            if mortar else "")
        self.properties_tabs.setTabToolTip(
            self.collision_shape_tab_index,
            "Laser weapons use collision spheres, not collision shapes."
            if self._is_laser_weapon() else "")
        self.properties_tab_strip.refresh()
        if hasattr(self, "collision_shape_state_combo"):
            self.collision_shape_state_combo.setVisible(vehicle_mode)
            self.collision_shape_state_combo.setEnabled(vehicle_mode)
        self._sync_fire_area()

        cockpit_enabled = vehicle_mode and self.project.cockpit_camera_enabled
        self.cockpit_camera_button.setEnabled(vehicle_mode)
        self.cockpit_camera_button.setText(
            "Disable Cockpit Camera Offset" if cockpit_enabled
            else "Enable Cockpit Camera Offset")
        self.cockpit_controls.setVisible(cockpit_enabled)
        # The rows above changed: the Cockpit View height follows them.
        QTimer.singleShot(0, self._fit_cockpit_tab_height)
        self.cockpit_x_spin.setValue(self.project.cockpit_camera_offset_x)
        self.cockpit_y_spin.setValue(self.project.cockpit_camera_offset_y)
        self.cockpit_z_spin.setValue(self.project.cockpit_camera_offset_z)
        for spin in self.cockpit_camera_spins.values():
            spin.setEnabled(cockpit_enabled)
        self.reset_cockpit_button.setEnabled(
            cockpit_enabled and any(abs(value) > 1e-9 for value in (
                self.project.cockpit_camera_offset_x,
                self.project.cockpit_camera_offset_y,
                self.project.cockpit_camera_offset_z)))
        cockpit_current = (
            float(self.project.cockpit_camera_offset_x),
            float(self.project.cockpit_camera_offset_y),
            float(self.project.cockpit_camera_offset_z),
        )
        cockpit_source_available = (
            vehicle_mode and self._loaded_cockpit_camera_enabled)
        cockpit_matches_source = all(
            abs(a - b) < 1e-9 for a, b in zip(
                cockpit_current, self._loaded_cockpit_camera_offset))
        self.restore_script_cockpit_button.setEnabled(
            cockpit_enabled and cockpit_source_available
            and not cockpit_matches_source)
        if cockpit_source_available:
            source_x, source_y, source_z = self._loaded_cockpit_camera_offset
            self.restore_script_cockpit_button.setToolTip(
                "Restore the cockpit position read from the source script: "
                f"X {_number(source_x)}, Y {_number(source_y)}, "
                f"Z {_number(source_z)}.")
        else:
            self.restore_script_cockpit_button.setToolTip(
                "No cockpit_camera_offset_xyz coordinates were found in "
                "the last loaded or imported vehicle script.")
        cockpit_lines = [
            "cockpit_camera_offset_xyz = "
            f"{_number(self.project.cockpit_camera_offset_x)}|"
            f"{_number(self.project.cockpit_camera_offset_y)}|"
            f"{_number(self.project.cockpit_camera_offset_z)}",
        ]
        if not vehicle_mode:
            cockpit_lines = [
                "; Cockpit View is available only for vehicle definitions"]
        elif not cockpit_enabled:
            cockpit_lines = []
        self.cockpit_output.setText("\n".join(cockpit_lines))
        self.viewport.set_cockpit_camera_offset(
            self.project.cockpit_camera_offset_x,
            self.project.cockpit_camera_offset_y,
            self.project.cockpit_camera_offset_z)
        cockpit_active = self._is_cockpit_tab_active()
        self.viewport.set_cockpit_preview_active(cockpit_active)
        self.viewport.set_cockpit_unit_hidden(not cockpit_enabled)
        if hasattr(self, "cockpit_runtime_aspect_combo"):
            self.viewport.set_cockpit_runtime_aspect(
                self.cockpit_runtime_aspect_combo.currentData())
        self._sync_cockpit_preview_model()
        self.toolbar_view_preset_combo.setEnabled(not cockpit_active)
        self.reset_view_action.setEnabled(not cockpit_active)
        shape_tab_active = (
            self.properties_tabs.currentIndex()
            == self.collision_shape_tab_index)
        # Briefing, Icon Selector, Genesis and Buildings pages replace the viewport: nothing to move.
        briefing_active = self.properties_tabs.currentIndex() in (
            self.briefing_tab_index, self.icon_tab_index, self.genesis_tab_index,
            getattr(self, "buildings_tab_index", -1))
        self.transform_box.setVisible(
            not shape_tab_active and not briefing_active
            and self.properties_tabs.currentIndex() != self.ground_tab_index
            and self.properties_tabs.currentIndex() != self.wireframe_tab_index
            and not self._is_fx_tab_active()
            and self.properties_tabs.currentIndex() != self.fire_area_tab_index)
        self._sync_fx_preview()
        if self._fire_area_frame_pending and self._is_fire_area_tab_active():
            self._fire_area_frame_pending = False
            self._fire_area_frame(unit_only=True)

        self.ground_alignment_box.setVisible(vehicle_mode)
        self.overeof_check.setChecked(
            vehicle_mode and self.project.overeof_enabled)
        self.overeof_spin.setValue(self.project.overeof)
        self.overeof_spin.setEnabled(
            vehicle_mode and self.project.overeof_enabled)
        if vehicle_mode and self.properties_tabs.currentIndex() == self.ground_tab_index:
            self._sync_ground_preview()
        model_bounds, additive_only = self.viewport.ground_contact_bounds(
            self._ground_contact_owner())
        self.ground_profile.set_profile(
            model_bounds, vehicle_mode and self.project.overeof_enabled,
            self.project.overeof, additive_only=additive_only)
        self.suggest_overeof_button.setEnabled(
            vehicle_mode and model_bounds is not None)
        self.reset_overeof_button.setEnabled(
            vehicle_mode and (self.project.overeof_enabled
                              or abs(self.project.overeof) > 1e-9))
        self.fire_points_box.setVisible(vehicle_mode)
        self.add_fire_point_button.setEnabled(vehicle_mode)
        self.fire_x_spin.setValue(self.project.fire_x)
        self.fire_y_spin.setValue(self.project.fire_y)
        self.fire_z_spin.setValue(self.project.fire_z)
        num_weapons_min, num_weapons_max = _project_num_weapons_range(
            self.project)
        self.num_weapons_spin.setValue(
            max(0, min(255, num_weapons_min)))
        self.num_weapons_max_spin.setValue(
            max(0, min(255, num_weapons_max)))
        fire_controls_enabled = (
            vehicle_mode and self.project.fire_points_enabled)
        self.remove_fire_point_button.setEnabled(
            fire_controls_enabled and self._selected_fire_point >= 0)
        self.reset_fire_point_button.setEnabled(vehicle_mode)
        for widget in (
                self.fire_x_spin, self.fire_y_spin, self.fire_z_spin,
                self.num_weapons_spin, self.num_weapons_max_spin):
            widget.setEnabled(fire_controls_enabled)

        self.gun_points_box.setVisible(gun_mode)
        gun = self._selected_gun() if gun_mode else None
        displayed_scheme = (
            "sbact" if building_mode else
            gun.scheme if gun is not None else self._new_gun_point_scheme)
        building_scheme = self.gun_point_type_combo.findData("sbact")
        if building_mode and building_scheme < 0:
            self.gun_point_type_combo.addItem("Building (sbact_*)", "sbact")
        elif not building_mode and building_scheme >= 0:
            self.gun_point_type_combo.removeItem(building_scheme)
        scheme_index = self.gun_point_type_combo.findData(displayed_scheme)
        self.gun_point_type_combo.setCurrentIndex(
            scheme_index if scheme_index >= 0 else 1)
        self.gun_point_type_combo.setEnabled(vehicle_mode)
        flak_required = self._gun_point_requires_flak(displayed_scheme)
        flaks = self._sector_flak_vehicles() if flak_required else []
        self.add_gun_point_button.setEnabled(
            gun_mode and (not self._gun_point_requires_flak(
                "sbact" if building_mode else self._new_gun_point_scheme)
                or bool(self._sector_flak_vehicles())))
        self.gun_type_spin.setVisible(not flak_required)
        self.sector_flak_combo.setVisible(flak_required)
        with QSignalBlocker(self.sector_flak_combo):
            self.sector_flak_combo.clear()
            for obj in flaks:
                self.sector_flak_combo.addItem(
                    f"{obj.object_id} - {obj.name}", obj.object_id)
            self.sector_flak_combo.setCurrentIndex(
                self.sector_flak_combo.findData(gun.gun_type)
                if gun is not None else -1)
        self.sector_flak_combo.setEnabled(gun is not None and bool(flaks))
        self.remove_gun_point_button.setEnabled(gun is not None)
        self.reset_gun_point_button.setEnabled(
            gun is not None and gun.loaded_position is not None
            and gun.position != gun.loaded_position)
        self.zero_gun_point_button.setEnabled(
            gun is not None and gun.position != (0.0, 0.0, 0.0))
        self.reset_all_gun_points_button.setEnabled(gun_mode)
        referenced_vehicle = (
            self._resolve_referenced_turret_limits(int(gun.gun_type))
            if gun is not None
            else (self._selected_turret_limits() if self._is_self_gun_vehicle() else None))
        direction_index = None
        self.gun_dir_y_label.setVisible(building_mode)
        self.gun_dir_spins["y"].setVisible(building_mode)
        for spin in self.gun_dir_spins.values():
            spin.setDecimals(2 if building_mode else 0)
            spin.setSingleStep(0.1 if building_mode else 1.0)
        if gun is None:
            self.gun_family_value.setText("No point selected")
            for spin in self.gun_point_spins.values():
                spin.setValue(0.0)
            for spin in self.gun_dir_spins.values():
                spin.setValue(0.0)
            self.gun_direction_slider.clear()
            self.gun_type_spin.setValue(0)
            self.gun_name_edit.clear()
            self.gun_name_edit.setReadOnly(True)
        else:
            family_text = (
                "Host Station legacy · robo_*" if gun.scheme == "robo"
                else "Generic vehicle · unit_*")
            self.gun_family_value.setText("Building · sbact_*" if building_mode else family_text)
            self.gun_point_spins["x"].setValue(gun.x)
            self.gun_point_spins["y"].setValue(gun.y)
            self.gun_point_spins["z"].setValue(gun.z)
            self.gun_dir_spins["x"].setValue(gun.dir_x)
            self.gun_dir_spins["y"].setValue(gun.dir_y)
            self.gun_dir_spins["z"].setValue(gun.dir_z)
            self.gun_direction_slider.set_direction(
                gun.dir_x, gun.dir_z, gun.dir_y)
            self.gun_type_spin.setValue(int(gun.gun_type))
            if referenced_vehicle is not None:
                self.gun_name_edit.setText(referenced_vehicle.source_name)
                self.gun_name_edit.setReadOnly(True)
                self.gun_name_edit.setToolTip(
                    f"Read-only script name of referenced Vehicle "
                    f"{int(gun.gun_type)}. The mount's "
                    "robo_gun_name / unit_gun_name is preserved unchanged.")
            else:
                self.gun_name_edit.setText(gun.name)
                self.gun_name_edit.setReadOnly(building_mode)
                self.gun_name_edit.setToolTip(
                    "Referenced Vehicle not found in the loaded script. "
                    "Edit robo_gun_name / unit_gun_name for this mount.")
        for widget in (
                *self.gun_point_spins.values(),
                *self.gun_dir_spins.values(),
                self.gun_direction_slider,
                self.gun_type_spin, self.gun_name_edit):
            widget.setEnabled(gun is not None)
        if building_mode:
            self.gun_name_edit.setToolTip("Name of the vehicle referenced by sbact_vehicle.")

        limits = referenced_vehicle
        mount_angles = gun.angle_overrides if gun is not None else {}
        if limits is not None and mount_angles:
            limits = limits.clone()
            for axis, value in mount_angles.items():
                setattr(limits, axis, value)
            limits.enabled = True
        limits_available = gun_mode and limits is not None and (gun is not None or self_gun)
        self.turret_limits_group.setTitle(
            "Turret Limits (this Gun Vehicle)" if self_gun
            else "Turret Limits (this mount)" if mount_angles
            else "Turret Limits (referenced Vehicle)")
        if gun is None and not self_gun:
            self.turret_limits_source.setText("Select a Gun Point")
        elif limits is None:
            vid = int(gun.gun_type) if gun is not None else self._active_script_id
            self.turret_limits_source.setText(
                f"Vehicle {vid} not found in game catalog or loaded script")
        else:
            suffix = f" - {limits.source_name}" if limits.source_name else ""
            self.turret_limits_source.setText(
                f"Vehicle {limits.vehicle_id}{suffix}")
        for axis in ("side", "up", "down"):
            value = (_clamp_gun_angle(axis, getattr(limits, axis))
                     if limits is not None else 0)
            self.turret_limit_spins[axis].setValue(value)
            self.turret_limit_sliders[axis].setValue(value)
            self.turret_limit_spins[axis].setEnabled(bool(limits_available))
            self.turret_limit_sliders[axis].setEnabled(bool(limits_available))
        if limits is None:
            limits_text = (
                "Load/import the script containing this Vehicle ID to edit "
                "its vanilla gun limits.")
        else:
            side_text = (
                "free 360 deg" if limits.side > GUN_FREE_SIDE_THRESHOLD
                else f"+/-{gun_angle_degrees(limits.side):.1f} deg")
            limits_text = (
                f"Effective: Side {side_text}; "
                f"Up {gun_angle_degrees(limits.up):.1f} deg; "
                f"Down {gun_angle_degrees(limits.down):.1f} deg.")
            if gun is not None and _normalized_vector3(gun.direction) is None:
                limits_text += " gun_dir is zero, so no oriented arc can be drawn."
        self.turret_limits_effective.setText(limits_text)

        sphere = self._selected_sphere()
        selected_sphere_entries = self._selected_sphere_entries()
        selected_sphere_count = len(selected_sphere_entries)
        fire_selected = (
            vehicle_mode and self.project.fire_points_enabled
            and 0 <= self._selected_fire_point
            < len(fire_point_positions(self.project)))
        gun_selected = gun is not None
        radius_enabled = bool(self._selected_spheres_with_common_radius())
        self.radius_slider.setEnabled(radius_enabled)
        self.radius_spin.setEnabled(radius_enabled)
        if selected_sphere_count > 1:
            radius_tip = (
                "Selected spheres have different radii. Select spheres with "
                "the same radius to edit them together."
                if not radius_enabled else
                "Edit the radius of all selected spheres together.")
            self.radius_slider.setToolTip(radius_tip)
            self.radius_spin.setToolTip(radius_tip)
        else:
            self.radius_slider.setToolTip("")
        active_tab = self.properties_tabs.currentIndex()
        cockpit_selected = self._is_cockpit_tab_selected()
        gizmo_enabled = False
        if cockpit_active:
            gizmo_enabled = True
        elif active_tab == self.collision_tab_index:
            spheres = self.project.spheres()
            gizmo_enabled = any(
                spheres[index].category != LEGACY
                for index in self._selected_sphere_indices()
                if 0 <= index < len(spheres))
        elif active_tab == self.fire_points_tab_index:
            gizmo_enabled = fire_selected
        elif active_tab == self.gun_points_tab_index:
            gizmo_enabled = gun_selected
        self.gizmo.setEnabled(gizmo_enabled)
        if cockpit_selected:
            self.transform_box.setTitle("Move Cockpit Camera")
            self.transform_box.setToolTip(
                "Move the OpenNeoUA cockpit camera in vehicle-local X/Y/Z after "
                "Cockpit Camera Offset is enabled. Left/Right = X, Up/Down = "
                "Z, Page Up/Page Down = Y. The camera keeps the vehicle's real "
                "orientation. Drag empty gizmo space to rotate only the "
                "control view.")
        else:
            self.transform_box.setToolTip(
                "Move the selected element from the active property tab. "
                "With the viewport focused: Left/Right move on X, Up/Down "
                "move on Z, and Page Up/Page Down move on Y. Drag empty "
                "gizmo space to rotate only the control view.")
            if active_tab == self.gun_points_tab_index:
                self.transform_box.setTitle("Move Gun Point")
            elif active_tab == self.fire_points_tab_index:
                self.transform_box.setTitle("Move Fire Point")
            else:
                self.transform_box.setTitle(
                    "Move Collision Spheres" if selected_sphere_count > 1
                    else "Move Collision Sphere")
        if sphere is None:
            if gun_selected:
                self.type_value.setText("Gun Point")
                self.index_value.setText(str(self._selected_gun_point))
                self.selected_element_label.setText(
                    f"Gun Point G{self._selected_gun_point + 1}")
            elif fire_selected:
                self.type_value.setText("Fire Point")
                self.index_value.setText(str(self._selected_fire_point))
                self.selected_element_label.setText(
                    f"Fire Point F{self._selected_fire_point + 1}")
            else:
                self.type_value.setText("None")
                self.index_value.setText("None")
                self.selected_element_label.setText("None")
            self.radius_spin.setValue(1.0)
            self.radius_slider.setValue(0)
            self.runtime_radius_value.clear()
            self.runtime_radius_value.hide()
            self.radius_spin.setToolTip("")
        else:
            if selected_sphere_count > 1:
                self.selected_element_label.setText(
                    f"{selected_sphere_count} Collision Spheres Selected")
                categories = {
                    candidate.category
                    for _index, candidate in selected_sphere_entries
                }
                self.type_value.setText(
                    TYPE_LABELS[next(iter(categories))]
                    if len(categories) == 1 else "Mixed")
                self.index_value.setText("Multiple")
            else:
                self.selected_element_label.setText(
                    self._sphere_display_name(
                        sphere, self._selected_compound_index()))
                self.type_value.setText(TYPE_LABELS[sphere.category])
                if sphere.category == LEGACY:
                    index_text = "Legacy"
                else:
                    compound_index = self._selected_compound_index()
                    index_text = (
                        str(compound_index)
                        if compound_index is not None else "None")
                self.index_value.setText(index_text)
            self.radius_spin.setDecimals(0 if any(
                candidate.category == LEGACY
                for _index, candidate in selected_sphere_entries) else 2)
            self.radius_spin.setValue(sphere.radius)
            self.radius_slider.setValue(
                self._radius_to_slider(sphere.radius))
            self.runtime_radius_value.clear()
            self.runtime_radius_value.hide()
            if sphere.category == LEGACY:
                # Compound spheres own the runtime extent: the explicit legacy
                # radius stays in the script but is not used at runtime.
                self.runtime_radius_value.setText(
                    "Runtime Radius: disabled by OpenNeoUA Collision"
                    if self.project.compound else
                    f"Runtime Radius: {_radius_number(sphere.radius)}")
                self.runtime_radius_value.hide()
            if selected_sphere_count == 1:
                self.radius_spin.setToolTip(
                    "OpenNeoUA Collision spheres override the legacy "
                    "radius for physical contacts." if (
                        sphere.category == LEGACY and self.project.compound)
                    else "")
        self._refresh_sphere_tree()
        if self.properties_tabs.currentIndex() == self.gun_points_tab_index:
            self._refresh_gun_point_tree()
        self._refresh_project_summary_menu()
        self.viewport.set_collision_spheres(
            self._preview_spheres(), self._selected,
            self._selected_sphere_indices())
        preview_offset_y = (
            -self.project.overeof
            if (vehicle_mode and self.project.overeof_enabled)
            else 0.0)
        authored_points = []
        points = []
        if vehicle_mode and self.project.fire_points_enabled:
            authored_points = fire_point_positions(self.project)
            points = [
                (x, y + preview_offset_y, z)
                for x, y, z in authored_points
            ]
        self._refresh_fire_point_tree(authored_points)
        self.viewport.set_fire_points(
            points, self._selected_fire_point,
            mirrored=(self._active_script_path is not None
                      and getattr(self, "_fire_point_mirrored", False)))
        gun_points = []
        gun_directions = []
        if gun_mode and self.project.gun_points_enabled:
            gun_points = [
                (point.x, point.y + preview_offset_y, point.z)
                for point in self.project.gun_points
            ]
            gun_directions = [
                (point.dir_x, point.dir_y, point.dir_z)
                for point in self.project.gun_points
            ]
        self.viewport.set_gun_points(
            gun_points, gun_directions, self._selected_gun_point,
            kinds=self._gun_point_kinds() if gun_points else None)
        self._sync_mounted_flak(gun_points, gun_directions)
        if gun is not None and limits is not None:
            self.viewport.set_turret_limits(
                (gun.x, gun.y + preview_offset_y, gun.z),
                gun.direction, limits)
        elif limits is not None and self._is_self_gun_vehicle():
            self.viewport.set_turret_limits(
                (0.0, preview_offset_y, 0.0),
                (0.0, 0.0, 1.0), limits)
        else:
            self.viewport.set_turret_limits((0.0, 0.0, 0.0),
                                            (0.0, 0.0, 1.0), None)
        self._sync_gizmo_camera()
        self.undo_action.setEnabled(bool(self._undo))
        self.redo_action.setEnabled(bool(self._redo))
        # Overwrite needs a linked definition and script values that differ from it.
        self.save_loaded_script_action.setEnabled(
            self._active_script_path is not None
            and self._active_script_id is not None
            and bool(self._changed_script_tabs()))
        self.add_legacy_action.setEnabled(self.project.legacy is None)
        self.add_legacy_button.setEnabled(self.project.legacy is None)
        compound_count = len(self.project.compound)
        compound_has_capacity = compound_count < UNIT_COLL_MAX_COUNT
        self.add_openneoua_action.setEnabled(compound_has_capacity)
        self.add_openneoua_collision_button.setEnabled(compound_has_capacity)
        self.collision_sphere_count_label.setText(
            f"OpenNeoUA Spheres: {compound_count} / {UNIT_COLL_MAX_COUNT}")
        selected_spheres = [
            sphere for _index, sphere in selected_sphere_entries
        ]
        compound_selected = [
            sphere for sphere in selected_spheres
            if sphere.category != LEGACY
        ]
        multi_selected = selected_sphere_count > 1
        duplicate_enabled = bool(compound_selected)
        self.duplicate_action.setEnabled(duplicate_enabled)
        self.duplicate_action.setText(
            "Duplicate Spheres" if multi_selected else "Duplicate Sphere")
        self.duplicate_sphere_button.setEnabled(duplicate_enabled)
        self.duplicate_sphere_button.setText(self.duplicate_action.text())
        self.delete_action.setEnabled(bool(selected_spheres))
        self.delete_action.setText(
            "Delete Spheres" if multi_selected else "Delete Sphere")
        self.delete_sphere_button.setEnabled(bool(selected_spheres))
        self.delete_sphere_button.setText(self.delete_action.text())
        self.change_type_button.setEnabled(bool(selected_spheres))
        self.change_type_button.setText(
            "Change Sphere Types" if multi_selected else "Change Sphere Type")
        self.change_type_button.setToolTip(
            "Choose which collision category the selected spheres should "
            "become." if multi_selected else
            "Choose exactly which collision category the selected sphere "
            "should become.")
        self.change_to_legacy_action.setEnabled(
            selected_sphere_count == 1
            and selected_spheres[0].category != LEGACY
            and self.project.legacy is None)
        self.change_to_openneoua_action.setEnabled(
            bool(selected_spheres)
            and any(
                sphere.category != OPENNEOUA
                for sphere in selected_spheres))
        mirror_enabled = bool(compound_selected)
        for action in (
                self.mirror_x_action, self.mirror_y_action,
                self.mirror_z_action):
            action.setEnabled(mirror_enabled)
        self.mirror_sphere_button.setEnabled(mirror_enabled)
        self.mirror_sphere_button.setText(
            "Mirror Selected Spheres" if multi_selected
            else "Mirror Selected Sphere")
        self.mirror_sphere_button.setToolTip(
            "Duplicate the selected compound spheres on the opposite side "
            "of the chosen model axis." if multi_selected else
            "Duplicate the selected compound sphere on the opposite side "
            "of the chosen model axis.")
        collisions_present = bool(self.project.spheres())
        self.select_all_spheres_button.setEnabled(collisions_present)
        visibility_entries = self._selected_sphere_entries()
        all_hidden = bool(visibility_entries) and all(
            not sphere.visible for _index, sphere in visibility_entries)
        self.hide_spheres_button.setEnabled(bool(visibility_entries))
        selected_visibility_plural = len(visibility_entries) > 1
        self.hide_spheres_button.setText(
            "Show Spheres" if all_hidden and selected_visibility_plural
            else "Show Sphere" if all_hidden
            else "Hide Spheres" if selected_visibility_plural
            else "Hide Sphere")
        all_spheres_hidden = collisions_present and all(
            not sphere.visible for sphere in self.project.spheres())
        self.hide_all_spheres_button.setEnabled(collisions_present)
        self.hide_all_spheres_button.setText(
            "Show All Spheres" if all_spheres_hidden
            else "Hide All Spheres")
        selected_indices = self._selected_sphere_indices()
        isolate_enabled = (
            len(self.project.spheres()) > 1
            and (self.project.sphere_isolation_active or bool(selected_indices)))
        self.isolate_sphere_button.setEnabled(isolate_enabled)
        self.isolate_sphere_button.setText(
            ("Unisolate Spheres" if len(selected_indices) > 1
             else "Unisolate Sphere")
            if self.project.sphere_isolation_active else
            ("Isolate Spheres" if len(selected_indices) > 1
             else "Isolate Sphere"))
        self.isolate_sphere_button.setToolTip(
            "Show only the selected collision spheres. Use Unisolate Spheres "
            "to show all spheres again." if len(selected_indices) > 1 else
            "Show only the selected collision sphere. Use Unisolate Sphere "
            "to show all spheres again.")
        generation_enabled = bool(
            self._collision_geometry_triangles_by_owner.get(
                self._current_owner, ()))
        self.generate_collision_spheres_button.setEnabled(generation_enabled)
        for action in self.generate_collision_sphere_actions.values():
            action.setEnabled(generation_enabled)
        self._sync_collision_generation_controls()
        self._sync_collision_shape_status()
        if self._is_building_bridge_active():
            can_undo = bool(self._building_undo)
            can_redo = bool(self._building_redo)
            self.undo_button.setEnabled(can_undo)
            self.redo_button.setEnabled(can_redo)
            self.toolbar_undo_button.setEnabled(can_undo)
            self.toolbar_redo_button.setEnabled(can_redo)
            self.save_loaded_script_action.setEnabled(
                self.building_bridge.has_changes())
        else:
            self.undo_button.setEnabled(bool(self._undo))
            self.redo_button.setEnabled(bool(self._redo))
            self.toolbar_undo_button.setEnabled(bool(self._undo))
            self.toolbar_redo_button.setEnabled(bool(self._redo))
        if hasattr(self, "reset_tab_button"):
            self.reset_tab_button.setEnabled(self._current_tab_has_changes())
        self._update_reset_view_controls()
        self._sync_workspace_overlay_visibility()
        del blockers
        self._syncing = False
        self.briefing_tab.sync()
        if self.briefing_preview.isVisible():
            self.briefing_preview.refresh()
        self.icon_tab.sync()
        self.genesis_panel.sync()

    def _validate_for_output(self) -> bool:
        errors, warnings = validate_project(
            self.project, self._model_bounds())
        if errors:
            QMessageBox.warning(
                self, "Collision validation failed", "\n".join(errors))
            return False
        if warnings:
            result = QMessageBox.warning(
                self, "Collision validation warnings",
                "\n".join(warnings) + "\n\nContinue?",
                QMessageBox.StandardButton.Yes
                | QMessageBox.StandardButton.No,
                QMessageBox.StandardButton.Yes)
            return result == QMessageBox.StandardButton.Yes
        return True

    def copy_output(self):
        if not self._validate_for_output():
            return
        QApplication.clipboard().setText(export_collision_text(self.project))
        self.statusBar().showMessage(
            "Collision output copied to clipboard.", 5000)
