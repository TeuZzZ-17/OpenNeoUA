from PySide6.QtCore import QMimeData, QPoint, QPointF, Qt, QUrl
from PySide6.QtGui import QDragEnterEvent, QDropEvent
from PySide6.QtWidgets import QApplication, QMainWindow


def test_workspace_keeps_tabs_and_focuses_existing_file(monkeypatch, tmp_path):
    from studio.ui import workspace

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(workspace, "create_editor", lambda *_: QMainWindow())
    monkeypatch.setattr(workspace, "load_editor_file", lambda *_, **_options: True)
    host = workspace.WorkspaceWindow()
    host.show()
    first = host.open_editor("map_editor")
    first.local_edit = "unfinished"
    other = host.open_editor("map_editor")
    path = tmp_path / "Tank.BASE"
    path.touch()
    model = host.open_file(path)
    host.tabs.tabBar().moveTab(host.tabs.indexOf(model), 0)
    assert host.open_file(path) is model
    assert first.local_edit == "unfinished"
    assert first is not other
    assert host.tabs.count() == 3
    assert host.tabs.currentWidget() is model
    host.close()


def test_closing_background_tab_uses_editor_guard(monkeypatch):
    from studio.ui import workspace

    app = QApplication.instance() or QApplication([])

    class Editor(QMainWindow):
        can_close = False

        def closeEvent(self, event):
            assert self.isVisible()
            event.setAccepted(self.can_close)

    monkeypatch.setattr(workspace, "create_editor", lambda *_: Editor())
    host = workspace.WorkspaceWindow()
    host.show()
    first = host.open_editor("map_editor")
    second = host.open_editor("wireframe_editor")
    assert not host.close_tab(host.tabs.indexOf(first))
    assert host.tabs.currentWidget() is first
    assert host.tabs.count() == 2
    first.can_close = second.can_close = True
    assert host.close()


def test_drop_routes_existing_extensions(tmp_path):
    from studio.ui.workspace import file_workspace

    cases = {"L0101.LDF": "map_editor", "SET.BAS": "model_editor",
             "g.SKL": "wireframe_editor", "g.SKLT": "wireframe_editor",
             "Set.SDF": "sector_editor", "g.SECTOR": "sector_editor",
             "Tank.3ds": "entity_designer", "g.ILBM": "viewer",
             "g.PAL": "viewer", "g.AnM": "viewer", "g.ogg": "viewer",
             "Vehicles.cfg": "viewer", "g.exe": None}
    for name, tool in cases.items():
        assert file_workspace(tmp_path / name) == tool


def test_drop_files_onto_editor_viewport_opens_files_without_forwarding_event(monkeypatch, tmp_path):
    from studio.ui import workspace

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(workspace, "create_editor", lambda *_: QMainWindow())
    host = workspace.WorkspaceWindow()
    page = host.open_editor("map_editor")
    page.setAcceptDrops(True)
    host.show()
    received = []
    monkeypatch.setattr(host, "open_file", received.append)
    paths = [tmp_path / "Tank.BASE", tmp_path / "Floor.ILBM"]
    mime = QMimeData()
    mime.setUrls([QUrl.fromLocalFile(str(path)) for path in paths])
    mouse = Qt.MouseButton.LeftButton
    mods = Qt.KeyboardModifier.NoModifier
    copy = Qt.DropAction.CopyAction
    enter = QDragEnterEvent(QPoint(10, 10), copy, mime, mouse, mods)
    drop = QDropEvent(QPointF(10, 10), copy, mime, mouse, mods)
    app.sendEvent(page, enter)
    app.sendEvent(page, drop)
    app.processEvents()
    assert enter.isAccepted() and drop.isAccepted()
    assert received == paths
    host.close()


def test_animation_preview_preserves_native_polygon_corner_count():
    from studio.assets.family import AssetFamily, animation_preview_family
    from studio.formats.animation import VanmData, VanmFrame

    uv = [(56, 33), (51, 56), (38, 65), (25, 56), (20, 33), (25, 10), (38, 1), (51, 10)]
    animation = VanmData(bitmap_names=["frame.ilbm"], texcoord_groups=[uv], frames=[VanmFrame(80, 0, 0)])
    family = AssetFamily(animations={"effect.anm": animation})
    preview = animation_preview_family(family, "effect.anm")
    assert preview.root_object.skeleton.polygons == [list(range(8))]
