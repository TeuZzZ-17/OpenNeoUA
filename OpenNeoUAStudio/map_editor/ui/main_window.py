"""The Map Editor main window (``MainWindow``): palette tabs, tools, level editing and file handling.

Panels live in ``squad_panel``, ``host_panel``, ``tech_panel``, ``special_panel`` and ``dialogs``;
drawing lives in ``map_editor.render`` and the overlay modules.
"""

from __future__ import annotations

import time
import math
from collections import deque

from PySide6.QtCore import QEvent, QObject, QRunnable, QSignalBlocker, QSize, Qt, QThreadPool, QTimer, Signal
from PySide6.QtGui import (QAction, QActionGroup, QColor, QIcon, QKeySequence,
                           QPainter, QPen, QPixmap)
from PySide6.QtWidgets import (
    QAbstractItemView,
    QComboBox,
    QDialog,
    QDockWidget,
    QFormLayout,
    QFrame,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QListView,
    QListWidget,
    QListWidgetItem,
    QMainWindow,
    QMessageBox,
    QPushButton,
    QSlider,
    QVBoxLayout,
    QWidget,
    QToolButton,
    QSpinBox,
    QCheckBox,
    QPlainTextEdit,
    QScrollArea,
    QSizePolicy,
)

from studio.ui.playback_controls import PlaybackAudioControl
from ..core.asset_bridge import SetAssets
from ..core.building_defs import load_building_files
from ..core.game_installation import GameInstallation
from ..core.factions import load_owner_colors
from ..core.history import History
from ..core.ldf_model import FACTIONS, HGT_MIN, LdfDocument
from ..render.map_viewport import create_viewport
from ..render.sector_mesh import SectorMeshLibrary
from ..render.sector_sprite import Sprite, rasterize_sprite, sprite_input
from ..tools.brush import BrushMode, BrushShape, TerrainBrush
from .music_preview import MusicPreview
from .building_overlay import BuildingOverlay, CapabilityPreview
from .settings_lock import SettingsLockButton
from .location_panel import LocationPanel, LocationTools
from .thumbnail_delegate import ThumbnailDelegate, PaletteCardDelegate
from .squad_panel import SquadPanel
from .host_panel import HostPanel
from .tech_panel import TechPanel
from .special_panel import SpecialPanel
from .special_overlay import SpecialOverlay
from .field_overlay import FieldOverlay
from .preview_cards import PREVIEW_PIXELS, RESOURCE_ROLE, COLOR_ROLE
from ..core.ability_defs import ability_icon_path
from studio.rendering.status_icons import status_icon_pixmap
from .squad_overlay import SquadOverlay
from .colored_tabs import PaletteTabs, TAB_COLORS
from .map_drag import MapDragSource
from .. import bootstrap
from studio.rendering.asset_viewport import VIEW_PRESET_ANGLES
from ..render.camera import ISO_PITCH, ISO_YAW
from studio.ui.sorting import SortableListItem, SortableListWidget, add_list_sort
from studio.ui.shell import ActiveSetBadge
from map_editor.ui.main_window_hosts import _HostsSpecialsMixin
from map_editor.ui.main_window_squads import _SquadsMixin
from map_editor.ui.main_window_selection import _SelectionMixin
from map_editor.ui.main_window_input import _MapInputMixin
from map_editor.ui.main_window_document import _DocumentMixin

TOOLS = (("select", "Select"), ("sector", "Sector"), ("building", "Building"),
         ("owner", "Faction"), ("terrain", "Terrain"), ("squad", "Squad"))
SECTOR_PREVIEW_SCALES = (0.7, 1.4, 1.8)
SECTOR_PREVIEW_COLUMNS = (3, 2, 1)
BUILDING_PREVIEW_PIXELS = (96, 144, 192)
PALETTE_BATCH_SECONDS = .016
PALETTE_FRAME_MS = 16


_BUILDING_GROUP_ROLE = Qt.ItemDataRole.UserRole + 1


def _is_special_palette_building(definition):
    if definition.has_power or definition.is_radar:
        return False
    if not definition.guns:
        return True
    kinds = definition.gun_kinds
    return len(kinds) == len(definition.guns) and all(kind == 'dummy' for kind in kinds)


class _BuildingListItem(SortableListItem):
    def __lt__(self, other):
        left, right = self.data(_BUILDING_GROUP_ROLE), other.data(_BUILDING_GROUP_ROLE)
        if left != right:
            descending = self.listWidget().group_sort_order == Qt.SortOrder.DescendingOrder
            return left > right if descending else left < right
        return super().__lt__(other)


class _BuildingList(SortableListWidget):
    group_sort_order = Qt.SortOrder.AscendingOrder

    def sortItems(self, order=Qt.SortOrder.AscendingOrder):
        self.group_sort_order = order
        super().sortItems(order)


class _IconSignals(QObject):
    finished = Signal(object)


class _IconJob(QRunnable):
    def __init__(self, data, tables, set_number, typ, scale, epoch):
        super().__init__()
        self.signals = _IconSignals()
        self.data, self.tables = data, tables
        self.set_number, self.typ, self.scale, self.epoch = set_number, typ, scale, epoch

    def run(self):
        try:
            sprite = rasterize_sprite(self.data, self.tables, .13 * self.scale)
        except Exception:
            sprite = None
        self.signals.finished.emit((self.set_number, self.typ, self.scale, self.epoch, sprite))


