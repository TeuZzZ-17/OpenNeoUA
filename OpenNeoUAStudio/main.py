"""OpenNeoUA Studio entry point.

Studio opens an editor tab from the tool selector or from a file argument.

Usage:
    python main.py [path/to/asset.base | path/to/SET.BAS]
    python main.py --map-editor [path/to/level.ldf]
    python main.py --sector-editor [path/to/SetN]
"""

from __future__ import annotations

import sys

APP_TITLE = "OpenNeoUA Studio"
MAP_EDITOR_FLAG = "--map-editor"
SECTOR_EDITOR_FLAG = "--sector-editor"
COLLISION_BAKE_WORKER_FLAG = "--collision-bake-worker"
MAIN_SUITE_TOOL = "main_suite"  # backward-compatible internal key
MODEL_EDITOR_TOOL = "model_editor"
SNAPSHOT_STUDIO_TOOL = "snapshot_studio"
MAP_EDITOR_TOOL = "map_editor"
COLLISION_EDITOR_TOOL = "entity_designer"
WIREFRAME_EDITOR_TOOL = "wireframe_editor"
SECTOR_EDITOR_TOOL = "sector_editor"


def _startup_path(args: list[str]) -> str | None:
    """Return the optional document argument for a selected tool."""

    return args[0] if args else None


def create_workspace(tool: str, startup_path: str | None = None):
    """Open another tab in the current Studio window."""
    from PySide6.QtWidgets import QApplication
    from studio.ui.workspace import WorkspaceWindow

    app = QApplication.instance()
    host = getattr(app, "studio_workspace", None)
    if host is None or not host.isVisible():
        host = WorkspaceWindow()
        app.studio_workspace = host
    if tool == MAIN_SUITE_TOOL:
        tool = MODEL_EDITOR_TOOL
    page = host.open_editor(tool, startup_path)
    if page is not None and not host.isVisible():
        host.showMaximized()
    return page


def _show_qt_tool(app, tool: str, startup_path: str | None) -> int:
    if create_workspace(tool, startup_path) is None:
        return 1
    return app.exec()


def main(argv=None) -> int:
    args = list(sys.argv[1:] if argv is None else argv)
    if args and args[0] == COLLISION_BAKE_WORKER_FLAG:
        from entity_designer.shape import worker_main

        if len(args) == 3:
            return worker_main(args[1], args[2])
        if len(args) == 1 and not getattr(sys, "frozen", False):
            # Source-only stdin/stdout entry retained for focused tests.
            return worker_main()
        return 2

    from PySide6.QtWidgets import QApplication
    from studio.rendering.gpu import (
        prefer_graphics_card, request_desktop_opengl, restart_on_graphics_card)
    from studio.ui.shell import StartupToolSelector

    request_desktop_opengl()
    app = QApplication.instance() or QApplication([sys.argv[0], *args])
    from studio.ui.style import apply_studio_style
    apply_studio_style()
    app.setApplicationName(APP_TITLE)
    # Each window composes its own full title. Keep the platform from
    # appending a second "OpenNeoUA Studio" label to document titles.
    app.setApplicationDisplayName("")

    # A built-in graphics chip costs most of the frame rate. Ask Windows for the
    # graphics card the same way the engine does, and say what happened.
    notice = prefer_graphics_card()
    if notice:
        print(notice, file=sys.stderr)
    if restart_on_graphics_card():
        return 0

    if MAP_EDITOR_FLAG in args:
        index = args.index(MAP_EDITOR_FLAG)
        return _show_qt_tool(app, MAP_EDITOR_TOOL, _startup_path(args[index + 1:]))

    if SECTOR_EDITOR_FLAG in args:
        from map_editor import bootstrap
        from map_editor.core.game_installation import load_remembered
        install = bootstrap.installation() or load_remembered()
        if install is None:
            from studio.ui.shell import ResourcesDialog
            if not ResourcesDialog().exec():
                return 0
        else:
            bootstrap.set_installation(install)
        index = args.index(SECTOR_EDITOR_FLAG)
        return _show_qt_tool(app, SECTOR_EDITOR_TOOL, _startup_path(args[index + 1:]))

    selector = StartupToolSelector()
    if selector.exec() != selector.DialogCode.Accepted:
        return 0

    tool = selector.selected_tool()
    if tool is None:
        return 0
    startup_path = _startup_path(args)
    return _show_qt_tool(app, tool, startup_path)


if __name__ == "__main__":
    raise SystemExit(main())
