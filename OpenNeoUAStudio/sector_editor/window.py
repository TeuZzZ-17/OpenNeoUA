"""Sector Editor workspace, sharing the Studio shell, resource loaders and renderer."""

from __future__ import annotations

from studio.ui.playback_controls import (
    PlaybackAudioControl,
    PlaybackButton,
    PlaybackStepButton,
    PlaybackSpeedSpinBox,
)
from pathlib import Path

from PySide6.QtCore import QTimer, Qt, Signal
from PySide6.QtGui import QAction, QKeySequence
from PySide6.QtWidgets import (
    QButtonGroup,
    QCheckBox,
    QComboBox,
    QDialog,
    QDialogButtonBox,
    QFileDialog,
    QFormLayout,
    QAbstractItemView,
    QGridLayout,
    QHBoxLayout,
    QInputDialog,
    QLabel,
    QLineEdit,
    QMainWindow,
    QMenu,
    QMessageBox,
    QPlainTextEdit,
    QPushButton,
    QRadioButton,
    QSizePolicy,
    QSpinBox,
    QSplitter,
    QStackedWidget,
    QTabWidget,
    QToolButton,
    QVBoxLayout,
    QWidget,
)

from map_editor import bootstrap
from map_editor.core.asset_bridge import SetAssets
from map_editor.render.sector_mesh import SectorMeshLibrary
from studio.exchange.portable import DirectoryIndex
from studio.ui.tabs import PaletteTabStrip
from studio.ui.widgets import (
    configure_operation_status_bar, install_standard_file_menu_tail,
    loading_resources, use_standard_list_style, ViewportWidthScrollArea,
)
from .document import AUTO, SetDocument, SET_FOLDERS, table_issues
from studio.rendering.gpu import add_renderer_badge
from .viewport import SectorViewport
from .interactions import ModelList, SectorList
from .visual_aids import GroundPreview, MapIconPreview, SymbolPreview
from .previews import CardPreviews
from .effects_editor import DestructionEffectsEditor
from studio.ui.sorting import add_list_sort
from .window_common import COLLISION_MODES, SECTOR_VIEWS, STATES
from .window_playback import _SectorPlaybackMixin
from .window_cells import _SectorCellsMixin
from .window_files import _SectorFilesMixin
from .window_forms import _SectorFormsMixin
from .window_buildings import _SectorBuildingsMixin
from .buildings_editor import BuildingBrowserWidget, BuildingEditorWidget



def button(text, callback, layout):
    control = QPushButton(text)
    control.clicked.connect(callback)
    layout.addWidget(control)
    return control


def scroll_page(content):
    scroll = ViewportWidthScrollArea()
    scroll.setWidgetResizable(True)
    scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
    scroll.setWidget(content)
    return scroll


class StateSelector(QWidget):
    """The damage state shown everywhere: previews, sector cards and the cell editor."""
    currentIndexChanged = Signal(int)

    def __init__(self, parent=None):
        super().__init__(parent)
        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        title = QLabel("Damage state")
        font = title.font()
        font.setBold(True)
        title.setFont(font)
        layout.addWidget(title)
        grid = QGridLayout()
        grid.setSpacing(3)
        layout.addLayout(grid)
        self.group = QButtonGroup(self)
        self.group.setExclusive(True)
        for index, name in enumerate(STATES):
            choice = QPushButton(name)
            choice.setCheckable(True)
            choice.setMinimumHeight(30)
            choice.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
            self.group.addButton(choice, index)
            grid.addWidget(choice, index // 2, index % 2)
        self.group.button(0).setChecked(True)
        self.setStyleSheet("QPushButton:checked { background: palette(highlight); "
                           "color: palette(highlighted-text); font-weight: bold; }")
        self.group.idToggled.connect(lambda index, checked: checked and self.currentIndexChanged.emit(index))

    def currentIndex(self):
        return self.group.checkedId()

    def setCurrentIndex(self, index):
        self.group.button(index).setChecked(True)

    def count(self):
        return len(STATES)


class NewSetDialog(QDialog):
    def __init__(self, source=None, parent=None):
        super().__init__(parent)
        self.setWindowTitle("Create Set")
        self.resize(650, 380)
        layout = QVBoxLayout(self)
        hint = QLabel("Choose the five resource folders. An empty sector list keeps their model and building definitions ready to use.")
        hint.setWordWrap(True)
        layout.addWidget(hint)
        form = QFormLayout()
        layout.addLayout(form)
        self.paths = {}
        for name in (*SET_FOLDERS, "Destination"):
            row = QHBoxLayout()
            edit = QLineEdit()
            if source and name != "Destination":
                found = bootstrap.find_ci(Path(source), name)
                if found:
                    edit.setText(str(found))
            edit.setPlaceholderText("New folder named Set<number>" if name == "Destination" else f"Select {name} folder")
            row.addWidget(edit, 1)
            browse = QPushButton("Browse")
            browse.clicked.connect(lambda checked=False, field=edit, dest=name == "Destination": self._browse(field, dest))
            row.addWidget(browse)
            form.addRow(name, row)
            self.paths[name] = edit
        self.keep = QCheckBox("Keep sector definitions from the selected Scripts folder")
        layout.addWidget(self.keep)
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Ok | QDialogButtonBox.StandardButton.Cancel)
        buttons.accepted.connect(self.accept)
        buttons.rejected.connect(self.reject)
        layout.addWidget(buttons)

    def _browse(self, field, destination):
        if destination:
            parent = QFileDialog.getExistingDirectory(self, "Choose parent folder for the new set")
            if parent:
                number, ok = QInputDialog.getInt(self, "Set number", "New set number:", 8, 1, 255)
                if ok:
                    field.setText(str(Path(parent) / f"Set{number}"))
        else:
            path = QFileDialog.getExistingDirectory(self, "Choose resource folder", field.text())
            if path:
                field.setText(path)


