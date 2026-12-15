"""Shared Buildings editor bridge reused by Sector Editor and Entity Designer.

Keeps ``BuildingEditorWidget`` and ``SectorViewport`` behavior in one place so
both workspaces edit ``new_building`` definitions with identical controls, 3D
flak/Particle-FX placement, fall warnings, and script-saving dialogs.
"""

from __future__ import annotations

from copy import deepcopy
from dataclasses import replace
from pathlib import Path

from PySide6.QtCore import QObject, Qt, QTimer, Signal
from PySide6.QtWidgets import QDialog, QMessageBox

from map_editor import bootstrap
from map_editor.core.building_defs import BuildingDef, DecorationVisual, GunMount
from map_editor.render.sector_mesh import SectorMesh, SectorMeshLibrary
from studio.assets.catalog import set_assets
from studio.exchange.portable import find_existing_path
from studio.rendering.asset_viewport import VIEW_PRESET_ANGLES
from studio.ui.tabs import TAB_COLORS
from studio.ui.widgets import ViewportWidthScrollArea

from .building_dialogs import OverwriteBuildingDialog, normalize_gun_subtype
from .building_store import (
    BuildingRecord,
    VehicleInfo,
    load_buildings,
    load_vehicle_catalog,
)
from .buildings_editor import BuildingEditorWidget
from .turret_support import (
    check_turret,
    fall_warning_text,
    read_fall_tolerance,
    sector_collision_cells,
)
from .viewport import PreviewLibrary, SectorViewport

# Yellow palette tab color of the Sector Editor's Buildings tab (slot 5).
BUILDING_TAB_COLOR = TAB_COLORS[5]

# Edits closer together than this (a drag, a typed word) become one undo step.
BUILDING_UNDO_PAUSE_MS = 400

# Sector damage states shown in the 3D building preview.
BUILDING_PREVIEW_STATES = (
    ("Normal", 0),
    ("Damaged", 1),
    ("Heavy", 2),
    ("Destroyed", 3),
)


def scroll_building_page(content: BuildingEditorWidget) -> ViewportWidthScrollArea:
    """Wrap ``BuildingEditorWidget`` in the same vertical-only scroll container as Sector Editor."""
    scroll = ViewportWidthScrollArea()
    scroll.setWidgetResizable(True)
    scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
    scroll.setWidget(content)
    return scroll


def game_scripts_dir() -> Path | None:
    """Active installation's ``Data/Scripts`` folder, or ``None`` if unavailable."""
    try:
        data_dir = bootstrap.game_data_dir()
    except (OSError, RuntimeError):
        return None
    if data_dir is None:
        return None
    return find_existing_path(data_dir, "Scripts") or (data_dir / "Scripts")


# Status bar / statusMessage text shown while a flak or Particle FX placement is pending.
FLAK_PLACEMENT_HINT = "Click on the building in the 3D viewport to place the selected flak."
PFX_PLACEMENT_HINT = "Click on the building in the 3D viewport to place the Particle FX."


def load_building_catalog(
    scripts_dir: Path | None,
) -> tuple[dict[int, BuildingRecord], str, dict[int, VehicleInfo]]:
    """``(records, default_source, vehicle_catalog)`` from ``scripts_dir``; empty when absent."""
    if scripts_dir is not None and scripts_dir.is_dir():
        records, default_source = load_buildings(scripts_dir)
        vehicle_catalog = load_vehicle_catalog(scripts_dir)
    else:
        records, default_source, vehicle_catalog = {}, "", {}
    return records, default_source, vehicle_catalog


def vehicle_choices_for_catalog(vehicle_catalog: dict[int, VehicleInfo]) -> list[tuple[int, str, bool]]:
    """``(id, display_name, is_gun)`` for the Add Flak combo: guns/modules first, then by ID."""
    return sorted(
        ((v.id, v.display_name, v.is_gun) for v in vehicle_catalog.values()),
        key=lambda item: (not item[2], item[0]),
    )


def building_has_changes(
    editor: BuildingEditorWidget, original_id: int | None, records: dict[int, BuildingRecord]
) -> bool:
    """True for a new/duplicated building, or when the editor differs from its saved record."""
    rec = editor.collect_record() if editor is not None else None
    if rec is None:
        return False
    saved = records.get(original_id)
    return original_id is None or saved is None or rec != saved