class MainWindow(_DocumentMixin, _MapInputMixin, _SelectionMixin, _SquadsMixin, _HostsSpecialsMixin, QMainWindow):
    @property
    def dirty(self) -> bool:
        return getattr(self, "_dirty", False)

    @dirty.setter
    def dirty(self, value) -> None:
        # Every edit path sets this flag, so Overwrite follows it here.
        self._dirty = bool(value)
        self._sync_save_action()

    def __init__(self, doc: LdfDocument | None = None, path: str | None = None):
        super().__init__()
        from studio.ui.style import apply_studio_style
        apply_studio_style()
        self.setWindowTitle("OpenNeoUA Studio - Map Editor")
        self.resize(1500, 900)
        self.doc: LdfDocument | None = None
        self.path: str | None = None
        self.dirty = False
        self.history = History()
        self._briefing_pool = QThreadPool(self)
        self._briefing_pool.setMaxThreadCount(1)
        self.libs: dict[int, SectorMeshLibrary] = {}
        self.brush = TerrainBrush()
        self.tool = "sector"
        self.sel_typ = None
        self.sel_building = None
        self.sel_owner = 0
        self.buildings: dict = {}
        self._sec_index: dict = {}
        self._bicon_level = 2
        self._stroke_active = False
        self._stroke_changed = False
        self._stroke_button = Qt.MouseButton.LeftButton
        self._stroke_mode = BrushMode.RAISE
        self._last_cell: tuple[int, int] | None = None
        self._terrain_tick = 0.0
        self._icon_queue: list[tuple[int, QListWidgetItem]] = []
        self._palette_set = None
        self._icon_cache = {}
        self._icon_items = {}
        self._icon_job = None
        self._icon_level = 1
        self._icon_scale = SECTOR_PREVIEW_SCALES[self._icon_level]
        self._icon_angle = (ISO_YAW, ISO_PITCH)
        self._preview_sizes = {}
        self._preview_last = {0: None, 1: None}
        self._palette_frame_started = 0.0
        self._palette_frame_times = deque(maxlen=60)
        self._bicon_queue: list = []
        self._bicon_items = {}
        self._bicon_rows = {}
        self._bicon_cache = {}
        self._asset_epoch = 0
        self._sky_state = None
        self.level_panel = None
        self._draft_squads = []
        self._draft_host = None
        self._special_placement = None
        self._special_draft = None
        self._special_target_slot = 0
        self._special_vacated = None
        self._host_pov_index = None
        self._special_drag = None
        self._key_preview_cell = None
        self._building_drag = None
        self._resource_icons = {}
        self._clipboard = None
        self._draft_grid = None
        self._draft_grid_cell = None
        # Sector/building placement preview: ``_stamp`` is the tool whose second click is awaited
        # (None = no preview step); ``_ghost`` is (tool, value, cell) of the grey copy being shown.
        self._stamp = None
        self._ghost = None
        self._draft_origin = []
        self._draft_previous_selection = set()
        self._live_pending = False
        self._drag_original = {}
        self._drag_cell = None
        self._drag_changed = False
        self._drag_drop_valid = True
        self._drag_kind = 'squad'
        self._sampling_height = False
        self._script_pending = False
        self._icon_pool = QThreadPool(self)
        self._icon_pool.setMaxThreadCount(1)

        self.view = create_viewport()
        self.music_preview = MusicPreview(self)
        self.view.owner_colors = load_owner_colors()
        self.setCentralWidget(self.view)
        self.building_overlay = BuildingOverlay(self.view, self._overlay_state)
        self.squad_overlay = SquadOverlay(self.view)
        self.special_overlay = SpecialOverlay(self)
        self.field_overlay = FieldOverlay(self)
        self.view.squadPressed.connect(self._select_squad)
        self.view.hostPressed.connect(self._select_host)
        self.view.actorDragStarted.connect(self._begin_actor_drag)
        self.view.actorDragged.connect(self._move_actor_drag)
        self.view.actorDragFinished.connect(self._finish_actor_drag)
        self.view.cellSelected.connect(self._select_cell)
        self.view.cellSwept.connect(self._sweep_cell)
        self.view.cellsMarqueed.connect(self._marquee_cells)
        self.view.selectionCleared.connect(self._clear_selection)
        self.view.contextRequested.connect(self._map_context_menu)
        self.view.placementConfirmed.connect(self._confirm_placement)
        self.view.operationCancelled.connect(self._cancel_operation)
        self.view.stampRequested.connect(self._begin_stamp)
        self.view.mapDragMoved.connect(self._map_drag_moved)
        self.view.mapDragLeft.connect(self._map_drag_left)
        self.view.mapDropped.connect(self._map_dropped)
        self.view.stamp_gate = self._stamp_armed
        self.view.drop_gate = self._drop_allowed
        self.view.terrain_brush = self.brush
        self.view.cellPressed.connect(self._pressed)
        self.view.cellDragged.connect(self._dragged)
        self.view.cellReleased.connect(self._released)
        self.view.cellDoubleClicked.connect(self._double_clicked)
        self.view.cellHovered.connect(self._hovered)
        self.view.statusMessage.connect(lambda m: self.statusBar().showMessage(m, 4000))
        self._repeat = QTimer(self, interval=60)
        self._repeat.timeout.connect(self._repeat_terrain)
        self._icons = QTimer(self, singleShot=True, interval=PALETTE_FRAME_MS)
        self._icons.setTimerType(Qt.TimerType.PreciseTimer)
        self._icons.timeout.connect(self._make_icon)
        self.view.cameraChanged.connect(self._refresh_preview_angle)
        self._script_timer = QTimer(self, singleShot=True, interval=600)
        self._script_timer.timeout.connect(self._finish_script)
        self._live_timer = QTimer(self, singleShot=True, interval=500)
        self._live_timer.timeout.connect(self._finish_live)

        self._build_actions()
        self._build_palette()
        self._build_drag_sources()
        self.view.cameraChanged.connect(self._sync_pov_buttons)
        self.squad_panel.selected.connect(self._sync_pov_buttons)
        self.host_panel.selected.connect(self._sync_pov_buttons)
        self._sync_pov_buttons()
        self.info = QLabel("")
        self.statusBar().addPermanentWidget(self.info)
        from studio.rendering.gpu import add_renderer_badge
        self.renderer_badge = add_renderer_badge(self, self.view)
        self.statusBar().showMessage("Left drag: paint / move squad · Click: grey preview, click again to place · Drag an entry from the list onto the map · Shift: select sectors · Ctrl+click: multi-select · right: menu / drag rotate · middle: pan", 8000)
        self._new_doc(doc if doc is not None else LdfDocument(mw=15, mh=15), path)

    def _overlay_state(self):
        return {
            "doc": self.view.doc or self.doc,
            "lib": self._lib(),
            "buildings": self.buildings,
        }

    def _build_actions(self):
        bar = self.menuBar()
        file_menu = bar.addMenu("&File")
        edit_menu = bar.addMenu("&Edit")
        map_menu = bar.addMenu("&Map")
        view_menu = bar.addMenu("&View")

        def act(menu, text, slot, shortcut=None):
            action = QAction(text, self)
            action.triggered.connect(slot)
            if shortcut:
                action.setShortcut(shortcut)
            menu.addAction(action)
            return action

        act(file_menu, "New", self.file_new, QKeySequence.StandardKey.New)
        act(file_menu, "Open", self.file_open, QKeySequence.StandardKey.Open)
        # Overwrite only makes sense for a map that already has a file.
        self.save_action = act(file_menu, "Overwrite", self.file_save, QKeySequence.StandardKey.Save)
        self.save_action.setEnabled(False)
        act(file_menu, "Save as", self.file_save_as,
            QKeySequence.StandardKey.SaveAs)
        self.undo_action = act(edit_menu, "Undo", self.undo, QKeySequence.StandardKey.Undo)
        self.redo_action = act(edit_menu, "Redo", self.redo, QKeySequence.StandardKey.Redo)
        # The Delete key still deletes the active selection, but no longer has a menu entry.
        delete_action = QAction(self)
        delete_action.setShortcut("Delete")
        delete_action.triggered.connect(self._delete_active_selection)
        self.addAction(delete_action)
        self.change_set_action = act(map_menu, "Change Set", self.map_set)
        self.change_set_badge = ActiveSetBadge(map_menu, self.change_set_action)
        act(map_menu, "Resize", self.map_resize)
        self.reset_action = act(map_menu, "Clear Map", self.map_reset)
        self.reset_level_action = act(map_menu, "Restore Level", self.level_reset)
        self.reset_camera_action = act(view_menu, 'Reset Camera', self.view.reset_camera, 'Home')
        self.copy_action = act(edit_menu, 'Copy', self._copy_elements, 'Ctrl+C')
        self.paste_action = act(edit_menu, 'Paste', self._paste_elements, 'Ctrl+V')
        act(map_menu, "Fill", self.map_fill)
        act(map_menu, "Close Roads (Experimental)", self.map_close_roads)
        act(map_menu, "Level Info", self.map_level_info)
        map_menu.addSeparator()
        self.map_issues_action = act(map_menu, "Map Issues", self.map_show_issues)
        self.map_issues_action.setToolTip('Missing resources and building ownership. Click a row to find its sector.')
        self.map_issues_action.setEnabled(False)
        tools_menu = edit_menu.addMenu("Tool")
        group = QActionGroup(self)
        self.tool_actions = {}
        for key, label in TOOLS:
            action = QAction(label, self, checkable=True)
            action.triggered.connect(lambda _c, k=key: self.set_tool(k))
            group.addAction(action)
            tools_menu.addAction(action)
            self.tool_actions[key] = action
        self.tool_actions[self.tool].setChecked(True)
        self.grid_action = QAction("Grid", self, checkable=True, checked=True)
        self.grid_action.setShortcut("G")
        self.grid_action.toggled.connect(self.view.set_grid)
        view_menu.addAction(self.grid_action)
        self.clear_view_action = QAction("Clear View", self, checkable=True, checked=False)
        self.clear_view_action.toggled.connect(self.view.set_clear_view)
        view_menu.addAction(self.clear_view_action)
        self.sky_action = QAction("Sky Background", self, checkable=True, checked=True)
        self.sky_action.toggled.connect(self.view.set_sky_visible)
        view_menu.addAction(self.sky_action)
        self.music_action = QAction("Mute Music", self, checkable=True, checked=False)
        self.music_action.toggled.connect(self._on_music_mute_toggled)
        self.border_walls_action = QAction("Border Walls", self, checkable=True, checked=True)
        self.border_walls_action.setToolTip("Show the translucent walls around the map. Turn off to edit the border without them.")
        self.border_walls_action.toggled.connect(self.view.set_border_walls)
        map_menu.addSeparator()
        map_menu.addAction(self.border_walls_action)
        map_menu.addAction(self.music_action)
        self.palette_menu = view_menu

    def _on_music_mute_toggled(self, muted: bool) -> None:
        if hasattr(self, "audio_control") and self.audio_control.is_muted() != muted:
            self.audio_control.set_muted(muted)
            return
        if self.music_preview.enabled != (not muted):
            self.music_preview.set_enabled(not muted)

    def _on_audio_changed(self, gain: float, muted: bool) -> None:
        self.music_preview.set_volume(gain)
        if self.music_preview.enabled != (not muted):
            self.music_preview.set_enabled(not muted)
        if hasattr(self, "music_action") and self.music_action.isChecked() != muted:
            with QSignalBlocker(self.music_action):
                self.music_action.setChecked(muted)

    def _build_palette(self):
        dock = QDockWidget(self)
        dock.setFeatures(QDockWidget.DockWidgetFeature.NoDockWidgetFeatures)
        dock.setTitleBarWidget(QWidget(dock))
        self.palette_dock = dock
        dock.setAllowedAreas(Qt.DockWidgetArea.LeftDockWidgetArea
                             | Qt.DockWidgetArea.RightDockWidgetArea)
        tabs = PaletteTabs()
        self.palette_tabs = tabs
        panel = QWidget()
        panel_layout = QVBoxLayout(panel)
        history_row = QHBoxLayout()
        history_row.addStretch()
        self.undo_button = QToolButton()
        self.undo_button.setDefaultAction(self.undo_action)
        self.undo_action.setText("< Undo")
        self.redo_button = QToolButton()
        self.redo_button.setDefaultAction(self.redo_action)
        self.redo_action.setText("Redo >")
        self.reset_button = QToolButton()
        self.reset_button.setDefaultAction(self.reset_action)
        self.reset_action.setToolTip('Create an empty map with the current size and set.')
        self.reset_level_action.setToolTip('Restore the entire level to its state when opened.')
        self.reset_camera_button = QToolButton()
        self.reset_camera_button.setDefaultAction(self.reset_camera_action)
        self.reset_level_button = QToolButton()
        self.reset_level_button.setDefaultAction(self.reset_level_action)
        for button in (self.undo_button, self.reset_button, self.reset_level_button, self.reset_camera_button, self.redo_button):
            button.setToolButtonStyle(Qt.ToolButtonStyle.ToolButtonTextOnly)
            history_row.addWidget(button)
        history_row.addStretch()
        panel_layout.addLayout(history_row)
        self.view_preset = QComboBox()
        self.view_preset.addItem('Current View', None)
        for name, angles in VIEW_PRESET_ANGLES.items():
            if angles[1] > 0:
                self.view_preset.addItem(name, angles)
        self.view_preset.activated.connect(self._set_view_preset)
        self.view.cameraChanged.connect(lambda: self.view_preset.setCurrentIndex(0))
        panel_layout.addWidget(self.view_preset)
        self.hover_height = QLabel('Sector under mouse: —')
        self.hover_height.setObjectName("mapHoverHeight")
        # One line whose text never resizes the panel while the mouse moves over the map.
        self.hover_height.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Fixed)
        sector_status_row = QHBoxLayout()
        sector_status_row.addWidget(self.hover_height, 1)
        # Audio sits at the right end of the sector read-out row instead of a row of its own.
        self.audio_control = PlaybackAudioControl(panel)
        self.audio_control.setToolTip("Audio: mute and volume of music and sound previews.")
        self.audio_control.audioChanged.connect(self._on_audio_changed)
        sector_status_row.addWidget(self.audio_control)
        panel_layout.addLayout(sector_status_row)
        # Map > Map Issues: a non-modal window, so a clicked row can be found on the map.
        self.map_issues_dialog = QDialog(self)
        self.map_issues_dialog.setWindowTitle('Map Issues')
        self.map_issues_dialog.resize(560, 320)
        self.map_issues_list = QListWidget(self.map_issues_dialog)
        from studio.ui.widgets import use_standard_list_style
        use_standard_list_style(self.map_issues_list)
        self.map_issues_list.setWordWrap(True)
        self.map_issues_list.itemClicked.connect(self._find_map_issue)
        QVBoxLayout(self.map_issues_dialog).addWidget(self.map_issues_list)
        self._on_audio_changed(self.audio_control.effective_gain(), self.audio_control.is_muted())
        panel_layout.addWidget(tabs, 1)
        self.sector_list = self._make_list(True)
        self.sector_list.setItemDelegate(ThumbnailDelegate(self.sector_list))
        self.sector_list.viewport().installEventFilter(self)
        self.sector_list.verticalScrollBar().valueChanged.connect(lambda _: self._icons.start())
        self.sector_list.currentItemChanged.connect(self._sector_selected)
        self.sector_list.itemClicked.connect(self._sector_selected)
        self.sector_filter = QLineEdit(placeholderText="Filter sectors")
        self.sector_filter.textChanged.connect(lambda t: self._filter(self.sector_list, t))
        page = QWidget()
        layout = QVBoxLayout(page)
        layout.addWidget(self.sector_filter)
        # Palette tabs share one control row: lock, sort, extras, then the preview size stepper.
        zoom_row = QHBoxLayout()
        layout.addLayout(zoom_row)
        self.sector_settings_lock = SettingsLockButton()
        self.sector_settings_lock.bind_palette(self.sector_list)
        zoom_row.addWidget(self.sector_settings_lock)
        add_list_sort(layout, self.sector_list, label="Sector", button_layout=zoom_row)
        zoom_row.addStretch()
        self.sector_zoom_out = QPushButton("−")
        self.sector_zoom_out.setToolTip("Smaller sector previews")
        self.sector_zoom_out.clicked.connect(lambda: self._sector_zoom_step(-1))
        zoom_row.addWidget(self.sector_zoom_out)
        self.sector_zoom_label = QLabel("2/3")
        self.sector_zoom_label.setToolTip("Preview size")
        zoom_row.addWidget(self.sector_zoom_label)
        self.sector_zoom_in = QPushButton("+")
        self.sector_zoom_in.setToolTip("Larger sector previews")
        self.sector_zoom_in.clicked.connect(lambda: self._sector_zoom_step(1))
        zoom_row.addWidget(self.sector_zoom_in)
        tabs.addTab(page, "Sectors")
        self._layout_sector_icons()

        buildings_page = QWidget()
        buildings_layout = QVBoxLayout(buildings_page)
        self.building_filter = QLineEdit(placeholderText="Filter buildings")
        buildings_layout.addWidget(self.building_filter)
        building_zoom_row = QHBoxLayout()
        buildings_layout.addLayout(building_zoom_row)
        self.building_settings_lock = SettingsLockButton()
        building_zoom_row.addWidget(self.building_settings_lock)
        building_sort_at = building_zoom_row.count()
        building_zoom_row.addStretch()
        self.building_zoom_out = QPushButton("−")
        self.building_zoom_out.setToolTip("Smaller building previews")
        self.building_zoom_out.clicked.connect(lambda: self._building_zoom_step(-1))
        building_zoom_row.addWidget(self.building_zoom_out)
        self.building_zoom_label = QLabel("3/3")
        self.building_zoom_label.setToolTip("Preview size")
        building_zoom_row.addWidget(self.building_zoom_label)
        self.building_zoom_in = QPushButton("+")
        self.building_zoom_in.setToolTip("Larger building previews")
        self.building_zoom_in.clicked.connect(lambda: self._building_zoom_step(1))
        building_zoom_row.addWidget(self.building_zoom_in)
        self.building_zoom_out.setFixedWidth(32)
        self.building_zoom_in.setFixedWidth(32)
        self.building_zoom_in.setEnabled(False)
        self.building_list = _BuildingList()
        self.building_settings_lock.bind_palette(self.building_list)
        from studio.ui.widgets import use_standard_list_style
        use_standard_list_style(self.building_list)
        self.building_list.setItemDelegate(PaletteCardDelegate(self.building_list))
        self.building_list.setViewMode(QListWidget.ViewMode.ListMode)
        self.building_list.setFlow(QListView.Flow.TopToBottom)
        self.building_list.setWrapping(False)
        self.building_list.setResizeMode(QListWidget.ResizeMode.Adjust)
        self.building_list.setMovement(QListWidget.Movement.Static)
        self.building_list.setVerticalScrollMode(QAbstractItemView.ScrollMode.ScrollPerPixel)
        self.building_list.setSpacing(4)
        self.building_list.verticalScrollBar().valueChanged.connect(lambda _: self._icons.start())
        self.building_list.currentItemChanged.connect(self._building_selected)
        self.building_list.itemClicked.connect(self._building_selected)
        self.building_filter.textChanged.connect(lambda t: self._filter(self.building_list, t))
        building_sort = add_list_sort(buildings_layout, self.building_list, label="Building",
                                      button_layout=building_zoom_row)
        building_zoom_row.insertWidget(building_sort_at, building_sort)
        tabs.addTab(buildings_page, "Buildings")
        self._layout_building_rows()

        self.owner_list = SortableListWidget()
        use_standard_list_style(self.owner_list)
        self.owner_list.setItemDelegate(PaletteCardDelegate(self.owner_list))
        font = self.owner_list.font()
        font.setPointSizeF(max(13, font.pointSizeF() + 4))
        self.owner_list.setFont(font)
        self.owner_list.setIconSize(QSize(36, 36))
        self.owner_list.setSpacing(5)
        for owner, name in FACTIONS.items():
            item = SortableListItem(f"{owner} {name}")
            item.setData(Qt.ItemDataRole.UserRole, owner)
            item.setSizeHint(QSize(0, 54))
            self.owner_list.addItem(item)
        self._refresh_owner_palette()
        self.owner_list.setCurrentRow(self.sel_owner)
        self.owner_list.currentItemChanged.connect(self._owner_selected)
        self.owner_list.itemClicked.connect(self._owner_selected)
        owner_page = QWidget()
        owner_layout = QVBoxLayout(owner_page)
        self.owner_settings_lock = SettingsLockButton()
        self.owner_settings_lock.bind_palette(self.owner_list)
        owner_row = QHBoxLayout()
        owner_layout.addLayout(owner_row)
        owner_row.addWidget(self.owner_settings_lock)
        add_list_sort(owner_layout, self.owner_list, label="Owner", button_layout=owner_row)
        owner_row.addStretch()
        tabs.addTab(owner_page, "Factions")

        terrain = QWidget()
        terrain_layout = QVBoxLayout(terrain)
        self.terrain_settings_lock = SettingsLockButton()
        # The lock shares the brush mode row, like the other palette tabs' control rows.
        terrain_header = QHBoxLayout()
        terrain_header.addWidget(self.terrain_settings_lock)
        terrain_layout.addLayout(terrain_header)
        terrain_fields = QWidget()
        form = QFormLayout(terrain_fields)
        terrain_layout.addWidget(self.terrain_settings_lock.wrap(terrain_fields))
        self.mode_combo = QComboBox()
        for mode in BrushMode:
            self.mode_combo.addItem(mode.value.title(), mode)
        self.mode_combo.hide()
        mode_box = QWidget()
        mode_row = QHBoxLayout(mode_box)
        mode_row.setContentsMargins(0, 0, 0, 0)
        terrain_header.addWidget(self.terrain_settings_lock.wrap(mode_box), 1)
        self.terrain_buttons = {}
        for index, mode in enumerate(BrushMode):
            button = QPushButton(mode.value.title(), checkable=True)
            button.clicked.connect(lambda _checked, i=index: self.mode_combo.setCurrentIndex(i))
            mode_row.addWidget(button)
            self.terrain_buttons[index] = button
        self.mode_combo.currentIndexChanged.connect(self._terrain_tool_changed)
        self._terrain_tool_changed(0)
        self.shape_combo = QComboBox()
        for shape in BrushShape:
            self.shape_combo.addItem(shape.value.title(), shape)
        self.radius_x_slider = QSlider(Qt.Orientation.Horizontal, minimum=1, maximum=24, value=4)
        self.radius_x_slider.setToolTip("West–east brush radius in sectors")
        self.radius_x_slider.valueChanged.connect(self._radius_x_changed)
        self.radius_x_label = QLabel("2.0")
        self.radius_x_label.setMinimumWidth(44)
        radius_x_row = QHBoxLayout()
        radius_x_row.addWidget(self.radius_x_slider)
        radius_x_row.addWidget(self.radius_x_label)
        self.radius_z_slider = QSlider(Qt.Orientation.Horizontal, minimum=1, maximum=24, value=4)
        self.radius_z_slider.setToolTip("North–south brush radius in sectors")
        self.radius_z_slider.valueChanged.connect(self._radius_z_changed)
        self.radius_z_label = QLabel("2.0")
        self.radius_z_label.setMinimumWidth(44)
        radius_z_row = QHBoxLayout()
        radius_z_row.addWidget(self.radius_z_slider)
        radius_z_row.addWidget(self.radius_z_label)
        self.link_radii = QPushButton('Link X / Z', checkable=True, checked=True)
        self.link_radii.setToolTip('When linked, changing either radius moves both sliders')
        self.link_radii.toggled.connect(self._link_radii_changed)
        self.strength = QSlider(Qt.Orientation.Horizontal, minimum=1, maximum=30, value=6)
        self.strength.setToolTip("Terrain force in height steps per second")
        self.strength.valueChanged.connect(self._brush_params)
        self.force_label = QLabel("6")
        self.force_label.setMinimumWidth(30)
        force_row = QHBoxLayout()
        force_row.addWidget(self.strength)
        force_row.addWidget(self.force_label)
        self.shape_combo.currentIndexChanged.connect(self._brush_params)
        form.addRow('Shape', self.shape_combo)
        form.addRow("Force", force_row)
        form.addRow('Radius X', radius_x_row)
        form.addRow('Radius Z', radius_z_row)
        form.addRow(self.link_radii)
        self.flatten_height = QSpinBox(minimum=0, maximum=60, value=30)
        self.flatten_height.setToolTip("Flatten only: drag on the map to level the brush area to this height. 30 = original ground, 1 step = 100 world units.")
        self.flatten_height.valueChanged.connect(self._brush_params)
        self.sample_height = QPushButton("Sample from Map", checkable=True)
        self.sample_height.toggled.connect(self._sample_toggled)
        self.sample_height.setToolTip("Click a sector to set the flatten height without changing the map")
        target_row = QHBoxLayout()
        target_row.addWidget(self.flatten_height)
        target_row.addWidget(self.sample_height)
        form.addRow("Flatten to Height", target_row)
        self.flatten_height.setEnabled(self.mode_combo.currentData() == BrushMode.FLATTEN)
        hint = QLabel('Left button: sculpt · Right drag: rotate camera · Ctrl+drag: select')
        hint.setWordWrap(True)
        form.addRow(hint)
        # Keep the brush controls packed at the top instead of spread over the page.
        terrain_layout.addStretch(1)
        tabs.addTab(terrain, "Terrain")
        self.level_scroll = QScrollArea()
        self.level_scroll.setWidgetResizable(True)
        self.script_page = QWidget()
        script_layout = QVBoxLayout(self.script_page)
        script_row = QHBoxLayout()
        for text, slot in (("Load Script", self._load_script), ("Save Script", self._save_script)):
            button = QPushButton(text)
            button.clicked.connect(slot)
            script_row.addWidget(button)
        script_layout.addLayout(script_row)
        self.script_edit = QPlainTextEdit()
        self.script_edit.setPlaceholderText("Custom LDF commands and includes")
        self.script_edit.setUndoRedoEnabled(False)
        self.script_edit.installEventFilter(self)
        self.script_edit.textChanged.connect(self._script_changed)
        script_layout.addWidget(self.script_edit)
        self.squad_panel = SquadPanel()
        self.squad_panel.selected.connect(self._squad_selected)
        self.squad_panel.addRequested.connect(self._add_squad)
        self.squad_panel.valuesChanged.connect(self._live_squad_changed)
        self.squad_panel.removeRequested.connect(self._delete_squads)
        self.squad_panel.findRequested.connect(lambda: self._center_squad(self.squad_panel.list.currentRow()))
        self.squad_panel.clearRequested.connect(lambda: self._clear_actors('squad'))
        self.squad_panel.povRequested.connect(lambda: self._toggle_actor_pov('squad'))
        from .preview_cards import actor_scroll_area
        squad_scroll = actor_scroll_area(self.squad_panel)
        self.squad_tab_index = tabs.addTab(squad_scroll, "Squad")
        self.host_panel = HostPanel()
        self.host_panel.selected.connect(self._host_selected)
        self.host_panel.addRequested.connect(self._add_host)
        self.host_panel.removeRequested.connect(self._delete_host)
        self.host_panel.findRequested.connect(lambda: self._center_host(self.host_panel.list.currentRow()))
        self.host_panel.clearRequested.connect(lambda: self._clear_actors('host'))
        self.host_panel.povRequested.connect(lambda: self._toggle_actor_pov('host'))
        self.host_panel.valuesChanged.connect(self._host_changed)
        self.host_panel.playerRequested.connect(self._host_player)
        host_scroll = actor_scroll_area(self.host_panel)
        self.host_tab_index = tabs.addTab(host_scroll, "Hosts")
        self.tech_panel = TechPanel()
        self.tech_panel.permissionChanged.connect(self._tech_changed)
        self.tech_tab_index = tabs.addTab(self.tech_panel, "Tech")
        self.special_panels, self.special_tab_indices = {}, {}
        for kind, label in (('gate', 'Beamgates'), ('item', 'Super Items'), ('gem', 'Gems')):
            special = SpecialPanel(kind)
            self.special_panels[kind] = special
            self.special_tab_indices[kind] = tabs.addTab(actor_scroll_area(special), label)
            special.addRequested.connect(lambda k=kind: self._add_special(k))
            special.clearRequested.connect(lambda k=kind: self._clear_specials(k))
            special.removeRequested.connect(lambda slot, k=kind: self._delete_special(k, slot))
            special.valuesChanged.connect(lambda slot, values, k=kind: self._special_changed(k, slot, values))
            special.selected.connect(lambda slot, k=kind: self._special_selected(k, slot))
            special.placementRequested.connect(lambda mode, index, k=kind: self._place_special(k, mode, index))
            special.focusRequested.connect(self._focus_special)
            if kind != 'gem':
                special.keys.sourceRowChanged.connect(lambda _i, k=kind: self._special_selected(k, self.special_panels[k].slot))
        self.script_tab_index = tabs.addTab(self.script_page, "Script")
        self.level_tab_index = tabs.addTab(self.level_scroll, "Level Info")
        self.location_panel = LocationPanel()
        self.location_tab_index = tabs.addTab(self.location_panel, 'Locations')
        self.location_tools = LocationTools(self, self.location_panel, self.location_tab_index)
        for card_list in self._resource_lists():
            card_list.previewsRequested.connect(lambda: self._icons.start())
        self._brush_params()
        dock.setWidget(panel)
        self.addDockWidget(Qt.DockWidgetArea.LeftDockWidgetArea, dock)
        dock.setMinimumWidth(400)
        tabs.currentChanged.connect(self._palette_changed)
        for widget in (self.sector_list,self.building_list,self.owner_list,terrain,
                       self.squad_panel.list,self.host_panel.list,self.script_edit,self.level_scroll,
                       *(panel.list for panel in self.special_panels.values())):
            widget.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
            widget.customContextMenuRequested.connect(lambda pos, w=widget: self._panel_context_menu(w,pos))
        dock.visibilityChanged.connect(lambda visible: self._icons.start()
                                       if visible and (self._icon_queue or self._bicon_queue) else self._icons.stop())

    def _build_drag_sources(self):
        """Sector, building and special-object entries can be dragged from their list onto the map."""
        role = Qt.ItemDataRole.UserRole
        MapDragSource(self.sector_list, lambda item: {'kind': 'sector', 'value': item.data(role)})
        MapDragSource(self.building_list, lambda item: {'kind': 'building', 'value': item.data(role)})
        for kind, panel in self.special_panels.items():
            MapDragSource(panel.list, lambda item, k=kind: {'kind': 'special', 'object': k, 'slot': item.data(role)})

    @staticmethod
    def _make_list(icons: bool) -> QListWidget:
        widget = SortableListWidget()
        from studio.ui.widgets import use_standard_list_style
        use_standard_list_style(widget)
        if icons:
            widget.setViewMode(QListWidget.ViewMode.IconMode)
            widget.setFlow(QListView.Flow.LeftToRight)
            widget.setWrapping(True)
            widget.setUniformItemSizes(True)
            widget.setSpacing(4)
            widget.setVerticalScrollMode(QAbstractItemView.ScrollMode.ScrollPerPixel)
            widget.setIconSize(QSize(96, 80))
            widget.setGridSize(QSize(112, 118))
            widget.setResizeMode(QListWidget.ResizeMode.Adjust)
            widget.setMovement(QListWidget.Movement.Static)
            widget.setWordWrap(True)
        return widget

    def _filter(self, widget: QListWidget, text: str):
        text = text.lower()
        separator = None
        visible_special = False
        for i in range(widget.count()):
            item = widget.item(i)
            if widget is getattr(self, 'building_list', None) and item.data(_BUILDING_GROUP_ROLE) == 1:
                separator = item
                continue
            item.setHidden(text not in (item.text() + ' ' + item.toolTip()).lower())
            if widget is getattr(self, 'building_list', None) and item.data(_BUILDING_GROUP_ROLE) == 2 and not item.isHidden():
                visible_special = True
        if separator is not None:
            separator.setHidden(not visible_special)
        self._icons.start()

    def eventFilter(self, obj, event):
        if event.type() == QEvent.Type.KeyPress and obj is self.script_edit:
            if event.matches(QKeySequence.StandardKey.Undo):
                self.undo()
                return True
            if event.matches(QKeySequence.StandardKey.Redo):
                self.redo()
                return True
        if obj is self.sector_list.viewport() and event.type() == QEvent.Type.Resize:
            QTimer.singleShot(0, self._layout_sector_icons)
        if event.type() == QEvent.Type.DevicePixelRatioChange and hasattr(self, "_icons"):
            self._icons.start(PALETTE_FRAME_MS)
        return super().eventFilter(obj, event)

    def _layout_sector_icons(self):
        columns = SECTOR_PREVIEW_COLUMNS[self._icon_level]
        # The viewport already excludes the scrollbar; subtracting it twice
        # left the single-column selection card visibly off centre.
        available = max(60, self.sector_list.viewport().width())
        spacing = self.sector_list.spacing()
        cell_width = max(60, available // columns - 2 * spacing)
        icon_width = max(4, cell_width - 30)
        icon_height = round(icon_width * 80 / 96)
        self.sector_list.setIconSize(QSize(icon_width, icon_height))
        self.sector_list.setGridSize(QSize(cell_width, icon_height + 54))
        if hasattr(self, '_icons') and not self._icons.isActive():
            self._icons.start()

    def _sector_zoom_step(self, direction: int):
        level = max(0, min(2, self._icon_level + direction))
        if level == self._icon_level:
            return
        self._icon_level = level
        self._icon_scale = SECTOR_PREVIEW_SCALES[level]
        self.sector_zoom_label.setText(f"{level + 1}/3")
        self.sector_zoom_out.setEnabled(level > 0)
        self.sector_zoom_in.setEnabled(level < 2)
        self._layout_sector_icons()
        self._queue_visible_previews()
        self._icons.start()

    @property
    def _icon_epoch(self):
        """Keep the render request's camera and physical image size together."""
        tab = self.palette_tabs.currentIndex()
        return (self._asset_epoch, self._icon_angle, self._preview_pixel_size(tab))

    def _preview_pixel_size(self, tab):
        ratio = self.devicePixelRatioF()
        size = (self.sector_list.iconSize() if tab == 0 else
                QSize(BUILDING_PREVIEW_PIXELS[self._bicon_level] - 12,
                      BUILDING_PREVIEW_PIXELS[self._bicon_level] - 12))
        return max(4, round(size.width() * ratio)), max(4, round(size.height() * ratio))

    def _camera_preview_angle(self):
        return self.view.camera.yaw, self.view.camera.pitch

    def _refresh_preview_angle(self):
        """Coalesce camera events into the next frame, without waiting for the mouse to stop."""
        lib = self._lib()
        if lib is None or self.view.camera.perspective:
            return
        self._icon_angle = self._camera_preview_angle()
        self._queue_visible_previews()
        if not self._icons.isActive():
            remaining = PALETTE_FRAME_MS - (time.monotonic() - self._palette_frame_started) * 1000
            self._icons.start(max(0, math.ceil(remaining)))

    def _queue_visible_previews(self):
        """Only visible cards need a current frame; rotate priority so software cannot starve a row."""
        tab = self.palette_tabs.currentIndex()
        if tab not in (0, 1):
            return
        view = self.sector_list if tab == 0 else self.building_list
        items = self._icon_items if tab == 0 else self._bicon_items
        visible = view.viewport().rect()
        size = self._preview_pixel_size(tab)
        stamp = (self._asset_epoch, self._icon_angle, size)
        pending = [key for key, item in items.items() if not item.isHidden()
                   and view.visualItemRect(item).intersects(visible)
                   and self._preview_sizes.get((self._palette_set, tab, key)) != stamp]
        last = self._preview_last[tab]
        if last in pending:
            split = pending.index(last) + 1
            pending = pending[split:] + pending[:split]
        self._icon_queue = [(key, items[key]) for key in pending] if tab == 0 else []
        self._bicon_queue = pending if tab == 1 else []

    def _link_radii_changed(self, checked):
        if checked:
            self.radius_z_slider.blockSignals(True)
            self.radius_z_slider.setValue(self.radius_x_slider.value())
            self.radius_z_slider.blockSignals(False)
        self.link_radii.setText('Linked X / Z' if checked else 'Independent X / Z')
        self._brush_params()

    def _radius_x_changed(self, value: int):
        if self.link_radii.isChecked():
            self.radius_z_slider.blockSignals(True)
            self.radius_z_slider.setValue(value)
            self.radius_z_slider.blockSignals(False)
        self._brush_params()

    def _radius_z_changed(self, value: int):
        if self.link_radii.isChecked():
            self.radius_x_slider.blockSignals(True)
            self.radius_x_slider.setValue(value)
            self.radius_x_slider.blockSignals(False)
        self._brush_params()

    def _brush_params(self):
        radius_x = self.radius_x_slider.value() / 2
        radius_z = self.radius_z_slider.value() / 2
        self.brush.radius_x = radius_x
        self.brush.radius_z = radius_z
        self.radius_x_label.setText(f"{radius_x:g}")
        self.radius_z_label.setText(f"{radius_z:g}")
        self.brush.shape = self.shape_combo.currentData()
        self.brush.strength = float(self.strength.value())
        self.brush.target_height = HGT_MIN + self.flatten_height.value()
        self.force_label.setText(f"{self.brush.strength:.0f}")
        equal = radius_x == radius_z
        shape = self.shape_combo.currentText()
        if self.brush.shape == BrushShape.ROUND:
            shape = 'Circle' if equal else 'Ellipse'
        self.strength.setToolTip(f'{shape} · X {radius_x:g} · Z {radius_z:g} · Force {self.brush.strength:.0f} steps/s\nLeft button: sculpt · Right drag: rotate camera · Ctrl+drag: select')
        if self.doc is not None and self.view.hover is not None:
            self._hovered(*self.view.hover)

    def _set_view_preset(self, index):
        angles = self.view_preset.itemData(index)
        if angles is not None:
            self.view.set_camera_angles(*angles)
            self.view_preset.setCurrentIndex(index)

    def _terrain_tool_changed(self, index):
        for key, button in self.terrain_buttons.items():
            button.setChecked(key == index)
        if hasattr(self, 'flatten_height'):
            self.flatten_height.setEnabled(self.mode_combo.currentData() == BrushMode.FLATTEN)
            self._brush_params()
        self._update_cursor()

    def _update_cursor(self, modifiers=Qt.KeyboardModifier.NoModifier):
        colors = {BrushMode.RAISE: (80, 235, 130), BrushMode.LOWER: (255, 105, 95),
                  BrushMode.FLATTEN: (70, 190, 255), BrushMode.SMOOTH: (215, 130, 255),
                  BrushMode.NOISE: (135, 220, 170)}
        button = self._stroke_button if self._stroke_active else Qt.MouseButton.LeftButton
        self.view.cursor_color = (colors[self._terrain_mode(modifiers, button)] if self.tool == 'terrain'
                                  else TAB_COLORS[self.palette_tabs.currentIndex() % len(TAB_COLORS)])
        self.view.sample_active = self._sampling_height
        self.view.update()

    def _sample_toggled(self, checked):
        self._sampling_height = checked
        self.flatten_height.setStyleSheet('QSpinBox { background: #64531a; border: 2px solid #ffe055; }' if checked else '')
        self._update_cursor()

    def _sample_map_height(self, col, row):
        self.mode_combo.setCurrentIndex(self.mode_combo.findData(BrushMode.FLATTEN))
        self.flatten_height.setValue(self.doc.grids['hgt'][row][col] - HGT_MIN)
        self.sample_height.setChecked(False)
        self.view.sample_flash_until = time.monotonic() + 1.2
        self.flatten_height.setStyleSheet('QSpinBox { background: #64531a; border: 2px solid #ffe055; }')
        QTimer.singleShot(1300, self._end_sample_flash)
        self.view.update()

    def _end_sample_flash(self):
        if not self._sampling_height and time.monotonic() >= self.view.sample_flash_until:
            self.flatten_height.setStyleSheet('')
            self.view.update()


    def _squad_selected(self, indices):
        if indices:
            self._deselect_other_objects('squad')
        self._finish_live()
        self.squad_overlay.selected = set(indices)
        self._update_squad_status(indices)
        self.view.update()


    def _make_resource_icon(self, lib):
        index = self.palette_tabs.currentIndex()
        view = {self.squad_tab_index: self.squad_panel.list, self.host_tab_index: self.host_panel.list,
                self.tech_tab_index: self.tech_panel.list,
                **{self.special_tab_indices[k]: p.list for k, p in self.special_panels.items()}}[index]
        for row in range(view.count()):
            item = view.item(row)
            if item.isHidden() or not view.visualItemRect(item).intersects(view.viewport().rect()):
                continue
            kind, key = item.data(RESOURCE_ROLE)
            cache_key = (id(lib), self._asset_epoch, kind, key)
            pixels = max(4, round((max(PREVIEW_PIXELS) - 12) * self.devicePixelRatioF()))
            cached = self._resource_icons.get(cache_key)
            if cached is not None and (cached.isNull() or QSize(pixels,pixels) in cached.availableSizes()):
                blocked = view.blockSignals(True)
                item.setIcon(self._resource_icons[cache_key])
                view.blockSignals(blocked)
                continue
            if kind == 'ability':
                path = ability_icon_path(lib.scripts, lib.abilities.get(key))
                self._resource_finished(cache_key, status_icon_pixmap(str(path), pixels).toImage() if path else None)
                return
            try:
                if hasattr(self.view, 'render_icon'):
                    sprite = self.view.render_icon(lib, 0, 1.8,
                                                   vehicle_id=key if kind == 'veh' else None,
                                                   building_id=key if kind == 'blg' else None,
                                                   target_size=(pixels,pixels), revision=self._asset_epoch)
                    if sprite is not None:
                        self._resource_finished(cache_key, sprite.image)
                        return
                mesh = lib.actor_mesh(key) if kind == 'veh' else lib.building_preview(key)
                data = sprite_input(lib, mesh, -45, 35.26, .23, fast=True,
                                    target_size=(pixels,pixels))
            except Exception:
                self._resource_finished(cache_key, None)
                return
            self._icon_job = _IconJob(data, lib.tables, lib.assets.set_number, key, 1.8, self._asset_epoch)
            self._icon_job.signals.finished.connect(lambda result, cache=cache_key: self._resource_result(cache, result))
            self._icon_pool.start(self._icon_job)
            return


    def _fill_palettes(self, lib: SectorMeshLibrary):
        if self._palette_set == lib.assets.set_number:
            return
        self._palette_set = lib.assets.set_number
        self.sector_list.clear()
        self._icon_queue.clear()
        self._icon_items.clear()
        for typ, sector in sorted(lib.assets.sdf.sectors.items()):
            item = SortableListItem(f"{typ:02x} {sector.comment}")
            item.setData(Qt.ItemDataRole.UserRole, typ)
            item.setTextAlignment(Qt.AlignmentFlag.AlignHCenter | Qt.AlignmentFlag.AlignVCenter)
            self.sector_list.addItem(item)
            self._icon_items[typ] = item
            key = (lib.assets.set_number, typ, self._icon_scale, self._icon_angle)
            if key in self._icon_cache:
                item.setIcon(self._icon_cache[key])
            else:
                self._icon_queue.append((typ, item))
        self._layout_sector_icons()
        # A previous choice survives the refill; otherwise nothing is selected.
        selected_sector = self._icon_items.get(self.sel_typ)
        self.sector_list.blockSignals(True)
        self.sector_list.setCurrentItem(selected_sector)
        self.sector_list.blockSignals(False)
        self.sel_typ = selected_sector.data(Qt.ItemDataRole.UserRole) if selected_sector else None
        self._fill_buildings(lib)
        self.sector_list.scrollToTop()
        self._icons.start()

    def _make_icon(self):
        lib = self._lib()
        if lib is None or self._icon_job is not None:
            return
        if not self.palette_dock.isVisible():
            return
        tab = self.palette_tabs.currentIndex()
        if tab in (self.squad_tab_index, self.host_tab_index, self.tech_tab_index, *self.special_tab_indices.values()):
            self._make_resource_icon(lib)
            return
        if tab not in (0, 1):
            return
        self._queue_visible_previews()
        queue = self._icon_queue if tab == 0 else self._bicon_queue
        started = time.monotonic()
        if len(self._palette_frame_times) == 60 and started - self._palette_frame_times[0] < 1:
            self._icons.start(math.ceil((1 - started + self._palette_frame_times[0]) * 1000))
            return
        if queue:
            self._palette_frame_times.append(started)
        self._palette_frame_started = started
        deadline = started + PALETTE_BATCH_SECONDS
        model = self.sector_list.model() if tab == 0 else self.building_list.model()
        blocked = model.blockSignals(True)
        try:
            if queue and hasattr(self.view, 'render_palette_icons'):
                keys = [entry[0] for entry in queue] if tab == 0 else list(queue)
                requests = ([(typ, None) for typ in keys] if tab == 0 else
                            [(self.buildings[bid].sec_type, bid) for bid in keys])
                epoch = (self._asset_epoch, self._icon_angle, self._preview_pixel_size(tab))
                images = self.view.render_palette_icons(lib, requests, epoch[2],
                            yaw=epoch[1][0], pitch=epoch[1][1], revision=epoch[0])
                if images is not None:
                    queue.clear()
                    for key, image in zip(keys, images):
                        if tab == 0:
                            sprite = Sprite(image, (0,0), 1) if image is not None else None
                            self._icon_finished((self._palette_set,key,self._icon_scale,epoch,sprite))
                        else:
                            self._bicon_finished(key,image,epoch)
                    self._icons.stop()
                    return
            # Bound each group so camera input and widget repainting get a turn.
            for _ in range(32):
                before = len(queue)
                if not before:
                    break
                if tab == 0:
                    self._make_sector_icon(lib)
                else:
                    self._make_building_icon(lib)
                if self._icon_job is not None:
                    return
                if len(queue) == before:
                    self._icons.stop()
                    return
                if time.monotonic() >= deadline:
                    break
        finally:
            model.blockSignals(blocked)
            (self.sector_list if tab == 0 else self.building_list).viewport().update()
        if queue:
            self._icons.start(max(1, PALETTE_FRAME_MS - round((time.monotonic() - started) * 1000)))
        else:
            self._icons.stop()

    def _make_sector_icon(self, lib):
        visible = self.sector_list.viewport().rect()
        candidates = [i for i, (_, item) in enumerate(self._icon_queue) if not item.isHidden()]
        if not candidates:
            return
        index = next((i for i in candidates
                      if self.sector_list.visualItemRect(self._icon_queue[i][1]).intersects(visible)), candidates[0])
        typ, item = self._icon_queue.pop(index)
        try:
            yaw, pitch = self._icon_angle
            if hasattr(self.view, 'render_icon'):
                sprite = self.view.render_icon(lib, typ, self._icon_scale,
                                               target_size=self._preview_pixel_size(0),
                                               revision=self._asset_epoch, yaw=yaw, pitch=pitch)
                if sprite is not None:
                    self._icon_finished((lib.assets.set_number, typ, self._icon_scale,
                                         self._icon_epoch, sprite))
                    return
            data = sprite_input(lib, lib.mesh(typ), yaw, pitch,
                                .13 * self._icon_scale, fast=True,
                                target_size=self._preview_pixel_size(0))
        except Exception:
            self._icon_finished((lib.assets.set_number, typ, self._icon_scale,
                                 self._icon_epoch, None))
            return
        self._icon_job = _IconJob(data, lib.tables, lib.assets.set_number, typ,
                                  self._icon_scale, self._icon_epoch)
        self._icon_job.signals.finished.connect(self._icon_finished)
        self._icon_pool.start(self._icon_job)

    def _icon_finished(self, result):
        number, typ, scale, epoch, sprite = result
        self._icon_job = None
        if (scale != self._icon_scale or not isinstance(epoch, tuple)
                or epoch[0] != self._asset_epoch or epoch[2] != self._preview_pixel_size(0)):
            self._icons.start()
            return
        icon = QIcon(QPixmap.fromImage(sprite.image)) if sprite is not None else QIcon()
        for key in list(self._icon_cache):
            if key[:3] == (number, typ, scale):
                del self._icon_cache[key]
        self._icon_cache[(number, typ, scale, epoch[1])] = icon
        self._preview_sizes[(number, 0, typ)] = epoch
        self._preview_last[0] = typ
        if number == self._palette_set and typ in self._icon_items:
            self._icon_items[typ].setIcon(icon)
        self._icons.start()

    def _refresh_buildings(self):
        self._bicon_cache.clear()
        install = bootstrap.installation()
        if install is None:
            try:
                install = GameInstallation.suggest(bootstrap.game_data_dir())
            except RuntimeError:
                install = None
        scripts = install.folder("scripts") if install is not None else None
        try:
            self.buildings = load_building_files(scripts) if scripts is not None else {}
        except Exception:
            self.buildings = {}
        self._sec_index = {}
        for bid, definition in self.buildings.items():
            if definition.sec_type:
                self._sec_index.setdefault(definition.sec_type, []).append(bid)
        self._palette_set = None
        lib = self._lib()
        if lib is not None:
            self._fill_palettes(lib)

    def _fill_buildings(self, lib: SectorMeshLibrary):
        self.building_list.clear()
        self._bicon_queue.clear()
        self._bicon_items.clear()
        self._bicon_rows.clear()
        ordered = sorted(self.buildings, key=lambda bid: (_is_special_palette_building(self.buildings[bid]), bid))
        separator_added = False
        for bid in ordered:
            definition = self.buildings[bid]
            special = _is_special_palette_building(definition)
            if special and not separator_added:
                separator = _BuildingListItem('Special')
                separator.setData(_BUILDING_GROUP_ROLE, 1)
                separator.setFlags(Qt.ItemFlag.NoItemFlags)
                separator.setSizeHint(QSize(0, 30))
                self.building_list.addItem(separator)
                header = QWidget()
                header_layout = QHBoxLayout(header)
                header_layout.setContentsMargins(10, 0, 10, 0)
                header_layout.addWidget(QLabel('Special'))
                line = QFrame()
                line.setFrameShape(QFrame.Shape.HLine)
                line.setFrameShadow(QFrame.Shadow.Sunken)
                header_layout.addWidget(line, 1)
                self.building_list.setItemWidget(separator, header)
                separator_added = True
            title = f"{bid:02d} {definition.name}"
            item = _BuildingListItem(title)
            item.setData(_BUILDING_GROUP_ROLE, 2 if special else 0)
            item.setData(Qt.ItemDataRole.UserRole, bid)
            preview = QLabel()
            size = BUILDING_PREVIEW_PIXELS[self._bicon_level]
            preview.setFixedSize(size, size)
            preview.setAlignment(Qt.AlignmentFlag.AlignCenter)
            preview.setStyleSheet("background:#171717; border:1px solid #454545;")
            name_label = QLabel(title)
            name_label.setWordWrap(True)
            name_label.setStyleSheet("font-weight:600;")
            model = (definition.model or '').strip()
            type_name = {'building': 'Building', 'sector': 'Sector', 'kraftwerk': 'Power Station',
                         'defcenter': 'Defense Center', 'radar': 'Radar'}.get(model.casefold(), model or 'Unknown')
            type_label = QLabel(f"Type: {type_name}")
            type_label.setWordWrap(True)
            detail = QLabel(self._building_detail(definition))
            detail.setWordWrap(True)
            detail.setStyleSheet("color:#b9b9b9; font-size:11px;")
            badges = QHBoxLayout()
            badges.setContentsMargins(0, 0, 0, 0)
            badges.setSpacing(4)
            badges.addWidget(CapabilityPreview(definition))
            badges.addStretch()
            text_layout = QVBoxLayout()
            text_layout.setContentsMargins(0, 0, 0, 0)
            text_layout.setSpacing(1)
            text_layout.addWidget(name_label)
            text_layout.addWidget(type_label)
            text_layout.addWidget(detail)
            text_layout.addLayout(badges)
            row = QWidget()
            row.setStyleSheet('QWidget { background: transparent; }')
            row_layout = QHBoxLayout(row)
            row_layout.setContentsMargins(6, 4, 6, 4)
            row_layout.setSpacing(8)
            row_layout.addWidget(preview)
            row_layout.addLayout(text_layout)
            item.setSizeHint(QSize(0, max(64, size + 16)))
            item.setToolTip(self._building_tooltip(definition))
            self.building_list.addItem(item)
            self.building_list.setItemWidget(item, row)
            self._bicon_items[bid] = item
            self._bicon_rows[bid] = preview
            cached = self._bicon_cache.get((lib.assets.set_number, bid, self.devicePixelRatioF(), self._icon_angle))
            if (cached is not None and self._preview_sizes.get((self._palette_set, 1, bid)) ==
                    (self._asset_epoch, self._icon_angle, self._preview_pixel_size(1))):
                self._bicon_finished(bid, cached)
            else:
                self._bicon_queue.append(bid)
        self._layout_building_rows()
        self._filter(self.building_list, self.building_filter.text())
        selected_building = self._bicon_items.get(self.sel_building)
        if selected_building is not None and selected_building.isHidden():
            selected_building = None
        self.building_list.blockSignals(True)
        self.building_list.setCurrentItem(selected_building)
        self.building_list.blockSignals(False)
        self.sel_building = selected_building.data(Qt.ItemDataRole.UserRole) if selected_building else None
        self._icons.start()

    @staticmethod
    def _building_detail(definition) -> str:
        parts = [definition.sector_file if definition.sector_file else f"SEC {definition.sec_type:02x}"]
        if definition.power:
            parts.append(f"PWR {definition.power}")
        if definition.energy:
            energy = definition.energy
            parts.append(f"HP {energy // 1000}k" if energy >= 1000 else f"HP {energy}")
        if definition.guns:
            parts.append(f"GUNS x{len(definition.guns)}")
        if definition.is_radar:
            parts.append("RADAR")
        if definition.building_time is not None:
            parts.append(f"BUILD {definition.building_time:g}s")
        if definition.production_cost:
            parts.append(f"COST {definition.production_cost}")
        return " · ".join(parts)

    @staticmethod
    def _building_tooltip(definition) -> str:
        lines = [f"{definition.id:02d} {definition.name}",
                 f"model={definition.model} sec_type={definition.sector_file or f'{definition.sec_type} ({definition.sec_type:02x})'}",
                 f"power={definition.power} energy={definition.energy} cost={definition.production_cost}",
                 f"source={definition.source or 'installation scripts'}"]
        if definition.building_time is not None:
            lines.append(f"building_time={definition.building_time:g}s")
        for gun in definition.guns:
            lines.append(f"gun vehicle={gun.vehicle} pos={gun.pos} dir={gun.direction}")
        if definition.debug_note:
            lines.append(definition.debug_note)
        return "\n".join(lines)

    def _layout_building_rows(self):
        size = BUILDING_PREVIEW_PIXELS[self._bicon_level]
        for bid, preview in self._bicon_rows.items():
            preview.setFixedSize(size, size)
            item = self._bicon_items.get(bid)
            if item is not None:
                item.setSizeHint(QSize(0, max(64, size + 16)))

    def _building_zoom_step(self, direction: int):
        level = max(0, min(2, self._bicon_level + direction))
        if level == self._bicon_level:
            return
        self._bicon_level = level
        self.building_zoom_label.setText(f"{level + 1}/3")
        self.building_zoom_out.setEnabled(level > 0)
        self.building_zoom_in.setEnabled(level < 2)
        self._layout_building_rows()
        self._queue_visible_previews()
        self._icons.start()

    def _make_building_icon(self, lib: SectorMeshLibrary):
        while self._bicon_queue:
            candidates = [i for i, bid in enumerate(self._bicon_queue)
                          if bid in self._bicon_items and not self._bicon_items[bid].isHidden()]
            if not candidates:
                return
            visible = self.building_list.viewport().rect()
            index = next((i for i in candidates if self.building_list.visualItemRect(
                self._bicon_items[self._bicon_queue[i]]).intersects(visible)), candidates[0])
            bid = self._bicon_queue.pop(index)
            item = self._bicon_items.get(bid)
            if item is None:
                continue
            definition = self.buildings.get(bid)
            if definition is None:
                continue
            sec_type = definition.sec_type
            yaw, pitch = self._icon_angle
            epoch = (self._asset_epoch, self._icon_angle, self._preview_pixel_size(1))
            try:
                if hasattr(self.view, 'render_icon'):
                    sprite = self.view.render_icon(lib, sec_type, max(SECTOR_PREVIEW_SCALES),
                                                   building_id=bid, target_size=epoch[2], revision=self._asset_epoch,
                                                   yaw=yaw, pitch=pitch)
                    if sprite is not None:
                        self._bicon_finished(bid, sprite.image, epoch)
                        self._icons.start()
                        return
                data = sprite_input(lib, lib.building_preview(bid), yaw, pitch,
                                    .13 * max(SECTOR_PREVIEW_SCALES), fast=True, fit=True,
                                    target_size=epoch[2])
            except Exception:
                self._bicon_finished(bid, None)
                self._icons.start()
                return
            self._icon_job = _IconJob(data, lib.tables, lib.assets.set_number,
                                      sec_type, self._icon_scale, epoch)
            self._icon_job.signals.finished.connect(
                lambda result, _bid=bid: self._bicon_from_sector(_bid, result))
            self._icon_pool.start(self._icon_job)
            return

    def _bicon_from_sector(self, bid: int, result):
        number, typ, scale, epoch, sprite = result
        self._icon_job = None
        if (number != self._palette_set or not isinstance(epoch, tuple)
                or epoch[0] != self._asset_epoch or epoch[2] != self._preview_pixel_size(1)):
            self._icons.start()
            return
        self._bicon_finished(bid, sprite.image if sprite is not None else None, epoch)
        self._icons.start()

    def _bicon_finished(self, bid: int, image, epoch=None):
        preview = self._bicon_rows.get(bid)
        if preview is None:
            return
        epoch = epoch or (self._asset_epoch, self._icon_angle, self._preview_pixel_size(1))
        self._preview_sizes[(self._palette_set, 1, bid)] = epoch
        self._preview_last[1] = bid
        if image is None or image.isNull():
            preview.setText("—")
            preview.setPixmap(QPixmap())
            return
        for key in list(self._bicon_cache):
            if key[:3] == (self._palette_set, bid, self.devicePixelRatioF()):
                del self._bicon_cache[key]
        self._bicon_cache[(self._palette_set, bid, self.devicePixelRatioF(), epoch[1])] = image
        pixmap = QPixmap.fromImage(image)
        pixmap.setDevicePixelRatio(self.devicePixelRatioF())
        preview.setPixmap(pixmap)

    def _building_selected(self, item, _prev=None):
        if item:
            self.sel_building = item.data(Qt.ItemDataRole.UserRole)
            if self.tool_actions["building"].isChecked() is False:
                self.tool_actions["building"].trigger()

    def _lib(self) -> SectorMeshLibrary | None:
        return self.libs.get(self.doc.set_number) if self.doc else None

    def _ensure_lib(self):
        number = self.doc.set_number
        if number not in self.libs:
            try:
                self.libs[number] = SectorMeshLibrary(SetAssets(number).load())
            except Exception as exc:
                QMessageBox.warning(self, "Set unavailable",
                                    f"Set {number}: {exc}\nUnable to display this set.")
                self.view.set_library(None)
                return
        lib = self.libs[number]
        self.view.set_library(lib)
        if not self.buildings:
            self._refresh_buildings()
            return
        self._fill_palettes(lib)


    def reload_game_resources(self):
        self.view.set_library(None)
        self._asset_epoch += 1
        self._resource_icons.clear()
        self._sky_state = None
        self.libs.clear()
        self._icon_cache.clear()
        self._bicon_cache.clear()
        self._bicon_queue.clear()
        self._palette_set = None
        self.buildings = {}
        self.view.owner_colors = load_owner_colors()
        self._refresh_owner_palette()
        self._ensure_lib()
        self._rebuild_level_panel()
        self._sync_side_panels()
        self._refresh_sky()
        self._refresh_music()
        self.building_overlay.update()
        self.view.scene_changed()

    def _refresh_owner_palette(self):
        for row in range(self.owner_list.count()):
            item = self.owner_list.item(row)
            owner = item.data(Qt.ItemDataRole.UserRole)
            pix = QPixmap(36, 36)
            pix.fill(QColor(*self.view.owner_colors[owner]) if owner else QColor(145, 145, 145))
            painter = QPainter(pix)
            painter.setPen(QPen(QColor(175, 175, 175), 1))
            painter.drawRect(0, 0, 35, 35)
            painter.end()
            item.setIcon(QIcon(pix))
            item.setData(COLOR_ROLE, QColor(*self.view.owner_colors[owner]) if owner else QColor(145, 145, 145))


    def closeEvent(self, event):
        if self._confirm_discard(save=hasattr(self, "workspace_host")):
            self.music_preview.stop()
            if hasattr(self, "audio_control"):
                self.audio_control.detach()
            self.location_panel.dispose_audio() if hasattr(self.location_panel, "dispose_audio") else None
            self.location_panel.player.stop()
            if hasattr(self.location_panel, "_preview_dialog"):
                self.location_panel._preview_dialog.close()
            self._icons.stop()
            self._icon_queue.clear()
            self._bicon_queue.clear()
            self._icon_pool.waitForDone(10000)
            self._briefing_pool.waitForDone()
            self.view.stop_rendering()
            if self.level_panel is not None:
                self.level_panel.dispose()
            event.accept()
        else:
            event.ignore()


    # --- Placement preview (sector / building) and palette drag & drop ---------------------------
    # Two ways to place: drag an entry from its list and drop it on the map, or click a cell to
    # start a grey preview that follows the pointer and click again to place. Esc or the
    # right-click menu cancel the preview. A press-and-drag on the map still paints as before.


