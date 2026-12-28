"""Shared dialogs, subtype icons, audio preview and thumbnails for the Building editor."""

from __future__ import annotations

from copy import deepcopy
from functools import lru_cache
from pathlib import Path
from types import SimpleNamespace

from PySide6.QtCore import QPointF, QRectF, QSize, Qt, QTimer, QSignalBlocker
from PySide6.QtGui import (
    QColor, QFont, QIcon, QImage, QPainter, QPixmap,
)
from PySide6.QtWidgets import (
    QCheckBox, QComboBox, QDialog, QDialogButtonBox, QFileDialog, QFormLayout, QGroupBox,
    QHBoxLayout, QLabel, QLineEdit, QListWidget, QListWidgetItem,
    QApplication, QPushButton, QSizePolicy, QSpinBox, QSplitter, QVBoxLayout, QWidget,
)

from entity_designer.script_model import GUN_FREE_SIDE_THRESHOLD, read_script_file
from entity_designer.script_target_dialog import ScriptTargetDialog
from map_editor import bootstrap
from map_editor.render.sector_sprite import rasterize_sprite, sprite_input
from studio.exchange.portable import find_existing_path
from studio.rendering.turret_mounts import (  # noqa: F401  (re-exported for the Buildings tab)
    draw_gun_badge,
    gun_subtype_label,
    normalize_gun_subtype,
)
from studio.ui.style import theme_accent_color

from .building_store import (
    BUILDING_MODELS,
    BuildingGun,
    MAX_BUILDING_ID,
    BuildingRecord,
    VehicleInfo,
    apply_building_block_text,
    building_block_diff,
    format_building_block,
    read_existing_building_block,
    suggest_free_building_id,
)

# Compatibility note of each turret role (badge and labels: studio.rendering.turret_mounts).
GUN_SUBTYPE_COMPAT: dict[str, str] = {
    "flak": "Vanilla",
    "mg": "Vanilla key; the MG behavior is restored by OpenNeoUA",
    "radar": "OpenNeoUA only",
    "power": "OpenNeoUA only",
    "spawner": "OpenNeoUA only",
    "dummy": "OpenNeoUA only",
    "vehicle": "Not a gun: the turret slot expects a model = gun vehicle",
}


@lru_cache(maxsize=64)
def _gun_badge_pixmap(kind: str, size: int, rgb: tuple[int, int, int], ratio: float) -> QPixmap:
    pixmap = QPixmap(round(size * ratio), round(size * ratio))
    pixmap.setDevicePixelRatio(ratio)
    pixmap.fill(Qt.GlobalColor.transparent)
    painter = QPainter(pixmap)
    # Smooth ring and glyph: a small icon must not shrink the game glyph with nearest sampling.
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    painter.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform)
    draw_gun_badge(painter, QPointF(size / 2.0, size / 2.0), size * 0.86, kind, QColor(*rgb))
    painter.end()
    return pixmap


def make_gun_subtype_icon(kind: str, size: int = 20) -> QIcon:
    """List/browser icon with the same badge drawn in the 3D view."""
    color = theme_accent_color()
    app = QApplication.instance()
    ratio = max(1.0, app.devicePixelRatio()) if app is not None else 1.0
    return QIcon(_gun_badge_pixmap(kind, size, (color.red(), color.green(), color.blue()), ratio))


# ---------------------------------------------------------------------------
# New Building / Overwrite Building dialogs
# ---------------------------------------------------------------------------

class SectorPickerCombo(QComboBox):
    """SET sector combo that opens the shared 3D ``SectorPreviewDialog`` instead of a plain list."""

    def __init__(self, on_open_preview, parent=None) -> None:
        super().__init__(parent)
        self._on_open_preview = on_open_preview

    def showPopup(self) -> None:
        if callable(self._on_open_preview):
            self._on_open_preview()
        else:
            super().showPopup()


def sector_label(number: int, name: str = "") -> str:
    return f"{number:03d} [{number:02X}]" + (f" · {name}" if name else "")


class NewBuildingDialog(QDialog):
    """Prompt minimal required fields to create a new building, highlighting ID collisions in red."""

    SECTOR_PREVIEW = 180

    def __init__(
        self,
        parent,
        used_records: dict[int, BuildingRecord],
        sectors: list[tuple[int, str]],
        default_sector: int = 0,
        default_source: str = "",
        library=None,
        data_dir: Path | None = None,
    ) -> None:
        super().__init__(parent)
        self.setWindowTitle("New Building")
        self.resize(460, 260)
        self._used_records = used_records
        self._default_source = default_source
        self._library = library
        self._sectors = list(sectors)
        if data_dir is None:
            try:
                data_dir = bootstrap.game_data_dir()   # opened before the Buildings catalog loaded
            except (OSError, RuntimeError):
                data_dir = None
        self._data_dir = Path(data_dir) if data_dir is not None else None
        self._name_touched = False

        layout = QVBoxLayout(self)
        form = QFormLayout()
        form.setSpacing(8)

        suggested = suggest_free_building_id(used_records)
        id_row = QHBoxLayout()
        self.id_spin = QSpinBox()
        self.id_spin.setRange(1, MAX_BUILDING_ID)
        self.id_spin.setToolTip(f"new_building ID, 1-{MAX_BUILDING_ID}; vanilla stops at 127.")
        self.id_spin.setValue(suggested or MAX_BUILDING_ID)
        self.use_free_btn = QPushButton()
        self.use_free_btn.setToolTip("Apply the suggested free building slot ID")
        self.use_free_btn.clicked.connect(self._apply_suggested_id)
        id_row.addWidget(self.id_spin, 1)
        id_row.addWidget(self.use_free_btn)
        form.addRow("Building ID", id_row)

        self.id_status_label = QLabel()
        self.id_status_label.setWordWrap(True)
        form.addRow("", self.id_status_label)

        self.name_edit = QLineEdit(f"New Building {self.id_spin.value()}")
        self.name_edit.textEdited.connect(lambda _text: setattr(self, "_name_touched", True))
        form.addRow("Name", self.name_edit)

        self.model_combo = QComboBox()
        self.model_combo.addItems(BUILDING_MODELS)
        self.model_combo.setToolTip("Vanilla building classes.")
        form.addRow("Class", self.model_combo)

        self.sector_combo = SectorPickerCombo(self._open_sector_preview if library is not None else None)
        self.sector_combo.setToolTip("sec_type: the SET sector drawn for this building (vanilla).")
        for num, name in self._sectors:
            self.sector_combo.addItem(sector_label(num, name), int(num))
        idx = self.sector_combo.findData(int(default_sector))
        if idx >= 0:
            self.sector_combo.setCurrentIndex(idx)
        form.addRow("SET Sector", self.sector_combo)

        ext_row = QHBoxLayout()
        self.sector_file_edit = QLineEdit()
        self.sector_file_edit.setPlaceholderText("Data/Models/Sectors/.../*.sector")
        self.sector_file_edit.setToolTip("Optional external sector; it replaces the SET sector (sector 0 if it cannot load).")
        ext_row.addWidget(self.sector_file_edit, 1)
        self.browse_sector_btn = QPushButton("Browse")
        self.browse_sector_btn.setToolTip("Choose an external .sector file")
        self.browse_sector_btn.clicked.connect(self._browse_sector_file)
        ext_row.addWidget(self.browse_sector_btn)
        form.addRow("External", ext_row)

        src_label = QLabel(default_source or "(Default Buildings script)")
        form.addRow("Script File", src_label)
        layout.addLayout(form)

        self._ratio = max(1.0, self.devicePixelRatioF())
        self._sector_thumbs: dict[tuple[str, int], QImage | None] = {}
        self.sector_preview = QLabel()
        self.sector_preview.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.sector_preview.setFixedSize(self.SECTOR_PREVIEW, self.SECTOR_PREVIEW)
        self.sector_preview.setVisible(library is not None)
        layout.addWidget(self.sector_preview, 0, Qt.AlignmentFlag.AlignHCenter)
        self.sector_combo.currentIndexChanged.connect(self._update_sector_preview)
        self.sector_file_edit.textChanged.connect(self._on_sector_file_changed)
        self._update_sector_preview()

        buttons = QDialogButtonBox(
            QDialogButtonBox.StandardButton.Ok | QDialogButtonBox.StandardButton.Cancel
        )
        self.create_button = buttons.button(QDialogButtonBox.StandardButton.Ok)
        self.create_button.setText("Create Building")
        buttons.accepted.connect(self.accept)
        buttons.rejected.connect(self.reject)
        layout.addWidget(buttons)

        self.id_spin.valueChanged.connect(self._validate_id)
        if self.id_spin.lineEdit() is not None:
            self.id_spin.lineEdit().textChanged.connect(self._on_id_text_changed)
        self._validate_id()

    def _sector_file(self) -> str:
        return sector_file_text(self.sector_file_edit.text(), self._data_dir)

    def _on_sector_file_changed(self, _text: str) -> None:
        # sec_type is either a SET sector or an external file, never both.
        self.sector_combo.setEnabled(not self._sector_file())
        self._update_sector_preview()

    def _browse_sector_file(self) -> None:
        start = str(self._data_dir / "Models" / "Sectors") if self._data_dir else ""
        chosen, _ = QFileDialog.getOpenFileName(self, "Choose external .sector file", start, "Sector files (*.sector)")
        if chosen:
            self.sector_file_edit.setText(sector_file_reference(chosen, self._data_dir))

    def _update_sector_preview(self, *_args) -> None:
        if self._library is None:
            return
        sec = self.sector_combo.currentData()
        external = self._sector_file()
        if sec is None and not external:
            self.sector_preview.setPixmap(QPixmap())
            return
        key = (external, 0 if external or sec is None else int(sec))
        if key not in self._sector_thumbs:
            self._sector_thumbs[key] = render_sector_thumbnail(
                self._library, key[1], round(self.SECTOR_PREVIEW * self._ratio), external)
        image = self._sector_thumbs[key]
        if image is None:
            self.sector_preview.setPixmap(QPixmap())
            self.sector_preview.setText(f"No preview for {Path(external).name if external else f'sector {key[1]}'}")
            return
        pixmap = QPixmap.fromImage(image)
        pixmap.setDevicePixelRatio(self._ratio)
        self.sector_preview.setText("")
        self.sector_preview.setPixmap(pixmap)

    def _open_sector_preview(self) -> None:
        cur = self.sector_combo.currentData()
        dlg = SectorPreviewDialog(
            self, self._library, [], sectors=self._sectors,
            current_sector=int(cur) if cur is not None else 0,
            show_arc=False, title="Select SET Sector Preview",
        )
        if dlg.exec() == QDialog.DialogCode.Accepted:
            idx = self.sector_combo.findData(dlg.chosen_sector())
            if idx >= 0:
                self.sector_combo.setCurrentIndex(idx)

    def _current_typed_id(self) -> int:
        if self.id_spin.lineEdit() is not None:
            txt = self.id_spin.lineEdit().text().strip()
            if txt.isdigit():
                return int(txt)
        return self.id_spin.value()

    def _on_id_text_changed(self, text: str) -> None:
        self._validate_id(int(text) if text.strip().isdigit() else None)

    def _apply_suggested_id(self) -> None:
        free_id = suggest_free_building_id(self._used_records)
        if free_id is None:
            return
        self.id_spin.setValue(free_id)
        self._validate_id(free_id)

    def _validate_id(self, candidate: int | None = None) -> None:
        bid = self._current_typed_id() if candidate is None else int(candidate)
        free_id = suggest_free_building_id(self._used_records)
        existing = self._used_records.get(bid)
        self.use_free_btn.setText(f"Use Free Slot ({free_id})" if free_id is not None else "No Free Slot")
        if free_id is None and existing is not None:
            self.id_spin.setStyleSheet(
                "QSpinBox { border: 1.5px solid #e06060; background-color: rgba(224, 96, 96, 0.16); color: #ffb4b4; }"
            )
            self.id_status_label.setStyleSheet("color: #ff8080; font-weight: bold;")
            self.id_status_label.setText(f"All building slots 1-{MAX_BUILDING_ID} are taken.")
            self.use_free_btn.setEnabled(False)
            self.create_button.setEnabled(False)
        elif existing is not None:
            self.id_spin.setStyleSheet(
                "QSpinBox { border: 1.5px solid #e06060; background-color: rgba(224, 96, 96, 0.16); color: #ffb4b4; }"
            )
            self.id_status_label.setStyleSheet("color: #ff8080; font-weight: bold;")
            self.id_status_label.setText(
                f"ID {bid} is already taken by '{existing.display_name}'. "
                f"Suggested free slot: {free_id}"
            )
            self.use_free_btn.setEnabled(True)
            self.create_button.setEnabled(False)
        else:
            self.id_spin.setStyleSheet("")
            self.id_status_label.setStyleSheet("color: #7cd68b;")
            self.id_status_label.setText(f"Slot {bid} is available.")
            self.use_free_btn.setEnabled(bid != free_id)
            self.create_button.setEnabled(True)
            if not self._name_touched:
                with QSignalBlocker(self.name_edit):
                    self.name_edit.setText(f"New Building {bid}")

    def build_record(self) -> BuildingRecord:
        bid = self.id_spin.value()
        sec = self.sector_combo.currentData()
        external = self._sector_file()
        raw_name = self.name_edit.text().strip().replace(" ", "_") or f"New_Building_{bid}"
        model = self.model_combo.currentText() or "building"
        if external and model == "building":
            model = "sector"  # alias that marks .sector Buildings apart from vanilla ones
        return BuildingRecord(
            id=bid,
            source=self._default_source,
            name=raw_name,
            model=model,
            sec_type=0 if external or sec is None else int(sec),
            sector_file=external,
            energy=50000,
        )


