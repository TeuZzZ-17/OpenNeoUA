"""Buildings browser (left panel) and complete Building editor (Buildings tab)."""

from __future__ import annotations

from copy import deepcopy
from pathlib import Path

from PySide6.QtCore import QItemSelectionModel, QRectF, QSignalBlocker, QSize, Qt, Signal
from PySide6.QtGui import QAction, QBrush, QColor, QIcon, QPainter, QPen, QPixmap
from PySide6.QtWidgets import (
    QAbstractItemView,
    QAbstractSpinBox,
    QCheckBox,
    QColorDialog,
    QComboBox,
    QDialog,
    QDoubleSpinBox,
    QFileDialog,
    QFormLayout,
    QFrame,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QListWidget,
    QListWidgetItem,
    QMenu,
    QPlainTextEdit,
    QPushButton,
    QSlider,
    QSpinBox,
    QVBoxLayout,
    QWidget,
)

from map_editor.core.building_defs import WHITE_TINT
from entity_designer.gun_direction import GunDirectionSlider
from studio.rendering.gizmo import AxisMoveGizmo
from studio.ui.sorting import add_list_sort
from studio.ui.turret_menu import fill_turret_menu
from studio.ui.widgets import CompactDoubleSpinBox, use_standard_list_style
from .building_dialogs import (
    AddFlakDialog,
    BuildingBriefingDialog,
    BuildingSoundPreviewer,
    BuildingTypeIconDialog,
    ParticleFXCatalogDialog,
    SectorPickerCombo,
    SectorPreviewDialog,
    make_gun_subtype_icon,
    normalize_gun_subtype,
    render_type_icon_pixmap,
    scan_game_sounds,
    sector_file_reference,
    sector_file_text,
    sector_label,
)
from .building_store import (
    BUILDING_MODELS,
    MAX_BUILDING_ID,
    VANILLA_MAX_BUILDING_ID,
    BuildingGun,
    BuildingRecord,
    VehicleInfo,
    suggest_free_building_id,
)
from map_editor.core.building_defs import power_energy_levels
from map_editor.ui.preview_cards import DETAIL_ROLE
from .interactions import SectorList


# Turret role badge size in the flak list; large enough for the game glyph to stay readable.
FLAK_ICON_SIZE = 30


class PowerLevelBars(QWidget):
    """Classic 4-bar Urban Assault power output indicator paired with ``Power``."""

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self._levels = 0
        self._power = 0
        self.setFixedSize(68, 22)
        self.setToolTip("Energy bars of a kraftwerk building on the map (0-4).")

    def set_power(self, power: int) -> None:
        self._power = int(power)
        self._levels = power_energy_levels(self._power)
        plus = "+" if self._levels >= 4 and self._power >= 200 else ""
        self.setToolTip(f"Power {self._power}: {self._levels}/4{plus} energy bars on the map (kraftwerk class only).")
        self.update()

    def paintEvent(self, event) -> None:
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        h = self.height()
        bar_w = 8.0
        gap = 3.0
        x0 = 4.0
        for idx in range(4):
            active = idx < self._levels
            bh = 6.0 + idx * 3.2
            bx = x0 + idx * (bar_w + gap)
            by = h - 3.0 - bh
            fill = QColor(255, 214, 60) if active else QColor(65, 72, 82, 160)
            border = QColor(255, 238, 140) if active else QColor(95, 104, 116)
            p.setPen(QPen(border, 1.0))
            p.setBrush(QBrush(fill))
            p.drawRoundedRect(QRectF(bx, by, bar_w, bh), 1.5, 1.5)
        p.setPen(QColor(225, 230, 238) if self._levels else QColor(145, 152, 164))
        label = f"{self._levels}+" if self._levels >= 4 and self._power >= 200 else f"{self._levels}"
        p.drawText(QRectF(x0 + 4 * (bar_w + gap) + 2, 0, 24, h),
                   Qt.AlignmentFlag.AlignVCenter | Qt.AlignmentFlag.AlignLeft,
                   label)
        p.end()


class _BriefingCoordSpinBox(CompactDoubleSpinBox):
    """Display-only integer formatting for briefing coordinates while preserving float precision."""

    def textFromValue(self, value: float) -> str:  # noqa: N802 - Qt override
        truncated = int(float(value))
        return "0" if truncated == 0 else str(truncated)


class _SoundSampleCombo(QComboBox):
    """Editable sound selector that emits ``previewRequested`` while browsing or typing."""

    previewRequested = Signal(str)

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.setEditable(True)
        self.setInsertPolicy(QComboBox.InsertPolicy.NoInsert)
        if self.lineEdit() is not None:
            self.lineEdit().setPlaceholderText("sounds/...")
            self.lineEdit().textEdited.connect(self._on_text_edited)
        self.highlighted.connect(self._on_index_highlighted)
        self.textActivated.connect(self._on_text_activated)

    def text(self) -> str:
        return self.currentText()

    def setText(self, value: str) -> None:
        with QSignalBlocker(self):
            idx = self.findText(value, Qt.MatchFlag.MatchExactly | Qt.MatchFlag.MatchCaseSensitive)
            if idx >= 0:
                self.setCurrentIndex(idx)
            else:
                self.setCurrentIndex(-1)
                self.setEditText(value)

    def set_sound_choices(self, samples: list[str]) -> None:
        cur = self.currentText()
        with QSignalBlocker(self):
            self.clear()
            self.addItem("")
            for sample in samples:
                self.addItem(sample)
            self.setText(cur)

    def _on_index_highlighted(self, index: int) -> None:
        if 0 <= index < self.count():
            sample = self.itemText(index).strip()
            if sample:
                self.previewRequested.emit(sample)

    def _on_text_activated(self, text: str) -> None:
        if text.strip():
            self.previewRequested.emit(text.strip())

    def _on_text_edited(self, text: str) -> None:
        cleaned = text.strip()
        if cleaned and cleaned.casefold().endswith(".wav"):
            self.previewRequested.emit(cleaned)


class BuildingBrowserWidget(QWidget):
    """Left-panel browser listing all ``new_building`` definitions with Set-textured zoomable cards."""

    buildingSelected = Signal(int)
    newRequested = Signal()
    duplicateRequested = Signal()
    deleteRequested = Signal()
    switchToSectorsRequested = Signal()

    def __init__(self, parent=None):
        super().__init__(parent)
        self._records: dict[int, BuildingRecord] = {}
        self._suppress = False

        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)

        top_row = QHBoxLayout()
        self.header = QLabel("Buildings")
        self.header.setWordWrap(True)
        top_row.addWidget(self.header, 1)
        self.sectors_btn = QPushButton("Sectors")
        self.sectors_btn.setToolTip("Switch the left browser to Sectors so you can inspect or edit sector cells.")
        self.sectors_btn.clicked.connect(self.switchToSectorsRequested)
        top_row.addWidget(self.sectors_btn)
        layout.addLayout(top_row)

        self.search = QLineEdit()
        self.search.setPlaceholderText("Search ID, name or class…")
        self.search.textChanged.connect(self._rebuild_list)
        layout.addWidget(self.search)

        self.class_filter = QComboBox()
        self.class_filter.addItems(("All classes", *BUILDING_MODELS))
        self.class_filter.currentIndexChanged.connect(self._rebuild_list)
        layout.addWidget(self.class_filter)

        self.list_widget = SectorList(large_text=False)
        use_standard_list_style(self.list_widget)
        self.list_widget.currentItemChanged.connect(self._on_current_changed)
        add_list_sort(layout, self.list_widget, label="Building", stretch=1)
        layout.addWidget(self.list_widget.zoom_controls())

        row = QHBoxLayout()
        self.new_btn = QPushButton("New")
        self.new_btn.clicked.connect(self.newRequested)
        row.addWidget(self.new_btn)
        self.dup_btn = QPushButton("Duplicate")
        self.dup_btn.clicked.connect(self.duplicateRequested)
        row.addWidget(self.dup_btn)
        self.del_btn = QPushButton("Delete")
        self.del_btn.clicked.connect(self.deleteRequested)
        row.addWidget(self.del_btn)
        layout.addLayout(row)

        self.counts = QLabel("0 buildings")
        self.counts.setWordWrap(True)
        layout.addWidget(self.counts)

    def set_buildings(self, records: dict[int, BuildingRecord], select_id: int | None = None) -> None:
        self._records = dict(records)
        self._rebuild_list(select_id=select_id)

    def current_building_id(self) -> int | None:
        item = self.list_widget.currentItem()
        if item is None:
            return None
        return item.data(Qt.ItemDataRole.UserRole)

    def select_building(self, building_id: int) -> None:
        self._suppress = True
        try:
            for i in range(self.list_widget.count()):
                item = self.list_widget.item(i)
                if item.data(Qt.ItemDataRole.UserRole) == building_id:
                    self.list_widget.setCurrentItem(item)
                    break
        finally:
            self._suppress = False

    def _rebuild_list(self, *_args, select_id: int | None = None) -> None:
        wanted = select_id if select_id is not None else self.current_building_id()
        query = self.search.text().strip().casefold()
        cls_filter = self.class_filter.currentText()
        self._suppress = True
        try:
            self.list_widget.clear()
            shown = 0
            for bid in sorted(self._records):
                rec = self._records[bid]
                if cls_filter != "All classes" and rec.model.casefold() != cls_filter:
                    continue
                if query:
                    hay = f"{bid} {rec.display_name} {rec.model} {rec.source} {rec.sector_file}".casefold()
                    if query not in hay:
                        continue
                label = f"{bid}: {rec.display_name}"
                if rec.sector_file:
                    label += "\n" + rec.sector_file   # an external sector shows its path under the name
                item = QListWidgetItem(label)
                if rec.sector_file:
                    norm = rec.sector_file.replace("\\", "/")
                    if "/" in norm:
                        folder, filename = norm.rsplit("/", 1)
                        detail = f"{folder}/\n{filename}"
                    else:
                        detail = norm
                    item.setData(DETAIL_ROLE, detail)
                item.setData(Qt.ItemDataRole.UserRole, bid)
                item.setToolTip(
                    f"Building {bid} ({rec.model or 'building'})\n"
                    f"Sector: {rec.sector_file or rec.sec_type}\n"
                    f"Flaks: {len(rec.guns)}\n"
                    f"Source: {rec.source or 'new'}"
                )
                self.list_widget.addItem(item)
                shown += 1
                if bid == wanted:
                    self.list_widget.setCurrentItem(item)
            if self.list_widget.currentItem() is None and self.list_widget.count() > 0:
                self.list_widget.setCurrentRow(0)
            self.counts.setText(f"{shown} / {len(self._records)} buildings")
        finally:
            self._suppress = False
        cur = self.current_building_id()
        if cur is not None:
            self.buildingSelected.emit(cur)

    def _on_current_changed(self, current: QListWidgetItem | None, _previous) -> None:
        if self._suppress or current is None:
            return
        bid = current.data(Qt.ItemDataRole.UserRole)
        if bid is not None:
            self.buildingSelected.emit(int(bid))


def _wrap_gizmo_box(gizmo: AxisMoveGizmo) -> QFrame:
    """Wrap an axis gizmo in a uniform, input-style filled box."""
    gizmo.setMinimumSize(0, 190)
    gizmo.setMaximumHeight(230)
    box = QFrame()
    box.setObjectName("gizmoBox")
    layout = QVBoxLayout(box)
    layout.setContentsMargins(4, 4, 4, 4)
    layout.addWidget(gizmo)
    return box


