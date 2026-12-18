"""Icon Selector tab: pick an entity's type_icon from the H_FINDER font page.

The page is shown in place of the 3D viewport. Arrows, WASD or a click move the
selection; the Symbol field chooses the TYPE_NS.FON key written to
``type_icon``, Browse an image file instead. A key bound to another cell is refused.
"""

from __future__ import annotations

import math
from pathlib import Path
import subprocess
import sys
import tempfile

from PySide6.QtCore import (
    QPoint, QRect, QRectF, Qt, QSettings, QSignalBlocker, QTimer, QUrl, Signal,
)
from PySide6.QtGui import (
    QColor, QDesktopServices, QFont, QImage, QPainter, QPalette, QPen, QPixmap,
)
from PySide6.QtWidgets import (
    QFileDialog, QGridLayout, QGroupBox, QHBoxLayout, QLabel, QLineEdit, QMessageBox,
    QComboBox, QPushButton, QSizePolicy, QVBoxLayout, QWidget,
)

from map_editor import bootstrap
from map_editor.core.resource_catalog import preview_image
from entity_designer.script_model import WEAPON, _data_root_for_path
from entity_designer.type_icons import (
    FREE, TAKEN, IconAtlas, install_sheet, load_atlas, new_key_allowed, parse_symbol,
    sheet_grid_problem, sheet_targets, symbol_text, vanilla_readable,
)
from studio.exchange.portable import backup_enabled, backup_existing_file, find_existing_path
from studio.formats.font_def import glyph_token, icon_path, is_path_key, locate_icon_file
from studio.rendering.status_icons import type_icon_file_image
from studio.ui.cursor_themes import studio_cursor
from studio.formats.images import (
    TextureConvertError, convert_png_to_ilbm, convert_png_to_new_ilbm, convert_to_png,
)

TAB_TITLE = "Icon Selector"
_OPEN_WITH_SETTING = "icon_selector/open_with"  # last program chosen by Open With

_KEY_MOVES = {
    Qt.Key.Key_Left: (-1, 0), Qt.Key.Key_A: (-1, 0),
    Qt.Key.Key_Right: (1, 0), Qt.Key.Key_D: (1, 0),
    Qt.Key.Key_Up: (0, -1), Qt.Key.Key_W: (0, -1),
    Qt.Key.Key_Down: (0, 1), Qt.Key.Key_S: (0, 1),
}
_YELLOW = (255, 255, 0)


def page_image(path) -> QImage:
    # preview_image keeps decoded pages until the file changes.
    return preview_image(Path(path)).convertToFormat(QImage.Format.Format_RGBA8888)


def _image_size(path):
    image = page_image(path)
    if image.isNull():
        raise ValueError(f"cannot read {path}")
    return image.width(), image.height()


def cell_icon(image: QImage, atlas: IconAtlas, cell) -> tuple[QImage, bool]:
    """The cell's icon with the page yellow made transparent, as in the game,
    and whether the cell holds nothing else."""

    x, y = atlas.origin(cell)
    if atlas.in_extra(cell):
        y -= atlas.extra_shift  # ``image`` is the OpenNeoUA page itself
    icon = image.copy(x, y, atlas.cell_width, atlas.cell_height)
    empty = True
    for py in range(icon.height()):
        for px in range(icon.width()):
            color = icon.pixelColor(px, py)
            if (color.red(), color.green(), color.blue()) == _YELLOW:
                icon.setPixelColor(px, py, QColor(0, 0, 0, 0))
            else:
                empty = False
    return icon, empty


