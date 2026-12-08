"""Tests for the Sector Editor Buildings tab and vanilla/OpenNeoUA building script store."""

from __future__ import annotations

from pathlib import Path

from sector_editor.building_store import (
    BuildingGun,
    BuildingRecord,
    delete_building,
    format_building_block,
    load_buildings,
    load_vehicle_choices,
    save_building,
)
from sector_editor.buildings_editor import BuildingBrowserWidget, BuildingEditorWidget


def test_vanilla_scr_roundtrip_without_creating_cfg(tmp_path: Path):
    scripts = tmp_path / "Scripts"
    scripts.mkdir()
    (scripts / "startup.scr").write_text("include build.scr\n", encoding="utf-8")
    (scripts / "build.scr").write_text(
        "; Vanilla buildings\n"
        "new_building 1\n"
        "    model = kraftwerk\n"
        "    name = Power_Station\n"
        "    sec_type = 20\n"
        "    enable = 1\n"
        "    energy = 50000\n"
        "    power = 100\n"
        "    sbact_act = 0\n"
        "    sbact_vehicle = 95\n"
        "    sbact_pos_x = 10\n"
        "    sbact_pos_y = -80\n"
        "    sbact_pos_z = -20\n"
        "    sbact_dir_x = 0\n"
        "    sbact_dir_y = 0\n"
        "    sbact_dir_z = 1\n"
        "end\n",
        encoding="utf-8",
    )

    records, default_source = load_buildings(scripts)
    assert default_source == "build.scr"
    assert 1 in records
    rec = records[1]
    assert rec.model == "kraftwerk"
    assert rec.sec_type == 20
    assert len(rec.guns) == 1
    assert rec.guns[0].vehicle == 95
    assert rec.guns[0].pos == (10.0, -80.0, -20.0)

    # Modify and save back to build.scr — never creates Buildings.cfg
    rec.power = 150
    rec.guns.append(BuildingGun(vehicle=96, pos=(-10.0, -90.0, 15.0), direction=(1.0, 0.0, 0.0)))
    saved = save_building(scripts, rec, original_id=1)
    assert saved == scripts / "build.scr"
    assert not (scripts / "Buildings.cfg").exists()

    reloaded, _ = load_buildings(scripts)
    assert reloaded[1].power == 150
    assert len(reloaded[1].guns) == 2
    assert reloaded[1].guns[1].vehicle == 96
    # Vanilla-safe output omits OpenNeoUA-only keys when unset
    block_text = format_building_block(reloaded[1])
    assert "production_cost" not in block_text
    assert "building_time" not in block_text


def test_openneoua_cfg_add_and_delete(tmp_path: Path):
    scripts = tmp_path / "Scripts"
    scripts.mkdir()
    (scripts / "Startup.cfg").write_text("include Buildings.cfg\ninclude Vehicles.cfg\n", encoding="utf-8")
    (scripts / "Buildings.cfg").write_text("new_building 1\n    model = building\n    sec_type = 5\nend\n", encoding="utf-8")
    (scripts / "Vehicles.cfg").write_text("new_vehicle 95\n    model = gun\n    name = Flak_A\nend\n", encoding="utf-8")

    vehicles = load_vehicle_choices(scripts)
    assert vehicles == [(95, "Flak A", True)]

    records, default_source = load_buildings(scripts)
    assert default_source == "Buildings.cfg"
    new_rec = BuildingRecord(
        id=2,
        source=default_source,
        name="Radar_Post",
        model="radar",
        sec_type=12,
        sector_file="Data/Models/Sector/Custom/Custom.sector",
        enabled_factions=[1, 6],
        energy=40000,
        radar=3,
        production_cost=1200,
        building_time=4.5,
        guns=[BuildingGun(vehicle=95, pos=(0.0, -75.0, 0.0), direction=(0.0, 0.0, 1.0))],
    )
    save_building(scripts, new_rec, original_id=None)
    reloaded, _ = load_buildings(scripts)
    assert 2 in reloaded
    assert reloaded[2].sector_file == "Data/Models/Sector/Custom/Custom.sector"
    assert reloaded[2].sec_type == 12
    assert reloaded[2].radar == 3
    assert reloaded[2].production_cost == 1200

    delete_building(scripts, reloaded[2])
    after_del, _ = load_buildings(scripts)
    assert 2 not in after_del
    assert 1 in after_del