class BuildingEditorWidget(QWidget):
    """Complete parameter editor for ``new_building`` inside the Buildings tab."""

    recordChanged = Signal()
    revertRequested = Signal()
    flakSelectionChanged = Signal(int)
    flakPlacementToggled = Signal(bool)
    pfxSelectionChanged = Signal(bool)
    pfxPlacementToggled = Signal(bool)
    attackArcToggled = Signal(bool)

    def __init__(self, parent=None):
        super().__init__(parent)
        self._loading = False
        self._record: BuildingRecord | None = None
        self._used_records: dict[int, BuildingRecord] = {}
        self._scripts_dir: Path | None = None
        self._pfx_config: dict[str, str] = {}
        self._placing_pfx = False
        self._last_brief_preview_id: int | None = None
        self._vehicles: list[tuple[int, str, bool]] = []
        self._vehicle_catalog: dict[int, VehicleInfo] = {}
        self._sectors: list[tuple[int, str]] = []
        self._sector_library = None
        self._view_presets = None
        self._flak_limits_provider = None
        self._game_data_dir: Path | None = None
        self._tint_rgba: tuple[int, int, int, int] = WHITE_TINT
        self._sound_previewer = BuildingSoundPreviewer()

        root = QVBoxLayout(self)

        # Header & Revert
        self.title_label = QLabel("No building selected")
        font = self.title_label.font()
        font.setBold(True)
        self.title_label.setFont(font)
        self.title_label.setWordWrap(True)

        action_row = QHBoxLayout()
        action_row.addWidget(self.title_label, 1)
        self.revert_btn = QPushButton("Revert")
        self.revert_btn.setToolTip("Discard the unsaved changes of this building.")
        self.revert_btn.clicked.connect(self.revertRequested)
        action_row.addWidget(self.revert_btn)
        root.addLayout(action_row)

        # Mounted flaks / turrets (sbact_*): first, the most edited section
        flak_box = QGroupBox("Flaks")
        flak_box.setToolTip("sbact_*: turret vehicles mounted on the building.")
        flak_layout = QVBoxLayout(flak_box)

        self.flak_list = QListWidget()
        self.flak_list.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection)
        self.flak_list.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.flak_list.customContextMenuRequested.connect(self._on_flak_list_context_menu)
        self.flak_list.setMaximumHeight(140)
        self.flak_list.setIconSize(QSize(FLAK_ICON_SIZE, FLAK_ICON_SIZE))
        self.flak_list.currentRowChanged.connect(self._on_flak_selected)
        self.flak_list.itemSelectionChanged.connect(self._on_flak_multi_selection_changed)
        flak_layout.addWidget(self.flak_list)

        flak_btns = QHBoxLayout()
        self.add_flak_btn = QPushButton("Add")
        self.add_flak_btn.setToolTip("Pick a turret in the 3D browser, then click in the 3D view to place it.")
        self.add_flak_btn.clicked.connect(self._open_add_flak_dialog)
        flak_btns.addWidget(self.add_flak_btn)
        self.dup_flak_btn = QPushButton("Duplicate")
        self.dup_flak_btn.setToolTip("Copy the selected turrets, then click in the 3D view to place them.")
        self.dup_flak_btn.clicked.connect(self._duplicate_flak)
        flak_btns.addWidget(self.dup_flak_btn)
        self.rem_flak_btn = QPushButton("Remove")
        self.rem_flak_btn.clicked.connect(self.remove_selected_flak)
        flak_btns.addWidget(self.rem_flak_btn)
        self.replace_flak_btn = QPushButton("Replace")
        self.replace_flak_btn.setToolTip("Pick another turret in the 3D browser for the selected mounts.")
        self.replace_flak_btn.clicked.connect(self._replace_flak)
        flak_btns.addWidget(self.replace_flak_btn)
        # Add and Duplicate hand the new turret to the pointer as a grey ghost until a click.
        self._placing_flak = False
        flak_layout.addLayout(flak_btns)

        flak_form = QFormLayout()
        self.flak_vehicle_combo = SectorPickerCombo(self._on_turret_combo_clicked)
        self.flak_vehicle_combo.currentIndexChanged.connect(self._flak_fields_changed)
        flak_form.addRow("Turret", self.flak_vehicle_combo)

        pos_row = QHBoxLayout()
        self.flak_pos = [self._coord_spin(-2000.0, 2000.0, 10.0) for _ in range(3)]
        for axis, spin in zip(("X", "Y", "Z"), self.flak_pos):
            pos_row.addWidget(QLabel(axis))
            pos_row.addWidget(spin, 1)
            spin.valueChanged.connect(self._flak_fields_changed)
        position_label = QLabel("Position")
        position_label.setToolTip("sbact_pos: offset from the sector center. Negative Y is up.")
        flak_form.addRow(position_label, pos_row)

        dir_row = QHBoxLayout()
        self.flak_dir = [self._coord_spin(-10.0, 10.0, 0.25) for _ in range(3)]
        for axis, spin in zip(("X", "Y", "Z"), self.flak_dir):
            dir_row.addWidget(QLabel(axis))
            dir_row.addWidget(spin, 1)
            spin.valueChanged.connect(self._flak_fields_changed)
        facing_label = QLabel("Facing")
        facing_label.setToolTip("sbact_dir: direction the turret faces at rest.")
        flak_form.addRow(facing_label, dir_row)

        self.flak_dir_slider = GunDirectionSlider()
        self.flak_dir_slider.changed.connect(self._set_flak_dir_xz)
        rotate_label = QLabel("Rotate:")
        rotate_label.setToolTip("Turns the resting facing on the ground plane in 45 deg steps.")
        self.flak_dir_slider.setToolTip(rotate_label.toolTip())
        flak_form.addRow(rotate_label, self.flak_dir_slider)
        flak_layout.addLayout(flak_form)

        self.flak_gizmo = AxisMoveGizmo(include_diagonals=True)
        # The sector view keeps UA's left-handed screen: mirror X so arrows match it.
        self.flak_gizmo.set_mirrored(True)
        self.flak_gizmo.directionTriggered.connect(self._nudge_selected_flak)
        flak_layout.addWidget(_wrap_gizmo_box(self.flak_gizmo))

        gizmo_row = QHBoxLayout()
        step_label = QLabel("Step")
        step_label.setToolTip("Distance of one gizmo click.")
        gizmo_row.addWidget(step_label)
        self.step_slider = QSlider(Qt.Orientation.Horizontal)
        self.step_slider.setRange(1, 200)
        self.step_slider.setValue(10)
        self.step_slider.setToolTip(step_label.toolTip())
        gizmo_row.addWidget(self.step_slider, 1)
        self.gizmo_step = CompactDoubleSpinBox()
        self.gizmo_step.setRange(1.0, 200.0)
        self.gizmo_step.setValue(10.0)
        self.gizmo_step.setSingleStep(5.0)
        self.gizmo_step.setMinimumWidth(78)
        self.gizmo_step.setToolTip(step_label.toolTip())
        gizmo_row.addWidget(self.gizmo_step)
        self.step_slider.valueChanged.connect(self._on_step_slider_changed)
        self.gizmo_step.valueChanged.connect(self._on_step_spin_changed)
        flak_layout.addLayout(gizmo_row)

        self.show_arc_check = QCheckBox("Show Turret Limits")
        self.show_arc_check.setToolTip("Show the turret limits (gun_side_angle, gun_up_angle, gun_down_angle).")
        self.show_arc_check.setChecked(True)
        self.show_arc_check.toggled.connect(self.attackArcToggled)
        flak_layout.addWidget(self.show_arc_check)
        # Right-click menu toggles: Show Turret Limits mirrors the checkbox, Show Flaks
        # hides every turret model and marker of the preview.
        self.show_arc_action = QAction("Show Turret Limits", self)
        self.show_arc_action.setCheckable(True)
        self.show_arc_action.setChecked(True)
        self.show_arc_action.toggled.connect(self.show_arc_check.setChecked)
        self.show_arc_check.toggled.connect(self.show_arc_action.setChecked)
        self.show_flaks_action = QAction("Show Flaks", self)
        self.show_flaks_action.setCheckable(True)
        self.show_flaks_action.setChecked(True)
        self.show_flaks_action.toggled.connect(self.attackArcToggled)
        root.addWidget(flak_box)

        # Terrain / Sector (Active button removed; SET sector opens SectorPreviewDialog)
        sec_box = QGroupBox("Sector")
        sec_box.setToolTip("sec_type: the SET sector drawn for this building, or an external .sector file.")
        sec_form = QFormLayout(sec_box)
        self.sec_type_combo = SectorPickerCombo(self._open_set_sector_preview)
        self.sec_type_combo.setToolTip("Click to open the SET Sector 3D preview browser.")
        self.sec_type_combo.currentIndexChanged.connect(self._emit_changed)
        sec_form.addRow("SET sector", self.sec_type_combo)

        ext_row = QHBoxLayout()
        self.sector_file_edit = QLineEdit()
        self.sector_file_edit.setPlaceholderText("Data/Models/Sectors/.../*.sector")
        self.sector_file_edit.setToolTip("Optional external sector; it replaces the SET sector (sector 0 if it cannot load).")
        self.sector_file_edit.textChanged.connect(self._on_sector_file_changed)
        self.sector_file_edit.textChanged.connect(self._emit_changed)
        ext_row.addWidget(self.sector_file_edit, 1)
        self.browse_sector_btn = QPushButton("Browse")
        self.browse_sector_btn.clicked.connect(self._browse_sector_file)
        ext_row.addWidget(self.browse_sector_btn)
        sec_form.addRow("External", ext_row)
        root.addWidget(sec_box)

        # Identity & cost
        id_box = QGroupBox("Identity")
        id_form = QFormLayout(id_box)
        id_row = QHBoxLayout()
        self.id_spin = QSpinBox()
        self.id_spin.setRange(0, MAX_BUILDING_ID)
        self.id_spin.valueChanged.connect(self._on_id_changed)
        if self.id_spin.lineEdit() is not None:
            self.id_spin.lineEdit().textChanged.connect(self._on_id_text_changed)
        self.use_free_btn = QPushButton("Use Free Slot")
        self.use_free_btn.setToolTip("Apply the suggested free building slot ID")
        self.use_free_btn.clicked.connect(self._apply_suggested_id)
        self.use_free_btn.hide()
        # Narrow box (up to 4 digits): the rest of the row shows the script file the slots come from.
        self.id_spin.setFixedWidth(self.id_spin.fontMetrics().horizontalAdvance("0000") + 48)
        self.id_source_label = QLabel()
        self.id_source_label.setWordWrap(True)
        self.id_source_label.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        id_row.addWidget(self.id_spin)
        id_row.addWidget(self.use_free_btn)
        id_row.addWidget(self.id_source_label, 1)
        id_form.addRow("Building ID", id_row)

        self.id_status_label = QLabel()
        self.id_status_label.setWordWrap(True)
        self.id_status_label.hide()
        id_form.addRow("", self.id_status_label)

        self.name_edit = QLineEdit()
        self.name_edit.textChanged.connect(self._emit_changed)
        id_form.addRow("Name", self.name_edit)

        self.model_combo = QComboBox()
        self.model_combo.addItems(BUILDING_MODELS)
        self.model_combo.currentTextChanged.connect(self._emit_changed)
        id_form.addRow("Class (model)", self.model_combo)

        type_icon_row = QHBoxLayout()
        self.type_icon_preview = QLabel()
        self.type_icon_preview.setFixedSize(26, 26)
        self.type_icon_preview.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.type_icon_preview.setFrameShape(QFrame.Shape.StyledPanel)
        type_icon_row.addWidget(self.type_icon_preview)
        self.type_icon_edit = QLineEdit()
        self.type_icon_edit.setPlaceholderText("P, R, F, U+2605")
        self.type_icon_edit.textChanged.connect(self._on_type_icon_text_changed)
        type_icon_row.addWidget(self.type_icon_edit, 1)
        self.type_icon_browse_btn = QPushButton("Browse")
        self.type_icon_browse_btn.setToolTip("Browse H_FINDER unit/building icons.")
        self.type_icon_browse_btn.clicked.connect(self._browse_type_icon)
        type_icon_row.addWidget(self.type_icon_browse_btn)
        id_form.addRow("Type icon", type_icon_row)

        self.prod_cost_spin = QSpinBox()
        self.prod_cost_spin.setRange(0, 1_000_000)
        self.prod_cost_spin.setSpecialValueText("Vanilla (Energy / 100)")
        self.prod_cost_spin.valueChanged.connect(self._emit_changed)
        id_form.addRow("Production cost", self.prod_cost_spin)

        self.upgrade_cost_spin = QSpinBox()
        self.upgrade_cost_spin.setRange(-1, 1_000_000_000)
        self.upgrade_cost_spin.setSpecialValueText("Formula (25 x Score²)")
        self.upgrade_cost_spin.valueChanged.connect(self._emit_changed)
        id_form.addRow("Upgrade cost", self.upgrade_cost_spin)

        self.max_placements_spin = QSpinBox()
        self.max_placements_spin.setRange(0, 999)
        self.max_placements_spin.setSpecialValueText("No limit")
        self.max_placements_spin.valueChanged.connect(self._emit_changed)
        id_form.addRow("Max placements", self.max_placements_spin)

        self.build_time_spin = CompactDoubleSpinBox()
        self.build_time_spin.setRange(-0.5, 100.0)
        self.build_time_spin.setDecimals(2)
        self.build_time_spin.setSingleStep(0.5)
        self.build_time_spin.setSpecialValueText("Vanilla")
        self.build_time_spin.setSuffix(" s")
        self.build_time_spin.valueChanged.connect(self._on_build_time_changed)
        id_form.addRow("Building time", self.build_time_spin)

        self.desc_edit = QPlainTextEdit()
        self.desc_edit.setMinimumHeight(76)
        self.desc_edit.setMaximumHeight(110)
        self.desc_edit.setPlaceholderText("Optional Database description.")
        self.desc_edit.setToolTip("Optional Database description.")
        self.desc_edit.textChanged.connect(self._emit_changed)
        id_form.addRow("Description", self.desc_edit)

        root.addWidget(id_box)

        # Stats
        stats_box = QGroupBox("Stats")
        stats_form = QFormLayout(stats_box)
        self.energy_spin = QSpinBox()
        self.energy_spin.setRange(0, 10_000_000)
        self.energy_spin.setSingleStep(1000)
        self.energy_spin.valueChanged.connect(self._emit_changed)
        stats_form.addRow("Energy (HP)", self.energy_spin)

        power_row = QHBoxLayout()
        self.power_spin = QSpinBox()
        self.power_spin.setRange(0, 1_000_000)
        self.power_spin.setSingleStep(10)
        self.power_spin.valueChanged.connect(self._on_power_changed)
        self.power_bars = PowerLevelBars()
        power_row.addWidget(self.power_spin, 1)
        power_row.addWidget(self.power_bars)
        stats_form.addRow("Power", power_row)

        shield_row = QHBoxLayout()
        self.shield_slider = QSlider(Qt.Orientation.Horizontal)
        self.shield_slider.setRange(0, 100)
        self.shield_slider.setValue(0)
        self.shield_slider.valueChanged.connect(self._on_shield_slider_changed)
        self.shield_spin = QSpinBox()
        self.shield_spin.setRange(-1, 100)
        self.shield_spin.setSpecialValueText("Unset")
        self.shield_spin.setSuffix(" %")
        self.shield_spin.valueChanged.connect(self._on_shield_spin_changed)
        shield_row.addWidget(self.shield_slider, 1)
        shield_row.addWidget(self.shield_spin)
        stats_form.addRow("Shield", shield_row)

        radar_row = QHBoxLayout()
        self.radar_slider = QSlider(Qt.Orientation.Horizontal)
        self.radar_slider.setRange(0, 100)
        self.radar_slider.setValue(0)
        self.radar_slider.valueChanged.connect(self._on_radar_slider_changed)
        self.radar_spin = QSpinBox()
        self.radar_spin.setRange(-1, 1_000_000)
        self.radar_spin.setSpecialValueText("Unset")
        self.radar_spin.valueChanged.connect(self._on_radar_spin_changed)
        radar_row.addWidget(self.radar_slider, 1)
        radar_row.addWidget(self.radar_spin)
        stats_form.addRow("Radar radius", radar_row)
        root.addWidget(stats_box)

        # Appearance (Tint Color Picker + Swatch & particle_fx_*)
        app_box = QGroupBox("Appearance")
        app_form = QFormLayout(app_box)
        tint_row = QHBoxLayout()
        self.tint_pick_btn = QPushButton("Pick Color")
        self.tint_pick_btn.clicked.connect(self._pick_tint)
        tint_row.addWidget(self.tint_pick_btn)
        self.tint_swatch = QLabel()
        self.tint_swatch.setFixedSize(28, 22)
        self.tint_swatch.setFrameShape(QFrame.Shape.Box)
        tint_row.addWidget(self.tint_swatch)
        self.tint_text_label = QLabel("255, 255, 255, 255")
        tint_row.addWidget(self.tint_text_label, 1)
        self.tint_reset_btn = QPushButton("Reset")
        self.tint_reset_btn.clicked.connect(self._reset_tint)
        tint_row.addWidget(self.tint_reset_btn)
        app_form.addRow("Tint", tint_row)
        self._refresh_tint_swatch()

        self.pfx_list = QListWidget()
        self.pfx_list.setMaximumHeight(68)
        self.pfx_list.currentRowChanged.connect(self._on_pfx_selected)
        app_form.addRow("Particle FX", self.pfx_list)

        pfx_btns = QHBoxLayout()
        self.add_pfx_btn = QPushButton("Add")
        self.add_pfx_btn.setToolTip("Pick a Particle FX preset in the live preview catalog, then click in 3D view to place it.")
        self.add_pfx_btn.clicked.connect(self._open_add_pfx_dialog)
        pfx_btns.addWidget(self.add_pfx_btn)
        self.replace_pfx_btn = QPushButton("Replace")
        self.replace_pfx_btn.setToolTip("Pick another Particle FX preset keeping the current position.")
        self.replace_pfx_btn.clicked.connect(self._replace_pfx)
        pfx_btns.addWidget(self.replace_pfx_btn)
        self.rem_pfx_btn = QPushButton("Remove")
        self.rem_pfx_btn.setToolTip("Remove particle_fx_* from this building.")
        self.rem_pfx_btn.clicked.connect(self._remove_pfx)
        pfx_btns.addWidget(self.rem_pfx_btn)
        app_form.addRow("", pfx_btns)

        self.pfx_mode_combo = QComboBox()
        self.pfx_mode_combo.addItems(["rise", "periodic", "persistent"])
        self.pfx_mode_combo.currentTextChanged.connect(self._pfx_fields_changed)
        app_form.addRow("FX Mode", self.pfx_mode_combo)

        pfx_pos_row = QHBoxLayout()
        self.pfx_pos = [self._coord_spin(-2000.0, 2000.0, 10.0) for _ in range(3)]
        for axis, spin in zip(("X", "Y", "Z"), self.pfx_pos):
            pfx_pos_row.addWidget(QLabel(axis))
            pfx_pos_row.addWidget(spin, 1)
            spin.valueChanged.connect(self._pfx_fields_changed)
        app_form.addRow("FX Position", pfx_pos_row)

        pfx_tune_row = QHBoxLayout()
        self.pfx_size_edit = QLineEdit()
        self.pfx_size_edit.setPlaceholderText("size (e.g. 35~55)")
        self.pfx_size_edit.textChanged.connect(self._pfx_fields_changed)
        self.pfx_dur_edit = QLineEdit()
        self.pfx_dur_edit.setPlaceholderText("duration (ms)")
        self.pfx_dur_edit.textChanged.connect(self._pfx_fields_changed)
        self.pfx_tint_btn = QPushButton("FX Tint")
        self.pfx_tint_btn.clicked.connect(self._pick_pfx_tint)
        pfx_tune_row.addWidget(self.pfx_size_edit, 1)
        pfx_tune_row.addWidget(self.pfx_dur_edit, 1)
        pfx_tune_row.addWidget(self.pfx_tint_btn)
        app_form.addRow("FX Size / Dur", pfx_tune_row)

        self.pfx_edit = QPlainTextEdit()
        self.pfx_edit.setMaximumHeight(74)
        self.pfx_edit.setPlaceholderText("particle_fx_<key> = <value>")
        self.pfx_edit.textChanged.connect(self._on_pfx_raw_changed)
        app_form.addRow("particle_fx_*", self.pfx_edit)

        self.pfx_gizmo = AxisMoveGizmo(include_diagonals=True)
        self.pfx_gizmo.set_mirrored(True)
        self.pfx_gizmo.directionTriggered.connect(self._nudge_pfx)
        app_form.addRow(QLabel("FX Move"))
        app_form.addRow(_wrap_gizmo_box(self.pfx_gizmo))

        pfx_step_row = QHBoxLayout()
        pfx_step_label = QLabel("Step")
        pfx_step_label.setToolTip("Distance of one FX Move gizmo click.")
        pfx_step_row.addWidget(pfx_step_label)
        self.pfx_step_slider = QSlider(Qt.Orientation.Horizontal)
        self.pfx_step_slider.setRange(1, 200)
        self.pfx_step_slider.setValue(10)
        self.pfx_step_slider.setToolTip(pfx_step_label.toolTip())
        pfx_step_row.addWidget(self.pfx_step_slider, 1)
        self.pfx_gizmo_step = CompactDoubleSpinBox()
        self.pfx_gizmo_step.setRange(1.0, 200.0)
        self.pfx_gizmo_step.setValue(10.0)
        self.pfx_gizmo_step.setSingleStep(5.0)
        self.pfx_gizmo_step.setMinimumWidth(78)
        self.pfx_gizmo_step.setToolTip(pfx_step_label.toolTip())
        pfx_step_row.addWidget(self.pfx_gizmo_step)
        self.pfx_step_slider.valueChanged.connect(self._on_pfx_step_slider_changed)
        self.pfx_gizmo_step.valueChanged.connect(self._on_pfx_step_spin_changed)
        app_form.addRow(pfx_step_row)
        root.addWidget(app_box)

        # Briefing (read-only summary; editable only via Edit Briefing dialog)
        brief_box = QGroupBox("Briefing")
        brief_form = QFormLayout(brief_box)
        self.brief_size_spin = CompactDoubleSpinBox()
        self.brief_size_spin.setRange(0.0, 10000.0)
        self.brief_size_spin.setSpecialValueText("Classic (100)")
        self.brief_size_spin.setReadOnly(True)
        self.brief_size_spin.setButtonSymbols(QAbstractSpinBox.ButtonSymbols.NoButtons)
        self.brief_size_spin.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        brief_form.addRow("briefing_size", self.brief_size_spin)

        bxyz_row = QHBoxLayout()
        self.brief_xyz = [_BriefingCoordSpinBox() for _ in range(3)]
        for axis, spin in zip(("X", "Y", "Z"), self.brief_xyz):
            spin.setRange(-100000.0, 100000.0)
            spin.setDecimals(2)
            spin.setSingleStep(10.0)
            spin.setMinimumWidth(56)
            spin.setReadOnly(True)
            spin.setButtonSymbols(QAbstractSpinBox.ButtonSymbols.NoButtons)
            spin.setFocusPolicy(Qt.FocusPolicy.NoFocus)
            bxyz_row.addWidget(QLabel(axis))
            bxyz_row.addWidget(spin)
        brief_form.addRow("briefing_xyz", bxyz_row)

        self.brief_dialog_btn = QPushButton("Edit Briefing")
        self.brief_dialog_btn.setToolTip("Open Briefing Preview & Framing to edit briefing_size and briefing_xyz.")
        self.brief_dialog_btn.clicked.connect(self._open_briefing_dialog)
        brief_form.addRow(self.brief_dialog_btn)

        self.brief_preview_label = QLabel()
        self.brief_preview_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.brief_preview_label.setFrameShape(QFrame.Shape.StyledPanel)
        self.brief_preview_label.setMinimumHeight(200)
        self.brief_preview_label.setMaximumHeight(280)
        self.brief_preview_label.hide()
        brief_form.addRow(self.brief_preview_label)
        root.addWidget(brief_box)

        # Sounds & construction effects
        snd_box = QGroupBox("Sounds & genesis")
        snd_form = QFormLayout(snd_box)
        norm_row = QHBoxLayout()
        self.snd_norm_sample = _SoundSampleCombo()
        self.snd_norm_sample.editTextChanged.connect(self._emit_changed)
        self.snd_norm_sample.previewRequested.connect(self._preview_normal_sound)
        norm_row.addWidget(self.snd_norm_sample, 1)
        self.snd_norm_play_btn = QPushButton("Play")
        self.snd_norm_play_btn.clicked.connect(lambda: self._preview_normal_sound(self.snd_norm_sample.text()))
        norm_row.addWidget(self.snd_norm_play_btn)
        snd_form.addRow("snd_normal_sample", norm_row)

        self.snd_norm_vol = QSpinBox()
        self.snd_norm_vol.setRange(-1, 255)
        self.snd_norm_vol.setSpecialValueText("Unset")
        self.snd_norm_vol.valueChanged.connect(self._emit_changed)
        snd_form.addRow("snd_normal_volume", self.snd_norm_vol)

        self.snd_norm_pitch = QLineEdit()
        self.snd_norm_pitch.setPlaceholderText("0 or min~max")
        self.snd_norm_pitch.textChanged.connect(self._emit_changed)
        snd_form.addRow("snd_normal_pitch", self.snd_norm_pitch)

        self.snd_norm_fade = QLineEdit()
        self.snd_norm_fade.setPlaceholderText("in|out (ms)")
        self.snd_norm_fade.textChanged.connect(self._emit_changed)
        snd_form.addRow("snd_normal_fade_inout", self.snd_norm_fade)

        gen_row = QHBoxLayout()
        self.snd_gen_sample = _SoundSampleCombo()
        self.snd_gen_sample.editTextChanged.connect(self._emit_changed)
        self.snd_gen_sample.previewRequested.connect(self._preview_genesis_sound)
        gen_row.addWidget(self.snd_gen_sample, 1)
        self.snd_gen_play_btn = QPushButton("Play")
        self.snd_gen_play_btn.clicked.connect(lambda: self._preview_genesis_sound(self.snd_gen_sample.text()))
        gen_row.addWidget(self.snd_gen_play_btn)
        snd_form.addRow("snd_genesis_sample", gen_row)

        self.snd_gen_vol = QSpinBox()
        self.snd_gen_vol.setRange(-1, 255)
        self.snd_gen_vol.setSpecialValueText("Unset")
        self.snd_gen_vol.valueChanged.connect(self._emit_changed)
        snd_form.addRow("snd_genesis_volume", self.snd_gen_vol)

        self.snd_gen_pitch = QLineEdit()
        self.snd_gen_pitch.setPlaceholderText("0, min~max or auto")
        self.snd_gen_pitch.textChanged.connect(self._emit_changed)
        snd_form.addRow("snd_genesis_pitch", self.snd_gen_pitch)

        self.snd_gen_fade = QLineEdit()
        self.snd_gen_fade.setPlaceholderText("in|out (ms)")
        self.snd_gen_fade.textChanged.connect(self._emit_changed)
        snd_form.addRow("snd_genesis_fade_inout", self.snd_gen_fade)

        self.pal_slot = QSpinBox()
        self.pal_slot.setRange(0, 32)
        self.pal_slot.setSpecialValueText("Off")
        self.pal_slot.valueChanged.connect(self._emit_changed)
        snd_form.addRow("pal_genesis_slot", self.pal_slot)

        pal_mags = QHBoxLayout()
        self.pal_mag0 = self._coord_spin(-10.0, 10.0, 0.05)
        self.pal_mag1 = self._coord_spin(-10.0, 10.0, 0.05)
        self.pal_mag0.valueChanged.connect(self._emit_changed)
        self.pal_mag1.valueChanged.connect(self._emit_changed)
        pal_mags.addWidget(QLabel("mag0"))
        pal_mags.addWidget(self.pal_mag0)
        pal_mags.addWidget(QLabel("mag1"))
        pal_mags.addWidget(self.pal_mag1)
        snd_form.addRow("pal_genesis_mag", pal_mags)

        self.pal_fade = QLineEdit()
        self.pal_fade.setPlaceholderText("in|out (ms)")
        self.pal_fade.textChanged.connect(self._emit_changed)
        snd_form.addRow("pal_genesis_fade_inout", self.pal_fade)

        shk_mags = QHBoxLayout()
        self.shk_mag0 = self._coord_spin(-10.0, 10.0, 0.05)
        self.shk_mag1 = self._coord_spin(-10.0, 10.0, 0.05)
        self.shk_mag0.valueChanged.connect(self._emit_changed)
        self.shk_mag1.valueChanged.connect(self._emit_changed)
        shk_mags.addWidget(QLabel("mag0"))
        shk_mags.addWidget(self.shk_mag0)
        shk_mags.addWidget(QLabel("mag1"))
        shk_mags.addWidget(self.shk_mag1)
        snd_form.addRow("shk_genesis_mag", shk_mags)

        self.shk_fade = QLineEdit()
        self.shk_fade.setPlaceholderText("in|out (ms)")
        self.shk_fade.textChanged.connect(self._emit_changed)
        snd_form.addRow("shk_genesis_fade_inout", self.shk_fade)
        root.addWidget(snd_box)
        root.addStretch()
        self._apply_compat_tooltips()

    def _apply_compat_tooltips(self) -> None:
        """Say on every field whether the key is vanilla or needs OpenNeoUA (Parameter Guide markers)."""
        vanilla, extended, new = "Vanilla key.", "Vanilla key, extended by OpenNeoUA", "OpenNeoUA only: not a vanilla key."
        rows = (
            ((self.flak_vehicle_combo,), "sbact_vehicle: turret vehicle (model = gun). Click to open the 3D turret browser. Roles other than flak/MG need OpenNeoUA.", vanilla),
            ((*self.flak_pos,), "sbact_pos: offset from the sector center. Negative Y is up.", vanilla),
            ((*self.flak_dir,), "sbact_dir: direction the turret faces at rest.", vanilla),
            ((self.sec_type_combo,), "sec_type: the SET sector of the building. Click to open the 3D sector preview.", vanilla),
            ((self.sector_file_edit, self.browse_sector_btn),
             "External .sector, saved as sec_type = file; it replaces the SET sector. Vanilla cannot read it.", new),
            ((self.id_spin,), f"new_building ID, 0-{MAX_BUILDING_ID}; 0 cannot be placed on a map.",
             f"{extended}: vanilla stops at {VANILLA_MAX_BUILDING_ID}."),
            ((self.name_edit,), "name: underscores show as spaces.", vanilla),
            ((self.model_combo,), "model: building, sector (alias of building, for .sector files), kraftwerk (power station), radar or defcenter.", vanilla),
            ((self.type_icon_edit, self.type_icon_browse_btn),
             "type_icon: H_FINDER glyph key.", f"{extended}: U+XXXX keys and the OpenNeoUA icon page."),
            ((self.prod_cost_spin,), "production_cost: Genesis price; 0 keeps the vanilla price (Energy / 100).", new),
            ((self.upgrade_cost_spin,), "upgrade_cost: Workshop Plasma cost of level 1 (level n costs n times); Formula = 25 x Score squared.", new),
            ((self.max_placements_spin,), "max_placements: player placements per mission; No limit = vanilla.", new),
            ((self.build_time_spin,), "building_time: construction time in seconds (0-100).", new),
            ((self.desc_edit,), "building_description: Database description.", new),
            ((self.energy_spin,), "energy: hit points (and vanilla price).", vanilla),
            ((self.power_spin,), "power: energy supplied; kraftwerk buildings show 0-4 energy bars.", vanilla),
            ((self.shield_slider, self.shield_spin), "shield: armor 0-100 %.", vanilla),
            ((self.radar_slider, self.radar_spin), "radar: revealed radius in sectors.", vanilla),
            ((self.tint_pick_btn, self.tint_reset_btn), "tint: RGBA tint of the building.", new),
            ((self.pfx_edit,), "particle_fx_*: building particles.", new),
            ((self.brief_size_spin, *self.brief_xyz, self.brief_dialog_btn), "briefing_size / briefing_xyz: briefing framing.", new),
            ((self.snd_norm_sample, self.snd_norm_vol), "snd_normal_*: looping building sound.", vanilla),
            ((self.snd_norm_pitch,), "snd_normal_pitch: fixed pitch.", f"{extended}: min~max ranges."),
            ((self.snd_norm_fade, self.snd_gen_sample, self.snd_gen_vol, self.snd_gen_pitch, self.snd_gen_fade,
              self.pal_slot, self.pal_mag0, self.pal_mag1, self.pal_fade, self.shk_mag0, self.shk_mag1, self.shk_fade),
             "Fades and construction (genesis) sound, palette and shake.", new),
        )
        for widgets, text, compat in rows:
            for widget in widgets:
                widget.setToolTip(f"{text}\n{compat}")

    @staticmethod
    def _coord_spin(lo: float, hi: float, step: float) -> QDoubleSpinBox:
        sp = CompactDoubleSpinBox()
        sp.setRange(lo, hi)
        sp.setDecimals(2)
        sp.setSingleStep(step)
        # Three per row: let them shrink so the row label stays readable in a narrow panel.
        sp.setMinimumWidth(56)
        return sp

    def set_game_data_dir(self, path: Path | None) -> None:
        self._game_data_dir = Path(path) if path is not None else None
        self._sound_previewer.set_game_data_dir(self._game_data_dir)
        samples = [rel for rel, _abs in scan_game_sounds(self._game_data_dir)]
        self.snd_norm_sample.set_sound_choices(samples)
        self.snd_gen_sample.set_sound_choices(samples)
        self._refresh_type_icon_preview()

    def set_sector_library(self, library) -> None:
        self._sector_library = library

    def set_vehicle_catalog(self, catalog: dict[int, VehicleInfo]) -> None:
        self._vehicle_catalog = dict(catalog)
        if self._record is not None:
            for row in range(self.flak_list.count()):
                self._update_flak_row_text(row)

    def set_view_presets(self, provider) -> None:
        """``provider()`` gives ``(names, current, pick)`` of the window's View presets."""
        self._view_presets = provider

    def set_flak_limits_provider(self, provider) -> None:
        self._flak_limits_provider = provider

    def set_used_records(self, records: dict[int, BuildingRecord]) -> None:
        self._used_records = dict(records)
        self._refresh_id_source()
        self._validate_id()

    def set_scripts_dir(self, path: Path | None) -> None:
        self._scripts_dir = Path(path) if path is not None else None
        self._refresh_id_source()

    def _refresh_id_source(self) -> None:
        """Show, from Data, the script file(s) the used building slots are read from."""
        sources = sorted({rec.source.replace("\\", "/") for rec in self._used_records.values() if rec.source},
                         key=str.casefold)
        scripts_dir = self._scripts_dir
        base = Path(scripts_dir.parent.name, scripts_dir.name) if scripts_dir else Path("Data", "Scripts")
        self.id_source_label.setText("\n".join((base / Path(src)).as_posix() for src in sources))
        self.id_source_label.setToolTip(
            "\n".join(str(scripts_dir / Path(src)) for src in sources) if scripts_dir else "")

    def sync_audio_control(self, gain: float, muted: bool) -> None:
        self._sound_previewer.sync_audio_control(gain, muted)

    def set_sector_choices(self, sectors: list[tuple[int, str]]) -> None:
        self._sectors = [(int(num), str(label)) for num, label in sectors]
        self._loading = True
        try:
            cur = self.sec_type_combo.currentData()
            self.sec_type_combo.clear()
            for num, label in self._sectors:
                self.sec_type_combo.addItem(sector_label(num, label), num)
            if cur is not None:
                idx = self.sec_type_combo.findData(cur)
                if idx >= 0:
                    self.sec_type_combo.setCurrentIndex(idx)
        finally:
            self._loading = False

    def sector_choices(self) -> list[tuple[int, str]]:
        return list(self._sectors)

    def set_vehicle_choices(self, vehicles: list[tuple[int, str, bool]]) -> None:
        self._vehicles = list(vehicles)
        self._loading = True
        try:
            cur = self.flak_vehicle_combo.currentData()
            self.flak_vehicle_combo.clear()
            for vid, name, is_gun in self._vehicles:
                tag = "[Gun] " if is_gun else ""
                self.flak_vehicle_combo.addItem(f"{tag}{vid}: {name}", vid)
            if cur is not None:
                idx = self.flak_vehicle_combo.findData(cur)
                if idx >= 0:
                    self.flak_vehicle_combo.setCurrentIndex(idx)
        finally:
            self._loading = False

    def load_record(self, record: BuildingRecord | None) -> None:
        self._loading = True
        self._record = deepcopy(record) if record is not None else None
        try:
            enabled = self._record is not None
            self.setEnabled(enabled)
            if not enabled:
                self.title_label.setText("No building selected")
                self.title_label.setToolTip("")
                self.flak_list.clear()
                self._pfx_config = {}
                self._rebuild_pfx_ui(select=False)
                self.power_bars.set_power(0)
                self._last_brief_preview_id = None
                self.brief_preview_label.clear()
                self.brief_preview_label.hide()
                self._validate_id()
                return
            rec = self._record
            if self._last_brief_preview_id != rec.id:
                self._last_brief_preview_id = None
                self.brief_preview_label.clear()
                self.brief_preview_label.hide()
            self.title_label.setText(f"{rec.id} · {rec.display_name}")
            self.title_label.setToolTip(f"Script: {rec.source or 'unsaved'}")
            self.id_spin.setValue(rec.id)
            self._validate_id(rec.id)
            self.name_edit.setText(rec.display_name)
            idx = self.model_combo.findText(rec.model, Qt.MatchFlag.MatchFixedString)
            self.model_combo.setCurrentIndex(idx if idx >= 0 else 0)
            s_idx = self.sec_type_combo.findData(rec.sec_type)
            if s_idx >= 0:
                self.sec_type_combo.setCurrentIndex(s_idx)
            self.sector_file_edit.setText(rec.sector_file)
            self.type_icon_edit.setText(rec.type_icon)
            self._refresh_type_icon_preview()
            self.prod_cost_spin.setValue(rec.production_cost)
            self.upgrade_cost_spin.setValue(rec.upgrade_cost if rec.upgrade_cost >= 0 else -1)
            self.max_placements_spin.setValue(rec.max_placements)
            self.build_time_spin.setValue(-0.5 if rec.building_time is None else max(0.0, rec.building_time))
            self.desc_edit.setPlainText(rec.building_description)
            self.energy_spin.setValue(rec.energy)
            self.power_spin.setValue(rec.power)
            self.power_bars.set_power(rec.power)
            self.shield_spin.setValue(rec.shield)
            with QSignalBlocker(self.shield_slider):
                self.shield_slider.setValue(max(0, rec.shield))
            self.radar_spin.setValue(rec.radar)
            with QSignalBlocker(self.radar_slider):
                self.radar_slider.setValue(max(0, min(100, rec.radar)))
            self._tint_rgba = tuple(int(c) for c in rec.tint)
            self._refresh_tint_swatch()
            self._pfx_config = {str(k).casefold(): str(v) for k, v in rec.particle_fx.items()}
            self._rebuild_pfx_ui(select=bool(self._pfx_config))
            self.brief_size_spin.setValue(rec.briefing_size)
            for sp, val in zip(self.brief_xyz, rec.briefing_xyz):
                sp.setValue(val)
            self.snd_norm_sample.setText(rec.snd_normal_sample)
            self.snd_norm_vol.setValue(-1 if rec.snd_normal_volume is None else rec.snd_normal_volume)
            self.snd_norm_pitch.setText(rec.snd_normal_pitch)
            self.snd_norm_fade.setText(rec.snd_normal_fade_inout)
            self.snd_gen_sample.setText(rec.snd_genesis_sample)
            self.snd_gen_vol.setValue(-1 if rec.snd_genesis_volume is None else rec.snd_genesis_volume)
            self.snd_gen_pitch.setText(rec.snd_genesis_pitch)
            self.snd_gen_fade.setText(rec.snd_genesis_fade_inout)
            self.pal_slot.setValue(rec.pal_genesis_slot)
            self.pal_mag0.setValue(rec.pal_genesis_mag0)
            self.pal_mag1.setValue(rec.pal_genesis_mag1)
            self.pal_fade.setText(rec.pal_genesis_fade_inout)
            self.shk_mag0.setValue(rec.shk_genesis_mag0)
            self.shk_mag1.setValue(rec.shk_genesis_mag1)
            self.shk_fade.setText(rec.shk_genesis_fade_inout)
            self._rebuild_flak_list(select_row=0 if rec.guns else -1)
        finally:
            self._loading = False

    def collect_record(self) -> BuildingRecord | None:
        if self._record is None:
            return None
        rec = deepcopy(self._record)
        rec.id = self.id_spin.value()
        # The field shows the display name (spaces); the script keeps underscores.
        text = self.name_edit.text().strip()
        rec.name = self._record.name if text == self._record.display_name else text.replace(" ", "_")
        rec.model = self.model_combo.currentText().strip() or "building"
        sec_data = self.sec_type_combo.currentData()
        rec.sector_file = sector_file_text(self.sector_file_edit.text(), self._game_data_dir)
        rec.sec_type = 0 if rec.sector_file or sec_data is None else int(sec_data)
        rec.type_icon = self.type_icon_edit.text().strip()
        rec.production_cost = self.prod_cost_spin.value()
        rec.upgrade_cost = self.upgrade_cost_spin.value()
        rec.max_placements = self.max_placements_spin.value()
        bt = self.build_time_spin.value()
        rec.building_time = None if bt < 0 else bt
        rec.building_description = " ".join(self.desc_edit.toPlainText().splitlines()).strip()
        rec.energy = self.energy_spin.value()
        rec.power = self.power_spin.value()
        rec.shield = self.shield_spin.value()
        rec.radar = self.radar_spin.value()
        rec.tint = tuple(self._tint_rgba)
        rec.particle_fx = dict(self._pfx_config)
        rec.briefing_size = self.brief_size_spin.value()
        rec.briefing_xyz = tuple(sp.value() for sp in self.brief_xyz)
        rec.snd_normal_sample = self.snd_norm_sample.text().strip()
        rec.snd_normal_volume = None if self.snd_norm_vol.value() < 0 else self.snd_norm_vol.value()
        rec.snd_normal_pitch = self.snd_norm_pitch.text().strip()
        rec.snd_normal_fade_inout = self.snd_norm_fade.text().strip()
        rec.snd_genesis_sample = self.snd_gen_sample.text().strip()
        rec.snd_genesis_volume = None if self.snd_gen_vol.value() < 0 else self.snd_gen_vol.value()
        rec.snd_genesis_pitch = self.snd_gen_pitch.text().strip()
        rec.snd_genesis_fade_inout = self.snd_gen_fade.text().strip()
        rec.pal_genesis_slot = self.pal_slot.value()
        rec.pal_genesis_mag0 = self.pal_mag0.value()
        rec.pal_genesis_mag1 = self.pal_mag1.value()
        rec.pal_genesis_fade_inout = self.pal_fade.text().strip()
        rec.shk_genesis_mag0 = self.shk_mag0.value()
        rec.shk_genesis_mag1 = self.shk_mag1.value()
        rec.shk_genesis_fade_inout = self.shk_fade.text().strip()
        return rec

    def set_sec_type(self, sector_number: int) -> None:
        idx = self.sec_type_combo.findData(sector_number)
        if idx >= 0:
            self.sec_type_combo.setCurrentIndex(idx)

    def selected_flak_index(self) -> int:
        return self.flak_list.currentRow()

    def selected_flak_indices(self) -> list[int]:
        rows = sorted({idx.row() for idx in self.flak_list.selectionModel().selectedRows()})
        if not rows and 0 <= self.flak_list.currentRow() < self.flak_list.count():
            rows = [self.flak_list.currentRow()]
        return rows

    def select_flaks(self, rows: list[int], primary: int | None = None) -> None:
        valid = [r for r in rows if 0 <= r < self.flak_list.count()]
        prev = self._loading
        self._loading = True
        try:
            self.flak_list.clearSelection()
            for r in valid:
                item = self.flak_list.item(r)
                if item is not None:
                    item.setSelected(True)
            chosen = primary if (primary is not None and primary in valid) else (valid[0] if valid else -1)
            self.flak_list.setCurrentRow(chosen, QItemSelectionModel.SelectionFlag.Current)
            self._load_flak_fields(chosen)
        finally:
            self._loading = prev
        self.flakSelectionChanged.emit(self.flak_list.currentRow())

    def set_selected_flak_position(self, x: float, y: float, z: float) -> None:
        row = self.flak_list.currentRow()
        if self._record is None or not (0 <= row < len(self._record.guns)):
            return
        ox, oy, oz = self._record.guns[row].pos
        dx, dy, dz = x - ox, y - oy, z - oz
        selected = set(self.selected_flak_indices())
        selected.add(row)
        self._loading = True
        try:
            self.flak_pos[0].setValue(x)
            self.flak_pos[1].setValue(y)
            self.flak_pos[2].setValue(z)
            for idx in sorted(selected):
                if 0 <= idx < len(self._record.guns):
                    px, py, pz = self._record.guns[idx].pos
                    if idx == row:
                        self._record.guns[idx].pos = (x, y, z)
                    else:
                        self._record.guns[idx].pos = (
                            round(px + dx, 2), round(py + dy, 2), round(pz + dz, 2)
                        )
                    self._update_flak_row_text(idx)
        finally:
            self._loading = False
        self._emit_changed()

    def set_selected_flak_direction(self, dx: float, dy: float, dz: float) -> None:
        row = self.flak_list.currentRow()
        if self._record is None or not (0 <= row < len(self._record.guns)):
            return
        self._loading = True
        try:
            self.flak_dir[0].setValue(dx)
            self.flak_dir[1].setValue(dy)
            self.flak_dir[2].setValue(dz)
            self.flak_dir_slider.set_direction(dx, dz, dy)
            self._record.guns[row].direction = (dx, dy, dz)
            self._update_flak_row_text(row)
        finally:
            self._loading = False
        self._emit_changed()

    def _rebuild_flak_list(self, select_row: int = -1) -> None:
        self.flak_list.clear()
        if self._record is None:
            return
        for idx, gun in enumerate(self._record.guns):
            item = QListWidgetItem(self._format_flak_label(idx, gun))
            item.setIcon(self._flak_icon(gun))
            self.flak_list.addItem(item)
        if 0 <= select_row < self.flak_list.count():
            self.flak_list.setCurrentRow(select_row)
            self._load_flak_fields(select_row)
        else:
            self._load_flak_fields(-1)

    def _flak_icon(self, gun: BuildingGun) -> QIcon:
        info = self._vehicle_catalog.get(gun.vehicle)
        model = self._record.model if self._record is not None else ""
        subtype = normalize_gun_subtype(info, model)
        if info is None:
            is_gun = next((g for vid, _n, g in self._vehicles if vid == gun.vehicle), True)
            if model.casefold() == "radar" and not is_gun:
                subtype = "radar"
            elif not is_gun:
                subtype = "vehicle"
        return make_gun_subtype_icon(subtype, FLAK_ICON_SIZE)

    def _format_flak_label(self, idx: int, gun: BuildingGun) -> str:
        info = self._vehicle_catalog.get(gun.vehicle)
        if info is not None:
            vname = info.display_name
        else:
            vname = next((n for vid, n, _g in self._vehicles if vid == gun.vehicle), f"Vehicle {gun.vehicle}")
        x, y, z = gun.pos
        return f"#{idx} · {vname} ({gun.vehicle}) @ ({x:.0f}, {y:.0f}, {z:.0f})"

    def _update_flak_row_text(self, row: int) -> None:
        if self._record is not None and 0 <= row < len(self._record.guns):
            item = self.flak_list.item(row)
            if item is not None:
                item.setText(self._format_flak_label(row, self._record.guns[row]))
                item.setIcon(self._flak_icon(self._record.guns[row]))

    def _on_step_slider_changed(self, value: int) -> None:
        if abs(self.gizmo_step.value() - float(value)) >= 0.5:
            self.gizmo_step.setValue(float(value))

    def _on_step_spin_changed(self, value: float) -> None:
        rounded = max(1, min(200, int(round(value))))
        if self.step_slider.value() != rounded:
            with QSignalBlocker(self.step_slider):
                self.step_slider.setValue(rounded)

    def _nudge_selected_flak(self, direction) -> None:
        row = self.flak_list.currentRow()
        if self._record is None or not (0 <= row < len(self._record.guns)):
            return
        dx, dy, dz = direction
        step = self.gizmo_step.value()
        px, py, pz = self._record.guns[row].pos
        self.set_selected_flak_position(round(px + dx * step, 2), round(py + dy * step, 2), round(pz + dz * step, 2))

    def _on_flak_selected(self, row: int) -> None:
        if self._loading:
            return
        self._load_flak_fields(row)
        self.flakSelectionChanged.emit(row)

    def _on_flak_multi_selection_changed(self) -> None:
        if self._loading:
            return
        self.flakSelectionChanged.emit(self.flak_list.currentRow())

    def _load_flak_fields(self, row: int) -> None:
        prev = self._loading
        self._loading = True
        try:
            has = self._record is not None and 0 <= row < len(self._record.guns)
            for w in (self.flak_vehicle_combo, *self.flak_pos, *self.flak_dir,
                      self.dup_flak_btn, self.rem_flak_btn, self.replace_flak_btn,
                      self.flak_gizmo, self.step_slider, self.gizmo_step,
                      self.flak_dir_slider):
                w.setEnabled(has)
            if not has:
                self.flak_dir_slider.clear()
                self.set_flak_placement(False)
                return
            gun = self._record.guns[row]
            vidx = self.flak_vehicle_combo.findData(gun.vehicle)
            if vidx < 0:
                self.flak_vehicle_combo.addItem(f"{gun.vehicle}: Vehicle {gun.vehicle}", gun.vehicle)
                vidx = self.flak_vehicle_combo.findData(gun.vehicle)
            self.flak_vehicle_combo.setCurrentIndex(vidx)
            for sp, val in zip(self.flak_pos, gun.pos):
                sp.setValue(val)
            for sp, val in zip(self.flak_dir, gun.direction):
                sp.setValue(val)
            self.flak_dir_slider.set_direction(gun.direction[0], gun.direction[2], gun.direction[1])
        finally:
            self._loading = prev

    def _flak_fields_changed(self, *_args) -> None:
        if self._loading or self._record is None:
            return
        row = self.flak_list.currentRow()
        if not (0 <= row < len(self._record.guns)):
            return
        gun = self._record.guns[row]
        vdata = self.flak_vehicle_combo.currentData()
        if vdata is not None:
            gun.vehicle = int(vdata)
        gun.pos = tuple(sp.value() for sp in self.flak_pos)
        gun.direction = tuple(sp.value() for sp in self.flak_dir)
        self.flak_dir_slider.set_direction(gun.direction[0], gun.direction[2], gun.direction[1])
        self._update_flak_row_text(row)
        self._emit_changed()

    def _set_flak_dir_xz(self, dx: float, dz: float) -> None:
        """Slider step: new X/Z facing for every selected turret, each keeping its own Y."""
        row = self.flak_list.currentRow()
        if self._loading or self._record is None or not (0 <= row < len(self._record.guns)):
            return
        selected = set(self.selected_flak_indices())
        selected.add(row)
        self._loading = True
        try:
            for idx in sorted(selected):
                if 0 <= idx < len(self._record.guns):
                    dy = self._record.guns[idx].direction[1]
                    self._record.guns[idx].direction = (dx, dy, dz)
                    self._update_flak_row_text(idx)
            self.flak_dir[0].setValue(dx)
            self.flak_dir[2].setValue(dz)
        finally:
            self._loading = False
        self._emit_changed()

    def _add_flak(self) -> None:
        if self._record is None:
            return
        default_vid = self._vehicles[0][0] if self._vehicles else 0
        self._record.guns.append(BuildingGun(vehicle=default_vid))
        self._rebuild_flak_list(select_row=len(self._record.guns) - 1)
        self._emit_changed()

    def _pick_turret(self, initial: int | None) -> int | None:
        """Shared 3D Flak & Module browser of Add and Replace; None when cancelled."""
        catalog = dict(self._vehicle_catalog)
        if not catalog and self._vehicles:
            catalog = {
                vid: VehicleInfo(id=vid, name=name, model="gun" if is_gun else "tank")
                for vid, name, is_gun in self._vehicles
            }
        dlg = AddFlakDialog(self, catalog, library=self._sector_library, initial_vehicle_id=initial)
        if dlg.exec() != QDialog.DialogCode.Accepted:
            return None
        return dlg.selected_vehicle_id()

    def _on_turret_combo_clicked(self) -> None:
        if self.flak_list.currentRow() >= 0:
            self._replace_flak()
        else:
            self._open_add_flak_dialog()

    def _open_add_flak_dialog(self) -> None:
        if self._record is None:
            return
        row = self.flak_list.currentRow()
        vid = self._pick_turret(self._record.guns[row].vehicle if 0 <= row < len(self._record.guns) else None)
        if vid is None:
            return
        self._record.guns.append(BuildingGun(vehicle=vid))
        self._rebuild_flak_list(select_row=len(self._record.guns) - 1)
        self._emit_changed()
        # The new turret follows the pointer as a grey ghost; a click in the 3D view places it.
        self.set_flak_placement(True)

    def is_placing_flak(self) -> bool:
        return self._placing_flak

    def set_flak_placement(self, active: bool) -> None:
        """Start or end the pointer placement of the selected turret(s)."""
        active = bool(active) and self._record is not None and 0 <= self.flak_list.currentRow() < len(self._record.guns)
        if active != self._placing_flak:
            self._placing_flak = active
            self.flakPlacementToggled.emit(active)

    def _replace_flak(self) -> None:
        """Swap the turret model of every selected mount, keeping position and facing."""
        rows = [r for r in self.selected_flak_indices() if self._record is not None and 0 <= r < len(self._record.guns)]
        if not rows:
            return
        vid = self._pick_turret(self._record.guns[self.flak_list.currentRow()].vehicle)
        if vid is None:
            return
        for row in rows:
            self._record.guns[row].vehicle = vid
        current = self.flak_list.currentRow()
        self._rebuild_flak_list(select_row=current)
        self.select_flaks(rows, primary=current)
        self._emit_changed()

    def _duplicate_flak(self) -> None:
        if self._record is None:
            return
        rows = self.selected_flak_indices()
        if not rows:
            return
        added_rows = []
        for row in rows:
            if 0 <= row < len(self._record.guns):
                copy = deepcopy(self._record.guns[row])
                copy.pos = (copy.pos[0] + 60.0, copy.pos[1], copy.pos[2])
                self._record.guns.append(copy)
                added_rows.append(len(self._record.guns) - 1)
        if added_rows:
            self._rebuild_flak_list(select_row=added_rows[-1])
            self.select_flaks(added_rows, primary=added_rows[-1])
            self._emit_changed()
            self.set_flak_placement(True)

    def remove_selected_flak(self) -> None:
        if self._record is None:
            return
        rows = self.selected_flak_indices()
        if not rows:
            return
        first = rows[0]
        for row in reversed(rows):
            if 0 <= row < len(self._record.guns):
                del self._record.guns[row]
        self._rebuild_flak_list(select_row=min(first, len(self._record.guns) - 1))
        self._emit_changed()

    def remove_all_flaks(self) -> None:
        if self._record is None or not self._record.guns:
            return
        self._record.guns.clear()
        self._rebuild_flak_list(select_row=-1)
        self._emit_changed()

    def reset_selected_flaks_position(self) -> None:
        if self._record is None:
            return
        rows = self.selected_flak_indices()
        if not rows:
            return
        self._loading = True
        try:
            for row in rows:
                if 0 <= row < len(self._record.guns):
                    self._record.guns[row].pos = (0.0, 0.0, 0.0)
                    self._update_flak_row_text(row)
            if self.flak_list.currentRow() in rows:
                for sp in self.flak_pos:
                    sp.setValue(0.0)
        finally:
            self._loading = False
        self._emit_changed()

    def _on_flak_list_context_menu(self, pos) -> None:
        item = self.flak_list.itemAt(pos)
        hit = self.flak_list.row(item) if item is not None else -1
        self.show_flak_context_menu(hit, self.flak_list.viewport().mapToGlobal(pos))

    def show_flak_context_menu(self, hit_row: int, global_pos) -> None:
        """Context menu shared between the 3D viewport and the Flaks list."""
        if self._record is None:
            return
        if 0 <= hit_row < len(self._record.guns) and hit_row not in self.selected_flak_indices():
            self.select_flaks([hit_row], primary=hit_row)
        sel = self.selected_flak_indices()
        menu = QMenu(self)
        fill_turret_menu(
            menu, noun="Flaks", add_text="Add Flak / Module",
            add=(self._open_add_flak_dialog, True),
            duplicate=(self._duplicate_flak, sel),
            reset_position=(self.reset_selected_flaks_position, sel),
            replace=(self._replace_flak, sel),
            remove=(self.remove_selected_flak, sel),
            remove_all=(self.remove_all_flaks, self._record.guns),
            show_limits=self.show_arc_action, show_mounts=self.show_flaks_action,
            view_presets=self._view_presets() if callable(self._view_presets) else None)
        menu.exec(global_pos)

    def _current_flak_kinds(self) -> list[str]:
        if self._record is None:
            return []
        return [
            normalize_gun_subtype(self._vehicle_catalog.get(g.vehicle), self._record.model)
            for g in self._record.guns
        ]

    def _preview_limits_for_gun(self, gun: BuildingGun):
        if callable(self._flak_limits_provider):
            return self._flak_limits_provider(gun)
        return None

    def _open_set_sector_preview(self) -> None:
        if self._record is None or not self._sectors:
            return
        cur = self.sec_type_combo.currentData()
        cur_sec = int(cur) if cur is not None else 0
        dlg = SectorPreviewDialog(
            self,
            self._sector_library,
            self._record.guns,
            sectors=self._sectors,
            current_sector=cur_sec,
            limits_provider=self._preview_limits_for_gun,
            kinds=self._current_flak_kinds(),
            selected_flak=self.flak_list.currentRow(),
            show_arc=self.show_arc_check.isChecked(),
            title="Select SET Sector Preview",
        )
        if dlg.exec() == QDialog.DialogCode.Accepted:
            self.set_sec_type(dlg.chosen_sector())

    def _browse_sector_file(self) -> None:
        start = str(self._game_data_dir / "Models" / "Sectors") if self._game_data_dir else ""
        chosen, _ = QFileDialog.getOpenFileName(self, "Choose external .sector file", start, "Sector files (*.sector)")
        if not chosen:
            return
        rel_text = sector_file_reference(chosen, self._game_data_dir)
        if self._sector_library is not None and self._record is not None:
            cur = self.sec_type_combo.currentData()
            sec_num = int(cur) if cur is not None else 0
            try:
                ext_mesh = self._sector_library.sector_mesh(rel_text, sec_num)
            except Exception:
                ext_mesh = None
            dlg = SectorPreviewDialog(
                self,
                self._sector_library,
                self._record.guns,
                current_sector=sec_num,
                external_path=rel_text,
                external_mesh=ext_mesh,
                limits_provider=self._preview_limits_for_gun,
                kinds=self._current_flak_kinds(),
                selected_flak=self.flak_list.currentRow(),
                show_arc=self.show_arc_check.isChecked(),
                title="Preview External Sector",
            )
            if dlg.exec() != QDialog.DialogCode.Accepted:
                return
        self.sector_file_edit.setText(rel_text)

    def _on_sector_file_changed(self, text: str) -> None:
        # sec_type is either a SET sector or an external file, never both.
        self.sec_type_combo.setEnabled(not text.strip())

    def _on_type_icon_text_changed(self, _text: str) -> None:
        self._refresh_type_icon_preview()
        self._emit_changed()

    def _refresh_type_icon_preview(self) -> None:
        sym = self.type_icon_edit.text().strip()
        pix = render_type_icon_pixmap(self._game_data_dir, sym, target_size=22)
        if not pix.isNull():
            self.type_icon_preview.setPixmap(pix)
            self.type_icon_preview.setToolTip(f"Icon for '{sym}'")
        else:
            self.type_icon_preview.setPixmap(QPixmap())
            self.type_icon_preview.setToolTip("No H_FINDER glyph preview")

    def _browse_type_icon(self) -> None:
        if self._game_data_dir is None:
            return
        dlg = BuildingTypeIconDialog(self, self._game_data_dir, self.type_icon_edit.text())
        if dlg.exec() == QDialog.DialogCode.Accepted:
            self.type_icon_edit.setText(dlg.selected_symbol())

    def _on_id_changed(self, value: int) -> None:
        self._validate_id(value)
        self._emit_changed()

    def _on_id_text_changed(self, text: str) -> None:
        self._validate_id(int(text) if text.strip().isdigit() else None)

    def _apply_suggested_id(self) -> None:
        free_id = suggest_free_building_id(self._used_records)
        if free_id is None:
            return
        self.id_spin.setValue(free_id)
        self._validate_id(free_id)

    def _validate_id(self, candidate: int | None = None) -> None:
        if self._record is None:
            self.id_spin.setStyleSheet("")
            self.id_status_label.hide()
            self.use_free_btn.hide()
            return
        if candidate is None:
            txt = self.id_spin.lineEdit().text().strip() if self.id_spin.lineEdit() is not None else ""
            bid = int(txt) if txt.isdigit() else self.id_spin.value()
        else:
            bid = int(candidate)
        if bid == self._record.id:
            self.id_spin.setStyleSheet("")
            self.id_status_label.hide()
            self.use_free_btn.hide()
            return
        free_id = suggest_free_building_id(self._used_records)
        existing = self._used_records.get(bid)
        if existing is not None:
            self.id_spin.setStyleSheet(
                "QSpinBox { border: 1.5px solid #e06060; background-color: rgba(224, 96, 96, 0.16); color: #ffb4b4; }"
            )
            self.id_status_label.setStyleSheet("color: #ff8080; font-weight: bold;")
            msg = f"ID {bid} is already taken by '{existing.display_name}'."
            if free_id is not None:
                msg += f" Suggested free slot: {free_id}"
            self.id_status_label.setText(msg)
            self.id_status_label.show()
            self.use_free_btn.setText(f"Use Free Slot ({free_id})" if free_id is not None else "No Free Slot")
            self.use_free_btn.setEnabled(free_id is not None)
            self.use_free_btn.show()
        else:
            self.id_spin.setStyleSheet(
                "QSpinBox { border: 1.5px solid #5ec473; background-color: rgba(94, 196, 115, 0.16); color: #b8f2c2; }"
            )
            self.id_status_label.setStyleSheet("color: #7cd68b; font-weight: bold;")
            self.id_status_label.setText(
                f"Slot {bid} is available." if bid <= VANILLA_MAX_BUILDING_ID else
                f"Slot {bid} is available (OpenNeoUA only: vanilla stops at {VANILLA_MAX_BUILDING_ID}).")
            self.id_status_label.show()
            self.use_free_btn.hide()

    def _on_build_time_changed(self, value: float) -> None:
        if -0.5 < value < 0.0:
            with QSignalBlocker(self.build_time_spin):
                self.build_time_spin.setValue(0.0)
        self._emit_changed()

    def _on_power_changed(self, value: int) -> None:
        self.power_bars.set_power(value)
        self._emit_changed()

    def _on_shield_slider_changed(self, value: int) -> None:
        if self.shield_spin.value() != value:
            self.shield_spin.setValue(value)

    def _on_shield_spin_changed(self, value: int) -> None:
        slider_val = max(0, min(100, value))
        if self.shield_slider.value() != slider_val:
            with QSignalBlocker(self.shield_slider):
                self.shield_slider.setValue(slider_val)
        self._emit_changed()

    def _on_radar_slider_changed(self, value: int) -> None:
        if self.radar_spin.value() != value:
            self.radar_spin.setValue(value)

    def _on_radar_spin_changed(self, value: int) -> None:
        slider_val = max(0, min(100, value))
        if self.radar_slider.value() != slider_val:
            with QSignalBlocker(self.radar_slider):
                self.radar_slider.setValue(slider_val)
        self._emit_changed()

    def _refresh_tint_swatch(self) -> None:
        r, g, b, a = self._tint_rgba
        self.tint_swatch.setStyleSheet(
            f"background-color: rgba({r}, {g}, {b}, {a}); border: 1px solid #8892a0;"
        )
        self.tint_text_label.setText(f"{r}, {g}, {b}, {a}")

    def _pick_tint(self) -> None:
        initial = QColor(*self._tint_rgba)
        color = QColorDialog.getColor(initial, self, "Building tint", QColorDialog.ColorDialogOption.ShowAlphaChannel)
        if color.isValid():
            self._tint_rgba = (color.red(), color.green(), color.blue(), color.alpha())
            self._refresh_tint_swatch()
            self._emit_changed()

    def _reset_tint(self) -> None:
        if self._tint_rgba != WHITE_TINT:
            self._tint_rgba = WHITE_TINT
            self._refresh_tint_swatch()
            self._emit_changed()

    def _on_pfx_selected(self, row: int) -> None:
        selected = row >= 0 and bool(self._pfx_config)
        self._sync_pfx_controls_enabled(selected)
        if not self._loading:
            self.pfxSelectionChanged.emit(selected)

    def _sync_pfx_controls_enabled(self, selected: bool) -> None:
        has_fx = bool(self._pfx_config)
        self.replace_pfx_btn.setEnabled(has_fx)
        self.rem_pfx_btn.setEnabled(has_fx)
        for w in (self.pfx_mode_combo, *self.pfx_pos, self.pfx_size_edit,
                  self.pfx_dur_edit, self.pfx_tint_btn, self.pfx_gizmo,
                  self.pfx_step_slider, self.pfx_gizmo_step):
            w.setEnabled(has_fx)

    @staticmethod
    def _parse_pfx_offset(cfg: dict[str, str]) -> tuple[float, float, float]:
        raw = (cfg.get("particle_fx_offset_xyz") or "").replace(",", "|")
        parts = [p.strip() for p in raw.split("|") if p.strip()]
        vals = []
        for p in parts[:3]:
            try:
                vals.append(float(p))
            except ValueError:
                vals.append(0.0)
        while len(vals) < 3:
            vals.append(0.0)
        return (vals[0], vals[1], vals[2])

    @staticmethod
    def _format_pfx_offset(x: float, y: float, z: float) -> str:
        def _fmt(v: float) -> str:
            r = round(float(v), 2)
            return str(int(r)) if r == int(r) else f"{r:g}"
        return f"{_fmt(x)}|{_fmt(y)}|{_fmt(z)}"

    def _rebuild_pfx_ui(self, *, select: bool = True) -> None:
        with QSignalBlocker(self.pfx_list):
            self.pfx_list.clear()
            if self._pfx_config:
                mode = (self._pfx_config.get("particle_fx_mode") or "persistent").casefold()
                ox, oy, oz = self._parse_pfx_offset(self._pfx_config)
                src = (self._pfx_config.get("particle_fx_base")
                       or self._pfx_config.get("particle_fx_3ds")
                       or (f"vp={self._pfx_config['particle_fx_vp']}" if "particle_fx_vp" in self._pfx_config else "procedural"))
                self.pfx_list.addItem(f"✦ [{mode}] {src} @ ({ox:g}, {oy:g}, {oz:g})")
                if select:
                    self.pfx_list.setCurrentRow(0)
        self._sync_pfx_fields_from_config()
        self._sync_pfx_controls_enabled(bool(self._pfx_config) and select)

    def _sync_pfx_fields_from_config(self) -> None:
        ox, oy, oz = self._parse_pfx_offset(self._pfx_config)
        for sp, val in zip(self.pfx_pos, (ox, oy, oz)):
            with QSignalBlocker(sp):
                sp.setValue(val)
        mode = (self._pfx_config.get("particle_fx_mode") or "rise").casefold()
        with QSignalBlocker(self.pfx_mode_combo):
            idx = self.pfx_mode_combo.findText(mode, Qt.MatchFlag.MatchFixedString)
            if idx >= 0:
                self.pfx_mode_combo.setCurrentIndex(idx)
        with QSignalBlocker(self.pfx_size_edit):
            self.pfx_size_edit.setText(self._pfx_config.get("particle_fx_size", ""))
        with QSignalBlocker(self.pfx_dur_edit):
            self.pfx_dur_edit.setText(self._pfx_config.get("particle_fx_duration", ""))
        with QSignalBlocker(self.pfx_edit):
            self.pfx_edit.setPlainText("\n".join(f"{k} = {v}" for k, v in self._pfx_config.items()))

    def _update_pfx_row_text(self) -> None:
        if self.pfx_list.count() == 0 or not self._pfx_config:
            return
        mode = (self._pfx_config.get("particle_fx_mode") or "persistent").casefold()
        ox, oy, oz = self._parse_pfx_offset(self._pfx_config)
        src = (self._pfx_config.get("particle_fx_base")
               or self._pfx_config.get("particle_fx_3ds")
               or (f"vp={self._pfx_config['particle_fx_vp']}" if "particle_fx_vp" in self._pfx_config else "procedural"))
        self.pfx_list.item(0).setText(f"✦ [{mode}] {src} @ ({ox:g}, {oy:g}, {oz:g})")

    def _pfx_fields_changed(self, *_args) -> None:
        if self._loading or not self._pfx_config:
            return
        self._pfx_config["particle_fx_mode"] = self.pfx_mode_combo.currentText()
        ox, oy, oz = (sp.value() for sp in self.pfx_pos)
        if abs(ox) > 1e-6 or abs(oy) > 1e-6 or abs(oz) > 1e-6 or "particle_fx_offset_xyz" in self._pfx_config:
            self._pfx_config["particle_fx_offset_xyz"] = self._format_pfx_offset(ox, oy, oz)
        sz = self.pfx_size_edit.text().strip()
        if sz:
            self._pfx_config["particle_fx_size"] = sz
        else:
            self._pfx_config.pop("particle_fx_size", None)
        dur = self.pfx_dur_edit.text().strip()
        if dur:
            self._pfx_config["particle_fx_duration"] = dur
        else:
            self._pfx_config.pop("particle_fx_duration", None)
        with QSignalBlocker(self.pfx_edit):
            self.pfx_edit.setPlainText("\n".join(f"{k} = {v}" for k, v in self._pfx_config.items()))
        self._update_pfx_row_text()
        self._emit_changed()

    def _on_pfx_raw_changed(self) -> None:
        if self._loading:
            return
        pfx = {}
        for line in self.pfx_edit.toPlainText().splitlines():
            line = line.strip()
            if "=" in line:
                k, v = line.split("=", 1)
                k = k.strip().casefold()
                if k.startswith("particle_fx_") and v.strip():
                    pfx[k] = v.strip()
        self._pfx_config = pfx
        with QSignalBlocker(self.pfx_list):
            self.pfx_list.clear()
            if self._pfx_config:
                self.pfx_list.addItem("")
                self.pfx_list.setCurrentRow(0)
                self._update_pfx_row_text()
        ox, oy, oz = self._parse_pfx_offset(self._pfx_config)
        for sp, val in zip(self.pfx_pos, (ox, oy, oz)):
            with QSignalBlocker(sp):
                sp.setValue(val)
        self._sync_pfx_controls_enabled(bool(self._pfx_config))
        self._emit_changed()

    def _open_add_pfx_dialog(self) -> None:
        if self._record is None:
            return
        dlg = ParticleFXCatalogDialog(self, scripts_dir=self._scripts_dir, initial_config=self._pfx_config)
        if dlg.exec() != QDialog.DialogCode.Accepted:
            return
        chosen = dlg.selected_config()
        if not chosen:
            return
        self._pfx_config = dict(chosen)
        self._rebuild_pfx_ui(select=True)
        self._emit_changed()
        self.set_pfx_placement(True)

    def _replace_pfx(self) -> None:
        if self._record is None or not self._pfx_config:
            return
        old_offset = self._pfx_config.get("particle_fx_offset_xyz")
        dlg = ParticleFXCatalogDialog(self, scripts_dir=self._scripts_dir, initial_config=self._pfx_config)
        if dlg.exec() != QDialog.DialogCode.Accepted:
            return
        chosen = dlg.selected_config()
        if not chosen:
            return
        self._pfx_config = dict(chosen)
        if old_offset:
            self._pfx_config["particle_fx_offset_xyz"] = old_offset
        self._rebuild_pfx_ui(select=True)
        self._emit_changed()

    def _remove_pfx(self) -> None:
        if self._record is None or not self._pfx_config:
            return
        self.set_pfx_placement(False)
        self._pfx_config = {}
        self._rebuild_pfx_ui(select=False)
        self._emit_changed()

    def _pick_pfx_tint(self) -> None:
        if not self._pfx_config:
            return
        raw = (self._pfx_config.get("particle_fx_tint") or "255|255|255|220").replace(",", "|")
        parts = [int(p.strip()) for p in raw.split("|") if p.strip().isdigit()][:4]
        while len(parts) < 3:
            parts.append(255)
        if len(parts) < 4:
            parts.append(220)
        color = QColorDialog.getColor(
            QColor(*parts), self, "Particle FX Tint",
            QColorDialog.ColorDialogOption.ShowAlphaChannel,
        )
        if color.isValid():
            self._pfx_config["particle_fx_tint"] = f"{color.red()}|{color.green()}|{color.blue()}|{color.alpha()}"
            with QSignalBlocker(self.pfx_edit):
                self.pfx_edit.setPlainText("\n".join(f"{k} = {v}" for k, v in self._pfx_config.items()))
            self._emit_changed()

    def _on_pfx_step_slider_changed(self, value: int) -> None:
        if abs(self.pfx_gizmo_step.value() - float(value)) >= 0.5:
            self.pfx_gizmo_step.setValue(float(value))

    def _on_pfx_step_spin_changed(self, value: float) -> None:
        iv = max(1, min(200, int(round(value))))
        if self.pfx_step_slider.value() != iv:
            with QSignalBlocker(self.pfx_step_slider):
                self.pfx_step_slider.setValue(iv)

    def _nudge_pfx(self, direction) -> None:
        if not self._pfx_config:
            return
        dx, dy, dz = direction
        step = float(self.pfx_gizmo_step.value()) if hasattr(self, "pfx_gizmo_step") else 10.0
        ox, oy, oz = self._parse_pfx_offset(self._pfx_config)
        self.set_pfx_position(round(ox + dx * step, 1), round(oy + dy * step, 1), round(oz + dz * step, 1))

    def set_pfx_position(self, x: float, y: float, z: float) -> None:
        if not self._pfx_config:
            return
        self._loading = True
        try:
            for sp, val in zip(self.pfx_pos, (x, y, z)):
                sp.setValue(val)
            self._pfx_config["particle_fx_offset_xyz"] = self._format_pfx_offset(x, y, z)
            with QSignalBlocker(self.pfx_edit):
                self.pfx_edit.setPlainText("\n".join(f"{k} = {v}" for k, v in self._pfx_config.items()))
            self._update_pfx_row_text()
        finally:
            self._loading = False
        self._emit_changed()

    def select_pfx(self, selected: bool) -> None:
        if self.pfx_list.count() > 0:
            self.pfx_list.setCurrentRow(0 if selected else -1)

    def is_placing_pfx(self) -> bool:
        return self._placing_pfx

    def set_pfx_placement(self, active: bool) -> None:
        active = bool(active) and self._record is not None and bool(self._pfx_config)
        if active != self._placing_pfx:
            self._placing_pfx = active
            self.pfxPlacementToggled.emit(active)

    def _open_briefing_dialog(self) -> None:
        rec = self.collect_record()
        if rec is None:
            return
        dlg = BuildingBriefingDialog(self, self._sector_library, rec)
        if dlg.exec() == QDialog.DialogCode.Accepted:
            size, xyz = dlg.result_briefing()
            shot = dlg.captured_preview()
            self._loading = True
            try:
                self.brief_size_spin.setValue(max(0.0, size))
                for sp, val in zip(self.brief_xyz, xyz):
                    sp.setValue(val)
            finally:
                self._loading = False
            if shot is not None and not shot.isNull():
                dpr = max(1.0, self.brief_preview_label.devicePixelRatioF())
                target_w = max(320, self.brief_preview_label.width() - 8, self.brief_dialog_btn.width() - 8)
                scaled = shot.scaled(
                    int(round(target_w * dpr)),
                    int(round(260 * dpr)),
                    Qt.AspectRatioMode.KeepAspectRatio,
                    Qt.TransformationMode.SmoothTransformation,
                )
                scaled.setDevicePixelRatio(dpr)
                self._last_brief_preview_id = rec.id
                self.brief_preview_label.setPixmap(scaled)
                self.brief_preview_label.show()
            self._emit_changed()

    def _preview_normal_sound(self, sample: str) -> None:
        self._sound_previewer.play_sample(sample, volume=self.snd_norm_vol.value())

    def _preview_genesis_sound(self, sample: str) -> None:
        self._sound_previewer.play_sample(sample, volume=self.snd_gen_vol.value())

    def _emit_changed(self, *_args) -> None:
        if not self._loading:
            self.recordChanged.emit()

    def closeEvent(self, event) -> None:
        self._sound_previewer.close()
        super().closeEvent(event)