class OverwriteBuildingDialog(ScriptTargetDialog):
    """Entity Designer style overwrite dialog for a ``new_building`` block (shared shell)."""

    def __init__(
        self,
        parent,
        scripts_dir: Path,
        record: BuildingRecord,
        original_id: int | None = None,
    ) -> None:
        super().__init__(parent, ("new_building",), "new_building")
        self.setWindowTitle("Overwrite Building")
        self.resize(820, 620)
        self._scripts_dir = scripts_dir
        self._record = record
        self.saved_path: Path | None = None
        self._source_text = ""
        self._existing_block = ""
        path, _existing = read_existing_building_block(scripts_dir, record, original_id=original_id)
        self.kind_combo.setEnabled(False)
        self.option.hide()
        self.preview_label.setText(
            "Editable Preview — the whole new_building block is written over the chosen "
            "definition, or appended when it is new. Edit the code before Apply.")
        mono = QFont("Consolas")
        mono.setStyleHint(QFont.StyleHint.Monospace)
        self.preview.setFont(mono)
        self.preview.setPlainText(format_building_block(record))
        self.id_spin.setValue(record.id if original_id is None else int(original_id))
        self.path_edit.setText(str(path))
        self.path_edit.textChanged.connect(self.refresh_preview)
        self.id_spin.valueChanged.connect(self.refresh_preview)
        self.preview.textChanged.connect(self._validate)
        self._load_script_blocks()
        self.refresh_preview()

    def _accepts_block(self, block) -> bool:
        return block.kind.casefold() == "new_building"

    def _target_block(self):
        return next((block for block in self._script_blocks
                     if block.object_id == self.id_spin.value()), None)

    def refresh_preview(self, *_args) -> None:
        self._load_script_blocks()
        path = Path(self.path_edit.text())
        try:
            self._source_text = read_script_file(path)[0] if path.is_file() else ""
        except (OSError, UnicodeError):
            self._source_text = ""
        block = self._target_block()
        if block is not None:
            lines = self._source_text.splitlines()
            self._existing_block = "\n".join(lines[block.start_line:block.end_line + 1])
            self.detected_name.setText(block.name or "(name not present)")
        else:
            self._existing_block = ""
            self.detected_name.setText("(new definition, appended)")
        self._validate()

    def _validate(self) -> bool:
        text = self.preview.toPlainText()
        code_lines = [raw.split(";", 1)[0].strip() for raw in text.splitlines() if raw.split(";", 1)[0].strip()]
        msg = ""
        if not Path(self.path_edit.text()).is_file():
            msg = "Choose an existing script file."
        elif not code_lines:
            msg = "Building block cannot be empty."
        elif not code_lines[0].casefold().startswith(f"new_building {self._record.id}"):
            msg = f"First line must start with 'new_building {self._record.id}'."
        elif code_lines[-1].casefold() != "end":
            msg = "Last line must be 'end'."
        if msg:
            self.error_label.setStyleSheet("color: #e06060")
            self.error_label.setText(msg)
        else:
            self.error_label.setStyleSheet("")
            self.error_label.setText(self._change_summary(text))
        self.apply_button.setEnabled(not msg)
        return not msg

    def _change_summary(self, text: str) -> str:
        if not self._existing_block:
            return "New definition: the block is appended to the script."
        diff = building_block_diff(self._existing_block, text).splitlines()
        added = sum(1 for line in diff if line.startswith("+") and not line.startswith("+++"))
        removed = sum(1 for line in diff if line.startswith("-") and not line.startswith("---"))
        return f"Changes: +{added} / -{removed} lines" if diff else "No changes from the saved block."

    def _apply(self) -> None:
        if not self._validate():
            return
        path = Path(self.path_edit.text())
        try:
            if read_script_file(path)[0] != self._source_text:
                raise ValueError(f"Script changed since preview: {path}")
            try:
                source = path.relative_to(self._scripts_dir).as_posix()
            except ValueError:
                source = str(path)
            target = self._target_block()
            self.saved_path = apply_building_block_text(
                self._scripts_dir,
                source,
                self.preview.toPlainText(),
                self._record.id,
                original_id=target.object_id if target is not None else None,
            )
        except (OSError, ValueError, UnicodeError) as exc:
            self.error_label.setStyleSheet("color: #e06060")
            self.error_label.setText(str(exc))
            return
        self.accept()


