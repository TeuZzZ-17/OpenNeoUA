"""Sector Editor view presets, state transitions, effect preview, animation playback and map icons."""

from __future__ import annotations

from PySide6.QtWidgets import QFileDialog, QMessageBox
from studio.rendering.asset_viewport import VIEW_PRESET_ANGLES
from .playback_scene import sector_transition_steps


class _SectorPlaybackMixin:
    def _change_view(self, index):
        name = self.view_preset.itemText(index)
        if name in VIEW_PRESET_ANGLES:
            self.view.set_camera_angles(*VIEW_PRESET_ANGLES[name])

    def _view_preset_choices(self):
        """View presets of the toolbar for the right-click menus: picking one moves the toolbar too."""
        names = [self.view_preset.itemText(i) for i in range(self.view_preset.count())]

        def pick(name):
            index = self.view_preset.findText(name)
            if index >= 0:
                self.view_preset.setCurrentIndex(index)
                self._change_view(index)

        return names, self.view_preset.currentText(), pick

    def _reset_active_view(self):
        self.view.frame_selection()

    def _state_view_changed(self, index):
        self._preview()
        self._load_sector_fields()
        self._refresh_map_icons()
        self._reload_play()
        self._follow_selected_model()

    def _follow_selected_model(self):
        """Definitions and Destruction effects follow the model of the selected cell.

        Unapplied edits in the form keep the current model (switching would ask to discard them).
        """
        if self.tabs.currentWidget() not in (getattr(self, "definitions_page", None),
                                             getattr(self, "effects_page", None)):
            return
        models = self._selected_cell_models()
        if not models or self._syncing or self._pending_model():
            return
        index = self.model_combo.findData(models[0])
        if index >= 0 and index != self.model_combo.currentIndex():
            self.model_combo.setCurrentIndex(index)

    def _start_transition(self, old_state, new_state, obj, family):
        """Explosions of the damage steps old_state -> new_state of the played cell (engine order)."""
        from .transition_fx import transition_simulation
        sector = self.document.sdf.sectors.get(self.current_sector)
        if sector is None or old_state == new_state:
            return
        steps = sector_transition_steps(self.document, self.current_sector, old_state, new_state)
        simulation = transition_simulation(steps)
        self._begin_effect_simulation(simulation, obj, family)

    def _preview_selected_effect(self, effect):
        from .transition_fx import transition_simulation
        if not self.play_button.isChecked():
            self.play_button.setChecked(True)
        if self.assets is None or self.view.lib is None:
            return
        family, obj = None, None
        sector = self.document.sdf.sectors.get(self.current_sector)
        if sector is not None and not sector.single and self.preview_mode.currentIndex() == 0:
            cell = min(self.selected_cells, default=4)
            effect_id, x, z, height = effect
            effect = (effect_id, x + (cell % 3 - 1) * 300, z - (1 - cell // 3) * 300, height)
        self._begin_effect_simulation(transition_simulation([[effect]]), obj, family)

    def _begin_effect_simulation(self, simulation, obj, family):
        from .transition_fx import required_vps
        from entity_designer.viewport import CollisionViewport
        if simulation is None:
            return
        if self.play_view is None:
            # Resource sampler only. Never inserted into the layout or shown.
            self.play_view = CollisionViewport(self)
            self.play_view.hide()
        vp_kids = self.assets.family.root_object.kids[0].kids
        owners = {vp: vp_kids[vp].owner_path for vp in required_vps(simulation)
                  if 0 <= vp < len(vp_kids)}
        self.play_view.set_fx_preview(active=True, owner_by_vp={},
            vp_source=lambda vp: (self.assets.family, owners[vp]) if vp in owners else None,
            required_vps=set(owners), show_unit=False)
        self._transition = [simulation, 0.0]
        if simulation.notes:
            self.statusBar().showMessage(" · ".join(dict.fromkeys(simulation.notes)), 8000)

    def _tick_transition(self, delta_ms=0.0):
        if self._transition is None or self.view.lib is None:
            return False
        simulation, time_ms = self._transition
        time_ms += delta_ms
        self._transition[1] = time_ms
        if time_ms > simulation.duration + 250.0:
            self._transition = None
            self.view.lib.effects, self.view.lib.sources = [], {}
            return True
        self.view.lib.sample_effects(self.play_view, simulation, time_ms)
        return False

    def _reload_play(self):
        if not getattr(self, "play_button", None) or self.document is None:
            return
        key = (self.current_sector, self.preview_mode.currentIndex(), self.state.currentIndex())
        previous = getattr(self, "_play_key", None)
        self._play_key = key
        self.step_button.setEnabled(self.view.lib is not None)
        if previous and previous[:2] == key[:2] and previous[2] != key[2] and self.play_button.isChecked():
            self._start_transition(previous[2], key[2], None, None)
        elif previous != key:
            self._transition = None

    def _step_animation(self):
        self._advance_animation(1000.0 / 30)

    def _advance_animation(self, delta_ms):
        if self.view.lib is None:
            return
        cleared = self._tick_transition(delta_ms)
        self.view.sample_animation(
            getattr(self.view, "animation_time_ms", 0.0) + delta_ms,
            force=cleared,
        )

    def _animation_tick(self):
        delta = self._animation_clock.restart() * self.speed_spin.value()
        if self.play_button.isChecked() and self.isVisible():
            self._pending_animation_ms = getattr(self, "_pending_animation_ms", 0.0) + delta
            # Let an asynchronous software frame finish before invalidating it.
            # Otherwise continuous playback can discard every frame on slower PCs.
            if self.view._software_fallback and self.view._job is not None:
                return
            delta, self._pending_animation_ms = self._pending_animation_ms, 0.0
            self._advance_animation(delta)

    def _toggle_play(self, playing):
        self._animation_clock.restart()
        self._pending_animation_ms = 0.0
        if playing:
            self._animation_timer.start()
        else:
            self._animation_timer.stop()
        if hasattr(self.view, "set_particle_fx_playing"):
            self.view.set_particle_fx_playing(playing)
        self._reload_play()

    def _refresh_map_icons(self):
        self._update_overwrite_sector_action()
        if self.document is not None and hasattr(self, "map_icon_preview"):
            self.map_icon_preview.show_sector(self.document, self.current_sector, self.state.currentIndex())
        if self.document is not None and hasattr(self, "symbol_preview"):
            self.symbol_preview.set_sector(self.document, self.current_sector, self.state.currentIndex())

    def _selected_cell_models(self):
        sector = self.document.sdf.sectors.get(self.current_sector) if self.document else None
        if sector is None:
            return []
        cells = [4] if sector.single else sorted(self.selected_cells)
        return sorted({self.document.sdf.buildings[sector.subsects[0 if sector.single else c]]
                       .state(self.state.currentIndex()) for c in cells})

    def generate_map_icons(self):
        if self.document is None or self.current_sector not in self.document.sdf.sectors:
            return
        try:
            count = self.document.generate_map_icons(self.current_sector, replace_existing=True)
        except (OSError, ValueError, RuntimeError) as exc:
            QMessageBox.warning(self, "Cannot generate map icons", str(exc))
            return
        self.statusBar().showMessage(
            f"{count} icon set(s) generated." if count else
            "No own models in this sector: set models keep their vanilla map symbol.", 6000)
        self._refresh_map_icons()

    def _choose_icons(self, title):
        files, _ = QFileDialog.getOpenFileNames(self, title, str(self.document.sectors_folder()),
                                                "Map icons (*.png *.svg)")
        return files

    def load_cell_icons(self):
        models = self._selected_cell_models()
        if not models:
            self.statusBar().showMessage("Select the cells first.", 5000)
            return
        files = self._choose_icons("Load cell icon")
        if not files:
            return
        try:
            for mid in models:
                self.document.set_map_icon("model", mid, files)
        except ValueError as exc:
            QMessageBox.warning(self, "Cannot load map icon", str(exc))
        self._refresh_map_icons()

    def load_sector_icon(self):
        if self.document is None or self.current_sector not in self.document.sdf.sectors:
            return
        files = self._choose_icons("Load sector icon")
        if not files:
            return
        try:
            self.document.set_map_icon("sector", self.current_sector, files)
        except ValueError as exc:
            QMessageBox.warning(self, "Cannot load map icon", str(exc))
        self._refresh_map_icons()

    def clear_map_icons(self):
        if self.document is None:
            return
        for mid in self._selected_cell_models():
            self.document.set_map_icon("model", mid, ())
        self.document.set_map_icon("sector", self.current_sector, ())
        self._refresh_map_icons()
