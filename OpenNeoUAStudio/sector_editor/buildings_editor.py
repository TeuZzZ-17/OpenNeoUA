"""Buildings browser (left panel) and complete Building editor (Buildings tab)."""

from __future__ import annotations

from copy import deepcopy
from pathlib import Path

from PySide6.QtCore import QPointF, QRectF, Qt, Signal
from PySide6.QtGui import QColor, QIcon, QPainter, QPalette, QPen, QPixmap
from PySide6.QtWidgets import (
    QApplication,
    QCheckBox,
    QColorDialog,
    QComboBox,
    QDoubleSpinBox,
    QFileDialog,
    QFormLayout,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QListWidget,
    QListWidgetItem,
    QPlainTextEdit,
    QPushButton,
    QSpinBox,
    QVBoxLayout,
    QWidget,
)

from studio.rendering.gizmo import AxisMoveGizmo
from studio.ui.sorting import add_list_sort
from studio.ui.style import theme_accent_color
from studio.ui.widgets import use_standard_list_style
from .building_store import (
    BUILDING_MODELS,
    FACTIONS,
    BuildingGun,
    BuildingRecord,
)
from .interactions import SectorList


def make_type_badge_icon(kind: str, size: int = 20) -> QIcon:
    """Small flak (crosshair), radar (arcs) or other (square) badge in the active theme colors."""
    pm = QPixmap(size, size)
    pm.fill(Qt.GlobalColor.transparent)
    p = QPainter(pm)
    p.setRenderHint(QPainter.RenderHint.Antialiasing, True)
    c = size / 2.0
    if (kind or "").casefold() == "radar":
        p.setPen(QPen(QApplication.palette().color(QPalette.ColorRole.Highlight), 1.8))
        p.drawArc(QRectF(3, 3, size - 6, size - 6), 30 * 16, 120 * 16)
        p.drawArc(QRectF(6, 6, size - 12, size - 12), 30 * 16, 120 * 16)
        p.setBrush(QApplication.palette().color(QPalette.ColorRole.Highlight))
        p.drawEllipse(QPointF(c, c + 3), 2.3, 2.3)
    elif (kind or "").casefold() == "building":
        color = QApplication.palette().color(QPalette.ColorRole.Text)
        p.setPen(QPen(color, 1.6))
        color.setAlpha(70)
        p.setBrush(color)
        p.drawRect(QRectF(4, 5, size - 8, size - 9))
    else:
        p.setPen(QPen(theme_accent_color(), 1.8))
        p.drawEllipse(QPointF(c, c), c - 4, c - 4)
        p.drawLine(QPointF(c, 2), QPointF(c, size - 2))
        p.drawLine(QPointF(2, c), QPointF(size - 2, c))
    p.end()
    return QIcon(pm)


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
                    hay = f"{bid} {rec.display_name} {rec.model} {rec.source}".casefold()
                    if query not in hay:
                        continue
                label = f"{bid}: {rec.display_name}"
                item = QListWidgetItem(label)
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