# ---------------------------------------------------------------------------
# Add Flak browser with 3D thumbnails, sorting and subtype icons
# ---------------------------------------------------------------------------

def sector_file_reference(path: str | Path, data_dir: Path | None = None) -> str:
    """``sec_type`` text for a chosen .sector file: the ``Data/...`` form the engine reads.

    Relative to the game data folder (the installed one when ``data_dir`` is not known yet),
    else from the last ``Data`` folder of the path; only a path with neither stays as it is.
    """
    path = Path(path)
    if data_dir is None:
        try:
            data_dir = bootstrap.game_data_dir()
        except (OSError, RuntimeError):
            data_dir = None
    if data_dir is not None:
        try:
            return "Data/" + path.resolve().relative_to(Path(data_dir).resolve()).as_posix()
        except (OSError, ValueError):
            pass
    parts = path.parts
    data = [i for i, part in enumerate(parts) if part.casefold() == "data"]
    if data and data[-1] + 1 < len(parts):
        return "/".join(("Data", *parts[data[-1] + 1:]))
    return path.as_posix()


def sector_file_text(text: str, data_dir: Path | None = None) -> str:
    """The External field as saved: ``Data/...`` stays, a full path becomes ``Data/...``."""
    text = text.strip().replace("\\", "/")
    return sector_file_reference(text, data_dir) if text and Path(text).is_absolute() else text


def render_sector_thumbnail(library, sector: int, pixels: int = 128, sector_file: str = "") -> QImage | None:
    """Isometric software render of SET sector ``sector`` (or external ``sector_file``) fitted to ``pixels``."""
    if library is None:
        return None
    try:
        return _render_mesh_thumbnail(library, library.sector_mesh(sector_file, int(sector)), pixels)
    except (OSError, ValueError, RuntimeError, IndexError, KeyError):
        return None


def render_vehicle_thumbnail(library, vehicle_id: int, pixels: int = 128) -> QImage | None:
    """Isometric software render of ``vehicle_id`` fitted to ``pixels`` x ``pixels`` (no upscaling)."""
    if library is None:
        return None
    try:
        return _render_mesh_thumbnail(library, library.vehicle_mesh(vehicle_id), pixels)
    except (OSError, ValueError, RuntimeError, IndexError):
        return None


def _render_mesh_thumbnail(library, mesh, pixels: int) -> QImage | None:
    if mesh is None or not mesh.faces:
        return None
    try:
        data = sprite_input(library, mesh, -45.0, 35.264, 1.0, target_size=(pixels, pixels))
        sprite = rasterize_sprite(data, library.tables, 1.0)
    except (OSError, ValueError, RuntimeError, IndexError):
        return None
    if sprite is None or sprite.image.isNull():
        return None
    return sprite.image


def _turret_limits_text(info: VehicleInfo) -> str:
    """gun_*_angle in engine units (1000 = 1 radian), as written in the script."""
    if max(info.gun_side_angle, info.gun_up_angle, info.gun_down_angle) <= 0:
        return "Fixed (no gun_*_angle)"
    side = ("free" if info.gun_side_angle > GUN_FREE_SIDE_THRESHOLD
            else f"{info.gun_side_angle:g}")
    return f"Side {side} · Up {info.gun_up_angle:g} · Down {info.gun_down_angle:g}"


def gun_compat_note(info: VehicleInfo) -> str:
    """Vanilla / OpenNeoUA compatibility of a turret entry (gun_type and model = module)."""
    if not info.is_gun:
        return GUN_SUBTYPE_COMPAT["vehicle"]
    note = GUN_SUBTYPE_COMPAT.get(info.effective_gun_type, "Vanilla")
    if info.model.casefold() == "module":
        note += "; model = module is an OpenNeoUA alias of gun"
    return note


