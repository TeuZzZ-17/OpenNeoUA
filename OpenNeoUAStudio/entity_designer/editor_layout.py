"""Collision editor window layout: actions, model preview toolbar and the tab/panel widgets."""

from __future__ import annotations

from studio.ui.playback_controls import (
    PlaybackAudioControl,
    PlaybackButton,
    PlaybackStepButton,
    PlaybackSpeedSpinBox,
)
from studio.rendering.playback import DEFAULT_ANIMATION_SPEED
from PySide6.QtCore import Qt
from PySide6.QtGui import QAction, QKeySequence
from PySide6.QtWidgets import (
    QCheckBox,
    QComboBox,
    QFrame,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QHeaderView,
    QLabel,
    QLineEdit,
    QMenu,
    QProgressBar,
    QPushButton,
    QScrollArea,
    QSizePolicy,
    QSlider,
    QSpinBox,
    QSplitter,
    QTabWidget,
    QToolBar,
    QToolButton,
    QVBoxLayout,
    QWidget,
)
from entity_designer.ground_profile import GroundProfile
from entity_designer.gun_direction import GunDirectionSlider
from entity_designer.fx_panel import DestructionFxPanel
from entity_designer.script_model import (
    _gun_angle_max,
    _RADIUS_SLIDER_STEPS,
    GUN_POINT_TABLE_BASE_WIDTHS,
    LEGACY,
    OPENNEOUA,
    TYPE_LABELS,
)
from entity_designer.sphere_generator import ACCURACY_PRESETS, UNIT_COLL_MAX_COUNT
from studio.rendering.gizmo import AxisMoveGizmo
from entity_designer.widgets import _type_button_stylesheet, CompactScaleSpinBox, GeometryPartSelectionWidget
from studio.rendering.asset_viewport import VIEW_PRESETS
from studio.ui.shell import compat_color, MIXED, OPENNEOUA as COMPAT_OPENNEOUA, RISKY, VANILLA
from studio.ui.tabs import PaletteTabStrip
from studio.ui.widgets import create_import_bas_archive_action, install_standard_file_menu_tail
from entity_designer.widgets import TURRET_DOWN_COLOR, TURRET_SIDE_COLOR, TURRET_UP_COLOR


