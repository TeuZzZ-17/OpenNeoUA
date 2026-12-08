"""Buildings tab integration mixin for SectorEditorWindow."""

from __future__ import annotations

from copy import deepcopy

from PySide6.QtWidgets import QMessageBox

from map_editor import bootstrap
from map_editor.core.building_defs import BuildingDef, DecorationVisual, GunMount
from studio.exchange.portable import find_existing_path
from .building_store import (
    BuildingRecord,
    VehicleInfo,
    delete_building,
    load_buildings,
    load_vehicle_catalog,
    save_building,
)
from .viewport import PreviewLibrary


class _SectorBuildingsMixin:
    """Connects the Buildings browser, Buildings tab editor, and 3D flak overlay."""

    def _init_buildings_state(self) -> None:
        self._building_records: dict[int, BuildingRecord] = {}
        self._building_default_source: str = ""
        self._building_original_id: int | None = None
        self._building_vehicle_catalog: dict[int, VehicleInfo] = {}
        self._building_scripts_dir = None

    def _scripts_dir(self):
        try:
            data_dir = bootstrap.game_data_dir()
        except (OSError, RuntimeError):
            return None
        if data_dir is None:
            return None
        return find_existing_path(data_dir, "Scripts") or (data_dir / "Scripts")

    def _reload_buildings_catalog(self, select_id: int | None = None) -> None:
        scripts = self._scripts_dir()
        self._building_scripts_dir = scripts
        try:
            data_dir = bootstrap.game_data_dir()
        except (OSError, RuntimeError):
            data_dir = None
        self.building_editor.set_game_data_dir(data_dir)
        if scripts is not None and scripts.is_dir():
            self._building_records, self._building_default_source = load_buildings(scripts)
            self._building_vehicle_catalog = load_vehicle_catalog(scripts)
        else:
            self._building_records = {}
            self._building_default_source = ""
            self._building_vehicle_catalog = {}
        choices = sorted(
            ((v.id, v.display_name, v.is_gun) for v in self._building_vehicle_catalog.values()),
            key=lambda item: (not item[2], item[0]),
        )
        self.building_editor.set_vehicle_choices(choices)
        self._refresh_building_sector_choices()
        self._show_building_records(select_id)
        if not self._building_records:
            self._building_original_id = None
            self.building_editor.load_record(None)
            self.view.set_flak_mounts([], -1)
        self._update_overwrite_building_action()

    def _refresh_building_sector_choices(self) -> None:
        if getattr(self, "document", None) is None:
            self.building_editor.set_sector_choices([(i, "") for i in range(256)])
            return
        sdf = self.document.sdf
        choices = []
        for num in range(256):
            sec = sdf.sectors.get(num)
            label = sec.comment if sec is not None else "free"
            choices.append((num, label))
        self.building_editor.set_sector_choices(choices)

    def _record_to_building_def(self, rec: BuildingRecord) -> BuildingDef:
        known = getattr(getattr(self, "library", None), "buildings", {}).get(rec.id)
        return BuildingDef(
            id=rec.id,
            name=rec.display_name,
            model=rec.model,
            sec_type=rec.sec_type,
            sector_file=rec.sector_file,
            power=rec.power,
            energy=rec.energy,
            production_cost=rec.production_cost,
            building_time=rec.building_time,
            description=rec.building_description,
            script_class=rec.model,
            type_icon=rec.type_icon,
            source=rec.source,
            guns=[GunMount(vehicle=g.vehicle, pos=g.pos, direction=g.direction) for g in rec.guns],
            enabled_factions=set(rec.enabled_factions),
            tint=rec.tint,
            decoration=known.decoration if known is not None else DecorationVisual(),
        )

    def _sync_library_buildings(self) -> None:
        """Let the shared mesh library draw unsaved (new or duplicated) records too."""
        library = getattr(self, "library", None)
        if library is not None:
            for bid, rec in self._building_records.items():
                if bid not in library.buildings:
                    library.set_building_definition(self._record_to_building_def(rec))

    def _show_building_records(self, select_id: int | None = None) -> None:
        """List the records; their cards are drawn lazily by the shared card previews."""
        self._sync_library_buildings()
        self.building_browser.set_buildings(self._building_records, select_id=select_id)
        self.preview_timer.start()

    def _refresh_buildings_for_active_set(self) -> None:
        """Called whenever the active Set or document changes."""
        if not hasattr(self, "building_browser"):
            return
        self._refresh_building_sector_choices()
        if not self._building_records:
            return
        self._sync_library_buildings()
        self.preview_timer.start()
        if self._is_buildings_tab_active():
            self._preview_current_building()

    def _is_buildings_tab_active(self) -> bool:
        return hasattr(self, "buildings_page") and self.tabs.currentWidget() is self.buildings_page

    def _sync_buildings_tab_state(self) -> None:
        active = self._is_buildings_tab_active()
        self.view.set_building_mode(active)
        if hasattr(self, "left_stack"):
            self.left_stack.setCurrentIndex(1 if active else 0)
        if active:
            if not self._building_records:
                self._reload_buildings_catalog()
            else:
                self._refresh_building_sector_choices()
            self._preview_current_building()
        else:
            self.view.set_flak_mounts([], -1)
            self.view.set_flak_placement_mode(False)
            if hasattr(self, "building_editor") and self.building_editor.place_flak_btn.isChecked():
                self.building_editor.place_flak_btn.setChecked(False)
            self._preview(reset=False)

    def _switch_to_sectors_browser(self) -> None:
        if hasattr(self, "left_stack"):
            self.left_stack.setCurrentIndex(0)

    def _on_building_selected(self, building_id: int) -> None:
        # Unsaved edits are dropped on selection: the previous card returns to its saved record.
        previous = self._building_records.get(self._building_original_id)
        library = getattr(self, "library", None)
        if previous is not None and library is not None and previous.id != building_id:
            library.set_building_definition(self._record_to_building_def(previous))
            self.preview_timer.start()
        rec = self._building_records.get(building_id)
        self._building_original_id = building_id if rec is not None else None
        self.building_editor.load_record(rec)
        self._update_overwrite_building_action()
        if self._is_buildings_tab_active():
            self._preview_current_building()

    def _on_building_edited(self) -> None:
        self._update_overwrite_building_action()
        if self._is_buildings_tab_active():
            self._preview_current_building()

    def _building_has_changes(self) -> bool:
        """True for a new or duplicated building, or when the editor differs from the saved record."""
        editor = getattr(self, "building_editor", None)
        rec = editor.collect_record() if editor is not None else None
        if rec is None:
            return False
        saved = self._building_records.get(self._building_original_id)
        return self._building_original_id is None or saved is None or rec != saved

    def _update_overwrite_building_action(self) -> None:
        dirty = self._building_has_changes()
        action = getattr(self, "actions", {}).get("overwrite_building")
        if action is not None:
            action.setEnabled(dirty)
        editor = getattr(self, "building_editor", None)
        if editor is not None:
            editor.revert_btn.setEnabled(dirty and self._building_original_id is not None)

    def _flak_limits_for_selected(self, rec: BuildingRecord, selected_idx: int):
        """Turret limits in engine units (1000 = 1 radian); missing keys are 0 like the engine."""
        if not (0 <= selected_idx < len(rec.guns)):
            return None
        gun = rec.guns[selected_idx]
        vinfo = self._building_vehicle_catalog.get(gun.vehicle)
        if vinfo is None:
            return None
        side, up, down = vinfo.gun_side_angle, vinfo.gun_up_angle, vinfo.gun_down_angle
        if max(side, up, down) <= 0:
            return None  # fixed turret: the facing line already shows where it aims
        radius = 160.0
        library = getattr(self, "library", None)
        if library is not None:
            try:
                bounds = library.vehicle_mesh(gun.vehicle).bounds
                radius = max(radius, 0.75 * max(bounds[3] - bounds[0], bounds[5] - bounds[2]))
            except (OSError, ValueError, RuntimeError, IndexError):
                pass
        return (gun.pos, gun.direction, side, up, down, radius)

    def _preview_current_building(self) -> None:
        rec = self.building_editor.collect_record()
        if (rec is not None and getattr(self, "document", None) is not None
                and rec.sec_type in self.document.sdf.sectors and self.current_sector != rec.sec_type):
            self.current_sector = rec.sec_type
            self._preview(reset=False)  # ends in _show_building_preview
            return
        self._show_building_preview(rec)

    def _show_building_preview(self, rec: BuildingRecord | None = None) -> None:
        """Draw the edited building with its mounted turret models and the flak markers."""
        rec = rec or self.building_editor.collect_record()
        if rec is None:
            self.view.set_flak_mounts([], -1)
            return
        library = getattr(self, "library", None)
        if library is not None:
            library.set_building_definition(self._record_to_building_def(rec))
            try:
                mesh = library.building_preview(rec.id)
            except (OSError, ValueError, RuntimeError, IndexError):
                mesh = None
            if mesh is not None and mesh.faces:
                self.view.set_library(PreviewLibrary(library, state=self.state.currentIndex(), mesh_override=mesh))
        sel = self.building_editor.selected_flak_index()
        limits = self._flak_limits_for_selected(rec, sel)
        kinds = [
            "radar" if rec.model.casefold() == "radar" and not (
                self._building_vehicle_catalog.get(g.vehicle) and self._building_vehicle_catalog[g.vehicle].is_gun
            ) else "gun"
            for g in rec.guns
        ]
        show_arc = self.building_editor.show_arc_check.isChecked()
        self.view.set_flak_mounts(rec.guns, sel, limits=limits, kinds=kinds, show_arc=show_arc)
        self._sync_flak_gizmo_camera()
        self._update_preview_status()

    def _sync_flak_gizmo_camera(self) -> None:
        if self._is_buildings_tab_active():
            self.building_editor.flak_gizmo.set_camera_orientation(self.view.camera.yaw, self.view.camera.pitch)

    def _on_flak_selection_changed(self, row: int) -> None:
        if self._is_buildings_tab_active():
            self._preview_current_building()

    def _on_flak_picked_in_viewport(self, row: int) -> None:
        if 0 <= row < self.building_editor.flak_list.count():
            self.building_editor.flak_list.setCurrentRow(row)

    def _on_flak_nudged_in_viewport(self, dx: float, dy: float, dz: float) -> None:
        rec = self.building_editor.collect_record()
        row = self.building_editor.selected_flak_index()
        if rec is None or not (0 <= row < len(rec.guns)):
            return
        px, py, pz = rec.guns[row].pos
        self.building_editor.set_selected_flak_position(round(px + dx, 1), round(py + dy, 1), round(pz + dz, 1))

    def _on_flak_placement_toggled(self, active: bool) -> None:
        self.view.set_flak_placement_mode(active)
        if active:
            self.statusBar().showMessage("Click on the building in the 3D viewport to place the selected flak.", 5000)

    def _on_flak_position_picked(self, x: float, y: float, z: float) -> None:
        self.building_editor.set_selected_flak_position(x, y, z)

    def _use_active_sector_for_building(self) -> None:
        if getattr(self, "current_sector", None) is not None:
            self.building_editor.set_sec_type(int(self.current_sector))

    def _new_building(self) -> None:
        next_id = (max(self._building_records) + 1) if self._building_records else 1
        sec_num = int(self.current_sector) if getattr(self, "current_sector", None) is not None else 0
        rec = BuildingRecord(
            id=next_id,
            source=self._building_default_source,
            name=f"New_Building_{next_id}",
            model="building",
            sec_type=sec_num,
            enabled_factions=[1],
            energy=50000,
        )
        self._building_records[next_id] = rec
        self._building_original_id = None
        self._show_building_records(next_id)
        self.building_editor.load_record(rec)
        self._update_overwrite_building_action()
        self._preview_current_building()

    def _duplicate_building(self) -> None:
        cur = self.building_editor.collect_record()
        if cur is None:
            return
        next_id = max(self._building_records) + 1
        dup = deepcopy(cur)
        dup.id = next_id
        dup.name = f"{dup.name}_Copy" if dup.name else f"Building_{next_id}"
        if not dup.source:
            dup.source = self._building_default_source
        self._building_records[next_id] = dup
        self._building_original_id = None
        self._show_building_records(next_id)
        self.building_editor.load_record(dup)
        self._update_overwrite_building_action()
        self._preview_current_building()

    def _revert_building(self) -> None:
        bid = self.building_browser.current_building_id()
        if bid is not None and bid in self._building_records:
            self.building_editor.load_record(self._building_records[bid])
            self._update_overwrite_building_action()
            self._preview_current_building()

    def _save_current_building(self) -> None:
        rec = self.building_editor.collect_record()
        if rec is None:
            return
        scripts = self._scripts_dir()
        if scripts is None or not scripts.is_dir():
            QMessageBox.warning(self, "Save building", "No Data/Scripts folder found in the active installation.")
            return
        if not rec.source:
            rec.source = self._building_default_source
        if not rec.source:
            QMessageBox.warning(
                self, "Save building",
                "No existing building script file was found in Data/Scripts."
            )
            return
        try:
            saved_path = save_building(scripts, rec, original_id=self._building_original_id)
        except Exception as exc:
            QMessageBox.warning(self, "Save building", str(exc))
            return
        self.statusBar().showMessage(f"Saved building {rec.id} to {saved_path.name}.", 5000)
        self._reload_buildings_catalog(select_id=rec.id)

    def _delete_current_building(self) -> None:
        bid = self.building_browser.current_building_id()
        rec = self._building_records.get(bid) if bid is not None else None
        if rec is None:
            return
        reply = QMessageBox.question(
            self, "Delete building",
            f"Remove new_building {rec.id} ({rec.display_name}) from {rec.source or 'script'}?",
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
        )
        if reply != QMessageBox.StandardButton.Yes:
            return
        scripts = self._scripts_dir()
        if scripts is not None and rec.source:
            try:
                delete_building(scripts, rec)
            except ValueError:
                pass
            except Exception as exc:
                QMessageBox.warning(self, "Delete building", str(exc))
                return
        self._reload_buildings_catalog()
