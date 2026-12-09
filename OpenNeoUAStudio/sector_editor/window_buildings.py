"""Buildings tab integration mixin for SectorEditorWindow."""

from __future__ import annotations

from copy import deepcopy
from dataclasses import replace

from PySide6.QtCore import QObject, QTimer
from PySide6.QtWidgets import QDialog, QMessageBox

from map_editor import bootstrap
from map_editor.core.building_defs import BuildingDef, DecorationVisual, GunMount
from studio.exchange.portable import find_existing_path
from .building_dialogs import (
    NewBuildingDialog,
    OverwriteBuildingDialog,
    normalize_gun_subtype,
)
from .building_store import (
    MAX_BUILDING_ID,
    BuildingRecord,
    VehicleInfo,
    delete_building,
    load_buildings,
    load_vehicle_catalog,
    suggest_free_building_id,
)
from map_editor.render.sector_mesh import SectorMesh
from .turret_support import check_turret, fall_warning_text, read_fall_tolerance, sector_collision_cells
from .viewport import PreviewLibrary


def flak_limits_for_gun(catalog, library, gun):
    """Turret limits for a single ``BuildingGun`` in engine units (1000 = 1 radian)."""
    if gun is None:
        return None
    vinfo = catalog.get(gun.vehicle)
    if vinfo is None:
        return None
    side, up, down = vinfo.gun_side_angle, vinfo.gun_up_angle, vinfo.gun_down_angle
    if max(side, up, down) <= 0:
        return None  # fixed turret: the facing line already shows where it aims
    radius = 160.0
    if library is not None:
        try:
            bounds = library.vehicle_mesh(gun.vehicle).bounds
            radius = max(radius, 0.75 * max(bounds[3] - bounds[0], bounds[5] - bounds[2]))
        except (OSError, ValueError, RuntimeError, IndexError):
            pass
    return (gun.pos, gun.direction, side, up, down, radius)


# Edits closer together than this (a drag, a typed word) become one undo step.
BUILDING_UNDO_PAUSE_MS = 400


