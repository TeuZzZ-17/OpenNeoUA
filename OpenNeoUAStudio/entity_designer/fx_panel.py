"""Destruction FX preview of the Entity Designer.

Effects can be edited as script text, previewed live and explicitly saved.
``DestructionFxPanel`` is the tab page (which effects to show) and owns the
preview clock; ``transport_bar`` is the wide bar the editor places under
the viewport (playback, speed and the visual timeline).
"""

from __future__ import annotations

from studio.ui.playback_controls import PlaybackButton, studio_audio_state, themed_audio_icon
from studio.rendering.playback import DEFAULT_ANIMATION_SPEED

import math
from dataclasses import replace
from time import perf_counter

from PySide6.QtCore import QPointF, QRectF, QSignalBlocker, QSize, Qt, QTimer, Signal, QItemSelectionModel
from PySide6.QtGui import QAction, QColor, QIcon, QPainter, QPen, QPixmap, QPolygonF, QTextCursor
from PySide6.QtWidgets import (
    QAbstractItemView, QButtonGroup, QCheckBox, QComboBox, QFrame, QGridLayout, QGroupBox, QHBoxLayout, QLabel, QListWidget, QMenu,
    QListWidgetItem, QPushButton, QScrollArea, QSizePolicy, QSlider, QSpinBox, QStyle, QStyledItemDelegate, QStyleOptionViewItem,
    QVBoxLayout, QWidget, QMessageBox,
)

from entity_designer import destruction_fx as fx
from entity_designer.fx_audio import FxSoundPlayer
from entity_designer import fx_compat, fx_visuals
from entity_designer.fx_authoring import FxTextSession, effect_text
from studio.ui.cursor_themes import studio_cursor
from studio.ui.shell import COMPAT_STYLES, OPENNEOUA
from studio.ui.widgets import use_standard_list_style
from studio.ui.sorting import SortableListItem, SortableListWidget, add_list_sort

SPEEDS = (0.1, 0.25, 0.5, 1.0, 2.0, 4.0)
STATUS_GLYPHS = {
    fx.SEVERITY_FATAL: ("✖", "Breaks the script: the whole file stops loading."),
    fx.SEVERITY_UNKNOWN: ("?", "Contains keys Studio does not know."),
    fx.SEVERITY_IGNORED: ("⦸", "Ignored by the engine."),
    fx.SEVERITY_WARNING: ("⚠", "Loads with fallback values."),
}
# Preview tail after the last effect before a loop restarts.
LOOP_TAIL_MS = 400.0
# Longest gap between two painted frames whose skipped shakes still count.
SHAKE_LOOK_BACK_MS = 400.0
EMPTY_TIMELINE_MS = 2000.0
CHILD_CRATER_INDEX = -5  # Read-only visibility row for configured cluster descendants.