def test_building_editor_widget_flak_and_fields():
    from PySide6.QtWidgets import QApplication
    _app = QApplication.instance() or QApplication([])
    editor = BuildingEditorWidget()
    editor.set_sector_choices([(0, "Empty"), (20, "Power")])
    editor.set_vehicle_choices([(95, "Flak A", True)])

    rec = BuildingRecord(id=10, source="build.scr", name="Defense_Hub", model="defcenter", sec_type=20, energy=60000)
    editor.load_record(rec)
    editor._add_flak()
    editor.set_selected_flak_position(25.0, -90.0, -15.0)
    collected = editor.collect_record()
    assert collected is not None
    assert collected.id == 10
    assert collected.sec_type == 20
    assert len(collected.guns) == 1
    assert collected.guns[0].pos == (25.0, -90.0, -15.0)

    browser = BuildingBrowserWidget()
    browser.set_buildings({10: collected})
    assert browser.current_building_id() == 10
    editor.close()
    browser.close()


def _qt_app():
    import os
    os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
    from PySide6.QtWidgets import QApplication
    return QApplication.instance() or QApplication([])


def test_set_building_definition_drops_cached_mounted_turrets():
    from map_editor.core.building_defs import BuildingDef, GunMount
    from map_editor.render.sector_mesh import SectorMesh, SectorMeshLibrary

    library = SectorMeshLibrary.__new__(SectorMeshLibrary)
    library.buildings = {28: BuildingDef(id=28, guns=[GunMount(vehicle=65, pos=(0.0, -440.0, 0.0))])}
    library._gun_meshes = {28: SectorMesh(-1), 7: SectorMesh(-1)}
    library._building_decorations = {28: SectorMesh(-1)}
    moved = BuildingDef(id=28, guns=[GunMount(vehicle=65, pos=(250.0, -440.0, 150.0), direction=(1.0, 0.0, 0.0))])
    library.set_building_definition(moved)
    assert library.buildings[28] is moved
    assert 28 not in library._gun_meshes and 28 not in library._building_decorations
    assert 7 in library._gun_meshes  # other buildings keep their cache


def test_building_cards_use_the_shared_preview_pipeline():
    from types import SimpleNamespace

    from map_editor.render.sector_mesh import SectorMesh
    from sector_editor.previews import CardPreviews

    _qt_app()
    calls = []

    class Viewport:
        def render_icon(self, lib, typ, scale, *, building_id=None, max_dimension=512, **_kw):
            calls.append((typ, building_id, max_dimension))
            return SimpleNamespace(image=None)

    previews = CardPreviews(Viewport())
    previews.reset(SimpleNamespace(building_preview=lambda _bid: SectorMesh(-1)))
    ready = []
    previews.ready.connect(lambda key, icon: ready.append(key))
    key = (previews.generation, "building", 28, ("sig",), 96)
    previews.request([(key, "building", 28, 0, 96)])
    previews._next()
    assert calls == [(0, 28, 96)]
    assert ready == [key]


def test_flak_editor_panel_uses_the_clean_move_gizmo_and_no_dotted_buttons():
    from PySide6.QtWidgets import QPushButton

    from studio.rendering.gizmo import AxisMoveGizmo

    _qt_app()
    editor = BuildingEditorWidget()
    editor.set_vehicle_choices([(65, "Dual Flak", True)])
    editor.load_record(BuildingRecord(id=28, name="Flak_Station", model="defcenter", sec_type=205))
    editor._add_flak()
    assert isinstance(editor.flak_gizmo, AxisMoveGizmo)
    assert len(editor.flak_gizmo.directions) == 6
    editor.gizmo_step.setValue(25.0)
    editor._nudge_selected_flak((1, 0, 0))
    editor._nudge_selected_flak((0, -1, 0))
    assert editor.collect_record().guns[0].pos == (25.0, -105.0, 0.0)  # default height -80
    texts = [button.text() for button in editor.findChildren(QPushButton)]
    assert texts and not any(text.endswith(("…", "...")) for text in texts)
    editor.close()


