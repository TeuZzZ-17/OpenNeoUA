"""Tests for the shared Sector Editor <-> Entity Designer Buildings bridge."""

from __future__ import annotations

import os
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("NME_RENDERER", "software")

from PySide6.QtWidgets import QApplication

from entity_designer.editor import CollisionEditorWindow
from entity_designer.script_model import BUILDING, VEHICLE
from map_editor import bootstrap
from map_editor.core.game_installation import GameInstallation
from sector_editor.building_bridge import BUILDING_TAB_COLOR


def _app():
    return QApplication.instance() or QApplication([])


def _install_game_root():
    repo_root = Path(__file__).resolve().parents[2]
    data_dir = repo_root / "Data"
    assert (repo_root / "Scripts" / "Buildings.cfg").is_file() or (data_dir / "Scripts" / "Buildings.cfg").is_file()
    old = bootstrap.installation()
    bootstrap.set_installation(GameInstallation.suggest(repo_root))
    return old


def test_entity_designer_bridges_building_to_sector_editor_tab():
    _app()
    old_install = _install_game_root()
    win = CollisionEditorWindow()
    try:
        win.show()
        QApplication.processEvents()

        # Find Building 49 (Sulg_Spore_Mortar_Platform) or any Building in Entity List.
        objects = win.game_object_browser.objects
        building_obj = next(
            (o for o in objects if o.kind == BUILDING and o.object_id == 49),
            next((o for o in objects if o.kind == BUILDING), None),
        )
        assert building_obj is not None

        assert win._open_game_object(building_obj) is True
        QApplication.processEvents()

        # Only the single yellow "Buildings" tab is visible on the right.
        visible_indices = [
            i for i in range(win.properties_tabs.count())
            if win.properties_tabs.isTabVisible(i)
        ]
        assert visible_indices == [win.buildings_tab_index]
        assert win.properties_tabs.currentIndex() == win.buildings_tab_index

        strip = win.properties_tab_strip
        assert len(strip._buttons) == 1
        assert strip._buttons[0].text() == "Buildings"
        assert strip._buttons[0]._tab_color == BUILDING_TAB_COLOR

        # Central viewport swapped to SectorEditor's building viewport; gizmo box hidden.
        assert win.building_bridge.view.isVisible()
        assert win.building_bridge.view.doc is not None
        preview_lib = getattr(win.building_bridge.view.lib, "library", win.building_bridge.view.lib)
        assert getattr(preview_lib, "mesh_override", None) is not None
        assert len(preview_lib.mesh_override.faces) > 0
        assert not win.viewport.isVisible()
        assert not win.transform_box.isVisible()

        # BuildingEditorWidget loaded the exact building record.
        rec = win.building_bridge.collect_record()
        assert rec is not None
        assert rec.id == building_obj.object_id

        # Editing in BuildingEditorWidget marks dirty and integrates with Undo/Redo.
        original_energy = rec.energy
        win.building_editor.energy_spin.setValue(original_energy + 1234)
        QApplication.processEvents()
        assert win.building_bridge.has_changes()
        assert win.save_loaded_script_action.isEnabled()

        win.building_bridge.flush_undo()
        assert win.toolbar_undo_button.isEnabled()
        win.undo()
        assert win.building_bridge.collect_record().energy == original_energy
        assert not win.building_bridge.has_changes()

        win.redo()
        assert win.building_bridge.collect_record().energy == original_energy + 1234
        assert win.building_bridge.has_changes()

        # Revert restores cleanly.
        assert win.building_bridge.revert() is True
        assert win.building_bridge.collect_record().energy == original_energy
        assert not win.building_bridge.has_changes()

        # Switching active Set replaces the viewport's underlying SectorMeshLibrary (textures/palette).
        old_lib = win.building_bridge._library
        assert win._load_game_set(3) is True
        QApplication.processEvents()
        assert win.building_bridge._library is not old_lib
        new_preview = getattr(win.building_bridge.view.lib, "library", win.building_bridge.view.lib)
        assert new_preview.library is win.building_bridge._library
        assert "set3" in str(new_preview.library.assets.setbas_path).casefold()

        # Switching to a Vehicle restores all Entity Designer tabs and hides Buildings.
        vehicle_obj = next((o for o in objects if o.kind == VEHICLE), None)
        assert vehicle_obj is not None
        assert win._open_game_object(vehicle_obj) is True
        QApplication.processEvents()

        assert not win.properties_tabs.isTabVisible(win.buildings_tab_index)
        assert win.properties_tabs.isTabVisible(win.collision_tab_index)
        assert len(win.properties_tab_strip._buttons) > 1
        assert not win.building_bridge.view.isVisible()
        assert win.viewport.isVisible()
    finally:
        win.close()
        bootstrap.set_installation(old_install)
