"""Right-click menu of turret mounts, shared by the Sector Editor Buildings tab and the Entity Designer Gun Points.

Both editors list the same commands in the same order; an editor leaves out an entry it
has no command for by passing ``None``. A command is ``(callback, enabled)``; a toggle is
a checkable ``QAction`` the editor keeps; view presets are ``(names, current, pick)``.
"""

from __future__ import annotations

from PySide6.QtWidgets import QMenu


def fill_turret_menu(menu: QMenu, *, noun: str, add, add_text: str, duplicate=None,
                     reset_position=None, replace=None, remove=None, remove_all=None,
                     show_limits=None, show_mounts=None, view_presets=None) -> None:
    """Add the turret commands to ``menu``; ``noun`` is the plural shown (Flaks, Gun Points)."""

    def command(text, entry):
        if entry is None:
            return
        callback, enabled = entry
        action = menu.addAction(text)
        action.setEnabled(bool(enabled))
        action.triggered.connect(lambda _checked=False: callback())

    command(add_text, add)
    menu.addSeparator()
    command("Duplicate Selected", duplicate)
    command("Reset Position (0, 0, 0)", reset_position)
    command("Replace", replace)
    menu.addSeparator()
    command("Remove Selected", remove)
    command(f"Remove All {noun}", remove_all)
    menu.addSeparator()
    for toggle in (show_limits, show_mounts):
        if toggle is not None:
            menu.addAction(toggle)
    if view_presets is not None:
        names, current, pick = view_presets
        presets = menu.addMenu("View Preset")
        for name in names:
            action = presets.addAction(name)
            action.setCheckable(True)
            action.setChecked(name == current)
            action.triggered.connect(lambda _checked=False, value=name: pick(value))