def test_mirrored_gizmo_matches_the_left_handed_sector_camera():
    from map_editor.render.camera import IsoCamera
    from studio.rendering.gizmo import AxisMoveGizmo

    _qt_app()
    camera = IsoCamera(yaw=-45.0, pitch=35.26, center=(0, 0, 0), width=400, height=400)
    gizmo = AxisMoveGizmo()
    gizmo.resize(300, 300)
    gizmo.set_mirrored(True)
    gizmo.set_camera_orientation(camera.yaw, camera.pitch)
    origin = camera.world_to_screen((0, 0, 0))[0]
    for axis in ((1, 0, 0), (0, 0, 1), (0, -1, 0)):
        screen = camera.world_to_screen(axis)[0]
        handle = gizmo.handle_for_direction(axis)
        camera_dx, camera_dy = screen[0] - origin[0], screen[1] - origin[1]
        gizmo_dx, gizmo_dy = handle.position.x() - 150, handle.position.y() - 150
        # Same screen quadrant as the 3D view, and the positive axes face the viewer.
        assert camera_dx * gizmo_dx >= 0 and camera_dy * gizmo_dy > 0
        assert handle.depth > 0
    gizmo.close()


def test_turret_limits_use_engine_units_and_skip_fixed_turrets():
    from types import SimpleNamespace

    from sector_editor.building_store import VehicleInfo
    from sector_editor.window_buildings import _SectorBuildingsMixin

    host = SimpleNamespace(library=None, _building_vehicle_catalog={
        65: VehicleInfo(id=65, gun_side_angle=3200, gun_up_angle=1300, gun_down_angle=720),
        71: VehicleInfo(id=71),
    })
    rec = BuildingRecord(id=19, guns=[BuildingGun(vehicle=71), BuildingGun(vehicle=65, pos=(0.0, -440.0, 0.0))])
    limits = _SectorBuildingsMixin._flak_limits_for_selected
    assert limits(host, rec, 0) is None  # no gun_*_angle: fixed turret like the engine
    assert limits(host, rec, 1)[2:5] == (3200, 1300, 720)


def test_building_mode_viewport_ignores_sector_cell_gestures():
    import os
    os.environ.setdefault("NME_RENDERER", "software")
    from PySide6.QtCore import QEvent, QPointF, Qt
    from PySide6.QtGui import QMouseEvent

    from sector_editor.viewport import SectorViewport

    app = _qt_app()
    view = SectorViewport()
    view.resize(400, 300)
    picked = []
    view.cellsPicked.connect(lambda *args: picked.append(args))
    view.cellActivated.connect(lambda *args: picked.append(args))
    view.set_building_mode(True)
    point = QPointF(200, 150)
    for kind, buttons in ((QEvent.Type.MouseButtonPress, Qt.MouseButton.LeftButton),
                          (QEvent.Type.MouseButtonRelease, Qt.MouseButton.NoButton),
                          (QEvent.Type.MouseButtonDblClick, Qt.MouseButton.LeftButton)):
        app.sendEvent(view, QMouseEvent(kind, point, point, Qt.MouseButton.LeftButton, buttons,
                                         Qt.KeyboardModifier.NoModifier))
    assert picked == []
    view.close()


def test_flaks_section_is_the_first_group_of_the_building_panel():
    from PySide6.QtWidgets import QGroupBox

    _qt_app()
    editor = BuildingEditorWidget()
    groups = [editor.layout().itemAt(i).widget() for i in range(editor.layout().count())]
    titles = [g.title() for g in groups if isinstance(g, QGroupBox)]
    assert titles[0] == "Flaks"
    editor.close()


