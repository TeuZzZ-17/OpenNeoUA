import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtCore import QPoint
from PySide6.QtGui import QAction
from PySide6.QtWidgets import QApplication, QMenu, QPushButton

from studio.workbench.window import AssemblyWindow


def test_emitter_menus_use_clone_with_add_and_replace(monkeypatch):
    app = QApplication.instance() or QApplication([])
    window = AssemblyWindow()
    try:
        monkeypatch.setattr(window, "_selected_emitter", lambda: (0, object()))
        monkeypatch.setattr(window, "_active_fx_selection", lambda: None)
        viewport_menu = window._create_viewport_context_menu()
        viewport_labels = {action.text() for action in viewport_menu.actions()}
        removed = {"Copy Emitter", "Cut Emitter", "Move Emitter", "Paste Emitter"}
        expected = {"Add Emitter", "Replace Emitter", "Clone Emitter"}
        assert expected <= viewport_labels
        assert not removed & viewport_labels

        emitter_labels = []
        class RecordingMenu(QMenu):
            def exec(self, *_):
                emitter_labels.extend(action.text() for action in self.actions())

        monkeypatch.setattr("studio.workbench.window_emitters.QMenu", RecordingMenu)
        window._show_emitter_context_menu(QPoint())
        assert expected <= set(emitter_labels)
        assert not removed & set(emitter_labels)

        assert not removed & {
            action.text() for action in window.findChildren(QAction)}
        assert "Clone Emitter" not in {
            button.text() for button in window.findChildren(QPushButton)}
    finally:
        window.close()
