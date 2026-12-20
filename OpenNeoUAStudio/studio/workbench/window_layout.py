"""AssemblyWindow mixin: toolbar and main layout construction, plus the diagnostics panel."""

from __future__ import annotations

from PySide6.QtCore import QPointF, QRectF, QSize, QTimer, Qt
from PySide6.QtGui import (
    QAction,
    QColor,
    QIcon,
    QImageWriter,
    QKeySequence,
    QPainter,
    QPalette,
    QPen,
    QPixmap,
    QPolygonF,
)
from PySide6.QtWidgets import (
    QApplication,
    QCheckBox,
    QComboBox,
    QFrame,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QPushButton,
    QScrollBar,
    QSizePolicy,
    QSlider,
    QSpinBox,
    QSplitter,
    QTabWidget,
    QToolBar,
    QVBoxLayout,
    QWidget,
)
from studio.formats.animation import FRAME_MAX_MS, FRAME_MIN_MS
from studio.rendering.asset_viewport import VIEW_MODES, VIEW_PRESETS
from studio.rendering.gizmo import ModelSpaceGizmo
from studio.rendering.playback import DEFAULT_ANIMATION_SPEED
from studio.rendering.snapshot_export import (
    pillow_supports_animated_webp,
    pillow_supports_static_webp,
)
from studio.ui.cursor_themes import studio_cursor
from studio.ui.playback_controls import (
    PlaybackAudioControl,
    PlaybackButton,
    PlaybackSpeedSpinBox,
    PlaybackStepButton,
)
from studio.ui.sorting import add_list_sort, sorted_list_panel
from studio.ui.tabs import PaletteTabStrip
from studio.ui.uv_editor import UVEditorWidget
from studio.ui.widgets import (
    CollapsibleSection,
    PresetNumberBox,
    ResponsiveButtonGrid as _ResponsiveButtonGrid,
    ViewportWidthScrollArea as _ViewportWidthScrollArea,
    create_import_bas_archive_action,
    install_standard_file_menu_tail,
)
from studio.workbench.common import (
    DIAGNOSTICS_MAX_HEIGHT,
    DIAGNOSTICS_OPEN_HEIGHT,
    _TransformStepSpinBox,
)


