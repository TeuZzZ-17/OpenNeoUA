"""The Entity Designer main window (``CollisionEditorWindow``).

It ties the tabs together: collision spheres/shape, ground, fire and gun points, cockpit, briefing size and
the Destruction FX preview. Script reading/writing lives in ``script_model``; the viewport, widgets and dialogs
have their own modules (see ``entity_designer/__init__.py``).
"""

from __future__ import annotations


from pathlib import Path

from PySide6.QtCore import QFileSystemWatcher, QProcess, Qt, QTimer
from PySide6.QtGui import QCloseEvent, QKeySequence, QShortcut
from PySide6.QtWidgets import QAbstractItemView, QDialog, QFileDialog, QMainWindow, QMessageBox, QTreeWidget

from entity_designer import destruction_fx as fx
from entity_designer.dialogs import (
    ApplyScriptDialog,
    ImportCollisionDialog,
)
from entity_designer.fire_area import FireArea
from entity_designer.fire_area_editing import FireAreaEditingMixin
from entity_designer.script_model import (
    _SCRIPT_TAB_LABELS,
    _SCRIPT_TAB_ORDER,
    CollisionProject,
    CollisionScriptError,
    GunPoint,
    import_briefing_size_block,
    import_briefing_xyz_block,
    import_cockpit_camera_block,
    import_collision_block,
    import_fire_area_block,
    import_genesis_block,
    import_type_icon_block,
    import_wireframe_block,
    import_fire_points_block,
    import_gun_points_block,
    import_overeof_block,
    import_turret_limits,
    OPENNEOUA,
    OPENNEOUA_SCRIPT_FILE_FILTER,
    read_script_file,
    TurretLimits,
    VEHICLE,
    VehicleModelReference,
    WEAPON,
    WINDOW_TITLE,
)
from entity_designer.viewport import CollisionViewport
from entity_designer.widgets import SphereTreeWidget
from studio.assets.family import AssetFamily
from studio.assets.visproto import (
    EmbeddedVPSet,
    VPTable,
)
from studio.ui.widgets import configure_operation_status_bar
from entity_designer.editor_files import _ScriptFilesMixin
from entity_designer.editor_collision_shape import _CollisionShapeMixin
from entity_designer.editor_models import _ModelBrowserMixin
from entity_designer.editor_spheres import _SpheresMixin
from entity_designer.editor_fx import _FxPreviewMixin
from entity_designer.editor_genesis import _GenesisMixin
from entity_designer.editor_points import _WeaponPointsMixin
from entity_designer.editor_baseline import _TabBaselineMixin
from entity_designer.editor_controls import _EditControlsMixin
from studio.ui.sorting import enable_tree_sort
from entity_designer.editor_layout import _EditorLayoutMixin
from entity_designer.editor_sync import _EditorSyncMixin