def nudged_flak_position(
    rec: BuildingRecord | None, row: int, dx: float, dy: float, dz: float
) -> tuple[float, float, float] | None:
    """Rounded position of flak ``row`` after a gizmo nudge, or ``None`` when ``row`` is out of range."""
    if rec is None or not (0 <= row < len(rec.guns)):
        return None
    px, py, pz = rec.guns[row].pos
    return (round(px + dx, 1), round(py + dy, 1), round(pz + dz, 1))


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


def record_to_building_def(rec: BuildingRecord, library=None) -> BuildingDef:
    """Convert an editable ``BuildingRecord`` into a renderable ``BuildingDef``."""
    known = getattr(library, "buildings", {}).get(rec.id) if library is not None else None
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


def building_undo_label(before: BuildingRecord, after: BuildingRecord) -> str:
    """Short human-readable Undo label describing a building record change."""
    if before.id != after.id:
        return f"Building {before.id} -> {after.id}"
    if before.guns != after.guns:
        if len(before.guns) != len(after.guns):
            return f"Flaks of building {after.id} ({len(before.guns)} -> {len(after.guns)})"
        return f"Flak edit on building {after.id}"
    if before.particle_fx != after.particle_fx:
        return f"Particle FX edit on building {after.id}"
    return f"Edit building {after.id}"


def read_game_fall_tolerance(cache_holder=None) -> float:
    """``game.gun_fall_tolerance`` reach of the installed OpenNeoUA.ini, cached by mtime."""
    try:
        data_dir = bootstrap.game_data_dir()
    except (OSError, RuntimeError):
        return 0.0
    if data_dir is None:
        return 0.0
    ini = bootstrap.find_ci(data_dir, "OpenNeoUA.ini")
    try:
        stamp = (str(ini), ini.stat().st_mtime_ns) if ini is not None else (str(data_dir), None)
    except OSError:
        stamp = (str(ini), None)
    cache = getattr(cache_holder, "_gun_fall_tolerance_cache", None) if cache_holder is not None else None
    if cache is None or cache[0] != stamp:
        cache = (stamp, read_fall_tolerance(data_dir))
        if cache_holder is not None:
            cache_holder._gun_fall_tolerance_cache = cache
    return cache[1]


def compute_flak_fall_warnings(
    rec: BuildingRecord,
    catalog: dict[int, VehicleInfo],
    library,
    *,
    cache_holder=None,
) -> dict[int, str]:
    """``{turret index: tooltip}`` of the turrets that lose their base once spawned."""
    guns = [(i, g) for i, g in enumerate(rec.guns) if g.vehicle]
    if library is None or not guns:
        return {}
    key = (id(library), rec.sec_type, (rec.sector_file or "").casefold())
    cache = getattr(cache_holder, "_flak_collision_cache", None) if cache_holder is not None else None
    if cache is None or cache[0] != key:
        try:
            collision = sector_collision_cells(library, rec.sec_type, rec.sector_file or "")
        except (OSError, ValueError, RuntimeError, IndexError):
            collision = None
        cache = (key, collision)
        if cache_holder is not None:
            cache_holder._flak_collision_cache = cache
    collision = cache[1]
    if collision is None:
        return {}  # unknown collision: no guess
    tolerance = read_game_fall_tolerance(cache_holder)
    warnings = {}
    for index, gun in guns:
        info = catalog.get(gun.vehicle)
        if info is None or not info.is_gun:
            continue  # only GUN actors (gun, module) check their base
        check = check_turret(collision, gun.pos, info.height, tolerance, info.gun_levitate)
        if check.falls:
            warnings[index] = fall_warning_text(index, check)
    return warnings