class _EditorLayoutMixin:
    def _build_actions(self):
        file_menu = self.menuBar().addMenu("&File")
        self.file_menu = file_menu
        self.open_base_action = create_import_bas_archive_action(
            self, self.open_base_dialog, shortcut=True)
        self.open_base_action.setToolTip(
            "Import a BASE/SET archive or an external 3DS visual model.")
        self.open_vehicle_script_action = QAction(
            "Import Vehicle / Weapon from Script", self)
        self.open_vehicle_script_action.setIconText("Import Script Object")
        self.open_vehicle_script_action.triggered.connect(
            self.open_vehicle_script_dialog)
        self.import_action = QAction("Import Collision Text", self)
        self.import_action.setIconText("Import Collision Text")
        self.import_action.triggered.connect(self.import_collisions)

        self.file_import_menu = file_menu.addMenu("Import")
        for action in (
                self.open_base_action,
                self.open_vehicle_script_action, self.import_action):
            self.file_import_menu.addAction(action)

        self.export_collision_shape_action = QAction("Export Collision Shape", self)
        self.export_collision_shape_action.triggered.connect(self.export_collision_shape)
        self.export_collision_shape_action.setEnabled(False)
        self.copy_output_action = QAction(
            "Copy Output to Clipboard", self)
        self.copy_output_action.triggered.connect(self.copy_output)

        self.file_export_menu = file_menu.addMenu("Export")
        for action in (self.copy_output_action,
                       self.export_collision_shape_action):
            self.file_export_menu.addAction(action)

        self.apply_script_action = QAction("Apply to Script", self)
        self.apply_script_action.setIconText("Apply to Script")
        self.apply_script_action.triggered.connect(self.apply_to_script)
        self.save_loaded_script_action = QAction(
            "Overwrite to Existing Script", self)
        self.save_loaded_script_action.setIconText(
            "Overwrite to Existing Script")
        self.save_loaded_script_action.setToolTip(
            "Overwrite the vehicle or weapon definition previously imported "
            "from a script. A preview is provided before overwrite.")
        self.save_loaded_script_action.triggered.connect(
            self.overwrite_loaded_script)
        self.overwrite_loaded_action = self.save_loaded_script_action

        self.file_export_menu.addSeparator()
        self.file_export_menu.addAction(self.apply_script_action)
        self.file_export_menu.addAction(self.save_loaded_script_action)

        (self.close_bas_archive_action,
         self.exit_action) = install_standard_file_menu_tail(
            file_menu, self, close_archive_callback=self.close_current_archive)
        edit_menu = self.menuBar().addMenu("&Edit")
        self.undo_action = QAction("Undo", self)
        self.undo_action.setIconText("< Undo")
        self.undo_action.setShortcut(QKeySequence.StandardKey.Undo)
        self.undo_action.triggered.connect(self.undo)
        edit_menu.addAction(self.undo_action)
        self.redo_action = QAction("Redo", self)
        self.redo_action.setIconText("Redo >")
        self.redo_action.setShortcuts([
            QKeySequence.StandardKey.Redo, QKeySequence("Ctrl+Shift+Z")])
        self.redo_action.triggered.connect(self.redo)
        edit_menu.addAction(self.redo_action)

        self.add_legacy_action = QAction("Add Legacy Radius", self)
        self.add_legacy_action.triggered.connect(self.add_legacy)
        self.add_openneoua_action = QAction("Add OpenNeoUA Collision", self)
        self.add_openneoua_action.triggered.connect(
            lambda: self.add_compound(OPENNEOUA))
        self.duplicate_action = QAction("Duplicate Sphere", self)
        self.duplicate_action.setShortcut(QKeySequence("Ctrl+D"))
        self.duplicate_action.triggered.connect(self.duplicate_sphere)
        self.delete_action = QAction("Delete Sphere", self)
        self.delete_action.setShortcut(QKeySequence.StandardKey.Delete)
        self.delete_action.triggered.connect(self.delete_sphere)
        self.change_to_legacy_action = QAction(
            "Change to Legacy Radius", self)
        self.change_to_openneoua_action = QAction(
            "Change to OpenNeoUA Collision", self)
        self.change_to_legacy_action.triggered.connect(
            lambda: self.change_sphere_type(LEGACY))
        self.change_to_openneoua_action.triggered.connect(
            lambda: self.change_sphere_type(OPENNEOUA))
        self.mirror_x_action = QAction("Mirror on X Axis", self)
        self.mirror_y_action = QAction("Mirror on Y Axis", self)
        self.mirror_z_action = QAction("Mirror on Z Axis", self)
        self.mirror_x_action.triggered.connect(
            lambda: self.mirror_selected_sphere("x"))
        self.mirror_y_action.triggered.connect(
            lambda: self.mirror_selected_sphere("y"))
        self.mirror_z_action.triggered.connect(
            lambda: self.mirror_selected_sphere("z"))
        self.generate_collision_sphere_actions = {}
        for preset in ACCURACY_PRESETS:
            action = QAction(preset.label, self)
            action.triggered.connect(
                lambda _checked=False, key=preset.key:
                self.generate_collision_spheres(key))
            self.generate_collision_sphere_actions[preset.key] = action
        # Sphere-specific editing controls live inside the Collision tab.
        # Edit keeps only the standard history commands, avoiding a second,
        # generic home for controls that are meaningful only for collisions.

        # Entity Designer owns this menu locally.  The three creation actions
        # no longer consume toolbar width and no longer live under Edit.
        self.add_menu = self.menuBar().addMenu("&Add")
        self.add_menu.addAction(self.add_legacy_action)
        self.add_menu.addAction(self.add_openneoua_action)
        self.generate_collision_spheres_menu = self.add_menu.addMenu(
            "Generate Collision Spheres")
        self._populate_generate_collision_spheres_menu(
            self.generate_collision_spheres_menu)

        self.viewpoint_menu = self.menuBar().addMenu("Viewpoint")
        self.viewpoint_actions = {}
        viewpoint_options = (
            ("Show Model", True, self.viewport.set_model_visible),
            ("Show Textures", True, self.viewport.set_textures_visible),
            ("Show Legacy Radius", True, lambda value:
             self.viewport.set_collision_category_visible(LEGACY, value)),
            ("Show OpenNeoUA Collisions", True, lambda value:
             self.viewport.set_collision_category_visible(OPENNEOUA, value)),
            ("Show Ground Simulation", True,
             self.viewport.set_ground_simulation_visible),
            ("Show Overeof", True,
             self.viewport.set_overeof_visible),
            ("Show Fire Points", True,
             self.viewport.set_fire_points_visible),
            ("Show Gun Points", True,
             self.viewport.set_gun_points_visible),
            ("Show Turret Limits", True,
             self.viewport.set_turret_limits_visible),
        )
        for text, checked, slot in viewpoint_options:
            action = QAction(text, self)
            action.setCheckable(True)
            action.setChecked(checked)
            action.toggled.connect(slot)
            if text in {
                    "Show Legacy Radius", "Show OpenNeoUA Collisions",
                    "Show Ground Simulation", "Show Overeof",
                    "Show Fire Points", "Show Gun Points",
                    "Show Turret Limits"}:
                action.toggled.connect(self._sync_workspace_overlay_visibility)
            self.viewpoint_menu.addAction(action)
            self.viewpoint_actions[text] = action

        self.project_summary_menu = self.menuBar().addMenu("Project Summary")
        self.reset_view_action = QAction("Reset View", self)
        self.reset_view_action.triggered.connect(self._reset_view)
        self._build_model_preview_toolbar()
        self.viewport.manualCameraChanged.connect(
            self._on_manual_camera_changed)

    def _build_model_preview_toolbar(self):
        """Create the preview and XYZ scale controls on one toolbar."""

        toolbar = QToolBar("Model Preview Scale", self)
        toolbar.setObjectName("modelPreviewScaleTools")
        toolbar.setMovable(False)
        self.addToolBar(Qt.ToolBarArea.TopToolBarArea, toolbar)

        # Match the main Model Editor toolbar: expose the same Undo/Redo
        # history actions as compact buttons before View preset.
        self.toolbar_undo_button = QPushButton("< Undo")
        self.toolbar_undo_button.setEnabled(False)
        self.toolbar_undo_button.setMinimumWidth(88)
        self.toolbar_undo_button.setToolTip(
            "Undo the latest Entity Designer edit.")
        self.toolbar_undo_button.clicked.connect(self.undo_action.trigger)
        toolbar.addWidget(self.toolbar_undo_button)

        self.toolbar_redo_button = QPushButton("Redo >")
        self.toolbar_redo_button.setEnabled(False)
        self.toolbar_redo_button.setMinimumWidth(88)
        self.toolbar_redo_button.setToolTip(
            "Redo the latest Entity Designer edit.")
        self.toolbar_redo_button.clicked.connect(self.redo_action.trigger)
        toolbar.addWidget(self.toolbar_redo_button)

        toolbar.addWidget(QLabel(" View: "))
        self.toolbar_view_preset_combo = QComboBox()
        self.toolbar_view_preset_combo.addItems(VIEW_PRESETS)
        self.toolbar_view_preset_combo.setFixedWidth(140)
        self.toolbar_view_preset_combo.view().setMinimumWidth(
            self.toolbar_view_preset_combo.sizeHint().width())
        self.toolbar_view_preset_combo.currentTextChanged.connect(
            self._on_view_preset_changed)
        toolbar.addWidget(self.toolbar_view_preset_combo)
        toolbar.addWidget(QLabel(" State: "))
        self.toolbar_model_state_combo = QComboBox()
        self.toolbar_model_state_combo.setMinimumWidth(115)
        self.toolbar_model_state_combo.setToolTip(
            "Model state shown in the viewport: Normal, or any other state "
            "(Wait, Fire, Dead...) this unit defines. The collision shape is "
            "generated from the state on screen. Preview only: the script is "
            "not changed.")
        self.toolbar_model_state_combo.addItem("Normal", "normal")
        self.toolbar_model_state_combo.setEnabled(False)
        self.toolbar_model_state_combo.currentIndexChanged.connect(
            self._on_model_state_changed)
        toolbar.addWidget(self.toolbar_model_state_combo)
        toolbar.addSeparator()
        self.reset_tab_button = QPushButton("Reset")
        self.reset_tab_button.setToolTip(
            "Reset all authored changes in the current Entity Designer tab "
            "to the last loaded/imported state. Confirmation is required.")
        self.reset_tab_button.clicked.connect(self._reset_current_tab)
        toolbar.addWidget(self.reset_tab_button)
        # Compatibility alias for older integrations that only locate the
        # button by attribute; its meaning is now the requested tab reset.
        self.reset_model_scale_button = self.reset_tab_button

        # Match the Model Editor's Reset View control and semantics: same
        # button text/tooltip, immediately after Reset, and a stable captured
        # camera destination for each selected model.
        self.toolbar_reset_view_button = QPushButton("Reset View")
        self.toolbar_reset_view_button.setEnabled(False)
        self.toolbar_reset_view_button.setToolTip(
            "Restore the camera to the original view used when this model "
            "was loaded.")
        self.toolbar_reset_view_button.clicked.connect(
            self.reset_view_action.trigger)
        toolbar.addWidget(self.toolbar_reset_view_button)
        toolbar.addSeparator()

        # Reuse AssetViewport's animation engine exactly as the Model Editor
        # does.  Only the compact UI shell is repeated here; frame stepping,
        # timing and VANM playback remain one shared implementation.
        toolbar.addWidget(QLabel(" VANM: "))
        self.play_button = PlaybackButton()
        self.play_button.setCheckable(True)
        self.play_button.setEnabled(False)
        self.play_button.setProperty("studioRole", "play")   # highlighted by studio.qss
        self.play_button.toggled.connect(self._toggle_play)
        toolbar.addWidget(self.play_button)
        self.step_button = PlaybackStepButton()
        self.step_button.setEnabled(False)
        self.step_button.clicked.connect(self.viewport.step_animation)
        toolbar.addWidget(self.step_button)
        self.audio_control = PlaybackAudioControl(self, slider_width=48)
        self.audio_control.audioChanged.connect(self._on_audio_changed)
        toolbar.addWidget(self.audio_control)
        toolbar.addWidget(QLabel(" Speed: "))
        self.speed_spin = PlaybackSpeedSpinBox()
        self.speed_spin.setFixedWidth(96)
        self.speed_spin.setRange(0.05, 8.0)
        self.speed_spin.setSingleStep(0.25)
        self.speed_spin.setValue(DEFAULT_ANIMATION_SPEED)
        self.speed_spin.setEnabled(False)
        self.speed_spin.valueChanged.connect(
            self._on_animation_speed_changed)
        toolbar.addWidget(self.speed_spin)

        toolbar.addSeparator()
        scale_label = QLabel(" Scale: ")
        scale_label.setToolTip("Model Preview Scale")
        toolbar.addWidget(scale_label)
        self.model_scale_spins = {}
        for axis in ("X", "Y", "Z"):
            toolbar.addWidget(QLabel(f" {axis} "))
            spin = CompactScaleSpinBox()
            spin.setRange(0.0, 1000.0)
            spin.setDecimals(2)
            spin.setSingleStep(0.1)
            spin.setValue(1.0)
            spin.setKeyboardTracking(False)
            # Studio's standard spin box look (22 px arrow buttons), wide
            # enough for the arrows to sit inside the box like the Model Editor.
            spin.setFixedWidth(96)
            spin.setToolTip(
                f"OpenNeoUA scale_{axis.lower()} preview. "
                "The model changes size; collision spheres and exported "
                "coll_* values are not transformed automatically.")
            spin.valueChanged.connect(self._model_preview_scale_changed)
            self.model_scale_spins[axis.lower()] = spin
            toolbar.addWidget(spin)
        self.model_scale_x_spin = self.model_scale_spins["x"]
        self.model_scale_y_spin = self.model_scale_spins["y"]
        self.model_scale_z_spin = self.model_scale_spins["z"]
        self.model_preview_scale_toolbar = toolbar
        # Compatibility alias retained for integrations that only used this
        # attribute to locate the preview-scale controls.
        self.model_preview_scale_box = toolbar

    def _build_ui(self):
        splitter = QSplitter(Qt.Orientation.Horizontal)
        self.main_splitter = splitter
        self.setCentralWidget(splitter)

        source_panel = QWidget()
        source_panel.setMinimumWidth(300)
        source_panel.setMaximumWidth(600)
        source_panel.setSizePolicy(
            QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Expanding)
        source_layout = QVBoxLayout(source_panel)
        from studio.ui.browsers import GameObjectBrowser, configure_resource_tree, entity_list_panel
        self.game_object_browser = GameObjectBrowser(self)
        self.game_object_browser.selected.connect(self._open_game_object)
        self.game_object_browser.setChanged.connect(self._game_set_changed)
        self.model_search = QLineEdit(self)
        self.model_search.setPlaceholderText("Search model names")
        self.model_search.setClearButtonEnabled(True)
        self.model_search.setToolTip(
            "Filter models by name, internal path or owner path.")
        self.model_search.textChanged.connect(self._filter_models)
        # The internal model index still resolves VP owners for script imports.
        self.model_search.hide()
        self.model_tree.setParent(self)
        self.model_tree.hide()
        configure_resource_tree(self.model_tree)
        self.entity_list_panel, self.entity_list_tabs = entity_list_panel(self.game_object_browser)
        source_layout.addWidget(self.entity_list_panel, 1)
        self.source_label = self.game_object_browser.source_label
        model_header = self.model_tree.header()
        model_header.setMinimumSectionSize(36)
        # QHeaderView stretches the last section by default.  With VP as the
        # last column that silently consumed half the list, leaving a large
        # empty gap and truncating Internal path.  Keep VP compact so the
        # existing panel width is spent on the model path instead.
        model_header.setStretchLastSection(False)
        model_header.setSectionResizeMode(
            0, QHeaderView.ResizeMode.Stretch)
        model_header.setSectionResizeMode(
            1, QHeaderView.ResizeMode.ResizeToContents)
        self.model_tree.headerItem().setTextAlignment(
            1, Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)
        self.model_tree.setColumnWidth(1, 48)
        self.model_tree.setHorizontalScrollBarPolicy(
            Qt.ScrollBarPolicy.ScrollBarAsNeeded)
        self.model_tree.setTextElideMode(Qt.TextElideMode.ElideNone)
        splitter.addWidget(source_panel)

        # The viewport stays dedicated to the asset preview.  The shared move
        # gizmo lives in the right properties column below the domain tabs so
        # it can use substantially more room without covering the model.
        viewport_panel = QWidget()
        self.viewport_panel = viewport_panel
        viewport_layout = QGridLayout(viewport_panel)
        self.viewport_layout = viewport_layout
        viewport_layout.setContentsMargins(0, 0, 0, 0)
        viewport_layout.setSpacing(0)
        viewport_layout.addWidget(self.viewport, 0, 0)
        splitter.addWidget(viewport_panel)

        properties = QWidget()
        right = QVBoxLayout(properties)
        # Leave a small visual gap below the top toolbar so the preview-scale
        # controls do not look fused with the right-side authoring panel.
        self._properties_layout = right
        self._properties_layout_margins = (4, 7, 4, 3)
        right.setContentsMargins(*self._properties_layout_margins)
        right.setSpacing(1)
        # Keep the right-side workspaces explicit. Collision, Fire Points, Gun
        # Points and the OpenNeoUA-only Cockpit View share one compact properties
        # column instead of stacking unrelated controls vertically.
        self.properties_tabs = QTabWidget()
        self.properties_tabs.setDocumentMode(True)
        self.collision_tab = QWidget()
        self.collision_shape_tab = QWidget()
        self.ground_tab = QWidget()
        self.fire_points_tab = QWidget()
        self.gun_points_tab = QWidget()
        self.cockpit_tab = QWidget()
        self.collision_tab_layout = QVBoxLayout(self.collision_tab)
        self.collision_shape_tab_layout = QVBoxLayout(
            self.collision_shape_tab)
        self.ground_tab_layout = QVBoxLayout(self.ground_tab)
        self.fire_points_tab_layout = QVBoxLayout(self.fire_points_tab)
        self.gun_points_tab_layout = QVBoxLayout(self.gun_points_tab)
        self.cockpit_tab_layout = QVBoxLayout(self.cockpit_tab)
        for tab, layout in (
                (self.collision_tab, self.collision_tab_layout),
                (self.collision_shape_tab, self.collision_shape_tab_layout),
                (self.ground_tab, self.ground_tab_layout),
                (self.fire_points_tab, self.fire_points_tab_layout),
                (self.gun_points_tab, self.gun_points_tab_layout),
                (self.cockpit_tab, self.cockpit_tab_layout)):
            layout.setContentsMargins(2, 3, 2, 3)
            layout.setSpacing(3)
            tab.setMinimumSize(0, 0)
            tab.setSizePolicy(
                QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        self.collision_tab_index = self.properties_tabs.addTab(
            self.collision_tab, "Collision Spheres")
        self.collision_shape_tab_index = self.properties_tabs.addTab(
            self.collision_shape_tab, "Collision Shape")
        # Ground alignment (overeof) is a vehicle placement setting, not a
        # collision sphere: it has its own page.
        self.ground_tab_index = self.properties_tabs.addTab(
            self.ground_tab, "Ground Alignment")
        self.fire_points_tab_index = self.properties_tabs.addTab(
            self.fire_points_tab, "Fire Points")
        self.gun_points_tab_index = self.properties_tabs.addTab(
            self.gun_points_tab, "Gun Points")
        self.cockpit_tab_index = self.properties_tabs.addTab(
            self.cockpit_tab, "Cockpit View")
        from entity_designer.briefing import BriefingControls, BriefingPreview
        self.briefing_tab = BriefingControls(self)
        self.briefing_tab_index = self.properties_tabs.addTab(self.briefing_tab, "Briefing Model Settings")
        self.briefing_preview = BriefingPreview(self)
        self.renderer_badge.add_viewport(self.briefing_preview)
        self.viewport_layout.addWidget(self.briefing_preview, 0, 0)
        self.briefing_preview.hide()
        self.fx_panel = DestructionFxPanel(self)
        self.fx_tab_index = self.properties_tabs.addTab(
            self.fx_panel, "Visuals && FX")
        self.fx_panel.sound.resolver = self._resolve_fx_sound
        self.fx_panel.frameChanged.connect(self._push_fx_frame)
        self.fx_panel.fitRequested.connect(self._fit_fx_view)
        self.fx_panel.documentEdited.connect(self._fx_document_edited)
        self.fx_panel.draftStateChanged.connect(self._fx_draft_state_changed)
        self.fx_panel.sourceSaved.connect(self._fx_sources_saved)
        self.fx_panel.visualsSaved.connect(self.reload_fx_from_file)
        self.fx_panel.carrier_combo.currentIndexChanged.connect(self._fx_carrier_changed)
        # Click an effect in the 3D view: select its row (the row drives the white outline).
        self.viewport.fxEffectPicked.connect(self.fx_panel.effects_view.select_effect)
        self.viewport.fxDeselectRequested.connect(self.fx_panel.effects_view.deselect_all)
        # The playback bar uses the full width under the viewport.
        self.viewport_layout.addWidget(self.fx_panel.transport_bar, 1, 0)
        # The bar keeps its natural height; the viewport takes the rest.
        self.viewport_layout.setRowStretch(0, 1)
        self.viewport_layout.setRowStretch(1, 0)
        self.fx_panel.transport_bar.hide()
        # Wireframe: the one the definition has now, or a new one generated from its model.
        from entity_designer.wireframe_panel import TAB_TITLE, WireframePanel
        self.wireframe_panel = WireframePanel(self.viewport, self)
        self.wireframe_tab_index = self.properties_tabs.addTab(
            self.wireframe_panel, TAB_TITLE)
        # Icon Selector: the font page replaces the viewport while the tab is open.
        from entity_designer.icon_selector_panel import (
            TAB_TITLE as ICON_TAB_TITLE, IconSelectorControls)
        self.icon_tab = IconSelectorControls(self)
        self.icon_tab_index = self.properties_tabs.addTab(
            self.icon_tab, ICON_TAB_TITLE)
        self.viewport_layout.addWidget(self.icon_tab.grid_panel, 0, 0)
        self.icon_tab.grid_panel.hide()
        self.fire_area_tab = self._build_fire_area_tab()
        self.fire_area_tab_index = self.properties_tabs.addTab(
            self.fire_area_tab, "Fire Area")
        # Genesis: the plasma the vehicle has now, or a new one generated from its normal model.
        from entity_designer.genesis_panel import (
            TAB_TITLE as GENESIS_TAB_TITLE, GenesisPanel)
        self.genesis_panel = GenesisPanel(self)
        self.genesis_panel.preview.manualCameraChanged.connect(
            self._on_manual_camera_changed)
        self.genesis_tab_index = self.properties_tabs.addTab(
            self.genesis_panel, GENESIS_TAB_TITLE)
        self.renderer_badge.add_viewport(self.genesis_panel.preview)
        self.viewport_layout.addWidget(self.genesis_panel.preview, 0, 0)
        # Bridged Sector Editor Buildings workspace: shown as the sole yellow
        # "Buildings" tab whenever a Building entity is selected in Entity List.
        from sector_editor.building_bridge import BUILDING_TAB_COLOR, BuildingWorkspaceBridge
        self.building_bridge = BuildingWorkspaceBridge(self)
        self.building_editor = self.building_bridge.editor
        self.building_viewport = self.building_bridge.view
        self.buildings_tab_index = self.properties_tabs.addTab(
            self.building_bridge.page, "Buildings")
        self.properties_tabs.setTabVisible(self.buildings_tab_index, False)
        self.renderer_badge.add_viewport(self.building_bridge.view)
        self.viewport_layout.addWidget(self.building_bridge.view, 0, 0)
        self.building_bridge.view.hide()
        self.building_bridge.set_view_presets_provider(
            self._building_view_preset_choices)
        self.building_bridge.dirtyChanged.connect(
            self._on_building_bridge_dirty_changed)
        self.building_bridge.undoStepCommitted.connect(
            self._on_building_bridge_undo_step)
        self.building_bridge.buildingSaved.connect(
            self._on_building_bridge_saved)
        self.building_bridge.statusMessage.connect(
            self.statusBar().showMessage)
        if hasattr(self, "audio_control"):
            self.audio_control.audioChanged.connect(
                self.building_bridge.sync_audio_control)
            self.building_bridge.sync_audio_control(
                self.audio_control.effective_gain(),
                self.audio_control.is_muted())
        self.properties_tabs.currentChanged.connect(
            self._properties_tab_changed)
        self.properties_tabs.setMinimumHeight(0)
        self.properties_tabs.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Ignored)
        # The tab workspace owns the flexible vertical area; the shared gizmo
        # below has a stable height on every tab. This also lets the lists
        # extend down to the gizmo instead of leaving dead space.
        # Studio-wide palette tabs; the dot shows each page's compatibility.
        self._tab_compatibility = {
            self.collision_tab: (
                MIXED, "Legacy Radius (radius) works in vanilla Urban "
                "Assault; OpenNeoUA Collision spheres (coll_*) work only in "
                "OpenNeoUA."),
            self.collision_shape_tab: (
                COMPAT_OPENNEOUA, "collision_shape is read only by OpenNeoUA; "
                "the vanilla engine does not support it."),
            self.ground_tab: (
                VANILLA, "overeof (height of the vehicle above the ground) "
                "works in vanilla Urban Assault and in OpenNeoUA."),
            self.fire_points_tab: (
                MIXED, "fire_x/y/z and a fixed num_weapons work in vanilla; a "
                "Min/Max weapons range is OpenNeoUA only."),
            self.gun_points_tab: (
                RISKY, "robo_* gun points (Host Stations) and turret angles "
                "are vanilla; unit_* gun points on other vehicles are "
                "OpenNeoUA only, and the vanilla engine stops loading a script "
                "with keys it does not know."),
            self.cockpit_tab: (
                COMPAT_OPENNEOUA, "Cockpit camera offsets exist only in "
                "OpenNeoUA. The preview keeps the vehicle's real orientation; "
                "only the camera position is authored."),
            self.briefing_tab: (
                COMPAT_OPENNEOUA, "briefing_size exists only in OpenNeoUA."),
            self.fx_panel: (
                RISKY, "Code edits update the preview; Save writes the source script. Vanilla "
                "dest_fx/scale_fx effects work everywhere; begin_fx effects "
                "and the OpenNeoUA weapon/vehicle FX (tracers, decorations, "
                "clusters, lasers, debuffs, palette flashes) need OpenNeoUA. "
                "The dot of every row shows its own compatibility. Camera shake "
                "(shk_*) is not shown."),
            self.wireframe_panel: (
                VANILLA, "The wireframe is the vanilla SKLT file named by the "
                "wireframe key. An exported file inside Data becomes the new "
                "wireframe value, written by Overwrite, Apply to Script and Copy."),
            self.fire_area_tab: (
                COMPAT_OPENNEOUA, "ai_fire_trigger_* of a weapon are read "
                "only by OpenNeoUA, and only by the AI: they decide where "
                "it opens fire. Vanilla ignores them."),
            self.genesis_panel: (
                COMPAT_OPENNEOUA, "base_genesis is read only by OpenNeoUA; the vanilla "
                "engine keeps the vp_genesis model of the set."),
            self.icon_tab: (
                MIXED, "type_icon is vanilla. New symbols are one byte in "
                "TYPE_NS.FON, as vanilla reads them. Plain ASCII symbols work "
                "in vanilla from any script; other symbols are written as "
                "U+XXXX, which only OpenNeoUA reads. Weapons can browse the "
                "page but get no icon."),
            self.building_bridge.page: (
                MIXED, "Bridged Sector Editor Buildings workspace: edits flaks, "
                "sector, identity, stats, tint, Particle FX, briefing and sounds "
                "directly on the building script."),
        }
        self.properties_tab_strip = PaletteTabStrip.install(
            self.properties_tabs,
            markers={
                page: compat_color(level)
                for page, (level, _note) in self._tab_compatibility.items()},
            colors={self.building_bridge.page: BUILDING_TAB_COLOR})
        right.addWidget(self.properties_tabs, 1)

        self.ground_alignment_box = QGroupBox("Ground Alignment")
        ground_layout = QVBoxLayout(self.ground_alignment_box)
        ground_layout.setContentsMargins(6, 4, 6, 4)
        ground_layout.setSpacing(3)
        ground_controls = QGridLayout()
        ground_controls.setHorizontalSpacing(5)
        ground_controls.setVerticalSpacing(3)
        self.overeof_check = QCheckBox("Include Overeof")
        self.overeof_check.setToolTip(
            "When enabled, the model and collision preview follow the "
            "OpenNeoUA placement rule actor_y = ground_y - overeof, and the "
            "value is included in vehicle text output.")
        self.overeof_check.toggled.connect(
            self._overeof_enabled_changed)
        ground_controls.addWidget(self.overeof_check, 0, 0)
        self.overeof_spin = self._coordinate_spin()
        # Overeof is authored as a practical placement value. One visible
        # decimal keeps useful half/tenth-unit precision without presenting
        # noisy values such as 20,0000 in the compact properties panel.
        self.overeof_spin.setDecimals(2)
        self.overeof_spin.setSingleStep(1.0)
        self.overeof_spin.setKeyboardTracking(True)
        self.overeof_spin.setMinimumWidth(105)
        self.overeof_spin.valueChanged.connect(
            self._overeof_value_changed)
        self.overeof_spin.editingFinished.connect(
            self._finish_overeof_edit)
        ground_controls.addWidget(self.overeof_spin, 0, 1)
        self.suggest_overeof_button = QPushButton("From model")
        self.suggest_overeof_button.setToolTip(
            "Estimate Overeof from the lowest model surface, excluding "
            "additive effects when possible. The result remains editable.")
        self.suggest_overeof_button.clicked.connect(
            self._suggest_overeof_from_bounds)
        ground_controls.addWidget(self.suggest_overeof_button, 1, 0)
        self.reset_overeof_button = QPushButton("Reset")
        self.reset_overeof_button.setToolTip(
            "Back to automatic: the value is omitted from output and the "
            "engine calculates it from the collisions.")
        self.reset_overeof_button.clicked.connect(self._reset_overeof)
        ground_controls.addWidget(self.reset_overeof_button, 1, 1)
        ground_controls.setColumnStretch(1, 1)
        ground_layout.addLayout(ground_controls)
        self.overeof_mode_label = QLabel("")
        self.overeof_mode_label.setWordWrap(True)
        self.overeof_mode_label.setContentsMargins(2, 8, 2, 8)
        ground_layout.addWidget(self.overeof_mode_label)
        self.ground_alignment_notice = QLabel("")
        self.ground_alignment_notice.hide()
        self.ground_tab_layout.addWidget(self.ground_alignment_box)
        self.ground_tab_layout.addWidget(self.ground_alignment_notice)
        self.ground_profile = GroundProfile(self.ground_tab)
        self.ground_profile.wheelSteps.connect(self._ground_profile_wheel)
        self.ground_tab_layout.addWidget(self.ground_profile)
        self.ground_tab_layout.addStretch(1)

        shape_box = QGroupBox("Convex Collision Shape")
        shape_box.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        shape_box.customContextMenuRequested.connect(
            self._show_collision_shape_context_menu)
        shape_layout = QVBoxLayout(shape_box)
        shape_layout.setContentsMargins(6, 4, 6, 4)
        shape_layout.setSpacing(4)
        self.collision_shape_state_combo = QComboBox()
        self.collision_shape_state_combo.addItem("Normal State", "normal")
        self.collision_shape_state_combo.addItem("Wait State", "wait")
        self.collision_shape_state_combo.setToolTip(
            "Normal applies to all states. Wait overrides it while idle or landed.")
        self.collision_shape_state_combo.currentIndexChanged.connect(
            self._on_collision_shape_state_changed)
        shape_layout.addWidget(self.collision_shape_state_combo)
        self.collision_shape_quality = QComboBox()
        self.collision_shape_quality.addItem("Low Quality", "low")
        self.collision_shape_quality.addItem("Normal Quality", "normal")
        self.collision_shape_quality.addItem("High Quality", "high")
        self.collision_shape_quality.setCurrentIndex(1)
        self.generate_collision_shape_button = QPushButton(
            "Generate OpenNeoUA Collision Shape")
        # Primary action of the box: theme accent colours.
        self.generate_collision_shape_button.setStyleSheet(
            "QPushButton { background: palette(highlight);"
            " color: palette(highlighted-text); font-weight: bold;"
            " border: 1px solid palette(highlight); border-radius: 4px;"
            " padding: 6px 10px; }"
            "QPushButton:hover { border-color: palette(highlighted-text); }"
            "QPushButton:disabled { background: palette(button);"
            " color: palette(mid); border-color: palette(mid); }")
        self.generate_collision_shape_button.clicked.connect(
            self.generate_collision_shape)
        self.import_collision_shape_button = QPushButton("Import")
        self.import_collision_shape_button.clicked.connect(
            self.import_collision_shape)
        self.export_collision_shape_button = QPushButton("Export")
        self.export_collision_shape_button.clicked.connect(
            self.export_collision_shape)
        self.delete_collision_shape_button = QPushButton("Delete")
        self.delete_collision_shape_button.setToolTip(
            "Delete the collision shape loaded in this unit.")
        self.delete_collision_shape_button.clicked.connect(
            self.delete_collision_shape)
        self.delete_collision_shape_button.setEnabled(False)
        self.overwrite_collision_shape_button = QPushButton("Overwrite")
        self.overwrite_collision_shape_button.setToolTip(
            "Write the shape back to the .collision file it was imported "
            "from or last exported to. Export a new shape first.")
        self.overwrite_collision_shape_button.clicked.connect(
            self.overwrite_collision_shape)
        self.overwrite_collision_shape_button.setEnabled(False)
        shape_buttons = QHBoxLayout()
        shape_buttons.addWidget(self.generate_collision_shape_button, 1)
        shape_buttons.addWidget(self.collision_shape_quality)
        shape_layout.addLayout(shape_buttons)
        # Two rows of two buttons: every column takes half of the panel width.
        shape_io = QGridLayout()
        shape_io.setSpacing(4)
        shape_io.addWidget(self.import_collision_shape_button, 0, 0)
        shape_io.addWidget(self.export_collision_shape_button, 0, 1)
        shape_io.addWidget(self.delete_collision_shape_button, 1, 0)
        shape_io.addWidget(self.overwrite_collision_shape_button, 1, 1)
        shape_io.setColumnStretch(0, 1)
        shape_io.setColumnStretch(1, 1)
        shape_layout.addLayout(shape_io)
        self.collision_shape_status = QLabel("No convex shape loaded.")
        self.collision_shape_status.setWordWrap(True)
        self.collision_shape_progress = QProgressBar()
        self.collision_shape_progress.setRange(0, 0)
        self.collision_shape_progress.setTextVisible(False)
        self.collision_shape_progress.setFixedHeight(10)
        self.collision_shape_progress.hide()
        shape_layout.addWidget(self.collision_shape_progress)
        shape_layout.addWidget(self.collision_shape_status)
        self.collision_shape_tab_layout.addWidget(shape_box)
        self.collision_shape_box = shape_box

        self.collision_geometry_widget = GeometryPartSelectionWidget(
            self, on_component_highlight=self._set_collision_geometry_preview)
        self.collision_geometry_widget.selectionChanged.connect(
            self._sync_collision_generation_controls)
        self.collision_geometry_widget.selectionChanged.connect(
            self._collision_shape_components_changed)
        self.collision_geometry_widget.shapeHighlightChanged.connect(
            self.viewport.set_shape_selected_indices)
        self.viewport.shapeComponentPicked.connect(
            self.collision_geometry_widget.select_shape_component)
        self.viewport.shapeDeselectRequested.connect(
            self.collision_geometry_widget.deselect_component)
        self.collision_shape_tab_layout.addWidget(
            self.collision_geometry_widget, 1)

        spheres_box = QGroupBox("Spheres")
        spheres_layout = QVBoxLayout(spheres_box)
        spheres_layout.setContentsMargins(6, 4, 6, 4)
        spheres_layout.setSpacing(3)
        self.spheres_box = spheres_box

        sphere_buttons_top = QHBoxLayout()
        sphere_buttons_top.setContentsMargins(0, 0, 0, 0)
        sphere_buttons_top.setSpacing(5)
        self.add_legacy_button = QPushButton("Add Legacy Radius")
        self.add_openneoua_collision_button = QPushButton(
            "Add OpenNeoUA Collision")
        self.add_legacy_button.setStyleSheet(
            _type_button_stylesheet(LEGACY))
        self.add_openneoua_collision_button.setStyleSheet(
            _type_button_stylesheet(OPENNEOUA))
        self.add_legacy_button.clicked.connect(
            self.add_legacy_action.trigger)
        self.add_openneoua_collision_button.clicked.connect(
            self.add_openneoua_action.trigger)
        sphere_buttons_top.addWidget(self.add_legacy_button)
        sphere_buttons_top.addWidget(self.add_openneoua_collision_button)
        spheres_layout.addLayout(sphere_buttons_top)

        self.collision_sphere_count_label = QLabel(
            f"OpenNeoUA Spheres: 0 / {UNIT_COLL_MAX_COUNT}")
        self.collision_sphere_count_label.setAlignment(
            Qt.AlignmentFlag.AlignHCenter | Qt.AlignmentFlag.AlignVCenter)
        self.collision_sphere_count_label.setToolTip(
            "Current OpenNeoUA compound collision spheres and the maximum "
            "supported by the runtime parser.")
        spheres_layout.addWidget(self.collision_sphere_count_label)

        sphere_edit_buttons = QHBoxLayout()
        sphere_edit_buttons.setContentsMargins(0, 0, 0, 0)
        sphere_edit_buttons.setSpacing(5)
        self.duplicate_sphere_button = QPushButton("Duplicate Sphere")
        self.delete_sphere_button = QPushButton("Delete Sphere")
        self.duplicate_sphere_button.clicked.connect(
            self.duplicate_action.trigger)
        self.delete_sphere_button.clicked.connect(self.delete_action.trigger)
        self.generate_collision_spheres_button = QToolButton()
        self.generate_collision_spheres_button.setText(
            "Generate Collision Spheres")
        self.generate_collision_spheres_button.setToolTip(
            "Approximate the selected model with editable OpenNeoUA collision "
            "spheres at the chosen geometric accuracy.")
        self.generate_collision_spheres_button.setPopupMode(
            QToolButton.ToolButtonPopupMode.InstantPopup)
        generate_menu = QMenu(self.generate_collision_spheres_button)
        self._populate_generate_collision_spheres_menu(generate_menu)
        self.generate_collision_spheres_button.setMenu(generate_menu)
        self.generate_collision_spheres_button.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        sphere_edit_buttons.addWidget(self.duplicate_sphere_button, 1)
        sphere_edit_buttons.addWidget(self.delete_sphere_button, 1)
        sphere_edit_buttons.addWidget(
            self.generate_collision_spheres_button, 1)
        spheres_layout.addLayout(sphere_edit_buttons)

        sphere_selection_buttons = QHBoxLayout()
        sphere_selection_buttons.setContentsMargins(0, 0, 0, 0)
        sphere_selection_buttons.setSpacing(5)
        self.select_all_spheres_button = QPushButton("Select All Spheres")
        self.select_all_spheres_button.setToolTip(
            "Select every collision sphere in the current Collision tab.")
        self.select_all_spheres_button.clicked.connect(
            self.select_all_spheres)
        self.hide_spheres_button = QPushButton("Hide Sphere")
        self.hide_spheres_button.setToolTip(
            "Hide the selected collision spheres in the 3D preview. Select "
            "hidden rows in the list to show them again.")
        self.hide_spheres_button.clicked.connect(
            self._toggle_selected_sphere_visibility)
        self.isolate_sphere_button = QPushButton("Isolate Sphere")
        self.isolate_sphere_button.setToolTip(
            "Show only the selected collision sphere. Use Unisolate Sphere "
            "to show all spheres again.")
        self.isolate_sphere_button.clicked.connect(
            self._toggle_selected_sphere_isolation)
        sphere_selection_buttons.addWidget(self.select_all_spheres_button, 1)
        sphere_selection_buttons.addWidget(self.hide_spheres_button, 1)
        sphere_selection_buttons.addWidget(self.isolate_sphere_button, 1)
        spheres_layout.addLayout(sphere_selection_buttons)

        self.hide_all_spheres_button = QPushButton("Hide All Spheres")
        self.hide_all_spheres_button.setToolTip(
            "Hide every collision sphere in the 3D preview. When all spheres "
            "are hidden, the same button becomes Show All Spheres.")
        self.hide_all_spheres_button.clicked.connect(
            self._toggle_all_sphere_visibility)
        spheres_layout.addWidget(self.hide_all_spheres_button)

        sphere_modifier_buttons = QHBoxLayout()
        sphere_modifier_buttons.setContentsMargins(0, 0, 0, 0)
        sphere_modifier_buttons.setSpacing(5)
        self.change_type_button = QToolButton()
        self.change_type_button.setText("Change Sphere Type")
        self.change_type_button.setToolTip(
            "Choose exactly which collision category the selected sphere "
            "should become.")
        self.change_type_button.setPopupMode(
            QToolButton.ToolButtonPopupMode.InstantPopup)
        change_type_button_menu = QMenu(self.change_type_button)
        self._populate_change_type_menu(change_type_button_menu)
        self.change_type_button.setMenu(change_type_button_menu)
        self.change_type_button.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self.mirror_sphere_button = QToolButton()
        self.mirror_sphere_button.setText("Mirror Selected Sphere")
        self.mirror_sphere_button.setToolTip(
            "Duplicate the selected compound sphere on the opposite side "
            "of the chosen model axis.")
        self.mirror_sphere_button.setPopupMode(
            QToolButton.ToolButtonPopupMode.InstantPopup)
        mirror_button_menu = QMenu(self.mirror_sphere_button)
        mirror_button_menu.addAction(self.mirror_x_action)
        mirror_button_menu.addAction(self.mirror_y_action)
        mirror_button_menu.addAction(self.mirror_z_action)
        self.mirror_sphere_button.setMenu(mirror_button_menu)
        self.mirror_sphere_button.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        sphere_modifier_buttons.addWidget(self.change_type_button, 1)
        sphere_modifier_buttons.addWidget(self.mirror_sphere_button, 1)
        spheres_layout.addLayout(sphere_modifier_buttons)

        sphere_history_buttons = QHBoxLayout()
        sphere_history_buttons.setContentsMargins(0, 0, 0, 0)
        sphere_history_buttons.setSpacing(5)
        self.undo_button = QPushButton("Undo")
        self.redo_button = QPushButton("Redo")
        self.undo_button.clicked.connect(self.undo_action.trigger)
        self.redo_button.clicked.connect(self.redo_action.trigger)
        sphere_history_buttons.addWidget(self.undo_button, 1)
        sphere_history_buttons.addWidget(self.redo_button, 1)
        spheres_layout.addLayout(sphere_history_buttons)

        self.sphere_tree.setMinimumHeight(82)
        self.sphere_tree.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        spheres_box.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        sphere_header = self.sphere_tree.header()
        sphere_header.setMinimumSectionSize(38)
        # Keep the complete type name readable at the compact pane width.
        # The remaining columns stay available through horizontal scrolling.
        sphere_header.setStretchLastSection(False)
        sphere_header.setSectionResizeMode(
            0, QHeaderView.ResizeMode.Interactive)
        type_width = max(
            self.sphere_tree.fontMetrics().horizontalAdvance(label)
            for label in TYPE_LABELS.values()) + 16
        self.sphere_tree.setColumnWidth(0, type_width)
        self.sphere_tree.setHorizontalScrollBarPolicy(
            Qt.ScrollBarPolicy.ScrollBarAsNeeded)

        # Show up to three decimals here while keeping finer imported values
        # in the project and script writer.
        compact_widths = {1: 62, 2: 56, 3: 60, 4: 60, 5: 60}
        for column, width in compact_widths.items():
            sphere_header.setSectionResizeMode(
                column, QHeaderView.ResizeMode.Fixed)
            self.sphere_tree.setColumnWidth(column, width)
            self.sphere_tree.headerItem().setTextAlignment(
                column,
                Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)
        sphere_header.setSectionResizeMode(
            6, QHeaderView.ResizeMode.Fixed)
        self.sphere_tree.setColumnWidth(6, 42)
        self.sphere_tree.headerItem().setTextAlignment(
            6, Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)
        spheres_layout.addWidget(self.sphere_tree)

        # Radius belongs to the Spheres workspace rather than being another
        # full-height properties group.  Keep it compact under the sphere list,
        # mirroring the Move Element panel's "control + strength" structure.
        self.radius_title = QLabel("Sphere Radius", spheres_box)
        # Compatibility attribute only.  The Spheres group already provides
        # the section title, so another heading here created a large dead zone
        # between the table and the actual Radius control.
        self.radius_title.hide()
        radius_layout = QHBoxLayout()
        self.radius_layout = radius_layout
        radius_layout.setContentsMargins(0, 0, 0, 0)
        radius_layout.setSpacing(5)
        radius_layout.addWidget(QLabel("Radius"))
        self.radius_slider = QSlider(Qt.Orientation.Horizontal)
        self.radius_slider.setRange(0, _RADIUS_SLIDER_STEPS)
        self.radius_slider.sliderPressed.connect(
            self._begin_radius_slider)
        self.radius_slider.valueChanged.connect(
            self._radius_slider_changed)
        self.radius_slider.sliderReleased.connect(
            self._finish_radius_slider)
        radius_layout.addWidget(self.radius_slider, 1)
        self.radius_spin = self._coordinate_spin()
        self.radius_spin.setMinimum(1.0)
        self.radius_spin.setDecimals(2)
        self.radius_spin.setSingleStep(1.0)
        self.radius_spin.setKeyboardTracking(True)
        self.radius_spin.valueChanged.connect(
            self._radius_spin_changed)
        self.radius_spin.editingFinished.connect(
            self._finish_radius_spin_edit)
        # Reserve enough room for the largest displayed radius and spin
        # arrows; the slider uses the remaining space.
        self.radius_spin.setMinimumWidth(self.radius_spin.sizeHint().width())
        radius_layout.addWidget(self.radius_spin)
        spheres_layout.addLayout(radius_layout)

        self.collision_tab_layout.addWidget(spheres_box, 1)

        self.fire_points_box = QGroupBox("Fire Points")
        self.fire_points_box.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        self.fire_points_box.customContextMenuRequested.connect(
            self._show_fire_points_context_menu)
        fire_layout = QVBoxLayout(self.fire_points_box)
        fire_layout.setContentsMargins(6, 4, 6, 4)
        fire_layout.setSpacing(3)
        fire_buttons = QHBoxLayout()
        fire_buttons.setContentsMargins(0, 0, 0, 0)
        fire_buttons.setSpacing(5)
        self.add_fire_point_button = QPushButton("Add Fire Point")
        self.add_fire_point_button.setToolTip(
            "Enable the vanilla fire_x/fire_y/fire_z rack or add one more "
            "derived muzzle by increasing num_weapons. Vanilla Fire Points "
            "share one symmetric rack rather than independent offsets.")
        self.add_fire_point_button.clicked.connect(self.add_fire_point)
        self.remove_fire_point_button = QPushButton("Remove")
        self.remove_fire_point_button.setToolTip(
            "Remove one muzzle from the vanilla rack. With multiple muzzles "
            "the remaining Fire Points are re-spaced symmetrically by the "
            "vanilla num_weapons rule; removing the last point disables the "
            "fire-point block.")
        self.remove_fire_point_button.clicked.connect(self.remove_fire_point)
        self.reset_fire_point_button = QPushButton("Reset Position")
        self.reset_fire_point_button.setToolTip(
            "Reset vanilla fire_x/fire_y/fire_z to 0 / 0 / 0. If no Fire "
            "Point is active, this also creates one muzzle at the origin.")
        self.reset_fire_point_button.clicked.connect(
            self._reset_fire_point_position)
        fire_buttons.addWidget(self.add_fire_point_button, 1)
        fire_buttons.addWidget(self.remove_fire_point_button, 1)
        fire_buttons.addWidget(self.reset_fire_point_button, 1)
        fire_layout.addLayout(fire_buttons)
        fire_grid = QGridLayout()
        fire_grid.setHorizontalSpacing(5)
        fire_grid.setVerticalSpacing(3)
        self.fire_point_spins = {}
        for index, axis in enumerate(("X", "Y", "Z")):
            column = index * 2
            fire_grid.addWidget(QLabel(axis), 0, column)
            spin = CompactScaleSpinBox()
            spin.setRange(-1_000_000.0, 1_000_000.0)
            spin.setDecimals(2)
            spin.setSingleStep(1.0)
            spin.setKeyboardTracking(True)
            spin.setMinimumWidth(72)
            spin.setToolTip(
                f"Vanilla fire_{axis.lower()} projectile spawn offset.")
            key = f"fire_{axis.lower()}"
            spin.valueChanged.connect(
                lambda value, field=key:
                self._fire_point_value_changed(field, value))
            spin.editingFinished.connect(
                lambda field=key: self._finish_vehicle_preview_edit(field))
            self.fire_point_spins[axis.lower()] = spin
            fire_grid.addWidget(spin, 0, column + 1)
        self.fire_x_spin = self.fire_point_spins["x"]
        self.fire_y_spin = self.fire_point_spins["y"]
        self.fire_z_spin = self.fire_point_spins["z"]
        fire_grid.addWidget(QLabel("Weapons Min"), 1, 0)
        self.num_weapons_spin = QSpinBox()
        self.num_weapons_spin.setRange(0, 255)
        self.num_weapons_spin.setValue(1)
        self.num_weapons_spin.setMinimumWidth(72)
        self.num_weapons_spin.setToolTip(
            "OpenNeoUA num_weapons lower endpoint. Set Min = Max for a fixed "
            "count; Min < Max exports the inclusive min~max range. Fixed 0 "
            "keeps vanilla one-projectile semantics.")
        self.num_weapons_spin.valueChanged.connect(
            self._num_weapons_changed)
        self.num_weapons_spin.editingFinished.connect(
            lambda: self._finish_vehicle_preview_edit("num_weapons"))
        fire_grid.addWidget(self.num_weapons_spin, 1, 1, 1, 2)
        fire_grid.addWidget(QLabel("Weapons Max"), 1, 3)
        self.num_weapons_max_spin = QSpinBox()
        self.num_weapons_max_spin.setRange(0, 255)
        self.num_weapons_max_spin.setValue(1)
        self.num_weapons_max_spin.setMinimumWidth(72)
        self.num_weapons_max_spin.setToolTip(
            "OpenNeoUA num_weapons upper endpoint. The 3D Fire Point preview "
            "shows the largest possible salvo; lower random rolls are re-spaced "
            "by the runtime using the same vanilla symmetric rack rule.")
        self.num_weapons_max_spin.valueChanged.connect(
            self._num_weapons_max_changed)
        self.num_weapons_max_spin.editingFinished.connect(
            lambda: self._finish_vehicle_preview_edit("num_weapons_max"))
        fire_grid.addWidget(self.num_weapons_max_spin, 1, 4, 1, 2)
        for column in (1, 3, 5):
            fire_grid.setColumnStretch(column, 1)
        fire_layout.addLayout(fire_grid)
        self.fire_point_notice = QLabel("")
        self.fire_point_notice.hide()
        self.fire_point_tree.setMinimumHeight(82)
        self.fire_point_tree.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        fire_header = self.fire_point_tree.header()
        fire_header.setSectionResizeMode(0, QHeaderView.ResizeMode.Stretch)
        for column in (1, 2, 3):
            fire_header.setSectionResizeMode(
                column, QHeaderView.ResizeMode.ResizeToContents)
            self.fire_point_tree.headerItem().setTextAlignment(
                column, Qt.AlignmentFlag.AlignRight
                | Qt.AlignmentFlag.AlignVCenter)
        fire_layout.addWidget(self.fire_point_tree, 1)
        self.fire_points_box.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        self.fire_points_tab_layout.addWidget(self.fire_points_box, 1)

        self.gun_points_box = QGroupBox("Gun Points")
        self.gun_points_box.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        self.gun_points_box.customContextMenuRequested.connect(
            self._show_gun_points_context_menu)
        gun_layout = QVBoxLayout(self.gun_points_box)
        self.gun_layout = gun_layout
        gun_layout.setContentsMargins(6, 4, 6, 4)
        gun_layout.setSpacing(3)

        gun_family_row = QHBoxLayout()
        gun_family_row.setContentsMargins(0, 0, 0, 0)
        gun_family_row.setSpacing(5)
        gun_family_row.addWidget(QLabel("Gun Point type"))
        self.gun_point_type_combo = QComboBox()
        self.gun_point_type_combo.addItem(
            "Vanilla (Robo only)", "robo")
        self.gun_point_type_combo.addItem(
            "OpenNeoUA (All vehicle classes)", "unit")
        self.gun_point_type_combo.setCurrentIndex(1)
        self.gun_point_type_combo.setSizeAdjustPolicy(
            QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
        self.gun_point_type_combo.setMinimumContentsLength(12)
        self.gun_point_type_combo.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self.gun_point_type_combo.setToolTip(
            "Chooses the script family for the selected Gun Point, converting "
            "it immediately when one is selected. With no point selected it "
            "sets the family used by newly-added Gun Points. Vanilla writes "
            "robo_* and is intended for Host Station/Robo classes; OpenNeoUA "
            "writes generic unit_* and works on all vehicle classes.")
        self.gun_point_type_combo.currentIndexChanged.connect(
            self._new_gun_point_scheme_changed)
        gun_family_row.addWidget(self.gun_point_type_combo, 1)
        gun_layout.addLayout(gun_family_row)

        gun_buttons = QGridLayout()
        gun_buttons.setHorizontalSpacing(5)
        gun_buttons.setVerticalSpacing(3)
        self.add_gun_point_button = QPushButton("Add Gun Point")
        self.add_gun_point_button.setToolTip(
            "Add a real vehicle-side gun mount using the Gun Point type "
            "selected above.")
        self.add_gun_point_button.clicked.connect(self.add_gun_point)
        self.remove_gun_point_button = QPushButton("Delete")
        self.remove_gun_point_button.clicked.connect(self.remove_gun_point)
        self.reset_gun_point_button = QPushButton("Restore Loaded Position")
        self.reset_gun_point_button.setToolTip(
            "Restore the selected Gun Point's X/Y/Z as loaded from the script.")
        self.reset_gun_point_button.clicked.connect(self._reset_gun_point_position)
        self.zero_gun_point_button = QPushButton("Move to 0 / 0 / 0")
        self.zero_gun_point_button.setToolTip(
            "Move the selected Gun Point to the model origin.")
        self.zero_gun_point_button.clicked.connect(self._zero_gun_point_position)
        self.reset_all_gun_points_button = QPushButton("Reset All")
        self.reset_all_gun_points_button.setToolTip(
            "Restore every Gun Point and all referenced turret angles to the "
            "values loaded from the current script. If the loaded source "
            "contained no Gun Points, remove all points authored after load.")
        self.reset_all_gun_points_button.clicked.connect(
            self._reset_all_gun_points)
        gun_buttons.addWidget(self.add_gun_point_button, 0, 0)
        gun_buttons.addWidget(self.remove_gun_point_button, 0, 1)
        gun_buttons.addWidget(self.reset_gun_point_button, 1, 0)
        gun_buttons.addWidget(self.zero_gun_point_button, 1, 1)
        gun_buttons.addWidget(self.reset_all_gun_points_button, 2, 0, 1, 2)
        gun_buttons.setColumnStretch(0, 1)
        gun_buttons.setColumnStretch(1, 1)
        gun_layout.addLayout(gun_buttons)
        self.show_mounted_flak = QCheckBox("Show Mounted Flak")
        self.show_mounted_flak.setChecked(True)
        self.show_mounted_flak.setToolTip(
            "Show the model mounted at each point. Use Direction or the Dir fields to aim.")
        self.show_mounted_flak.toggled.connect(self._sync_workspace_overlay_visibility)
        gun_layout.addWidget(self.show_mounted_flak)

        self.gun_family_value = QLabel("No point selected")
        self.gun_family_value.setStyleSheet(
            "color: rgb(178, 78, 238); font-size: 10px;")
        self.gun_family_value.setToolTip(
            "Shows the actual script family of the selected point. Changing "
            "Gun Point type converts between legacy robo_* and generic unit_* "
            "syntax and the exported script follows the new family.")
        gun_layout.addWidget(self.gun_family_value)

        # The right pane is now deliberately wider, so Gun Point authoring can
        # stay compact without truncating signed coordinates: X/Y/Z share one
        # row, direction shares a second row, and Vehicle/Name share a third.
        gun_fields_grid = QGridLayout()
        self.gun_fields_grid = gun_fields_grid
        gun_fields_grid.setHorizontalSpacing(5)
        gun_fields_grid.setVerticalSpacing(3)
        self.gun_point_spins = {}
        self.gun_dir_spins = {}

        for pair, axis in enumerate(("X", "Y", "Z")):
            label_column = pair * 2
            field_column = label_column + 1
            gun_fields_grid.addWidget(QLabel(axis), 0, label_column)
            spin = CompactScaleSpinBox()
            spin.setRange(-1_000_000.0, 1_000_000.0)
            spin.setDecimals(2)
            spin.setSingleStep(1.0)
            spin.setKeyboardTracking(True)
            spin.setMinimumWidth(82)
            spin.setMaximumWidth(132)
            spin.setSizePolicy(
                QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
            spin.setToolTip(f"Gun mount local {axis} position.")
            field = axis.lower()
            spin.valueChanged.connect(
                lambda value, name=field:
                self._gun_point_value_changed(name, value))
            spin.editingFinished.connect(
                lambda name=field: self._finish_vehicle_preview_edit(
                    f"gun_{name}"))
            self.gun_point_spins[field] = spin
            gun_fields_grid.addWidget(spin, 0, field_column)
            gun_fields_grid.setColumnStretch(field_column, 1)

        for pair, axis in enumerate(("X", "Z", "Y")):
            label_column = pair * 2
            field_column = label_column + 1
            label = QLabel(f"Dir {axis}")
            gun_fields_grid.addWidget(label, 1, label_column)
            if axis == "Y":
                self.gun_dir_y_label = label
            dir_spin = CompactScaleSpinBox()
            dir_spin.setRange(-1.0, 1.0)
            dir_spin.setDecimals(0)
            dir_spin.setSingleStep(1.0)
            dir_spin.setSingleStep(1.0)
            dir_spin.setKeyboardTracking(True)
            dir_spin.setMinimumWidth(82)
            dir_spin.setMaximumWidth(132)
            dir_spin.setSizePolicy(
                QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
            dir_spin.setToolTip(
                f"Gun mount local direction {axis}.")
            dir_field = f"dir_{axis.lower()}"
            dir_spin.valueChanged.connect(
                lambda value, name=dir_field:
                self._gun_point_value_changed(name, value))
            dir_spin.editingFinished.connect(
                lambda name=dir_field: self._finish_vehicle_preview_edit(
                    f"gun_{name}"))
            self.gun_dir_spins[axis.lower()] = dir_spin
            gun_fields_grid.addWidget(dir_spin, 1, field_column)

        gun_fields_grid.addWidget(QLabel("Direction"), 2, 0)
        self.gun_direction_slider = GunDirectionSlider()
        self.gun_direction_slider.pressed.connect(self._begin_gun_direction_edit)
        self.gun_direction_slider.changed.connect(self._gun_direction_changed)
        self.gun_direction_slider.released.connect(self._finish_gun_direction_edit)
        gun_fields_grid.addWidget(self.gun_direction_slider, 2, 1, 1, 5)

        gun_fields_grid.addWidget(QLabel("Vehicle"), 3, 0)
        self.gun_type_spin = QSpinBox()
        self.gun_type_spin.setRange(0, 255)
        self.gun_type_spin.setMinimumWidth(82)
        self.gun_type_spin.setMaximumWidth(132)
        self.gun_type_spin.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self.gun_type_spin.setToolTip(
            "Vehicle prototype ID used for the mounted gun/flak.")
        self.gun_type_spin.valueChanged.connect(self._gun_type_changed)
        self.gun_type_spin.editingFinished.connect(
            lambda: self._finish_vehicle_preview_edit("gun_type"))
        gun_fields_grid.addWidget(self.gun_type_spin, 3, 1)
        self.sector_flak_combo = QComboBox()
        self.sector_flak_combo.setToolTip(
            "This gun point accepts only vehicles with model = gun.")
        self.sector_flak_combo.setPlaceholderText("Select Flak")
        self.sector_flak_combo.currentIndexChanged.connect(
            self._sector_flak_changed)
        gun_fields_grid.addWidget(self.sector_flak_combo, 3, 1)
        self.sector_flak_combo.hide()

        gun_fields_grid.addWidget(QLabel("Name"), 3, 2)
        self.gun_name_edit = QLineEdit()
        self.gun_name_edit.setPlaceholderText("optional")
        self.gun_name_edit.setToolTip(
            "When the referenced Vehicle is loaded, this shows its script "
            "name read-only. Otherwise edit robo_gun_name / unit_gun_name "
            "for this mount.")
        self.gun_name_edit.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self.gun_name_edit.editingFinished.connect(self._gun_name_changed)
        gun_fields_grid.addWidget(self.gun_name_edit, 3, 3, 1, 3)
        gun_layout.addLayout(gun_fields_grid)

        self.turret_limits_group = QGroupBox("Turret Limits (referenced Vehicle)")
        turret_layout = QGridLayout(self.turret_limits_group)
        turret_layout.setContentsMargins(6, 4, 6, 4)
        turret_layout.setHorizontalSpacing(6)
        turret_layout.setVerticalSpacing(3)
        self.turret_limits_source = QLabel("Select a Gun Point")
        self.turret_limits_source.setAlignment(
            Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)
        self.turret_limits_source.setStyleSheet(
            "font-size: 10px; color: #aeb6c2;")
        turret_layout.addWidget(self.turret_limits_source, 0, 0, 1, 4)
        self.turret_limit_sliders = {}
        self.turret_limit_spins = {}
        angle_specs = (
            ("side", "Side", TURRET_SIDE_COLOR),
            ("up", "Up", TURRET_UP_COLOR),
            ("down", "Down", TURRET_DOWN_COLOR),
        )
        for row, (field, label, color) in enumerate(angle_specs, 1):
            title = QLabel(label)
            title.setStyleSheet(
                f"color: rgb({color.red()}, {color.green()}, {color.blue()});")
            turret_layout.addWidget(title, row, 0)
            slider = QSlider(Qt.Orientation.Horizontal)
            slider.setRange(0, _gun_angle_max(field))
            slider.setSingleStep(10)
            slider.setPageStep(100)
            slider.setToolTip(
                f"gun_{field}_angle in radians x 1000. The 3D arc updates "
                "while this slider moves.")
            slider.sliderPressed.connect(
                lambda name=field: self._begin_turret_limit_slider(name))
            slider.valueChanged.connect(
                lambda value, name=field:
                self._turret_limit_value_changed(
                    name, value, from_slider=True))
            slider.sliderReleased.connect(
                lambda name=field: self._finish_turret_limit_slider(name))
            turret_layout.addWidget(slider, row, 1, 1, 2)
            spin = QSpinBox()
            spin.setRange(0, _gun_angle_max(field))
            spin.setSingleStep(10)
            spin.setKeyboardTracking(True)
            spin.setMinimumWidth(76)
            spin.setMaximumWidth(104)
            spin.setToolTip(
                f"Exact gun_{field}_angle script value (radians x 1000).")
            spin.valueChanged.connect(
                lambda value, name=field:
                self._turret_limit_value_changed(name, value))
            spin.editingFinished.connect(
                lambda name=field:
                self._finish_vehicle_preview_edit(f"turret_{name}"))
            turret_layout.addWidget(spin, row, 3)
            self.turret_limit_sliders[field] = slider
            self.turret_limit_spins[field] = spin
        turret_layout.setColumnStretch(1, 1)
        turret_layout.setColumnStretch(2, 1)
        self.turret_limits_effective = QLabel("")
        self.turret_limits_effective.setWordWrap(True)
        self.turret_limits_effective.setStyleSheet(
            "font-size: 10px; color: #aeb6c2;")
        turret_layout.addWidget(self.turret_limits_effective, 4, 0, 1, 4)
        gun_layout.addWidget(self.turret_limits_group)

        self.gun_point_tree.setMinimumHeight(82)
        self.gun_point_tree.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        gun_header = self.gun_point_tree.header()
        gun_header.setStretchLastSection(False)
        for column, width in enumerate(GUN_POINT_TABLE_BASE_WIDTHS):
            gun_header.setSectionResizeMode(column, QHeaderView.ResizeMode.Fixed)
            self.gun_point_tree.setColumnWidth(column, width)
            self.gun_point_tree.headerItem().setTextAlignment(
                column, (Qt.AlignmentFlag.AlignLeft if column in (0, 1)
                         else Qt.AlignmentFlag.AlignRight)
                | Qt.AlignmentFlag.AlignVCenter)
        self.gun_point_tree.setHorizontalScrollBarPolicy(
            Qt.ScrollBarPolicy.ScrollBarAsNeeded)
        self.gun_point_tree.viewport().installEventFilter(self)
        self._layout_gun_point_columns(
            self.gun_point_tree.viewport().width())
        gun_layout.addWidget(self.gun_point_tree, 1)
        self.gun_points_box.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        self.gun_points_tab_layout.addWidget(self.gun_points_box, 1)

        self.cockpit_box = QGroupBox("Cockpit View")
        self.cockpit_box.setContextMenuPolicy(
            Qt.ContextMenuPolicy.CustomContextMenu)
        self.cockpit_box.customContextMenuRequested.connect(
            self._show_cockpit_context_menu)
        cockpit_layout = QVBoxLayout(self.cockpit_box)
        cockpit_layout.setContentsMargins(6, 4, 6, 4)
        cockpit_layout.setSpacing(3)

        self.cockpit_camera_button = QPushButton("Enable Cockpit Camera Offset")
        self.cockpit_camera_button.setToolTip(
            "Enable the OpenNeoUA cockpit-camera authoring workspace. Until this "
            "button is pressed, no cockpit parameters are written and the "
            "cockpit preview remains inactive. Imported scripts that already "
            "contain cockpit offsets enable it automatically.")
        self.cockpit_camera_button.clicked.connect(
            self._toggle_cockpit_camera)
        cockpit_layout.addWidget(self.cockpit_camera_button)

        cockpit_preview_grid = QGridLayout()
        cockpit_preview_grid.setHorizontalSpacing(6)
        cockpit_preview_grid.setVerticalSpacing(2)
        cockpit_preview_grid.addWidget(QLabel("Runtime model"), 0, 0)
        self.cockpit_model_state_combo = QComboBox()
        self.cockpit_model_state_combo.addItem(
            "Player / normal (vp_normal)", "normal")
        self.cockpit_model_state_combo.addItem(
            "Idle / stationary (vp_wait)", "idle")
        self.cockpit_model_state_combo.setToolTip(
            "Preview-only VP state. OpenNeoUA can render vp_wait while the "
            "vehicle is idle and vp_normal while moving; this selector never "
            "changes script data.")
        self.cockpit_model_state_combo.currentIndexChanged.connect(
            self._cockpit_preview_setting_changed)
        cockpit_preview_grid.addWidget(self.cockpit_model_state_combo, 0, 1)

        cockpit_preview_grid.addWidget(QLabel("Runtime aspect"), 1, 0)
        self.cockpit_runtime_aspect_combo = QComboBox()
        self.cockpit_runtime_aspect_combo.addItem(
            "4:3 (default / vanilla)", 4.0 / 3.0)
        self.cockpit_runtime_aspect_combo.addItem("16:10", 16.0 / 10.0)
        self.cockpit_runtime_aspect_combo.addItem("16:9", 16.0 / 9.0)
        self.cockpit_runtime_aspect_combo.setToolTip(
            "Logical OpenNeoUA graphics aspect used by matrixAspectCorrection(). "
            "4:3 is the vanilla-safe default and matches a 640x480 vid.def. "
            "Changing it updates only the live preview; cockpit X/Y/Z output "
            "is never modified.")
        self.cockpit_runtime_aspect_combo.currentIndexChanged.connect(
            self._cockpit_preview_setting_changed)
        cockpit_preview_grid.addWidget(
            self.cockpit_runtime_aspect_combo, 1, 1)
        cockpit_preview_grid.setColumnStretch(1, 1)
        cockpit_layout.addLayout(cockpit_preview_grid)

        self.cockpit_preview_info = QLabel("")
        self.cockpit_preview_info.setWordWrap(True)
        self.cockpit_preview_info.setStyleSheet(
            "font-size: 10px; color: #aeb6c2;")
        cockpit_layout.addWidget(self.cockpit_preview_info)

        self.cockpit_controls = QWidget()
        cockpit_controls_layout = QVBoxLayout(self.cockpit_controls)
        cockpit_controls_layout.setContentsMargins(0, 0, 0, 0)
        cockpit_controls_layout.setSpacing(3)

        cockpit_grid = QGridLayout()
        cockpit_grid.setHorizontalSpacing(6)
        cockpit_grid.setVerticalSpacing(3)
        self.cockpit_camera_spins = {}
        for column, axis in enumerate(("X", "Y", "Z")):
            cockpit_grid.addWidget(QLabel(axis), 0, column)
            spin = CompactScaleSpinBox()
            spin.setRange(-1_000_000.0, 1_000_000.0)
            spin.setDecimals(2)
            spin.setSingleStep(1.0)
            spin.setKeyboardTracking(True)
            spin.setMinimumWidth(88)
            spin.setSizePolicy(
                QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
            spin.setToolTip(
                f"{axis} of OpenNeoUA cockpit_camera_offset_xyz in "
                "vehicle-local coordinates.")
            field = axis.lower()
            spin.valueChanged.connect(
                lambda value, name=field:
                self._cockpit_value_changed(name, value))
            spin.editingFinished.connect(
                lambda name=field:
                self._finish_vehicle_preview_edit(f"cockpit_{name}"))
            self.cockpit_camera_spins[field] = spin
            cockpit_grid.addWidget(spin, 1, column)
            cockpit_grid.setColumnStretch(column, 1)
        self.cockpit_x_spin = self.cockpit_camera_spins["x"]
        self.cockpit_y_spin = self.cockpit_camera_spins["y"]
        self.cockpit_z_spin = self.cockpit_camera_spins["z"]
        cockpit_controls_layout.addLayout(cockpit_grid)

        cockpit_buttons = QHBoxLayout()
        self.reset_cockpit_button = QPushButton("Reset Position to 0 / 0 / 0")
        self.reset_cockpit_button.setToolTip(
            "Reset the active cockpit camera position to the vehicle origin. "
            "Use Disable Cockpit Camera Offset to remove the parameters.")
        self.reset_cockpit_button.clicked.connect(self._reset_cockpit_camera)
        cockpit_buttons.addWidget(self.reset_cockpit_button)
        self.restore_script_cockpit_button = QPushButton(
            "Restore Script Position")
        self.restore_script_cockpit_button.setToolTip(
            "Restore the cockpit X/Y/Z coordinates read from the last loaded "
            "or imported vehicle script. Disabled when that script did not "
            "contain cockpit_camera_offset_xyz.")
        self.restore_script_cockpit_button.clicked.connect(
            self._restore_loaded_cockpit_camera)
        cockpit_buttons.addWidget(self.restore_script_cockpit_button)
        cockpit_controls_layout.addLayout(cockpit_buttons)

        # This output is display-only and always contains at most the three
        # cockpit offset lines. A QLabel is a better fit than a scrollable
        # text editor here: it gives deterministic centered text and cannot
        # expose an unnecessary horizontal scrollbar/focus underline.
        self.cockpit_output = QLabel()
        self.cockpit_output.setTextFormat(Qt.TextFormat.PlainText)
        self.cockpit_output.setAlignment(
            Qt.AlignmentFlag.AlignHCenter | Qt.AlignmentFlag.AlignVCenter)
        self.cockpit_output.setTextInteractionFlags(
            Qt.TextInteractionFlag.TextSelectableByMouse)
        self.cockpit_output.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.cockpit_output.setFrameShape(QFrame.Shape.StyledPanel)
        self.cockpit_output.setFrameShadow(QFrame.Shadow.Sunken)
        self.cockpit_output.setMinimumHeight(56)
        self.cockpit_output.setMaximumHeight(72)
        self.cockpit_output.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        cockpit_controls_layout.addWidget(self.cockpit_output)
        cockpit_layout.addWidget(self.cockpit_controls)
        cockpit_layout.addStretch(1)
        self.cockpit_box.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        self.cockpit_tab_layout.addWidget(self.cockpit_box, 1)

        self.type_value = QLabel("None", self)
        self.index_value = QLabel("None", self)
        self.selected_element_label = QLabel("None", self)
        self.runtime_radius_value = QLabel("", self)
        for control in (self.type_value, self.index_value, self.selected_element_label,
                        self.runtime_radius_value):
            control.hide()

        transform_box = QGroupBox("Move Element")
        self.transform_box = transform_box
        transform_box.setToolTip(
            "Move the selected compound sphere or Fire Point. "
            "With the viewport focused: Left/Right move on X, Up/Down move "
            "on Z, and Page Up/Page Down move on Y. Every key press uses "
            "the current Move strength value.")
        transform_layout = QVBoxLayout(transform_box)
        transform_layout.setContentsMargins(6, 5, 6, 5)
        transform_layout.setSpacing(4)
        self.gizmo = AxisMoveGizmo()
        self.gizmo.setMinimumSize(300, 150)
        self.gizmo.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        self.gizmo.directionTriggered.connect(self._gizmo_nudge)
        transform_layout.addWidget(self.gizmo, 1)
        self.gizmo_view_hint = QLabel(
            "Drag empty gizmo space to rotate its controls only. "
            "Double-click empty space to realign.")
        self.gizmo_view_hint.setWordWrap(True)
        self.gizmo_view_hint.setProperty("studioRole", "hint")
        transform_layout.addWidget(self.gizmo_view_hint)
        strength_row = QHBoxLayout()
        strength_row.addWidget(QLabel("Move strength"))
        self.move_strength_slider = QSlider(Qt.Orientation.Horizontal)
        self.move_strength_slider.setRange(1, 500)
        self.move_strength_slider.setValue(1)
        self.move_strength_spin = QSpinBox()
        self.move_strength_spin.setRange(1, 1_000_000)
        self.move_strength_spin.setValue(1)
        self._gun_move_strength = 50
        self._other_move_strength = 1
        self._move_strength_on_gun_tab = False
        # Leave enough room for the full 1,000,000 range plus the
        # QSpinBox step buttons; the old 58-72 px box clipped typed values.
        self.move_strength_spin.setMinimumWidth(96)
        self.move_strength_spin.setMaximumWidth(112)
        self.move_strength_value = self.move_strength_spin
        self.move_strength_slider.valueChanged.connect(
            self._move_strength_slider_changed)
        self.move_strength_spin.valueChanged.connect(
            self._move_strength_spin_changed)
        strength_row.addWidget(self.move_strength_slider, 1)
        strength_row.addWidget(self.move_strength_spin)
        transform_layout.addLayout(strength_row)
        # Fixed workspace height keeps the gizmo identical when switching
        # tabs; only the properties area above grows/shrinks with the window.
        transform_box.setFixedHeight(248)
        transform_box.setSizePolicy(
            QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        # One shared gizmo is reused by every domain tab.  Keeping it directly
        # below the tabs avoids four duplicate widgets and uses the newly freed
        # lower-right area for a much larger, easier-to-read control.
        right.addWidget(transform_box, 0)
        # Free space below the gizmo; only Cockpit View uses it (see _fit_cockpit_tab_height).
        right.addStretch(0)
        self._properties_tail_index = right.count() - 1
        properties_scroll = QScrollArea()
        properties_scroll.setWidgetResizable(True)
        properties_scroll.setFrameShape(QFrame.Shape.NoFrame)
        # Keep the authoring column compact and horizontally stable. Lists may
        # still scroll internally, while the outer pane is allowed to scroll
        # vertically when the active workspace is taller than the window.
        properties_scroll.setHorizontalScrollBarPolicy(
            Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        # Keep the properties pane vertically scrollable when the current
        # workspace is taller than the available window.  Do not pin the
        # scrollbar: Qt also uses it internally to bring focused controls and
        # tab pages into view, so forcing it back to zero breaks normal tab
        # interaction and mouse-wheel navigation.
        properties_scroll.setVerticalScrollBarPolicy(
            Qt.ScrollBarPolicy.ScrollBarAlwaysOn)
        properties_scroll_bar = properties_scroll.verticalScrollBar()
        properties_scroll_bar.setEnabled(
            properties_scroll_bar.maximum() > properties_scroll_bar.minimum())
        properties_scroll_bar.rangeChanged.connect(
            lambda minimum, maximum, bar=properties_scroll_bar:
            bar.setEnabled(maximum > minimum))
        # Keep the authoring column at the user-validated compact width while
        # still leaving room for all four full tab labels and controls.
        # The user can continue widening it manually when desired.
        properties_scroll.setMinimumWidth(420)
        properties_scroll.setMaximumWidth(760)
        properties.setMinimumWidth(0)
        properties.setMinimumHeight(0)
        properties.setSizePolicy(
            QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Expanding)
        properties_scroll.setWidget(properties)
        self.properties_scroll = properties_scroll
        splitter.addWidget(properties_scroll)
        splitter.setStretchFactor(0, 0)
        splitter.setStretchFactor(1, 1)
        splitter.setStretchFactor(2, 0)
        # Start at the user-validated splitter proportions: the archive list is
        # wide enough for full resource names, while the properties column is
        # compact and the viewport remains the flexible central workspace.
        splitter.setSizes([340, 850, 430])