class IconAtlasView(QWidget):
    """One font page enlarged (original or OpenNeoUA), with the hovered and the selected cell.

    Cells are grid cells of the shared atlas: the OpenNeoUA page starts at row
    ``atlas.base_rows``.
    """

    cellPicked = Signal(int, int)

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.atlas: IconAtlas | None = None
        self.image = QImage()
        self.page = "base"  # "base" = original H_FINDER, "extra" = OpenNeoUA page
        self.selected = None
        self.hovered = None
        self.keys: dict[tuple[int, int], str] = {}
        self.message = ""
        self.setMouseTracking(True)
        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        self.setCursor(studio_cursor("point"))
        # The selection frame breathes gently while the page is shown.
        self._phase = 0.0
        self._pulse = QTimer(self)
        self._pulse.setInterval(50)
        self._pulse.timeout.connect(self._tick)

    def set_atlas(self, atlas: IconAtlas | None, image: QImage, message: str = "",
                  page: str = "base") -> None:
        self.atlas, self.image, self.message, self.page = atlas, image, message, page
        self.keys = {}
        if atlas is not None:
            for glyph in atlas.font.glyphs:
                cell = atlas.cell_of_key(glyph.code)
                if cell is not None and cell not in self.keys:
                    self.keys[cell] = symbol_text(glyph.code)
        self.update()

    def _page_box(self) -> tuple[int, int, int]:
        """Columns, rows and first grid row of the page on show."""

        if self.atlas is None:
            return 0, 0, 0
        if self.page == "extra":
            return self.atlas.extra_columns, self.atlas.extra_rows, self.atlas.base_rows
        return self.atlas.base_columns, self.atlas.base_rows, 0

    def on_page(self, cell) -> bool:
        columns, rows, first = self._page_box()
        return cell is not None and 0 <= cell[0] < columns and first <= cell[1] < first + rows

    def set_selected(self, cell) -> None:
        if cell != self.selected:
            self.selected = cell
            self.update()

    def showEvent(self, event) -> None:  # noqa: N802
        super().showEvent(event)
        self._pulse.start()

    def hideEvent(self, event) -> None:  # noqa: N802
        self._pulse.stop()
        super().hideEvent(event)

    def _tick(self) -> None:
        self._phase = (self._phase + 0.12) % (2 * math.pi)
        if self.selected is not None:
            self.update()

    def _layout(self) -> tuple[int, QPoint]:
        """Whole-pixel zoom that fits the page, and the page's top-left corner."""

        if self.image.isNull():
            return 1, QPoint()
        margin = 24
        scale = max(1, min((self.width() - margin) // self.image.width(),
                           (self.height() - margin) // self.image.height()))
        left = (self.width() - self.image.width() * scale) // 2
        top = (self.height() - self.image.height() * scale) // 2
        return scale, QPoint(left, top)

    def cell_rect(self, cell) -> QRect:
        scale, corner = self._layout()
        x, y = self.atlas.origin((cell[0], cell[1] - self._page_box()[2]))
        return QRect(corner.x() + x * scale, corner.y() + y * scale,
                     self.atlas.cell_width * scale, self.atlas.cell_height * scale)

    def cell_at(self, point) -> tuple[int, int] | None:
        if self.atlas is None or self.image.isNull():
            return None
        scale, corner = self._layout()
        x = (point.x() - corner.x()) // scale - 1
        y = (point.y() - corner.y()) // scale - 1
        if x < 0 or y < 0:
            return None
        column = x // (self.atlas.cell_width + 1)
        row = y // (self.atlas.cell_height + 1)
        columns, rows, first = self._page_box()
        if column < columns and row < rows:
            return column, row + first
        return None

    def paintEvent(self, _event) -> None:  # noqa: N802
        painter = QPainter(self)
        painter.fillRect(self.rect(), self.palette().color(QPalette.ColorRole.Base))
        if self.atlas is None or self.image.isNull():
            painter.setPen(self.palette().color(QPalette.ColorRole.PlaceholderText))
            painter.drawText(self.rect(), Qt.AlignmentFlag.AlignCenter,
                             self.message or "TYPE_NS.FON / H_FINDER not found.")
            return
        scale, corner = self._layout()
        target = QRect(corner, self.image.size() * scale)
        painter.drawImage(target, self.image)
        if scale >= 3:
            # The first symbol of each used cell, small in its corner.
            font = QFont(self.font())
            font.setPixelSize(max(9, scale * 3))
            font.setBold(True)
            painter.setFont(font)
            for cell, text in self.keys.items():
                if not self.on_page(cell):
                    continue
                rect = self.cell_rect(cell).adjusted(0, 0, -2, 0)
                painter.setPen(QColor(0, 0, 0, 150))
                painter.drawText(rect.translated(1, 1), Qt.AlignmentFlag.AlignRight
                                 | Qt.AlignmentFlag.AlignBottom, text)
                painter.setPen(QColor(255, 255, 255, 190))
                painter.drawText(rect, Qt.AlignmentFlag.AlignRight
                                 | Qt.AlignmentFlag.AlignBottom, text)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        # Dark and light rings stay visible on the yellow page and on the icons.
        painter.setBrush(Qt.BrushStyle.NoBrush)
        if self.hovered is not None and self.hovered != self.selected and self.on_page(self.hovered):
            rect = QRectF(self.cell_rect(self.hovered)).adjusted(-1, -1, 1, 1)
            painter.setPen(QPen(QColor(0, 0, 0, 170), 3))
            painter.drawRoundedRect(rect, 3, 3)
            painter.setPen(QPen(QColor(255, 255, 255, 230), 1.5))
            painter.drawRoundedRect(rect, 3, 3)
        if self.selected is not None and self.on_page(self.selected):
            accent = QColor(self.palette().color(QPalette.ColorRole.Highlight))
            rect = QRectF(self.cell_rect(self.selected)).adjusted(-3, -3, 3, 3)
            glow = 0.5 + 0.5 * math.sin(self._phase)
            halo = QColor(accent)
            halo.setAlpha(int(90 + 110 * glow))
            painter.setPen(QPen(halo, 9))
            painter.drawRoundedRect(rect, 5, 5)
            painter.setPen(QPen(QColor(0, 0, 0), 5))
            painter.drawRoundedRect(rect, 5, 5)
            painter.setPen(QPen(accent.lighter(130), 3))
            painter.drawRoundedRect(rect, 5, 5)

    def mouseMoveEvent(self, event) -> None:  # noqa: N802
        cell = self.cell_at(event.position().toPoint())
        if cell != self.hovered:
            self.hovered = cell
            self.update()

    def leaveEvent(self, event) -> None:  # noqa: N802
        self.hovered = None
        self.update()
        super().leaveEvent(event)

    def mousePressEvent(self, event) -> None:  # noqa: N802
        self.setFocus(Qt.FocusReason.MouseFocusReason)
        cell = self.cell_at(event.position().toPoint())
        if event.button() == Qt.MouseButton.LeftButton and cell is not None:
            self.cellPicked.emit(*cell)

    def keyPressEvent(self, event) -> None:  # noqa: N802
        move = _KEY_MOVES.get(Qt.Key(event.key()))
        if move is None or self.atlas is None or event.modifiers() & (
                Qt.KeyboardModifier.ControlModifier | Qt.KeyboardModifier.AltModifier):
            super().keyPressEvent(event)
            return
        columns, rows, first = self._page_box()
        column, row = self.selected if self.on_page(self.selected) else (0, first)
        if self.on_page(self.selected):
            column = min(max(column + move[0], 0), columns - 1)
            row = min(max(row + move[1], first), first + rows - 1)
        self.cellPicked.emit(column, row)


class IconSelectorControls(QWidget):
    """Controls of the Icon Selector tab; ``editor`` is the Entity Designer window."""

    def __init__(self, editor) -> None:
        super().__init__(editor)
        self.editor = editor
        self.view = IconAtlasView()
        self.view.cellPicked.connect(self._cell_picked)
        self.grid_panel = QWidget()
        grid_layout = QVBoxLayout(self.grid_panel)
        grid_layout.setContentsMargins(0, 0, 0, 8)
        grid_layout.addWidget(self.view, 1)
        self.grid_notice = QLabel(
            "The current icon comes from an image file, so it has no cell here. "
            "Click a cell to use an icon from the grid.")
        self.grid_notice.setWordWrap(True)
        self.grid_notice.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.grid_notice.hide()
        grid_layout.addWidget(self.grid_notice)
        self.atlas: IconAtlas | None = None
        self._images: dict[str, QImage] = {}   # page images, "base" and "extra"
        self._page = "base"
        # A cell picked while no valid symbol goes with it yet (or while no
        # vehicle is open): the project keeps its icon until the pair is complete.
        self._pending_cell = None
        self._seen_state = None

        layout = QVBoxLayout(self)
        layout.setContentsMargins(2, 3, 2, 3)
        layout.setSpacing(3)
        group = QGroupBox(TAB_TITLE)
        group_layout = QGridLayout(group)
        group_layout.setContentsMargins(6, 4, 6, 6)
        group_layout.setHorizontalSpacing(8)
        group_layout.setVerticalSpacing(5)
        layout.addWidget(group)

        self.preview = QLabel()
        self.preview.setFixedSize(84, 68)
        self.preview.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.preview.setAutoFillBackground(True)
        self.preview.setBackgroundRole(QPalette.ColorRole.Base)
        self.preview.setToolTip("Icon shown in the game for this unit.")
        group_layout.addWidget(self.preview, 0, 0, 3, 1)
        self.cell_label = QLabel()
        self.cell_label.setToolTip("Cell of the font page (column, row) and its pixel position.")
        group_layout.addWidget(self.cell_label, 0, 1, 1, 2)
        self.keys_label = QLabel()
        self.keys_label.setWordWrap(True)
        self.keys_label.setToolTip("TYPE_NS.FON symbols that already draw this cell.")
        group_layout.addWidget(self.keys_label, 1, 1, 2, 2)

        # Own grid: the label column must not be as wide as the preview above.
        fields = QGridLayout()
        fields.setHorizontalSpacing(8)
        fields.setVerticalSpacing(5)
        fields.setColumnStretch(1, 1)
        fields.setContentsMargins(0, 0, 10, 0)  # air before the box border
        group_layout.addLayout(fields, 3, 0, 1, 3)
        fields.addWidget(QLabel("Page"), 0, 0)
        self.page_combo = QComboBox()
        self.page_combo.addItem("Original", "base")
        self.page_combo.addItem("OpenNeoUA", "extra")
        self.page_combo.setToolTip(
            "Original: the H_FINDER page of the game. OpenNeoUA: the page of new icons "
            "(Graphics/UnitIcons); its keys replace the same keys of the original.")
        self.page_combo.activated.connect(self._page_chosen)
        fields.addWidget(self.page_combo, 0, 1)

        fields.addWidget(QLabel("Symbol"), 1, 0)
        symbol_row = QHBoxLayout()
        symbol_row.setSpacing(10)
        self.symbol_edit = QLineEdit()
        self.symbol_edit.setPlaceholderText("A, U+00E9 or Graphics/UnitIcons/x.svg")
        self.symbol_edit.setMaxLength(260)
        self.symbol_edit.setToolTip(
            "Key written as type_icon: one character or U+XXXX, or the path of an image "
            "file below Data (.svg, .png, .ilbm, .iff). A symbol that TYPE_NS.FON gives "
            "to another icon is refused; a new symbol must be one byte (up to U+00FF). "
            "Plain ASCII symbols also work in vanilla; image files only in OpenNeoUA.")
        self.symbol_edit.textEdited.connect(self._symbol_edited)
        symbol_row.addWidget(self.symbol_edit, 1)
        self.browse_button = QPushButton("Browse")
        self.browse_button.setToolTip(
            "Use an image file below Data (.svg, .png, .ilbm, .iff) as type_icon "
            "instead of a cell of the font page.")
        self.browse_button.setFixedWidth(76)
        self.browse_button.clicked.connect(self._choose_file)
        symbol_row.addWidget(self.browse_button)
        fields.addLayout(symbol_row, 1, 1)

        self.status_label = QLabel()
        self.status_label.setWordWrap(True)
        group_layout.addWidget(self.status_label, 4, 0, 1, 3)
        self.output = QLabel()
        self.output.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        group_layout.addWidget(self.output, 5, 0, 1, 3)
        group_layout.setColumnStretch(2, 1)

        # The font page file itself: open it, find it, convert PNG <-> ILBM.
        file_group = QGroupBox("Font Page")
        file_layout = QVBoxLayout(file_group)
        file_layout.setContentsMargins(6, 4, 6, 6)
        file_layout.setSpacing(5)
        # The datasheet of the page on show, attached by itself. The original H_FINDER is
        # fixed; the OpenNeoUA one can be selected or created.
        self.sheet_label = QLabel()
        file_layout.addWidget(self.sheet_label)
        sheet_row = QHBoxLayout()
        sheet_row.setSpacing(5)
        self.sheet_edit = QLineEdit()
        self.sheet_edit.setReadOnly(True)
        sheet_row.addWidget(self.sheet_edit, 1)
        self.sheet_browse = QPushButton("Browse")
        self.sheet_browse.clicked.connect(self._browse_sheet)
        sheet_row.addWidget(self.sheet_browse)
        self.sheet_create = QPushButton("Create")
        self.sheet_create.setToolTip(
            "Create an empty datasheet with the same grid as the original icons, saved in "
            "the game folder and attached here.")
        self.sheet_create.clicked.connect(self._create_sheet)
        sheet_row.addWidget(self.sheet_create)
        file_layout.addLayout(sheet_row)
        self.sheet_hint = QLabel()
        self.sheet_hint.setWordWrap(True)
        file_layout.addWidget(self.sheet_hint)
        buttons = QGridLayout()
        buttons.setHorizontalSpacing(5)
        buttons.setVerticalSpacing(5)
        self.open_button = QPushButton("Open")
        self.open_button.setToolTip("Open the font page with its default program.")
        self.open_button.clicked.connect(self._open_page)
        self.open_with_button = QPushButton("Open With")
        self.open_with_button.setToolTip("Pick a program from disk and open the font page with it.")
        self.open_with_button.clicked.connect(self._open_page_with)
        self.folder_button = QPushButton("Show in Folder")
        self.folder_button.setToolTip("Show the font page in its folder.")
        self.folder_button.clicked.connect(self._show_page)
        self.convert_button = QPushButton("Convert")
        self.convert_button.clicked.connect(self._convert_page)
        buttons.addWidget(self.open_button, 0, 0)
        buttons.addWidget(self.open_with_button, 0, 1)
        buttons.addWidget(self.folder_button, 1, 0)
        buttons.addWidget(self.convert_button, 1, 1)
        file_layout.addLayout(buttons)
        layout.addWidget(file_group)
        layout.addStretch(1)

    # -- data -------------------------------------------------------------------------

    def _data_root(self):
        root = _data_root_for_path(getattr(self.editor, "_active_script_path", None))
        if root is not None:
            return root
        try:
            return bootstrap.game_data_dir()
        except RuntimeError:
            return None

    def _load(self) -> None:
        self.atlas = load_atlas(self._data_root(), _image_size)
        self._images = {}
        if self.atlas is not None:
            self._images["base"] = page_image(self.atlas.image_path)
            if self.atlas.extra_path is not None:
                self._images["extra"] = page_image(self.atlas.extra_path)
        if self.atlas is None:
            self._page = "base"
        self._show_page_on_view()

    def _show_page_on_view(self) -> None:
        # The OpenNeoUA page can be opened without a datasheet: Create or Select then add one.
        message = ("No OpenNeoUA datasheet yet: use Create or Select below."
                   if self._page == "extra" and "extra" not in self._images else "")
        self.view.set_atlas(self.atlas, self._images.get(self._page, QImage()),
                            message, page=self._page)
        self.page_combo.setEnabled(self.atlas is not None)
        with QSignalBlocker(self.page_combo):
            self.page_combo.setCurrentIndex(1 if self._page == "extra" else 0)

    def _page_of(self, cell) -> str:
        return "extra" if self.atlas is not None and self.atlas.in_extra(cell) else "base"

    def _page_chosen(self, _index: int) -> None:
        page = self.page_combo.currentData()
        if page == self._page or self.atlas is None:
            return
        self._page = page
        self._show_page_on_view()
        self._sync_page_buttons()
        self.view.setFocus(Qt.FocusReason.OtherFocusReason)

    def _vehicle(self) -> bool:
        """True when the selected entity can receive an icon.

        Without a model the project cannot be exported, so a click on the page
        only browses it: it must not mark the project as modified.
        """

        project = self.editor.project
        return project.target_category != WEAPON and bool(project.source_model)

    def _project_cell(self):
        project = self.editor.project
        if (self.atlas is None or not project.type_icon or not self._vehicle()
                or is_path_key(project.type_icon)):
            return None
        return project.type_icon_cell or self.atlas.cell_of_key(project.type_icon)

    def _selected_cell(self):
        return self._pending_cell or self._project_cell()

    # -- sync -------------------------------------------------------------------------

    def sync(self) -> None:
        project = self.editor.project
        state = (id(project), project.type_icon, project.type_icon_cell, project.target_category)
        if state != self._seen_state:
            # Undo, reset or a new definition replace any half-made choice.
            self._seen_state = state
            self._pending_cell = None
            follow = self._project_cell()
            if follow is not None and self.atlas is not None:
                self._page = self._page_of(follow)
        if not self.isVisible():
            # The page is read again when the tab is shown (activate).
            return
        self._load()
        vehicle = self._vehicle()
        # The page can always be browsed, even without an editable entity.
        self.symbol_edit.setEnabled(vehicle)
        self.browse_button.setEnabled(vehicle)
        cell = self._selected_cell()
        self.view.set_selected(cell)
        if self._pending_cell is None and not self.symbol_edit.hasFocus():
            with QSignalBlocker(self.symbol_edit):
                self.symbol_edit.setText(
                    symbol_text(project.type_icon)
                    if vehicle and project.type_icon else "")
        uses_image_file = vehicle and is_path_key(project.type_icon)
        self.grid_notice.setVisible(uses_image_file)
        if uses_image_file and self._pending_cell is None:
            self._show_file(icon_path(project.type_icon))
        else:
            self._show_cell(cell)
        if self._pending_cell is None:
            self._show_status(*self._project_status())
        self.output.setText(
            f"type_icon = {glyph_token(project.type_icon)}"
            if vehicle and project.type_icon else "type_icon not written.")
        self._sync_page_buttons()

    def _compatibility(self, code: int) -> tuple[str, str]:
        cell = self.atlas.cell_of_key(code) if self.atlas is not None else None
        if cell is not None and self.atlas.in_extra(cell):
            return "warn", ("OpenNeoUA page: vanilla does not read it and shows the "
                            "original icon of this key, if any.")
        if vanilla_readable(code):
            return "ok", "Vanilla compatible."
        return "warn", ("OpenNeoUA only: vanilla reads only plain ASCII "
                        "symbols from the script.")

    def _project_status(self) -> tuple[str, str]:
        project = self.editor.project
        if self.atlas is None:
            return "error", "TYPE_NS.FON or its font page was not found in Data/Fonts."
        if not self._vehicle():
            return "info", "Open a vehicle or building to give it an icon."
        if not project.type_icon:
            return "", ""
        if is_path_key(project.type_icon):
            if locate_icon_file(self._data_root(), icon_path(project.type_icon)) is None:
                return "error", "Image file not found below Data: the game shows no icon."
            return "warn", "Image file: OpenNeoUA only, vanilla shows no icon."
        if self.atlas.owner(project.type_icon) is None:
            if project.type_icon_cell is None:
                return "error", (f"{glyph_token(project.type_icon)} is not an icon of "
                                 "TYPE_NS.FON: the game shows a wrong icon.")
            level, text = self._compatibility(project.type_icon)
            return level, "New symbol: TYPE_NS.FON gets it when the script is written. " + text
        return self._compatibility(project.type_icon)

    def _show_cell(self, cell) -> None:
        if self.atlas is None or cell is None:
            self.preview.clear()
            self.cell_label.setText("No cell selected.")
            self.keys_label.setText("")
            return
        x, y = self.atlas.origin(cell)
        local_row = cell[1] - (self.atlas.base_rows if self.atlas.in_extra(cell) else 0)
        if self.atlas.in_extra(cell):
            y -= self.atlas.extra_shift
        image, empty = cell_icon(self._images[self._page_of(cell)], self.atlas, cell)
        self.preview.setPixmap(QPixmap.fromImage(image).scaled(
            self.atlas.cell_width * 4, self.atlas.cell_height * 4,
            Qt.AspectRatioMode.KeepAspectRatio, Qt.TransformationMode.FastTransformation))
        self.cell_label.setText(
            f"Cell {cell[0]}, {local_row}  ·  x {x}  y {y}"
            + ("  ·  empty" if empty else "")
            + ("  ·  OpenNeoUA page" if self.atlas.in_extra(cell) else ""))
        keys = self.atlas.keys_on(cell)
        self.keys_label.setText("\n".join(
            f"{symbol_text(glyph.code)}  {glyph.note}".rstrip() for glyph in keys)
            or "No symbol yet.")

    def _show_file(self, path: str) -> None:
        """Preview of a type_icon image file, drawn into one cell like the engine."""

        width = self.atlas.cell_width if self.atlas is not None else 20
        height = self.atlas.cell_height if self.atlas is not None else 16
        found = locate_icon_file(self._data_root(), path)
        image = type_icon_file_image(str(found), width, height) if found else QImage()
        if image.isNull():
            self.preview.clear()
        else:
            self.preview.setPixmap(QPixmap.fromImage(image).scaled(
                width * 4, height * 4, Qt.AspectRatioMode.KeepAspectRatio,
                Qt.TransformationMode.FastTransformation))
        self.cell_label.setText("Image file")
        self.keys_label.setText(path)

    def _choose_file(self) -> None:
        root = self._data_root()
        if root is None or not self._vehicle():
            return
        start = (find_existing_path(root, "Graphics", "UnitIcons")
                 or find_existing_path(root, "Graphics") or Path(root))
        chosen, _ = QFileDialog.getOpenFileName(
            self, "Type icon file", str(start), "Icons (*.svg *.png *.ilbm *.iff)")
        if not chosen:
            return
        try:
            relative = Path(chosen).resolve().relative_to(Path(root).resolve())
        except ValueError:
            self._show_status("error", "The icon file must be inside the game Data folder.")
            return
        code = parse_symbol(relative.as_posix())
        if code is not None:
            self._commit(code, None)

    def _show_status(self, level: str, text: str) -> None:
        colors = {"ok": "#7fd18b", "warn": "#f0b25a", "error": "#ff8a7a"}
        color = colors.get(level, "")
        self.status_label.setStyleSheet(f"color: {color};" if color else "")
        self.status_label.setText(text)
        self.status_label.setVisible(bool(text))

    # -- editing ----------------------------------------------------------------------

    def _commit(self, code: int, cell) -> None:
        project = self.editor.project
        new_cell = (None if is_path_key(code) or self.atlas is None
                    or self.atlas.owner(code) is not None else cell)
        self._pending_cell = None
        if (project.type_icon, project.type_icon_cell) == (code, new_cell):
            self.sync()
            return
        self.editor._push_undo()
        project.type_icon = code
        project.type_icon_cell = new_cell
        self._seen_state = (id(project), code, new_cell, project.target_category)
        self.editor._set_modified()
        self.editor._sync_all()

    def _hold(self, cell, level: str, text: str) -> None:
        """Show ``cell`` without giving it to the project."""

        self._pending_cell = cell
        self.view.set_selected(cell)
        self._show_cell(cell)
        self._show_status(level, text)

    def _try(self, code: int | None, cell) -> None:
        """Commit ``code`` on ``cell`` when TYPE_NS.FON allows it, else explain why not."""

        if self.atlas is None or cell is None:
            return
        if code is None:
            self._hold(cell, "info", "Type a symbol.")
            return
        status, glyph = self.atlas.check(code, cell)
        if status == TAKEN:
            self._hold(cell, "error", f"{symbol_text(code)} is already used by "
                       f"{glyph.note or 'another icon'}.")
            return
        if status == FREE and self.atlas.extra_path is not None and not self.atlas.in_extra(cell):
            self._hold(cell, "error", "New icons go to the OpenNeoUA page: choose it above.")
            return
        if status == FREE and not self.atlas.in_extra(cell) and not new_key_allowed(code):
            self._hold(cell, "error", (
                f"{symbol_text(code)} is not a one-byte symbol: vanilla could not "
                "read it from TYPE_NS.FON. Use a symbol up to U+00FF."))
            return
        self._commit(code, cell)

    def _cell_picked(self, column: int, row: int) -> None:
        if self.atlas is None or not self.atlas.has_cell((column, row)):
            return
        cell = (column, row)
        if not self._vehicle():
            self._hold(cell, *self._project_status())
            return
        project = self.editor.project
        keys = [glyph.code for glyph in self.atlas.keys_on(cell)]
        if project.type_icon in keys:
            code = project.type_icon
        elif keys:
            # 'I' is the debug unit: the Database hides it.
            code = next((key for key in keys if key != ord("I")), keys[0])
        elif project.type_icon_cell == cell and project.type_icon:
            # Clicking the cell that already holds the new symbol keeps it.
            code = project.type_icon
        else:
            # A cell without a symbol gets a random free one at once; the Symbol
            # field can change it afterwards.
            code = self.atlas.random_free_key()
            if code is None:
                self._hold(cell, "error", "No free one-byte symbol is left.")
                with QSignalBlocker(self.symbol_edit):
                    self.symbol_edit.setText("")
                return
        self._try(code, cell)
        with QSignalBlocker(self.symbol_edit):
            # A refused symbol is not shown: the cell was only held, not committed.
            self.symbol_edit.setText(
                symbol_text(code) if code and self._pending_cell is None else "")

    def _symbol_edited(self, text: str) -> None:
        cell = self._selected_cell()
        code = parse_symbol(text)
        if code is not None and is_path_key(code):
            if self._vehicle():
                self._commit(code, None)
            return
        if cell is None:
            self._show_status("info", "Select a cell first.")
            return
        if code is None:
            self._hold(cell, "error" if text.strip() else "info",
                       "Use one character or U+XXXX." if text.strip()
                       else "Type a symbol.")
            return
        self._try(code, cell)

    def activate(self) -> None:
        """Called when the tab is shown: the page takes the keyboard."""

        self.sync()
        self.view.setFocus(Qt.FocusReason.OtherFocusReason)

    # -- font page file ---------------------------------------------------------------

    def _page_path(self) -> Path | None:
        if self.atlas is None:
            return None
        if self._page == "extra":
            return self.atlas.extra_path  # None while there is no datasheet
        return self.atlas.image_path

    def _convert_target(self) -> Path | None:
        """The other format of the page: the ILBM named by TYPE_NS.FON, or its PNG."""

        source = self._page_path()
        if source is None:
            return None
        if source.suffix.casefold() == ".png":
            name = Path(self.atlas.font.page).name
            if Path(name).suffix.casefold() not in (".ilbm", ".ilb"):
                name = source.stem + ".ILBM"
            return find_existing_path(source.parent, name) or source.parent / name
        name = source.stem + ".PNG"
        return find_existing_path(source.parent, name) or source.parent / name

    def _sync_sheet_row(self) -> None:
        """Show the datasheet of the page on show.

        Original: the H_FINDER found in the game, fixed. OpenNeoUA: the file the engine
        reads, which can be selected or created (or advice to do so when it is missing).
        """

        usable = self.atlas is not None
        extra = usable and self._page == "extra"
        found = usable and self.atlas.extra_path is not None
        if not usable:
            path = None
        elif extra:
            path = self.atlas.extra_path or sheet_targets(self._data_root())[1]
        else:
            path = self.atlas.image_path
        self.sheet_label.setText("OpenNeoUA datasheet" if extra else "Default H_FINDER")
        self.sheet_edit.setText(str(path) if path else "")
        self.sheet_edit.setCursorPosition(0)
        self.sheet_edit.setToolTip(str(path) if path else "")
        self.sheet_edit.setPlaceholderText("No game folder.")
        self.sheet_browse.setVisible(extra)
        self.sheet_create.setVisible(extra)
        self.sheet_browse.setText("Browse" if found else "Select")
        self.sheet_browse.setToolTip(
            "Pick a PNG with the same grid as the original icons. It is copied to the path "
            "shown, the only file the game reads.")
        if not usable:
            hint = ""
        elif not extra:
            hint = "Original icons, found in the game: this page is fixed and cannot be changed."
        elif found:
            hint = ("Your own datasheet: Browse checks the grid of your sheet and copies it "
                    "to this path, the only file the game reads. The original H_FINDER "
                    "stays fixed.")
        else:
            hint = ("No datasheet found, so new symbols would go to TYPE_NS.FON. Create an "
                    "empty sheet or select one with the same grid; it is copied to this path.")
        self.sheet_hint.setText(hint)

    def _browse_sheet(self) -> None:
        if self.atlas is None:
            return
        start = self.atlas.extra_path or sheet_targets(self._data_root())[1]
        name, _filter = QFileDialog.getOpenFileName(
            self, "Select datasheet", str(start.parent if start.parent.is_dir() else Path.home()),
            "PNG page (*.png)")
        if name:
            self._install_sheet(Path(name))

    def _create_sheet(self) -> None:
        self._install_sheet(None)

    def _install_sheet(self, source) -> None:
        root, atlas = self._data_root(), self.atlas
        if root is None or atlas is None:
            return
        if source is not None:
            image = page_image(source)
            if image.isNull():
                self._show_status("error", f"Cannot read {source.name}.")
                return
            problem = sheet_grid_problem(atlas, image.width(), image.height())
            if problem:
                self._show_status("error", problem)
                return
        fon, png = sheet_targets(root)
        replaces = source is None or not (png.exists() and source.resolve() == png.resolve())
        if replaces and png.exists() and QMessageBox.question(
                self, "Datasheet", f"Replace {png.name}?"
                + (" A .bak copy is kept." if backup_enabled() else "")) \
                != QMessageBox.StandardButton.Yes:
            return

        def draw_empty(path, width, height):
            # Same look as the original page: red separators, yellow cells.
            sheet = QImage(width, height, QImage.Format.Format_ARGB32)
            sheet.fill(QColor(255, 0, 0))
            painter = QPainter(sheet)
            for y in range(1, height - 1, atlas.cell_height + 1):
                for x in range(1, width - 1, atlas.cell_width + 1):
                    painter.fillRect(x, y, atlas.cell_width, atlas.cell_height,
                                     QColor(*_YELLOW))
            painter.end()
            if not sheet.save(str(path), "PNG"):
                raise OSError(f"cannot write {path}")

        try:
            installed = install_sheet(root, atlas, source, draw_empty)
        except OSError as error:
            self._show_status("error", f"Datasheet not written: {error}")
            return
        self._page = "extra"
        self.sync()
        self._show_status("ok", f"Datasheet ready: {installed.name}.")

    def _sync_page_buttons(self) -> None:
        self._sync_sheet_row()
        source = self._page_path()
        for button in (self.open_button, self.open_with_button,
                       self.folder_button, self.convert_button):
            button.setEnabled(source is not None)
        # The OpenNeoUA page exists only as a PNG: nothing to convert, so no button.
        self.convert_button.setVisible(self._page != "extra")
        if self._page == "extra":
            return
        target = self._convert_target()
        if target is None:
            return
        to_png = target.suffix.casefold() == ".png"
        self.convert_button.setText("Convert to PNG" if to_png else "Convert to ILBM")
        self.convert_button.setToolTip(
            f"Write {target.name} from {source.name}. "
            + ("OpenNeoUA uses the PNG instead of the ILBM when both exist."
               if to_png else
               "Vanilla reads only the ILBM; OpenNeoUA prefers the PNG when both exist."))

    def _open_page(self) -> None:
        source = self._page_path()
        if source is not None:
            QDesktopServices.openUrl(QUrl.fromLocalFile(str(source)))

    def _open_page_with(self) -> None:
        source = self._page_path()
        if source is None:
            return
        # Windows' own chooser (OpenAs_RunDLL) is unreliable on recent builds, so
        # Studio asks for the program itself: same behaviour on every system.
        settings = QSettings("OpenNeoUA", "Studio")
        last = str(settings.value(_OPEN_WITH_SETTING, ""))
        program, _ = QFileDialog.getOpenFileName(
            self, "Open font page with...", last,
            "Programs (*.exe *.bat *.cmd *.com);;All files (*)" if sys.platform == "win32"
            else "All files (*)")
        if not program:
            return
        try:
            launch_with(program, source)
        except OSError as exc:
            QMessageBox.warning(self, "Open With", f"Cannot start {Path(program).name}: {exc}")
            return
        settings.setValue(_OPEN_WITH_SETTING, program)

    def _show_page(self) -> None:
        source = self._page_path()
        if source is not None:
            from studio.workbench.common import _reveal_in_file_manager
            _reveal_in_file_manager(source)

    def _convert_page(self) -> None:
        source, target = self._page_path(), self._convert_target()
        if source is None or target is None:
            return
        if target.exists() and QMessageBox.question(
                self, "Convert font page",
                f"Replace {target.name} with a conversion of {source.name}?"
                + (" A .bak copy is kept." if backup_enabled() else ""),
                QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
                QMessageBox.StandardButton.No) != QMessageBox.StandardButton.Yes:
            return
        try:
            convert_font_page(source, target)
        except (OSError, TextureConvertError) as exc:
            QMessageBox.warning(self, "Convert font page", str(exc))
            return
        self.sync()
        self.editor.statusBar().showMessage(f"Font page written: {target}", 8000)


def launch_with(program, page) -> None:
    """Start ``program`` on ``page`` without waiting for it; OSError if it cannot run."""

    program = Path(program)
    if not program.is_file():
        raise FileNotFoundError(f"{program} does not exist")
    subprocess.Popen([str(program), str(page)], close_fds=True)


def convert_font_page(source: Path, target: Path) -> None:
    """Write ``target`` (PNG or ILBM) from ``source`` (the other format).

    An existing ILBM lends its palette and header to the new one, so the
    vanilla colours stay exactly as they were.
    """

    with tempfile.TemporaryDirectory(dir=target.parent, prefix=".font_page_") as folder:
        staged = Path(folder) / target.name
        if target.suffix.casefold() == ".png":
            convert_to_png(source, staged)
        elif target.exists():
            convert_png_to_ilbm(source, target, staged)
        else:
            convert_png_to_new_ilbm(source, staged)
        backup_existing_file(target)
        staged.replace(target)
