"""OpenNeoUA Studio asset workbench window (AssemblyWindow), base of the editor workspaces.
"""

from __future__ import annotations


from pathlib import Path
import sys

from PySide6.QtCore import QEvent, QSize, Qt, QUrl
from PySide6.QtGui import QAction, QColor, QDesktopServices, QImage, QKeySequence, QPixmap
from PySide6.QtWidgets import (
    QAbstractItemView,
    QApplication,
    QComboBox,
    QDialog,
    QGraphicsDropShadowEffect,
    QHeaderView,
    QLabel,
    QMainWindow,
    QMessageBox,
    QPushButton,
    QSpinBox,
    QTreeWidget,
    QTreeWidgetItem,
)

from studio.assets.dependencies import DependencyProfile
from studio.assets.family import AssetFamily, load_asset_family
from studio.assets.mapping import (
    MappingIndex,
    MaterialBlockClipboard,
)
from studio.assets.visproto import VPTable
from studio.formats.setbas import SetBasArchive
from studio.rendering.asset_viewport import AssetViewport
from studio.ui.widgets import (
    choose_bas_archive,
    configure_operation_status_bar,
    ProblemRowDelegate as _ProblemRowDelegate,
    LiveRotateDialog,
    LiveScaleDialog,
    STATUS_COLORS as _STATUS_COLORS,
)
from studio.rendering.geometry import (
    FxElement,
)
from studio.workbench.common import (
    WINDOW_TITLE as WINDOW_TITLE,
    _BAS_KIND_ROLE as _BAS_KIND_ROLE,
    _BAS_NAME_ROLE as _BAS_NAME_ROLE,
    _TransformStepSpinBox as _TransformStepSpinBox,
    _BasResourceTree as _BasResourceTree,
    _display_path as _display_path,
    _reveal_in_file_manager as _reveal_in_file_manager,
    AddFxElementDialog as AddFxElementDialog,
)


from studio.workbench.window_extraction import _ExtractionMixin
from studio.workbench.window_fx import _FxElementsMixin
from studio.workbench.window_mapping import _PolygonMappingMixin
from studio.workbench.window_geometry import _GeometryEditMixin
from studio.workbench.window_model_io import _ModelFilesMixin
from studio.workbench.window_uv import _UvTexturesMixin
from studio.workbench.window_panels import _FamilyPanelsMixin
from studio.ui.sorting import IndexedListWidget, SortableListWidget, enable_tree_sort
from studio.workbench.window_layout import _LayoutMixin
from studio.workbench.window_setbas import _SetBasBrowserMixin
from studio.workbench.window_context import _ContextMenusMixin