class AddFlakDialog(QDialog):
    """Flak/module browser: 3D thumbnails, Map Editor badges, filter by role and sorting."""

    CARD_ICON = 132
    DETAIL_PREVIEW = 260

    def __init__(
        self,
        parent,
        catalog: dict[int, VehicleInfo],
        library=None,
        initial_vehicle_id: int | None = None,
    ) -> None:
        super().__init__(parent)
        self.setWindowTitle("Add / Choose Flak or Module")
        self.resize(1040, 680)
        self._catalog = dict(catalog)
        self._library = library
        self._ratio = max(1.0, self.devicePixelRatioF())
        self._thumb_cache: dict[tuple[int, int], QImage | None] = {}
        self._pending_thumbs: list[int] = []
        self._thumb_timer = QTimer(self)
        self._thumb_timer.setInterval(0)
        self._thumb_timer.timeout.connect(self._render_next_thumb_batch)

        root = QVBoxLayout(self)

        bar = QHBoxLayout()
        self.search_edit = QLineEdit()
        self.search_edit.setPlaceholderText("Search by ID or name")
        self.type_filter = QComboBox()
        self.type_filter.addItem("All Guns & Modules", "guns")
        for kind in ("flak", "mg", "radar", "power", "spawner", "dummy"):
            self.type_filter.addItem(make_gun_subtype_icon(kind, 18), gun_subtype_label(kind), kind)
            self.type_filter.setItemData(self.type_filter.count() - 1, GUN_SUBTYPE_COMPAT[kind],
                                         Qt.ItemDataRole.ToolTipRole)
        self.type_filter.addItem("All Vehicles", "all")

        self.sort_combo = QComboBox()
        self.sort_combo.addItem("Sort by ID", "id")
        self.sort_combo.addItem("Sort by Type", "type")
        self.sort_combo.addItem("Sort by Name", "name")

        bar.addWidget(QLabel("Search"))
        bar.addWidget(self.search_edit, 2)
        bar.addWidget(QLabel("Type"))
        bar.addWidget(self.type_filter, 1)
        bar.addWidget(QLabel("Order"))
        bar.addWidget(self.sort_combo, 1)
        root.addLayout(bar)

        body = QHBoxLayout()
        self.grid = QListWidget()
        self.grid.setViewMode(QListWidget.ViewMode.IconMode)
        self.grid.setResizeMode(QListWidget.ResizeMode.Adjust)
        self.grid.setMovement(QListWidget.Movement.Static)
        self.grid.setWrapping(True)
        self.grid.setUniformItemSizes(True)
        self.grid.setWordWrap(True)
        self.grid.setIconSize(QSize(self.CARD_ICON, self.CARD_ICON))
        self.grid.setGridSize(QSize(self.CARD_ICON + 36, self.CARD_ICON + 50))
        self.grid.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        body.addWidget(self.grid, 1)

        detail_box = QGroupBox("Selected Entry")
        detail_box.setFixedWidth(self.DETAIL_PREVIEW + 40)
        detail_layout = QVBoxLayout(detail_box)
        self.detail_preview = QLabel()
        self.detail_preview.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.detail_preview.setFixedSize(self.DETAIL_PREVIEW, self.DETAIL_PREVIEW)
        detail_layout.addWidget(self.detail_preview, 0, Qt.AlignmentFlag.AlignHCenter)
        self.detail_badge = QLabel()
        self.detail_badge.setAlignment(Qt.AlignmentFlag.AlignCenter)
        detail_layout.addWidget(self.detail_badge)
        self.detail_info = QLabel()
        self.detail_info.setWordWrap(True)
        self.detail_info.setTextFormat(Qt.TextFormat.RichText)
        detail_layout.addWidget(self.detail_info)
        detail_layout.addStretch(1)
        body.addWidget(detail_box)
        root.addLayout(body, 1)

        buttons = QDialogButtonBox(
            QDialogButtonBox.StandardButton.Ok | QDialogButtonBox.StandardButton.Cancel
        )
        self.add_button = buttons.button(QDialogButtonBox.StandardButton.Ok)
        self.add_button.setText("Add Selected")
        self.add_button.setEnabled(False)
        buttons.accepted.connect(self.accept)
        buttons.rejected.connect(self.reject)
        root.addWidget(buttons)

        self.search_edit.textChanged.connect(self._rebuild_grid)
        self.type_filter.currentIndexChanged.connect(self._rebuild_grid)
        self.sort_combo.currentIndexChanged.connect(self._rebuild_grid)
        self.grid.currentItemChanged.connect(self._update_detail)
        self.grid.itemDoubleClicked.connect(lambda _item: self.accept())

        self._rebuild_grid(select_id=initial_vehicle_id)

    def selected_vehicle_id(self) -> int | None:
        item = self.grid.currentItem()
        if item is None:
            return None
        return item.data(Qt.ItemDataRole.UserRole)

    def _thumbnail(self, vehicle_id: int, size: int) -> QImage | None:
        """Thumbnail rendered at the screen's physical pixels, cached per size."""
        pixels = round(size * self._ratio)
        key = (vehicle_id, pixels)
        if key not in self._thumb_cache:
            self._thumb_cache[key] = render_vehicle_thumbnail(self._library, vehicle_id, pixels)
        return self._thumb_cache[key]

    def _composed_card_icon(self, info: VehicleInfo) -> QIcon:
        size = self.CARD_ICON
        canvas = QPixmap(round(size * self._ratio), round(size * self._ratio))
        canvas.setDevicePixelRatio(self._ratio)
        canvas.fill(QColor(22, 26, 32))
        painter = QPainter(canvas)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        cached = self._thumb_cache.get((info.id, round(size * self._ratio)))
        if cached is not None:
            painter.drawImage(QRectF(0, 0, size, size), cached)
        else:
            painter.setPen(QColor(120, 130, 145))
            painter.drawText(QRectF(0, 0, size, size), Qt.AlignmentFlag.AlignCenter, f"#{info.id}")
        draw_gun_badge(painter, QPointF(size - 16, 16), 24.0, normalize_gun_subtype(info),
                       theme_accent_color())
        painter.end()
        return QIcon(canvas)

    def _filtered_entries(self) -> list[VehicleInfo]:
        query = self.search_edit.text().strip().casefold()
        mode = self.type_filter.currentData()
        entries: list[VehicleInfo] = []
        for info in self._catalog.values():
            subtype = normalize_gun_subtype(info)
            if mode == "guns" and not info.is_gun:
                continue
            if mode not in ("guns", "all") and (not info.is_gun or subtype != mode):
                continue
            if query:
                hay = f"{info.id} {info.display_name} {info.name} {subtype} {info.model}".casefold()
                if query not in hay:
                    continue
            entries.append(info)
        sort_mode = self.sort_combo.currentData()
        if sort_mode == "type":
            entries.sort(key=lambda v: (not v.is_gun, normalize_gun_subtype(v), v.id))
        elif sort_mode == "name":
            entries.sort(key=lambda v: (v.display_name.casefold(), v.id))
        else:
            entries.sort(key=lambda v: (not v.is_gun, v.id))
        return entries

    def _rebuild_grid(self, *_args, select_id: int | None = None) -> None:
        current_id = select_id if select_id is not None else self.selected_vehicle_id()
        self.grid.clear()
        self._pending_thumbs.clear()
        selected_item = None
        card_pixels = round(self.CARD_ICON * self._ratio)
        for info in self._filtered_entries():
            subtype = normalize_gun_subtype(info)
            item = QListWidgetItem(
                self._composed_card_icon(info),
                f"{info.id} · {info.display_name}\n[{gun_subtype_label(subtype)}]",
            )
            item.setData(Qt.ItemDataRole.UserRole, info.id)
            item.setToolTip(gun_compat_note(info))
            self.grid.addItem(item)
            if self._library is not None and (info.id, card_pixels) not in self._thumb_cache:
                self._pending_thumbs.append(info.id)
            if current_id is not None and info.id == current_id:
                selected_item = item
        if selected_item is None and self.grid.count():
            selected_item = self.grid.item(0)
        if selected_item is not None:
            self.grid.setCurrentItem(selected_item)
        else:
            self._update_detail(None)
        if self._pending_thumbs and not self._thumb_timer.isActive():
            self._thumb_timer.start()

    def _render_next_thumb_batch(self) -> None:
        """Render one card per tick so the browser stays responsive while it fills in."""
        if self._library is None or not self._pending_thumbs:
            self._thumb_timer.stop()
            return
        vid = self._pending_thumbs.pop(0)
        if self._thumbnail(vid, self.CARD_ICON) is None or vid not in self._catalog:
            return
        for row in range(self.grid.count()):
            item = self.grid.item(row)
            if item.data(Qt.ItemDataRole.UserRole) == vid:
                item.setIcon(self._composed_card_icon(self._catalog[vid]))
                break

    def render_all_thumbnails(self) -> None:
        """Render any queued thumbnails synchronously (useful in headless tests)."""
        while self._pending_thumbs:
            self._render_next_thumb_batch()

    def _update_detail(self, current: QListWidgetItem | None, _prev=None) -> None:
        if current is None:
            self.add_button.setEnabled(False)
            self.detail_preview.setPixmap(QPixmap())
            self.detail_preview.setText("No matching entry")
            self.detail_badge.setPixmap(QPixmap())
            self.detail_info.setText("")
            return
        vid = current.data(Qt.ItemDataRole.UserRole)
        info = self._catalog.get(vid)
        self.add_button.setEnabled(info is not None)
        if info is None:
            return
        image = self._thumbnail(vid, self.DETAIL_PREVIEW) if self._library is not None else None
        if image is not None:
            pixmap = QPixmap.fromImage(image)
            pixmap.setDevicePixelRatio(self._ratio)
            self.detail_preview.setText("")
            self.detail_preview.setPixmap(pixmap)
        else:
            self.detail_preview.setPixmap(QPixmap())
            self.detail_preview.setText(f"No 3D mesh for #{vid}")
        subtype = normalize_gun_subtype(info)
        self.detail_badge.setPixmap(make_gun_subtype_icon(subtype, 30).pixmap(30, 30))
        self.detail_info.setText(
            f"<b>{info.display_name}</b> (ID {info.id})<br>"
            f"Model: {info.model or '-'} · Type: {gun_subtype_label(subtype)}<br>"
            f"Turret limits: {_turret_limits_text(info)}<br>"
            f"Compatibility: {gun_compat_note(info)}"
        )


# ---------------------------------------------------------------------------
# Shared Sector Preview dialog (used for SET sector combo & Browse external .sector)
# ---------------------------------------------------------------------------

class SectorPreviewDialog(QDialog):
    """Preview a SET sector or external ``.sector`` in 3D together with active building flaks."""

    def __init__(
        self,
        parent,
        library,
        flaks: list[BuildingGun],
        *,
        sectors: list[tuple[int, str]] | None = None,
        current_sector: int = 0,
        external_path: str = "",
        external_mesh=None,
        limits_provider=None,
        kinds: list[str] | None = None,
        selected_flak: int = -1,
        show_arc: bool = True,
        title: str = "Select SET Sector Preview",
    ) -> None:
        super().__init__(parent)
        self.setWindowTitle(title)
        self.resize(920, 620)
        self._library = library
        self._flaks = [deepcopy(g) for g in flaks]
        self._limits_provider = limits_provider
        self._kinds = list(kinds) if kinds is not None else ["flak"] * len(self._flaks)
        self._selected_flak = selected_flak
        self._show_arc = bool(show_arc)
        self._external_mesh = external_mesh
        self._external_path = external_path
        self._chosen_sector = int(current_sector)
        self._framed = False

        from .viewport import SectorViewport

        root = QVBoxLayout(self)
        body = QHBoxLayout()
        root.addLayout(body, 1)

        if external_mesh is None and sectors is not None:
            left = QWidget()
            left.setMinimumWidth(270)
            left.setMaximumWidth(330)
            left_layout = QVBoxLayout(left)
            left_layout.setContentsMargins(0, 0, 0, 0)
            self.search_edit = QLineEdit()
            self.search_edit.setPlaceholderText("Search sector ID or name…")
            left_layout.addWidget(self.search_edit)
            self.sector_list = QListWidget()
            left_layout.addWidget(self.sector_list, 1)
            body.addWidget(left)
            self._all_sectors = list(sectors)
            self.search_edit.textChanged.connect(self._filter_sectors)
            self.sector_list.currentItemChanged.connect(self._on_sector_item_changed)
            self.sector_list.itemDoubleClicked.connect(lambda _it: self.accept())
        else:
            self.search_edit = None
            self.sector_list = None
            self._all_sectors = []

        right = QVBoxLayout()
        info_bar = QHBoxLayout()
        self.preview_info = QLabel()
        self.arc_toggle = QCheckBox("Show Turret Limits")
        self.arc_toggle.setChecked(self._show_arc)
        self.arc_toggle.toggled.connect(self._on_arc_toggled)
        info_bar.addWidget(self.preview_info, 1)
        info_bar.addWidget(self.arc_toggle)
        right.addLayout(info_bar)

        self.viewport = SectorViewport()
        self.viewport.setMinimumSize(460, 400)
        # Turret overlay without the cell grid; the mouse only moves the camera here.
        self.viewport.set_building_mode(True)
        right.addWidget(self.viewport, 1)
        body.addLayout(right, 1)

        buttons = QDialogButtonBox(
            QDialogButtonBox.StandardButton.Apply | QDialogButtonBox.StandardButton.Cancel
        )
        self.apply_btn = buttons.button(QDialogButtonBox.StandardButton.Apply)
        self.apply_btn.clicked.connect(self.accept)
        buttons.rejected.connect(self.reject)
        root.addWidget(buttons)

        if self.sector_list is not None:
            self._filter_sectors()
        else:
            self._show_external_preview()

    def chosen_sector(self) -> int:
        return self._chosen_sector

    def _filter_sectors(self) -> None:
        if self.sector_list is None:
            return
        query = self.search_edit.text().strip().casefold() if self.search_edit else ""
        self.sector_list.blockSignals(True)
        self.sector_list.clear()
        target_item = None
        for num, name in self._all_sectors:
            label = sector_label(num, name)
            if query and query not in label.casefold():
                continue
            item = QListWidgetItem(label)
            item.setData(Qt.ItemDataRole.UserRole, int(num))
            self.sector_list.addItem(item)
            if int(num) == self._chosen_sector:
                target_item = item
        if target_item is None and self.sector_list.count():
            target_item = self.sector_list.item(0)
        self.sector_list.blockSignals(False)
        if target_item is not None:
            self.sector_list.setCurrentItem(target_item)
            self._on_sector_item_changed(target_item)

    def _on_sector_item_changed(self, current: QListWidgetItem | None, _prev=None) -> None:
        if current is None:
            return
        sec_num = int(current.data(Qt.ItemDataRole.UserRole))
        self._chosen_sector = sec_num
        self.preview_info.setText(
            f"SET sector {sec_num:03d} [{sec_num:02X}] · {len(self._flaks)} flak(s)"
        )
        self._show_preview(reset=not self._framed)
        self._refresh_flak_overlay()

    def _show_external_preview(self) -> None:
        name = Path(self._external_path).name if self._external_path else "External Sector"
        self.preview_info.setText(f"{name} · {len(self._flaks)} flak(s)")
        self._show_preview(reset=True)
        self._refresh_flak_overlay()

    def _show_preview(self, reset: bool) -> None:
        """Same call path as the Sector Editor view: a one-cell map document plus the sector mesh."""
        if self._library is None:
            return
        try:
            mesh = self._external_mesh
            if self._flaks:
                # The building's own turret models ride on whichever sector is being tried.
                sector = mesh if mesh is not None else self._library.sector_mesh("", self._chosen_sector)
                mesh = self._library.with_mounts(sector, guns=self._flaks)
            self.viewport.show_sector(self._library, self._chosen_sector, reset=reset,
                                      mesh_override=mesh)
        except (OSError, ValueError, RuntimeError, IndexError, KeyError):
            return
        self._framed = self._framed or (reset and self.viewport.isVisible())

    def showEvent(self, event) -> None:
        super().showEvent(event)
        # Frame the camera once the viewport has its real size.
        if not self._framed:
            self._show_preview(reset=True)

    def _on_arc_toggled(self, checked: bool) -> None:
        self._show_arc = bool(checked)
        self._refresh_flak_overlay()

    def _refresh_flak_overlay(self) -> None:
        limits = None
        if 0 <= self._selected_flak < len(self._flaks) and callable(self._limits_provider):
            limits = self._limits_provider(self._flaks[self._selected_flak])
        # Read-only preview: highlight the selected turret without the move/rotate handles.
        self.viewport.set_flak_mounts(
            self._flaks,
            -1,
            limits=limits,
            kinds=self._kinds,
            show_arc=self._show_arc,
            selected_set=[self._selected_flak] if 0 <= self._selected_flak < len(self._flaks) else [],
        )

    def closeEvent(self, event) -> None:
        self.viewport.stop_rendering()
        super().closeEvent(event)

    def accept(self) -> None:
        self.viewport.stop_rendering()
        super().accept()

    def reject(self) -> None:
        self.viewport.stop_rendering()
        super().reject()