def render_building_in_viewport(
    editor: BuildingEditorWidget,
    view: SectorViewport,
    library,
    catalog: dict[int, VehicleInfo],
    state_idx: int,
    *,
    rec: BuildingRecord | None = None,
    previous_mesh_key=None,
    warnings_fn=None,
):
    """Draw the edited building, mounted turrets, flak markers and Particle FX on ``view``.

    Returns the new ``mesh_key`` for change-tracking on subsequent frames.
    """
    rec = rec or editor.collect_record()
    if rec is None:
        view.set_flak_mounts([], -1)
        view.set_particle_fx((0.0, 0.0, 0.0), False)
        return None
    full = rec
    if not editor.show_flaks_action.isChecked():
        rec = replace(rec, guns=[])  # Show Flaks off: no turret model, marker or gizmo
    sel = editor.selected_flak_index()
    # While Place is active the selected turret is a grey ghost following the pointer.
    ghost = sel if view.flak_placement_mode and 0 <= sel < len(rec.guns) else -1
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
    preview_lib = getattr(view.lib, "library", view.lib)
    needs_mesh = (
        mesh_key != previous_mesh_key
        or not isinstance(preview_lib, PreviewLibrary)
        or preview_lib.mesh_override is None
    )
    new_mesh_key = previous_mesh_key
    if library is not None and needs_mesh:
        new_mesh_key = mesh_key
        definition = record_to_building_def(rec, library)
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
            library.set_building_definition(record_to_building_def(full, library))
        if mesh is not None and mesh.faces:
            same_library = (
                isinstance(preview_lib, PreviewLibrary)
                and preview_lib.library is library
            )
            if view.doc is None or not same_library:
                view.show_sector(
                    library,
                    rec.sec_type,
                    state=state_idx,
                    reset=(view.doc is None),
                    mesh_override=mesh,
                )
                preview_lib = getattr(view.lib, "library", view.lib)
                if isinstance(preview_lib, PreviewLibrary):
                    preview_lib.mark_ghost(ghost_faces)
            elif not view.update_mesh_override(mesh, state=state_idx, ghost_faces=ghost_faces):
                preview = PreviewLibrary(library, state=state_idx, mesh_override=mesh)
                preview.mark_ghost(ghost_faces)
                view.set_library(preview)
    sel_set = editor.selected_flak_indices() if hasattr(editor, "selected_flak_indices") else None
    limits = (
        flak_limits_for_gun(catalog, library, rec.guns[sel])
        if 0 <= sel < len(rec.guns) else None
    )
    kinds = [
        normalize_gun_subtype(catalog.get(g.vehicle), rec.model)
        for g in rec.guns
    ]
    show_arc = editor.show_arc_check.isChecked()
    view.set_flak_mounts(
        rec.guns, sel, limits=limits, kinds=kinds, show_arc=show_arc, selected_set=sel_set
    )
    view.set_flak_warnings(warnings_fn(rec) if warnings_fn is not None else {})
    pfx_enabled = bool(full.particle_fx)
    pfx_pos = editor._parse_pfx_offset(full.particle_fx) if pfx_enabled else (0.0, 0.0, 0.0)
    pfx_sel = editor.pfx_list.currentRow() >= 0 and pfx_enabled
    view.set_particle_fx(pfx_pos, pfx_enabled, selected=pfx_sel, config=full.particle_fx)
    editor.flak_gizmo.set_camera_orientation(view.camera.yaw, view.camera.pitch)
    editor.pfx_gizmo.set_camera_orientation(view.camera.yaw, view.camera.pitch)
    return new_mesh_key


def save_building_with_dialog(
    parent,
    scripts_dir: Path | None,
    rec: BuildingRecord | None,
    *,
    original_id: int | None = None,
    default_source: str = "",
) -> Path | None:
    """Run ``OverwriteBuildingDialog`` and return the saved script path, or ``None`` if cancelled."""
    if rec is None:
        return None
    if scripts_dir is None or not scripts_dir.is_dir():
        QMessageBox.warning(parent, "Save building", "No Data/Scripts folder found in the active installation.")
        return None
    if not rec.source:
        rec.source = default_source
    if not rec.source:
        QMessageBox.warning(
            parent, "Save building",
            "No existing building script file was found in Data/Scripts.",
        )
        return None
    try:
        dlg = OverwriteBuildingDialog(parent, scripts_dir, rec, original_id=original_id)
    except Exception as exc:
        QMessageBox.warning(parent, "Save building", str(exc))
        return None
    if dlg.exec() != QDialog.DialogCode.Accepted or dlg.saved_path is None:
        return None
    return dlg.saved_path


def sector_choices_for_set(set_number: int) -> list[tuple[int, str]]:
    """Return ``(sec_type, comment)`` pairs for the given Set's ``SET.SDF``."""
    try:
        from map_editor.core.set_sdf import load_set_sdf
        assets = set_assets(set_number)
        sdf_path = getattr(assets, "setsdf_path", None)
        if sdf_path is not None and Path(sdf_path).is_file():
            sdf = load_set_sdf(sdf_path)
            return [
                (num, sdf.sectors[num].comment if num in sdf.sectors else "free")
                for num in range(256)
            ]
    except Exception:
        pass
    return [(i, "") for i in range(256)]