class BuildingEditorWidget(QWidget):
    """Complete parameter editor for ``new_building`` inside the Buildings tab."""

    recordChanged = Signal()
    revertRequested = Signal()
    useCurrentSectorRequested = Signal()
    flakSelectionChanged = Signal(int)
    flakPlacementToggled = Signal(bool)
    attackArcToggled = Signal(bool)

    def __init__(self, parent=None):
        super().__init__(parent)
        self._loading = False
        self._record: BuildingRecord | None = None
        self._vehicles: list[tuple[int, str, bool]] = []
        self._game_data_dir: Path | None = None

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
        self.flak_list.setMaximumHeight(90)
        self.flak_list.currentRowChanged.connect(self._on_flak_selected)
        flak_layout.addWidget(self.flak_list)

        flak_btns = QHBoxLayout()
        self.add_flak_btn = QPushButton("Add")
        self.add_flak_btn.setToolTip("Mount a new turret.")
        self.add_flak_btn.clicked.connect(self._add_flak)
        flak_btns.addWidget(self.add_flak_btn)
        self.dup_flak_btn = QPushButton("Duplicate")
        self.dup_flak_btn.setToolTip("Copy the selected turret, shifted along X.")
        self.dup_flak_btn.clicked.connect(self._duplicate_flak)
        flak_btns.addWidget(self.dup_flak_btn)
        self.rem_flak_btn = QPushButton("Remove")
        self.rem_flak_btn.clicked.connect(self.remove_selected_flak)
        flak_btns.addWidget(self.rem_flak_btn)
        self.place_flak_btn = QPushButton("Place")
        self.place_flak_btn.setCheckable(True)
        self.place_flak_btn.setToolTip("Click in the 3D view to place the selected turret at its current height.")
        self.place_flak_btn.toggled.connect(self.flakPlacementToggled)
        flak_btns.addWidget(self.place_flak_btn)
        flak_layout.addLayout(flak_btns)

        flak_form = QFormLayout()
        self.flak_vehicle_combo = QComboBox()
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

        quick_dir = QHBoxLayout()
        for label, vec in (("N", (0, 0, 1)), ("E", (1, 0, 0)), ("S", (0, 0, -1)), ("W", (-1, 0, 0))):
            btn = QPushButton(label)
            btn.setToolTip(f"Face {label} ({vec[0]}, {vec[1]}, {vec[2]})")
            btn.clicked.connect(lambda _c=False, v=vec: self._set_flak_dir(v))
            quick_dir.addWidget(btn)
        flak_form.addRow("", quick_dir)
        flak_layout.addLayout(flak_form)

        self.flak_gizmo = AxisMoveGizmo()
        # The sector view keeps UA's left-handed screen: mirror X so arrows match it.
        self.flak_gizmo.set_mirrored(True)
        self.flak_gizmo.setMinimumSize(0, 190)
        self.flak_gizmo.setMaximumHeight(230)
        self.flak_gizmo.directionTriggered.connect(self._nudge_selected_flak)
        flak_layout.addWidget(self.flak_gizmo)

        gizmo_row = QHBoxLayout()
        step_label = QLabel("Step")
        step_label.setToolTip("Distance of one gizmo click.")
        gizmo_row.addWidget(step_label)
        self.gizmo_step = QDoubleSpinBox()
        self.gizmo_step.setRange(1.0, 200.0)
        self.gizmo_step.setValue(10.0)
        self.gizmo_step.setSingleStep(5.0)
        self.gizmo_step.setToolTip(step_label.toolTip())
        gizmo_row.addWidget(self.gizmo_step, 1)
        self.show_arc_check = QCheckBox("Attack arc")
        self.show_arc_check.setToolTip("Show the turret limits (gun_side_angle, gun_up_angle, gun_down_angle).")
        self.show_arc_check.setChecked(True)
        self.show_arc_check.toggled.connect(self.attackArcToggled)
        gizmo_row.addWidget(self.show_arc_check)
        flak_layout.addLayout(gizmo_row)
        root.addWidget(flak_box)

        # Terrain / Sector
        sec_box = QGroupBox("Sector")
        sec_box.setToolTip("sec_type: the SET sector drawn for this building, or an external .sector file.")
        sec_form = QFormLayout(sec_box)
        sec_row = QHBoxLayout()
        self.sec_type_combo = QComboBox()
        self.sec_type_combo.currentIndexChanged.connect(self._emit_changed)
        sec_row.addWidget(self.sec_type_combo, 1)
        self.use_current_sec_btn = QPushButton("Active")
        self.use_current_sec_btn.setToolTip("Link this building to the sector currently selected in the Sector Editor.")
        self.use_current_sec_btn.clicked.connect(self.useCurrentSectorRequested)
        sec_row.addWidget(self.use_current_sec_btn)
        sec_form.addRow("SET sector", sec_row)

        ext_row = QHBoxLayout()
        self.sector_file_edit = QLineEdit()
        self.sector_file_edit.setPlaceholderText("Data/Models/Sector/…/*.sector")
        self.sector_file_edit.setToolTip("Optional external sector; it replaces the SET sector when it loads.")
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
        self.id_spin = QSpinBox()
        self.id_spin.setRange(0, 65535)
        self.id_spin.valueChanged.connect(self._emit_changed)
        id_form.addRow("Building ID", self.id_spin)

        self.name_edit = QLineEdit()
        self.name_edit.textChanged.connect(self._emit_changed)
        id_form.addRow("Name", self.name_edit)

        self.model_combo = QComboBox()
        self.model_combo.addItems(BUILDING_MODELS)
        self.model_combo.currentTextChanged.connect(self._emit_changed)
        id_form.addRow("Class (model)", self.model_combo)

        self.type_icon_edit = QLineEdit()
        self.type_icon_edit.setPlaceholderText("P, R, F, U+2605")
        self.type_icon_edit.textChanged.connect(self._emit_changed)
        id_form.addRow("Type icon", self.type_icon_edit)

        self.prod_cost_spin = QSpinBox()
        self.prod_cost_spin.setRange(0, 1_000_000)
        self.prod_cost_spin.setSpecialValueText("Vanilla (Energy / 100)")
        self.prod_cost_spin.valueChanged.connect(self._emit_changed)
        id_form.addRow("Production cost", self.prod_cost_spin)

        self.build_time_spin = QDoubleSpinBox()
        self.build_time_spin.setRange(-1.0, 100.0)
        self.build_time_spin.setDecimals(2)
        self.build_time_spin.setSingleStep(0.5)
        self.build_time_spin.setSpecialValueText("Vanilla")
        self.build_time_spin.setSuffix(" s")
        self.build_time_spin.valueChanged.connect(self._emit_changed)
        id_form.addRow("Building time", self.build_time_spin)

        self.desc_edit = QLineEdit()
        self.desc_edit.setToolTip("Optional Database description.")
        self.desc_edit.textChanged.connect(self._emit_changed)
        id_form.addRow("Description", self.desc_edit)

        factions_widget = QWidget()
        factions_layout = QGridLayout(factions_widget)
        factions_layout.setContentsMargins(0, 0, 0, 0)
        factions_layout.setHorizontalSpacing(10)
        factions_layout.setVerticalSpacing(2)
        self.faction_checks: dict[int, QCheckBox] = {}
        for idx, (fid, fname) in enumerate(FACTIONS):
            cb = QCheckBox(fname)
            cb.setToolTip(f"Owner {fid}")
            cb.toggled.connect(self._emit_changed)
            self.faction_checks[fid] = cb
            factions_layout.addWidget(cb, idx // 2, idx % 2)
        id_form.addRow("Factions", factions_widget)
        root.addWidget(id_box)

        # Stats
        stats_box = QGroupBox("Stats")
        stats_form = QFormLayout(stats_box)
        self.energy_spin = QSpinBox()
        self.energy_spin.setRange(0, 10_000_000)
        self.energy_spin.setSingleStep(1000)
        self.energy_spin.valueChanged.connect(self._emit_changed)
        stats_form.addRow("Energy (HP)", self.energy_spin)

        self.power_spin = QSpinBox()
        self.power_spin.setRange(0, 1_000_000)
        self.power_spin.setSingleStep(10)
        self.power_spin.valueChanged.connect(self._emit_changed)
        stats_form.addRow("Power", self.power_spin)

        self.shield_spin = QSpinBox()
        self.shield_spin.setRange(-1, 100)
        self.shield_spin.setSpecialValueText("Unset")
        self.shield_spin.setSuffix(" %")
        self.shield_spin.valueChanged.connect(self._emit_changed)
        stats_form.addRow("Shield", self.shield_spin)

        self.radar_spin = QSpinBox()
        self.radar_spin.setRange(-1, 64)
        self.radar_spin.setSpecialValueText("Unset")
        self.radar_spin.valueChanged.connect(self._emit_changed)
        stats_form.addRow("Radar radius", self.radar_spin)
        root.addWidget(stats_box)

        # Appearance (tint & particle_fx_*)
        app_box = QGroupBox("Appearance")
        app_form = QFormLayout(app_box)
        tint_row = QHBoxLayout()
        self.tint_spins = []
        for ch in ("R", "G", "B", "A"):
            sp = QSpinBox()
            sp.setRange(0, 255)
            sp.setValue(255)
            sp.valueChanged.connect(self._emit_changed)
            self.tint_spins.append(sp)
            tint_row.addWidget(QLabel(ch))
            tint_row.addWidget(sp)
        self.tint_pick_btn = QPushButton("Color")
        self.tint_pick_btn.clicked.connect(self._pick_tint)
        tint_row.addWidget(self.tint_pick_btn)
        app_form.addRow("Tint", tint_row)

        self.pfx_edit = QPlainTextEdit()
        self.pfx_edit.setMaximumHeight(90)
        self.pfx_edit.setPlaceholderText("particle_fx_<key> = <value>")
        self.pfx_edit.textChanged.connect(self._emit_changed)
        app_form.addRow("particle_fx_*", self.pfx_edit)
        root.addWidget(app_box)

        # Briefing
        brief_box = QGroupBox("Briefing")
        brief_form = QFormLayout(brief_box)
        self.brief_size_spin = QDoubleSpinBox()
        self.brief_size_spin.setRange(0.0, 10000.0)
        self.brief_size_spin.setSpecialValueText("Classic (100)")
        self.brief_size_spin.valueChanged.connect(self._emit_changed)
        brief_form.addRow("briefing_size", self.brief_size_spin)

        bxyz_row = QHBoxLayout()
        self.brief_xyz = [self._coord_spin(-100000.0, 100000.0, 10.0) for _ in range(3)]
        for axis, spin in zip(("X", "Y", "Z"), self.brief_xyz):
            bxyz_row.addWidget(QLabel(axis))
            bxyz_row.addWidget(spin)
            spin.valueChanged.connect(self._emit_changed)
        brief_form.addRow("briefing_xyz", bxyz_row)
        root.addWidget(brief_box)

        # Sounds & construction effects
        snd_box = QGroupBox("Sounds & genesis")
        snd_form = QFormLayout(snd_box)
        self.snd_norm_sample = QLineEdit()
        self.snd_norm_sample.setPlaceholderText("e.g. sounds/power.wav")
        self.snd_norm_sample.textChanged.connect(self._emit_changed)
        snd_form.addRow("snd_normal_sample", self.snd_norm_sample)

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

        self.snd_gen_sample = QLineEdit()
        self.snd_gen_sample.setPlaceholderText("e.g. sounds/lowapp.wav or 0")
        self.snd_gen_sample.textChanged.connect(self._emit_changed)
        snd_form.addRow("snd_genesis_sample", self.snd_gen_sample)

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

    @staticmethod
    def _coord_spin(lo: float, hi: float, step: float) -> QDoubleSpinBox:
        sp = QDoubleSpinBox()
        sp.setRange(lo, hi)
        sp.setDecimals(2)
        sp.setSingleStep(step)
        # Three per row: let them shrink so the row label stays readable in a narrow panel.
        sp.setMinimumWidth(56)
        return sp

    def set_game_data_dir(self, path: Path | None) -> None:
        self._game_data_dir = path

    def set_sector_choices(self, sectors: list[tuple[int, str]]) -> None:
        self._loading = True
        try:
            cur = self.sec_type_combo.currentData()
            self.sec_type_combo.clear()
            for num, label in sectors:
                self.sec_type_combo.addItem(f"{num:03d} [{num:02X}] · {label}" if label else f"{num:03d} [{num:02X}]", num)
            if cur is not None:
                idx = self.sec_type_combo.findData(cur)
                if idx >= 0:
                    self.sec_type_combo.setCurrentIndex(idx)
        finally:
            self._loading = False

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
                return
            rec = self._record
            self.title_label.setText(f"{rec.id} · {rec.display_name}")
            self.title_label.setToolTip(f"Script: {rec.source or 'unsaved'}")
            self.id_spin.setValue(rec.id)
            self.name_edit.setText(rec.display_name)
            idx = self.model_combo.findText(rec.model, Qt.MatchFlag.MatchFixedString)
            self.model_combo.setCurrentIndex(idx if idx >= 0 else 0)
            s_idx = self.sec_type_combo.findData(rec.sec_type)
            if s_idx >= 0:
                self.sec_type_combo.setCurrentIndex(s_idx)
            self.sector_file_edit.setText(rec.sector_file)
            self.type_icon_edit.setText(rec.type_icon)
            self.prod_cost_spin.setValue(rec.production_cost)
            self.build_time_spin.setValue(-1.0 if rec.building_time is None else rec.building_time)
            self.desc_edit.setText(rec.building_description)
            for fid, cb in self.faction_checks.items():
                cb.setChecked(fid in rec.enabled_factions)
            self.energy_spin.setValue(rec.energy)
            self.power_spin.setValue(rec.power)
            self.shield_spin.setValue(rec.shield)
            self.radar_spin.setValue(rec.radar)
            for sp, val in zip(self.tint_spins, rec.tint):
                sp.setValue(val)
            self.pfx_edit.setPlainText("\n".join(f"{k} = {v}" for k, v in rec.particle_fx.items()))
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
        rec.sec_type = int(sec_data) if sec_data is not None else 0
        rec.sector_file = self.sector_file_edit.text().strip().replace("\\", "/")
        rec.type_icon = self.type_icon_edit.text().strip()
        rec.production_cost = self.prod_cost_spin.value()
        bt = self.build_time_spin.value()
        rec.building_time = None if bt < 0 else bt
        rec.building_description = self.desc_edit.text().strip()
        rec.enabled_factions = [fid for fid, cb in self.faction_checks.items() if cb.isChecked()]
        rec.energy = self.energy_spin.value()
        rec.power = self.power_spin.value()
        rec.shield = self.shield_spin.value()
        rec.radar = self.radar_spin.value()
        rec.tint = tuple(sp.value() for sp in self.tint_spins)
        pfx = {}
        for line in self.pfx_edit.toPlainText().splitlines():
            line = line.strip()
            if "=" in line:
                k, v = line.split("=", 1)
                k = k.strip().casefold()
                if k.startswith("particle_fx_") and v.strip():
                    pfx[k] = v.strip()
        rec.particle_fx = pfx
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

    def set_selected_flak_position(self, x: float, y: float, z: float) -> None:
        row = self.flak_list.currentRow()
        if self._record is None or not (0 <= row < len(self._record.guns)):
            return
        self._loading = True
        try:
            self.flak_pos[0].setValue(x)
            self.flak_pos[1].setValue(y)
            self.flak_pos[2].setValue(z)
            self._record.guns[row].pos = (x, y, z)
            self._update_flak_row_text(row)
        finally:
            self._loading = False
        self._emit_changed()

    def selected_flak_index(self) -> int:
        return self.flak_list.currentRow()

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
        is_gun = next((g for vid, _n, g in self._vehicles if vid == gun.vehicle), True)
        if self._record is not None and self._record.model.casefold() == "radar" and not is_gun:
            return make_type_badge_icon("radar", 18)
        return make_type_badge_icon("gun" if is_gun else "building", 18)

    def _format_flak_label(self, idx: int, gun: BuildingGun) -> str:
        vname = next((n for vid, n, _g in self._vehicles if vid == gun.vehicle), f"Vehicle {gun.vehicle}")
        x, y, z = gun.pos
        return f"#{idx} · {vname} ({gun.vehicle}) @ ({x:.0f}, {y:.0f}, {z:.0f})"

    def _update_flak_row_text(self, row: int) -> None:
        if self._record is not None and 0 <= row < len(self._record.guns):
            item = self.flak_list.item(row)
            if item is not None:
                item.setText(self._format_flak_label(row, self._record.guns[row]))
                item.setIcon(self._flak_icon(self._record.guns[row]))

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

    def _load_flak_fields(self, row: int) -> None:
        prev = self._loading
        self._loading = True
        try:
            has = self._record is not None and 0 <= row < len(self._record.guns)
            for w in (self.flak_vehicle_combo, *self.flak_pos, *self.flak_dir,
                      self.dup_flak_btn, self.rem_flak_btn, self.place_flak_btn,
                      self.flak_gizmo, self.gizmo_step):
                w.setEnabled(has)
            if not has:
                if self.place_flak_btn.isChecked():
                    self.place_flak_btn.setChecked(False)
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
        self._update_flak_row_text(row)
        self._emit_changed()

    def _set_flak_dir(self, vec: tuple[float, float, float]) -> None:
        for sp, val in zip(self.flak_dir, vec):
            sp.setValue(val)

    def _add_flak(self) -> None:
        if self._record is None:
            return
        default_vid = self._vehicles[0][0] if self._vehicles else 0
        self._record.guns.append(BuildingGun(vehicle=default_vid))
        self._rebuild_flak_list(select_row=len(self._record.guns) - 1)
        self._emit_changed()

    def _duplicate_flak(self) -> None:
        if self._record is None:
            return
        row = self.flak_list.currentRow()
        if not (0 <= row < len(self._record.guns)):
            return
        copy = deepcopy(self._record.guns[row])
        copy.pos = (copy.pos[0] + 60.0, copy.pos[1], copy.pos[2])
        self._record.guns.append(copy)
        self._rebuild_flak_list(select_row=len(self._record.guns) - 1)
        self._emit_changed()

    def remove_selected_flak(self) -> None:
        if self._record is None:
            return
        row = self.flak_list.currentRow()
        if not (0 <= row < len(self._record.guns)):
            return
        del self._record.guns[row]
        self._rebuild_flak_list(select_row=min(row, len(self._record.guns) - 1))
        self._emit_changed()

    def _pick_tint(self) -> None:
        initial = QColor(*(sp.value() for sp in self.tint_spins))
        color = QColorDialog.getColor(initial, self, "Building tint", QColorDialog.ColorDialogOption.ShowAlphaChannel)
        if color.isValid():
            self._loading = True
            try:
                for sp, val in zip(self.tint_spins, (color.red(), color.green(), color.blue(), color.alpha())):
                    sp.setValue(val)
            finally:
                self._loading = False
            self._emit_changed()

    def _browse_sector_file(self) -> None:
        start = str(self._game_data_dir / "Models" / "Sector") if self._game_data_dir else ""
        chosen, _ = QFileDialog.getOpenFileName(self, "Choose external .sector file", start, "Sector files (*.sector)")
        if not chosen:
            return
        path = Path(chosen)
        if self._game_data_dir is not None:
            try:
                rel = path.relative_to(self._game_data_dir)
                self.sector_file_edit.setText("Data/" + rel.as_posix())
                return
            except ValueError:
                pass
        self.sector_file_edit.setText(path.as_posix())

    def _emit_changed(self, *_args) -> None:
        if not self._loading:
            self.recordChanged.emit()