# ---------------------------------------------------------------------------
# Type Icon browser dialog & pixmap helper (reusing Entity Designer IconAtlas)
# ---------------------------------------------------------------------------

def render_type_icon_pixmap(data_dir: Path | None, symbol: str, target_size: int = 24) -> QPixmap:
    """Resolve ``type_icon`` symbol from ``TYPE_NS.FON`` + ``H_FINDER`` into a crisp QPixmap."""
    if data_dir is None or not symbol.strip():
        return QPixmap()
    try:
        from studio.formats.font_def import locate_icon_file, looks_like_icon_path
        if looks_like_icon_path(symbol):
            from studio.rendering.status_icons import type_icon_file_image
            found = locate_icon_file(data_dir, symbol)
            img = type_icon_file_image(str(found)) if found is not None else QImage()
            if img.isNull():
                return QPixmap()
            return QPixmap.fromImage(img).scaled(
                target_size, target_size,
                Qt.AspectRatioMode.KeepAspectRatio,
                Qt.TransformationMode.FastTransformation,
            )
        from entity_designer.icon_selector_panel import cell_icon, page_image
        from entity_designer.type_icons import load_atlas, parse_symbol
        from map_editor.core.resource_catalog import preview_image

        code = parse_symbol(symbol)
        if code is None:
            return QPixmap()

        def image_size(path: Path) -> tuple[int, int]:
            img = preview_image(Path(path))
            return img.width(), img.height()

        atlas = load_atlas(data_dir, image_size)
        if atlas is None:
            return QPixmap()
        cell = atlas.cell_of_key(code)
        if cell is None:
            return QPixmap()
        page_path = atlas.extra_path if atlas.in_extra(cell) else atlas.image_path
        img, _empty = cell_icon(page_image(page_path), atlas, cell)
        return QPixmap.fromImage(img).scaled(
            target_size, target_size,
            Qt.AspectRatioMode.KeepAspectRatio,
            Qt.TransformationMode.FastTransformation,
        )
    except Exception:
        return QPixmap()


class BuildingTypeIconDialog(QDialog):
    """Browse ``H_FINDER`` icon levels using ``IconAtlasView`` and pick ``type_icon``."""

    def __init__(self, parent, data_dir: Path, current_symbol: str = "") -> None:
        super().__init__(parent)
        self.setWindowTitle("Browse Type Icon (H_FINDER)")
        self.resize(780, 560)
        self._data_dir = data_dir
        self._atlas = None
        self._pages: dict[str, QImage] = {}

        from entity_designer.icon_selector_panel import IconAtlasView, page_image
        from entity_designer.type_icons import load_atlas, parse_symbol, symbol_text
        from map_editor.core.resource_catalog import preview_image

        self._parse_symbol = parse_symbol
        self._symbol_text = symbol_text

        layout = QVBoxLayout(self)
        top = QHBoxLayout()
        self.page_combo = QComboBox()
        self.page_combo.addItem("Original (H_FINDER)", "base")
        self.symbol_edit = QLineEdit(current_symbol.strip())
        self.symbol_edit.setPlaceholderText("e.g. I, V, ^, U+00EC")
        self.preview_thumb = QLabel()
        self.preview_thumb.setFixedSize(28, 28)
        self.preview_thumb.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.status_label = QLabel()

        top.addWidget(QLabel("Page"))
        top.addWidget(self.page_combo)
        top.addWidget(QLabel("Symbol"))
        top.addWidget(self.symbol_edit)
        self.file_button = QPushButton("File...")
        self.file_button.setToolTip(
            "Use an image file (.svg, .png, .ilbm, .iff) below Data as type_icon "
            "instead of a symbol of the font page.")
        self.file_button.clicked.connect(self._choose_file)
        top.addWidget(self.file_button)
        top.addWidget(self.preview_thumb)
        top.addWidget(self.status_label, 1)
        layout.addLayout(top)

        self.atlas_view = IconAtlasView()
        layout.addWidget(self.atlas_view, 1)

        buttons = QDialogButtonBox(
            QDialogButtonBox.StandardButton.Apply | QDialogButtonBox.StandardButton.Cancel
        )
        self.apply_btn = buttons.button(QDialogButtonBox.StandardButton.Apply)
        self.apply_btn.clicked.connect(self.accept)
        buttons.rejected.connect(self.reject)
        layout.addWidget(buttons)

        def image_size(path: Path) -> tuple[int, int]:
            img = preview_image(Path(path))
            return img.width(), img.height()

        atlas = load_atlas(data_dir, image_size)
        self._atlas = atlas
        if atlas is not None:
            self._pages["base"] = page_image(atlas.image_path)
            if atlas.extra_path is not None:
                self._pages["extra"] = page_image(atlas.extra_path)
                self.page_combo.addItem("OpenNeoUA (H_FINDER_OpenNeoUA)", "extra")
            self._show_page("base")
            code = parse_symbol(current_symbol)
            if code is not None:
                cell = atlas.cell_of_key(code)
                if cell is not None:
                    page = "extra" if atlas.in_extra(cell) else "base"
                    idx = self.page_combo.findData(page)
                    if idx >= 0:
                        self.page_combo.setCurrentIndex(idx)
                        self._show_page(page)
                    self.atlas_view.set_selected(cell)
        else:
            self.status_label.setText("TYPE_NS.FON / H_FINDER atlas not found.")

        self.page_combo.currentIndexChanged.connect(lambda: self._show_page(self.page_combo.currentData()))
        self.atlas_view.cellPicked.connect(self._on_cell_picked)
        self.symbol_edit.textChanged.connect(self._on_symbol_changed)
        self._refresh_preview()

    def selected_symbol(self) -> str:
        return self.symbol_edit.text().strip()

    def _choose_file(self) -> None:
        from studio.formats.font_def import find_existing_path
        start = (find_existing_path(self._data_dir, "Graphics", "UnitIcons")
                 or find_existing_path(self._data_dir, "Graphics") or self._data_dir)
        chosen, _ = QFileDialog.getOpenFileName(
            self, "Type icon file", str(start), "Icons (*.svg *.png *.ilbm *.iff)")
        if not chosen:
            return
        try:
            relative = Path(chosen).resolve().relative_to(Path(self._data_dir).resolve())
        except ValueError:
            self.status_label.setText("The icon file must be inside the game Data folder.")
            return
        self.symbol_edit.setText(relative.as_posix())

    def _show_page(self, page: str) -> None:
        if self._atlas is None or page not in self._pages:
            return
        self.atlas_view.set_atlas(self._atlas, self._pages[page], page=page)

    def _on_cell_picked(self, col: int, row: int) -> None:
        self.atlas_view.set_selected((col, row))
        if self._atlas is None:
            return
        keys = self._atlas.keys_on((col, row))
        if keys:
            sym = self._symbol_text(keys[0].code)
            with QSignalBlocker(self.symbol_edit):
                self.symbol_edit.setText(sym)
            self._refresh_preview()
        else:
            self.status_label.setText(f"Cell ({col}, {row}) has no key bound in TYPE_NS.FON.")

    def _on_symbol_changed(self, text: str) -> None:
        if self._atlas is not None:
            code = self._parse_symbol(text)
            if code is not None:
                cell = self._atlas.cell_of_key(code)
                if cell is not None:
                    page = "extra" if self._atlas.in_extra(cell) else "base"
                    if self.page_combo.currentData() != page:
                        idx = self.page_combo.findData(page)
                        if idx >= 0:
                            with QSignalBlocker(self.page_combo):
                                self.page_combo.setCurrentIndex(idx)
                            self._show_page(page)
                    self.atlas_view.set_selected(cell)
        self._refresh_preview()

    def _refresh_preview(self) -> None:
        sym = self.selected_symbol()
        pix = render_type_icon_pixmap(self._data_dir, sym, target_size=24)
        if not pix.isNull():
            self.preview_thumb.setPixmap(pix)
            self.status_label.setText(f"Symbol: {sym}")
        else:
            self.preview_thumb.setPixmap(QPixmap())
            self.status_label.setText("No icon preview" if sym else "Type or click a cell")


