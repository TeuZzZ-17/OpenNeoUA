"""One Studio window hosting independent editor and file preview tabs."""

from __future__ import annotations

from pathlib import Path

from PySide6.QtCore import QEvent, Qt, QTimer
from PySide6.QtGui import QKeySequence, QPainter, QShortcut
from PySide6.QtWidgets import (
    QApplication, QFileDialog, QMainWindow, QMenu, QMessageBox, QStyle, QStyleOptionTabBarBase, QTabWidget,
    QToolButton, QVBoxLayout, QWidget,
)

from studio.ui.shell import TOOL_OPTIONS, install_workspace_shell


APP_TITLE = "OpenNeoUA Studio"
TOOL_TITLES = {option.key: option.title for option in TOOL_OPTIONS}
FILE_EDITORS = {
    ".base": "model_editor", ".ldf": "map_editor", ".3ds": "entity_designer",
    ".sdf": "sector_editor", ".sector": "sector_editor",
    ".skl": "wireframe_editor", ".sklt": "wireframe_editor",
}
IMAGE_SUFFIXES = {".ilbm", ".ilb", ".vbmp", ".pal", ".png", ".svg"}
AUDIO_SUFFIXES = {".wav", ".ogg"}
TEXT_SUFFIXES = {".txt", ".cfg", ".ini", ".scr", ".lua", ".md", ".json", ".log", ".xml", ".csv", ".collision"}
VIEWER_SUFFIXES = IMAGE_SUFFIXES | AUDIO_SUFFIXES | TEXT_SUFFIXES | {".anm"}


def file_workspace(path: Path) -> str | None:
    suffix = path.suffix.casefold()
    if path.name.casefold() == "set.bas":
        return "model_editor"
    if suffix == ".onua":
        from studio.exchange.onua_archive import is_sector_archive

        return "sector_editor" if is_sector_archive(path) else "model_editor"
    if suffix in VIEWER_SUFFIXES:
        return "viewer"
    return FILE_EDITORS.get(suffix)


def create_editor(key, path, parent):
    """Construct an editor without showing a second top-level window."""
    if key == "map_editor":
        from map_editor.editor import create_window

        return create_window([str(path)] if path else [], parent, embedded=True)
    if key in {"model_editor", "snapshot_studio"}:
        if key == "model_editor":
            from model_editor import ModelEditorWindow

            return ModelEditorWindow()
        from snapshot_studio import SnapshotStudioWindow

        return SnapshotStudioWindow()
    if key == "entity_designer":
        from entity_designer import CollisionEditorWindow

        return CollisionEditorWindow()
    if key == "wireframe_editor":
        from wireframe_editor.window import WireframeEditorWindow

        return WireframeEditorWindow()
    if key == "sector_editor":
        from sector_editor import SectorEditorWindow

        return SectorEditorWindow(path if path and path.is_dir() else None)
    if key == "viewer":
        from studio.ui.file_viewer import FileViewer

        return FileViewer(path, parent)
    return None


def load_editor_file(page, key, path, *, script=False):
    if key in {"map_editor", "viewer"} or path.is_dir():
        return True
    if key in {"model_editor", "snapshot_studio"}:
        if path.name.casefold() == "set.bas":
            page.open_setbas(path)
            return page._setbas is not None
        if path.suffix.casefold() == ".onua":
            return page.open_onua_for_workspace(path)
        page.open_base(path)
        if page._family is None:
            return False
        if page._family.root_object is None:
            raise ValueError("\n".join(page._family.warnings) or f"Cannot load {path.name}.")
        return True
    if key == "entity_designer":
        if script:
            return page.open_vehicle_script(path)
        if path.suffix.casefold() in {".skl", ".sklt"}:
            page.open_sklt(path)
            return page._active_base_path == path
        return page.open_base(path)
    if key == "wireframe_editor":
        page.open_file(path)
        return page._current_file_path is not None
    if key == "sector_editor":
        return page.open_workspace_sector(path)
    return False


def fill_open_editor_menu(menu, host):
    for option in TOOL_OPTIONS:
        menu.addAction(option.title).triggered.connect(
            lambda _checked=False, target=option.key: host.open_editor(target))
    menu.addSeparator()
    menu.addAction("Open File…", host.choose_file)


class WorkspaceTabCorner(QWidget):
    def paintEvent(self, event):
        super().paintEvent(event)
        tab_bar = self.parentWidget().tabBar()
        option = QStyleOptionTabBarBase()
        option.initFrom(tab_bar)
        option.shape = tab_bar.shape()
        option.documentMode = tab_bar.documentMode()
        rect = self.rect()
        rect.setBottom(tab_bar.geometry().bottom() - self.y())
        option.rect = rect
        with QPainter(self) as painter:
            tab_bar.style().drawPrimitive(QStyle.PrimitiveElement.PE_FrameTabBarBase, option, painter, tab_bar)


