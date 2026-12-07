"""Buildings tab integration mixin for SectorEditorWindow."""

from __future__ import annotations

from copy import deepcopy

from PySide6.QtGui import QIcon, QPixmap
from PySide6.QtWidgets import QMessageBox

from map_editor import bootstrap
from map_editor.core.building_defs import BuildingDef, GunMount
from map_editor.render.sector_sprite import rasterize_sprite, sprite_input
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
        icons = self._render_building_icons()
        self.building_browser.set_buildings(self._building_records, icons=icons, select_id=select_id)
        if not self._building_records:
            self._building_original_id = None
            self.building_editor.load_record(None)
            self.view.set_flak_mounts([], -1)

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
        )

    def _render_building_icons(self) -> dict[int, QIcon]:
        icons: dict[int, QIcon] = {}
        library = getattr(self, "library", None)
        if library is None:
            return icons
        sec_cache: dict[tuple[int, int], QIcon] = {}
        for bid, rec in self._building_records.items():
            # Ensure library knows this building definition so building_preview includes flaks & tint
            if hasattr(library, "buildings") and bid not in library.buildings:
                library.buildings[bid] = self._record_to_building_def(rec)
            icon = self._render_single_building_icon(library, bid, rec.sec_type, sec_cache)
            if icon is not None:
                icons[bid] = icon
        return icons

    def _render_single_building_icon(self, library, bid: int, sec_num: int,
                                     sec_cache: dict[tuple[int, int], QIcon]) -> QIcon | None:
        try:
            if hasattr(self.view, "render_icon"):
                sprite = self.view.render_icon(
                    library, sec_num, 1.0, building_id=bid, target_size=96, yaw=-0.65, pitch=0.58
                )
                if sprite is not None and sprite.image is not None:
                    return QIcon(QPixmap.fromImage(sprite.image))
        except Exception:
            pass
        key = (bid, sec_num)
        if key in sec_cache:
            return sec_cache[key]
        try:
            mesh = library.building_preview(bid) if hasattr(library, "building_preview") and bid in getattr(library, "buildings", {}) else library.mesh(sec_num)
            if mesh is None or not mesh.faces:
                return None
            data = sprite_input(library, mesh, -0.65, 0.58, 0.13, fast=True, fit=True, target_size=96)
            sprite = rasterize_sprite(data, library.tables, 1.0)
            if sprite is None or sprite.image is None:
                return None
            icon = QIcon(QPixmap.fromImage(sprite.image))
            sec_cache[key] = icon
            return icon
        except Exception:
            return None

    def _refresh_buildings_for_active_set(self) -> None:
        """Called whenever the active Set or document changes."""
        if not hasattr(self, "building_browser"):
            return
        self._refresh_building_sector_choices()
        if not self._building_records:
            return
        icons = self._render_building_icons()
        for bid, icon in icons.items():
            self.building_browser.update_icon(bid, icon)
        if self._is_buildings_tab_active():
            self._preview_current_building()

    def _is_buildings_tab_active(self) -> bool:
        return hasattr(self, "buildings_page") and self.tabs.currentWidget() is self.buildings_page

    def _sync_buildings_tab_state(self) -> None:
        active = self._is_buildings_tab_active()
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
        rec = self._building_records.get(building_id)
        self._building_original_id = building_id if rec is not None else None
        self.building_editor.load_record(rec)
        if self._is_buildings_tab_active():
            self._preview_current_building()

    def _on_building_edited(self) -> None:
        if self._is_buildings_tab_active():
            self._preview_current_building()

    def _flak_limits_for_selected(self, rec: BuildingRecord, selected_idx: int):
        if not (0 <= selected_idx < len(rec.guns)):
            return None
        gun = rec.guns[selected_idx]
        vinfo = self._building_vehicle_catalog.get(gun.vehicle)
        side = vinfo.gun_side_angle if vinfo and vinfo.gun_side_angle > 0 else 180.0
        up = vinfo.gun_up_angle if vinfo and vinfo.gun_up_angle > 0 else 45.0
        down = vinfo.gun_down_angle if vinfo and vinfo.gun_down_angle > 0 else 15.0
        return (gun.pos, gun.direction, side, up, down)

    def _preview_current_building(self) -> None:
        rec = self.building_editor.collect_record()
        if rec is None:
            self.view.set_flak_mounts([], -1)
            return
        if getattr(self, "document", None) is not None and rec.sec_type in self.document.sdf.sectors:
            if self.current_sector != rec.sec_type:
                self.current_sector = rec.sec_type
                self._preview(reset=False)
        # Render real 3D building + mounted flak models via shared SectorMeshLibrary.building_preview
        library = getattr(self, "library", None)
        if library is not None and hasattr(library, "building_preview"):
            try:
                library.buildings[rec.id] = self._record_to_building_def(rec)
                if hasattr(library, "_building_cache"):
                    library._building_cache.pop(rec.id, None)
                mesh = library.building_preview(rec.id)
                if mesh is not None and mesh.faces:
                    self.view.set_library(PreviewLibrary(library, state=self.state.currentIndex(), mesh_override=mesh))
            except Exception:
                pass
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
        self._preview_current_building()

    def _on_flak_placement_toggled(self, active: bool) -> None:
        self.view.set_flak_placement_mode(active)
        if active:
            self.statusBar().showMessage("Click on the building in the 3D viewport to place the selected flak.", 5000)

    def _on_flak_position_picked(self, x: float, y: float, z: float) -> None:
        self.building_editor.set_selected_flak_position(x, y, z)
        self._preview_current_building()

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
        icons = self._render_building_icons()
        self.building_browser.set_buildings(self._building_records, icons=icons, select_id=next_id)
        self.building_editor.load_record(rec)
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
        icons = self._render_building_icons()
        self.building_browser.set_buildings(self._building_records, icons=icons, select_id=next_id)
        self.building_editor.load_record(dup)
        self._preview_current_building()

    def _revert_building(self) -> None:
        bid = self.building_browser.current_building_id()
        if bid is not None and bid in self._building_records:
            self.building_editor.load_record(self._building_records[bid])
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