# ---------------------------------------------------------------------------
# Building Briefing dialog (embeds Entity Designer BriefingControls + Preview)
# ---------------------------------------------------------------------------

class BuildingBriefingDialog(QDialog):
    """Window wrapper around Entity Designer's BriefingControls & BriefingPreview."""

    def __init__(
        self,
        parent,
        library,
        record: BuildingRecord,
    ) -> None:
        super().__init__(parent)
        self.setWindowTitle(f"Briefing Preview & Framing — {record.display_name}")
        self.setWindowFlag(Qt.WindowType.WindowMaximizeButtonHint, True)
        screen = (parent.screen() if parent is not None and parent.screen() is not None
                  else QApplication.primaryScreen())
        if screen is not None:
            avail = screen.availableGeometry()
            w = min(max(1220, int(avail.width() * 0.84)), avail.width() - 48)
            h = min(max(780, int(avail.height() * 0.84)), avail.height() - 64)
            self.resize(w, h)
        else:
            self.resize(1280, 820)
        self.setMinimumSize(980, 660)

        from entity_designer.briefing import BriefingControls, BriefingPreview

        bx, by, bz = record.briefing_xyz
        self._project = SimpleNamespace(
            target_category="building",
            legacy=None,
            briefing_size_enabled=record.briefing_size >= 1.0,
            briefing_size=float(record.briefing_size if record.briefing_size >= 1.0 else 100.0),
            briefing_xyz_enabled=any(abs(v) > 1e-6 for v in record.briefing_xyz),
            briefing_x=float(bx),
            briefing_y=float(by),
            briefing_z=float(bz),
            gun_points_enabled=bool(record.guns),
            gun_points=[
                SimpleNamespace(gun_type=g.vehicle, position=g.pos, direction=g.direction)
                for g in record.guns
            ],
            model_scale_x=1.0,
            model_scale_y=1.0,
            model_scale_z=1.0,
        )

        # Build building base + decoration faces cleanly for BriefingPreview's renderer.
        faces = ()
        if library is not None:
            try:
                bdef = library.buildings.get(record.id)
                if bdef is not None:
                    sec_mesh = library.tinted_mesh(library.definition_mesh(bdef), record.tint)
                    dec_mesh = library.building_decoration_mesh(record.id)
                    faces = sec_mesh.faces + dec_mesh.faces
                else:
                    sec_mesh = library.sector_mesh(record.sector_file, record.sec_type)
                    faces = sec_mesh.faces
            except (OSError, ValueError, RuntimeError, IndexError):
                faces = ()

        dialog = self

        class _Host(QWidget):
            def __init__(self, parent_dialog):
                super().__init__(parent_dialog)
                self.project = parent_dialog._project
                self.family = None
                self._current_owner = 1
                self._syncing = False
                self.viewport = SimpleNamespace(_building_structure=(library, faces))

            @staticmethod
            def _push_undo() -> None:
                pass

            @staticmethod
            def _set_modified(_dirty: bool = True) -> None:
                pass

            @staticmethod
            def _sync_all() -> None:
                dialog.briefing_tab.sync()
                dialog.briefing_preview.refresh()

            @staticmethod
            def _set_mounted_flak_preview(renderer, mounts) -> None:
                renderer.set_mounted_flak(library, mounts if library is not None else ())

        self._host = _Host(self)
        self._host.hide()
        self.briefing_tab = BriefingControls(self._host)
        self.briefing_preview = BriefingPreview(self._host)
        self._host.briefing_tab = self.briefing_tab
        self._host.briefing_preview = self.briefing_preview

        root = QVBoxLayout(self)
        root.setContentsMargins(10, 10, 10, 10)
        root.setSpacing(8)
        splitter = QSplitter(Qt.Orientation.Horizontal)
        splitter.setChildrenCollapsible(False)
        self.briefing_tab.setMinimumWidth(295)
        self.briefing_tab.setMaximumWidth(380)
        self.briefing_tab.zoom_box.setChecked(True)
        splitter.addWidget(self.briefing_tab)
        splitter.addWidget(self.briefing_preview)
        splitter.setStretchFactor(0, 0)
        splitter.setStretchFactor(1, 1)
        splitter.setSizes([315, max(760, self.width() - 340)])
        root.addWidget(splitter, 1)

        buttons = QDialogButtonBox(
            QDialogButtonBox.StandardButton.Apply | QDialogButtonBox.StandardButton.Cancel
        )
        apply_btn = buttons.button(QDialogButtonBox.StandardButton.Apply)
        apply_btn.clicked.connect(self.accept)
        buttons.rejected.connect(self.reject)
        root.addWidget(buttons)

        self._captured_preview: QPixmap | None = None
        self.briefing_tab.sync()
        self.briefing_preview.refresh()

    def accept(self) -> None:  # noqa: N802
        shot = QPixmap()
        preview = self.briefing_preview
        try:
            shot = preview.render_briefing_snapshot(width=1120, crop_box=True)
        except Exception:
            shot = QPixmap()
        if shot.isNull():
            shot = preview.grab()
        self._captured_preview = shot
        super().accept()

    def captured_preview(self) -> QPixmap | None:
        return self._captured_preview

    def result_briefing(self) -> tuple[float, tuple[float, float, float]]:
        size = float(self._project.briefing_size) if self._project.briefing_size_enabled else -1.0
        xyz = (
            (float(self._project.briefing_x), float(self._project.briefing_y), float(self._project.briefing_z))
            if self._project.briefing_xyz_enabled
            else (0.0, 0.0, 0.0)
        )
        return size, xyz


# ---------------------------------------------------------------------------
# Game sound scanner & real-time FX preview player
# ---------------------------------------------------------------------------

def scan_game_sounds(data_dir: Path | None) -> list[tuple[str, Path]]:
    """Return sorted ``(script_sample_path, absolute_path)`` for all WAV files in ``Sounds``."""
    if data_dir is None or not Path(data_dir).is_dir():
        return []
    data_root = Path(data_dir)
    sounds_dir = find_existing_path(data_root, "Sounds") or (data_root / "Sounds")
    if not sounds_dir.is_dir():
        return []
    found: dict[str, tuple[str, Path]] = {}
    for wav in sounds_dir.rglob("*"):
        if wav.is_file() and wav.suffix.casefold() == ".wav":
            rel = wav.relative_to(data_root).as_posix()
            # Keep conventional lowercase "sounds/..." prefix like engine scripts.
            if rel.casefold().startswith("sounds/"):
                rel = "sounds/" + rel[len("sounds/"):]
            found[rel.casefold()] = (rel, wav)
    return sorted(found.values(), key=lambda item: item[0].casefold())