class _SectorBuildingsMixin:
    """Connects the Buildings browser, Buildings tab editor, and 3D flak overlay."""

    def _init_buildings_state(self) -> None:
        self._building_records: dict[int, BuildingRecord] = {}
        self._building_default_source: str = ""
        self._building_original_id: int | None = None
        self._building_vehicle_catalog: dict[int, VehicleInfo] = {}
        self._building_scripts_dir = None
        self._building_mesh_key = None
        # Undo/Redo of the building editor: the state last written to the history, a short
        # pause groups a drag or a typed word into one step, and the lock stops replays
        # (undo, redo, selection) from being recorded again.
        self._building_undo_base: tuple[int | None, BuildingRecord] | None = None
        self._building_undo_lock = False
        self._building_force_reload = False
        self._unsaved_building_ids: set[int] = set()  # new/duplicated, in no script yet
        self._building_undo_timer = QTimer(self if isinstance(self, QObject) else None)
        self._building_undo_timer.setSingleShot(True)
        self._building_undo_timer.setInterval(BUILDING_UNDO_PAUSE_MS)
        self._building_undo_timer.timeout.connect(self._commit_building_undo)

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
        self.building_editor.set_scripts_dir(scripts)
        self._flak_collision_cache = None
        self._unsaved_building_ids.clear()  # every listed record now comes from a script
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
        self.building_editor.set_vehicle_catalog(self._building_vehicle_catalog)
        self.building_editor.set_vehicle_choices(choices)
        if hasattr(self.building_editor, "set_sector_library"):
            self.building_editor.set_sector_library(getattr(self, "library", None))
        self._refresh_building_sector_choices()
        self._building_force_reload = True
        try:
            self._show_building_records(select_id)
        finally:
            self._building_force_reload = False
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
        editor = getattr(self, "building_editor", None)
        if editor is not None and hasattr(editor, "set_sector_library"):
            editor.set_sector_library(library)
        if library is not None:
            for bid, rec in self._building_records.items():
                if bid not in library.buildings:
                    library.set_building_definition(self._record_to_building_def(rec))

    def _show_building_records(self, select_id: int | None = None) -> None:
        """List the records; their cards are drawn lazily by the shared card previews."""
        self._sync_library_buildings()
        if hasattr(self, "building_editor"):
            self.building_editor.set_used_records(self._building_records)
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
            self._building_mesh_key = None
            self.view.set_flak_mounts([], -1)
            self.view.set_flak_placement_mode(False)
            self.view.set_particle_fx((0.0, 0.0, 0.0), False)
            self.view.set_particle_fx_placement_mode(False)
            if hasattr(self, "building_editor"):
                self.building_editor.set_flak_placement(False)
                self.building_editor.set_pfx_placement(False)
            self._preview(reset=False)

    def _switch_to_sectors_browser(self) -> None:
        if hasattr(self, "left_stack"):
            self.left_stack.setCurrentIndex(0)

    def _shown_building_id(self) -> int | None:
        """ID of the building loaded in the editor as listed in the browser."""
        base = self._building_undo_base
        return base[1].id if base is not None else None

    def _on_building_selected(self, building_id: int) -> None:
        shown = self._shown_building_id()
        if building_id == shown and not self._building_force_reload and self._building_has_changes():
            return  # same building listed again (search, filter): keep the edits
        if (building_id != shown and not self._building_undo_lock
                and not self._guard_unsaved_building(f"Building {building_id} will be opened.")):
            if shown is not None:
                self.building_browser.select_building(shown)  # stay on the edited building
            return
        if building_id != shown and self.building_browser.current_building_id() != building_id:
            # Saving reloaded the list on the saved building: go on to the one asked for.
            self.building_browser.select_building(building_id)
        self._restore_saved_card(building_id)
        rec = self._building_records.get(building_id)
        # A new or duplicated building stays unsaved (Overwrite Building on) until written.
        saved = rec is not None and building_id not in self._unsaved_building_ids
        self._building_original_id = building_id if saved else None
        self._load_building_into_editor(rec)

    def _restore_saved_card(self, next_id: int | None) -> None:
        """The card of the building being left shows its saved record again."""
        previous = self._building_records.get(self._building_original_id)
        library = getattr(self, "library", None)
        if previous is not None and library is not None and previous.id != next_id:
            library.set_building_definition(self._record_to_building_def(previous))
            self.preview_timer.start()

    def _load_building_into_editor(self, rec: BuildingRecord | None) -> None:
        """Show ``rec`` in the editor; it becomes the starting point of the next undo step."""
        self._building_undo_timer.stop()
        self.building_editor.load_record(rec)
        current = self.building_editor.collect_record()
        self._building_undo_base = (self._building_original_id, deepcopy(current)) if current is not None else None
        self._update_overwrite_building_action()
        if self._is_buildings_tab_active():
            self._preview_current_building()

    def _on_building_edited(self) -> None:
        self._update_overwrite_building_action()
        if not self._building_undo_lock:
            self._building_undo_timer.start()  # one step once the edits pause
        if self._is_buildings_tab_active():
            self._preview_current_building()

    def _building_undo_label(self, before: BuildingRecord, after: BuildingRecord) -> str:
        if before.id != after.id:
            return f"Building {before.id} -> {after.id}"
        if before.guns != after.guns:
            if len(before.guns) != len(after.guns):
                return f"Flaks of building {after.id} ({len(before.guns)} -> {len(after.guns)})"
            return f"Flak edit on building {after.id}"
        if before.particle_fx != after.particle_fx:
            return f"Particle FX edit on building {after.id}"
        return f"Edit building {after.id}"

    def _commit_building_undo(self, label: str | None = None) -> None:
        """Write the editor changes since the last step as one undo step."""
        self._building_undo_timer.stop()
        document = getattr(self, "document", None)
        current = self.building_editor.collect_record() if hasattr(self, "building_editor") else None
        base = self._building_undo_base
        if current is None or base is None:
            return
        after = (self._building_original_id, deepcopy(current))
        if after == base:
            return
        self._building_undo_base = after
        if document is None:
            return
        document.record_outside_edit(
            label or self._building_undo_label(base[1], after[1]),
            lambda state=base: self._apply_building_state(state),
            lambda state=after: self._apply_building_state(state))
        self._update_undo_actions()

    def _flush_building_undo(self) -> None:
        """Undo/Redo pressed during the grouping pause: the pending edit is a step first."""
        if self._building_undo_timer.isActive():
            self._commit_building_undo()

    def _apply_building_state(self, state: tuple[int | None, BuildingRecord]) -> None:
        """Undo/redo target: show that building with that record, selecting it if needed."""
        original_id, record = state
        record = deepcopy(record)
        self._building_undo_lock = True
        try:
            if record.id not in self._building_records and original_id is None:
                # A new or duplicated building that was not saved comes back in the list.
                self._building_records[record.id] = deepcopy(record)
                self._unsaved_building_ids.add(record.id)
                self._show_building_records(record.id)
            self._restore_saved_card(record.id)
            self.building_browser.select_building(original_id if original_id is not None else record.id)
            self._building_original_id = original_id
            self._load_building_into_editor(record)
        finally:
            self._building_undo_lock = False

    def _guard_unsaved_building(self, reason: str = "") -> bool:
        """Ask to save unsaved building edits with Overwrite Building; False = cancelled."""
        if self._building_undo_lock or not hasattr(self, "building_editor"):
            return True
        self._flush_building_undo()
        if not self._building_has_changes():
            return True
        rec = self.building_editor.collect_record()
        name = rec.display_name if rec is not None else ""
        box = QMessageBox(
            QMessageBox.Icon.Warning, "Unsaved building",
            f"Building {rec.id} ({name}) has unsaved changes: flaks, sector and every other field.\n"
            + (f"{reason}\n" if reason else "")
            + "\nSave them now with Overwrite Building? Otherwise they are lost "
              "(Undo can still bring them back).",
            parent=self if hasattr(self, "winId") else None)
        save = box.addButton("Overwrite Building…", QMessageBox.ButtonRole.AcceptRole)
        discard = box.addButton("Discard", QMessageBox.ButtonRole.DestructiveRole)
        box.addButton(QMessageBox.StandardButton.Cancel)
        box.setDefaultButton(save)
        box.exec()
        clicked = box.clickedButton()
        if clicked is save:
            return self._save_current_building()
        return clicked is discard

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

    def _flak_limits_for_gun(self, gun):
        """Turret limits for a single ``BuildingGun`` in engine units (1000 = 1 radian)."""
        return flak_limits_for_gun(self._building_vehicle_catalog, getattr(self, "library", None), gun)

    def _flak_limits_for_selected(self, rec: BuildingRecord, selected_idx: int):
        """Turret limits in engine units (1000 = 1 radian); missing keys are 0 like the engine."""
        if not (0 <= selected_idx < len(rec.guns)):
            return None
        return flak_limits_for_gun(self._building_vehicle_catalog, getattr(self, "library", None), rec.guns[selected_idx])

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
            self._building_mesh_key = None
            self.view.set_flak_mounts([], -1)
            self.view.set_particle_fx((0.0, 0.0, 0.0), False)
            return
        full = rec
        if not self.building_editor.show_flaks_action.isChecked():
            rec = replace(rec, guns=[])  # Show Flaks off: no turret model, marker or gizmo
        state_idx = self.state.currentIndex()
        sel = self.building_editor.selected_flak_index()
        # While Place is active the selected turret is a grey ghost following the pointer.
        ghost = sel if self.view.flak_placement_mode and 0 <= sel < len(rec.guns) else -1
        mesh_key = (
            ghost,
            rec.id,
            state_idx,
            rec.sec_type,
            rec.sector_file,
            rec.tint,
            tuple(sorted(rec.particle_fx.items())),
            tuple((g.vehicle, g.pos, g.direction) for g in rec.guns),
        )
        library = getattr(self, "library", None)
        preview_lib = getattr(self.view.lib, "library", self.view.lib)
        needs_mesh = (
            mesh_key != self._building_mesh_key
            or not isinstance(preview_lib, PreviewLibrary)
            or preview_lib.mesh_override is None
        )
        if library is not None and needs_mesh:
            self._building_mesh_key = mesh_key
            definition = self._record_to_building_def(rec)
            ghost_guns = [definition.guns.pop(ghost)] if ghost >= 0 else []
            library.set_building_definition(definition)
            ghost_faces = []
            try:
                mesh = library.building_preview(rec.id)
                if ghost_guns:
                    ghost_mesh = library.with_mounts(SectorMesh(-1), guns=ghost_guns)
                    ghost_faces = [face for face, _ox, _oz in ghost_mesh.faces]
                    mesh = library.with_mounts(mesh, ghost_mesh)
            except (OSError, ValueError, RuntimeError, IndexError):
                mesh = None
            if ghost_guns or rec is not full:
                # Keep the shared library's definition complete for every other consumer.
                library.set_building_definition(self._record_to_building_def(full))
            if mesh is not None and mesh.faces:
                if not self.view.update_mesh_override(mesh, state=state_idx, ghost_faces=ghost_faces):
                    preview = PreviewLibrary(library, state=state_idx, mesh_override=mesh)
                    preview.mark_ghost(ghost_faces)
                    self.view.set_library(preview)
        sel_set = self.building_editor.selected_flak_indices() if hasattr(self.building_editor, "selected_flak_indices") else None
        limits = self._flak_limits_for_selected(rec, sel)
        kinds = [
            normalize_gun_subtype(self._building_vehicle_catalog.get(g.vehicle), rec.model)
            for g in rec.guns
        ]
        show_arc = self.building_editor.show_arc_check.isChecked()
        self.view.set_flak_mounts(
            rec.guns, sel, limits=limits, kinds=kinds, show_arc=show_arc, selected_set=sel_set
        )
        self.view.set_flak_warnings(self._flak_fall_warnings(rec))
        pfx_enabled = bool(full.particle_fx)
        pfx_pos = self.building_editor._parse_pfx_offset(full.particle_fx) if pfx_enabled else (0.0, 0.0, 0.0)
        pfx_sel = self.building_editor.pfx_list.currentRow() >= 0 and pfx_enabled
        self.view.set_particle_fx(pfx_pos, pfx_enabled, selected=pfx_sel, config=full.particle_fx)
        self._sync_flak_gizmo_camera()
        self._update_preview_status()

    def _gun_fall_tolerance(self) -> float:
        """``game.gun_fall_tolerance`` reach of the installed OpenNeoUA.ini, re-read when it changes."""
        try:
            data_dir = bootstrap.game_data_dir()
        except (OSError, RuntimeError):
            return 0.0
        ini = bootstrap.find_ci(data_dir, "OpenNeoUA.ini")
        try:
            stamp = (str(ini), ini.stat().st_mtime_ns) if ini is not None else (str(data_dir), None)
        except OSError:
            stamp = (str(ini), None)
        cache = getattr(self, "_gun_fall_tolerance_cache", None)
        if cache is None or cache[0] != stamp:
            cache = (stamp, read_fall_tolerance(data_dir))
            self._gun_fall_tolerance_cache = cache
        return cache[1]

    def _flak_fall_warnings(self, rec: BuildingRecord) -> dict[int, str]:
        """``{turret index: tooltip}`` of the turrets that lose their base once spawned."""
        library = getattr(self, "library", None)
        guns = [(i, g) for i, g in enumerate(rec.guns) if g.vehicle]
        if library is None or not guns:
            return {}
        key = (id(library), rec.sec_type, (rec.sector_file or "").casefold())
        cache = getattr(self, "_flak_collision_cache", None)
        if cache is None or cache[0] != key:
            try:
                collision = sector_collision_cells(library, rec.sec_type, rec.sector_file or "")
            except (OSError, ValueError, RuntimeError, IndexError):
                collision = None
            cache = (key, collision)
            self._flak_collision_cache = cache
        collision = cache[1]
        if collision is None:
            return {}  # unknown collision: no guess
        tolerance = self._gun_fall_tolerance()
        warnings = {}
        for index, gun in guns:
            info = self._building_vehicle_catalog.get(gun.vehicle)
            if info is None or not info.is_gun:
                continue  # only GUN actors (gun, module) check their base
            check = check_turret(collision, gun.pos, info.height, tolerance, info.gun_levitate)
            if check.falls:
                warnings[index] = fall_warning_text(index, check)
        return warnings

    def _sync_flak_gizmo_camera(self) -> None:
        if self._is_buildings_tab_active():
            self.building_editor.flak_gizmo.set_camera_orientation(self.view.camera.yaw, self.view.camera.pitch)
            self.building_editor.pfx_gizmo.set_camera_orientation(self.view.camera.yaw, self.view.camera.pitch)

    def _on_flak_selection_changed(self, row: int) -> None:
        if self._is_buildings_tab_active():
            self._preview_current_building()

    def _on_flak_picked_in_viewport(self, row: int) -> None:
        if 0 <= row < self.building_editor.flak_list.count():
            self.building_editor.flak_list.setCurrentRow(row)

    def _on_flaks_picked_in_viewport(self, rows: list[int]) -> None:
        if hasattr(self.building_editor, "select_flaks"):
            self.building_editor.select_flaks(rows)
            if self._is_buildings_tab_active():
                self._preview_current_building()

    def _on_flak_nudged_in_viewport(self, dx: float, dy: float, dz: float) -> None:
        rec = self.building_editor.collect_record()
        row = self.building_editor.selected_flak_index()
        if rec is None or not (0 <= row < len(rec.guns)):
            return
        px, py, pz = rec.guns[row].pos
        self.building_editor.set_selected_flak_position(round(px + dx, 1), round(py + dy, 1), round(pz + dz, 1))

    def _on_flak_direction_changed(self, dx: float, dy: float, dz: float) -> None:
        if hasattr(self.building_editor, "set_selected_flak_direction"):
            self.building_editor.set_selected_flak_direction(dx, dy, dz)

    def _on_flak_context_menu(self, hit_idx: int, global_pos) -> None:
        if hasattr(self.building_editor, "show_flak_context_menu"):
            self.building_editor.show_flak_context_menu(hit_idx, global_pos)

    def _on_flak_placement_toggled(self, active: bool) -> None:
        self.view.set_flak_placement_mode(active)
        if active:
            self.statusBar().showMessage("Click on the building in the 3D viewport to place the selected flak.", 5000)
        # Solid again when placement ends, grey while it runs.
        self._show_building_preview()

    def _on_flak_placed(self) -> None:
        self.building_editor.set_flak_placement(False)

    def _on_flak_position_picked(self, x: float, y: float, z: float) -> None:
        self.building_editor.set_selected_flak_position(x, y, z)

    def _on_pfx_placement_toggled(self, active: bool) -> None:
        self.view.set_particle_fx_placement_mode(active)
        if active:
            self.statusBar().showMessage("Click on the building in the 3D viewport to place the Particle FX.", 5000)

    def _on_pfx_placed(self) -> None:
        self.building_editor.set_pfx_placement(False)

    def _on_pfx_position_picked(self, x: float, y: float, z: float) -> None:
        self.building_editor.set_pfx_position(x, y, z)

    def _on_pfx_selected_in_view(self, selected: bool) -> None:
        self.building_editor.select_pfx(selected)

    def _new_building(self) -> None:
        if not self._guard_unsaved_building("A new building will be opened."):
            return
        sec_num = int(self.current_sector) if getattr(self, "current_sector", None) is not None else 0
        parent = self if hasattr(self, "winId") else None
        sectors = self.building_editor.sector_choices() if hasattr(self.building_editor, "sector_choices") else [(sec_num, "")]
        dlg = NewBuildingDialog(
            parent,
            self._building_records,
            sectors,
            default_sector=sec_num,
            default_source=self._building_default_source,
            library=getattr(self, "library", None),
            data_dir=getattr(self.building_editor, "_game_data_dir", None),
        )
        if dlg.exec() != QDialog.DialogCode.Accepted:
            return
        rec = dlg.build_record()
        self._open_unsaved_building(rec, f"New building {rec.id}")

    def _duplicate_building(self) -> None:
        cur = self.building_editor.collect_record()
        if cur is None:
            return
        next_id = suggest_free_building_id(self._building_records)
        if next_id is None:
            QMessageBox.warning(self, "Duplicate building", f"Every building slot (1-{MAX_BUILDING_ID}) is already used.")
            return
        dup = deepcopy(cur)
        dup.id = next_id
        dup.name = f"{dup.name}_Copy" if dup.name else f"Building_{next_id}"
        if not dup.source:
            dup.source = self._building_default_source
        self._open_unsaved_building(dup, f"Duplicate building {cur.id} -> {next_id}")

    def _open_unsaved_building(self, rec: BuildingRecord, label: str) -> None:
        """Show a new or duplicated building (not in any script yet) as one undo step."""
        self._flush_building_undo()
        before = self._building_undo_base
        self._building_records[rec.id] = rec
        self._unsaved_building_ids.add(rec.id)
        self._building_undo_lock = True
        try:
            self._restore_saved_card(rec.id)
            self._show_building_records(rec.id)
            self._building_original_id = None
            self._load_building_into_editor(rec)
        finally:
            self._building_undo_lock = False
        after = self._building_undo_base
        document = getattr(self, "document", None)
        if document is None or before is None or after is None:
            return
        document.record_outside_edit(
            label,
            lambda state=before, bid=rec.id: self._drop_unsaved_building(bid, state),
            lambda state=after: self._apply_building_state(state))
        self._update_undo_actions()

    def _drop_unsaved_building(self, building_id: int, state) -> None:
        """Undo of New/Duplicate: a building still in no script leaves the list again."""
        if building_id in self._unsaved_building_ids:
            self._unsaved_building_ids.discard(building_id)
            self._building_records.pop(building_id, None)
            if getattr(self, "library", None) is not None:
                self.library.buildings.pop(building_id, None)
            self._building_undo_lock = True
            try:
                self._building_original_id = None  # nothing saved to restore on its card
                self.building_browser.set_buildings(self._building_records, select_id=state[1].id)
            finally:
                self._building_undo_lock = False
        self._apply_building_state(state)

    def _revert_building(self) -> None:
        bid = self.building_browser.current_building_id()
        if bid is not None and bid in self._building_records:
            self._flush_building_undo()
            self.building_editor.load_record(self._building_records[bid])
            self._commit_building_undo(f"Revert building {bid}")  # undoable like any edit
            self._update_overwrite_building_action()
            self._preview_current_building()

    def _save_current_building(self) -> bool:
        """Overwrite Building: write the whole edited record; True once it is saved."""
        self._flush_building_undo()
        rec = self.building_editor.collect_record()
        if rec is None:
            return False
        scripts = self._scripts_dir()
        if scripts is None or not scripts.is_dir():
            QMessageBox.warning(self, "Save building", "No Data/Scripts folder found in the active installation.")
            return False
        if not rec.source:
            rec.source = self._building_default_source
        if not rec.source:
            QMessageBox.warning(
                self, "Save building",
                "No existing building script file was found in Data/Scripts."
            )
            return False
        parent = self if hasattr(self, "winId") else None
        try:
            dlg = OverwriteBuildingDialog(parent, scripts, rec, original_id=self._building_original_id)
        except Exception as exc:
            QMessageBox.warning(parent, "Save building", str(exc))
            return False
        if dlg.exec() != QDialog.DialogCode.Accepted or dlg.saved_path is None:
            return False
        self.statusBar().showMessage(f"Saved building {rec.id} to {dlg.saved_path.name}.", 5000)
        self._building_undo_lock = True
        try:
            self._reload_buildings_catalog(select_id=rec.id)
        finally:
            self._building_undo_lock = False
        return True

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