class ExportSetDialog(QDialog):
    """Export the complete set as a plain folder or as one ZIP archive."""

    def __init__(self, document, parent=None):
        super().__init__(parent)
        self.document = document
        self.setWindowTitle("Export Set")
        self.resize(560, 210)
        layout = QVBoxLayout(self)
        self.folder = QRadioButton("Folder (unpacked set, ready to copy into Data/Sets)")
        self.archive = QRadioButton("ZIP archive")
        self.folder.setChecked(True)
        layout.addWidget(self.folder)
        layout.addWidget(self.archive)
        form = QFormLayout()
        row = QHBoxLayout()
        self.path = QLineEdit()
        row.addWidget(self.path, 1)
        browse = QPushButton("Browse")
        browse.clicked.connect(self._browse)
        row.addWidget(browse)
        form.addRow("Destination", row)
        self.number = QSpinBox()
        self.number.setRange(1, 255)
        self.number.setValue(document.number)
        form.addRow("Set number", self.number)
        layout.addLayout(form)
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Ok | QDialogButtonBox.StandardButton.Cancel)
        buttons.accepted.connect(self.accept)
        buttons.rejected.connect(self.reject)
        layout.addWidget(buttons)
        for choice in (self.folder, self.archive):
            choice.toggled.connect(self._format_changed)
        self._format_changed()

    def _format_changed(self):
        self.number.setEnabled(self.folder.isChecked())
        self.path.setPlaceholderText("Parent folder: a new Set<number> folder is created inside"
                                     if self.folder.isChecked() else "ZIP file")
        self.path.clear()

    def _browse(self):
        if self.folder.isChecked():
            path = QFileDialog.getExistingDirectory(self, "Choose parent folder for the exported set")
        else:
            path, _ = QFileDialog.getSaveFileName(self, "Export complete set",
                                                  f"Set{self.document.number}.zip", "ZIP archive (*.zip)")
        if path:
            self.path.setText(path)

    def target(self):
        text = self.path.text().strip()
        if not text:
            return None
        return Path(text) / f"Set{self.number.value()}" if self.folder.isChecked() else Path(text)