class _LayoutMixin:
    def _build_toolbar(self) -> None:
        # --- File menu: explicit import/export workflow ---
        file_menu = self.menuBar().addMenu("&File")
        self.file_menu = file_menu
        self.open_bas_archive_action = create_import_bas_archive_action(
            self, self.open_bas_archive_dialog)
        self.open_bas_archive_action.setText("Import Archive (.BAS)")
        # Retain the public action attribute used by existing integrations;
        # its UI meaning remains the read-only archive import.
        self.open_base_action = self.open_bas_archive_action
        # "Import Model" is the guided family import: the BASE entry point plus
        # its skeleton, textures and animations, resolved together against
        # loose files or an optional SET.BAS archive.
        self.open_family_action = QAction("Import Model (.BASE)", self)
        self.open_family_action.triggered.connect(self.open_family_dialog)
        self.import_onua_action = QAction("Import Whole Model from Archive (.ONUA)", self)
        self.import_onua_action.triggered.connect(self._import_onua_archive)

        self.file_import_menu = file_menu.addMenu("Import")
        for action in (
                self.open_bas_archive_action, self.open_family_action,
                self.import_onua_action):
            self.file_import_menu.addAction(action)

        # One shared Runtime Loose action is exposed from both File > Export
        # and Tools > BAS Archive.  Keeping one QAction means both entry
        # points always share the same enabled state and implementation.
        self.export_runtime_loose_action = QAction(
            "Extract Entire Current Set", self)
        self.export_runtime_loose_action.setEnabled(False)
        self.export_runtime_loose_action.triggered.connect(
            self._export_runtime_loose_set)
        # "Export Model" is the guided asset-family export (BASE, skeleton,
        # textures and animations as one portable package).
        self.export_model_action = QAction("Export Model", self)
        self.export_model_action.setEnabled(False)
        self.export_model_action.triggered.connect(self._save_model_as)
        self.save_asset_family_action = self.export_model_action
        self.export_onua_action = QAction("Export Full Model as Archive (.ONUA)", self)
        self.export_onua_action.setEnabled(False)
        self.export_onua_action.triggered.connect(self._export_onua_archive)
        self.overwrite_action = QAction("Overwrite", self)
        self.overwrite_action.setEnabled(False)
        self.overwrite_action.triggered.connect(self._overwrite_model)

        self.file_export_menu = file_menu.addMenu("Export")
        for action in (
                self.export_runtime_loose_action,
                self.export_model_action,
                self.export_onua_action,
                self.overwrite_action):
            self.file_export_menu.addAction(action)

        (self.close_bas_archive_action,
         self.exit_action) = install_standard_file_menu_tail(
            file_menu, self, close_archive_callback=self.close_current_archive)

        edit_menu = self.menuBar().addMenu("&Edit")
        self.edit_menu = edit_menu
        self.edit_menu = edit_menu
        self.edit_toggle_action = QAction("Edit Mode", self)
        self.edit_toggle_action.setCheckable(True)
        self.edit_toggle_action.setShortcut(QKeySequence("Tab"))
        self.edit_toggle_action.setShortcutContext(
            Qt.ShortcutContext.WindowShortcut)
        self.edit_toggle_action.toggled.connect(self._set_global_edit_mode)
        edit_menu.addAction(self.edit_toggle_action)
        edit_menu.addSeparator()
        self.edit_undo_action = QAction("Undo", self)
        self.edit_undo_action.setShortcut(QKeySequence.StandardKey.Undo)
        self.edit_undo_action.setShortcutContext(
            Qt.ShortcutContext.WindowShortcut)
        self.edit_undo_action.triggered.connect(self._undo_edit)
        edit_menu.addAction(self.edit_undo_action)
        self.edit_redo_action = QAction("Redo", self)
        self.edit_redo_action.setShortcuts([
            QKeySequence(QKeySequence.StandardKey.Redo),
            QKeySequence("Ctrl+Shift+Z"),
        ])
        self.edit_redo_action.setShortcutContext(
            Qt.ShortcutContext.WindowShortcut)
        self.edit_redo_action.triggered.connect(self._redo_edit)
        edit_menu.addAction(self.edit_redo_action)
        self.edit_reset_action = QAction("Reset Model", self)
        self.edit_reset_action.triggered.connect(self._reset_model)
        edit_menu.addAction(self.edit_reset_action)
        edit_menu.addSeparator()
        self.edit_select_all_action = QAction("Select All Geometry", self)
        self.edit_select_all_action.setStatusTip(
            "Select the whole model shape, protected ANM vertices included.")
        self.edit_select_all_action.triggered.connect(
            self.viewport.select_all_edit_vertices)
        edit_menu.addAction(self.edit_select_all_action)
        self.edit_select_none_action = QAction("Deselect All Geometry", self)
        self.edit_select_none_action.setStatusTip(
            "Clear the model geometry selection.")
        self.edit_select_none_action.triggered.connect(
            self.viewport.select_no_edit_vertices)
        edit_menu.addAction(self.edit_select_none_action)
        self.select_all_fx_action = QAction("Select All ANM", self)
        self.select_all_fx_action.setStatusTip(
            "Select every ANM element of the current model and no other "
            "geometry.")
        self.select_all_fx_action.triggered.connect(
            self._select_all_fx_elements)
        edit_menu.addAction(self.select_all_fx_action)
        self.deselect_all_fx_action = QAction("Deselect All ANM", self)
        self.deselect_all_fx_action.setStatusTip(
            "Remove every ANM element of the current model from the selection; "
            "other selected geometry stays selected.")
        self.deselect_all_fx_action.triggered.connect(
            self._deselect_all_fx_elements)
        edit_menu.addAction(self.deselect_all_fx_action)
        edit_menu.addSeparator()
        self.copy_geometry_action = QAction("Copy", self.viewport)
        self.copy_geometry_action.setShortcut(QKeySequence.StandardKey.Copy)
        self.copy_geometry_action.setShortcutContext(
            Qt.ShortcutContext.WidgetShortcut)
        self.copy_geometry_action.setStatusTip(
            "Copy the selected polygons and start a transparent placement preview.")
        self.copy_geometry_action.triggered.connect(self._copy_geometry)
        self.viewport.addAction(self.copy_geometry_action)
        edit_menu.addAction(self.copy_geometry_action)
        self.paste_geometry_action = QAction("Paste", self.viewport)
        self.paste_geometry_action.setShortcut(QKeySequence.StandardKey.Paste)
        self.paste_geometry_action.setShortcutContext(
            Qt.ShortcutContext.WidgetShortcut)
        self.paste_geometry_action.setStatusTip(
            "Confirm the current preview or start a new copy preview.")
        self.paste_geometry_action.triggered.connect(self._paste_geometry)
        self.viewport.addAction(self.paste_geometry_action)
        edit_menu.addAction(self.paste_geometry_action)
        self.cut_geometry_action = QAction("Cut", self.viewport)
        self.cut_geometry_action.setShortcut(QKeySequence.StandardKey.Cut)
        self.cut_geometry_action.setShortcutContext(
            Qt.ShortcutContext.WidgetShortcut)
        self.cut_geometry_action.setStatusTip(
            "Cut the selected polygons: copy them and remove them in one "
            "undoable step.")
        self.cut_geometry_action.triggered.connect(self._cut_geometry)
        self.viewport.addAction(self.cut_geometry_action)
        edit_menu.addAction(self.cut_geometry_action)
        self.delete_geometry_action = QAction("Delete", self.viewport)
        self.delete_geometry_action.setShortcut(
            QKeySequence(Qt.Key.Key_Delete))
        self.delete_geometry_action.setShortcutContext(
            Qt.ShortcutContext.WidgetShortcut)
        self.delete_geometry_action.setStatusTip(
            "Delete the selected polygons and compact unused vertices.")
        self.delete_geometry_action.triggered.connect(self._delete_geometry)
        self.viewport.addAction(self.delete_geometry_action)
        edit_menu.addAction(self.delete_geometry_action)
        self.add_fx_action = QAction("Add ANM", self)
        self.add_fx_action.setEnabled(False)
        self.add_fx_action.setStatusTip(
            "Add an ANM from this model or another model.")
        self.add_fx_action.triggered.connect(self._add_fx_element)
        edit_menu.addAction(self.add_fx_action)
        self.clone_fx_action = QAction("Clone ANM", self)
        self.clone_fx_action.triggered.connect(self._copy_geometry)
        edit_menu.addAction(self.clone_fx_action)
        self.mirror_fx_action = QAction("Mirror ANM", self)
        self.mirror_fx_action.setEnabled(False)
        self.mirror_fx_action.setStatusTip(
            "Show the selected ANM from both sides while keeping its forward direction.")
        self.mirror_fx_action.triggered.connect(self._mirror_fx_elements)
        edit_menu.addAction(self.mirror_fx_action)
        self.rename_fx_action = QAction("Rename ANM", self)
        self.rename_fx_action.triggered.connect(self._rename_selected_fx)
        edit_menu.addAction(self.rename_fx_action)
        for attr, label, handler in (
                ("add_emitter_action", "Add Emitter", self._add_emitter),
                ("replace_emitter_action", "Replace Emitter", self._replace_emitter),
                ("clone_emitter_action", "Clone Emitter", self._copy_emitter),
                ("edit_emitter_action", "Emitter Settings", self._edit_emitter_settings),
                ("delete_emitter_action", "Delete Emitter", self._delete_emitter)):
            action = QAction(label, self)
            action.setEnabled(False)
            action.triggered.connect(handler)
            setattr(self, attr, action)
            edit_menu.addAction(action)
        self.edit_move_action = QAction("Move", self)
        self.edit_move_action.setStatusTip(
            "Move selected vertices/polygons continuously in place (G); "
            "click or Enter confirms, Esc cancels.")
        self.edit_move_action.triggered.connect(self._move_selected_geometry)
        edit_menu.addAction(self.edit_move_action)
        self.edit_scale_action = QAction("Scale", self)
        self.edit_scale_action.triggered.connect(self._scale_selected_geometry)
        edit_menu.addAction(self.edit_scale_action)
        self.edit_rotate_action = QAction("Rotate", self)
        self.edit_rotate_action.triggered.connect(
            self._rotate_selected_geometry)
        edit_menu.addAction(self.edit_rotate_action)
        edit_menu.addSeparator()
        self.unify_uvs_action = QAction("Unify UVs", self)
        self.unify_uvs_action.setStatusTip(
            "Unify the selected polygon UVs into a single continuous contour.")
        self.unify_uvs_action.triggered.connect(
            lambda _checked=False: self._unify_selected_uvs())
        edit_menu.addAction(self.unify_uvs_action)
        edit_menu.addSeparator()
        self.edit_center_action = QAction("Set Origin to Model Center", self)
        self.edit_center_action.setStatusTip(
            "Set the model's bounding-box center as its origin (0, 0, 0) "
            "while keeping the model in place in the view. Undo restores "
            "the previous origin.")
        self.edit_center_action.triggered.connect(
            self._set_origin_to_model_center)
        edit_menu.addAction(self.edit_center_action)
        self.edit_center_selection_action = QAction(
            "Set Selection as Origin", self)
        self.edit_center_selection_action.setStatusTip(
            "Set the center of the selection as the model's origin "
            "(0, 0, 0) while keeping the model in place in the view. "
            "Undo restores the previous origin.")
        self.edit_center_selection_action.triggered.connect(
            self._set_selection_as_origin)
        edit_menu.addAction(self.edit_center_selection_action)

        view_menu = self.menuBar().addMenu("&View")
        self.view_menu = view_menu
        self.wire_check = self._checkable("Wire overlay",
                                          self.viewport.set_wire_overlay, True)
        self.cull_check = self._checkable("Backface cull",
                                          self.viewport.set_backface_cull,
                                          True)
        self.axes_check = self._checkable("Axes",
                                          self.viewport.set_show_axes, True)
        self.grid_check = self._checkable("Grid",
                                          self.viewport.set_show_grid, True)
        self.overlay_check = self._checkable(
            "Preview issues overlay", self.viewport.set_overlay_visible, True)
        self.mapping_diag_check = self._checkable(
            "Mapping diagnostics", self._set_mapping_diagnostics, True)
        for action in (self.wire_check, self.cull_check,
                       self.axes_check, self.grid_check,
                       self.overlay_check, self.mapping_diag_check):
            view_menu.addAction(action)
        self.retail_distance_fade_check = self._checkable(
            "Vanilla distance fade",
            self.viewport.set_retail_distance_fade, False)
        self.retail_distance_fade_check.setStatusTip(
            "Retail AREA distance fade recovered from the fork, disabled by default: "
            "AREA_FLAG_DPTHFADE faces use the vanilla gameplay profile "
            "visLimit 1400, fadeStart 800, fadeLength 600.")
        view_menu.addAction(self.retail_distance_fade_check)
        # Snapshot Studio reuses these exact QAction objects.  Their normal
        # viewport setters already own the feature state; this extra signal
        # only switches the Snapshot renderer out of clean-model-only mode
        # when one of the shared overlays is actually requested.
        for action in (self.wire_check, self.axes_check,
                       self.grid_check, self.overlay_check,
                       self.mapping_diag_check):
            action.toggled.connect(self._sync_snapshot_view_render_mode)
        view_menu.addSeparator()
        self.reset_camera_action = QAction("Reset View", self)
        self.reset_camera_action.setEnabled(False)
        self.reset_camera_action.triggered.connect(
            self._reset_view_and_gizmo)
        view_menu.addAction(self.reset_camera_action)

        tools_menu = self.menuBar().addMenu("&Tools")
        self.tools_menu = tools_menu
        setbas_tools_menu = tools_menu.addMenu("BAS Archive")
        extract_setbas_action = QAction("Extract Archive", self)
        extract_setbas_action.triggered.connect(self._extract_setbas_archive)
        setbas_tools_menu.addAction(extract_setbas_action)
        setbas_tools_menu.addAction(self.export_runtime_loose_action)
        open_output = QAction("Open Last Output Folder", self)
        open_output.triggered.connect(self._open_last_output_folder)
        setbas_tools_menu.addAction(open_output)

        conversion_menu = tools_menu.addMenu("Texture Conversion")
        conv_to_png = QAction("ILBM/VBMP > PNG", self)
        conv_to_png.triggered.connect(self._convert_ilbm_to_png_dialog)
        conversion_menu.addAction(conv_to_png)
        conv_vbmp_to_ilbm = QAction("VBMP > ILBM", self)
        conv_vbmp_to_ilbm.triggered.connect(
            self._convert_vbmp_to_ilbm_dialog)
        conversion_menu.addAction(conv_vbmp_to_ilbm)
        conv_to_ilbm = QAction("PNG > ILBM", self)
        conv_to_ilbm.triggered.connect(self._convert_png_to_ilbm_dialog)
        conversion_menu.addAction(conv_to_ilbm)

        self.wireframe_editor_action = QAction("Wireframe Editor", self)
        self.wireframe_editor_action.triggered.connect(
            self._open_wireframe_editor)
        self.integrated_editors_separator = tools_menu.addSeparator()
        tools_menu.addAction(self.wireframe_editor_action)
        self.entity_designer_action = QAction("Entity Designer", self)
        self.entity_designer_action.triggered.connect(
            self._open_entity_designer)
        tools_menu.addAction(self.entity_designer_action)
        self.map_editor_action = QAction("Map Editor", self)
        self.map_editor_action.triggered.connect(self._open_map_editor)
        tools_menu.addAction(self.map_editor_action)
        self.materials_action = QAction("Materials", self)
        self.materials_action.triggered.connect(self._show_materials)
        tools_menu.addAction(self.materials_action)

        diagnostics_menu = self.menuBar().addMenu("&Diagnostics")
        self.diagnostics_toggle_action = QAction(
            "Show Diagnostic Panel", self)
        self.diagnostics_toggle_action.triggered.connect(
            self._toggle_diagnostics_panel)
        diagnostics_menu.addAction(self.diagnostics_toggle_action)
        diagnostics_menu.addSeparator()
        self.clear_log_action = QAction("Clear Log", self)
        self.clear_log_action.triggered.connect(self._clear_diagnostics)
        diagnostics_menu.addAction(self.clear_log_action)

        # --- toolbar: essentials only ---
        toolbar = QToolBar("Workbench", self)
        toolbar.setMovable(False)
        self.addToolBar(Qt.ToolBarArea.TopToolBarArea, toolbar)

        self.global_undo_button = QPushButton("< Undo")
        self.global_undo_button.setEnabled(False)
        self.global_undo_button.setMinimumWidth(88)
        self.global_undo_button.setToolTip(
            "Undo the latest geometry, texture or UV edit.")
        self.global_undo_button.clicked.connect(self._undo_edit)
        toolbar.addWidget(self.global_undo_button)

        self.toolbar_reset_model_button = QPushButton("Reset Model")
        self.toolbar_reset_model_button.setEnabled(False)
        self.toolbar_reset_model_button.setToolTip(
            "Discard unsaved geometry, texture and UV edits for the current model.")
        self.toolbar_reset_model_button.clicked.connect(self._reset_model)
        toolbar.addWidget(self.toolbar_reset_model_button)

        self.global_redo_button = QPushButton("Redo >")
        self.global_redo_button.setEnabled(False)
        self.global_redo_button.setMinimumWidth(88)
        self.global_redo_button.setToolTip(
            "Redo the latest geometry, texture or UV edit.")
        self.global_redo_button.clicked.connect(self._redo_edit)
        toolbar.addWidget(self.global_redo_button)

        self.mode_combo = QComboBox()
        for mode in (candidate for candidate in VIEW_MODES
                     if candidate != "solid"):
            label = {
                "wireframe": "Wireframe",
                "materials": "Material groups",
                "textured": "Textured",
            }[mode]
            self.mode_combo.addItem(label, mode)
        self.mode_combo.setCurrentIndex(
            self.mode_combo.findData("textured"))
        self.mode_combo.currentIndexChanged.connect(
            self._on_view_mode_changed
        )
        self.viewport.set_mode("textured")
        toolbar.addWidget(QLabel(" View: "))
        toolbar.addWidget(self.mode_combo)

        toolbar.addWidget(QLabel(" View preset: "))
        self.toolbar_view_preset_combo = QComboBox()
        self.toolbar_view_preset_combo.addItems(VIEW_PRESETS)
        self.toolbar_view_preset_combo.currentTextChanged.connect(
            self._on_toolbar_view_preset_changed)
        self.viewport.manualCameraChanged.connect(
            self._on_manual_camera_changed)
        toolbar.addWidget(self.toolbar_view_preset_combo)
        self.toolbar_reset_view_button = QPushButton("Reset View")
        self.toolbar_reset_view_button.setEnabled(False)
        self.toolbar_reset_view_button.setToolTip(
            "Restore the camera to the original view used when this model "
            "was loaded.")
        self.toolbar_reset_view_button.clicked.connect(
            self._reset_view_and_gizmo)
        toolbar.addWidget(self.toolbar_reset_view_button)

        # Animation controls (enabled only when a VANM is loaded)
        anim_bar = QToolBar("Animation", self)
        anim_bar.setMovable(False)
        self.addToolBar(Qt.ToolBarArea.TopToolBarArea, anim_bar)
        self.animation_toolbar = anim_bar

        anim_bar.addWidget(QLabel(" Animation: "))
        self.play_button = PlaybackButton()
        self.play_button.setCheckable(True)
        self.play_button.setEnabled(False)
        self.play_button.setProperty("studioRole", "play")   # highlighted by studio.qss
        self.play_button.setToolTip(
            "Play / Pause: runs every animation and emitter preview of the model. "
            "It stays on through your edits until you press Pause.")
        self.play_button.toggled.connect(self._toggle_play)
        anim_bar.addWidget(self.play_button)

        self.step_button = PlaybackStepButton()
        self.step_button.setEnabled(False)
        self.step_button.clicked.connect(self.viewport.step_animation)
        anim_bar.addWidget(self.step_button)

        self.audio_control = PlaybackAudioControl(self)
        self.audio_control.audioChanged.connect(self._on_audio_changed)
        anim_bar.addWidget(self.audio_control)

        anim_bar.addWidget(QLabel(" Speed: "))
        self.speed_spin = PlaybackSpeedSpinBox()
        self.speed_spin.setRange(0.05, 8.0)
        self.speed_spin.setSingleStep(0.25)
        self.speed_spin.setValue(DEFAULT_ANIMATION_SPEED)
        self.speed_spin.valueChanged.connect(self._on_animation_speed_changed)
        anim_bar.addWidget(self.speed_spin)

    def _build_layout(self) -> None:
        tabs = QTabWidget()
        tabs.setDocumentMode(True)
        tabs.setMinimumWidth(330)

        # SET.BAS is a primary workflow, not an advanced diagnostic panel.
        setbas_panel = QWidget()
        setbas_layout = QVBoxLayout(setbas_panel)
        setbas_layout.setContentsMargins(3, 5, 3, 4)
        setbas_layout.setSpacing(4)
        from PySide6.QtWidgets import QLineEdit
        self.setbas_search = QLineEdit()
        self.setbas_search.setPlaceholderText(
            "Search embedded resources (name or class)")
        self.setbas_search.textChanged.connect(self._filter_setbas_tree)
        setbas_layout.addWidget(self.setbas_search)
        setbas_layout.addWidget(self.setbas_tree, 1)
        self.vp_source_label = QLabel("VP source: unavailable")
        self.vp_source_label.setWordWrap(True)
        setbas_layout.addWidget(self.vp_source_label)

        vp_edit_box = QGroupBox("VP Information")
        vp_edit_layout = QGridLayout(vp_edit_box)
        vp_edit_layout.setContentsMargins(5, 4, 5, 5)
        vp_edit_layout.addWidget(QLabel("Selected:"), 0, 0)
        self.vp_selected_base_label = QLabel("-")
        self.vp_selected_base_label.setTextInteractionFlags(
            Qt.TextInteractionFlag.TextSelectableByMouse)
        vp_edit_layout.addWidget(self.vp_selected_base_label, 0, 1, 1, 3)
        vp_edit_layout.addWidget(QLabel("VP in SET.BAS:"), 1, 0)
        self.vp_current_label = QLabel("-")
        self.vp_current_label.setTextInteractionFlags(
            Qt.TextInteractionFlag.TextSelectableByMouse)
        vp_edit_layout.addWidget(self.vp_current_label, 1, 1, 1, 3)
        setbas_layout.addWidget(vp_edit_box)

        setbas_buttons = QGridLayout()
        setbas_buttons.setHorizontalSpacing(4)
        self.setbas_extract_button = QPushButton("Extract File")
        self.setbas_extract_button.setToolTip(
            "Extract just the selected resource(s) as-is (BASE included); "
            "does not gather a model's other resources.")
        self.setbas_extract_button.clicked.connect(
            self._extract_setbas_selected)
        self.setbas_extract_button.setEnabled(False)
        setbas_buttons.addWidget(self.setbas_extract_button, 0, 0)
        self.setbas_runtime_loose_button = QPushButton("Extract Loose Set")
        self.setbas_runtime_loose_button.clicked.connect(
            self._export_runtime_loose_set)
        self.setbas_runtime_loose_button.setEnabled(False)
        setbas_buttons.addWidget(self.setbas_runtime_loose_button, 0, 1)
        self.setbas_export_model_button = QPushButton("Export Model")
        self.setbas_export_model_button.setToolTip(
            "Export the selected BASE and all its resources as a loose, "
            "unpacked model (not a single .ONUA archive).")
        self.setbas_export_model_button.setEnabled(False)
        self.setbas_export_model_button.clicked.connect(
            self._export_selected_setbas_model)
        setbas_buttons.addWidget(self.setbas_export_model_button, 1, 0)
        self.setbas_onua_button = QPushButton(
            "Export Model as Archive (.ONUA)")
        self.setbas_onua_button.setToolTip(
            "Pack the selected BASE and all its resources (skeletons, textures, "
            "animations) into one .ONUA archive.")
        self.setbas_onua_button.setEnabled(False)
        self.setbas_onua_button.clicked.connect(
            self._export_selected_setbas_base_onua)
        setbas_buttons.addWidget(self.setbas_onua_button, 1, 1)
        self.setbas_edit_dependencies_button = QPushButton(
            "Edit BASE Dependencies")
        self.setbas_edit_dependencies_button.setEnabled(False)
        self.setbas_edit_dependencies_button.clicked.connect(
            self._edit_selected_setbas_base_dependencies)
        setbas_buttons.addWidget(
            self.setbas_edit_dependencies_button, 2, 0, 1, 2)
        setbas_layout.addLayout(setbas_buttons)

        # Asset family browser moved to the right so the 3D viewport gets the
        # whole left/centre area.
        asset_panel = QWidget()
        asset_layout = QVBoxLayout(asset_panel)
        asset_layout.setContentsMargins(2, 2, 2, 2)
        asset_layout.setSpacing(2)
        asset_layout.addWidget(self.tree_search)
        asset_layout.addWidget(self.asset_tree, 1)

        textures_panel = QWidget()
        textures_layout = QVBoxLayout(textures_panel)
        textures_layout.setContentsMargins(5, 5, 5, 5)
        textures_layout.setSpacing(4)
        textures_layout.addWidget(self.texture_list, 1)
        self.texture_export_button = QPushButton("Export Selected as PNG")
        self.texture_export_button.clicked.connect(self._export_texture_png)
        textures_layout.addWidget(self.texture_export_button)

        model_panel = QWidget()
        model_layout = QVBoxLayout(model_panel)
        model_layout.setContentsMargins(5, 5, 5, 5)
        model_layout.setSpacing(6)

        self.poly_id_box = QGroupBox("Poly ID")
        self.poly_id_box.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Preferred)
        poly_id_row = QHBoxLayout(self.poly_id_box)
        self.poly_id_row_layout = poly_id_row
        self.poly_id_spin = QSpinBox()
        self.poly_id_spin.setRange(0, 0)
        self.poly_id_spin.setEnabled(False)
        self.poly_id_spin.setKeyboardTracking(False)
        self.poly_id_spin.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.poly_id_spin.setMinimumWidth(72)
        self.poly_id_spin.setMaximumWidth(96)
        self.poly_id_spin.setToolTip(
            "Select and inspect a polygon by its persistent zero-based ID.")
        self.poly_id_spin.valueChanged.connect(self._on_poly_id_changed)
        self.poly_id_spin.editingFinished.connect(
            lambda: self._on_poly_id_changed(self.poly_id_spin.value()))
        # The spin box alone (its own arrows step the polygon), centered in the group.
        poly_id_row.addStretch(1)
        poly_id_row.addWidget(self.poly_id_spin)
        poly_id_row.addStretch(1)
        model_layout.addWidget(self.poly_id_box)

        gizmo_box = QGroupBox("Transform")
        self.transform_box = gizmo_box
        gizmo_box.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Preferred)
        gizmo_layout = QVBoxLayout(gizmo_box)
        gizmo_layout.setContentsMargins(5, 4, 5, 4)
        gizmo_layout.setSpacing(4)
        self._transform_mode = "move"
        self._transform_steps = {
            "move": 0.50,
            "rotate": 1.0,
            "scale": 1.0,
        }
        self.model_gizmo = ModelSpaceGizmo()
        self.model_gizmo.setEnabled(False)
        self.model_gizmo.nudgeStarted.connect(self._begin_gizmo_nudge)
        self.model_gizmo.directionTriggered.connect(self._apply_gizmo_nudge)
        self.model_gizmo.nudgeFinished.connect(self._finish_gizmo_nudge)
        self._sync_gizmo_camera()
        gizmo_layout.addWidget(self.model_gizmo)
        intensity_row = QHBoxLayout()
        intensity_row.setSpacing(4)
        self.transform_step_label = QLabel("Move step")
        intensity_row.addWidget(self.transform_step_label)
        self.gizmo_intensity_slider = QSlider(Qt.Orientation.Horizontal)
        self.gizmo_intensity_slider.setRange(0, 1000)
        self.gizmo_intensity_slider.setValue(
            self._gizmo_intensity_to_slider(0.50))
        self.gizmo_intensity_slider.setToolTip(
            "Set the click and hold-repeat distance in model-space units.")
        self.gizmo_intensity_spin = _TransformStepSpinBox()
        self.gizmo_intensity_spin.setRange(0.001, 1000.0)
        self.gizmo_intensity_spin.setDecimals(4)
        self.gizmo_intensity_spin.setSingleStep(0.1)
        self.gizmo_intensity_spin.setValue(0.50)
        self.gizmo_intensity_spin.setSuffix(" model units")
        self.gizmo_intensity_spin.setMinimumWidth(135)
        self.gizmo_intensity_spin.setToolTip(
            "Type the exact movement distance applied by each gizmo nudge.")
        self.gizmo_intensity_slider.valueChanged.connect(
            self._set_gizmo_intensity_from_slider)
        self.gizmo_intensity_spin.valueChanged.connect(
            self._set_gizmo_slider_from_intensity)
        intensity_row.addWidget(self.gizmo_intensity_slider, 1)
        intensity_row.addWidget(self.gizmo_intensity_spin)
        gizmo_layout.addLayout(intensity_row)
        transform_options = QGridLayout()
        self._transform_options_layout = transform_options
        transform_options.setContentsMargins(0, 0, 0, 0)
        transform_options.setHorizontalSpacing(12)
        transform_options.setVerticalSpacing(3)
        self.auto_align_check = QCheckBox("Auto Align")
        self.auto_align_check.setChecked(True)
        self.auto_align_check.setToolTip(
            "Snap direct viewport editing to nearby model-space alignment "
            "targets. Gizmo actions always apply their exact configured step.")
        self.auto_align_check.toggled.connect(
            self.viewport.set_auto_align_enabled)
        self.viewport.set_auto_align_enabled(True)
        transform_options.addWidget(self.auto_align_check, 0, 1)
        self.mirror_select_check = QCheckBox("Mirror Select")
        self.mirror_select_check.setChecked(False)
        self.mirror_select_check.setEnabled(False)
        self.mirror_select_check.setToolTip(
            "Keep selected geometry and automatically add every matching "
            "counterpart across the combined X, Y and Z symmetry planes.")
        self.mirror_select_check.toggled.connect(
            self._on_mirror_select_toggled)
        transform_options.addWidget(self.mirror_select_check, 0, 0)
        for column in range(3):
            transform_options.setColumnStretch(column, 1)
        gizmo_layout.addLayout(transform_options)
        mode_row = QHBoxLayout()
        mode_row.setSpacing(3)
        self.transform_mode_buttons = {}
        for mode, label in (
                ("move", "Move"), ("rotate", "Rotate"), ("scale", "Scale")):
            button = QPushButton(label)
            button.setCheckable(True)
            button.setChecked(mode == "move")
            button.setMinimumHeight(25)
            button.clicked.connect(
                lambda _checked=False, selected=mode:
                self._set_transform_mode(selected))
            self.transform_mode_buttons[mode] = button
            mode_row.addWidget(button)
        gizmo_layout.addLayout(mode_row)
        self.viewport.set_direct_transform("move", 0.50)
        self._apply_transform_mode_colors()
        model_layout.addWidget(gizmo_box)

        origin_box = QGroupBox("Origin")
        center_row = QHBoxLayout(origin_box)
        center_row.setContentsMargins(5, 4, 5, 5)
        center_row.setSpacing(3)
        self.center_origin_button = QPushButton("Set Origin to Model Center")
        self.center_origin_button.setEnabled(False)
        self.center_origin_button.setToolTip(
            self.edit_center_action.statusTip())
        self.center_origin_button.clicked.connect(
            self.edit_center_action.trigger)
        self.center_selection_button = QPushButton("Set Selection as Origin")
        self.center_selection_button.setEnabled(False)
        self.center_selection_button.setToolTip(
            "Set the center of the selection as the model's origin "
            "(0, 0, 0) while keeping the model in place in the view. "
            "Undo restores the previous origin.")
        self.center_selection_button.clicked.connect(
            self.edit_center_selection_action.trigger)
        center_row.addWidget(self.center_origin_button)
        center_row.addWidget(self.center_selection_button)
        model_layout.addWidget(origin_box)

        shade_box = QGroupBox("Shade")
        shade_layout = QVBoxLayout(shade_box)
        shade_layout.setContentsMargins(5, 4, 5, 5)
        shade_layout.setSpacing(4)
        slider_row = QHBoxLayout()
        slider_row.setSpacing(6)
        self.shade_spin.setMinimumWidth(72)
        self.shade_spin.setMaximumWidth(86)
        slider_row.addWidget(self.shade_spin)
        slider_row.addWidget(QLabel("Lighter"))
        self.shade_slider = QSlider(Qt.Orientation.Horizontal)
        self.shade_slider.setRange(0, 250)
        self.shade_slider.setValue(0)
        self.shade_slider.setMinimumWidth(80)
        self.shade_slider.setToolTip(
            "Real Urban Assault shade (0 = full light, 250 = darkest). "
            "Drag to lighten (left) or darken (right) all selected polygons "
            "together (all polygons when none is selected), keeping their "
            "relative shading.")
        self.shade_slider.valueChanged.connect(self._on_shade_slider_moved)
        self.shade_slider.sliderPressed.connect(self._on_shade_slider_pressed)
        self.shade_slider.sliderReleased.connect(self._on_shade_slider_released)
        slider_row.addWidget(self.shade_slider, 1)
        slider_row.addWidget(QLabel("Darker"))
        self.shade_sep_label = QLabel("|")
        slider_row.addWidget(self.shade_sep_label)
        self.shade_range_label = QLabel("Range: -")
        self.shade_range_label.setToolTip(
            "Real Urban Assault shade range (min-max) and average across "
            "the targeted polygons (0-250).")
        slider_row.addWidget(self.shade_range_label)
        shade_layout.addLayout(slider_row)
        shade_layout.addWidget(self.shade_auto_button)

        fx_box = QGroupBox("ANM")
        fx_layout = QVBoxLayout(fx_box)
        fx_layout.setContentsMargins(5, 4, 5, 5)
        fx_layout.setSpacing(4)
        self.model_texture_label = QLabel("Current Texture: -")
        self.model_texture_label.setWordWrap(True)
        fx_layout.addWidget(self.model_texture_label)
        self.fx_combo.setMinimumWidth(0)
        self.fx_combo.setSizePolicy(
            QSizePolicy.Policy.Ignored,
            QSizePolicy.Policy.Fixed,
        )
        fx_layout.addWidget(self.fx_combo)
        self.fx_combo.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        self.fx_combo.customContextMenuRequested.connect(
            self._show_fx_combo_context_menu)
        self.add_fx_button = QPushButton("Add ANM")
        self.add_fx_button.setEnabled(False)
        self.add_fx_button.setToolTip(
            "Browse ANM animations from the active set, current model or an external file.")
        self.add_fx_button.clicked.connect(self.add_fx_action.trigger)
        self.clone_fx_button = QPushButton("Clone ANM")
        self.clone_fx_button.setEnabled(False)
        self.clone_fx_button.clicked.connect(self.clone_fx_action.trigger)
        self.mirror_fx_button = QPushButton("Mirror ANM")
        self.mirror_fx_button.setEnabled(False)
        self.mirror_fx_button.setToolTip(
            "Add a back face with the same ANM and forward direction. The operation can be undone.")
        self.mirror_fx_button.clicked.connect(self.mirror_fx_action.trigger)
        self.delete_fx_button = QPushButton("Delete ANM")
        self.delete_fx_button.setEnabled(False)
        self.delete_fx_button.setToolTip(
            "Delete the complete editable ANM element selected in the list. "
            "The operation can be undone.")
        self.delete_fx_button.clicked.connect(
            self._delete_selected_fx_element)
        self.load_texture_button = QPushButton("Replace Texture")
        self.load_texture_button.setEnabled(False)
        self.load_texture_button.setToolTip(
            "Replace the texture only on the selected polygon segments. "
            "Select multiple segments to update them together.")
        self.load_texture_button.clicked.connect(self._load_model_texture)
        fx_layout.addWidget(_ResponsiveButtonGrid([
            self.add_fx_button,
            self.clone_fx_button,
            self.mirror_fx_button,
            self.delete_fx_button,
            self.load_texture_button,
        ]))
        emitter_box = QGroupBox("Emitters")
        fx_layout = QVBoxLayout(emitter_box)
        fx_layout.setContentsMargins(5, 4, 5, 5)
        fx_layout.setSpacing(4)
        self.emitter_combo = QComboBox()
        self.emitter_combo.addItem("No emitter selected")
        self.emitter_combo.setEnabled(False)
        self.emitter_combo.setSizePolicy(
            QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Fixed)
        self.emitter_combo.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.emitter_combo.customContextMenuRequested.connect(
            self._show_emitter_context_menu)
        self.emitter_combo.currentIndexChanged.connect(self._on_emitter_selected)
        self._setup_emitter_preview()
        fx_layout.addWidget(self.emitter_combo)
        emitter_buttons = []
        for action, label in (
                (self.add_emitter_action, "Add Emitter"),
                (self.replace_emitter_action, "Replace Emitter"),
                (self.delete_emitter_action, "Delete Emitter"),
                (self.edit_emitter_action, "Settings")):
            button = QPushButton(label)
            button.setEnabled(action.isEnabled())
            button.clicked.connect(action.trigger)
            action.changed.connect(
                lambda button=button, action=action: button.setEnabled(action.isEnabled()))
            emitter_buttons.append(button)
        fx_layout.addWidget(_ResponsiveButtonGrid(emitter_buttons))
        # Emitters sit above the ANM box.
        model_layout.addWidget(emitter_box)
        model_layout.addWidget(fx_box)
        model_layout.addWidget(shade_box)

        uv_box = QGroupBox("ANM, Emitters and Textures · Preview and Editor")
        uv_layout = QVBoxLayout(uv_box)
        uv_layout.setContentsMargins(5, 5, 5, 5)
        self.uv_editor = UVEditorWidget()
        self.uv_editor.loopsChanged.connect(self._on_uv_changed)
        self.uv_editor.placementFinished.connect(self._on_uv_placement_finished)
        self.uv_editor.placementCancelled.connect(self._on_uv_placement_cancelled)
        self.uv_editor.editFinished.connect(self._on_uv_edit_finished)
        self.uv_editor.selectionChanged.connect(
            self._sync_uv_add_vertex_button)
        self.uv_editor.selectionChanged.connect(
            self._sync_3d_vertices_from_unified_uv)
        self.uv_editor.handleContextMenuRequested.connect(
            self._show_uv_handle_context_menu)
        self.uv_editor.backgroundContextMenuRequested.connect(
            self._show_uv_background_context_menu)
        uv_canvas = QGridLayout()
        uv_canvas.setSpacing(1)
        uv_horizontal = QScrollBar(Qt.Orientation.Horizontal)
        uv_vertical = QScrollBar(Qt.Orientation.Vertical)
        self.uv_editor.set_scrollbars(uv_horizontal, uv_vertical)
        uv_canvas.addWidget(self.uv_editor, 0, 0)
        uv_canvas.addWidget(uv_vertical, 0, 1)
        uv_canvas.addWidget(uv_horizontal, 1, 0)
        uv_canvas.setRowStretch(0, 1)
        uv_canvas.setColumnStretch(0, 1)
        uv_layout.addLayout(uv_canvas, 1)
        self.uv_phase_combo = QComboBox()
        self.uv_phase_combo.setMinimumWidth(85)
        self.uv_phase_combo.setToolTip(
            "Choose which UV phase is visible. All UV Phases is the default.")
        self.uv_phase_combo.activated.connect(self._select_uv_phase)
        phase_row = QHBoxLayout()
        phase_row.addWidget(self.uv_phase_combo, 1)
        uv_layout.addLayout(phase_row)
        timing = QGridLayout()
        timing.setColumnStretch(1, 1)
        for row, label, slot in ((0, "Frame Time", self._set_uv_phase_duration),
                                 (1, "Loop Gap", self._set_uv_loop_gap)):
            slider = QSlider(Qt.Orientation.Horizontal)
            slider.setRange(FRAME_MIN_MS, 10000)
            slider.setTracking(False)
            spin = QSpinBox()
            spin.setRange(0, FRAME_MAX_MS)
            spin.setSuffix(" ms")
            spin.setFixedWidth(max(spin.sizeHint().width() + 16,
                                   spin.fontMetrics().horizontalAdvance(f"{FRAME_MAX_MS} ms") + 64))
            spin.setKeyboardTracking(False)
            spin.setEnabled(False)
            slider.setEnabled(False)
            slider.valueChanged.connect(spin.setValue)
            spin.valueChanged.connect(slot)
            timing.addWidget(QLabel(label), row, 0)
            timing.addWidget(slider, row, 1)
            timing.addWidget(spin, row, 2)
            if row == 0:
                self.uv_speed_spin, self.uv_speed_slider = spin, slider
                spin.setToolTip("Duration of each selected visible frame. Zero uses one native tick.")
            else:
                self.uv_gap_spin, self.uv_gap_slider = spin, slider
                spin.setToolTip("Time the effect stays off between cycles. Zero removes the gap.")
        uv_layout.addLayout(timing)
        self.uv_add_phase_button = QPushButton("Add UV Phase")
        self.uv_add_phase_button.setToolTip(
            "Copy the selected or playing frame to a free area on its texture.")
        self.uv_delete_phase_button = QPushButton("Delete UV Phase")
        self.uv_delete_phase_button.setToolTip(
            "Remove the selected or playing frame from the ANM timeline.")
        for button, duplicate in ((self.uv_add_phase_button, True),
                                  (self.uv_delete_phase_button, False)):
            button.setEnabled(False)
            button.clicked.connect(
                lambda _checked=False, duplicate=duplicate:
                self._change_uv_phase(duplicate=duplicate))
        uv_layout.addWidget(_ResponsiveButtonGrid([
            self.uv_add_phase_button, self.uv_delete_phase_button,
        ]))
        self.emitter_stage_combo = QComboBox()
        self.emitter_stage_combo.hide()
        self.emitter_stage_combo.currentIndexChanged.connect(self._show_emitter_stage)
        uv_layout.addWidget(self.emitter_stage_combo)
        self.uv_auto_align_check = QCheckBox("Auto Align UV")
        self.uv_auto_align_check.setChecked(True)
        self.uv_auto_align_check.setToolTip(
            "Snap UV handles using screen-distance guides. Hold Alt while "
            "dragging to bypass snapping temporarily.")
        self.uv_auto_align_check.toggled.connect(
            self.uv_editor.set_auto_align_enabled)
        phase_row.addWidget(self.uv_auto_align_check)
        self.uv_rotate_preview_button = QPushButton(self.uv_editor)
        self.uv_rotate_preview_button.setFixedSize(32, 32)
        self.uv_rotate_preview_button.setIconSize(QSize(22, 22))
        self.uv_rotate_preview_button.setCursor(studio_cursor("point"))
        self.uv_rotate_preview_button.setStyleSheet(
            "QPushButton { background-color: rgba(28, 32, 38, 195); "
            "border: 1px solid rgba(255, 255, 255, 55); border-radius: 6px; padding: 0px; }"
            "QPushButton:hover { background-color: rgba(46, 54, 66, 230); "
            "border: 1px solid rgba(120, 210, 255, 160); }"
            "QPushButton:pressed { background-color: rgba(20, 24, 30, 235); }")
        app_instance = QApplication.instance()
        icon_color = (
            app_instance.palette().color(QPalette.ColorRole.ButtonText)
            if app_instance is not None
            else self.palette().color(QPalette.ColorRole.ButtonText)
        )
        self.uv_rotate_preview_button.setIcon(
            self._make_rotate_90_icon(icon_color, 24))
        self.uv_rotate_preview_button.setToolTip(
            "Rotate texture preview 90° (visual only; does not modify UVs).")
        self.uv_rotate_preview_button.clicked.connect(
            self._rotate_uv_preview_90)
        self.uv_editor.set_corner_widget(self.uv_rotate_preview_button)
        self.uv_add_vertex_button = QPushButton("Add Vertex")
        self.uv_add_vertex_button.setEnabled(False)
        self.uv_add_vertex_button.clicked.connect(self._add_uv_vertex)
        self.uv_delete_vertex_button = QPushButton("Delete Vertex")
        self.uv_delete_vertex_button.setEnabled(False)
        self.uv_delete_vertex_button.clicked.connect(self._delete_uv_vertex)
        self.uv_unify_button = QPushButton("Unify UVs")
        self.uv_unify_button.setEnabled(False)
        self.uv_unify_button.clicked.connect(
            lambda _checked=False: self._unify_selected_uvs())
        self.uv_revert_button = QPushButton("Revert Selected UV")
        self.uv_revert_button.setEnabled(False)
        self.uv_revert_button.clicked.connect(self._revert_selected_uv)
        self.uv_reset_all_button = QPushButton("Reset UV")
        self.uv_reset_all_button.setEnabled(False)
        self.uv_reset_all_button.clicked.connect(self._reset_all_uvs)
        uv_layout.addWidget(_ResponsiveButtonGrid([
            self.uv_unify_button,
            self.uv_revert_button,
            self.uv_reset_all_button,
        ]))
        model_layout.addWidget(uv_box, 1)

        save_buttons = QHBoxLayout()
        save_buttons.setSpacing(5)
        self.model_save_button = QPushButton("Overwrite")
        self.model_save_button.setEnabled(False)
        self.model_save_button.clicked.connect(self._overwrite_model)
        save_buttons.addWidget(self.model_save_button, 1)
        self.model_save_as_button = QPushButton(
            "Export Model")
        self.model_save_as_button.setEnabled(False)
        self.model_save_as_button.setToolTip(
            "Export a portable BASE package with SKLT, ILBM, VANM, SET "
            "palette/remaps, manifest and isolated round-trip validation.")
        self.model_save_as_button.clicked.connect(self._save_model_as)
        save_buttons.addWidget(self.model_save_as_button, 1)
        model_layout.addLayout(save_buttons)

        # Materials panel: the MappingIndex summary and the material block tools.
        mapping_panel = QWidget()
        mapping_layout = QVBoxLayout(mapping_panel)
        mapping_layout.setContentsMargins(5, 5, 5, 5)
        mapping_layout.setSpacing(4)
        mapping_overview = QGroupBox("Mapping Overview")
        overview_layout = QVBoxLayout(mapping_overview)
        overview_layout.setContentsMargins(6, 6, 6, 6)
        overview_layout.setSpacing(4)
        self.mapping_diagnostics_label = QLabel()
        self.mapping_diagnostics_label.setWordWrap(True)
        overview_layout.addWidget(self.mapping_diagnostics_label)
        self._update_mapping_diagnostics_summary()
        self.poly_uv_label.setMinimumHeight(90)
        self.poly_uv_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        # Ignored: the picture takes the space that is left and never pushes the
        # list and the material buttons below it out of the window.
        self.poly_uv_label.setSizePolicy(
            QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Ignored)
        overview_layout.addWidget(self.poly_uv_label, 1)
        self.blocks_list.setMaximumHeight(145)
        add_list_sort(overview_layout, self.blocks_list, label="Block")
        material_tools = _ResponsiveButtonGrid([
            self.material_copy_button,
            self.material_paste_button,
            self.material_add_button,
            self.material_delete_button,
        ])
        overview_layout.addWidget(material_tools, 0)
        mapping_layout.addWidget(mapping_overview, 1)


        snapshot_panel = QWidget()
        snapshot_layout = QVBoxLayout(snapshot_panel)
        snapshot_layout.setContentsMargins(5, 5, 5, 5)
        snapshot_layout.setSpacing(4)
        studio_box = QGroupBox("Photo Studio")
        studio_layout = QVBoxLayout(studio_box)
        studio_layout.setContentsMargins(6, 6, 6, 6)
        studio_layout.setSpacing(5)

        view_box = QGroupBox("View Preset")
        view_layout = QGridLayout(view_box)
        view_layout.setHorizontalSpacing(5)
        view_layout.setVerticalSpacing(4)
        self.snapshot_view_combo = QComboBox()
        self.snapshot_view_combo.addItems(VIEW_PRESETS)
        self.snapshot_view_combo.currentTextChanged.connect(
            self._on_snapshot_preset_changed)
        view_layout.addWidget(self.snapshot_view_combo, 0, 0, 1, 2)
        view_layout.addWidget(QLabel("Zoom:"), 1, 0)
        self.snapshot_zoom_spin = QSpinBox()
        self.snapshot_zoom_spin.setRange(25, 300)
        self.snapshot_zoom_spin.setSuffix("%")
        self.snapshot_zoom_spin.setValue(100)
        self.snapshot_zoom_spin.valueChanged.connect(
            self._on_snapshot_zoom_changed)
        view_layout.addWidget(self.snapshot_zoom_spin, 1, 1)
        self.snapshot_zoom_slider = QSlider(Qt.Orientation.Horizontal)
        self.snapshot_zoom_slider.setRange(25, 300)
        self.snapshot_zoom_slider.setValue(100)
        self.snapshot_zoom_slider.setSingleStep(1)
        self.snapshot_zoom_slider.setPageStep(10)
        self.snapshot_zoom_slider.valueChanged.connect(
            self._on_snapshot_zoom_changed)
        view_layout.addWidget(self.snapshot_zoom_slider, 2, 0, 1, 2)
        studio_layout.addWidget(view_box)

        background_box = QGroupBox("Background")
        background_layout = QGridLayout(background_box)
        background_layout.addWidget(QLabel("Custom Color:"), 0, 0)
        self.snapshot_color_button = QPushButton("None")
        self.snapshot_color_button.setFixedSize(64, 26)
        self.snapshot_color_button.setToolTip(
            "No color selected: preview uses the normal dark background and export is transparent.\n"
            "Click to choose a custom background color. In Retail indexed mode "
            "the RGB background is presentation-only; indexed rendering and "
            "TRACY composition are resolved first against palette index 0.")
        self.snapshot_color_button.clicked.connect(
            self._choose_snapshot_color)
        background_layout.addWidget(self.snapshot_color_button, 0, 1)
        self.snapshot_clear_color_button = QPushButton("Remove Color")
        self.snapshot_clear_color_button.clicked.connect(
            self._clear_snapshot_color)
        self.snapshot_clear_color_button.setEnabled(False)
        background_layout.addWidget(self.snapshot_clear_color_button, 0, 2)
        studio_layout.addWidget(background_box)

        output_box = QGroupBox("Output Size")
        output_layout = QGridLayout(output_box)
        self.snapshot_size_combo = QComboBox()
        self.snapshot_size_combo.addItems([
            "Current Viewport", "512 x 512", "1024 x 1024",
            "1920 x 1080", "Custom",
        ])
        self.snapshot_size_combo.setCurrentText("1024 x 1024")
        self.snapshot_size_combo.currentTextChanged.connect(
            self._on_snapshot_size_changed)
        output_layout.addWidget(self.snapshot_size_combo, 0, 0, 1, 2)
        self.snapshot_width_label = QLabel("Width:")
        self.snapshot_width_spin = QSpinBox()
        self.snapshot_width_spin.setRange(64, 8192)
        self.snapshot_width_spin.setValue(1024)
        self.snapshot_height_label = QLabel("Height:")
        self.snapshot_height_spin = QSpinBox()
        self.snapshot_height_spin.setRange(64, 8192)
        self.snapshot_height_spin.setValue(1024)
        for spin in (self.snapshot_width_spin, self.snapshot_height_spin):
            spin.valueChanged.connect(self._on_snapshot_size_changed)
        output_layout.addWidget(self.snapshot_width_label, 1, 0)
        output_layout.addWidget(self.snapshot_width_spin, 1, 1)
        output_layout.addWidget(self.snapshot_height_label, 2, 0)
        output_layout.addWidget(self.snapshot_height_spin, 2, 1)
        self._set_snapshot_custom_size_visible(False)

        animation_box = QGroupBox("Animation Frame")
        animation_layout = QVBoxLayout(animation_box)
        self.snapshot_frame_label = QLabel("Current Animation Frame: No animation")
        self.snapshot_frame_label.setWordWrap(True)
        animation_layout.addWidget(self.snapshot_frame_label)
        animation_buttons = QHBoxLayout()
        self.snapshot_previous_frame_button = QPushButton("<< Previous Frame")
        self.snapshot_previous_frame_button.clicked.connect(
            self.viewport.step_animation_backward)
        animation_buttons.addWidget(self.snapshot_previous_frame_button)
        self.snapshot_reset_frame_button = QPushButton("Reset Frame")
        self.snapshot_reset_frame_button.clicked.connect(
            self.viewport.reset_animation)
        animation_buttons.addWidget(self.snapshot_reset_frame_button)
        self.snapshot_next_frame_button = QPushButton("Next Frame >>")
        self.snapshot_next_frame_button.clicked.connect(
            self.viewport.step_animation)
        animation_buttons.addWidget(self.snapshot_next_frame_button)
        animation_layout.addLayout(animation_buttons)
        studio_layout.addWidget(animation_box)

        export_box = QGroupBox("Export")
        export_layout = QGridLayout(export_box)
        export_layout.addWidget(output_box, 0, 0, 1, 2)
        export_layout.addWidget(QLabel("Format:"), 1, 0)
        self.snapshot_format_combo = QComboBox()
        supported = {
            bytes(fmt).decode("ascii", errors="ignore").lower()
            for fmt in QImageWriter.supportedImageFormats()
        }
        self._snapshot_formats = {"png"}
        self.snapshot_format_combo.addItem("PNG", "png")
        if "jpeg" in supported or "jpg" in supported:
            self._snapshot_formats.add("jpg")
            self.snapshot_format_combo.addItem("JPEG", "jpg")
        if "webp" in supported or pillow_supports_static_webp():
            self._snapshot_formats.add("webp")
            self.snapshot_format_combo.addItem("WebP (Static)", "webp")
        self.snapshot_format_combo.addItem("GIF (Animated)", "gif")
        if pillow_supports_animated_webp():
            self.snapshot_format_combo.addItem(
                "WebP (Animated)", "webp_anim")
        self.snapshot_format_combo.currentIndexChanged.connect(
            self._on_snapshot_format_changed)
        export_layout.addWidget(self.snapshot_format_combo, 1, 1)
        export_layout.addWidget(QLabel("Quality:"), 2, 0)
        self.snapshot_quality_box = PresetNumberBox(
            (100, 95, 90, 85, 80, 75, 70, 60, 50), minimum=1, maximum=100, value=95)
        self.snapshot_quality_box.setToolTip(
            "Pick a template or type any value from 1 to 100.")
        self.snapshot_quality_box.setEnabled(False)
        export_layout.addWidget(self.snapshot_quality_box, 2, 1)
        export_layout.addWidget(QLabel("Name:"), 3, 0)
        self.snapshot_naming_combo = QComboBox()
        self.snapshot_naming_combo.addItem("Resource Name", "resource")
        self.snapshot_naming_combo.addItem("VP ID", "vp_id")
        self.snapshot_naming_combo.setToolTip(
            "Use the selected model's resource name or its VP ID when one "
            "is available. Duplicate batch resource names receive an ID.")
        export_layout.addWidget(self.snapshot_naming_combo, 3, 1)
        # Plain text, not a control: shows the zoom that Image Set and
        # Contact Sheet will use. It follows the Zoom control above.
        export_zoom_label = QLabel("Export Zoom:")
        self.snapshot_export_zoom_label = QLabel("100%")
        self.snapshot_export_zoom_label.setAlignment(
            Qt.AlignmentFlag.AlignCenter)
        # Framed and bold so it reads as a value, but with no arrow or
        # hover, so it is not mistaken for a control.
        self.snapshot_export_zoom_label.setStyleSheet(
            "QLabel { font-weight: bold; font-size: 14pt; padding: 4px 10px;"
            " border: 1px dashed palette(mid); border-radius: 4px; }")
        self.snapshot_export_zoom_label.setMinimumHeight(
            self.snapshot_naming_combo.sizeHint().height())
        for widget in (export_zoom_label, self.snapshot_export_zoom_label):
            widget.setToolTip(
                "Indicator only. Zoom used by Export Image Set and Export "
                "Contact Sheet, measured against the automatic fit of each "
                "view (100% = model fills the frame). Change it with the "
                "Zoom control in View Preset.")
        export_layout.addWidget(export_zoom_label, 4, 0)
        export_layout.addWidget(self.snapshot_export_zoom_label, 4, 1)
        # The three animation rows open and close as one block, with a short
        # animation: hiding them one by one made the panel jump.
        self.snapshot_animation_rows = CollapsibleSection(export_box)
        animation_grid = self.snapshot_animation_rows.grid
        animation_grid.addWidget(QLabel("Animation FPS:"), 0, 0)
        self.snapshot_fps_box = PresetNumberBox(
            (60, 50, 30, 25, 24, 15, 12, 10), minimum=1, maximum=60, value=25)
        self.snapshot_fps_box.setToolTip(
            "Output frame rate; pick a template or type 1 to 60. "
            "This does not change animation speed.")
        animation_grid.addWidget(self.snapshot_fps_box, 0, 1)
        animation_grid.addWidget(QLabel("Animation Speed:"), 1, 0)
        self.snapshot_export_speed_box = PresetNumberBox(
            (0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0), minimum=0.05, maximum=8.0,
            decimals=2, value=DEFAULT_ANIMATION_SPEED)
        self.snapshot_export_speed_box.setToolTip(
            "Animation playback speed used while capturing frames; "
            "pick a template or type 0,05 to 8.")
        animation_grid.addWidget(self.snapshot_export_speed_box, 1, 1)
        self.snapshot_duration_check = QCheckBox("Fixed duration:")
        self.snapshot_duration_check.setToolTip(
            "Off: export one cycle using the duration reported by the "
            "viewport. On: export for a fixed number of seconds.")
        self.snapshot_duration_box = PresetNumberBox(
            (1, 2, 3, 5, 10, 15, 30, 60), minimum=0.1, maximum=3600.0, decimals=1,
            suffix=" s", value=5.0)
        self.snapshot_duration_box.setToolTip(
            "Pick a template or type the seconds (0,1 to 3600).")
        self.snapshot_duration_box.setEnabled(False)
        self.snapshot_duration_check.toggled.connect(
            self.snapshot_duration_box.setEnabled)
        animation_grid.addWidget(self.snapshot_duration_check, 2, 0)
        animation_grid.addWidget(self.snapshot_duration_box, 2, 1)
        # Same equal columns as the rows around the block, so labels align.
        for grid in (animation_grid, export_layout):
            grid.setColumnStretch(0, 1)
            grid.setColumnStretch(1, 1)
        export_layout.addWidget(self.snapshot_animation_rows, 5, 0, 3, 2)
        self.snapshot_export_button = QPushButton("Export Image")
        self.snapshot_export_button.clicked.connect(self._export_snapshot)
        export_layout.addWidget(self.snapshot_export_button, 8, 0, 1, 2)
        self.snapshot_figurine_button = QPushButton("Export Image Set")
        self.snapshot_figurine_button.setToolTip(
            "Export the current model in the selected format from every "
            "canonical angle. "
            "Uses the selected background color, or transparent "
            "alpha when no background is selected.")
        self.snapshot_figurine_button.clicked.connect(
            self._export_figurine_set)
        export_layout.addWidget(self.snapshot_figurine_button, 9, 0, 1, 2)
        self.snapshot_contact_sheet_button = QPushButton(
            "Export Contact Sheet")
        self.snapshot_contact_sheet_button.setToolTip(
            "Export the current model as one PNG that tiles the standard "
            "views (iso, iso_left, iso_back, iso_back_left, left, right, "
            "top, bottom), each with its name in the corner. Uses the "
            "selected background color, or dark grey when none is selected.")
        self.snapshot_contact_sheet_button.clicked.connect(
            self._export_contact_sheet)
        export_layout.addWidget(self.snapshot_contact_sheet_button, 10, 0, 1, 2)
        self._snapshot_export_layout = export_layout
        self._snapshot_export_box = export_box
        self._on_snapshot_format_changed(
            self.snapshot_format_combo.currentIndex())
        studio_layout.addWidget(export_box)
        studio_layout.addStretch(1)
        snapshot_layout.addWidget(studio_box)
        snapshot_layout.addStretch(1)

        def category_tabs() -> QTabWidget:
            # Categories are flattened into the workspace palette below.
            category = QTabWidget()
            category.setDocumentMode(True)
            return category

        resources_tabs = category_tabs()
        resources_tabs.addTab(setbas_panel, "Bas Manager")
        resources_tabs.addTab(asset_panel, "Asset Dependencies")

        # The model editor is taller than the normal windowed viewport.
        # Keep its controls in document flow and scroll the page instead of
        # letting Qt compress the layout below its minimum height, which can
        # make the UV toolbar overlap the texture preview on Windows.
        model_scroll = _ViewportWidthScrollArea()
        model_scroll.setWidgetResizable(True)
        model_scroll.setFrameShape(QFrame.Shape.NoFrame)
        model_scroll.setHorizontalScrollBarPolicy(
            Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        model_scroll.setWidget(model_panel)

        editor_tabs = category_tabs()
        editor_tabs.addTab(model_scroll, "Models and Textures")

        visuals_tabs = category_tabs()
        visuals_tabs.addTab(textures_panel, "Textures")
        visuals_tabs.addTab(snapshot_panel, "Snapshot")

        tabs.addTab(resources_tabs, "Resources")
        tabs.addTab(editor_tabs, "Editor")
        tabs.addTab(visuals_tabs, "Visuals")
        self._right_tabs = tabs
        self._setbas_panel = resources_tabs
        self._bas_panel = setbas_panel
        self._resources_tabs = resources_tabs
        self._assets_panel = asset_panel
        self._editor_tabs = editor_tabs
        self._visuals_tabs = visuals_tabs
        self._model_editor_panel = model_scroll
        self._mapping_panel = mapping_panel
        self._snapshot_panel = snapshot_panel
        editor_tabs.currentChanged.connect(self._on_nested_tab_changed)
        visuals_tabs.currentChanged.connect(self._on_nested_tab_changed)
        tabs.currentChanged.connect(self._on_right_tab_changed)
        tabs.setCurrentWidget(resources_tabs)
        # One flat palette of buttons for every page and sub-page.
        PaletteTabStrip.install(tabs)
        self._update_snapshot_color_button()
        self._sync_animation_controls()

        right_panel = QWidget()
        right_layout = QVBoxLayout(right_panel)
        right_layout.setContentsMargins(0, 0, 0, 0)
        right_layout.setSpacing(2)
        right_layout.addWidget(tabs, 1)

        center_panel = QWidget()
        center_panel.setMinimumHeight(0)
        center_panel.setSizePolicy(QSizePolicy.Policy.Expanding,
                                   QSizePolicy.Policy.Ignored)
        tabs.setMinimumHeight(0)
        tabs.setSizePolicy(QSizePolicy.Policy.Expanding,
                           QSizePolicy.Policy.Ignored)
        center_layout = QVBoxLayout(center_panel)
        center_layout.setContentsMargins(0, 0, 0, 0)
        center_layout.setSpacing(2)
        center_layout.addWidget(self.viewport, 1)

        main_split = QSplitter(Qt.Orientation.Horizontal)
        main_split.setChildrenCollapsible(False)
        main_split.setMinimumHeight(0)
        main_split.setSizePolicy(QSizePolicy.Policy.Expanding,
                                 QSizePolicy.Policy.Ignored)
        main_split.addWidget(center_panel)
        main_split.addWidget(right_panel)
        main_split.setStretchFactor(0, 15)
        main_split.setStretchFactor(1, 7)
        main_split.setSizes([900, 420])
        self._main_splitter = main_split
        # Diagnostics live inside the central vertical splitter instead of a
        # QDockWidget.  A dock can increase the main window's minimum height on
        # Windows and push a maximized window below the desktop.  This panel
        # always consumes space *inside* the current window geometry.
        diagnostics_tabs = QTabWidget()
        diagnostics_tabs.setDocumentMode(True)
        diagnostics_tabs.setMinimumHeight(0)
        diagnostics_tabs.setSizePolicy(QSizePolicy.Policy.Expanding,
                                       QSizePolicy.Policy.Ignored)
        diagnostics_tabs.addTab(sorted_list_panel(self.log_list, "Message"), "Log")
        diagnostics_tabs.addTab(sorted_list_panel(self.warning_list, "Warning"), "Warnings")
        diagnostics_tabs.addTab(sorted_list_panel(self.checks_list, "Check"), "Validation")
        diagnostics_tabs.setCurrentIndex(0)
        PaletteTabStrip.install(diagnostics_tabs)
        for diagnostic_list in (self.log_list, self.warning_list,
                                self.checks_list):
            diagnostic_list.setMinimumHeight(0)

        diagnostics_panel = QWidget()
        diagnostics_layout = QVBoxLayout(diagnostics_panel)
        diagnostics_layout.setContentsMargins(0, 0, 0, 0)
        diagnostics_layout.addWidget(diagnostics_tabs)
        diagnostics_panel.setMinimumHeight(0)
        diagnostics_panel.setMaximumHeight(DIAGNOSTICS_MAX_HEIGHT)
        diagnostics_panel.setSizePolicy(QSizePolicy.Policy.Expanding,
                                        QSizePolicy.Policy.Ignored)

        vertical_split = QSplitter(Qt.Orientation.Vertical)
        vertical_split.setChildrenCollapsible(True)
        vertical_split.setMinimumHeight(0)
        vertical_split.setSizePolicy(QSizePolicy.Policy.Expanding,
                                     QSizePolicy.Policy.Ignored)
        vertical_split.addWidget(main_split)
        vertical_split.addWidget(diagnostics_panel)
        vertical_split.setStretchFactor(0, 1)
        vertical_split.setStretchFactor(1, 0)
        self.setCentralWidget(vertical_split)

        self._diagnostics_tabs = diagnostics_tabs
        self._diagnostics_dock = diagnostics_panel
        self._diagnostics_splitter = vertical_split
        # Diagnostics are opt-in at startup.  Show Diagnostic Panel reopens
        # the panel (DIAGNOSTICS_OPEN_HEIGHT px, readable) with Log as the default tab.
        diagnostics_panel.hide()

    def _show_diagnostics(self, index: int | None = None) -> None:
        """Show the shared diagnostics panel without duplicating menu routes."""

        if self._diagnostics_tabs is not None and index is not None:
            index = max(0, min(index,
                               self._diagnostics_tabs.count() - 1))
            self._diagnostics_tabs.setCurrentIndex(index)
        if self._diagnostics_dock is None:
            return
        was_visible = self._diagnostics_dock.isVisible()
        self._diagnostics_dock.show()
        self._sync_diagnostics_menu_label()
        splitter = getattr(self, "_diagnostics_splitter", None)
        if splitter is None:
            return
        sizes = splitter.sizes()
        should_fit = (
            not self._diagnostics_initialized
            or not was_visible
            or not sizes
            or sizes[-1] <= 1)
        self._diagnostics_initialized = True
        if not should_fit:
            return

        def fit_inside_window() -> None:
            target = min(DIAGNOSTICS_OPEN_HEIGHT, max(1, splitter.height() - 1))
            splitter.setSizes([max(1, splitter.height() - target), target])

        QTimer.singleShot(0, fit_inside_window)

    def _hide_diagnostics(self) -> None:
        if self._diagnostics_dock is not None:
            self._diagnostics_dock.hide()
        self._sync_diagnostics_menu_label()

    def _sync_diagnostics_menu_label(self) -> None:
        action = getattr(self, "diagnostics_toggle_action", None)
        panel = getattr(self, "_diagnostics_dock", None)
        if action is not None:
            action.setText(
                "Hide Diagnostic Panel"
                if panel is not None and panel.isVisible()
                else "Show Diagnostic Panel")

    def _toggle_diagnostics_panel(self) -> None:
        panel = getattr(self, "_diagnostics_dock", None)
        if panel is not None and panel.isVisible():
            self._hide_diagnostics()
        else:
            self._show_diagnostics()

    def _clear_diagnostics(self) -> None:
        """Clear the shared diagnostic log without erasing current findings."""

        self.log_list.clear()
        self.statusBar().showMessage("Log cleared.", 2000)

    @staticmethod
    def _make_rotate_90_icon(color: QColor, size: int = 24) -> QIcon:
        """Draw a crisp 90° clockwise circular arrow icon."""
        pixmap = QPixmap(size, size)
        pixmap.fill(Qt.GlobalColor.transparent)
        painter = QPainter(pixmap)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        pen = QPen(color, max(2.2, size * 0.11),
                   Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap)
        painter.setPen(pen)
        painter.setBrush(Qt.BrushStyle.NoBrush)
        margin = size * 0.18
        rect = QRectF(margin, margin, size - 2 * margin, size - 2 * margin)
        # Qt angles are in 1/16th of a degree, CCW from 3 o'clock.
        # Start near 1 o'clock (40°) and sweep 275° CCW -> ends near 4 o'clock (-45°),
        # with an arrowhead pointing clockwise at the top-right end.
        painter.drawArc(rect, int(45 * 16), int(275 * 16))
        # Filled arrowhead at top-right pointing clockwise (down-right).
        cx = rect.center().x() + rect.width() * 0.5 * 0.7071
        cy = rect.center().y() - rect.height() * 0.5 * 0.7071
        head = size * 0.21
        tip = QPointF(cx + head * 0.35, cy + head * 0.45)
        wing1 = QPointF(cx + head * 0.55, cy - head * 0.85)
        wing2 = QPointF(cx - head * 0.80, cy + head * 0.20)
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(color)
        painter.drawPolygon(QPolygonF([tip, wing1, wing2]))
        painter.end()
        return QIcon(pixmap)