class BuildingSoundPreviewer:
    """Thin wrapper around Entity Designer's ``FxSoundPlayer`` synced with toolbar volume/mute."""

    def __init__(self, data_dir: Path | None = None) -> None:
        from entity_designer.fx_audio import FxSoundPlayer

        self._data_dir = Path(data_dir) if data_dir else None
        self.player = FxSoundPlayer(resolver=self._resolve)

    def set_game_data_dir(self, data_dir: Path | None) -> None:
        self._data_dir = Path(data_dir) if data_dir else None

    def _resolve(self, sample: str) -> Path | None:
        if self._data_dir is None or not sample:
            return None
        parts = [p for p in Path(sample.replace("\\", "/")).parts if p not in ("", ".")]
        if not parts:
            return None
        return find_existing_path(self._data_dir, *parts)

    def sync_audio_control(self, gain: float, muted: bool) -> None:
        self.player.set_muted(bool(muted))
        self.player.set_user_gain(float(gain))

    def play_sample(self, sample: str, volume: int = 127, pitch: int = 0) -> None:
        from entity_designer.destruction_fx import SoundSpec

        text = (sample or "").strip()
        if not text:
            self.player.stop_all()
            return
        vol = 127 if volume is None or volume < 0 else min(127, int(volume))
        spec = SoundSpec(sample=text, volume=vol, pitch=int(pitch), fade=(0, 0))
        self.player.play_once(spec, pitch=int(pitch))

    def stop(self) -> None:
        self.player.stop_all()

    def close(self) -> None:
        self.player.close()


# ---------------------------------------------------------------------------
# Particle FX Catalog Dialog (built-in presets + script particle_fx_* scan)
# ---------------------------------------------------------------------------

BUILTIN_PARTICLE_FX_PRESETS: tuple[tuple[str, str, dict[str, str]], ...] = (
    (
        "Smoke Column (Rise)",
        "Classic rising dark-grey smoke plume for chimneys and power stations.",
        {
            "particle_fx_mode": "rise",
            "particle_fx_size": "35~55",
            "particle_fx_growth": "2.2",
            "particle_fx_rise_speed": "28",
            "particle_fx_duration": "1800~2600",
            "particle_fx_count": "2~4",
            "particle_fx_drift": "18",
            "particle_fx_intensity": "45",
            "particle_fx_tint": "140|145|152|210",
            "particle_fx_fade_inout": "200|600",
        },
    ),
    (
        "Heavy Industrial Smoke",
        "Dense slow-rising dark smoke with wide drift.",
        {
            "particle_fx_mode": "rise",
            "particle_fx_size": "50~80",
            "particle_fx_growth": "2.8",
            "particle_fx_rise_speed": "22",
            "particle_fx_duration": "2400~3400",
            "particle_fx_count": "3~5",
            "particle_fx_drift": "28",
            "particle_fx_intensity": "70",
            "particle_fx_tint": "80|82|88|230",
            "particle_fx_fade_inout": "250|800",
        },
    ),
    (
        "Steam Vent (Rise)",
        "Bright white fast-rising steam puff.",
        {
            "particle_fx_mode": "rise",
            "particle_fx_size": "24~40",
            "particle_fx_growth": "2.0",
            "particle_fx_rise_speed": "45",
            "particle_fx_duration": "900~1400",
            "particle_fx_count": "2~3",
            "particle_fx_drift": "12",
            "particle_fx_intensity": "35",
            "particle_fx_tint": "235|242|250|190",
            "particle_fx_fade_inout": "120|450",
        },
    ),
    (
        "Radioactive Mist (Sulgogar)",
        "Toxic green rising spores / mist for Sulgogar structures.",
        {
            "particle_fx_mode": "rise",
            "particle_fx_size": "28~46",
            "particle_fx_growth": "1.9",
            "particle_fx_rise_speed": "20",
            "particle_fx_duration": "1600~2400",
            "particle_fx_count": "2~4",
            "particle_fx_drift": "24",
            "particle_fx_intensity": "40",
            "particle_fx_tint": "110|235|120|185",
            "particle_fx_fade_inout": "250|650",
        },
    ),
    (
        "Fire & Sparks (Periodic)",
        "Periodic orange spark bursts for reactors and foundries.",
        {
            "particle_fx_mode": "periodic",
            "particle_fx_interval": "350~750",
            "particle_fx_duration": "450~800",
            "particle_fx_count": "3~6",
            "particle_fx_chance": "90",
            "particle_fx_size": "16~28",
            "particle_fx_random_max_offset": "35|15|35",
            "particle_fx_tint": "255|165|55|235",
            "particle_fx_fade_inout": "80|300",
        },
    ),
    (
        "Plasma Core Glow (Persistent)",
        "Continuous cyan energy glow anchored to the building.",
        {
            "particle_fx_mode": "persistent",
            "particle_fx_size": "45~60",
            "particle_fx_spin": "90",
            "particle_fx_tint": "95|215|255|215",
            "particle_fx_fade_inout": "200|200",
        },
    ),
    (
        "Warning Beacon Pulse (Periodic)",
        "Slow red beacon pulse for radar and defense towers.",
        {
            "particle_fx_mode": "periodic",
            "particle_fx_interval": "900~1100",
            "particle_fx_duration": "500~650",
            "particle_fx_count": "1",
            "particle_fx_chance": "100",
            "particle_fx_size": "30~36",
            "particle_fx_tint": "255|75|75|230",
            "particle_fx_fade_inout": "100|350",
        },
    ),
)


def _parse_pfx_tint(raw: str) -> QColor:
    parts = [p.strip() for p in (raw or "").replace(",", "|").split("|") if p.strip()]
    nums: list[int] = []
    for p in parts[:4]:
        try:
            nums.append(max(0, min(255, int(float(p)))))
        except ValueError:
            pass
    if len(nums) >= 3:
        return QColor(nums[0], nums[1], nums[2], nums[3] if len(nums) >= 4 else 220)
    return QColor(180, 200, 220, 210)


def _parse_pfx_range(raw: str, default: tuple[float, float]) -> tuple[float, float]:
    parts = [p.strip() for p in (raw or "").split("~") if p.strip()]
    try:
        if len(parts) == 2:
            a, b = float(parts[0]), float(parts[1])
            return (min(a, b), max(a, b))
        if len(parts) == 1:
            a = float(parts[0])
            return (a, a)
    except ValueError:
        pass
    return default


def scan_script_particle_fx_presets(scripts_dir: Path | None) -> list[tuple[str, str, dict[str, str]]]:
    """Scan ``*.cfg`` in ``scripts_dir`` for existing ``particle_fx_*`` definitions."""
    if scripts_dir is None or not Path(scripts_dir).is_dir():
        return []
    found: list[tuple[str, str, dict[str, str]]] = []
    seen_sigs: set[tuple[tuple[str, str], ...]] = set()
    for cfg in sorted(Path(scripts_dir).glob("*.cfg")):
        try:
            text = cfg.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        cur_header = ""
        cur_name = ""
        cur_pfx: dict[str, str] = {}

        def _flush() -> None:
            if not cur_pfx:
                return
            sig = tuple(sorted((k, v) for k, v in cur_pfx.items() if k != "particle_fx_offset_xyz"))
            if sig and sig not in seen_sigs:
                seen_sigs.add(sig)
                label = f"{cur_name or cur_header} ({cfg.name})"
                mode = cur_pfx.get("particle_fx_mode", "persistent")
                found.append((label, f"From {cfg.name} · {cur_header} · mode={mode}", dict(cur_pfx)))

        for raw in text.splitlines():
            line = raw.split(";", 1)[0].strip()
            if not line:
                continue
            low = line.casefold()
            if low.startswith(("new_building ", "new_vehicle ", "new_weapon ")):
                _flush()
                cur_header = line
                cur_name = ""
                cur_pfx = {}
            elif low == "end":
                _flush()
                cur_header = ""
                cur_name = ""
                cur_pfx = {}
            elif "=" in line and cur_header:
                k, v = line.split("=", 1)
                k = k.strip().casefold()
                v = v.strip()
                if k == "name":
                    cur_name = v.replace("_", " ")
                elif k.startswith("particle_fx_") and v:
                    cur_pfx[k] = v
        _flush()
    return found