class BuildingWorkspaceBridge(QObject):
    """Embedded Sector Editor ``Buildings`` workspace bridged into another Studio window.

    Owns one ``BuildingEditorWidget`` (inside the standard scroll page) and one
    ``SectorViewport`` configured in building mode, sharing the exact same
    rendering, flak/Particle-FX placement, fall warnings, and save dialog logic
    as ``SectorEditorWindow``.
    """

    recordChanged = Signal()
    dirtyChanged = Signal(bool)
    undoStepCommitted = Signal(str, object, object)  # label, before_state, after_state
    buildingSaved = Signal(int, object)  # building_id, Path
    statusMessage = Signal(str, int)

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.editor = BuildingEditorWidget()
        self.page = scroll_building_page(self.editor)
        self.view = SectorViewport(parent)
        self.view.set_building_mode(True)

        self._active = False
        self._state_index = 0
        self._set_number: int | None = None
        self._library: SectorMeshLibrary | None = None
        self._records: dict[int, BuildingRecord] = {}
        self._default_source = ""
        self._original_id: int | None = None
        self._vehicle_catalog: dict[int, VehicleInfo] = {}
        self._mesh_key = None
        self._flak_collision_cache = None
        self._gun_fall_tolerance_cache = None
        self._undo_base: tuple[int | None, BuildingRecord] | None = None
        self._undo_lock = False
        self._last_dirty = False

        self._undo_timer = QTimer(self)
        self._undo_timer.setSingleShot(True)
        self._undo_timer.setInterval(BUILDING_UNDO_PAUSE_MS)
        self._undo_timer.timeout.connect(self._commit_undo_step)

        self._connect_signals()

    def _connect_signals(self) -> None:
        self.editor.set_flak_limits_provider(
            lambda gun: flak_limits_for_gun(self._vehicle_catalog, self._library, gun)
        )
        self.editor.recordChanged.connect(self._on_edited)
        self.editor.revertRequested.connect(self.revert)
        self.editor.flakSelectionChanged.connect(lambda _row: self.refresh_preview())
        self.editor.flakPlacementToggled.connect(self._on_flak_placement_toggled)
        self.editor.pfxPlacementToggled.connect(self._on_pfx_placement_toggled)
        self.editor.pfxSelectionChanged.connect(lambda _sel: self.refresh_preview())
        self.editor.attackArcToggled.connect(lambda _checked: self._on_edited())

        self.view.flakPositionPicked.connect(self.editor.set_selected_flak_position)
        self.view.flakPlaced.connect(lambda: self.editor.set_flak_placement(False))
        self.view.pfxPositionPicked.connect(self.editor.set_pfx_position)
        self.view.pfxPlaced.connect(lambda: self.editor.set_pfx_placement(False))
        self.view.pfxSelected.connect(self.editor.select_pfx)
        self.view.flakSelected.connect(self._on_flak_picked_in_viewport)
        self.view.flaksSelected.connect(self._on_flaks_picked_in_viewport)
        self.view.flakNudged.connect(self._on_flak_nudged_in_viewport)
        self.view.flakDirectionChanged.connect(self.editor.set_selected_flak_direction)
        self.view.flakContextRequested.connect(self.editor.show_flak_context_menu)
        self.view.cameraChanged.connect(self._sync_gizmo_camera)

    # -- lifecycle & catalog ---------------------------------------------------

    def set_view_presets_provider(self, provider) -> None:
        self.editor.set_view_presets(provider)

    def sync_audio_control(self, gain: float, muted: bool) -> None:
        self.editor.sync_audio_control(gain, muted)

    def set_active(self, active: bool) -> None:
        self._active = bool(active)
        self.view.set_building_mode(self._active)
        if not self._active:
            self._undo_timer.stop()
            self._mesh_key = None
            self.view.set_flak_placement_mode(False)
            self.view.set_particle_fx_placement_mode(False)
            self.editor.set_flak_placement(False)
            self.editor.set_pfx_placement(False)

    def reload_catalog(self, set_number: int) -> None:
        """Load buildings, vehicle catalog, sector list and mesh library for ``set_number``."""
        scripts = game_scripts_dir()
        try:
            data_dir = bootstrap.game_data_dir()
        except (OSError, RuntimeError):
            data_dir = None
        self.editor.set_game_data_dir(data_dir)
        self.editor.set_scripts_dir(scripts)
        self._flak_collision_cache = None
        self._records, self._default_source, self._vehicle_catalog = load_building_catalog(scripts)
        choices = vehicle_choices_for_catalog(self._vehicle_catalog)
        self.editor.set_vehicle_catalog(self._vehicle_catalog)
        self.editor.set_vehicle_choices(choices)
        self.editor.set_used_records(self._records)
        self.set_active_set(set_number, refresh=False)

    def set_active_set(self, set_number: int, *, refresh: bool = True) -> None:
        """Switch the 3D mesh library and sector choices to ``set_number``."""
        if self._set_number != set_number or self._library is None:
            self._set_number = set_number
            self._flak_collision_cache = None
            try:
                self._library = SectorMeshLibrary(set_assets(set_number))
            except (OSError, ValueError, RuntimeError):
                self._library = None
            self.editor.set_sector_library(self._library)
            self.editor.set_sector_choices(sector_choices_for_set(set_number))
            self._mesh_key = None
        if refresh and self._active:
            self.refresh_preview()

    def load_building(self, building_id: int, set_number: int, *, reload_catalog: bool = True) -> bool:
        """Load ``building_id`` into the bridged editor and 3D viewport."""
        if reload_catalog or not self._records:
            self.reload_catalog(set_number)
        else:
            self.set_active_set(set_number, refresh=False)
        rec = self._records.get(int(building_id))
        if rec is None:
            self._original_id = None
            self.editor.load_record(None)
            self._undo_base = None
            self._emit_dirty_state()
            return False
        self._original_id = rec.id
        self._mesh_key = None
        self._undo_lock = True
        try:
            self._undo_timer.stop()
            self.editor.load_record(rec)
            current = self.editor.collect_record()
            self._undo_base = (self._original_id, deepcopy(current)) if current is not None else None
        finally:
            self._undo_lock = False
        self._active = True
        self.view.set_building_mode(True)
        self._emit_dirty_state()
        self.refresh_preview()
        QTimer.singleShot(0, self.frame_building)
        return True

    def frame_building(self) -> None:
        """Frame the loaded building once the viewport has its real on-screen size."""
        if not self._active or self._library is None:
            return
        rec = self.editor.collect_record()
        if rec is None:
            return
        preview = getattr(self.view.lib, "library", self.view.lib)
        mesh = getattr(preview, "mesh_override", None) if isinstance(preview, PreviewLibrary) else None
        if mesh is not None and mesh.faces:
            self.view.show_sector(
                self._library,
                rec.sec_type,
                state=self._state_index,
                reset=True,
                mesh_override=mesh,
            )
            self._mesh_key = None
            self.refresh_preview()
        else:
            self.view.reset_camera()

    # -- preview & camera ------------------------------------------------------

    def set_state_index(self, state_idx: int) -> None:
        clamped = max(0, min(3, int(state_idx)))
        if clamped != self._state_index:
            self._state_index = clamped
            if self._active:
                self.refresh_preview()

    def apply_view_preset(self, name: str) -> None:
        if name in VIEW_PRESET_ANGLES:
            self.view.set_camera_angles(*VIEW_PRESET_ANGLES[name])

    def reset_camera(self) -> None:
        self.view.reset_camera()

    def refresh_preview(self) -> None:
        if not self._active:
            return
        self._mesh_key = render_building_in_viewport(
            self.editor,
            self.view,
            self._library,
            self._vehicle_catalog,
            self._state_index,
            previous_mesh_key=self._mesh_key,
            warnings_fn=lambda r: compute_flak_fall_warnings(
                r, self._vehicle_catalog, self._library, cache_holder=self
            ),
        )

    # -- editing, undo/redo, revert, save --------------------------------------

    def collect_record(self) -> BuildingRecord | None:
        return self.editor.collect_record()

    def has_changes(self) -> bool:
        return building_has_changes(self.editor, self._original_id, self._records)

    def flush_undo(self) -> None:
        if self._undo_timer.isActive():
            self._commit_undo_step()

    def apply_undo_state(self, state: tuple[int | None, BuildingRecord]) -> None:
        original_id, record = state
        self._undo_lock = True
        try:
            self._undo_timer.stop()
            self._original_id = original_id
            self.editor.load_record(deepcopy(record))
            current = self.editor.collect_record()
            self._undo_base = (original_id, deepcopy(current)) if current is not None else None
        finally:
            self._undo_lock = False
        self._emit_dirty_state()
        self.refresh_preview()

    def revert(self) -> bool:
        saved = self._records.get(self._original_id)
        if saved is None:
            return False
        self.flush_undo()
        before = self._undo_base
        self._undo_lock = True
        try:
            self.editor.load_record(saved)
            current = self.editor.collect_record()
            after = (self._original_id, deepcopy(current)) if current is not None else None
            self._undo_base = after
        finally:
            self._undo_lock = False
        if before is not None and after is not None and before != after:
            self.undoStepCommitted.emit(f"Revert building {saved.id}", before, after)
        self._emit_dirty_state()
        self.refresh_preview()
        return True

    def save(self, parent) -> bool:
        """Save the edited building through ``OverwriteBuildingDialog``."""
        self.flush_undo()
        rec = self.editor.collect_record()
        saved_path = save_building_with_dialog(
            parent,
            game_scripts_dir(),
            rec,
            original_id=self._original_id,
            default_source=self._default_source,
        )
        if saved_path is None or rec is None:
            return False
        self.statusMessage.emit(f"Saved building {rec.id} to {saved_path.name}.", 5000)
        set_number = self._set_number if self._set_number is not None else 1
        self.load_building(rec.id, set_number, reload_catalog=True)
        self.buildingSaved.emit(rec.id, saved_path)
        return True

    def guard_unsaved(self, parent, reason: str = "") -> bool:
        """Ask to save unsaved building edits; returns False when the user cancels."""
        if self._undo_lock:
            return True
        self.flush_undo()
        if not self.has_changes():
            return True
        rec = self.editor.collect_record()
        name = rec.display_name if rec is not None else ""
        bid = rec.id if rec is not None else self._original_id
        box = QMessageBox(
            QMessageBox.Icon.Warning,
            "Unsaved building",
            f"Building {bid} ({name}) has unsaved changes: flaks, sector and every other field.\n"
            + (f"{reason}\n" if reason else "")
            + "\nSave them now with Overwrite Building? Otherwise they are lost.",
            parent=parent,
        )
        save_btn = box.addButton("Overwrite Building…", QMessageBox.ButtonRole.AcceptRole)
        discard_btn = box.addButton("Discard", QMessageBox.ButtonRole.DestructiveRole)
        box.addButton(QMessageBox.StandardButton.Cancel)
        box.setDefaultButton(save_btn)
        box.exec()
        clicked = box.clickedButton()
        if clicked is save_btn:
            return self.save(parent)
        return clicked is discard_btn

    # -- internal slots --------------------------------------------------------

    def _emit_dirty_state(self) -> None:
        dirty = self.has_changes()
        self.editor.revert_btn.setEnabled(dirty and self._original_id is not None)
        if dirty != self._last_dirty:
            self._last_dirty = dirty
            self.dirtyChanged.emit(dirty)

    def _on_edited(self) -> None:
        self._emit_dirty_state()
        if not self._undo_lock:
            self._undo_timer.start()
        self.recordChanged.emit()
        if self._active:
            self.refresh_preview()

    def _commit_undo_step(self) -> None:
        self._undo_timer.stop()
        current = self.editor.collect_record()
        base = self._undo_base
        if current is None or base is None:
            return
        after = (self._original_id, deepcopy(current))
        if after == base:
            return
        self._undo_base = after
        self.undoStepCommitted.emit(building_undo_label(base[1], after[1]), base, after)

    def _sync_gizmo_camera(self) -> None:
        if self._active:
            self.editor.flak_gizmo.set_camera_orientation(self.view.camera.yaw, self.view.camera.pitch)
            self.editor.pfx_gizmo.set_camera_orientation(self.view.camera.yaw, self.view.camera.pitch)

    def _on_flak_picked_in_viewport(self, row: int) -> None:
        if 0 <= row < self.editor.flak_list.count():
            self.editor.flak_list.setCurrentRow(row)

    def _on_flaks_picked_in_viewport(self, rows: list[int]) -> None:
        self.editor.select_flaks(rows)
        self.refresh_preview()

    def _on_flak_nudged_in_viewport(self, dx: float, dy: float, dz: float) -> None:
        rec = self.editor.collect_record()
        row = self.editor.selected_flak_index()
        pos = nudged_flak_position(rec, row, dx, dy, dz)
        if pos is not None:
            self.editor.set_selected_flak_position(*pos)

    def _on_flak_placement_toggled(self, active: bool) -> None:
        self.view.set_flak_placement_mode(active)
        if active:
            self.statusMessage.emit(FLAK_PLACEMENT_HINT, 5000)
        self.refresh_preview()

    def _on_pfx_placement_toggled(self, active: bool) -> None:
        self.view.set_particle_fx_placement_mode(active)
        if active:
            self.statusMessage.emit(PFX_PLACEMENT_HINT, 5000)