class CollisionEditorWindow(_EditorLayoutMixin, _EditorSyncMixin, 
    _ScriptFilesMixin,
    _CollisionShapeMixin,
    _ModelBrowserMixin,
    _SpheresMixin,
    _FxPreviewMixin,
    _GenesisMixin,
    _WeaponPointsMixin,
    _TabBaselineMixin,
    _EditControlsMixin,
    FireAreaEditingMixin, QMainWindow,
):
    """Manual collision editor built on OpenNeoUAStudio's existing systems."""

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        from studio.ui.style import apply_studio_style
        apply_studio_style()
        self.setWindowTitle(WINDOW_TITLE)
        self.resize(1100, 720)
        self.project = CollisionProject()
        self._init_fire_area()
        self.family: AssetFamily | None = None
        self._vp_embedded: EmbeddedVPSet | None = None
        self._vp_table: VPTable | None = None
        self._vp_table_source: str = ""
        # vp_id -> (owner path, display name), resolved while filling the
        # model list. Script imports bind their unit to one VP through it.
        self._model_info_by_vp: dict[int, tuple[str, str]] = {}
        self._active_script_path: Path | None = None
        self._active_script_kind: str = ""
        self._active_script_id: int | None = None
        self._active_model_reference: VehicleModelReference | None = None
        self._active_visual_reference: VehicleModelReference | None = None
        self._active_base_path: Path | None = None
        self._current_owner: str | None = None
        self._current_owner_base_bounds: tuple[float, float, float, float, float, float] | None = None
        self._viewport_owner: str | None = None
        # Model state shown in the viewport (preview only, never written to the
        # script): state name -> VP id of the unit, and the state on screen.
        self._model_state_vps: dict[str, int] = {}
        self._model_state = "normal"
        self._fx_base_unit = None
        self._normal_state_owner: str | None = None
        self._selected = -1
        self._selected_spheres: set[int] = set()
        self._selected_fire_point = -1
        self._selected_gun_point = -1
        # Family used only when authoring a new Gun Point. Existing imported
        # points keep their original robo_* / unit_* scheme unless explicitly
        # removed and recreated, avoiding silent script-family conversions.
        self._new_gun_point_scheme = "unit"
        # Reset All returns Gun Points and their referenced turret limits to
        # the source state captured by the last explicit script load/import.
        self._building_had_mounts = False
        self._building_undo: list[tuple[str, object, object]] = []
        self._building_redo: list[tuple[str, object, object]] = []
        self._loaded_gun_points_enabled = False
        self._loaded_gun_points: list[GunPoint] = []
        self._loaded_unit_gun_default_icon = ""
        self._loaded_gun_point_scheme = "unit"
        self._loaded_turret_limits: dict[int, TurretLimits] = {}
        # Script-authored cockpit baseline. This is source state, not part of
        # undo/redo: Restore Script Position always returns to the coordinates
        # read during the last explicit script load/import.
        self._loaded_cockpit_camera_enabled = False
        self._loaded_cockpit_camera_offset = (0.0, 0.0, 0.0)
        # Source/import baseline used by the toolbar Reset command.  Reset is
        # deliberately workspace-scoped: Collision, Fire Points, Gun Points
        # and Cockpit View can be reverted independently without disturbing
        # edits made in the other tabs.
        self._tab_reset_baseline = self.project.snapshot()
        self._export_baseline = self.project.snapshot()
        self._tab_reset_gun_point_scheme = self._new_gun_point_scheme
        self._modified = False
        self._syncing = False
        self._last_directory = Path.home()
        self._undo: list[tuple] = []
        self._redo: list[tuple] = []
        self._radius_slider_active = False
        self._radius_spin_active = False
        self._overeof_spin_active = False
        self._vehicle_preview_active_edits: set[str] = set()
        self._turret_slider_active_edits: set[str] = set()
        self._gun_direction_edit_active = False
        self._gun_drag_origin = None
        self._model_filter_expansion: dict[int, bool] | None = None
        # The resource list must not be allowed to change the VP/model behind
        # an imported script definition.  It becomes interactive only in the
        # normal archive/SKLT browsing workflow.
        self._model_browser_enabled = False
        self._collision_bake_process: QProcess | None = None
        self._collision_bake_cancelled = False
        self._collision_bake_context: dict = {}
        self._collision_bake_tempdir = None
        self._collision_geometry_cache_key = None
        self._collision_geometry_components = ()
        self._collision_geometry_triangles_by_owner = {}
        self._collision_geometry_owners = ()
        self._collision_geometry_fingerprints = {}
        self._collision_geometry_preview = None
        # Left list content: archive models normally, or the unit browser of
        # the last imported script (see _set_script_unit_mode).
        self._script_unit_mode = False
        # Units currently displayed in that browser. Switching unit must not
        # rebuild identical rows, or the click doing the switch gets corrupted.
        self._script_unit_references: list[VehicleModelReference] = []
        self._script_unit_visual_reference: VehicleModelReference | None = None
        # Destruction FX preview: FX vehicles for dest_fx, the viewport scope
        # widened with the effect VP owners while the tab is shown, the VP
        # owner map, the definition already framed once, and the script
        # files watched by Auto reload.
        self._fx_catalog: dict[int, fx.LegacyFxVehicle] = {}
        self._fx_scope: set[str] | None = None
        self._fx_owner_map: dict[int, str] = {}
        # (SET.BAS path, (family, {vp: owner})) read on demand for loose-BASE units.
        self._fx_set_cache = None
        self._fx_fitted_definition = None
        self._fx_edit_camera = None
        self._entity_sound = None
        self._active_entity_audio_context = None
        self._fx_source_from_catalog = False
        self._fx_script_sources = set()
        self._fx_asset_paths = set()
        self._fx_watch_signatures = {}
        self._fx_changed_assets = set()
        self._fx_watcher = QFileSystemWatcher(self)
        self._fx_watcher.fileChanged.connect(self._fx_watched_file_changed)
        self._fx_watcher.directoryChanged.connect(self._fx_watched_directory_changed)
        self._fx_reloading = False
        self._fx_reload_timer = QTimer(self)
        self._fx_reload_timer.setSingleShot(True)
        self._fx_reload_timer.setInterval(300)
        self._fx_reload_timer.timeout.connect(self.reload_fx_from_file)
        # Safety net for the file watcher: the active definition's files
        # are also compared with what was loaded, so no edit is ever missed
        # (editors that save by renaming, locked files, a tab left and reopened).
        self._fx_tracked: set[str] = set()
        self._fx_loaded_signatures: dict = {}
        self._fx_failed_signatures = None
        self._fx_script_snapshot = None
        self._fx_poll_timer = QTimer(self)
        self._fx_poll_timer.setInterval(400)
        self._fx_poll_timer.timeout.connect(self._fx_poll)

        configure_operation_status_bar(self)

        self.viewport = CollisionViewport()
        from studio.rendering.gpu import add_renderer_badge
        self.renderer_badge = add_renderer_badge(self, self.viewport)
        self.viewport.spherePicked.connect(self._select_sphere)
        self.viewport.sphereToggleRequested.connect(self._toggle_sphere)
        self.viewport.sphereBoxSelectionRequested.connect(
            self._select_sphere_box)
        self.viewport.firePointPicked.connect(self._select_fire_point)
        self.viewport.gunPointPicked.connect(self._select_gun_point)
        self.viewport.gunDirectionPressed.connect(self._begin_gun_direction_edit)
        self.viewport.gunDirectionChanged.connect(
            lambda dir_x, _dir_y, dir_z: self._gun_direction_changed(dir_x, dir_z))
        self.viewport.gunDirectionReleased.connect(self._finish_gun_direction_edit)
        self.viewport.gunPointMoved.connect(self._gun_point_dragged)
        self.viewport.gunPointMoveReleased.connect(self._finish_gun_point_drag)
        self.viewport.sphereContextMenuRequested.connect(
            self._show_sphere_context_menu)
        self.viewport.sphereNudgeRequested.connect(self._gizmo_nudge)
        self.viewport.cockpitNudgeRequested.connect(self._cockpit_nudge)
        self.viewport.statusMessage.connect(
            lambda text: self.statusBar().showMessage(text, 4500))
        self.viewport.animationFrameChanged.connect(
            self._on_animation_frame_changed)
        self.model_tree = QTreeWidget()
        from studio.ui.widgets import use_standard_list_style
        use_standard_list_style(self.model_tree)
        enable_tree_sort(self.model_tree)
        self.model_tree.setHeaderLabels(["Internal path", "VP"])
        self.model_tree.setSelectionMode(
            QAbstractItemView.SelectionMode.SingleSelection)
        self.model_tree.currentItemChanged.connect(self._model_changed)
        self.sphere_tree = SphereTreeWidget()
        use_standard_list_style(self.sphere_tree)
        enable_tree_sort(self.sphere_tree)
        self.sphere_tree.setHeaderLabels(
            ["Sphere", "Radius", "Visible", "X", "Y", "Z", "Index"])
        self.sphere_tree.setSelectionMode(
            QAbstractItemView.SelectionMode.ExtendedSelection)
        # Collision rows are flat, not hierarchical. Removing the tree
        # indentation gives the Sphere label the full first-column width and
        # keeps the descriptive text anchored to the left edge.
        self.sphere_tree.setRootIsDecorated(False)
        self.sphere_tree.setIndentation(0)
        self.sphere_tree.setEditTriggers(
            QAbstractItemView.EditTrigger.NoEditTriggers)
        self.sphere_tree.itemSelectionChanged.connect(
            self._sphere_tree_selection_changed)
        self.fire_point_tree = QTreeWidget()
        use_standard_list_style(self.fire_point_tree)
        enable_tree_sort(self.fire_point_tree)
        self.fire_point_tree.setHeaderLabels(["Point", "X", "Y", "Z"])
        self.fire_point_tree.setSelectionMode(
            QAbstractItemView.SelectionMode.SingleSelection)
        self.fire_point_tree.currentItemChanged.connect(
            self._fire_point_tree_selection_changed)
        self.gun_point_tree = QTreeWidget()
        use_standard_list_style(self.gun_point_tree)
        enable_tree_sort(self.gun_point_tree)
        self.gun_point_tree.setHeaderLabels([
            "Gun", "Family", "Vehicle", "Side", "Up", "Down", "X", "Y", "Z",
        ])
        self.gun_point_tree.setRootIsDecorated(False)
        self.gun_point_tree.setIndentation(0)
        self.gun_point_tree.setSelectionMode(
            QAbstractItemView.SelectionMode.SingleSelection)
        self.gun_point_tree.currentItemChanged.connect(
            self._gun_point_tree_selection_changed)

        self.sphere_tree.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        self.sphere_tree.customContextMenuRequested.connect(
            self._show_sphere_tree_context_menu)
        self.fire_point_tree.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        self.fire_point_tree.customContextMenuRequested.connect(
            self._show_fire_point_tree_context_menu)
        self.gun_point_tree.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        self.gun_point_tree.customContextMenuRequested.connect(
            self._show_gun_point_tree_context_menu)

        self._build_actions()
        self._build_ui()
        # F5 reloads the Destruction FX preview from the script file.
        reload_shortcut = QShortcut(QKeySequence(Qt.Key.Key_F5), self)
        reload_shortcut.activated.connect(
            lambda: self._is_fx_tab_active() and self.reload_fx_from_file())
        self._set_model_browser_enabled(False)
        self._fit_initial_window_to_screen()
        self._sync_all()
        self.statusBar().showMessage(
            "BASE/SKLT assets are read-only; only explicit text exports or "
            "confirmed script application write files.")

    def import_collisions(self):
        path, _ = QFileDialog.getOpenFileName(
            self, "Import collisions from script",
            str(self._last_directory),
            OPENNEOUA_SCRIPT_FILE_FILTER)
        if not path:
            return
        try:
            text, _encoding, _bom = read_script_file(path)
        except (OSError, UnicodeError) as exc:
            QMessageBox.critical(self, "Import failed", str(exc))
            return
        dialog = ImportCollisionDialog(self, Path(path), text)
        if not dialog.blocks:
            QMessageBox.warning(
                self, "No definitions",
                "No supported new/modify vehicle/weapon block was found.")
            return
        if dialog.exec() != QDialog.DialogCode.Accepted:
            return
        block, category = dialog.selected()
        try:
            legacy, compound, warnings = import_collision_block(
                text, block, OPENNEOUA)
            overeof_enabled, overeof = import_overeof_block(text, block)
            (fire_enabled, fire_x, fire_y, fire_z,
             num_weapons, num_weapons_max) = (
                import_fire_points_block(text, block))
            cockpit_enabled, cockpit_x, cockpit_y, cockpit_z = (
                import_cockpit_camera_block(text, block))
            gun_enabled, gun_points = import_gun_points_block(text, block)
            script_turret_limits = import_turret_limits(text)
            imported_fire_area = (
                import_fire_area_block(text, block)
                if "weapon" in block.kind else FireArea())
        except CollisionScriptError as exc:
            QMessageBox.warning(self, "Import failed", str(exc))
            return
        self._clear_script_link()
        self._push_undo()
        self.project.legacy = legacy
        self.project.compound = compound
        self.project.fire_area = imported_fire_area
        self.project.target_category = (
            WEAPON if "weapon" in block.kind else VEHICLE)
        self._active_vehicle_model = (fx.top_level_value(
            text, block.start_line, block.end_line, "model") or "")
        self.project.type_icon = (
            import_type_icon_block(text, block)
            if self.project.target_category == VEHICLE else 0)
        self.project.type_icon_cell = None
        self.project.wireframe = import_wireframe_block(text, block)
        self.project.genesis_base, self.project.genesis_3ds = (
            import_genesis_block(text, block)
            if self.project.target_category == VEHICLE else ("", ""))
        self.project.overeof_enabled = (
            self.project.target_category == VEHICLE and overeof_enabled)
        self.project.overeof = (
            overeof if self.project.overeof_enabled else 0.0)
        vehicle_block = self.project.target_category == VEHICLE
        self.project.briefing_size_enabled, self.project.briefing_size = (
            import_briefing_size_block(text, block) if vehicle_block else (False, 0.0))
        xyz = import_briefing_xyz_block(text, block) if vehicle_block else (False, 0.0, 0.0, 0.0)
        self.project.briefing_xyz_enabled, self.project.briefing_x, self.project.briefing_y, self.project.briefing_z = xyz
        self.project.fire_points_enabled = vehicle_block and fire_enabled
        self.project.fire_x = fire_x if vehicle_block else 0.0
        self.project.fire_y = fire_y if vehicle_block else 0.0
        self.project.fire_z = fire_z if vehicle_block else 0.0
        self.project.num_weapons = num_weapons if vehicle_block else 1
        self.project.num_weapons_max = (
            num_weapons_max if vehicle_block else 1)
        self.project.cockpit_camera_enabled = (
            vehicle_block and cockpit_enabled)
        self.project.cockpit_camera_offset_x = (
            cockpit_x if vehicle_block else 0.0)
        self.project.cockpit_camera_offset_y = (
            cockpit_y if vehicle_block else 0.0)
        self.project.cockpit_camera_offset_z = (
            cockpit_z if vehicle_block else 0.0)
        self.project.gun_points_enabled = vehicle_block and gun_enabled
        self.project.gun_points = gun_points if vehicle_block else []
        self.project.turret_limits = (
            script_turret_limits if vehicle_block else {})
        self._capture_loaded_gun_points()
        self._capture_loaded_cockpit_camera()
        self._capture_tab_reset_baseline()
        if block.name:
            self.project.name = block.name
        self._selected = 0 if self.project.spheres() else -1
        self._selected_spheres = (
            {self._selected} if self._selected >= 0 else set())
        self._selected_fire_point = -1
        self._selected_gun_point = -1
        self._last_directory = Path(path).parent
        self._set_modified()
        self._sync_all()
        message = (
            f"Imported {len(compound)} compound sphere(s)"
            + (" and Legacy Radius" if legacy else "")
            + (" and Overeof" if self.project.overeof_enabled else "")
            + (" and Fire Points" if self.project.fire_points_enabled else "")
            + (" and Gun Points" if self.project.gun_points_enabled else "")
            + (" and Cockpit View"
               if self.project.cockpit_camera_enabled else "")
            + ".")
        if warnings:
            message += "\n\n" + "\n".join(warnings)
            QMessageBox.warning(self, "Imported with warnings", message)
        else:
            self.statusBar().showMessage(message, 7000)

    def apply_to_script(self):
        if not self._validate_for_output():
            return
        path, _ = QFileDialog.getOpenFileName(
            self, "Apply to Script", str(self._last_directory),
            OPENNEOUA_SCRIPT_FILE_FILTER)
        if not path:
            return
        self._last_directory = Path(path).parent
        dialog = ApplyScriptDialog(
            self, self.project, initial_path=path)
        if dialog.exec() == QDialog.DialogCode.Accepted:
            self._refresh_game_objects()
            # Apply to Script can target a different definition: updating it
            # must not silently mark the currently loaded source as saved.
            same_target = (
                self._active_script_path is not None
                and self._active_script_id == dialog.id_spin.value()
                and self._active_script_kind == dialog.kind_combo.currentText()
                and self._active_script_path.resolve(strict=False)
                == Path(path).resolve(strict=False))
            if same_target:
                if self._refresh_linked_script_baseline():
                    remaining = self._changed_script_tabs()
                    if remaining:
                        names = ", ".join(
                            _SCRIPT_TAB_LABELS[group]
                            for group in _SCRIPT_TAB_ORDER if group in remaining)
                        self.statusBar().showMessage(
                            "Script updated. Still different from the script: "
                            f"{names}.", 10000)
                    else:
                        self.statusBar().showMessage(
                            "Script updated. All changes applied.", 10000)
                else:
                    self.statusBar().showMessage(
                        "Script updated, but the loaded baseline could not be "
                        "verified. Reload the definition.", 10000)
            elif self._active_script_path is None:
                self._capture_tab_reset_baseline()
                self._set_modified(False)
                self.statusBar().showMessage("Script updated.", 10000)
            else:
                self.statusBar().showMessage(
                    "Script updated. The loaded definition was not changed.",
                    10000)

    def workspace_dirty(self) -> bool:
        return (self._has_unexported_work() or self.fx_panel.has_unsaved_text
                or (self._is_building_bridge_active() and self.building_bridge.has_changes()))

    def closeEvent(self, event: QCloseEvent) -> None:  # noqa: N802
        if self._is_building_bridge_active():
            if not self.building_bridge.guard_unsaved(self, "Entity Designer will be closed."):
                event.ignore()
                return
        if not self.fx_panel.confirm_text_changes():
            event.ignore()
            return
        if self._has_unexported_work():
            buttons = QMessageBox.StandardButton
            if hasattr(self, "workspace_host"):
                answer = QMessageBox.question(
                    self, "Unsaved Entity Designer changes", "Save the changes before closing this tab?",
                    buttons.Save | buttons.Discard | buttons.Cancel, buttons.Cancel)
                if answer == buttons.Save:
                    if self._active_script_path is not None:
                        self.overwrite_loaded_script()
                    elif self.export_collision_shape_action.isEnabled():
                        self.export_collision_shape()
                    else:
                        self.apply_to_script()
                accepted = answer == buttons.Discard or (answer == buttons.Save and not self._has_unexported_work())
            else:
                accepted = QMessageBox.question(
                    self, "Unsaved Entity Designer changes", self._unsaved_changes_message("Close"),
                    buttons.Yes | buttons.No, buttons.No) == buttons.Yes
            if not accepted:
                event.ignore()
                return
        if self._collision_bake_process is not None:
            self._collision_bake_cancelled = True
            self._collision_bake_process.kill()
            self._collision_bake_process.waitForFinished(3000)
        self._cleanup_collision_bake_tempdir()
        if getattr(self, "_entity_sound", None) is not None:
            self._entity_sound.close()
            self._entity_sound = None
        if hasattr(self, "fx_panel"):
            self.fx_panel.sound.close()
        event.accept()