def _palette_icon(muted: bool) -> QIcon:
    """Palette glyph (three color dots); a white slash when switched off."""

    pixmap = QPixmap(20, 20)
    pixmap.fill(Qt.GlobalColor.transparent)
    painter = QPainter(pixmap)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    color = QColor("#8d96a3" if muted else "#eef0f4")
    painter.setPen(QPen(color, 1.4))
    painter.setBrush(Qt.BrushStyle.NoBrush)
    painter.drawEllipse(QRectF(2, 2, 16, 16))
    painter.setPen(Qt.PenStyle.NoPen)
    for center, dot in (((7, 8), "#e0524a"), ((13, 8), "#52c46b"), ((10, 13.5), "#4f8fe8")):
        painter.setBrush(QColor("#6e7782") if muted else QColor(dot))
        painter.drawEllipse(QPointF(*center), 2.3, 2.3)
    if muted:
        painter.setPen(QPen(QColor("#eef0f4"), 2.0, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
        painter.drawLine(QPointF(3, 17), QPointF(17, 3))
    painter.end()
    return QIcon(pixmap)


KEY_GROUP_LABELS = {"sound": "Sound", "palette": "PAL", "shake": "Shake"}


def _damage_icon(hidden: bool) -> QIcon:
    """A burst (the area-damage mark); a white slash when switched off."""

    pixmap = QPixmap(20, 20)
    pixmap.fill(Qt.GlobalColor.transparent)
    painter = QPainter(pixmap)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    burst = QPolygonF()
    for index in range(16):
        angle = math.pi * index / 8.0 - math.pi / 2.0
        reach = 8.5 if index % 2 == 0 else 4.2
        burst.append(QPointF(10 + math.cos(angle) * reach, 10 + math.sin(angle) * reach))
    painter.setPen(QPen(QColor("#6e7782" if hidden else "#ff9646"), 0.8))
    painter.setBrush(QColor("#6e7782" if hidden else "#ff6038"))
    painter.drawPolygon(burst)
    painter.setPen(Qt.PenStyle.NoPen)
    painter.setBrush(QColor("#8d96a3" if hidden else "#ffe28c"))
    painter.drawEllipse(QPointF(10, 10), 2.6, 2.6)
    if hidden:
        painter.setPen(QPen(QColor("#eef0f4"), 2.0, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
        painter.drawLine(QPointF(3, 17), QPointF(17, 3))
    painter.end()
    return QIcon(pixmap)


def _shake_icon(muted: bool) -> QIcon:
    """A vibrating body with arcs on both sides; a white slash when switched off."""

    pixmap = QPixmap(20, 20)
    pixmap.fill(Qt.GlobalColor.transparent)
    painter = QPainter(pixmap)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    color = QColor("#8d96a3" if muted else "#eef0f4")
    painter.setPen(QPen(color, 1.5, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
    painter.setBrush(Qt.BrushStyle.NoBrush)
    painter.drawRoundedRect(QRectF(7, 4.5, 6, 11), 1.5, 1.5)
    # Vibration arcs on both sides of the body.
    for radius in (6.0, 9.0):
        rect = QRectF(10 - radius, 10 - radius, 2 * radius, 2 * radius)
        painter.drawArc(rect, -35 * 16, 70 * 16)
        painter.drawArc(rect, 145 * 16, 70 * 16)
    if muted:
        painter.setPen(QPen(QColor("#eef0f4"), 2.0, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
        painter.drawLine(QPointF(3, 17), QPointF(17, 3))
    painter.end()
    return QIcon(pixmap)


def _issues_status(issues) -> str:
    for severity in (fx.SEVERITY_FATAL, fx.SEVERITY_UNKNOWN,
                     fx.SEVERITY_IGNORED, fx.SEVERITY_WARNING):
        if any(issue.severity == severity for issue in issues):
            return severity
    return ""


class FxCheckBox(QCheckBox):
    """Use the same native indicator as the other editor tabs."""


class FxEffectDelegate(QStyledItemDelegate):
    """Keep Qt's standard list checkbox and selection painting."""


class FxTimeline(QWidget):
    """Ruler, one bar per effect, fades, model switch marks and the playhead.

    Pressing right of the labels moves the playhead there; dragging scrubs.
    """

    seekRequested = Signal(float)

    ROW = 18
    RULER = 18
    LABEL = 250
    GRAB = 5  # pixels around the playhead that show the grab cursor

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.tracks: list[fx.PreviewTrack] = []
        self.length = EMPTY_TIMELINE_MS
        self.time = 0.0
        self.highlight: int | None = None
        self._scrubbing = False
        self.setToolTip(
            "Effect timing overview. Solid = visible, darker ends = fade in/out, "
            "ticks = model switch, hatched = approximated physics. "
            "Click or drag to move the playhead.")
        self.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.setMouseTracking(True)
        self.setCursor(studio_cursor("point"))
        self.set_tracks([], EMPTY_TIMELINE_MS)

    def set_tracks(self, tracks, length: float) -> None:
        self.tracks = list(tracks)
        self.length = max(length, 1.0)
        self.setMinimumHeight(self.RULER + self.ROW * max(1, len(self.tracks)) + 6)
        self.update()

    def set_time(self, time_ms: float) -> None:
        self.time = time_ms
        self.update()

    def sizeHint(self) -> QSize:  # noqa: N802
        return QSize(800, self.minimumHeight())

    def _x(self, time_ms: float) -> float:
        span = max(1.0, self.width() - self.LABEL - 10)
        return self.LABEL + span * max(0.0, min(1.0, time_ms / self.length))

    def _time_at(self, x: float) -> float:
        """Inverse of ``_x``, clamped to the timeline."""
        span = max(1.0, self.width() - self.LABEL - 10)
        return self.length * max(0.0, min(1.0, (x - self.LABEL) / span))

    def mousePressEvent(self, event) -> None:  # noqa: N802
        x = event.position().x()
        if event.button() != Qt.MouseButton.LeftButton or x < self.LABEL - self.GRAB:
            super().mousePressEvent(event)
            return
        self._scrubbing = True
        self.setCursor(studio_cursor("closed"))
        self.seekRequested.emit(self._time_at(x))
        event.accept()

    def mouseMoveEvent(self, event) -> None:  # noqa: N802
        x = event.position().x()
        if self._scrubbing:
            self.seekRequested.emit(self._time_at(x))
            event.accept()
            return
        near = abs(x - self._x(self.time)) <= self.GRAB
        self.setCursor(studio_cursor("open" if near else "point"))
        super().mouseMoveEvent(event)

    def mouseReleaseEvent(self, event) -> None:  # noqa: N802
        if self._scrubbing and event.button() == Qt.MouseButton.LeftButton:
            self._scrubbing = False
            near = abs(event.position().x() - self._x(self.time)) <= self.GRAB
            self.setCursor(studio_cursor("open" if near else "point"))
            event.accept()
            return
        super().mouseReleaseEvent(event)

    def paintEvent(self, _event) -> None:  # noqa: N802
        painter = QPainter(self)
        painter.fillRect(self.rect(), QColor(22, 24, 28))
        painter.setPen(QColor(120, 126, 136))
        step = 100.0
        while self.length / step > 14:
            step *= 2.0 if str(int(step))[0] in "15" else 2.5
        tick = 0.0
        while tick <= self.length + 1e-6:
            x = self._x(tick)
            painter.drawLine(QPointF(x, self.RULER - 6), QPointF(x, self.RULER))
            painter.drawText(QPointF(x + 3, self.RULER - 8), f"{tick / 1000:g} s")
            tick += step
        for row, track in enumerate(self.tracks):
            top = self.RULER + 2 + row * self.ROW
            selected = track.source == self.highlight
            if selected:
                painter.fillRect(QRectF(0, top, self.width(), self.ROW),
                                 QColor(45, 52, 64))
            painter.setPen(QColor(240, 242, 246) if selected else QColor(180, 186, 196))
            painter.drawText(QRectF(8, top, self.LABEL - 14, self.ROW),
                             Qt.AlignmentFlag.AlignVCenter, track.label)
            end = track.end if math.isfinite(track.end) else self.length
            x0, x1 = self._x(track.start), self._x(end)
            color = QColor("#d98c4a" if track.approximate else "#5fb7e8")
            if track.source < 0:
                color = QColor("#5cbf72")
            bar = QRectF(x0, top + 4, max(3.0, x1 - x0), self.ROW - 8)
            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(color if selected else color.darker(140))
            painter.drawRoundedRect(bar, 3, 3)
            painter.setBrush(color.darker(260))
            if track.fade_in > 0:
                painter.drawRect(QRectF(
                    x0, bar.top(), self._x(track.start + track.fade_in) - x0,
                    bar.height()))
            if track.fade_out > 0 and math.isfinite(track.end):
                start = self._x(track.end - track.fade_out)
                painter.drawRect(QRectF(start, bar.top(), x1 - start, bar.height()))
            if track.approximate:
                painter.setBrush(Qt.BrushStyle.BDiagPattern)
                painter.drawRect(bar)
            painter.setPen(QPen(QColor(255, 255, 255, 170), 1.2))
            for mark in track.marks:
                x = self._x(mark)
                painter.drawLine(QPointF(x, bar.top()), QPointF(x, bar.bottom()))
        x = self._x(self.time)
        painter.setPen(QPen(QColor(255, 214, 90), 2.0))
        painter.drawLine(QPointF(x, 0), QPointF(x, self.height()))
        painter.end()



class FxEffectsList(SortableListWidget):
    """Select rows normally; paint visibility only from their checkboxes."""

    visibilityEdited = Signal()
    toggleSelectionRequested = Signal()
    editRequested = Signal(int)

    def __init__(self, parent=None):
        super().__init__(parent)
        self._drag_state = None
        self._drag_row = -1

    def checkbox_rect(self, row):
        """Use the delegate's actual indicator bounds for mouse hit testing."""
        option = QStyleOptionViewItem()
        self.initViewItemOption(option)
        self.itemDelegate().initStyleOption(option, self.indexFromItem(row))
        option.rect = self.visualItemRect(row)
        return self.style().subElementRect(QStyle.SubElement.SE_ItemViewItemCheckIndicator,
                                           option, self)

    def mousePressEvent(self, event):
        row = self.itemAt(event.position().toPoint())
        painting = (event.button() == Qt.MouseButton.LeftButton
                    and row is not None and row.data(Qt.ItemDataRole.UserRole) is not None
                    and self.checkbox_rect(row).contains(event.position().toPoint()))
        self._drag_state = (Qt.CheckState.Unchecked if row.checkState() == Qt.CheckState.Checked
                            else Qt.CheckState.Checked) if painting else None
        if not painting:
            super().mousePressEvent(event)
            return
        self._drag_row = self.row(row)
        with QSignalBlocker(self):
            super().mousePressEvent(event)
            row.setCheckState(self._drag_state)
        self.visibilityEdited.emit()

    def mouseDoubleClickEvent(self, event):
        row = self.itemAt(event.position().toPoint())
        if event.button() == Qt.MouseButton.LeftButton and row is not None \
                and row.data(Qt.ItemDataRole.UserRole) is not None \
                and self.checkbox_rect(row).contains(event.position().toPoint()):
            # A second rapid click arrives as a double-click, but still toggles once.
            self.mousePressEvent(event)
            return
        super().mouseDoubleClickEvent(event)

    def mouseMoveEvent(self, event):
        if self._drag_state is not None and event.buttons() & Qt.MouseButton.LeftButton:
            row = self.itemAt(event.position().toPoint())
            if row is not None and self.checkbox_rect(row).contains(event.position().toPoint()):
                position = self.row(row)
                with QSignalBlocker(self):
                    for index in range(min(position, self._drag_row), max(position, self._drag_row) + 1):
                        item = self.item(index)
                        if item.data(Qt.ItemDataRole.UserRole) is not None:
                            item.setCheckState(self._drag_state)
                self._drag_row = position
                self.visibilityEdited.emit()
        super().mouseMoveEvent(event)

    def mouseReleaseEvent(self, event):
        state = self._drag_state
        self._drag_state = None
        if state is None:
            super().mouseReleaseEvent(event)
            row = self.itemAt(event.position().toPoint())
            if (event.button() == Qt.MouseButton.LeftButton
                    and event.modifiers() == Qt.KeyboardModifier.NoModifier
                    and row is not None and row.data(Qt.ItemDataRole.UserRole) is not None
                    and not self.checkbox_rect(row).contains(event.position().toPoint())):
                self.editRequested.emit(row.data(Qt.ItemDataRole.UserRole))
            return
        # Native checkbox handling on release must not undo the painted state.
        with QSignalBlocker(self):
            super().mouseReleaseEvent(event)
            row = self.itemAt(event.position().toPoint())
            if row is not None and row.data(Qt.ItemDataRole.UserRole) is not None \
                    and self.checkbox_rect(row).contains(event.position().toPoint()):
                row.setCheckState(state)
        self.visibilityEdited.emit()

    def keyPressEvent(self, event):
        if event.key() in (Qt.Key.Key_Return, Qt.Key.Key_Enter):
            row = self.currentItem()
            if row is not None and row.data(Qt.ItemDataRole.UserRole) is not None:
                self.editRequested.emit(row.data(Qt.ItemDataRole.UserRole))
            event.accept()
            return
        if event.key() == Qt.Key.Key_Space:
            self.toggleSelectionRequested.emit()
            event.accept()
            return
        super().keyPressEvent(event)


class FxEffectsView(QWidget):
    """Effects list with its four visibility buttons.

    A click on an effect's text opens its code in the editor that slides out
    of the box, a click on its checkbox shows or hides it. Which effects are
    hidden lives in the panel.
    """

    HINT = "Click text to edit code · Checkboxes show/hide · Ctrl/Shift select rows"

    def __init__(self, panel, *, menu_source=None, parent=None):
        super().__init__(parent)
        self.panel = panel
        self._menu_source = menu_source or self.create_menu
        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(4)
        hint = QLabel(self.HINT, self)
        hint.setWordWrap(True)
        hint.setStyleSheet("color: #9aa0aa; font-size: 11px;")
        layout.addWidget(hint)
        self.list = FxEffectsList(self)
        self.list.setItemDelegate(FxEffectDelegate(self.list))
        self.list.setAlternatingRowColors(False)
        use_standard_list_style(self.list)
        self.list.setToolTip("Click text to edit code. Click or drag over checkboxes to show/hide. "
                             "Ctrl/Shift selects multiple effects; Space toggles their visibility.")
        self.list.setMouseTracking(True)
        self.list.setWordWrap(True)
        self.list.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection)
        self.list.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        self.list.setVerticalScrollMode(QListWidget.ScrollMode.ScrollPerPixel)
        self.list.visibilityEdited.connect(self.visibility_edited)
        self.list.toggleSelectionRequested.connect(self.toggle_selected_visibility)
        self.list.editRequested.connect(self.panel.edit_effect_code)
        self.list.itemChanged.connect(self._item_toggled)
        self.list.currentRowChanged.connect(self._row_selected)
        self.list.itemSelectionChanged.connect(self._row_selected)
        header = QHBoxLayout()
        header.setSpacing(8)
        layout.addLayout(header)
        add_list_sort(layout, self.list, label="Effect", stretch=1, button_layout=header)
        save_note = QLabel("No Overwrite needed: this tab writes the script itself. "
                           "Ctrl+S saves edited code, Delete is saved at once.", self)
        save_note.setWordWrap(True)
        save_note.setStyleSheet("color: #f0b25a; font-size: 11px;")
        header.addWidget(save_note, 1)
        buttons = QGridLayout()
        self.actions = []
        definitions = (
            ("Show All", "show_all_button", panel.show_all),
            ("Hide All", "hide_all_button", panel.hide_all),
            ("Hide Selected", "hide_selected_button", lambda: self.set_selected_visibility(False)),
            ("Show Selected", "show_selected_button", self.show_selected),
        )
        for index, (text, name, callback) in enumerate(definitions):
            action = QAction(text, self)
            action.triggered.connect(callback)
            self.actions.append(action)
            button = QPushButton(text, self)

            button.clicked.connect(action.trigger)
            action.changed.connect(lambda a=action, b=button: b.setEnabled(a.isEnabled()))
            setattr(self, name, button)
            buttons.addWidget(button, index // 2, index % 2)
        self.show_selected_button.setToolTip("Show only the selected effects and hide all others.")
        # Delete is not a visibility action: it has its own action, shared with the menu.
        self.delete_action = QAction("Delete Effect", self)
        self.delete_action.setToolTip(
            "Remove the selected effects from the script file (asks first).")
        self.delete_action.triggered.connect(self.delete_selected)
        # Add writes a new, empty effect: what is typed in it decides its type.
        self.add_action = QAction("Add Effect", self)
        self._add_tooltip = (
            "Add an empty effect and open it in the code editor. What you write in it "
            "decides its type; saving writes it into the script file. Model, ground decal "
            "and crater keys open their existing row and retain its other values.")
        self.add_action.setToolTip(self._add_tooltip)
        self.add_action.triggered.connect(self.panel.add_effect)
        self.add_button = QPushButton("Add", self)
        self.add_button.setToolTip(self.add_action.toolTip())
        self.add_button.clicked.connect(self.add_action.trigger)
        self.add_action.changed.connect(
            lambda: self.add_button.setEnabled(self.add_action.isEnabled()))
        buttons.addWidget(self.add_button, 0, 2)
        self.delete_button = QPushButton("Delete", self)
        self.delete_button.setToolTip(self.delete_action.toolTip())
        self.delete_button.clicked.connect(self.delete_action.trigger)
        self.delete_action.changed.connect(
            lambda: self.delete_button.setEnabled(self.delete_action.isEnabled()))
        buttons.addWidget(self.delete_button, 1, 2)
        layout.addLayout(buttons)
        self.list.itemSelectionChanged.connect(self.update_actions)
        self.list.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.list.customContextMenuRequested.connect(self.show_context_menu)
        self.fill()

    # -- rows ---------------------------------------------------------------------------

    def fill(self, *, keep_selection=False, current=None) -> None:
        panel = self.panel
        selected = ({row.data(Qt.ItemDataRole.UserRole) for row in self.list.selectedItems()}
                    if keep_selection else set())
        # The preview keeps outlining the highlighted effect through a refill
        # (a watched file that changed, a delete...): its row stays selected.
        if panel.highlight is not None:
            selected.add(panel.highlight)
        if current is None:
            current = panel.highlight
        with QSignalBlocker(self.list):
            self.list.clear()
            self._add_state_rows(selected)
            self._add_child_crater_row(selected)
            for index, item in enumerate(panel.document.items):
                level = None
                if isinstance(item, fx.FxBlank):
                    color = "#6f7682"
                    issues = ()
                    title = "New effect"
                    detail = "Empty · write an effect or model, decal / crater keys"
                elif isinstance(item, fx.FxKeyGroup):
                    level = fx_compat.key_group_level(item, panel.context)
                    issues = fx.key_group_issues(item, panel.context)
                    title = f"{KEY_GROUP_LABELS[item.kind]} · {item.event}"
                    detail = fx.key_group_summary(item)
                else:
                    if isinstance(item, fx.FxBlock):
                        # begin_fx is an OpenNeoUA block: vanilla skips it.
                        level = OPENNEOUA
                        text = (f"{item.trigger or 'no trigger'}  ·  "
                                f"{fx.block_summary(item, panel.context)}")
                        issues = fx.interpret_block(item, panel.context).issues
                    else:
                        level = fx_compat.dest_line_level(item)
                        parsed = item.parsed
                        text = (f"{parsed.kind if parsed else '?'}  ·  "
                                f"{fx.dest_summary(item, panel.catalog)}")
                        issues = fx.dest_fx_issues(item)
                    parts = text.replace("Vanilla ", "", 1).split("  ·  ", 1)
                    trigger = parts[0]
                    summary = parts[1] if len(parts) > 1 else ""
                    mode, _, detail = summary.partition(" · ")
                    title = f"{mode} · {trigger}"
                    if isinstance(item, fx.FxBlock) and item.comment:
                        title += f" · {item.comment}"
                if level is not None:
                    color = COMPAT_STYLES[level].color
                glyph, meaning = STATUS_GLYPHS.get(_issues_status(issues), ("", ""))
                row = SortableListItem(title + (" · Warning" if glyph else "") + "\n" + detail)
                row.setFlags(row.flags() | Qt.ItemFlag.ItemIsUserCheckable)
                row.setCheckState(Qt.CheckState.Unchecked if index in panel.hidden_items
                                  else Qt.CheckState.Checked)
                row.setIcon(self._dot_icon(color))
                row.setForeground(QColor("#edf1f7"))
                compat = [COMPAT_STYLES[level].title] if level is not None else []
                row.setToolTip("\n".join(
                    compat + [meaning] + [issue.message for issue in issues]).strip())
                row.setData(Qt.ItemDataRole.UserRole, index)
                self.list.addItem(row)
                if index in selected:
                    row.setSelected(True)
            rows = {self.list.item(position).data(Qt.ItemDataRole.UserRole): position
                    for position in range(self.list.count())}
            # ``current`` is an effect index: state rows lead the list.
            if current in rows:
                self.list.setCurrentRow(rows[current], QItemSelectionModel.SelectionFlag.NoUpdate)
        if panel.highlight is not None and panel.highlight not in rows:
            panel.set_highlight(None)
        self.update_actions()

    @staticmethod
    def _dot_icon(color: str) -> QIcon:
        dot = QPixmap(12, 12)
        dot.fill(Qt.GlobalColor.transparent)
        painter = QPainter(dot)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QColor(color))
        painter.drawEllipse(2, 2, 8, 8)
        painter.end()
        return QIcon(dot)

    def _add_state_rows(self, selected) -> None:
        """The Model, Ground decal and (weapons) Crater rows lead the list."""

        panel = self.panel
        session = panel.state_session
        for index in fx_visuals.STATE_INDEXES:
            if index not in panel.visible_state_indexes():
                continue
            source = session.drafts[index] if session.drafts[index].strip() else session.originals[index]
            if index == fx_visuals.MODEL_INDEX:
                parser = fx_visuals.parse_model_text
                try:
                    values = parser(source)
                except ValueError:
                    values = parser(session.originals[index])
                level = fx_compat.model_level(values)
                text = "Model\n" + fx_visuals.model_summary(values)
                tip = "vp_ / base_ / 3ds_ of every model state"
            elif index == fx_visuals.CRATER_INDEX:
                try:
                    values = fx_visuals.parse_crater_text(source)
                except ValueError:
                    values = fx_visuals.parse_crater_text(session.originals[index])
                level = fx_compat.crater_level(values)
                text = "Crater\n" + fx_visuals.crater_summary(values)
                tip = ("crater_radius and crater_depth (a number or min~max) dig the ground "
                       "where the weapon hits it (a vehicle: under its wreck), and dent roofs and walls; crater_rim is the "
                       "raised border in % of the depth (default 20). The depth never goes "
                       "past half the radius. Both radius and depth are needed.")
            elif index == fx_visuals.DEATH_INDEX:
                try:
                    values = fx_visuals.parse_death_text(source)
                except ValueError:
                    values = fx_visuals.parse_death_text(session.originals[index])
                level = fx_compat.death_level(values)
                text = "Death behavior\n" + fx_visuals.death_summary(values)
                tip = ("disable_genesis: 1 removes the Genesis plasma on both creation and "
                       "death; at_death removes only the death plasma, at_birth only the creation "
                       "Genesis. air_dead: 1 skips the "
                       "falling wreck and plays DEATH2 in place, in mid-air (Flyer and UFO "
                       "classes only). Vehicle only; 0, absent or invalid = vanilla.")
            else:
                try:
                    values = fx_visuals.parse_decal_text(source)
                except ValueError:
                    values = fx_visuals.parse_decal_text(session.originals[index])
                level = fx_compat.decal_level(values)
                text = "Ground decal\n" + fx_visuals.decal_summary(values)
                profiles = ", ".join(str(number) for number in sorted(panel.decals))
                tip = ("ground_decal_id: decal profile (-1 = none). "
                       "ground_decal_size: manual diameter, a number or min~max."
                       + (f"\nProfiles found: {profiles}." if profiles else ""))
            row = SortableListItem(text)
            row.setFlags(row.flags() | Qt.ItemFlag.ItemIsUserCheckable)
            row.setCheckState(Qt.CheckState.Unchecked if index in panel.hidden_items
                              else Qt.CheckState.Checked)
            row.setIcon(self._dot_icon(COMPAT_STYLES[level].color))
            row.setForeground(QColor("#edf1f7"))
            row.setToolTip(f"{COMPAT_STYLES[level].title}\n{tip}")
            row.setData(Qt.ItemDataRole.UserRole, index)
            self.list.addItem(row)
            if index in selected:
                row.setSelected(True)

    def mark_dirty(self) -> None:
        """Append a star to the effects with unsaved code."""
        with QSignalBlocker(self.list):
            for position in range(self.list.count()):
                row = self.list.item(position)
                index = row.data(Qt.ItemDataRole.UserRole)
                if index is not None and index != CHILD_CRATER_INDEX:
                    lines = row.text().split("\n", 1)
                    lines[0] = lines[0].removesuffix(" *") + (
                        " *" if self.panel.session_for(index).is_dirty(index) else "")
                    row.setText("\n".join(lines))

    def _add_child_crater_row(self, selected) -> None:
        children = self.panel.cluster_crater_weapons()
        if not children:
            return
        names = ", ".join(str(child.weapon_id) for child in children)
        row = SortableListItem(f"Cluster craters\nWeapon {names}")
        row.setFlags(row.flags() | Qt.ItemFlag.ItemIsUserCheckable)
        row.setCheckState(Qt.CheckState.Unchecked if CHILD_CRATER_INDEX in self.panel.hidden_items
                          else Qt.CheckState.Checked)
        row.setIcon(self._dot_icon(COMPAT_STYLES[OPENNEOUA].color))
        row.setForeground(QColor("#edf1f7"))
        row.setToolTip(f"{COMPAT_STYLES[OPENNEOUA].title}\n"
                       "These craters belong to the cluster's child weapons. "
                       f"Open weapon {names} to edit their crater settings.")
        row.setData(Qt.ItemDataRole.UserRole, CHILD_CRATER_INDEX)
        self.list.addItem(row)
        if CHILD_CRATER_INDEX in selected:
            row.setSelected(True)

    def sync_checks(self) -> None:
        with QSignalBlocker(self.list):
            for position in range(self.list.count()):
                row = self.list.item(position)
                index = row.data(Qt.ItemDataRole.UserRole)
                if index is not None:
                    row.setCheckState(Qt.CheckState.Unchecked
                                      if index in self.panel.hidden_items
                                      else Qt.CheckState.Checked)

    def select_effect(self, index) -> None:
        for position in range(self.list.count()):
            if self.list.item(position).data(Qt.ItemDataRole.UserRole) == index:
                self.list.clearSelection()
                self.list.setCurrentRow(position)
                self.list.item(position).setSelected(True)
                self.list.scrollToItem(self.list.item(position))
                return

    def deselect_all(self) -> None:
        """No row selected: the white outline in the preview goes away too."""

        self.list.clearSelection()
        self.list.setCurrentRow(-1)
        # Do not rely only on the selection signals: a highlight left without a
        # selected row would keep drawing the white outline in the preview.
        self.panel.set_highlight(None)

    # -- actions ------------------------------------------------------------------------

    def update_actions(self) -> None:
        available = self.panel.has_rows()
        selected = any(row.data(Qt.ItemDataRole.UserRole) is not None
                       for row in self.list.selectedItems())
        for index, action in enumerate(self.actions):
            action.setEnabled(available and (index < 2 or selected))
        self.delete_action.setEnabled(bool(self.selected_indexes())
                                      and self.panel.text_session.can_add())
        session = self.panel.text_session
        self.add_action.setEnabled(session.can_add())
        reason = session.source_error or ("Open a definition from a script first."
                                          if session.end_line is None else "")
        tip = f"Cannot add an effect: {reason}" if reason else self._add_tooltip
        self.add_action.setToolTip(tip)
        self.add_button.setToolTip(tip)

    def selected_indexes(self) -> list[int]:
        indexes = {row.data(Qt.ItemDataRole.UserRole) for row in self.list.selectedItems()}
        if CHILD_CRATER_INDEX in indexes and self.panel.owns_cluster_craters():
            indexes.add(fx_visuals.CRATER_INDEX)
        return sorted(index for index in indexes if index is not None
                      and (index >= 0 or index in fx_visuals.DELETABLE_KEYS))

    def delete_selected(self) -> None:
        self.panel.delete_effects(self.selected_indexes())

    def create_menu(self):
        """Reuse the actions shared with the buttons: Add, Delete and the four visibility ones."""
        menu = QMenu(self)
        menu.addAction(self.add_action)
        edit = menu.addAction("Edit Effect Code")
        current = self.list.currentItem()
        index = current.data(Qt.ItemDataRole.UserRole) if current else None
        edit.setEnabled(index is not None and index != CHILD_CRATER_INDEX)
        edit.triggered.connect(lambda: self.panel.edit_effect_code(index))
        menu.addAction(self.delete_action)
        menu.addSeparator()
        for action in self.actions:
            menu.addAction(action)
        return menu

    def show_context_menu(self, position) -> None:
        row = self.list.itemAt(position)
        if row is not None and row.data(Qt.ItemDataRole.UserRole) is not None:
            if not row.isSelected():
                self.list.setCurrentItem(row, QItemSelectionModel.SelectionFlag.ClearAndSelect)
            else:
                self.list.setCurrentItem(row, QItemSelectionModel.SelectionFlag.NoUpdate)
        self._menu_source().exec(self.list.viewport().mapToGlobal(position))

    def visibility_edited(self) -> None:
        # Checkbox clicks change the selection with signals blocked.
        self._row_selected()
        self.update_actions()
        self.panel.set_hidden_items({
            row.data(Qt.ItemDataRole.UserRole) for position in range(self.list.count())
            if (row := self.list.item(position)).data(Qt.ItemDataRole.UserRole) is not None
            and row.checkState() != Qt.CheckState.Checked})

    def set_selected_visibility(self, visible) -> None:
        with QSignalBlocker(self.list):
            for row in self.list.selectedItems():
                if row.data(Qt.ItemDataRole.UserRole) is not None:
                    row.setCheckState(Qt.CheckState.Checked if visible else Qt.CheckState.Unchecked)
        self.visibility_edited()

    def toggle_selected_visibility(self) -> None:
        rows = self.list.selectedItems()
        if rows:
            self.set_selected_visibility(any(row.checkState() != Qt.CheckState.Checked for row in rows))

    def show_selected(self) -> None:
        selected = {row.data(Qt.ItemDataRole.UserRole) for row in self.list.selectedItems()
                    if row.data(Qt.ItemDataRole.UserRole) is not None}
        if selected:
            self.panel.set_hidden_items(self.panel.all_row_indexes() - selected)

    def _item_toggled(self, row: QListWidgetItem) -> None:
        index = row.data(Qt.ItemDataRole.UserRole)
        if index is None:
            return
        hidden = set(self.panel.hidden_items)
        (hidden.discard if row.checkState() == Qt.CheckState.Checked else hidden.add)(index)
        self.panel.set_hidden_items(hidden)

    def _row_selected(self, _position: int = -1) -> None:
        """The white outline follows the selected effect row, never a bare current row."""

        row = self.list.currentItem()
        if row is None or not row.isSelected():
            chosen = [item for item in self.list.selectedItems()
                      if self._highlight_of(item) is not None]
            row = chosen[-1] if chosen else None
        index = self._highlight_of(row)
        if index != self.panel.highlight:
            self.panel.set_highlight(index)

    @staticmethod
    def _highlight_of(row):
        """Only effects are highlighted in the preview and on the timeline."""

        index = row.data(Qt.ItemDataRole.UserRole) if row is not None else None
        return index if index is not None and (index >= 0 or index == fx_visuals.DECAL_INDEX) else None


class DestructionFxPanel(QWidget):
    """Tab page and preview clock of the Destruction FX preview."""

    frameChanged = Signal()
    fitRequested = Signal()
    documentEdited = Signal()
    draftStateChanged = Signal()
    sourceSaved = Signal(object)
    # Script changes were saved: the editor reloads the definition.
    visualsSaved = Signal()
    previewRestarted = Signal()

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.context = fx.CONTEXT_VEHICLE
        self.state_session = fx_visuals.StateSession(())
        self.document = fx.FxDocument()
        self.text_session = FxTextSession(self.document, self.context)
        self.code_drawer = None
        self._pending_code_index = None
        self._linked_states: set[int] = set()   # state rows filled by one Add
        self.catalog: dict[int, fx.LegacyFxVehicle] = {}
        self.weapons: dict[int, fx.WeaponDef] = {}
        self.debuffs: dict[int, fx.DebuffSpec] = {}
        self.decals: dict[int, fx.DecalProfile] = {}
        self.settings = fx.EffectSettings()
        # (time, simulation, angles) of the last shake handed to the viewport.
        self._shake_cache = None
        self.unit = fx.UnitPhases()
        self.kamikaze = False
        self.current_trigger = fx.SEQUENCE_TRIGGER
        self.origin = (0.0, 0.0, 0.0)
        self.ground_y = 0.0
        self.unit_radius = 0.0
        self.seed = 1
        self.time_ms = 0.0
        self.speed = DEFAULT_ANIMATION_SPEED
        self.hidden_items: set[int] = set()
        self.highlight: int | None = None
        self.simulation: fx.PreviewSimulation | None = None
        # (launch, target) set by the Fire Area tab: the weapon is then fired from
        # its muzzle onto the ground instead of following the Visuals & FX trigger.
        self.shot: tuple[tuple, tuple] | None = None
        # Other projectiles of the same firing event (fire_x positions).
        self.volley: tuple = ()
        self.sound = FxSoundPlayer()
        self.sound.set_speed(self.speed)
        audio_state = studio_audio_state()
        self.sound.set_user_gain(audio_state.effective_gain())
        self.sound.set_muted(audio_state.muted)
        self._sound_events: list = []
        # Clock position the sounds were last advanced to (-1 = before 0 ms).
        self._sound_cursor = -1.0
        self._sound_notes: list[str] = []
        self._last_tick = None
        self._build_page()
        self.transport_bar = self._build_transport_bar()
        self._timer = QTimer(self)
        self._timer.setInterval(16)
        self._timer.timeout.connect(self._tick)
        self._rebuild_simulation()

    # -- page ----------------------------------------------------------------------

    def _build_page(self) -> None:
        layout = QVBoxLayout(self)
        layout.setContentsMargins(2, 3, 2, 3)
        layout.setSpacing(3)

        outer = layout
        preview = QGroupBox("Preview", self)
        layout = QVBoxLayout(preview)
        layout.setContentsMargins(6, 4, 6, 4)
        layout.setSpacing(4)
        self.carrier_combo = QComboBox(preview)
        self.carrier_combo.setToolTip("Choose which carrier or payload effects to preview and edit.")
        self.carrier_combo.hide()
        layout.addWidget(self.carrier_combo)
        self.weapon_box = QWidget(self)
        weapon_row = QHBoxLayout(self.weapon_box)
        weapon_row.setContentsMargins(0, 0, 0, 0)
        weapon_row.setSpacing(6)
        self.weapon_group = QButtonGroup(self)
        for text, trigger, tip in (
                ("Hits a unit", fx.WEAPON_HIT_UNIT,
                 "Projectile hits a unit: dead model, detonate and dest_fx death."),
                ("Hits the ground", fx.WEAPON_HIT_GROUND,
                 "Projectile hits terrain: megadeth model, impact_world and "
                 "dest_fx megadeth."),
                ("No cluster detonation", fx.WEAPON_HIT_GROUND_NO_CLUSTER,
                 "Cluster weapons only: the projectile hits terrain with all its "
                 "own effects, without splitting into its cluster.")):
            button = QPushButton(text, self.weapon_box)
            button.setCheckable(True)
            button.setToolTip(tip)

            button.setProperty("trigger", trigger)
            if trigger == fx.WEAPON_HIT_GROUND_NO_CLUSTER:
                self.no_cluster_button = button
                button.setEnabled(False)
            self.weapon_group.addButton(button)
            weapon_row.addWidget(button)
        weapon_row.addStretch(1)
        self.weapon_group.buttonClicked.connect(
            lambda button: self._set_trigger(button.property("trigger")))
        layout.addWidget(self.weapon_box)

        self.altitude_box = QWidget(self)
        altitude_row = QHBoxLayout(self.altitude_box)
        altitude_row.setContentsMargins(0, 0, 0, 0)
        self.altitude_label = QLabel("Flight altitude", self.altitude_box)
        altitude_row.addWidget(self.altitude_label)
        self.altitude_slider = QSlider(Qt.Orientation.Horizontal, self.altitude_box)
        self.altitude_slider.setRange(0, 3000)
        self.altitude_spin = QSpinBox(self.altitude_box)
        self.altitude_spin.setRange(0, 3000)
        self.altitude_spin.setSingleStep(50)
        self.altitude_spin.setMinimumWidth(80)
        altitude_row.addWidget(self.altitude_slider, 1)
        altitude_row.addWidget(self.altitude_spin)
        self.altitude_slider.valueChanged.connect(self.altitude_spin.setValue)
        self.altitude_spin.valueChanged.connect(self._altitude_changed)
        layout.addWidget(self.altitude_box)

        self.follow_unit = FxCheckBox("Follow unit with camera", self)
        self.follow_unit.setChecked(True)
        self.follow_unit.setToolTip("Follow the unit's position during flight and falling. Disable to explore the scene freely.")
        self.follow_unit.toggled.connect(lambda _on: self.fitRequested.emit())
        self.follow_unit.toggled.connect(lambda _on: self.frameChanged.emit())
        layout.addWidget(self.follow_unit)

        outer.addWidget(preview)
        self.effects_box = QGroupBox("Effects", self)
        outer.addWidget(self.effects_box, 1)
        layout = QVBoxLayout(self.effects_box)
        layout.setContentsMargins(6, 4, 6, 4)
        layout.setSpacing(4)
        self.reload_note = QLabel("Auto reload enabled · source files are watched", self)
        self.reload_note.setWordWrap(True)
        self.reload_note.setStyleSheet("color: #9fc3ad; font-size: 11px;")
        layout.addWidget(self.reload_note)
        self.effects_view = FxEffectsView(
            self, menu_source=lambda: self._create_effects_context_menu())
        # The list and its buttons stay reachable under their old names.
        self.effects_list = self.effects_view.list
        self._visibility_actions = self.effects_view.actions
        self.show_all_button = self.effects_view.show_all_button
        self.hide_all_button = self.effects_view.hide_all_button
        self.hide_selected_button = self.effects_view.hide_selected_button
        self.show_selected_button = self.effects_view.show_selected_button
        layout.addWidget(self.effects_view, 1)
        self.notes_label = QLabel(self)
        self.notes_label.setWordWrap(True)
        self.notes_label.setStyleSheet("color: #9aa0aa;")
        layout.addWidget(self.notes_label)

    # -- transport bar ------------------------------------------------------------------

    def _build_transport_bar(self) -> QWidget:
        bar = QFrame()
        bar.setObjectName("fxTransport")
        bar.setSizePolicy(QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Maximum)
        layout = QVBoxLayout(bar)
        layout.setContentsMargins(8, 5, 8, 5)
        layout.setSpacing(4)
        controls = QHBoxLayout()
        controls.setSpacing(4)

        def button(text: str, tip: str, checkable: bool = False) -> QPushButton:
            widget = QPushButton(text, bar)
            widget.setToolTip(tip)
            widget.setCheckable(checkable)

            widget.setFocusPolicy(Qt.FocusPolicy.NoFocus)
            controls.addWidget(widget)
            return widget

        self.restart_button = button("Restart", "Play again from the start")
        self.play_button = PlaybackButton(bar)
        controls.addWidget(self.play_button)
        self.stop_button = button("Stop", "Stop and rewind")
        self.loop_button = button("Loop", "Repeat the preview", True)
        self.loop_button.setChecked(True)
        self.shake_button = button("Shake", "Switch off the view shake (shk_*)", True)
        self.pal_button = button("Palette", "Switch off the palette flashes (pal_*)", True)
        self.damage_button = button(
            "Damage", "Hide the damage sphere and numbers of the weapon", True)
        # Sound controls close the button row: mute, then its volume slider.
        self.mute_button = button("Mute", "Mute the preview sounds", True)
        self.volume_slider = QSlider(Qt.Orientation.Horizontal, bar)
        self.volume_slider.setRange(0, 100)
        self.volume_slider.setSingleStep(5)
        self.volume_slider.setPageStep(10)
        self.volume_slider.setFixedWidth(84)
        self.volume_slider.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.volume_slider.setToolTip("Audio preview volume (0–100%)")
        self.volume_slider.setAccessibleName("Audio volume")
        self.volume_label = QLabel(bar)
        self.volume_label.setFixedWidth(34)
        self.volume_label.setAlignment(Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)
        controls.addWidget(self.volume_slider)
        controls.addWidget(self.volume_label)
        # The shared PlaybackButton is a wide accented text button; this narrow bar keeps a
        # plain play icon like its neighbours (no theme role, no fixed width).
        self.play_button.setProperty("studioRole", None)
        self.play_button.setMaximumWidth(16777215)  # QWIDGETSIZE_MAX
        for widget, symbol in (
                (self.restart_button, QStyle.StandardPixmap.SP_MediaSkipBackward),
                (self.play_button, QStyle.StandardPixmap.SP_MediaPlay),
                (self.stop_button, QStyle.StandardPixmap.SP_MediaStop),
                (self.loop_button, QStyle.StandardPixmap.SP_BrowserReload),
                (self.mute_button, QStyle.StandardPixmap.SP_MediaVolume)):
            widget.setText("")
            widget.setIcon(self._transport_icon(symbol))
            widget.setIconSize(QSize(20, 20))

            widget.setMinimumWidth(28)
        self.restart_button.setAccessibleName("Restart")
        self.play_button.setAccessibleName("Play / pause")
        self.stop_button.setAccessibleName("Stop")
        self.loop_button.setAccessibleName("Loop")
        self.mute_button.setAccessibleName("Mute sound")
        self.mute_button.toggled.connect(self._mute_toggled)
        self.shake_button.setText("")
        self.shake_button.setIcon(_shake_icon(False))
        self.shake_button.setIconSize(QSize(20, 20))
        self.shake_button.setMinimumWidth(28)
        self.shake_button.toggled.connect(self._shake_toggled)
        self.shake_button.setChecked(True)
        self.shake_button.setAccessibleName("Mute view shake")
        self.pal_button.setText("")
        self.pal_button.setIcon(_palette_icon(False))
        self.pal_button.setIconSize(QSize(20, 20))
        self.pal_button.setMinimumWidth(28)
        self.pal_button.toggled.connect(self._palette_toggled)
        self.pal_button.setAccessibleName("Mute palette flashes")
        self.damage_button.setText("")
        self.damage_button.setIcon(_damage_icon(False))
        self.damage_button.setIconSize(QSize(20, 20))
        self.damage_button.setMinimumWidth(28)
        self.damage_button.toggled.connect(self._damage_toggled)
        self.damage_button.setChecked(True)
        self.damage_button.setAccessibleName("Hide damage marks")
        # Eight icon buttons must fit the narrow right panel.
        for icon_button in (self.restart_button, self.play_button, self.stop_button,
                            self.loop_button, self.shake_button, self.pal_button,
                            self.damage_button, self.mute_button):
            icon_button.setMinimumWidth(24)
        self.restart_button.clicked.connect(self.restart)
        self.play_button.toggled.connect(self._play_toggled)
        self.stop_button.clicked.connect(self.stop)
        controls.addSpacing(10)
        self.speed_combo = QComboBox(bar)
        self.speed_combo.setToolTip("Playback speed")
        for speed in SPEEDS:
            self.speed_combo.addItem(f"{speed:g}×", speed)
        self.speed_combo.setCurrentIndex(self.speed_combo.findData(self.speed))
        self.speed_combo.setSizeAdjustPolicy(
            QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
        self.speed_combo.setMinimumContentsLength(3)
        self.speed_combo.currentIndexChanged.connect(self._speed_changed)
        controls.addWidget(self.speed_combo)
        controls.addStretch(1)
        self.time_label = QLabel(bar)
        self.time_label.setStyleSheet(
            "font-size: 13px; font-family: monospace; color: #ffd65a;")
        controls.addWidget(self.time_label)
        layout.addLayout(controls)

        audio_state = studio_audio_state()
        self.volume_slider.valueChanged.connect(audio_state.set_volume)
        audio_state.bind(self, self._sync_audio_controls)
        self._sync_audio_controls()

        self.timeline = FxTimeline(bar)
        scroll = QScrollArea(bar)
        scroll.setWidgetResizable(True)
        scroll.setFrameShape(QFrame.Shape.NoFrame)
        scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        scroll.setWidget(self.timeline)
        self.timeline.seekRequested.connect(self.seek)
        # A few rows are visible at once; longer lists scroll.
        scroll.setMinimumHeight(80)
        scroll.setMaximumHeight(122)
        scroll.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Preferred)
        layout.addWidget(scroll)
        return bar

    # -- data in ------------------------------------------------------------------------

    def set_context(self, context: str, document: fx.FxDocument, *,
                    catalog=None, unit: fx.UnitPhases | None = None,
                    keep_view: bool = False, weapons=None, debuffs=None,
                    decals=None, settings=None, kamikaze=False) -> None:
        """Show one definition; ``keep_view`` keeps time and hidden effects."""

        self.context = context
        self.kamikaze = kamikaze
        self.carrier_combo.setVisible(kamikaze)
        self.document = document
        self.text_session = FxTextSession(document, context)
        if self.code_drawer is not None:
            self._pending_code_index = (self.code_drawer.index
                                        if keep_view and self.code_drawer.expanded else None)
            self.code_drawer.reset()
        self.catalog = dict(catalog or {})
        self.weapons = dict(weapons or {})
        self.debuffs = dict(debuffs or {})
        self.decals = dict(decals or {})
        self.settings = settings or fx.EffectSettings()
        self.sound.master_volume = self.settings.volume
        self.unit = unit or fx.UnitPhases(weapon=context == fx.CONTEXT_WEAPON)
        if not keep_view:
            self.hidden_items.clear()
            self.highlight = self.timeline.highlight = None
            self.seed = 1
            self.time_ms = 0.0
            self.current_trigger = (fx.WEAPON_HIT_GROUND if self.unit.weapon
                                    else fx.SEQUENCE_TRIGGER)
        weapon = context == fx.CONTEXT_WEAPON and not kamikaze
        self.weapon_box.setVisible(weapon)
        self.follow_unit.setText(
            "Follow weapon with camera" if weapon
            else "Follow unit with camera")
        self.follow_unit.setToolTip(
            "Follow the weapon's position during flight and impact. Disable "
            "to explore the scene freely." if weapon else
            "Follow the unit's position during flight and falling. Disable "
            "to explore the scene freely.")
        self._sync_cluster_button()
        self.altitude_box.setVisible(weapon or self.unit.flies)
        # Vehicles: kill height of flying units (0 = ground). Weapons: the
        # height the projectile falls from, so it can never be 0.
        minimum = 50 if weapon else 0
        self.altitude_label.setText("Projectile altitude" if weapon else "Flight altitude")
        self.altitude_label.setToolTip(
            "Height the weapon starts from before it falls onto the target. "
            "Higher means a longer flight." if weapon else
            "Height of the kill for flying units: the unit explodes in the "
            "air (air_destroyed), falls, and the ground effects start on "
            "impact. 0 = killed on the ground.")
        with QSignalBlocker(self.altitude_spin), QSignalBlocker(self.altitude_slider):
            for widget in (self.altitude_spin, self.altitude_slider):
                widget.setRange(minimum, 3000)
            value = int(self.unit.altitude) if self.unit.altitude > 0 else int(
                fx.DEFAULT_PROJECTILE_ALTITUDE if weapon else 0)
            self.altitude_spin.setValue(value)
            self.altitude_slider.setValue(value)
        count = len(self.document.items)
        self.hidden_items = {index for index in self.hidden_items if index < count}
        self._fill_list(keep_selection=keep_view)
        self._rebuild_simulation()
        self.seek(min(self.time_ms, self._length()))
        if keep_view and self.is_playing() and self._sound_cursor >= 0:
            # A reload while playing: loops that are in progress start again.
            self.sound.resume(self._sound_events, self.time_ms)

    def set_scene(self, origin, ground_y: float, unit_radius: float, *, transform=None, overeof=None,
                  scale=None, euler=None) -> None:
        values = (tuple(origin), float(ground_y), float(unit_radius))
        unit = replace(self.unit, transform=transform if transform is not None else self.unit.transform,
                       overeof=overeof if overeof is not None else self.unit.overeof,
                       scale=scale if scale is not None else self.unit.scale,
                       euler=euler if euler is not None else self.unit.euler)
        if values == (self.origin, self.ground_y, self.unit_radius) and unit == self.unit:
            return
        self.origin, self.ground_y, self.unit_radius = values
        self.unit = unit
        self._sync_cluster_button()
        self._rebuild_simulation()

    def _sync_cluster_button(self) -> None:
        """"No cluster detonation" works only for a weapon that has a cluster."""

        cluster = self.unit.weapon and self.unit.cluster is not None
        self.no_cluster_button.setEnabled(cluster)
        if not cluster and self.current_trigger == fx.WEAPON_HIT_GROUND_NO_CLUSTER:
            self.current_trigger = fx.WEAPON_HIT_GROUND
        for widget in self.weapon_group.buttons():
            widget.setChecked(widget.property("trigger") == self.current_trigger)

    def _set_trigger(self, trigger: str) -> None:
        self.current_trigger = trigger
        self._rebuild_simulation()
        self.seek(0.0)

    def _altitude_changed(self, value: int) -> None:
        with QSignalBlocker(self.altitude_slider):
            self.altitude_slider.setValue(value)
        self.unit = replace(self.unit, altitude=float(value))
        self._rebuild_simulation()

    # -- effects list --------------------------------------------------------------------

    def _fill_list(self, **options) -> None:
        self.effects_view.fill(**options)
        if self.code_drawer is not None:
            self.code_drawer.schedule_sync()

    def _create_effects_context_menu(self):
        return self.effects_view.create_menu()

    def _show_effects_context_menu(self, position):
        self.effects_view.show_context_menu(position)

    def set_script_sources(self, origins, expected=None) -> None:
        self.text_session = FxTextSession(self.document, self.context, origins, expected)
        self.state_session = fx_visuals.StateSession(origins, expected=expected)
        self._linked_states = set()
        self._fill_list(keep_selection=True)
        self.update_text_status()
        self.effects_view.update_actions()
        if self._pending_code_index is not None:
            index = self._pending_code_index
            self._pending_code_index = None
            if not self.is_state_index(index) and self.document.items:
                index = min(index, len(self.document.items) - 1)
            self.edit_effect_code(index)

    @property
    def has_unsaved_text(self) -> bool:
        return self.text_session.dirty or self.state_session.dirty

    def is_state_index(self, index) -> bool:
        """The Model and Ground decal rows of the list have negative indexes (-1 means none)."""

        return index in fx_visuals.STATE_INDEXES

    def session_for(self, index):
        """The draft session that owns a list row: effects or model states."""

        return self.state_session if self.is_state_index(index) else self.text_session

    def edit_title(self, index) -> str:
        if index == fx_visuals.MODEL_INDEX:
            return "Model"
        if index == fx_visuals.DECAL_INDEX:
            return "Ground decal"
        if index == fx_visuals.CRATER_INDEX:
            return "Crater"
        if index == fx_visuals.DEATH_INDEX:
            return "Death behavior"
        return f"Effect {index + 1}"

    def edit_source(self, index) -> str:
        if self.is_state_index(index):
            origins = self.state_session.origins
            return str(origins[-1][0]) if origins else "Preview draft"
        session = self.text_session
        return str(session.sources[index].path) if len(session.sources) > index else "Preview draft"

    @property
    def hidden_states(self) -> set[str]:
        """Model states the preview does not draw: all of them when the Model row is off."""

        if fx_visuals.MODEL_INDEX not in self.hidden_items:
            return set()
        return {state for state, _label in fx_visuals.STATES}

    def all_row_indexes(self) -> set[int]:
        return (set(range(len(self.document.items)))
                | set(self.visible_state_indexes())
                | ({CHILD_CRATER_INDEX} if self.cluster_crater_weapons() else set()))

    def cluster_crater_weapons(self):
        return ([child for child in fx.cluster_chain(self.unit, self.weapons)
                 if child.unit.crater is not None]
                if self.context == fx.CONTEXT_WEAPON else [])

    def owns_cluster_craters(self) -> bool:
        """A self-spawning weapon uses the same script keys for both crater rows."""

        identity = self.state_session.identity
        return (identity is not None and fx_visuals.CRATER_INDEX in self.visible_state_indexes()
                and all(child.weapon_id == identity[1] for child in self.cluster_crater_weapons()))

    def visible_state_indexes(self) -> list[int]:
        session = self.state_session
        return [index for index in fx_visuals.STATE_INDEXES if index in session.originals
                and (session.originals[index].strip() or session.drafts[index].strip())]

    def has_rows(self) -> bool:
        return bool(self.document.items) or bool(self.visible_state_indexes()) \
            or bool(self.cluster_crater_weapons())

    def is_valid_index(self, index) -> bool:
        if self.is_state_index(index):
            return index in self.state_session.originals
        return index is not None and 0 <= index < len(self.document.items)

    def save_rows(self, indexes) -> bool:
        """Save the given list rows (None = all) to the script; False if it was refused.

        Effect code goes through ``FxTextSession``. Model states rewrite their keys,
        so effect drafts must be saved before a model-state change.
        """

        effects = (range(len(self.document.items)) if indexes is None
                   else [index for index in indexes if not self.is_state_index(index)])
        states = (self.state_session.indexes() if indexes is None
                  else [index for index in indexes if self.is_state_index(index)])
        if self._linked_states.intersection(states):
            # Rows filled by one Add are saved together.
            states = sorted(set(states) | self._linked_states)
            self._linked_states = set()
        paths = self.text_session.save(effects)
        if paths:
            self.sourceSaved.emit(paths)
            self.state_session.refresh_snapshots(paths, self.text_session.origins)
        visuals_saved = False
        if states:
            if self.text_session.dirty:
                raise ValueError("Save or revert the effect-code drafts first: "
                                 "the script is reloaded after a model change.")
            visuals_saved = self.state_session.save(states)
        if self.code_drawer is not None:
            self.code_drawer.set_expanded(False, animate=False)
        if visuals_saved or paths:
            self.visualsSaved.emit()
        return True

    def edit_effect_code(self, index) -> None:
        if index is None:
            return
        if self.is_state_index(index):
            if index not in self.state_session.originals:
                return
        elif not 0 <= index < len(self.document.items):
            return
        self._ensure_code_drawer().load_effect(index)

    def add_effect(self) -> None:
        """Add an empty effect and open it: what is written in it decides its type."""

        session = self.text_session
        try:
            index = session.add_blank()
        except ValueError as exc:
            QMessageBox.warning(self, "Effect was not added", str(exc))
            return
        self.document.items.append(fx.FxBlank())
        self._fill_list(current=index)
        self._rebuild_simulation()
        self.update_text_status()
        self.effects_view.select_effect(index)
        self.documentEdited.emit()
        self.edit_effect_code(index)

    def redirect_new_state(self, index, text) -> int:
        """Move a new draft of Model / Ground decal / Crater keys to its rows.

        Keys of several rows may be written together: each row gets its own
        lines, the editor keeps the first row and the others are saved with it.
        """
        session = self.text_session
        if index < 0 or not session.is_pending(index):
            return index
        state = self.state_session
        groups = fx_visuals.split_state_text(text, state.originals)
        if groups is None:
            return index
        for target in groups:
            if state.is_dirty(target):
                raise ValueError(f"The {self.edit_title(target)} row already has an unsaved draft. "
                                 "Save or reset that draft before adding these values.")
        merged = {target: fx_visuals.merge_new_state_text(target, lines, state.originals[target])
                  for target, lines in groups.items()}
        for target, value in merged.items():
            state.drafts[target] = value
        self._linked_states = set(merged) if len(merged) > 1 else set()
        target = next(iter(merged))
        session.discard_pending(index)
        self.document.items.pop(index)
        self.hidden_items = {i - 1 if i > index else i for i in self.hidden_items if i != index}
        if self.highlight == index:
            self.highlight = None
        elif self.highlight is not None and self.highlight > index:
            self.highlight -= 1
        self.timeline.highlight = self.highlight
        self.code_drawer.index = target
        if merged[target] != text:
            editor = self.code_drawer.code.editor
            saved_cursor = editor.textCursor()
            with QSignalBlocker(self.code_drawer.code):
                if merged[target].startswith(text):
                    cursor = QTextCursor(editor.document())
                    cursor.movePosition(QTextCursor.MoveOperation.End)
                    cursor.insertText(merged[target][len(text):])
                    editor.setTextCursor(saved_cursor)
                else:
                    # Lines of other rows left the editor: show this row's text only.
                    editor.setPlainText(merged[target])
                    editor.moveCursor(QTextCursor.MoveOperation.End)
        self._fill_list()
        self.effects_view.select_effect(target)
        self._rebuild_simulation()
        self.documentEdited.emit()
        return target

    def _ensure_code_drawer(self):
        """Create the editor and its tab once the panel sits in its final window."""
        if self.code_drawer is None:
            from entity_designer.fx_code_drawer import FxCodeDrawer
            self.code_drawer = FxCodeDrawer(self, self.window(), self.effects_box)
        return self.code_drawer

    def showEvent(self, event) -> None:  # noqa: N802
        super().showEvent(event)
        self._ensure_code_drawer()

    def delete_effects(self, indexes) -> bool:
        """Remove effects from their script file and from the preview, after asking."""

        states = set(indexes).intersection(fx_visuals.DELETABLE_KEYS, self.visible_state_indexes())
        indexes = sorted({i for i in indexes if 0 <= i < len(self.document.items)})
        if not indexes and not states:
            return False
        session = self.text_session
        if not session.can_add() or (states and self.state_session.source_error):
            QMessageBox.warning(
                self, "Effects were not deleted",
                session.source_error or self.state_session.source_error
                or "No script source is attached to these effects.")
            return False
        sources = {session.sources[i].path for i in indexes if not session.is_pending(i)}
        keys = {key for index in states for key in fx_visuals.DELETABLE_KEYS[index]}
        if any(self.state_session.originals[index].strip() for index in states):
            sources.update(path for path, _, _ in session.origins)
        files = ", ".join(sorted({path.name for path in sources}))
        count = len(indexes) + len(states)
        # An effect that was never saved is not in the file: no question needed.
        if sources:
            answer = QMessageBox.question(
                self, "Delete effects",
                f"Delete {count} effect{'s' if count > 1 else ''} from {files}?\n"
                "The script file is changed right away.",
                QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.Cancel,
                QMessageBox.StandardButton.Cancel)
            if answer != QMessageBox.StandardButton.Yes:
                return False
        drawer = self.code_drawer
        if drawer is not None:
            drawer.timer.stop()      # an edit waiting for the timer must not revive a deleted effect
        total = len(self.document.items)
        try:
            paths = session.delete(indexes, keys=keys)
        except (OSError, ValueError, RuntimeError, UnicodeError) as exc:
            QMessageBox.warning(self, "Effects were not deleted", str(exc))
            return False
        self.state_session.refresh_snapshots(paths, session.origins)
        for index in states:
            self.state_session.originals[index] = self.state_session.drafts[index] = ""
        for key in keys:
            self.state_session.values.pop(key, None)
        self._linked_states.difference_update(states)
        if fx_visuals.DECAL_INDEX in states:
            self.unit = replace(self.unit, ground_decal_id=-1, decal_size=(0.0, 0.0))
        if fx_visuals.DEATH_INDEX in states:
            self.unit = replace(self.unit, air_dead=False, disable_genesis="")
        if fx_visuals.CRATER_INDEX in states:
            self.unit = replace(self.unit, crater=None)
        identity = self.state_session.identity
        if self.unit.weapon and identity is not None and (child := self.weapons.get(identity[1])):
            child_unit = child.unit
            if fx_visuals.CRATER_INDEX in states:
                child_unit = replace(child_unit, crater=None)
            if fx_visuals.DECAL_INDEX in states:
                child_unit = replace(child_unit, ground_decal_id=-1, decal_size=(0.0, 0.0))
            self.weapons[child.weapon_id] = replace(child, unit=child_unit)
        gone = set(indexes)
        for index in reversed(indexes):
            del self.document.items[index]
        # Effects after a deleted one shift up: hidden marks, highlight and the
        # open editor follow them.
        position = {old: new for new, old in enumerate(
            i for i in range(total) if i not in gone)}
        self.hidden_items = {position[i] if i >= 0 else i
                             for i in self.hidden_items - states if i < 0 or i in position}
        if self.highlight not in self.visible_state_indexes():
            self.highlight = position.get(self.highlight)
        self.timeline.highlight = self.highlight
        if drawer is not None:
            if drawer.index in position:
                drawer.index = position[drawer.index]
            elif drawer.index not in self.visible_state_indexes():
                drawer.reset()
        self._fill_list()
        self._rebuild_simulation()
        self.update_text_status()
        self.sourceSaved.emit(paths)
        if states and not self.has_unsaved_text:
            self.visualsSaved.emit()
        self.documentEdited.emit()
        return True

    def apply_text_item(self, index, item) -> None:
        if self.is_state_index(index):
            # A model state shows its new draft in the preview once it is saved.
            self._fill_list(keep_selection=True)
            if index in self.visible_state_indexes():
                self.effects_view.select_effect(index)
            self.update_text_status()
            return
        if effect_text(self.document.items[index]) != effect_text(item):
            self.document.items[index] = item
            self._fill_list(keep_selection=True, current=index)
            self._rebuild_simulation()
            self.documentEdited.emit()
        self.update_text_status()

    def update_text_status(self) -> None:
        error = self.text_session.source_error or self.state_session.source_error
        self.reload_note.setText(
            "Editing unavailable · reload or check the source file" if error else
            "Unsaved effect code · preview updates live · Ctrl+S to save" if self.has_unsaved_text
            else "Auto reload enabled · source files are watched")
        self.reload_note.setToolTip(error)
        self.effects_view.mark_dirty()
        self.draftStateChanged.emit()

    def confirm_text_changes(self) -> bool:
        if not self.has_unsaved_text:
            return True
        answer = QMessageBox.question(
            self, "Unsaved effect code", "Save the edited effects before leaving this definition?",
            QMessageBox.StandardButton.Save | QMessageBox.StandardButton.Discard
            | QMessageBox.StandardButton.Cancel, QMessageBox.StandardButton.Cancel)
        if answer == QMessageBox.StandardButton.Cancel:
            return False
        if answer == QMessageBox.StandardButton.Save:
            try:
                paths = self.text_session.save(range(len(self.document.items)))
                self.sourceSaved.emit(paths)
                self.state_session.refresh_snapshots(paths, self.text_session.origins)
                if self.state_session.save(self.state_session.indexes()):
                    self.visualsSaved.emit()
            except (OSError, ValueError, RuntimeError, UnicodeError) as exc:
                QMessageBox.warning(self, "Effects were not saved", str(exc))
                return False
        else:
            for index in range(len(self.document.items)):
                self.document.items[index] = self.text_session.revert(index)
            for index in self.state_session.indexes():
                self.state_session.revert(index)
            self._fill_list()
            self._rebuild_simulation()
        if self.code_drawer is not None:
            self.code_drawer.reset()
        self.update_text_status()
        return True

    def set_hidden_items(self, hidden) -> None:
        """Single place where effect visibility changes."""
        if hidden != self.hidden_items:
            self.hidden_items = set(hidden)
            self._sync_checks()
            self._rebuild_simulation()
        else:
            self.timeline.update()
            self.frameChanged.emit()

    def set_highlight(self, index) -> None:
        self.highlight = index
        self.timeline.highlight = index
        self.timeline.update()
        self.frameChanged.emit()

    def hide_all(self):
        """Disable every effect while keeping the current row selection."""
        self.set_hidden_items(self.all_row_indexes())

    def show_all(self) -> None:
        self.set_hidden_items(set())

    def _sync_checks(self) -> None:
        self.effects_view.sync_checks()

    # -- simulation and clock -----------------------------------------------------------------

    def set_shot(self, shot, volley=()) -> None:
        """Fire the weapon along ``shot`` = (launch, target), or None for the normal
        preview; ``volley`` are more projectiles fired at the same time."""

        shot = None if shot is None else tuple(tuple(point) for point in shot)
        volley = tuple(tuple(tuple(point) for point in extra) for extra in volley)
        if shot == self.shot and volley == self.volley:
            return
        self.shot = shot
        self.volley = volley if shot is not None else ()
        self._rebuild_simulation()
        self.seek(0.0)

    def _rebuild_simulation(self) -> None:
        enabled = set(range(len(self.document.items))) - self.hidden_items
        shot = self.shot if self.context == fx.CONTEXT_WEAPON else None
        if self.kamikaze and self.unit.weapon:
            shot = None
            trigger = fx.KAMIKAZE_PAYLOAD_TRIGGER
        else:
            trigger = (fx.WEAPON_HIT_GROUND
                       if shot and self.current_trigger != fx.WEAPON_HIT_GROUND_NO_CLUSTER
                       else self.current_trigger)
        self.simulation = fx.PreviewSimulation(
            self.document, self.context, trigger, seed=self.seed,
            origin=self.origin, ground_y=self.ground_y,
            unit_radius=self.unit_radius, legacy_catalog=self.catalog,
            enabled=enabled, unit=self.unit, weapons=self.weapons,
            debuffs=self.debuffs,
            decals={} if fx_visuals.DECAL_INDEX in self.hidden_items else self.decals,
            root_craters=fx_visuals.CRATER_INDEX not in self.hidden_items,
            child_craters=CHILD_CRATER_INDEX not in self.hidden_items,
            settings=self.settings,
            shot=shot, volley=self.volley if shot else ())
        self.timeline.set_tracks(self.simulation.tracks, self._length())
        self.sound.stop_all()
        self._sound_events = self.simulation.sound_events
        self._sound_notes = []
        self.sound.missing.clear()
        self._show_notes()
        self._update_time_label()
        self.frameChanged.emit()

    def _show_notes(self) -> None:
        notes = list(dict.fromkeys(self.simulation.notes)) if self.simulation else []
        if self._sound_notes:
            notes.append("Sound file not found: " + ", ".join(self._sound_notes))
        self.notes_label.setText("\n".join(notes))
        self.notes_label.setVisible(bool(notes))

    def _length(self) -> float:
        duration = self.simulation.duration if self.simulation else 0.0
        return duration if duration > 0 else EMPTY_TIMELINE_MS

    def seek(self, time_ms: float, *, keep_sound: bool = False) -> None:
        self.time_ms = max(0.0, float(time_ms))
        if not keep_sound:
            # A jump in time silences everything; playback restarts from here.
            self.sound.stop_all()
            self._sound_cursor = -1.0 if self.time_ms <= 0 else self.time_ms
        self.timeline.set_time(self.time_ms)
        self._update_time_label()
        self.frameChanged.emit()

    def restart(self) -> None:
        if self.is_playing():
            self.previewRestarted.emit()
        self.seek(0.0)
        self.play_button.setChecked(True)

    def stop(self) -> None:
        self.play_button.setChecked(False)
        self.seek(0.0)

    def is_playing(self) -> bool:
        return self.play_button.isChecked()

    def _transport_icon(self, symbol):
        """Keep classic transport symbols readable against the dark controls."""
        pixmap = self.style().standardIcon(symbol).pixmap(20, 20)
        painter = QPainter(pixmap)
        painter.setCompositionMode(QPainter.CompositionMode.CompositionMode_SourceIn)
        painter.fillRect(pixmap.rect(), QColor("#eef0f4"))
        painter.end()
        return QIcon(pixmap)

    def _play_toggled(self, playing: bool) -> None:
        if playing and self.code_drawer is not None and self.code_drawer.timer.isActive():
            self.code_drawer.timer.stop()
            self.code_drawer._apply()
        # PlaybackButton's own slot has just set its text label: show the icon instead.
        self.play_button.setText("")
        self.play_button.setIcon(self._transport_icon(
            QStyle.StandardPixmap.SP_MediaPause if playing else QStyle.StandardPixmap.SP_MediaPlay))
        self.play_button.setToolTip("Pause destruction preview" if playing else "Play destruction preview")
        if playing:
            if self.time_ms <= 0.0 or self.time_ms >= self._length():
                self.previewRestarted.emit()
                self.seek(0.0)
            elif self._sound_cursor >= 0:
                self.sound.resume(self._sound_events, self.time_ms)
            self._last_tick = None
            self._timer.start()
        else:
            self._timer.stop()
            self.sound.stop_all()

    def _palette_toggled(self, muted: bool) -> None:
        self.pal_button.setIcon(_palette_icon(muted))
        self.pal_button.setToolTip(
            "Palette flashes switched off: click to show them" if muted
            else "Switch off the palette flashes (pal_*)")
        self.frameChanged.emit()

    def _damage_toggled(self, hidden: bool) -> None:
        self.damage_button.setIcon(_damage_icon(hidden))
        self.damage_button.setToolTip(
            "Damage marks hidden: click to show them" if hidden
            else "Hide the damage sphere and numbers of the weapon")
        self.frameChanged.emit()

    def damage_marks(self) -> list:
        """Damage spheres and numbers to draw now; none when switched off."""

        if self.simulation is None or self.damage_button.isChecked():
            return []
        return self.simulation.damage_at(self.time_ms)

    def _shake_toggled(self, muted: bool) -> None:
        self.shake_button.setIcon(_shake_icon(muted))
        self.shake_button.setToolTip(
            "View shake switched off: click to show it" if muted
            else "Switch off the view shake (shk_*)")
        self.frameChanged.emit()

    def shake_angles(self) -> tuple[float, float, float]:
        """Turn of the view now (radians around X, Y, Z); zero when switched off."""

        if self.simulation is None or self.shake_button.isChecked():
            return (0.0, 0.0, 0.0)
        now = self.time_ms
        cached = self._shake_cache
        if cached is not None and cached[0] == now and cached[1] is self.simulation:
            return cached[2]
        # The preview paints fewer frames than the game: the shake of the frames
        # skipped since the last paint counts too, so a short shake still shows.
        previous = cached[0] if cached is not None and cached[1] is self.simulation else now
        if not previous < now <= previous + SHAKE_LOOK_BACK_MS:
            previous = now
        angles = self.simulation.shake_angles_between(previous, now)
        self._shake_cache = (now, self.simulation, angles)
        return angles

    def palette_effects(self) -> list[tuple[int, float]]:
        """[(palette slot, strength)] of the current time; empty when switched off."""

        if self.simulation is None or self.pal_button.isChecked():
            return []
        return self.simulation.palette_effects_at(self.time_ms)

    def _speed_changed(self, index: int) -> None:
        """New playback speed: the sounds follow it and restart their loops."""

        self.speed = float(self.speed_combo.itemData(index))
        self.sound.set_speed(self.speed)
        if self.is_playing() and self._sound_cursor >= 0:
            self.sound.resume(self._sound_events, self.time_ms)

    def _sync_audio_controls(self, *_args) -> None:
        state = studio_audio_state()
        with QSignalBlocker(self.mute_button):
            self.mute_button.setChecked(state.muted)
        with QSignalBlocker(self.volume_slider):
            self.volume_slider.setValue(state.volume)
        self.mute_button.setIcon(themed_audio_icon(self.mute_button, state.muted))
        self.mute_button.setToolTip(
            "Sound muted: click to hear the preview" if state.muted
            else "Mute the preview sounds")
        self.volume_label.setText("Mute" if state.muted else f"{state.volume}%")
        self.sound.set_user_gain(state.effective_gain())
        self.sound.set_muted(state.muted)
        if not state.muted and self.is_playing() and self._sound_cursor >= 0:
            self.sound.resume(self._sound_events, self.time_ms)

    def _mute_toggled(self, muted: bool) -> None:
        studio_audio_state().set_muted(muted)
        self._sync_audio_controls()

    def _advance_sound(self, now: float) -> None:
        """Start and stop the sounds the clock just passed."""

        previous = self._sound_cursor
        if now < previous:
            # The preview looped back to the start.
            self.sound.stop_all()
            previous = -1.0
        self.sound.step(self._sound_events, previous, now)
        self._sound_cursor = now
        missing = sorted(self.sound.missing)
        if missing and missing != self._sound_notes:
            self._sound_notes = missing
            self._show_notes()

    def _tick(self) -> None:
        now = perf_counter()
        if self.timeline._scrubbing:
            # The hand holds the playhead; playback resumes from where it is let go.
            self._last_tick = None
            return
        if self._last_tick is None:
            self._last_tick = now
            return
        delta = (now - self._last_tick) * 1000.0 * self.speed
        self._last_tick = now
        time_ms = self.time_ms + delta
        length = self._length()
        if time_ms > length + LOOP_TAIL_MS:
            if self.loop_button.isChecked():
                self.previewRestarted.emit()
                time_ms = 0.0
            else:
                time_ms = length
                self.play_button.setChecked(False)
        self._advance_sound(time_ms)
        self.seek(time_ms, keep_sound=True)

    def _update_time_label(self) -> None:
        self.time_label.setText(
            f"{self.time_ms / 1000:.2f} / {self._length() / 1000:.2f} s")

    def preview_items(self):
        return self.simulation.items_at(self.time_ms) if self.simulation else []

    def required_vps(self) -> set[int]:
        """Every VP the preview can show, for owner loading."""

        unit = self.unit
        vps: set[int] = {ref.vp for ref in (unit.normal, unit.dead, unit.megadeth)
                         if ref.vp > 0}
        if unit.decoration is not None and unit.decoration.visual.vp > 0:
            vps.add(unit.decoration.visual.vp)
        if not unit.weapon and unit.genesis.vp > 0:
            vps.add(unit.genesis.vp)
        if unit.weapon:
            # Cluster children bring their own models and effects.
            vps |= fx.weapon_vps(unit, self.document, self.weapons, None,
                                 self.debuffs, self.catalog)
        for item in self.document.items:
            if isinstance(item, fx.FxBlock):
                spec = fx.interpret_block(item, self.context)
                vps.update(visual.vp for visual in spec.visuals if visual.vp > 0)
                vps.update(vp for vp in spec.vp_models if vp > 0)
                vps.update(vp for vp in spec.vp_impacts if vp > 0)
                if spec.bruch_id:
                    vps.update(self._legacy_vps(spec.bruch_id, 0))
            elif isinstance(item, fx.DestFxLine):
                dest = item.parsed
                if dest is not None:
                    vps.update(self._legacy_vps(dest.vehicle_id, 0))
        return vps

    def _legacy_vps(self, vehicle_id: int, depth: int) -> set[int]:
        vehicle = self.catalog.get(vehicle_id)
        if vehicle is None or depth >= fx.LEGACY_NESTING_LIMIT:
            return set()
        vps = {vp for vp in (vehicle.vp_dead, vehicle.vp_megadeth) if vp > 0}
        if vehicle.scale_fx is not None:
            vps.update(vehicle.scale_fx.vps)
        for effect in (*vehicle.chain_fx, *vehicle.bruch_effects):
            vps.update(visual.vp for visual in effect.visuals if visual.vp > 0)
            vps.update(vp for vp in (*effect.vp_models, *effect.vp_impacts) if vp > 0)
            if effect.bruch_id:
                vps.update(self._legacy_vps(effect.bruch_id, depth + 1))
        for child in vehicle.dest_fx:
            vps.update(self._legacy_vps(child.vehicle_id, depth + 1))
        return vps
