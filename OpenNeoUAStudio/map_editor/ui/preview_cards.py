"""Resource cards with a fitted model, faction accent and readable details."""
from PySide6.QtCore import QPointF, QRect, QSize, Qt, Signal
from PySide6.QtGui import QPainter, QPalette, QColor, QFont, QPen, QTextLayout, QTextOption
from PySide6.QtWidgets import (QApplication, QAbstractItemView, QHBoxLayout, QLabel, QLayout, QScrollArea,
                              QPushButton, QStyledItemDelegate, QStyle, QStyleOptionButton, QWidget, QLineEdit)
from studio.ui.sorting import IndexedListWidget

DETAIL_ROLE = int(Qt.ItemDataRole.UserRole) + 1
COLOR_ROLE = DETAIL_ROLE + 1
RESOURCE_ROLE = DETAIL_ROLE + 2
DRAFT_ROLE = DETAIL_ROLE + 3
PREVIEW_PIXELS = (80, 112, 160)


class VehicleSearchRow(QWidget):
    """Filter the existing picker without changing the selected unit while typing."""

    def __init__(self, combo):
        super().__init__()
        self.combo = combo
        self.search = QLineEdit(placeholderText='Search unit')
        self.search.setClearButtonEnabled(True)
        self.search.setMinimumWidth(80)
        self.search.setToolTip('Filter the unit menu by name or ID, then choose a result.')
        row = QHBoxLayout(self)
        row.setContentsMargins(0, 0, 0, 0)
        row.addWidget(combo, 2)
        row.addWidget(self.search, 1)
        self.search.textChanged.connect(self.filter_items)

    def filter_items(self):
        query = self.search.text().strip().casefold()
        for index in range(self.combo.count()):
            self.combo.view().setRowHidden(index, query not in self.combo.itemText(index).casefold())


def actor_scroll_area(panel):
    scroll = QScrollArea()
    scroll.setWidgetResizable(True)
    # Expanded forms must grow inside the scroll area instead of squeezing fields.
    panel.layout().setSizeConstraint(QLayout.SizeConstraint.SetMinimumSize)
    scroll.setWidget(panel)
    return scroll


def paint_card_background(painter, card, color, selected, hovered=False):
    """Draw the shared resource card background and selection border."""
    palette = QApplication.instance().palette()
    if selected:
        background = palette.color(QPalette.ColorRole.Highlight)
        painter.setPen(QPen(QColor(242, 247, 255), 2))
    elif hovered:
        background = palette.color(QPalette.ColorRole.AlternateBase)
        painter.setPen(Qt.PenStyle.NoPen)
    else:
        background = palette.color(QPalette.ColorRole.Base)
        painter.setPen(Qt.PenStyle.NoPen)
    painter.setBrush(background)
    painter.drawRoundedRect(card, 5, 5)