class WorkspaceWindow(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle(APP_TITLE)
        self.resize(1450, 900)
        self.setAcceptDrops(True)
        self.tabs = QTabWidget(self)
        self.tabs.setObjectName("workspaceTabs")
        self.tabs.setDocumentMode(True)
        self.tabs.setMovable(True)
        self.tabs.setTabsClosable(True)
        self.tabs.setUsesScrollButtons(True)
        self.tabs.setElideMode(Qt.TextElideMode.ElideMiddle)
        self.setCentralWidget(self.tabs)

        corner = WorkspaceTabCorner(self.tabs)
        corner_layout = QVBoxLayout(corner)
        corner_layout.setContentsMargins(0, 0, 1, 9)
        plus = QToolButton(corner)
        plus.setText("+")
        plus.setStyleSheet("font-size: 18px;")
        plus.setFixedHeight(24)
        plus.setAccessibleName("Open Editor")
        plus.setToolTip("Open Editor")
        plus.setPopupMode(QToolButton.ToolButtonPopupMode.InstantPopup)
        menu = QMenu(plus)
        fill_open_editor_menu(menu, self)
        plus.setMenu(menu)
        corner_layout.addWidget(plus, alignment=Qt.AlignmentFlag.AlignTop)
        self.tabs.setCornerWidget(corner, Qt.Corner.TopRightCorner)

        self._active_page = None
        self._closing_page = None
        self.tabs.currentChanged.connect(self._activate_tab)
        self.tabs.tabCloseRequested.connect(self.close_tab)
        self._shortcuts = []
        for key, command in (("Ctrl+W", lambda: self.close_tab(self.tabs.currentIndex())),
                             ("Ctrl+Tab", lambda: self._step(1)),
                             ("Ctrl+Shift+Tab", lambda: self._step(-1))):
            shortcut = QShortcut(QKeySequence(key), self)
            shortcut.activated.connect(command)
            self._shortcuts.append(shortcut)
        # Editor-specific dirty checks also cover form edits that have not yet
        # been committed to a document or reflected in its window title.
        self._labels = QTimer(self, interval=300)
        self._labels.timeout.connect(self._refresh_tabs)
        self._labels.start()
        QApplication.instance().installEventFilter(self)

    def _step(self, step):
        if self.tabs.count():
            self.tabs.setCurrentIndex((self.tabs.currentIndex() + step) % self.tabs.count())

    def choose_file(self):
        paths, _ = QFileDialog.getOpenFileNames(self, "Open files in Studio")
        for path in paths:
            self.open_file(Path(path))

    def open_file(self, path):
        path = Path(path).resolve()
        key = file_workspace(path) if path.is_file() else None
        if key is None:
            QMessageBox.warning(self, "Cannot open file", f"Studio cannot open {path.name}. Check that it exists and uses a supported format.")
            return None
        return self.open_editor(key, path)

    def open_editor(self, key, path=None, *, script=False):
        path = Path(path).resolve() if path else None
        if path is not None:
            for index in range(self.tabs.count()):
                page = self.tabs.widget(index)
                if page.workspace_key == key and self._document_path(page) == path:
                    self.tabs.setCurrentIndex(index)
                    return page

        page = None
        try:
            page = create_editor(key, path, self)
            if page is None:
                return None
            page.setParent(self.tabs, Qt.WindowType.Widget)
            page.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose, False)
            page.workspace_host = self
            page.workspace_key = key
            page.workspace_initial_path = path
            if key != "viewer":
                page.menuBar().setNativeMenuBar(False)
                install_workspace_shell(page, key)
            if path is not None and not load_editor_file(page, key, path, script=script):
                page.deleteLater()
                return None
        except Exception as exc:
            if page is not None:
                page.deleteLater()
            QMessageBox.warning(self, "Cannot open workspace", str(exc))
            return None

        page.workspace_loaded_path = self._editor_path(page)
        index = self.tabs.addTab(page, "")
        self.tabs.setCurrentIndex(index)
        page.windowTitleChanged.connect(self._refresh_tabs)
        self._refresh_tabs()
        return page

    @staticmethod
    def _editor_path(page):
        key = page.workspace_key
        if key == "map_editor":
            value = getattr(page, "path", None)
        elif key in {"model_editor", "snapshot_studio"}:
            value = getattr(getattr(page, "_family", None), "base_path", None)
            if not value:
                value = getattr(getattr(page, "_setbas", None), "path", None)
        elif key == "entity_designer":
            value = getattr(page, "_active_script_path", None) or getattr(page, "_active_base_path", None)
        elif key == "wireframe_editor":
            value = getattr(page, "_current_file_path", None)
        elif key == "sector_editor":
            value = getattr(page, "_workspace_sector_path", None)
        else:
            value = None
        return Path(value).resolve() if value else None

    def _document_path(self, page):
        current = self._editor_path(page)
        if current == page.workspace_loaded_path and page.workspace_initial_path is not None:
            return page.workspace_initial_path
        return current

    def _refresh_tabs(self, *_):
        for index in range(self.tabs.count()):
            page = self.tabs.widget(index)
            path = self._document_path(page)
            tool_title = TOOL_TITLES.get(page.workspace_key, "Preview")
            opened_document = path is not None and (
                page.workspace_initial_path is not None or path != page.workspace_loaded_path)
            name = path.name if opened_document else tool_title
            dirty = getattr(page, "workspace_dirty", None)
            label = f"{name}*" if dirty and dirty() else name
            if self.tabs.tabText(index) != label:
                self.tabs.setTabText(index, label)
            description = f"{tool_title}\n{path}" if path else tool_title
            self.tabs.setTabToolTip(index, description)
            if index == self.tabs.currentIndex():
                self.setWindowTitle(f"{APP_TITLE} - {label}")
        if not self.tabs.count():
            self.setWindowTitle(APP_TITLE)

    def _activate_tab(self, index):
        previous = self._active_page
        page = self.tabs.widget(index)
        self._active_page = page
        if previous is not None and previous is not page:
            self._set_playback_active(previous, False)
        if page is not None:
            self._set_playback_active(page, True)
        self._refresh_tabs()

    @staticmethod
    def _set_playback_active(page, active):
        from PySide6.QtMultimedia import QMediaPlayer

        if active:
            players, buttons = getattr(page, "workspace_paused", ([], []))
            for player in players:
                if player.playbackState() == QMediaPlayer.PlaybackState.PausedState:
                    player.play()
            for button in buttons:
                button.setChecked(True)
            page.workspace_paused = ([], [])
            return
        players = [player for player in page.findChildren(QMediaPlayer)
                   if player.isPlaying()]
        buttons = [button for button in (
            getattr(page, "play_button", None),
            getattr(getattr(page, "fx_panel", None), "play_button", None),
            getattr(getattr(page, "building_editor", None), "play_button", None),
        ) if button is not None and button.isChecked()]
        for player in players:
            player.pause()
        for button in buttons:
            button.setChecked(False)
        for sound in (getattr(page, "_entity_sound", None),
                      getattr(getattr(page, "building_editor", None), "_sound_previewer", None)):
            if sound is not None:
                sound.stop()
        page.workspace_paused = players, buttons

    def close_tab(self, index):
        page = self.tabs.widget(index)
        if page is None or self._closing_page is not None:
            return False
        self.tabs.setCurrentIndex(index)
        self._closing_page = page
        try:
            if not page.close():
                return False
        finally:
            self._closing_page = None
        self._active_page = None
        self.tabs.removeTab(self.tabs.indexOf(page))
        page.deleteLater()
        return True

    def closeEvent(self, event):
        while self.tabs.count():
            if not self.close_tab(self.tabs.currentIndex()):
                event.ignore()
                return
        super().closeEvent(event)

    def eventFilter(self, watched, event):
        kind = event.type()
        if kind == QEvent.Type.Close and getattr(watched, "workspace_host", None) is self:
            if watched is not self._closing_page and self.tabs.indexOf(watched) >= 0:
                event.ignore()
                QTimer.singleShot(0, watched, lambda: self.close_tab(self.tabs.indexOf(watched)))
                return True
        if kind in (QEvent.Type.DragEnter, QEvent.Type.DragMove, QEvent.Type.Drop):
            if isinstance(watched, QWidget) and watched.window() is self:
                paths = [Path(url.toLocalFile()) for url in event.mimeData().urls() if url.isLocalFile()]
                if paths:
                    event.setDropAction(Qt.DropAction.CopyAction)
                    event.accept()
                    if kind == QEvent.Type.Drop:
                        QTimer.singleShot(0, self, lambda: self._open_dropped(paths))
                    return True
        return super().eventFilter(watched, event)

    def _open_dropped(self, paths):
        for path in paths:
            self.open_file(path)