class AssemblyWindow(
    _ContextMenusMixin,
    _SetBasBrowserMixin,
    _LayoutMixin,
    _ExtractionMixin,
    _FxElementsMixin,
    _PolygonMappingMixin,
    _GeometryEditMixin,
    _ModelFilesMixin,
    _UvTexturesMixin,
    _FamilyPanelsMixin,
    QMainWindow,
):
    """Asset workbench window. Feature areas live in the mixins above
    (studio/workbench/window_*.py); this module keeps the UI scaffolding and
    the toolbar/menu actions."""

    # Large Family Mode starts above these sizes (see _FamilyPanelsMixin).
    LARGE_OBJECT_THRESHOLD = 50
    LARGE_FACE_THRESHOLD = 20000

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        from studio.ui.style import apply_studio_style
        apply_studio_style()
        self.setWindowTitle(WINDOW_TITLE)
        self.resize(1320, 800)
        self._fx_aliases = {}
        self._family: AssetFamily | None = None
        self._last_directory = Path.home()
        self._last_output_directory: Path | None = None
        self._extra_roots: list[Path] = []
        self._wireframe_windows: list[QMainWindow] = []
        self._collision_windows: list[QMainWindow] = []
        self._map_editor_windows: list[QMainWindow] = []
        self._preview_windows: list[QDialog] = []
        # session-only manual texture/animation bindings: logical name -> path
        self._overrides: dict[str, str] = {}
        # dependency workflow state (session-only, per asset)
        self._trial_names: set[str] = set()
        self._kept_names: set[str] = set()
        self._skipped_names: set[str] = set()
        self._diagnostics_tabs = None
        self._diagnostics_dock = None
        self._diagnostics_initialized = False
        # Large Family Mode / object selection state
        self._large_mode = False
        self._selected_owner: str | None = None
        self._owner_to_obj: dict[str, object] = {}
        self._owner_to_item: dict[str, QTreeWidgetItem] = {}
        # Exact BASE entry names proven by the VP table/embedded OBJT mapping.
        # This is intentionally owner-scoped: skeleton filenames are never
        # guessed into BASE names.
        self._base_entry_names: dict[str, str] = {}
        self._last_component_selection: tuple[str, str] | None = None
        self._base_dependency_dialog: QDialog | None = None
        # optional read-only SET.BAS resource provider
        self._setbas: SetBasArchive | None = None
        self._vp_table: VPTable | None = None
        self._vp_embedded = None
        self._vp_source = "unavailable"
        self._vp_source_path: Path | None = None
        # Polygon Mapping Workbench state
        self._mapping_index: MappingIndex | None = None
        self._workbench_obj = None          # first skeleton-bearing FamilyObject
        self._selected_poly: int | None = None
        self._selected_polys: set[int] = set()
        self._mirror_select_source_polys: set[int] = set()
        # geometry Edit Mode: owners with unsaved vertex edits
        self._geom_dirty: dict[str, object] = {}
        self._geom_original: dict[str, list[tuple[float, float, float]]] = {}
        # Model/texture editor UV state; saved only through verified BASE exports.
        self._uv_ctx: tuple | None = None
        self._uv_contexts: dict[tuple[str, int, int], tuple] = {}
        self._uv_original: dict[tuple[str, int, int], list[tuple[int, int]]] = {}
        self._vanm_uv_original: dict[
            tuple[str, int], list[tuple[int, int]]] = {}
        # Session-only logical material bindings; source files stay untouched.
        self._texture_original: dict[tuple[str, int, str], str] = {}
        self._tab_edit_selection: dict[str, set[int]] = {}
        self._setbas_context_item = None
        self._setbas_preview_active = False
        self._fx_preview_cache: dict[tuple, tuple[list[QImage], list[str]]] = {}
        self._mapping_dialog: QDialog | None = None
        self._picked_structure: tuple[str, int, int] | None = None
        self._geometry_clipboard = None
        # Unlike the geometry clipboard, this is an immutable dependency-aware
        # snapshot and intentionally survives loading another family.
        self._material_clipboard: MaterialBlockClipboard | None = None
        self._geometry_writer_capability_cache: dict[tuple, str] = {}
        self._topology_original: dict[str, dict] = {}
        self._onua_saved_state = None
        self._edit_undo_stack: list[dict] = []
        self._pending_origin_deltas: dict[str, tuple[float, float, float]] = {}
        self._edit_redo_stack: list[dict] = []
        self._history_replaying = False
        self._uv_history_before: dict[
            tuple[str, int, int], list[tuple[int, int]]] | None = None
        self._fx_elements: list[FxElement] = []
        self._snapshot_mode_active = False
        self._snapshot_custom_color: QColor | None = None
        self._snapshot_zoom_percent = 100
        self._snapshot_zoom_reference: float | None = None
        self._snapshot_view_action_state: dict[QAction, bool] | None = None
        self._skip_model_switch_warning = False
        self._entity_sound = None
        self._bundle_targets: dict[str, tuple[Path, Path]] = {}
        # Last successfully written standalone BASE per owner.  Subsequent
        # Overwrite / Export Asset Family operations build on this verified
        # snapshot so
        # already-saved UV and texture edits are not lost after the dirty
        # markers are cleared.
        self._bundle_base_snapshots: dict[str, bytes] = {}
        self._live_scale_dialog: LiveScaleDialog | None = None
        self._live_rotate_dialog: LiveRotateDialog | None = None
        self._asset_filter_expansion: dict[int, bool] | None = None
        # Asset Dependencies is a viewer/resolver, not a normal selection list.
        # The rows composing the active model keep a persistent visual focus
        # until the selected model owner changes.
        self._asset_focus_owner: str | None = None
        self._asset_focus_restoring = False
        self._texture_preview_cache: dict[tuple[int, str], str | None] = {}
        self._texture_qimage_cache: dict[tuple, QImage] = {}

        self.viewport = AssetViewport()
        from studio.rendering.gpu import add_renderer_badge
        self.renderer_badge = add_renderer_badge(self, self.viewport)
        self.viewport.statusMessage.connect(
            lambda text: self._notify(text, 4500)
        )
        self.viewport.polygonPickedDetailed.connect(self._on_polygon_picked)
        self.viewport.polygonStructurePicked.connect(
            self._on_polygon_structure_picked)
        self.viewport.polygonDeselected.connect(self._on_polygon_deselected)
        self.viewport.selectionCleared.connect(self._on_selection_cleared)
        self.viewport.objectPicked.connect(self._on_object_picked)
        self.viewport.emitterPicked.connect(self._on_emitter_picked)
        self.viewport.editModeChanged.connect(self._on_edit_mode_toggled)
        self.viewport.editSelectionChanged.connect(
            lambda _count: (self._sync_edit_action_states(),
                            self._refresh_shade_readout()))
        self.viewport.editSelectionDetailsChanged.connect(
            self._on_edit_selection_details_changed)
        self.viewport.geometryEdited.connect(self._on_geometry_edited)
        self.viewport.geometryCommandCommitted.connect(
            self._on_geometry_command_committed)
        self.viewport.originCommandCommitted.connect(
            self._on_geometry_command_committed)
        self.viewport.pastePreviewConfirmRequested.connect(
            self._confirm_paste_geometry)
        self.viewport.pastePreviewActiveChanged.connect(
            self._on_paste_preview_active_changed)
        self.viewport.movePlacementRequested.connect(
            self._move_selected_geometry)
        self.viewport.undoRequested.connect(self._undo_edit)
        self.viewport.redoRequested.connect(self._redo_edit)
        self.viewport.animationFrameChanged.connect(
            self._on_animation_frame_changed)
        self.viewport.editHint.connect(
            lambda text: self._notify(text, 30000)
        )
        self.viewport.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        self.viewport.customContextMenuRequested.connect(
            self._show_viewport_context_menu)

        self.asset_tree = QTreeWidget()
        from studio.ui.widgets import use_standard_list_style
        use_standard_list_style(self.asset_tree, selected_color=True)
        self.asset_tree.setSelectionMode(
            QAbstractItemView.SelectionMode.ExtendedSelection)
        enable_tree_sort(self.asset_tree)
        self.asset_tree.setHeaderLabels(["Asset", "Status", "Source / Path"])
        self.asset_tree.setItemDelegate(_ProblemRowDelegate(self.asset_tree))
        self.asset_tree.setUniformRowHeights(True)
        self.asset_tree.setIndentation(12)
        self.asset_tree.setAnimated(False)
        self.asset_tree.setIconSize(QSize(10, 10))
        self.asset_tree.setStyleSheet(
            self.asset_tree.styleSheet()
            + "QTreeWidget::item { padding-top: 0px; padding-bottom: 0px; "
            "padding-left: 1px; padding-right: 1px; }"
        )
        # The path column stays in the model (tooltips, filter) but is hidden:
        # Asset + Status always fit the panel without a scrollbar.
        asset_header = self.asset_tree.header()
        asset_header.setSectionsMovable(False)
        asset_header.setStretchLastSection(False)
        asset_header.setMinimumSectionSize(40)
        asset_header.setDefaultAlignment(
            Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)
        asset_header.setSectionResizeMode(0, QHeaderView.ResizeMode.Stretch)
        asset_header.setSectionResizeMode(
            1, QHeaderView.ResizeMode.ResizeToContents)
        self.asset_tree.setColumnHidden(2, True)
        self.asset_tree.setTextElideMode(Qt.TextElideMode.ElideMiddle)
        self.asset_tree.setHorizontalScrollBarPolicy(
            Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        self.asset_tree.itemSelectionChanged.connect(
            self._restore_asset_dependency_focus)
        self.asset_tree.itemClicked.connect(
            lambda item, _column: self._remember_component_selection(item))
        self.asset_tree.itemDoubleClicked.connect(self._on_tree_double_clicked)
        self.asset_tree.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        self.asset_tree.customContextMenuRequested.connect(
            self._show_asset_context_menu)
        from PySide6.QtWidgets import QLineEdit
        self.tree_search = QLineEdit()
        self.tree_search.setPlaceholderText("Filter objects/textures")
        self.tree_search.textChanged.connect(self._filter_asset_tree)
        self.texture_list = SortableListWidget()
        use_standard_list_style(self.texture_list)
        # The generic grey hover reads as "texture not loaded": this list uses the
        # theme's row hover color instead (rule in studio.qss).
        self.texture_list.setProperty("studioList", "textures")
        self.texture_list.setItemDelegate(_ProblemRowDelegate(self.texture_list))
        self.texture_list.setIconSize(QPixmap(96, 96).size())
        self.texture_list.setSelectionMode(
            QAbstractItemView.SelectionMode.ExtendedSelection)
        # Asset Textures is a compact resource browser. Long source paths wrap
        # inside the available width instead of forcing a horizontal scrollbar.
        self.texture_list.setWordWrap(True)
        self.texture_list.setHorizontalScrollBarPolicy(
            Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        self.texture_list.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        self.texture_list.customContextMenuRequested.connect(
            self._show_texture_context_menu)
        self.texture_list.itemClicked.connect(
            self._load_visual_texture_item)
        self.texture_list.itemClicked.connect(
            lambda item: self._remember_texture_selection(item))
        self.texture_list.itemDoubleClicked.connect(
            self._preview_visual_texture_item)
        self.setbas_tree = _BasResourceTree()
        enable_tree_sort(self.setbas_tree)
        self.setbas_tree.setHeaderLabels(["Resource", "Payload", "VP"])
        from studio.ui.widgets import use_resource_delegate
        use_resource_delegate(self.setbas_tree)
        self.setbas_tree.setSelectionBehavior(
            QAbstractItemView.SelectionBehavior.SelectRows)
        self.setbas_tree.setSelectionMode(
            QAbstractItemView.SelectionMode.ExtendedSelection)
        select_all_setbas = QAction(self.setbas_tree)
        select_all_setbas.setShortcut(QKeySequence.StandardKey.SelectAll)
        select_all_setbas.setShortcutContext(
            Qt.ShortcutContext.WidgetWithChildrenShortcut)
        select_all_setbas.triggered.connect(self.setbas_tree.selectAll)
        self.setbas_tree.addAction(select_all_setbas)
        self.setbas_tree.setIndentation(10)
        self.setbas_tree.setUniformRowHeights(True)
        self.setbas_tree.itemDoubleClicked.connect(
            self._on_setbas_item_double_clicked)
        # A single click only selects (updates VP info / button state, via
        # itemSelectionChanged below); previewing needs a double-click or
        # the context menu's "Preview", since many rows are plain graphic
        # files and a single click should not force-open them.
        self.setbas_tree.installEventFilter(self)
        self.setbas_tree.itemSelectionChanged.connect(
            self._sync_vp_controls)
        self.setbas_tree.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        self.setbas_tree.customContextMenuRequested.connect(
            self._show_setbas_context_menu)
        setbas_header = self.setbas_tree.header()
        setbas_header.setSectionsMovable(False)
        # The last column absorbs the remaining width, so the header never
        # leaves an empty trailing section.
        setbas_header.setStretchLastSection(True)
        setbas_header.setMinimumSectionSize(40)
        setbas_header.setDefaultAlignment(
            Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)
        for column in range(3):
            setbas_header.setSectionResizeMode(
                column, QHeaderView.ResizeMode.Interactive)
        # Resource and Payload fit their widest text; VP absorbs every pixel
        # left over, so long ID lists stay readable and no space stays empty.
        self.setbas_tree.setColumnWidth(0, 260)
        self.setbas_tree.setColumnWidth(1, 120)
        self.setbas_tree.setColumnWidth(2, 130)
        self.setbas_tree.setHorizontalScrollBarPolicy(
            Qt.ScrollBarPolicy.ScrollBarAsNeeded)
        self.poly_uv_label = QLabel("Select a polygon in the viewport.")
        self.poly_uv_label.setMinimumHeight(200)
        self.fx_combo = QComboBox()
        self.fx_combo.setToolTip(
            "Choose an ANM element to select it and edit its vertices.")
        self.fx_combo.currentIndexChanged.connect(self._on_fx_selected)
        self.blocks_list = IndexedListWidget()
        use_standard_list_style(self.blocks_list)
        self.blocks_list.sourceRowChanged.connect(self._on_block_selected)
        self.material_copy_button = QPushButton("Copy Material")
        self.material_copy_button.clicked.connect(self._copy_material_block)
        self.material_paste_button = QPushButton("Paste Material")
        self.material_paste_button.clicked.connect(self._paste_material_block)
        self.material_add_button = QPushButton("Add Compatible Slot")
        self.material_add_button.clicked.connect(self._add_material_slot)
        self.material_delete_button = QPushButton("Delete Material")
        self.material_delete_button.clicked.connect(
            self._delete_material_block)
        self.shade_spin = QSpinBox()
        self.shade_spin.setRange(0, 250)
        self.shade_spin.setSpecialValueText("Auto")
        self.shade_spin.setValue(0)
        self.shade_spin.setKeyboardTracking(False)
        self.shade_spin.setToolTip(
            "Real Urban Assault shade (0 = full light, 250 = darkest). "
            "Shows the average for multiple polygons, or 'Auto' while Auto Shade is on.")
        self.shade_spin.valueChanged.connect(self._on_shade_spin_changed)
        self.shade_auto_button = QPushButton("Auto Shade")
        self.shade_auto_button.setCheckable(True)
        self.shade_auto_button.setChecked(False)
        self.shade_auto_button.setToolTip(
            "Helper: switching it on (glowing) locks the slider and shades "
            "the selected polygons (all when none is selected) from the "
            "direction they face, like the original models (level 0). Off, which "
            "is the normal state: the slider and number show the level the "
            "selection really has, and you set it by hand, live. "
            "Flames, smoke and animated polygons are left alone.")
        self._shade_glow = QGraphicsDropShadowEffect(self.shade_auto_button)
        self._shade_glow.setOffset(0, 0)
        self.shade_auto_button.setGraphicsEffect(self._shade_glow)
        self.shade_auto_button.toggled.connect(self._on_shade_auto_toggled)
        self._shade_baseline: dict[int, int] = {}
        self._shade_slider_last = 0
        self._style_shade_auto_button()
        self.chunk_tree = QTreeWidget()
        use_standard_list_style(self.chunk_tree)
        enable_tree_sort(self.chunk_tree)
        self.chunk_tree.setHeaderLabels(["Chunk", "Size", "Offset"])
        self.warning_list = SortableListWidget()
        self.checks_list = SortableListWidget()
        self.log_list = SortableListWidget()
        for view in (self.warning_list, self.checks_list, self.log_list):
            use_standard_list_style(view)
        for widget in (
                self.blocks_list,
                self.warning_list, self.checks_list, self.log_list):
            widget.setContextMenuPolicy(
                Qt.ContextMenuPolicy.CustomContextMenu)
            widget.customContextMenuRequested.connect(
                lambda pos, source=widget:
                self._show_generic_item_context_menu(source, pos))
        # tool-side dependency choice profile (~/.openneouastudio), never asset-side
        self._profile = DependencyProfile()
        if self._profile.load_error:
            self.log_list.addItem(f"profile: {self._profile.load_error}")

        self._build_toolbar()
        self._build_layout()
        # The bottom-left status line is the canonical non-blocking operation
        # channel for the workbench. Keep it visually distinct from ordinary
        # labels without replacing confirmations that require a user choice.
        configure_operation_status_bar(self)
        self._sync_geometry_save_controls()
        self._notify(
            "Model exports are verified; overwriting a loose skeleton requires "
            "confirmation (File Backup menu: optional .bak copy).", 12000)

    def closeEvent(self, event) -> None:  # noqa: N802 - Qt override
        if self.viewport.paste_preview_active:
            self.viewport.cancel_paste_preview()
        # Hidden windows are common in focused UI tests and have never exposed
        # user-editable state. A visible workbench must not silently discard it.
        if self.isVisible() and not self._confirm_discard_geometry():
            event.ignore()
            return
        self._cancel_live_transforms()
        self._close_entity_sound()
        event.accept()

    # -- UI scaffolding --------------------------------------------------------

    def _notify(self, text: str, timeout: int = 5000) -> None:
        """Publish concise user-facing activity in the bottom status bar."""

        if text:
            self.statusBar().showMessage(text, timeout)


    def refresh_studio_theme(self) -> None:
        """Re-tint rows painted with theme colors (used textures, unresolved assets)."""

        if hasattr(self, "texture_list"):
            self._refresh_texture_usage_highlight()
        from studio.ui.widgets import mark_problem_item, PROBLEM_ROLE
        for view in (getattr(self, "asset_tree", None), getattr(self, "texture_list", None)):
            if view is None:
                continue
            items = ([view.item(i) for i in range(view.count())] if hasattr(view, "count")
                     else self._iter_tree_items(view))
            is_tree = hasattr(view, "topLevelItemCount")
            for item in items:
                if item is None:
                    continue
                mark_problem_item(
                    item, bool(item.data(0, PROBLEM_ROLE) if is_tree else item.data(PROBLEM_ROLE)),
                    columns=3 if is_tree else 1)
                if is_tree:
                    # Status text colors depend on the theme mode (darker shades on light themes).
                    status = item.text(1)
                    key = {"auto_loaded": "found", "loaded": "found", "resolved": "found",
                           "kept_for_session": "manual", "trial_loaded": "manual",
                           "failed_load": "decode failed", "skipped": "missing",
                           "unsupported_loader": "ambiguous"}.get(status, status)
                    color = _STATUS_COLORS.get(key)
                    if status and color is not None:
                        item.setForeground(1, color)

    @staticmethod
    def _iter_tree_items(tree):
        stack = [tree.topLevelItem(i) for i in range(tree.topLevelItemCount())]
        while stack:
            item = stack.pop()
            yield item
            stack.extend(item.child(i) for i in range(item.childCount()))


    # -- actions ---------------------------------------------------------------


    def _remember_output_folder(self, folder: str | Path) -> None:
        path = Path(folder)
        if path.is_file():
            path = path.parent
        self._last_output_directory = path
        if path.is_dir() and QMessageBox.question(
                self, "Export complete",
                f"Export finished:\n{path}\n\nOpen the output folder?",
                QMessageBox.StandardButton.Yes
                | QMessageBox.StandardButton.No,
                QMessageBox.StandardButton.Yes
        ) == QMessageBox.StandardButton.Yes:
            self._open_last_output_folder()

    def _open_last_output_folder(self) -> None:
        folder = self._last_output_directory
        if folder is None or not folder.is_dir():
            self._notify(
                "No extraction or conversion output folder is available yet.",
                7000)
            return
        if not QDesktopServices.openUrl(QUrl.fromLocalFile(str(folder))):
            QMessageBox.warning(
                self, "Could not open folder", str(folder))

    def _open_wireframe_editor(self) -> None:
        try:
            from wireframe_editor.window import WireframeEditorWindow
        except Exception as exc:
            QMessageBox.critical(
                self, "Wireframe Editor unavailable",
                f"The integrated editor could not be loaded.\n\n{exc}")
            return
        window = WireframeEditorWindow()
        window.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose, True)
        self._wireframe_windows.append(window)

        def forget(*_args) -> None:
            if window in self._wireframe_windows:
                self._wireframe_windows.remove(window)

        window.destroyed.connect(forget)
        window.show()
        window.raise_()
        window.activateWindow()

    def _open_entity_designer(self) -> None:
        try:
            from entity_designer import CollisionEditorWindow
        except Exception as exc:
            QMessageBox.critical(
                self, "Entity Designer unavailable",
                f"The integrated editor could not be loaded.\n\n{exc}")
            return
        window = CollisionEditorWindow()
        window.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose, True)
        self._collision_windows.append(window)

        def forget(*_args) -> None:
            if window in self._collision_windows:
                self._collision_windows.remove(window)

        window.destroyed.connect(forget)
        window.show()
        window.raise_()
        window.activateWindow()

    def _open_map_editor(self) -> None:
        """Open the integrated Map Editor in this Qt application."""

        try:
            from map_editor.editor import create_window
            window = create_window(parent=self)
        except Exception as exc:
            QMessageBox.critical(
                self, "Map Editor unavailable",
                f"The integrated editor could not be loaded.\n\n{exc}")
            return
        if window is None:
            return
        window.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose, True)
        self._map_editor_windows.append(window)

        def forget(*_args) -> None:
            if window in self._map_editor_windows:
                self._map_editor_windows.remove(window)

        window.destroyed.connect(forget)
        window.show()
        window.raise_()
        window.activateWindow()

    def open_bas_archive_dialog(self) -> None:
        """Import a read-only SET.BAS resource archive."""

        path = choose_bas_archive(self, self._last_directory)
        if not path:
            return
        from studio.ui.widgets import loading_resources
        with loading_resources(self, 'Loading BAS archive. Please wait…'):
            self.open_setbas(Path(path))

    def open_base(self, path: str | Path, *, confirm_discard: bool = True) -> None:
        base_path = Path(path)
        if base_path.name.casefold() == "set.bas" and confirm_discard:
            self.open_setbas(base_path)
            return
        if confirm_discard and not self._confirm_discard_geometry():
            return
        if self._family is None or self._family.base_path != base_path:
            # Overrides are per-asset session state; a different asset starts
            # clean so stale bindings cannot leak between files.
            self._overrides = {}
            self._trial_names = set()
            self._kept_names = set()
            self._skipped_names = set()
            self._auto_apply_saved_choices(base_path)
        self._last_directory = base_path.parent
        try:
            family = load_asset_family(base_path, self._extra_roots,
                                       self._overrides, self._setbas)
        except Exception as exc:
            QMessageBox.critical(
                self, "Load failed",
                f"No file was modified.\n\nUnexpected error:\n{exc}",
            )
            return
        self._set_family(family)

    def _game_folder(self) -> Path:
        """Where file pickers start: the game installation, once Studio knows it."""

        from map_editor import bootstrap

        install = bootstrap.installation()
        return install.root if install is not None else self._last_directory

    def _external_model_path(self) -> Path | None:
        path = self._family.base_path if self._family is not None else None
        if path is not None and Path(path).name.casefold() != "set.bas":
            return Path(path)
        return None

    def open_model_resources(self) -> None:
        if self._external_model_path() is not None:
            self.open_family_dialog(show_loaded=True)

    def open_family_dialog(self, *, show_loaded: bool = False) -> None:
        """Import a complete model: BASE plus its skeleton, textures and animations."""

        from studio.workbench.model_import import ModelImportDialog

        initial_base = self._external_model_path()
        loaded = self._family if show_loaded and initial_base is not None else None
        archive = loaded.setbas_archive if loaded is not None else self._setbas
        if loaded is not None and archive is not None and archive.path == initial_base:
            archive = None
        dialog = ModelImportDialog(
            self,
            initial_base=initial_base,
            initial_archive=archive,
            extra_roots=self._extra_roots,
            loaded_family=loaded,
        )
        if dialog.exec() != QDialog.DialogCode.Accepted:
            return
        self._import_model_family(dialog.selection())

    def _import_model_family(self, selection) -> None:
        """Load the model assembled by the guided import dialog."""

        base_path = Path(selection.base_path)
        if not self._confirm_discard_geometry():
            return
        if self._setbas is not selection.archive:
            self._setbas_preview_cache = None
        self._setbas = selection.archive
        self._overrides = dict(selection.overrides)
        self._last_directory = base_path.parent
        for root in selection.search_roots:
            if root not in self._extra_roots:
                self._extra_roots.append(root)
        from studio.ui.widgets import loading_resources
        with loading_resources(self, 'Loading model family. Please wait…'):
            try:
                family = load_asset_family(
                    base_path, self._extra_roots, self._overrides,
                    self._setbas)
            except Exception as exc:
                QMessageBox.critical(
                    self, "Load failed",
                    f"No file was modified.\n\nUnexpected error:\n{exc}",
                )
                return
        self._set_family(family)

    def _sync_close_archive_action(self) -> None:
        """Enable Close Current Resource while any Studio resource is open."""

        action = getattr(self, "close_bas_archive_action", None)
        if action is not None:
            action.setEnabled(self._setbas is not None or self._family is not None)

    def _close_archive_block_reason(self) -> str:
        """Workspace hook for operations that must finish before closing."""

        return ""

    def close_current_archive(self) -> None:
        """Unload the current resource and return to the empty workbench.

        This is deliberately a document close, not an application restart:
        user view preferences and session-level settings stay intact, while
        every resource/family/preview/edit state owned by the open document is
        discarded. SET.BAS is never modified.
        """

        if self._setbas is None and self._family is None:
            self._sync_close_archive_action()
            return
        reason = self._close_archive_block_reason()
        if reason:
            self._notify(reason, 10000)
            return
        if not self._confirm_discard_geometry():
            return

        self._cancel_live_transforms()
        self._clear_entity_sound_context()
        for dialog in list(self._preview_windows):
            try:
                dialog.close()
            except RuntimeError:
                pass
        self._preview_windows.clear()
        for attr in ("_base_dependency_dialog", "_mapping_dialog"):
            dialog = getattr(self, attr, None)
            if dialog is not None:
                try:
                    dialog.close()
                except RuntimeError:
                    pass
            setattr(self, attr, None)

        # Clear the shared viewport first so no stale edit/animation session can
        # reference objects that are about to be detached from the workbench.
        self.viewport.clear()

        self._family = None
        self._setbas = None
        self._setbas_preview_cache = None
        self._vp_embedded = None
        self._vp_source_path = None
        self._overrides.clear()
        self._trial_names.clear()
        self._kept_names.clear()
        self._skipped_names.clear()
        self._large_mode = False
        self._selected_owner = None
        self._owner_to_obj.clear()
        self._owner_to_item.clear()
        self._base_entry_names.clear()
        self._last_component_selection = None
        self._asset_focus_owner = None
        self._asset_focus_restoring = False
        self._asset_filter_expansion = None
        self._mapping_index = None
        self._workbench_obj = None
        self._selected_poly = None
        self._selected_polys.clear()
        self._mirror_select_source_polys.clear()
        self._geom_dirty.clear()
        self._geom_original.clear()
        self._topology_original.clear()
        self._geometry_clipboard = None
        self._material_clipboard = None
        self._uv_ctx = None
        self._uv_contexts.clear()
        if hasattr(self, "_uv_unified_groups"):
            self._uv_unified_groups.clear()
        self._uv_unified_proxy = None
        if hasattr(self, "viewport") and hasattr(self.viewport, "set_unified_uv_active"):
            self.viewport.set_unified_uv_active(False)
        self._uv_original.clear()
        self._vanm_uv_original.clear()
        self._texture_original.clear()
        self._tab_edit_selection.clear()
        self._setbas_context_item = None
        self._setbas_preview_active = False
        self._fx_preview_cache.clear()
        self._picked_structure = None
        self._geometry_writer_capability_cache.clear()
        self._edit_undo_stack.clear()
        self._pending_origin_deltas.clear()
        self._edit_redo_stack.clear()
        self._uv_history_before = None
        self._fx_elements.clear()

        self._bundle_targets.clear()
        self._bundle_base_snapshots.clear()
        self._texture_preview_cache.clear()
        self._texture_qimage_cache.clear()

        # Resource browsers and diagnostics belonging to the closed document.
        self.setbas_tree.clear()
        self.setbas_search.clear()
        self.asset_tree.clear()
        self.tree_search.clear()
        self.texture_list.clear()
        self.chunk_tree.clear()
        self.blocks_list.clear()
        self.warning_list.clear()
        self.checks_list.clear()

        self._set_vp_table(None, "unavailable")
        self.vp_selected_base_label.setText("-")
        self.vp_current_label.setText("-")
        self.setbas_extract_button.setEnabled(False)
        self.setbas_runtime_loose_button.setEnabled(False)
        self.setbas_onua_button.setEnabled(False)
        self.setbas_edit_dependencies_button.setEnabled(False)
        self.export_runtime_loose_action.setEnabled(False)

        self._sync_animation_controls()
        self._sync_geometry_save_controls()
        self._update_editor_status()
        self._update_reset_camera_action()
        self._sync_close_archive_action()
        self._set_document_title(None)
        self._notify(
            "Current resource closed. The workbench is empty.", 7000)


    def eventFilter(self, watched, event) -> bool:  # noqa: N802
        browser = getattr(self, "entity_browser", None)
        trees = (self.setbas_tree, getattr(browser, "tree", None))
        if (watched in trees and event.type() == QEvent.Type.KeyPress
                and event.key() in (Qt.Key.Key_Return, Qt.Key.Key_Enter)
                and event.modifiers() == Qt.KeyboardModifier.NoModifier
                and watched.state() != QAbstractItemView.State.EditingState):
            item = watched.currentItem()
            if item is None or (watched is self.setbas_tree and item.data(
                    0, _BAS_KIND_ROLE) not in ("base", "sklt.class", "bmpanim.class")):
                return super().eventFilter(watched, event)
            if not event.isAutoRepeat():
                self._toggle_list_animation()
            return True
        return super().eventFilter(watched, event)


if __name__ == "__main__":
    import sys

    from PySide6.QtWidgets import QApplication
    from studio.rendering.gpu import request_desktop_opengl
    from main import _open_startup_path

    request_desktop_opengl()
    app = QApplication(sys.argv)
    window = AssemblyWindow()
    window.show()
    if len(sys.argv) > 1:
        _open_startup_path(window, sys.argv[1])
    raise SystemExit(app.exec())