class ResourceCardDelegate(QStyledItemDelegate):
    @staticmethod
    def _paint_enabled_glow(painter, card, color, selected):
        """Faction-coloured halo and tint for an enabled card; text colours stay untouched."""
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        painter.setBrush(Qt.BrushStyle.NoBrush)
        for grow, alpha in ((3, 45), (2, 85), (1, 140)):
            painter.setPen(QPen(QColor(color.red(), color.green(), color.blue(), alpha), 1.4))
            painter.drawRoundedRect(card.adjusted(-grow, -grow, grow, grow), 5 + grow, 5 + grow)
        if not selected:
            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(QColor(color.red(), color.green(), color.blue(), 34))
            painter.drawRoundedRect(card, 5, 5)

    @staticmethod
    def wrapped_text(text, font, width):
        layout = QTextLayout(text, font)
        option = QTextOption()
        option.setWrapMode(QTextOption.WrapMode.WrapAtWordBoundaryOrAnywhere)
        layout.setTextOption(option)
        layout.beginLayout()
        height = 0
        while True:
            line = layout.createLine()
            if not line.isValid():
                break
            line.setLineWidth(width)
            line.setPosition(QPointF(0, height))
            height += line.height()
        layout.endLayout()
        return layout, height

    def text_layout(self, index, width):
        view = self.parent()
        size = min(view.preview_size, max(48, (width - 6) // 3))
        text_width = max(20, width - size - 36 -
                         (30 if index.data(Qt.ItemDataRole.CheckStateRole) is not None else 0))
        font = QFont(view.font())
        title = QFont(font)
        title.setBold(True)
        title_layout, title_height = self.wrapped_text(str(index.data() or ''), title, text_width)
        detail_layout, detail_height = self.wrapped_text(str(index.data(DETAIL_ROLE) or '').replace('\n', '\u2028'), font, text_width)
        return size, text_width, title_layout, detail_layout, title_height, detail_height

    def sizeHint(self, option, index):
        size, _, _, _, title, detail = self.text_layout(index, self.parent().viewport().width())
        return QSize(0, round(max(size + 24, title + detail + 32)))

    def paint(self, painter, option, index):
        view = self.parent()
        card = option.rect.adjusted(3, 3, -3, -3)
        painter.save()
        color = index.data(COLOR_ROLE) or QColor(175, 175, 175)
        selected = bool(option.state & QStyle.StateFlag.State_Selected)
        draft = bool(index.data(DRAFT_ROLE))
        if draft:
            color = QColor(155, 155, 155)
        checked = index.data(Qt.ItemDataRole.CheckStateRole)
        paint_card_background(painter, card, color, selected,
                              bool(option.state & QStyle.StateFlag.State_MouseOver))
        if draft:
            painter.setPen(QPen(QColor(225, 225, 225), 2) if selected else Qt.PenStyle.NoPen)
            painter.setBrush(QColor(75, 75, 75) if selected else QColor(48, 48, 48))
            painter.drawRoundedRect(card, 5, 5)
        if checked == Qt.CheckState.Checked.value:
            self._paint_enabled_glow(painter, card, color, selected)
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(color)
        painter.drawRoundedRect(QRect(card.left(), card.top() + 7, 3, card.height() - 14), 1, 1)
        size, width, title_layout, detail_layout, title_height, detail_height = self.text_layout(index, option.rect.width())
        image_rect = QRect(card.left() + 10, card.center().y() - size // 2, size, size)
        painter.fillRect(image_rect, QColor(23, 23, 23))
        icon = index.data(Qt.ItemDataRole.DecorationRole)
        if icon is not None and not icon.isNull():
            ratio = view.devicePixelRatioF()
            pix = icon.pixmap(QSize(round((size - 12) * ratio), round((size - 12) * ratio)))
            fitted = pix.size().scaled(image_rect.adjusted(6, 6, -6, -6).size(),
                                       Qt.AspectRatioMode.KeepAspectRatio)
            target = QRect(image_rect.center().x() - fitted.width() // 2,
                           image_rect.center().y() - fitted.height() // 2,
                           fitted.width(), fitted.height())
            if draft:
                gray = pix.toImage().convertToFormat(pix.toImage().Format.Format_Grayscale8)
                painter.setOpacity(.6)
                painter.drawImage(target, gray)
                painter.setOpacity(1)
            else:
                painter.drawPixmap(target, pix, pix.rect())
        else:
            painter.setPen(QColor(150, 150, 150))
            painter.drawText(image_rect, Qt.AlignmentFlag.AlignCenter, '—')
        left = image_rect.right() + 12
        right = card.right() - 8
        if checked is not None:
            box = QStyleOptionButton()
            box.rect = QRect(right - 20, card.center().y() - 10, 20, 20)
            box.state = QStyle.StateFlag.State_Enabled | (QStyle.StateFlag.State_On
                         if checked == Qt.CheckState.Checked.value else QStyle.StateFlag.State_Off)
            view.style().drawControl(QStyle.ControlElement.CE_CheckBox, box, painter, view)
            right -= 30
        painter.setPen(QColor(210, 210, 210) if draft else
                       option.palette.color(QPalette.ColorRole.HighlightedText) if selected else color)
        top = card.center().y() - (title_height + detail_height + 8) // 2
        title_layout.draw(painter, QPointF(left, top))
        painter.setPen(QColor(185, 185, 185) if draft else
                       option.palette.color(QPalette.ColorRole.HighlightedText if selected else QPalette.ColorRole.Text))
        detail_layout.draw(painter, QPointF(left, top + title_height + 8))
        painter.restore()


class PreviewList(IndexedListWidget):
    previewsRequested = Signal()

    def __init__(self, large_text=True):
        super().__init__()
        self.preview_level = 0
        if large_text:
            font = self.font()
            font.setPointSizeF(max(11, font.pointSizeF() + 2))
            self.setFont(font)
        self.setItemDelegate(ResourceCardDelegate(self))
        self.setMouseTracking(True)
        self.setVerticalScrollMode(QAbstractItemView.ScrollMode.ScrollPerPixel)
        self.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        self.setSpacing(3)
        self.verticalScrollBar().valueChanged.connect(lambda _value: self.previewsRequested.emit())
        self.setMinimumHeight(170)

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self.doItemsLayout()
        self.previewsRequested.emit()

    @property
    def preview_size(self):
        return PREVIEW_PIXELS[self.preview_level]

    def keyPressEvent(self, event):
        item = self.currentItem()
        if (event.key() == Qt.Key.Key_Space and item is not None
                and item.data(Qt.ItemDataRole.CheckStateRole) is not None):
            self.itemClicked.emit(item)
            event.accept()
            return
        super().keyPressEvent(event)

    def preview_controls(self, row=None):
        """Append the preview size stepper, right aligned, to ``row`` (a new row if omitted)."""
        row = QHBoxLayout() if row is None else row
        row.addStretch()
        minus, plus, label = QPushButton('−'), QPushButton('+'), QLabel(f'{self.preview_level + 1}/3')
        minus.setToolTip('Smaller previews')
        plus.setToolTip('Larger previews')
        label.setToolTip('Preview size')
        minus.setEnabled(self.preview_level > 0)
        plus.setEnabled(self.preview_level < 2)
        for button in (minus, plus):
            button.setFixedWidth(32)
        def step(delta):
            self.preview_level = max(0, min(2, self.preview_level + delta))
            label.setText(f'{self.preview_level + 1}/3')
            minus.setEnabled(self.preview_level > 0)
            plus.setEnabled(self.preview_level < 2)
            self.doItemsLayout()
            self.previewsRequested.emit()
        minus.clicked.connect(lambda: step(-1))
        plus.clicked.connect(lambda: step(1))
        for widget in (minus, label, plus):
            row.addWidget(widget)
        return row


def set_card(item, title, detail, color, resource):
    item.setText(title)
    item.setData(DETAIL_ROLE, detail)
    item.setData(COLOR_ROLE, QColor(*color))
    item.setData(RESOURCE_ROLE, resource)
    item.setToolTip(f'{title}\n{detail}')


def color_faction_items(combo, colors):
    """Give every popup entry its own faction colour (a plain styled combo paints them all alike)."""
    if type(combo.itemDelegate()) is not QStyledItemDelegate:
        combo.setItemDelegate(QStyledItemDelegate(combo))
    for index in range(combo.count()):
        key = combo.itemData(index)
        combo.setItemData(index, QColor(*colors.get(key, (180, 180, 180))), Qt.ItemDataRole.ForegroundRole)


def faction_style(combo, colors):
    """Colour the closed field with the chosen faction and each popup entry with its own."""
    color_faction_items(combo, colors)
    color = colors.get(combo.currentData(), (180, 180, 180))
    combo.setStyleSheet(f'QComboBox {{ color: rgb{color}; }}')


def form_vehicle(combo):
    index = combo.currentIndex()
    value = (combo.itemData(index) if index >= 0 and combo.currentText() == combo.itemText(index)
             else int(combo.currentText().strip()))
    if value is None or value <= 0:
        raise ValueError('Choose a model or enter a positive vehicle ID.')
    return value