class _ParticleFXLivePreview(QWidget):
    """Real-time animated preview of a ``particle_fx_*`` configuration."""

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.setMinimumSize(260, 220)
        self._config: dict[str, str] = {}
        self._time_ms = 0.0
        self._timer = QTimer(self)
        self._timer.setInterval(33)
        self._timer.timeout.connect(self._tick)
        self._timer.start()

    def set_config(self, config: dict[str, str]) -> None:
        self._config = dict(config or {})
        self._time_ms = 0.0
        self.update()

    def _tick(self) -> None:
        self._time_ms += 33.0
        self.update()

    def closeEvent(self, event) -> None:  # noqa: N802
        self._timer.stop()
        super().closeEvent(event)

    def paintEvent(self, event) -> None:  # noqa: N802
        import math
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        w, h = self.width(), self.height()
        p.fillRect(self.rect(), QColor(20, 24, 30))

        # Subtle reference floor grid
        cx, cy = w * 0.5, h * 0.72
        p.setPen(QColor(52, 60, 74, 150))
        for step in range(-3, 4):
            p.drawLine(QPointF(cx + step * 26, cy - 14), QPointF(cx + step * 34, cy + 28))
            p.drawLine(QPointF(cx - 90, cy + step * 7), QPointF(cx + 90, cy + step * 7))

        # Emitter origin cross
        p.setPen(QColor(110, 195, 245, 200))
        p.drawEllipse(QPointF(cx, cy), 4.0, 4.0)

        if not self._config:
            p.setPen(QColor(145, 155, 170))
            p.drawText(self.rect(), Qt.AlignmentFlag.AlignCenter, "Select a Particle FX preset")
            p.end()
            return

        mode = (self._config.get("particle_fx_mode") or "persistent").casefold()
        tint = _parse_pfx_tint(self._config.get("particle_fx_tint", ""))
        size_lo, size_hi = _parse_pfx_range(self._config.get("particle_fx_size", ""), (28.0, 42.0))
        avg_size = max(8.0, min(80.0, (size_lo + size_hi) * 0.5))
        dur_lo, dur_hi = _parse_pfx_range(self._config.get("particle_fx_duration", ""), (1400.0, 2200.0))
        dur = max(300.0, (dur_lo + dur_hi) * 0.5)
        cnt_lo, cnt_hi = _parse_pfx_range(self._config.get("particle_fx_count", ""), (2.0, 4.0))
        count = max(1, min(12, int(round((cnt_lo + cnt_hi) * 0.5))))
        t_s = self._time_ms / 1000.0

        p.setPen(Qt.PenStyle.NoPen)
        if mode == "rise":
            rise_speed = _parse_pfx_range(self._config.get("particle_fx_rise_speed", ""), (28.0, 28.0))[0]
            growth = max(1.0, _parse_pfx_range(self._config.get("particle_fx_growth", ""), (2.0, 2.0))[0])
            drift = _parse_pfx_range(self._config.get("particle_fx_drift", ""), (18.0, 18.0))[0]
            total = max(4, count * 3)
            for i in range(total):
                phase = ((self._time_ms / dur) + (i / total)) % 1.0
                alpha = int(tint.alpha() * math.sin(math.pi * phase))
                radius = (avg_size * 0.35) * (1.0 + (growth - 1.0) * phase)
                sway = math.sin(phase * 4.5 + i * 1.7) * (drift * 0.65 * phase)
                px = cx + sway + ((i % 3) - 1) * 7.0
                py = cy - phase * min(h * 0.62, max(45.0, rise_speed * 2.8))
                col = QColor(tint.red(), tint.green(), tint.blue(), max(0, min(255, alpha)))
                p.setBrush(col)
                p.drawEllipse(QPointF(px, py), radius, radius)
        elif mode == "periodic":
            iv_lo, iv_hi = _parse_pfx_range(self._config.get("particle_fx_interval", ""), (500.0, 800.0))
            interval = max(250.0, (iv_lo + iv_hi) * 0.5)
            cycle = (self._time_ms % (interval + dur))
            if cycle <= dur:
                phase = cycle / dur
                alpha = int(tint.alpha() * (1.0 - phase))
                for i in range(count):
                    ang = (i / max(1, count)) * math.tau + 0.4
                    dist = phase * 48.0 * (0.7 + 0.3 * ((i % 2) + 1))
                    px = cx + math.cos(ang) * dist
                    py = cy - abs(math.sin(ang)) * dist * 0.7 - phase * 18.0
                    rad = max(3.0, (avg_size * 0.25) * (1.0 - phase * 0.5))
                    col = QColor(tint.red(), tint.green(), tint.blue(), max(0, min(255, alpha)))
                    p.setBrush(col)
                    p.drawEllipse(QPointF(px, py), rad, rad)
        else:
            # persistent
            pulse = 0.85 + 0.15 * math.sin(t_s * 3.2)
            rad = avg_size * 0.55 * pulse
            for layer, scale, alpha_mul in ((0, 1.45, 0.28), (1, 1.0, 0.55), (2, 0.55, 0.95)):
                col = QColor(
                    tint.red(), tint.green(), tint.blue(),
                    max(0, min(255, int(tint.alpha() * alpha_mul))),
                )
                p.setBrush(col)
                p.drawEllipse(QPointF(cx, cy - 12.0), rad * scale, rad * scale)

        p.setPen(QColor(180, 190, 205))
        p.drawText(QRectF(8, 6, w - 16, 20), Qt.AlignmentFlag.AlignLeft, f"Mode: {mode}")
        p.end()


class ParticleFXCatalogDialog(QDialog):
    """Browser dialog with live animated preview for choosing a ``particle_fx_*`` preset."""

    def __init__(
        self,
        parent,
        scripts_dir: Path | None = None,
        initial_config: dict[str, str] | None = None,
    ) -> None:
        super().__init__(parent)
        self.setWindowTitle("Select Particle FX")
        self.resize(720, 480)
        self._presets: list[tuple[str, str, dict[str, str]]] = list(BUILTIN_PARTICLE_FX_PRESETS)
        self._presets.extend(scan_script_particle_fx_presets(scripts_dir))
        self._chosen: dict[str, str] = {}

        root = QVBoxLayout(self)
        top_row = QHBoxLayout()
        self.search_edit = QLineEdit()
        self.search_edit.setPlaceholderText("Search preset or script effect…")
        self.search_edit.textChanged.connect(self._rebuild_list)
        top_row.addWidget(self.search_edit, 1)

        self.mode_filter = QComboBox()
        self.mode_filter.addItems(["All modes", "rise", "periodic", "persistent"])
        self.mode_filter.currentIndexChanged.connect(self._rebuild_list)
        top_row.addWidget(self.mode_filter)
        root.addLayout(top_row)

        body = QHBoxLayout()
        self.list_widget = QListWidget()
        self.list_widget.currentRowChanged.connect(self._on_selected)
        self.list_widget.itemDoubleClicked.connect(lambda _item: self.accept())
        body.addWidget(self.list_widget, 1)

        right = QVBoxLayout()
        self.preview = _ParticleFXLivePreview()
        right.addWidget(self.preview, 1)
        self.info_label = QLabel()
        self.info_label.setWordWrap(True)
        self.info_label.setStyleSheet("color: #aeb6c2; font-size: 11px;")
        right.addWidget(self.info_label)
        body.addLayout(right, 1)
        root.addLayout(body, 1)

        buttons = QDialogButtonBox(
            QDialogButtonBox.StandardButton.Ok | QDialogButtonBox.StandardButton.Cancel
        )
        self.ok_btn = buttons.button(QDialogButtonBox.StandardButton.Ok)
        self.ok_btn.setText("Select")
        buttons.accepted.connect(self.accept)
        buttons.rejected.connect(self.reject)
        root.addWidget(buttons)

        self._rebuild_list()
        if initial_config:
            init_mode = (initial_config.get("particle_fx_mode") or "").casefold()
            for idx in range(self.list_widget.count()):
                item = self.list_widget.item(idx)
                cfg = item.data(Qt.ItemDataRole.UserRole) or {}
                if (cfg.get("particle_fx_mode") or "").casefold() == init_mode:
                    self.list_widget.setCurrentRow(idx)
                    break

    def _rebuild_list(self) -> None:
        q = self.search_edit.text().strip().casefold()
        mode_flt = self.mode_filter.currentText()
        self.list_widget.clear()
        for name, desc, cfg in self._presets:
            mode = (cfg.get("particle_fx_mode") or "persistent").casefold()
            if mode_flt != "All modes" and mode != mode_flt:
                continue
            if q and q not in name.casefold() and q not in desc.casefold() and q not in mode:
                continue
            item = QListWidgetItem(f"✦ [{mode}] {name}")
            item.setToolTip(desc)
            item.setData(Qt.ItemDataRole.UserRole, dict(cfg))
            item.setData(Qt.ItemDataRole.UserRole + 1, desc)
            self.list_widget.addItem(item)
        if self.list_widget.count() > 0:
            self.list_widget.setCurrentRow(0)
        else:
            self._on_selected(-1)

    def _on_selected(self, row: int) -> None:
        item = self.list_widget.item(row) if row >= 0 else None
        if item is None:
            self._chosen = {}
            self.preview.set_config({})
            self.info_label.setText("")
            self.ok_btn.setEnabled(False)
            return
        self._chosen = dict(item.data(Qt.ItemDataRole.UserRole) or {})
        desc = item.data(Qt.ItemDataRole.UserRole + 1) or ""
        self.preview.set_config(self._chosen)
        summary = " · ".join(f"{k.replace('particle_fx_', '')}={v}" for k, v in sorted(self._chosen.items()))
        self.info_label.setText(f"{desc}\n{summary}")
        self.ok_btn.setEnabled(True)

    def selected_config(self) -> dict[str, str]:
        return dict(self._chosen)