def test_selected_flak_gets_model_editor_axis_arrows_that_move_one_axis():
    import os
    os.environ.setdefault("NME_RENDERER", "software")
    from PySide6.QtCore import QEvent, QPointF, Qt
    from PySide6.QtGui import QMouseEvent

    from sector_editor.viewport import SectorViewport

    app = _qt_app()
    view = SectorViewport()
    view.resize(500, 400)
    view.camera.width, view.camera.height = 500, 400
    view.set_flak_mounts([BuildingGun(vehicle=65, pos=(0.0, -100.0, 0.0))], 0)
    assert view._flak_axis_handles() == {}  # cell editing views never show them
    view.set_building_mode(True)
    handles = view._flak_axis_handles()
    assert sorted(handles) == ["X", "Y", "Z"]
    picked = []
    view.flakPositionPicked.connect(lambda *pos: picked.append(pos))
    center, tip = handles["Z"]
    grab = center + (tip - center) * 0.7
    drop = grab + (tip - center)
    for kind, point, buttons in ((QEvent.Type.MouseButtonPress, grab, Qt.MouseButton.LeftButton),
                                 (QEvent.Type.MouseMove, drop, Qt.MouseButton.LeftButton),
                                 (QEvent.Type.MouseButtonRelease, drop, Qt.MouseButton.NoButton)):
        app.sendEvent(view, QMouseEvent(kind, QPointF(point), QPointF(point), Qt.MouseButton.LeftButton, buttons,
                                        Qt.KeyboardModifier.NoModifier))
    assert picked and picked[-1][0] == 0.0 and picked[-1][1] == -100.0 and picked[-1][2] > 0.0
    view.close()


def _overwrite_host(records):
    from types import SimpleNamespace

    from PySide6.QtGui import QAction

    from sector_editor.window_buildings import _SectorBuildingsMixin

    class Host(_SectorBuildingsMixin):
        pass

    host = Host()
    host._init_buildings_state()
    host._building_records = records
    host.building_editor = BuildingEditorWidget()
    host.building_editor.set_sector_choices([(i, "") for i in range(256)])
    host.building_browser = SimpleNamespace(current_building_id=lambda: host._building_original_id)
    host.actions = {"overwrite_building": QAction("Overwrite Building")}
    host._is_buildings_tab_active = lambda: False
    host._preview_current_building = lambda: None
    host.building_editor.recordChanged.connect(host._on_building_edited)
    return host


def test_overwrite_building_is_grey_until_the_building_has_changes():
    _qt_app()
    saved = BuildingRecord(id=1, source="build.scr", name="Power_Station_II", model="building", sec_type=20, energy=60000)
    host = _overwrite_host({1: saved})
    action = host.actions["overwrite_building"]
    host._building_original_id = 1
    host.building_editor.load_record(saved)
    host._update_overwrite_building_action()
    assert not action.isEnabled()  # display name with spaces still matches the saved underscores
    assert not host.building_editor.revert_btn.isEnabled()

    host.building_editor.energy_spin.setValue(70000)
    assert action.isEnabled() and host.building_editor.revert_btn.isEnabled()

    host._revert_building()
    assert not action.isEnabled()

    host.building_editor.name_edit.setText("Power Station III")
    assert host.building_editor.collect_record().name == "Power_Station_III"
    assert action.isEnabled()


def test_overwrite_building_is_on_for_new_unsaved_buildings():
    _qt_app()
    host = _overwrite_host({})
    host._show_building_records = lambda select_id=None: None
    host.current_sector = 0
    host._new_building()
    assert host.actions["overwrite_building"].isEnabled()
    assert not host.building_editor.revert_btn.isEnabled()  # nothing saved to go back to


def test_file_menu_has_overwrite_building_after_a_separator():
    import pytest

    from map_editor import bootstrap
    try:
        bootstrap.game_data_dir()
    except RuntimeError:
        pytest.skip("Game assets not configured")
    from sector_editor import SectorEditorWindow

    _qt_app()
    window = SectorEditorWindow()
    try:
        items = window.menuBar().actions()[0].menu().actions()
        index = items.index(window.actions["overwrite_building"])
        assert items[index - 1].isSeparator() and items[index + 1].isSeparator()
        assert items[index - 2] is window.actions["overwrite_sector"]
        assert not window.actions["overwrite_building"].isEnabled()
        assert not hasattr(window.building_editor, "save_btn")
        window._reload_buildings_catalog()
        dirty = []
        for bid, rec in window._building_records.items():
            window._on_building_selected(bid)
            if window.actions["overwrite_building"].isEnabled():
                dirty.append(bid)
        assert dirty == []  # loading a building never counts as a change
    finally:
        window.close()