class SectorEditorWindow(_SectorBuildingsMixin, _SectorPlaybackMixin, _SectorCellsMixin, _SectorFilesMixin, _SectorFormsMixin, QMainWindow):
    def __init__(self, startup_path=None, parent=None):
        super().__init__(parent)
        self._init_buildings_state()
        self.document = None
        self.assets = self.library = None
        self.current_sector = None
        self._sector_origins = {}
        self._sector_write_snapshots = {}
        self.selected_cells = {4}
        self._syncing = False
        self._copied_positions = ()
        self._copied_cells = None
        self._copied_sectors = None
        self._placement = None
        self._browse_preview = False
        self._selection_anchor = 4
        self._placement_hover = None
        self._model_titles = None
        self._editing_model_id = None
        self._model_snapshot = None
        self._model_hidden_numbers = (0, 1)
        self._sector_fields_number = None
        self._description_snapshot = None
        self.setWindowTitle("OpenNeoUA Studio - Sector Editor")
        self.resize(1450, 900)
        configure_operation_status_bar(self)
        from PySide6.QtCore import QElapsedTimer
        self._animation_clock = QElapsedTimer()
        self._animation_clock.start()
        self._animation_timer = QTimer(self)
        self._animation_timer.setInterval(33)
        self._animation_timer.timeout.connect(self._animation_tick)
        self._build_ui()
        self._build_actions()
        self.audio_control.audioChanged.connect(self.building_editor.sync_audio_control)
        self.building_editor.sync_audio_control(self.audio_control.effective_gain(), self.audio_control.is_muted())
        self.previews = CardPreviews(self.view, self)
        self.previews.ready.connect(self._card_ready)
        self.preview_timer = QTimer(self)
        self.preview_timer.setSingleShot(True)
        self.preview_timer.setInterval(60)
        self.preview_timer.timeout.connect(self._request_previews)
        for browser in (self.sectors, self.models, self.building_browser.list_widget):
            browser.previewsRequested.connect(self.preview_timer.start)
        self.tabs.currentChanged.connect(lambda: self.preview_timer.start())
        self.reload_game_resources(initial=True)
        if startup_path:
            self.open_set(startup_path)
        elif self.sets.count():
            from studio.ui.shell import selected_set
            index = self.sets.findData(selected_set())
            self.sets.blockSignals(True)
            self.sets.setCurrentIndex(max(0, index))
            self.sets.blockSignals(False)
            self.open_set(bootstrap.set_dir(self.sets.currentData()))
        self.play_button.setChecked(True)

    def _add_actions(self, menu, entries):
        for key, text, shortcut, callback in entries:
            action = QAction(text, self)
            if shortcut is not None:
                action.setShortcut(shortcut)
            action.triggered.connect(callback)
            menu.addAction(action)
            self.actions[key] = action

    def _build_actions(self):
        self.actions = {}
        file = self.menuBar().addMenu("File")
        self._add_actions(file, (
            ("new", "New Set", QKeySequence.StandardKey.New, self.new_set),
            ("open", "Import Set", QKeySequence.StandardKey.Open, self.choose_set),
            ("export", "Export Set", QKeySequence.StandardKey.SaveAs, self.export_set),
            ("save", "Overwrite Set", QKeySequence.StandardKey.Save, self.save),
        ))
        file.addSeparator()
        self._add_actions(file, (
            ("import_sector", "Import Sector", None, self.import_sector),
            ("export_sector", "Export Sector", None, self.export_sector),
            ("overwrite_sector", "Overwrite Sector", None, self.overwrite_sector),
        ))
        self.actions["save"].setEnabled(False)
        self.actions["overwrite_sector"].setEnabled(False)
        self.actions["overwrite_sector"].setToolTip(
            "Write the current sector back to the external sector (folder or .onua) it was imported from "
            "or last exported to")
        self.actions["import_sector"].setToolTip(
            "External sector (.sector folder or .onua archive), or native SET.SDF definitions (.sdf)")
        self.actions["export_sector"].setToolTip(
            "External sector (.sector in its own folder) or .onua archive (current sector), "
            "or native SET.SDF definitions (.sdf)")
        file.addSeparator()
        self._add_actions(file, (
            ("new_building", "New Building", None, self._new_building),
            ("overwrite_building", "Overwrite Building", None, self._save_current_building),
        ))
        self.actions["new_building"].setToolTip("Create a new building definition")
        self.actions["overwrite_building"].setEnabled(False)
        self.actions["overwrite_building"].setToolTip("Write the edited building back to its script file")
        file.addSeparator()
        self._add_actions(file, (
            ("image", "Export Current Sector Image", None, self.export_preview),
            ("sheet", "Export Sector Sheet", None, self.export_sheet),
            ("images", "Export All Sector Images (ZIP)", None, self.export_all_images),
        ))
        file.addSeparator()
        self._add_actions(file, (("textures", "Import Custom Textures", None, self.import_custom_textures),))
        install_standard_file_menu_tail(file, self)

        edit = self.menuBar().addMenu("Edit")
        self._add_actions(edit, (
            ("undo", "< Undo", QKeySequence.StandardKey.Undo, self.undo),
            ("redo", "Redo >", QKeySequence.StandardKey.Redo, self.redo),
            ("reset", "Reset Set", None, self.reset_set),
        ))
        edit.addSeparator()
        self._add_actions(edit, (
            ("copy", "Copy cell", QKeySequence.StandardKey.Copy, self.copy_cells),
            ("cut", "Cut cell", QKeySequence.StandardKey.Cut, self.cut_cells),
            ("paste", "Paste cell", QKeySequence.StandardKey.Paste, self.paste_cells),
            ("clear", "Clear cell", "Delete", self.clear_cells),
            ("rotate", "Rotate cell", "R", self.start_rotation),
            ("select_all", "Select all cells", QKeySequence.StandardKey.SelectAll, self._select_all),
        ))
        self.state_menu = edit.addMenu("Change cell state")
        for state, name in enumerate(STATES):
            self.state_menu.addAction(name, lambda state=state: self.change_cell_state(state))
        cancel = QAction("Cancel preview / placement", self)
        cancel.setShortcut("Escape")
        cancel.triggered.connect(self.cancel_interaction)
        self.addAction(cancel)
        self.actions["cancel_preview"] = cancel

        sector = self.menuBar().addMenu("Sector")
        self._add_actions(sector, (
            ("new_sector", "New sector", None, self.add_sector),
            ("copy_sector", "Copy sector", None, lambda: self.copy_sectors()),
            ("cut_sector", "Cut sector", None, lambda: self.copy_sectors(cut=True)),
            ("clear_sector", "Clear sector", None, self.clear_sectors),
            ("wipe_sector", "Wipe sector", None, self.wipe_sectors),
        ))

        view = self.menuBar().addMenu("View")
        view.addAction("Reset View", self.view.reset_camera)
        view.addAction("Top View", lambda: self.view.set_camera_angles(0, 90))
        action = view.addAction("Frame selected cells", self.view.frame_selection)
        action.setShortcut("F")
        action = view.addAction("Reload set assets", self.reload_assets)
        action.setShortcut("F5")
        self.grid_action = view.addAction("Show cell grid")
        self.grid_action.setCheckable(True)
        self.grid_action.setChecked(True)
        self.grid_action.toggled.connect(lambda checked: self.view.update())
        self.validation_action = view.addAction("Validation Report", self.show_validation)
        self.validation_status = QLabel()
        self.validation_status.linkActivated.connect(self.show_validation)
        self.statusBar().addPermanentWidget(self.validation_status)
        self.validation_status.hide()
        self.renderer_badge = add_renderer_badge(self, self.view)
        self.renderer_badge.add_viewport(self.cell_grid)

        toolbar = self.addToolBar("Set")
        toolbar.setMovable(False)
        for key in ("undo", "reset", "redo"):
            control = QToolButton()
            control.setDefaultAction(self.actions[key])
            control.setToolButtonStyle(Qt.ToolButtonStyle.ToolButtonTextOnly)
            toolbar.addWidget(control)
        self.actions["reset"].setToolTip("Reset the whole set (asks first)")
        toolbar.addSeparator()
        toolbar.addWidget(QLabel("View "))
        self.view_preset = QComboBox()
        self.view_preset.addItems(SECTOR_VIEWS)
        self.view_preset.activated.connect(self._change_view)
        toolbar.addWidget(self.view_preset)
        toolbar.addAction("Reset View", self.view.reset_camera)
        # Animation playback, same controls as the Model Editor: animated textures and
        # particle emitters of the model in the selected cell (or the whole one-cell sector).
        from studio.rendering.playback import DEFAULT_ANIMATION_SPEED
        self.play_button = PlaybackButton()
        self.play_button.setCheckable(True)
        self.play_button.setProperty("studioRole", "play")
        self.play_button.setToolTip("Animate the whole sector in the main preview. Changing damage state "
                                    "also plays the destruction effects of all cells.")
        self.play_button.toggled.connect(self._toggle_play)
        toolbar.addWidget(self.play_button)
        self.step_button = PlaybackStepButton()
        self.step_button.setToolTip("Next animation frame")
        self.step_button.setEnabled(False)
        self.step_button.clicked.connect(self._step_animation)
        toolbar.addWidget(self.step_button)
        self.audio_control = PlaybackAudioControl(self)
        toolbar.addWidget(self.audio_control)
        toolbar.addWidget(QLabel(" Speed "))
        self.speed_spin = PlaybackSpeedSpinBox()
        self.speed_spin.setRange(0.05, 8.0)
        self.speed_spin.setSingleStep(0.25)
        self.speed_spin.setValue(DEFAULT_ANIMATION_SPEED)
        self.speed_spin.valueChanged.connect(lambda v: self._animation_clock.restart())
        toolbar.addWidget(self.speed_spin)
        for menu in self.findChildren(QMenu):
            menu.installEventFilter(self)

    def _build_ui(self):
        splitter = QSplitter()
        self.setCentralWidget(splitter)
        left = QWidget()
        layout = QVBoxLayout(left)
        self.sets = QComboBox()
        self._set_combo = self.sets
        self.sets.setParent(left)
        self.sets.hide()
        self.sets.currentIndexChanged.connect(self._choose_installed)
        self.path_label = QLabel("Sectors")
        self.path_label.setWordWrap(True)
        self.path_label.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        layout.addWidget(self.path_label)
        self.state = StateSelector()
        self.state.currentIndexChanged.connect(self._state_view_changed)
        layout.addWidget(self.state)
        self.filter = QLineEdit()
        self.filter.setPlaceholderText("Search ID, hex or description…")
        self.filter.textChanged.connect(self._filter_sectors)
        layout.addWidget(self.filter)
        self.slot_filter = QComboBox()
        self.slot_filter.addItems(("All slots", "Defined sectors", "Free slots", "Using selected model"))
        self.slot_filter.currentIndexChanged.connect(self._filter_sectors)
        layout.addWidget(self.slot_filter)
        self.sectors = SectorList(large_text=False)
        use_standard_list_style(self.sectors)
        self.sectors.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection)
        self.sectors.currentItemChanged.connect(self._sector_selected)
        self.sectors.applyRequested.connect(self.confirm_placement)
        self.sectors.itemSelectionChanged.connect(self._update_sector_actions)
        self.sectors.itemDoubleClicked.connect(self._sector_activated)
        self.sectors.carryDropped.connect(self.paste_sectors)
        self.sectors.carryCancelled.connect(self.cancel_sector_copy)
        self.sectors.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.sectors.customContextMenuRequested.connect(self._sector_menu)
        add_list_sort(layout, self.sectors, label="Sector", stretch=1)
        layout.addWidget(self.sectors.zoom_controls())
        row = QHBoxLayout()
        button("New", self.add_sector, row)
        layout.addLayout(row)
        self.counts = QLabel()
        self.counts.setWordWrap(True)
        layout.addWidget(self.counts)
        self.left_stack = QStackedWidget()
        self.left_stack.addWidget(left)
        self.building_browser = BuildingBrowserWidget()
        self.building_browser.buildingSelected.connect(self._on_building_selected)
        self.building_browser.newRequested.connect(self._new_building)
        self.building_browser.duplicateRequested.connect(self._duplicate_building)
        self.building_browser.deleteRequested.connect(self._delete_current_building)
        self.building_browser.switchToSectorsRequested.connect(self._switch_to_sectors_browser)
        self.left_stack.addWidget(self.building_browser)
        splitter.addWidget(self.left_stack)

        center = QWidget()
        layout = QVBoxLayout(center)
        row = QHBoxLayout()
        self.preview_mode = QComboBox()
        self.preview_mode.addItems(("Sector preview", "Selected model preview"))
        self.preview_mode.currentIndexChanged.connect(lambda: self._preview(reset=True))
        row.addWidget(self.preview_mode, 1)
        button("Frame selection", self._reset_active_view, row)
        layout.addLayout(row)
        self.view = SectorViewport()
        self._connect_cell_view(self.view)
        self.view.flakPositionPicked.connect(self._on_flak_position_picked)
        self.view.flakPlaced.connect(self._on_flak_placed)
        self.view.pfxPositionPicked.connect(self._on_pfx_position_picked)
        self.view.pfxPlaced.connect(self._on_pfx_placed)
        self.view.pfxSelected.connect(self._on_pfx_selected_in_view)
        self.view.flakSelected.connect(self._on_flak_picked_in_viewport)
        self.view.flaksSelected.connect(self._on_flaks_picked_in_viewport)
        self.view.flakNudged.connect(self._on_flak_nudged_in_viewport)
        self.view.flakDirectionChanged.connect(self._on_flak_direction_changed)
        self.view.flakContextRequested.connect(self._on_flak_context_menu)
        self.view.cameraChanged.connect(self._sync_flak_gizmo_camera)
        self.view.backendChanged.connect(lambda name: (self.statusBar().showMessage(name, 5000), self._update_preview_status()))
        layout.addWidget(self.view, 1)
        self.play_view = None          # Entity Designer viewport (FX pass), created on the first Play
        self._play_state = 0           # damage state shown by Play (transitions start from it)
        self._transition = None        # running explosion preview: [simulation, time ms, owners, vp source]
        self._center_layout = layout
        self.free_hint = QLabel("Free sector slot\n\nDouble-click it in the list, or press New, to create a sector here.")
        self.free_hint.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.free_hint.setWordWrap(True)
        font = self.free_hint.font()
        font.setPointSizeF(font.pointSizeF() + 2)
        self.free_hint.setFont(font)
        self.free_hint.hide()
        layout.addWidget(self.free_hint, 1)
        self.preview_status = QLabel("Right drag: orbit · Middle drag: pan · Wheel: zoom · Ctrl+click: select several cells")
        self.preview_status.setWordWrap(True)
        layout.addWidget(self.preview_status)
        splitter.addWidget(center)

        right = QWidget()
        right_layout = QVBoxLayout(right)
        self.tabs = QTabWidget()
        right_layout.addWidget(self.tabs)
        cells = QWidget()
        layout = QVBoxLayout(cells)
        form = QFormLayout()
        self.sector_title = QLabel("No sector selected")
        layout.addWidget(self.sector_title)
        self.layout_mode = QComboBox()
        self.layout_mode.addItems(("3 × 3 cells", "One large cell"))
        self.layout_mode.activated.connect(self._layout_changed)
        form.addRow("Layout", self.layout_mode)
        self.ground = QSpinBox()
        self.ground.setRange(AUTO, 5)
        self.ground.setSpecialValueText("Automatic")
        self.ground.setToolTip("Terrain family (0–5) used to generate border transition strips to neighboring sectors. Automatic copies it from the most similar sector.")
        self.ground.valueChanged.connect(self._sector_fields_changed)
        self.ground_auto_button = QPushButton("Auto")
        self.ground_auto_button.setToolTip("Pick the connection family automatically from similar sectors.")
        self.ground_auto_button.clicked.connect(lambda: self.ground.setValue(AUTO))
        ground_row = QHBoxLayout()
        ground_row.setContentsMargins(0, 0, 0, 0)
        ground_row.setSpacing(6)
        ground_row.addWidget(self.ground, 1)
        ground_row.addWidget(self.ground_auto_button)
        form.addRow("Connection family", ground_row)
        self.ground_preview = GroundPreview()
        form.addRow(self.ground_preview)
        self.symbol = QSpinBox()
        self.symbol.setRange(AUTO, 255)
        self.symbol.setSpecialValueText("Automatic")
        self.symbol.setToolTip("Glyph of this sector on the strategic map. Automatic copies it from the most similar sector.")
        self.symbol.valueChanged.connect(self._sector_fields_changed)
        form.addRow("Minimap symbol", self.symbol)
        self.symbol_preview = SymbolPreview()
        form.addRow(self.symbol_preview)
        self.description = QLineEdit()
        self.description.editingFinished.connect(self._sector_fields_changed)
        self.description.textChanged.connect(self._model_form_changed)
        form.addRow("Description", self.description)
        layout.addLayout(form)
        self.cell_grid = SectorViewport(top_down=True)
        self.cell_grid.setMinimumSize(0, 230)
        self.cell_grid.setMaximumHeight(280)
        self.cell_grid.setToolTip("Click: select · Ctrl+click: add/remove · Drag: move · Double-click: place the previewed model · Right click: tools")
        self._connect_cell_view(self.cell_grid)
        layout.addWidget(self.cell_grid)
        self.selection_info = QLabel()
        self.selection_info.setWordWrap(True)
        layout.addWidget(self.selection_info)
        content = QLabel("Cell content")
        font = content.font()
        font.setBold(True)
        content.setFont(font)
        content.setToolTip("The model shown in each damage state. Choosing the Intact model fills the other states automatically.")
        layout.addWidget(content)
        form = QFormLayout()
        self.state_models = []
        for state, title in enumerate(STATES):
            combo = QComboBox()
            combo.currentIndexChanged.connect(lambda _index, state=state: self._state_model_changed(state))
            self.state_models.append(combo)
            form.addRow(title, combo)
        self.destructible = QCheckBox("Destructible")
        self.destructible.toggled.connect(lambda: self._state_model_changed(None))
        form.addRow(self.destructible)
        layout.addLayout(form)
        layout.addStretch()
        self.cells_page = scroll_page(cells)
        self.tabs.addTab(self.cells_page, "Cells")

        self.models_page = QWidget()
        layout = QVBoxLayout(self.models_page)
        self.model_target = QLabel()
        self.model_target.setWordWrap(True)
        layout.addWidget(self.model_target)
        self.models_scope_label = QLabel()
        self.models_scope_label.setWordWrap(True)
        self.models_scope_label.hide()
        layout.addWidget(self.models_scope_label)
        self.model_search = QLineEdit()
        self.model_search.setPlaceholderText("Search set models…")
        self.model_search.textChanged.connect(self._filter_models)
        self.model_search.returnPressed.connect(self.confirm_placement)
        layout.addWidget(self.model_search)
        self.models = ModelList(large_text=False)
        # The narrower right panel shows two model tiles per row by default.
        self.models.tile_level = 1
        self.models.setMinimumHeight(120)
        use_standard_list_style(self.models)
        self.models.currentItemChanged.connect(self._model_selected)
        self.models.applyRequested.connect(self.confirm_placement)
        self.models.itemClicked.connect(self._model_selected)
        self.models.itemDoubleClicked.connect(lambda item: self.apply_model())
        self.models.dragFinished.connect(self.cancel_preview)
        self.view.model_source = self.cell_grid.model_source = self.models
        self.models.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.models.customContextMenuRequested.connect(self._model_menu)
        add_list_sort(layout, self.models, label="Model", stretch=1)
        layout.addWidget(self.models.zoom_controls())
        self.apply_model_button = button("Apply model to selected cells", self.apply_model, layout)
        self.tabs.addTab(self.models_page, "Models")
        self.tabs.currentChanged.connect(self._browse_tab_changed)

        definitions = QWidget()
        layout = QVBoxLayout(definitions)
        intro = QLabel("A model is one 3D BASE object with its collision. Cells use models for their "
                       "four damage states, so a change here updates every cell that uses this model.")
        intro.setWordWrap(True)
        layout.addWidget(intro)
        self.model_combo = QComboBox()
        self.model_combo.currentIndexChanged.connect(self._load_model_fields)
        layout.addWidget(self.model_combo)
        self.model_usage = QLabel()
        self.model_usage.setWordWrap(True)
        layout.addWidget(self.model_usage)
        form = QFormLayout()
        self.base = QComboBox()
        self.base.setEditable(True)
        form.addRow("BASE model", self.base)
        self.sklt = QComboBox()
        self.sklt.setEditable(True)
        form.addRow("Collision skeleton", self.sklt)
        self.collision_mode = QComboBox()
        self.collision_mode.addItems(COLLISION_MODES)
        self.collision_mode.setToolTip("Own: use the skeleton above · Standard: the engine's ready-made shape for a small or large cell")
        form.addRow("Collision", self.collision_mode)
        self.shield = QSpinBox()
        self.shield.setRange(0, 100)
        self.shield.setSuffix(" %")
        self.shield.setToolTip("Damage reduction of the building in this model.")
        form.addRow("Shield", self.shield)
        self.model_comment = QLineEdit()
        form.addRow("Description", self.model_comment)
        layout.addLayout(form)
        self.update_model_button = button("Apply changes", self.update_model, layout)
        row = QHBoxLayout()
        button("New model", self.add_model, row)
        button("Duplicate model", lambda: self.add_model(duplicate=True), row)
        layout.addLayout(row)
        layout.addStretch()
        self.definitions_page = scroll_page(definitions)
        self.tabs.addTab(self.definitions_page, "Definitions")

        effects_tab = QWidget()
        effects_layout = QVBoxLayout(effects_tab)
        self.effects_model_label = QLabel("No model selected")
        self.effects_model_label.setWordWrap(True)
        effects_layout.addWidget(self.effects_model_label)
        self.effects = DestructionEffectsEditor()
        self.effects.previewRequested.connect(self._preview_selected_effect)
        effects_layout.addWidget(self.effects, 1)
        self.effects_apply_button = button("Apply changes", self.update_model, effects_layout)
        self.effects_page = scroll_page(effects_tab)
        self.tabs.addTab(self.effects_page, "Destruction effects")

        for control, signal in ((self.base, "currentTextChanged"), (self.sklt, "currentTextChanged"),
                                (self.model_comment, "textChanged"), (self.effects, "textChanged"),
                                (self.collision_mode, "currentIndexChanged"), (self.shield, "valueChanged")):
            getattr(control, signal).connect(self._model_form_changed)

        icons = QWidget()
        layout = QVBoxLayout(icons)
        self.map_icon_preview = MapIconPreview()
        layout.addWidget(self.map_icon_preview)
        row = QHBoxLayout()
        generate = button("Generate icons", self.generate_map_icons, row)
        generate.setToolTip("Draw the map icons of this sector's own models (every zoom and damage state) "
                            "and of the sector. Set models keep their vanilla symbol.")
        load = button("Load cell icon", self.load_cell_icons, row)
        load.setToolTip("PNG or SVG for the models of the selected cells in this damage state: "
                        "1 file for every zoom, or 3 files for zoom 3, 4 and 5")
        layout.addLayout(row)
        row = QHBoxLayout()
        load = button("Load sector icon", self.load_sector_icon, row)
        load.setToolTip("PNG or SVG of the whole sector: 1 file for both, or 2 files for zoom 1 and 2")
        clear = button("Clear icons", self.clear_map_icons, row)
        clear.setToolTip("Remove the icons of the selected cells' models and of the sector")
        layout.addLayout(row)
        self.auto_icons = QCheckBox("Generate missing icons on export")
        self.auto_icons.setChecked(True)
        self.auto_icons.setToolTip("File > Export Sector draws the icons that this sector's own models still lack")
        layout.addWidget(self.auto_icons)
        layout.addStretch()
        self.icons_page = scroll_page(icons)
        self.tabs.addTab(self.icons_page, "Map icons")

        self.building_editor = BuildingEditorWidget()
        self.building_editor.set_view_presets(self._view_preset_choices)
        self.building_editor.set_flak_limits_provider(self._flak_limits_for_gun)
        self.building_editor.recordChanged.connect(self._on_building_edited)
        self.building_editor.revertRequested.connect(self._revert_building)
        self.building_editor.flakSelectionChanged.connect(self._on_flak_selection_changed)
        self.building_editor.flakPlacementToggled.connect(self._on_flak_placement_toggled)
        self.building_editor.pfxPlacementToggled.connect(self._on_pfx_placement_toggled)
        self.building_editor.pfxSelectionChanged.connect(lambda _s: self._show_building_preview())
        self.building_editor.attackArcToggled.connect(lambda _c: self._on_building_edited())
        self.buildings_page = scroll_page(self.building_editor)
        self.tabs.addTab(self.buildings_page, "Buildings")

        self.tabs.currentChanged.connect(lambda _index: (self._follow_selected_model(), self._sync_buildings_tab_state()))
        self.issues = QPlainTextEdit(self)
        self.issues.setReadOnly(True)
        self.issues.hide()
        PaletteTabStrip.install(self.tabs)
        splitter.addWidget(right)
        self.left_stack.setMinimumWidth(205)
        right.setMinimumWidth(330)
        for combo in right.findChildren(QComboBox):
            combo.setSizeAdjustPolicy(QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
            combo.setMinimumContentsLength(8)
            combo.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        splitter.setSizes([280, 760, 385])

    def reload_game_resources(self, initial=False):
        self.sets.blockSignals(True)
        self.sets.clear()
        install = bootstrap.installation()
        numbers = install.available_sets() if install else []
        if not numbers:
            try:
                root = bootstrap.find_ci(bootstrap.game_data_dir(), "Sets") or bootstrap.game_data_dir() / "Sets"
                numbers = sorted(int(p.name[3:]) for p in root.iterdir()
                                 if p.is_dir() and p.name.lower().startswith("set") and p.name[3:].isdigit())
            except (OSError, RuntimeError):
                numbers = []
        for number in numbers:
            self.sets.addItem(f"Set {number}", number)
        self.sets.blockSignals(False)
        if self.document is not None:
            self._sync_set_combo()
        if not initial and self.document is not None:
            self.reload_assets()

    def reload_assets(self):
        if self.document is None or not self._resolve_model_form():
            return
        self._commit_sector_fields()
        try:
            with loading_resources(self, "Reloading set assets…"):
                # Files added since the last scan (custom textures, BASE) must be seen.
                DirectoryIndex.clear_cache()
                assets = SetAssets(self.document.number, set_dir=self.document.folder).load()
                assets.sdf = self.document.sdf
                library = SectorMeshLibrary(assets, set_only=True)
            self.assets, self.library = assets, library
            self.document.assets = assets
            self.document._asset_check = None
            self.document.embedded_names = [obj.base_object.name for obj in assets.family.root_object.kids[1].kids]
            self.previews.reset(library)
            self._model_snapshot = None
            self._load_asset_names()
            self._refresh()
            self._refresh_buildings_for_active_set()
            self.statusBar().showMessage("Set assets reloaded. Current edits have been preserved.", 5000)
        except (OSError, ValueError, RuntimeError) as exc:
            QMessageBox.warning(self, "Cannot reload set assets", str(exc))

    # --- animation playback -------------------------------------------------------------------

    # --- strategic-map icons (external sectors only) -----------------------------------------

    def _preview(self, *args, reset=False):
        if self.library is None:
            return
        self.preview_timer.start()
        mid = self.model_combo.currentData() if self.preview_mode.currentIndex() == 1 else None
        if self.current_sector not in self.document.sdf.sectors and mid is None:
            self.view.hide()
            self.cell_grid.hide()
            self.free_hint.show()
            self.preview_status.clear()
            return
        self.free_hint.hide()
        # A state/selection refresh must not reopen a second viewport during Play.
        self.view.setVisible(True)
        defined = self.current_sector in self.document.sdf.sectors
        self.cell_grid.setVisible(defined)
        try:
            if defined:
                self.cell_grid.show_sector(self.library, self.current_sector, state=self.state.currentIndex())
            self.view.show_sector(self.library, self.current_sector or 0,
                                  state=self.state.currentIndex(), model=mid, reset=reset)
            mesh = self.view.lib.mesh(self.current_sector or 0)
            self._update_preview_status(mesh)
            if self._placement is not None:
                target = self._placement.get("target")
                self._placement_hover = None
                self.preview_cell_placement(target)
            else:
                self._update_ghost()
            if self._is_buildings_tab_active():
                self._show_building_preview()
            self._reload_play()
        except (ValueError, OSError, RuntimeError, IndexError) as exc:
            self.preview_status.setText(f"Preview unavailable: {exc}")

    def _update_preview_status(self, mesh=None):
        if self.library is None or self.view.lib is None:
            return
        try:
            mesh = mesh or self.view.lib.mesh(self.current_sector or 0)
        except (ValueError, OSError, RuntimeError, IndexError):
            return
        messages = mesh.missing + (mesh.resolved.warnings if mesh.resolved else [])
        controls = ("Drag arrow: move on one axis | Drag marker: move (Shift: height) | Arrows, PgUp/PgDn: nudge | Delete: remove"
                    if self._is_buildings_tab_active() else
                    "WASD: browse | Enter: apply | Drag selected: move | Drag background: select | Right click: tools")
        self.preview_status.setText("Missing: " + ", ".join(messages) if messages else
                                    f"{len(mesh.faces)} faces | {self.view.renderer_name} | {controls}")

    def _run_edit(self, callback, *, reset=False):
        if self.document is None:
            return
        self._commit_sector_fields()
        self.cancel_preview()
        try:
            result = callback()
            self._refresh(reset=reset)
            return result
        except (ValueError, OSError, IndexError) as exc:
            self._refresh()
            QMessageBox.warning(self, "Cannot edit set", str(exc))

    def add_sector(self):
        def add():
            number = self.current_sector if self.current_sector not in self.document.sdf.sectors else None
            self.current_sector = self.document.add_sector(number=number)
        self._run_edit(add, reset=True)

    def apply_model(self):
        if not self.selected_cells:
            return
        if self.document and self.current_sector in self.document.sdf.sectors:
            self._place_model(self.model_combo.currentData())

    def update_model(self):
        if self.document is not None and self._commit_model_form():
            self._refresh()

    def add_model(self, checked=False, *, duplicate=False):
        if self.document is None or not self._commit_model_form():
            return
        result = self._run_edit(lambda: self.document.add_model(self.base.currentText().strip(), self.sklt.currentText().strip(),
                                source=self.model_combo.currentData() if duplicate else None))
        if result is not None:
            self.model_combo.setCurrentIndex(self.model_combo.findData(result))

    def copy_cells(self, checked=False, *, preview=True):
        if self._is_buildings_tab_active():
            return None  # cell clipboard never edits the sector behind a building
        if self.selected_cells and self.document and self.current_sector in self.document.sdf.sectors:
            self._commit_sector_fields()
            try:
                self._copied_cells = self.document.copy_cells(self.current_sector, self.selected_cells)
                self._copied_positions = tuple(sorted(self.selected_cells))
                self._update_cell_actions()
                if preview:
                    self._arm_clipboard()
                return True
            except (ValueError, IndexError) as exc:
                QMessageBox.warning(self, "Cannot copy cells", str(exc))

    def paste_cells(self):
        if self._is_buildings_tab_active():
            return
        if self._placement is not None and self._placement["kind"] == "paste":
            self.confirm_placement()
        else:
            self._arm_clipboard()

    def show_validation(self, *args):
        dialog = QDialog(self)
        dialog.setWindowTitle("Set Validation")
        dialog.resize(620, 360)
        layout = QVBoxLayout(dialog)
        report = QPlainTextEdit()
        report.setReadOnly(True)
        report.setPlainText(self.issues.toPlainText())
        layout.addWidget(report)
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Close)
        buttons.rejected.connect(dialog.reject)
        layout.addWidget(buttons)
        dialog.exec()

    def undo(self):
        if not self._resolve_model_form():
            return
        self._flush_building_undo()
        self._run_edit(self.document.undo if self.document else lambda: None)

    def redo(self):
        if not self._resolve_model_form():
            return
        self._flush_building_undo()
        self._run_edit(self.document.redo if self.document else lambda: None)

    def reset_set(self):
        """Empty the set or go back to the last saved state; both stay undoable."""
        if self.document is None or not self._resolve_model_form():
            return
        box = QMessageBox(QMessageBox.Icon.Warning, "Reset Set",
                          "Warning: this changes the whole set.\n\n"
                          "Remove all sectors: every sector slot becomes free (models and buildings stay).\n"
                          "Restore last saved: discard every change since the set was opened or overwritten.\n\n"
                          "Undo can still bring the set back.", parent=self)
        empty = box.addButton("Remove all sectors", QMessageBox.ButtonRole.DestructiveRole)
        saved = box.addButton("Restore last saved", QMessageBox.ButtonRole.AcceptRole)
        box.addButton(QMessageBox.StandardButton.Cancel)
        box.exec()
        if box.clickedButton() not in (empty, saved):
            return
        self._model_snapshot = None
        self._run_edit(lambda: self.document.reset_sectors(saved=box.clickedButton() is saved), reset=True)

    def _update_issues(self):
        problems = table_issues(self.document.sdf)
        problems.extend(self.document.resource_issues())
        warnings = list(self.document.sdf.warnings)
        if len(self.document.sdf.models) > 256 or len(self.document.sdf.buildings) > 256:
            warnings.append("Extended model/building tables require the updated OpenNeoUA engine (4096 slots). Sector IDs and map/save formats remain unchanged.")
        for number, sector in self.document.sdf.sectors.items():
            if number >= 248:
                continue
            warnings.extend(f"Sector {number}: {message}" for message in self.library.resolver.resolve_typ(number).warnings)
        count = len(problems) + len(warnings)
        self.validation_status.setText(f'<a href="report">Set issues: {count}</a>')
        self.validation_status.setVisible(bool(count))
        self.validation_action.setText(f"Validation Report ({count})" if count else "Validation Report")
        self.issues.setPlainText("\n".join([*(f"ERROR: {p}" for p in problems), *warnings]) or
                                "Native table references and model resources are valid.\n\nSector IDs: 0–255. Slots 248–255 are used for map borders.\n\nOverwrite Set writes SET.SDF and the native LEGO visual overrides when needed. Export Set includes the complete set resources.\n\nRotate moves the selected cells; each model keeps its own orientation.")

    def save(self):
        if self.document is None or not self._commit_forms():
            return False
        try:
            self.document.save()
            self._refresh()
            self.statusBar().showMessage("SET.SDF overwritten and reloaded successfully.", 5000)
            return True
        except (OSError, ValueError) as exc:
            QMessageBox.warning(self, "Cannot overwrite set", str(exc))
            return False

    def export_set(self):
        if self.document is None or not self._commit_forms():
            return
        dialog = ExportSetDialog(self.document, self)
        if dialog.exec() != QDialog.DialogCode.Accepted or dialog.target() is None:
            return
        target = dialog.target()
        try:
            if dialog.archive.isChecked():
                with loading_resources(self, "Packaging and verifying complete set…"):
                    count = self.document.export_zip(target)
                self.statusBar().showMessage(f"Exported {count} files to {target}", 8000)
            else:
                with loading_resources(self, "Copying complete set…"):
                    copied = self.document.copy_to(target)
                self.open_set(copied.folder, check_unsaved=False)
                self.statusBar().showMessage(f"Complete set exported to {copied.folder}", 8000)
        except (OSError, ValueError) as exc:
            QMessageBox.warning(self, "Cannot export set", str(exc))

    def new_set(self):
        if not self._guard_unsaved():
            return
        dialog = NewSetDialog(self.document.folder if self.document else None, self)
        if dialog.exec() != QDialog.DialogCode.Accepted:
            return
        try:
            with loading_resources(self, "Creating independent set resources…"):
                document = SetDocument.create(dialog.paths["Destination"].text(),
                    {name: dialog.paths[name].text() for name in SET_FOLDERS}, keep_sectors=dialog.keep.isChecked())
            self.open_set(document.folder, check_unsaved=False)
        except (OSError, ValueError) as exc:
            QMessageBox.warning(self, "Cannot create set", str(exc))

    def closeEvent(self, event):
        if not self._guard_unsaved():
            event.ignore()
            return
        self.view.stop_rendering()
        self.cell_grid.stop_rendering()
        self.previews.stop()
        super().closeEvent(event)
