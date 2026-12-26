from __future__ import annotations

import importlib
import os
import sys
from types import ModuleType, SimpleNamespace

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest
from PySide6.QtCore import Qt
from PySide6.QtWidgets import QApplication, QDialog

import main as studio_entry
from map_editor import editor as map_editor_entry
from map_editor.core.ldf_model import LdfDocument


@pytest.fixture(scope="module")
def app():
    return QApplication.instance() or QApplication([])


def _fake_editor_ui(monkeypatch, window_type, new_map_type, install_type=None):
    monkeypatch.setattr(map_editor_entry.bootstrap, "installation", lambda: None)
    monkeypatch.setattr("studio.ui.shell.install_workspace_shell", lambda *_args: None)
    ui_package = ModuleType("map_editor.ui")
    ui_package.__path__ = []
    dialogs = ModuleType("map_editor.ui.dialogs")
    dialogs.NewMapDialog = new_map_type
    dialogs.GameInstallationDialog = install_type
    main_window = ModuleType("map_editor.ui.main_window")
    main_window.MainWindow = window_type
    ui_package.dialogs = dialogs
    ui_package.main_window = main_window
    monkeypatch.setitem(sys.modules, "map_editor.ui", ui_package)
    monkeypatch.setitem(sys.modules, "map_editor.ui.dialogs", dialogs)
    monkeypatch.setitem(sys.modules, "map_editor.ui.main_window", main_window)


def test_map_editor_loads_optional_ldf_and_reuses_existing_application(
        app, monkeypatch, tmp_path):
    events = []
    install = object()
    doc = object()
    level_path = str(tmp_path / "L0101.LDF")

    class Application:
        @staticmethod
        def instance():
            return app

        def __init__(self, _args):
            pytest.fail("The existing Studio QApplication must be reused")

    class UnexpectedDialog:
        def __init__(self, *_args):
            pytest.fail("An existing LDF must bypass the new-map dialogs")

    class Window:
        def __init__(self, loaded_doc, path):
            events.append("window")
            self.doc, self.path = loaded_doc, path

        def setWindowTitle(self, title):
            self.title = title

        def setAttribute(self, attribute, enabled):
            self.attribute = (attribute, enabled)

        def showMaximized(self):
            events.append("show-maximized")

    monkeypatch.setattr(map_editor_entry, "QApplication", Application)
    monkeypatch.setattr(
        map_editor_entry, "load_remembered",
        lambda: events.append("remembered") or install)
    monkeypatch.setattr(
        map_editor_entry.bootstrap, "set_installation",
        lambda value: events.append(("installation", value)))
    monkeypatch.setattr(
        map_editor_entry.bootstrap, "ensure_studio_on_path",
        lambda: events.append("studio-path"))
    ldf_model = importlib.import_module("map_editor.core.ldf_model")
    monkeypatch.setattr(ldf_model, "load_ldf", lambda path: doc)
    _fake_editor_ui(monkeypatch, Window, UnexpectedDialog, UnexpectedDialog)

    window = map_editor_entry.create_window([level_path])

    assert window.doc is doc
    assert window.path == level_path
    assert window.title == "OpenNeoUA Studio - Map Editor"
    assert window.attribute == (Qt.WidgetAttribute.WA_DeleteOnClose, True)
    assert map_editor_entry._active_window is window
    assert events == [
        "remembered", ("installation", install), "studio-path", "window", "show-maximized"]


def test_map_editor_opens_default_set1_15x15_map_without_new_map_prompt(
        app, monkeypatch):
    events = []
    suggested, install = object(), object()

    class Application:
        @staticmethod
        def instance():
            return app

        def __init__(self, _args):
            pytest.fail("The existing Studio QApplication must be reused")

    class InstallDialog:
        def __init__(self, current, parent):
            events.append(("installation-dialog", current, parent))

        def exec(self):
            events.append("installation-dialog-exec")
            return QDialog.DialogCode.Accepted

        def installation(self):
            return install

    class NewMapDialog:
        def __init__(self, parent):
            pytest.fail("Startup must not show the new-map dialog")

        def exec(self):
            pytest.fail("Startup must not show the new-map dialog")

        def values(self):
            pytest.fail("Startup must not request custom map values")

    class Window:
        def __init__(self, doc, path):
            events.append("window")
            self.doc, self.path = doc, path

        def setWindowTitle(self, title):
            self.title = title

        def setAttribute(self, _attribute, _enabled):
            pass

        def showMaximized(self):
            events.append("show-maximized")

    monkeypatch.setattr(map_editor_entry, "QApplication", Application)
    monkeypatch.setattr(map_editor_entry, "load_remembered", lambda: None)
    monkeypatch.setattr(
        map_editor_entry.GameInstallation, "suggest",
        lambda path: events.append(("suggest", path)) or suggested)
    monkeypatch.setenv("NME_GAME_DATA", "C:/UA/Data")
    monkeypatch.setattr(
        map_editor_entry.bootstrap, "set_installation",
        lambda value: events.append(("installation", value)))
    monkeypatch.setattr(
        map_editor_entry.bootstrap, "ensure_studio_on_path",
        lambda: events.append("studio-path"))
    _fake_editor_ui(monkeypatch, Window, NewMapDialog, InstallDialog)

    window = map_editor_entry.create_window([])

    assert isinstance(window.doc, LdfDocument)
    assert (window.doc.mw, window.doc.mh, window.doc.set_number) == (15, 15, 1)
    assert window.path is None
    assert events == [
        ("suggest", "C:/UA/Data"),
        ("installation-dialog", suggested, None),
        "installation-dialog-exec",
        ("installation", install),
        "studio-path",
        "window",
        "show-maximized",
    ]


@pytest.mark.parametrize("explicit", [False, True])
def test_map_startup_routes_to_studio_tabs(monkeypatch, app, tmp_path, explicit):
    calls = []
    level_path = str(tmp_path / "L0101.LDF")

    class Selector:
        DialogCode = SimpleNamespace(Accepted=1)

        def __init__(self):
            assert not explicit

        def exec(self):
            return 1

        def selected_tool(self):
            return "map_editor"

    monkeypatch.setattr("studio.ui.shell.StartupToolSelector", Selector)
    monkeypatch.setattr("studio.rendering.gpu.restart_on_graphics_card", lambda: False)
    monkeypatch.setattr("studio.rendering.gpu.request_desktop_opengl", lambda: None)
    monkeypatch.setattr(studio_entry, "_show_qt_tool",
                        lambda *args: calls.append(args) or 37)
    args = ["--map-editor", level_path] if explicit else [level_path]
    assert studio_entry.main(args) == 37
    assert calls == [(app, "map_editor", level_path)]


def test_standalone_launcher_routes_to_studio(monkeypatch, tmp_path):
    level_path = str(tmp_path / "L0101.LDF")
    calls = []
    monkeypatch.setattr(studio_entry, "main", lambda args: calls.append(args) or 23)
    assert map_editor_entry.main([level_path]) == 23
    assert calls == [["--map-editor", level_path]]


def test_assembly_menu_opens_map_editor_tab():
    from studio.workbench.window import AssemblyWindow

    calls = []
    host = SimpleNamespace(open_editor=calls.append)
    AssemblyWindow._open_map_editor(SimpleNamespace(workspace_host=host))
    assert calls == ["map_editor"]
