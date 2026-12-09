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
        sector_file="Data/Models/Sectors/Custom/Custom.sector",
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
    assert reloaded[2].sector_file == "Data/Models/Sectors/Custom/Custom.sector"
    assert reloaded[2].sec_type == 0  # a .sector file replaces the SET sector number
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
    assert len(editor.flak_gizmo.directions) == 10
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



def test_placing_a_turret_follows_the_pointer_and_add_selected_starts_it():
    import os
    os.environ.setdefault("NME_RENDERER", "software")
    from unittest.mock import patch
    from PySide6.QtCore import QEvent, QPointF, Qt
    from PySide6.QtGui import QMouseEvent
    from PySide6.QtWidgets import QDialog

    from sector_editor.viewport import GHOST_STYLE, PreviewLibrary, SectorViewport

    app = _qt_app()
    view = SectorViewport()
    view.resize(500, 400)
    view.camera.width, view.camera.height = 500, 400
    view.set_building_mode(True)
    view.set_flak_mounts([BuildingGun(vehicle=65, pos=(0.0, -100.0, 0.0))], 0)
    view.set_flak_placement_mode(True)
    picked, placed = [], []
    view.flakPositionPicked.connect(lambda *pos: picked.append(pos))
    view.flakPlaced.connect(lambda: placed.append(True))

    def send(kind, x, buttons):
        point = QPointF(x, 200)
        app.sendEvent(view, QMouseEvent(kind, point, point, Qt.MouseButton.LeftButton if buttons else
                                        Qt.MouseButton.NoButton, buttons, Qt.KeyboardModifier.NoModifier))

    send(QEvent.Type.MouseMove, 200, Qt.MouseButton.NoButton)
    send(QEvent.Type.MouseMove, 300, Qt.MouseButton.NoButton)
    assert len(picked) == 2 and picked[0] != picked[1] and not placed  # hover moves, does not place
    send(QEvent.Type.MouseButtonPress, 300, Qt.MouseButton.LeftButton)
    assert placed and picked[-1][1] == -100.0
    view.close()

    preview = PreviewLibrary(None)
    faces = [object(), object()]
    preview.mark_ghost(faces)
    assert preview.preview_face_codes == {id(f): -2 for f in faces} and preview.preview_styles == [GHOST_STYLE]
    preview.mark_ghost([])
    assert preview.preview_face_codes == {} and preview.preview_styles == []

    editor = BuildingEditorWidget()
    editor.load_record(BuildingRecord(id=5, guns=[]))
    toggles = []
    editor.flakPlacementToggled.connect(toggles.append)

    class Picked:
        def __init__(self, *args, **kwargs):
            pass

        def exec(self):
            return QDialog.DialogCode.Accepted

        def selected_vehicle_id(self):
            return 65

    with patch("sector_editor.buildings_editor.AddFlakDialog", Picked):
        editor._open_add_flak_dialog()
    assert [g.vehicle for g in editor._record.guns] == [65]
    assert editor.is_placing_flak() and toggles == [True]
    editor.set_flak_placement(False)
    # Duplicate also hands the copy to the pointer; Replace swaps only the model.
    editor._duplicate_flak()
    assert len(editor._record.guns) == 2 and editor.is_placing_flak()
    editor.set_flak_placement(False)
    editor._record.guns[1].pos = (10.0, -80.0, 20.0)
    editor.select_flaks([1], primary=1)

    class Swap(Picked):
        def selected_vehicle_id(self):
            return 70

    with patch("sector_editor.buildings_editor.AddFlakDialog", Swap):
        editor._replace_flak()
    assert [g.vehicle for g in editor._record.guns] == [65, 70]
    assert editor._record.guns[1].pos == (10.0, -80.0, 20.0) and not editor.is_placing_flak()
    assert editor.replace_flak_btn.text() == "Replace"
    editor.close()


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


def test_building_card_shows_the_external_sector_path_under_the_name(tmp_path):
    from sector_editor.building_dialogs import NewBuildingDialog

    _qt_app()
    sector = tmp_path / "Models" / "Sectors" / "Nest" / "Nest.sector"
    sector.parent.mkdir(parents=True)
    sector.write_text("", encoding="utf-8")
    dialog = NewBuildingDialog(None, {}, [(0, "EMPTY")], data_dir=tmp_path)
    dialog.sector_file_edit.setText(str(sector))       # a full path becomes the Data/... form
    record = dialog.build_record()
    assert record.sector_file == "Data/Models/Sectors/Nest/Nest.sector" and record.sec_type == 0
    assert not dialog.sector_combo.isEnabled()
    # Opened from the Sectors tab the data folder may still be unknown: the Data folder of the path counts.
    from sector_editor.building_dialogs import sector_file_text
    elsewhere = tmp_path / "Game" / "Data" / "Models" / "Sectors" / "Nest" / "Nest.sector"
    assert sector_file_text(str(elsewhere), None) == "Data/Models/Sectors/Nest/Nest.sector"
    assert sector_file_text(" Data\\Models\\Sectors\\Nest\\Nest.sector ") == "Data/Models/Sectors/Nest/Nest.sector"
    browser = BuildingBrowserWidget()
    browser.set_buildings({record.id: record, 2: BuildingRecord(id=2, name="Plain", sec_type=20)})
    texts = [browser.list_widget.item(i).text() for i in range(browser.list_widget.count())]
    assert f"{record.id}: {record.display_name}" + "\n" + "Data/Models/Sectors/Nest/Nest.sector" in texts
    assert "2: Plain" in texts


def test_overwrite_building_is_on_for_new_unsaved_buildings():
    from unittest.mock import patch
    from PySide6.QtWidgets import QDialog
    from sector_editor.building_dialogs import NewBuildingDialog

    _qt_app()
    host = _overwrite_host({})
    host._show_building_records = lambda select_id=None: None
    host.current_sector = 0
    with patch.object(NewBuildingDialog, "exec", return_value=QDialog.DialogCode.Accepted):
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
        new_idx = items.index(window.actions["new_building"])
        ow_idx = items.index(window.actions["overwrite_building"])
        assert new_idx + 1 == ow_idx
        assert items[new_idx - 1].isSeparator() and items[ow_idx + 1].isSeparator()
        assert items[new_idx - 2] is window.actions["overwrite_sector"]
        assert window.actions["image"].text() == "Export Current Sector Image"
        assert window.actions["sheet"].text() == "Export Sector Sheet"
        assert window.actions["images"].text() == "Export All Sector Images (ZIP)"
        assert window.actions["textures"].text() == "Import Custom Textures"
        assert items.index(window.actions["sheet"]) < items.index(window.actions["images"])
        assert items.index(window.actions["images"]) < items.index(window.actions["textures"])
        assert items[-1].text() == "Exit"
        assert items.index(window.actions["textures"]) < len(items) - 2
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


def test_particle_emitter_placements_transform_and_flat_additive(tmp_path):
    from dataclasses import dataclass
    from types import SimpleNamespace
    from map_editor.render.camera import IsoCamera
    from map_editor.render.sector_mesh import EmitterPlacement, SectorMesh
    from sector_editor.playback_mesh import PlaybackMesh
    from studio.rendering.indexed import IndexedSurface

    @dataclass
    class _MockFace:
        billboard_center: tuple[float, float, float]
        vertices: tuple[tuple[float, float, float], ...]
        surface_id: int
        material: int
        uvs: list[tuple[float, float]]
        owner: str
        emitter_block: int
        tint: object = None

    adapter = SimpleNamespace(
        resolve_surface=lambda _face, _mat, _frame: IndexedSurface(
            "SBVAP.ILBM", "solid", None, 0, 0, 1, "gradient", 0, "flat", "depth"
        )
    )
    particle_face = _MockFace(
        billboard_center=(10.0, -5.0, 20.0),
        vertices=((4.0, -5.0, 20.0), (16.0, -5.0, 20.0), (16.0, 7.0, 20.0), (4.0, 7.0, 20.0)),
        surface_id=0,
        material=0,
        uvs=[(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)],
        owner="Root/Gun",
        emitter_block=0,
    )
    emitter = SimpleNamespace(owner="Root/Gun", block_index=0, stages=[(0, 0, 1)])
    loader = SimpleNamespace(
        _particle_emitters=[emitter],
        _faces=[],
        _materials=["SBVAP.ILBM"],
        _anim_states={},
        seek_animation=lambda _ms: setattr(loader, "_faces", [particle_face]),
    )
    placement = EmitterPlacement(
        owners=frozenset({"Root"}),
        adapter_id=id(adapter),
        matrix=((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)),
        offset=(120.0, -40.0, 260.0),
        size_scale=2.0,
    )
    lib = SimpleNamespace(
        adapter=adapter,
        _loader=loader,
        _material_adapters={},
        mesh=lambda _typ, _state=0: SectorMesh(0, faces=[], emitter_placements=[placement]),
    )
    cam = IsoCamera(yaw=-45.0, pitch=35.26, center=(0.0, 0.0, 0.0), width=400, height=400)
    playback = PlaybackMesh(lib, cam)
    out = playback.mesh(0, 0)
    assert len(out.faces) == 1
    quad, ox, oz = out.faces[0]
    assert (ox, oz) == (0, 0)
    # Transformed center is (10+120, -5-40, 20+260) = (130, -45, 280)
    cx = sum(v[0] for v in quad.vertices) / 4.0
    cy = sum(v[1] for v in quad.vertices) / 4.0
    cz = sum(v[2] for v in quad.vertices) / 4.0
    assert abs(cx - 130.0) < 1e-3 and abs(cy + 45.0) < 1e-3 and abs(cz - 280.0) < 1e-3
    surf = playback.surface_for(quad)
    assert surf.additive is True


def test_new_building_and_overwrite_building_dialogs(tmp_path):
    from sector_editor.building_dialogs import NewBuildingDialog, OverwriteBuildingDialog
    from sector_editor.building_store import load_buildings

    _qt_app()
    scripts = tmp_path / "Scripts"
    scripts.mkdir()
    (scripts / "Startup.cfg").write_text("include Buildings.cfg\n", encoding="utf-8")
    (scripts / "Buildings.cfg").write_text(
        "new_building 1\n"
        "    model = building\n"
        "    name = Existing_Base\n"
        "    sec_type = 5\n"
        "end\n",
        encoding="utf-8",
    )
    records, default_source = load_buildings(scripts)
    dlg = NewBuildingDialog(None, records, [(5, "Base")], default_sector=5, default_source=default_source)
    # Suggested free slot should skip taken ID 1 -> 2
    assert dlg.id_spin.value() == 2
    assert dlg.create_button.isEnabled()
    # Typing taken ID 1 turns input red and disables creation
    dlg.id_spin.setValue(1)
    assert "border:" in dlg.id_spin.styleSheet()
    assert not dlg.create_button.isEnabled()
    dlg.use_free_btn.click()
    assert dlg.id_spin.value() == 2 and dlg.create_button.isEnabled()
    new_rec = dlg.build_record()
    assert new_rec.id == 2 and new_rec.sec_type == 5
    dlg.close()

    # Edit Building 1 and apply through OverwriteBuildingDialog editable preview
    edited = records[1]
    edited.energy = 88888
    ow = OverwriteBuildingDialog(None, scripts, edited, original_id=1)
    # Same shell as the Entity Designer overwrite dialog: script, definition picker, ID, name.
    assert ow.path_edit.text().endswith("Buildings.cfg") and ow.id_spin.value() == 1
    assert ow.block_combo.currentData().object_id == 1 and ow.detected_name.text() == "Existing_Base"
    assert "88888" in ow.preview.toPlainText() and "new_building 1" in ow.preview.toPlainText()
    assert ow.error_label.text().startswith("Changes: +") and ow.apply_button.isEnabled()
    ow._apply()
    reloaded, _ = load_buildings(scripts)
    assert reloaded[1].energy == 88888
    ow.close()


def test_add_flak_dialog_sorting_gun_types_and_multi_ops():
    from PySide6.QtCore import Qt
    from sector_editor.building_dialogs import AddFlakDialog
    from sector_editor.building_store import VehicleInfo

    _qt_app()
    catalog = {
        70: VehicleInfo(id=70, name="Alpha_Flak", model="gun", gun_type="flak"),
        68: VehicleInfo(id=68, name="Zeta_Radar", model="gun", gun_type="radar"),
        102: VehicleInfo(id=102, name="Brood_Organ", model="module", gun_type="spawner"),
        15: VehicleInfo(id=15, name="Heavy_Tank", model="tank", gun_type=""),
    }
    dlg = AddFlakDialog(None, catalog)
    # Default filters guns & modules only (excludes tank 15), sorted by ID
    ids_by_id = [dlg.grid.item(i).data(Qt.ItemDataRole.UserRole) for i in range(dlg.grid.count())]
    assert ids_by_id == [68, 70, 102]
    dlg.sort_combo.setCurrentIndex(dlg.sort_combo.findData("type"))
    ids_by_type = [dlg.grid.item(i).data(Qt.ItemDataRole.UserRole) for i in range(dlg.grid.count())]
    assert ids_by_type == [70, 68, 102]  # flak, radar, spawner
    dlg.sort_combo.setCurrentIndex(dlg.sort_combo.findData("name"))
    ids_by_name = [dlg.grid.item(i).data(Qt.ItemDataRole.UserRole) for i in range(dlg.grid.count())]
    assert ids_by_name == [70, 102, 68]  # Alpha, Brood, Zeta
    dlg.close()

    editor = BuildingEditorWidget()
    editor.set_vehicle_catalog(catalog)
    editor.set_vehicle_choices([(v.id, v.display_name, v.is_gun) for v in catalog.values()])
    editor.load_record(BuildingRecord(
        id=42,
        name="Myko_Power",
        model="kraftwerk",
        sec_type=229,
        guns=[BuildingGun(vehicle=70, pos=(0.0, -80.0, 0.0)), BuildingGun(vehicle=102, pos=(50.0, -80.0, 0.0))],
    ))
    editor.select_flaks([0, 1], primary=0)
    editor._duplicate_flak()
    editor.set_flak_placement(False)
    assert len(editor.collect_record().guns) == 4
    editor.reset_selected_flaks_position()
    editor.remove_all_flaks()
    assert editor.collect_record().guns == []
    editor.close()



def test_flak_context_menu_is_the_shared_turret_menu(monkeypatch):
    from PySide6.QtWidgets import QMenu

    _qt_app()
    editor = BuildingEditorWidget()
    editor.load_record(BuildingRecord(id=42, name="Tower", model="kraftwerk", sec_type=229,
                                      guns=[BuildingGun(vehicle=70, pos=(0.0, -80.0, 0.0))]))
    picked = []
    editor.set_view_presets(lambda: (["Current View", "Top"], "Top", picked.append))
    shown = {}

    class CapturedMenu(QMenu):
        def exec(self, *_args):
            shown["texts"] = [a.text() for a in self.actions() if not a.isSeparator()]
            shown["presets"] = next(a.menu() for a in self.actions() if a.menu() is not None)

    import sector_editor.buildings_editor as buildings_editor
    monkeypatch.setattr(buildings_editor, "QMenu", CapturedMenu)
    editor.show_flak_context_menu(0, None)
    assert shown["texts"] == [
        "Add Flak / Module", "Duplicate Selected", "Reset Position (0, 0, 0)", "Replace",
        "Remove Selected", "Remove All Flaks", "Show Turret Limits", "Show Flaks", "View Preset"]
    presets = shown["presets"].actions()
    assert [a.text() for a in presets] == ["Current View", "Top"] and presets[1].isChecked()
    presets[0].trigger()
    assert picked == ["Current View"]
    toggles = []
    editor.attackArcToggled.connect(toggles.append)
    editor.show_flaks_action.setChecked(False)
    editor.show_arc_action.setChecked(False)
    assert toggles[0] is False and not editor.show_arc_check.isChecked()
    editor.close()

def test_stats_tint_and_sounds(tmp_path):
    from sector_editor.building_dialogs import scan_game_sounds
    from sector_editor.buildings_editor import power_energy_levels

    _qt_app()
    assert [power_energy_levels(p) for p in (0, 20, 40, 100, 150)] == [0, 1, 2, 3, 4]
    sounds_dir = tmp_path / "Sounds"
    sounds_dir.mkdir(parents=True)
    (sounds_dir / "lowapp.wav").write_bytes(b"RIFF\x00\x00\x00\x00WAVE")
    scanned = scan_game_sounds(tmp_path)
    assert scanned and scanned[0][0] == "sounds/lowapp.wav"

    editor = BuildingEditorWidget()
    editor.set_game_data_dir(tmp_path)
    assert editor.snd_norm_sample.findText("sounds/lowapp.wav") >= 0
    assert not hasattr(editor, "use_current_sec_btn")
    editor.load_record(BuildingRecord(id=9, name="Shield_Station", model="power", sec_type=10))
    editor.step_slider.setValue(45)
    assert editor.gizmo_step.value() == 45.0
    editor.shield_slider.setValue(75)
    assert editor.shield_spin.value() == 75
    editor.power_spin.setValue(120)
    assert editor.power_bars._levels == 3
    editor.close()


def test_sector_preview_dialog_and_viewport_flak_interactions():
    import os
    os.environ.setdefault("NME_RENDERER", "software")
    from PySide6.QtCore import QEvent, QPoint, QPointF, Qt
    from PySide6.QtGui import QMouseEvent
    from sector_editor.building_dialogs import SectorPreviewDialog
    from sector_editor.viewport import SectorViewport

    app = _qt_app()
    flaks = [
        BuildingGun(vehicle=65, pos=(-60.0, -80.0, 0.0), direction=(0.0, 0.0, 1.0)),
        BuildingGun(vehicle=70, pos=(60.0, -80.0, 0.0), direction=(1.0, 0.0, 0.0)),
    ]
    dlg = SectorPreviewDialog(
        None,
        None,
        flaks,
        sectors=[(10, "Alpha"), (20, "Beta")],
        current_sector=10,
        selected_flak=0,
        show_arc=True,
    )
    assert len(dlg.viewport.flak_mounts) == 2
    assert dlg.viewport.flak_show_arc is True
    dlg.sector_list.setCurrentRow(1)
    assert dlg.chosen_sector() == 20
    assert len(dlg.viewport.flak_mounts) == 2
    dlg.close()

    from map_editor.render.camera import IsoCamera
    view = SectorViewport()
    view.resize(500, 400)
    view.camera = IsoCamera(yaw=-45.0, pitch=35.26, center=(600.0, -80.0, -600.0), zoom=1.2, width=500, height=400)
    view.set_building_mode(True)
    view.set_flak_mounts(flaks, 0)
    multi = []
    rotated = []
    ctx = []
    view.flaksSelected.connect(lambda rows: multi.append(rows))
    view.flakDirectionChanged.connect(lambda *vec: rotated.append(vec))
    view.flakContextRequested.connect(lambda hit, _gp: ctx.append(hit))
    # Clicking direction rotation handle emits flakDirectionChanged
    handles = view._flak_dir_handles()
    assert set(handles) == {"ccw", "cw"}
    pt = QPointF((handles["cw"][0].x() + handles["cw"][1].x()) * 0.5,
                 (handles["cw"][0].y() + handles["cw"][1].y()) * 0.5)
    for kind, btns in ((QEvent.Type.MouseButtonPress, Qt.MouseButton.LeftButton),
                       (QEvent.Type.MouseButtonRelease, Qt.MouseButton.NoButton)):
        app.sendEvent(view, QMouseEvent(kind, pt, pt, Qt.MouseButton.LeftButton, btns, Qt.KeyboardModifier.NoModifier))
    assert rotated
    # Marquee drag across whole viewport selects both flaks
    for kind, p, btns in ((QEvent.Type.MouseButtonPress, QPointF(10, 10), Qt.MouseButton.LeftButton),
                          (QEvent.Type.MouseMove, QPointF(490, 390), Qt.MouseButton.LeftButton),
                          (QEvent.Type.MouseButtonRelease, QPointF(490, 390), Qt.MouseButton.NoButton)):
        app.sendEvent(view, QMouseEvent(kind, p, p, Qt.MouseButton.LeftButton, btns, Qt.KeyboardModifier.NoModifier))
    assert multi and multi[-1] == [0, 1]
    # Double click on a turn arrow keeps the selection; away from every turret clears it
    dbl = QEvent.Type.MouseButtonDblClick
    count = len(multi)
    view.mouseDoubleClickEvent(QMouseEvent(dbl, pt, pt, Qt.MouseButton.LeftButton, Qt.MouseButton.LeftButton,
                                           Qt.KeyboardModifier.NoModifier))
    assert len(multi) == count and view.selected_flaks == {0, 1}
    far = QPointF(5, 5)
    view.mouseDoubleClickEvent(QMouseEvent(dbl, far, far, Qt.MouseButton.LeftButton, Qt.MouseButton.LeftButton,
                                           Qt.KeyboardModifier.NoModifier))
    assert multi[-1] == [] and view.selected_flak == -1 and not view.selected_flaks
    view._request_context(QPointF(10, 10), QPoint(10, 10))
    assert ctx == [-1]
    view.close()


def test_briefing_dialog_and_type_icon_dialog_smoke():
    import pytest
    from map_editor import bootstrap
    try:
        data_dir = bootstrap.game_data_dir()
    except RuntimeError:
        pytest.skip("Game assets not configured")
    from sector_editor.building_dialogs import BuildingBriefingDialog, BuildingTypeIconDialog, render_type_icon_pixmap

    _qt_app()
    pix = render_type_icon_pixmap(data_dir, "I")
    assert not pix.isNull()
    icon_dlg = BuildingTypeIconDialog(None, data_dir, "I")
    assert icon_dlg.selected_symbol() == "I"
    icon_dlg.close()

    rec = BuildingRecord(id=1, name="Brief_Test", model="building", sec_type=1, briefing_size=120.0, briefing_xyz=(10.0, -20.0, 30.0))
    brief_dlg = BuildingBriefingDialog(None, None, rec)
    size, xyz = brief_dlg.result_briefing()
    assert size == 120.0 and xyz == (10.0, -20.0, 30.0)
    brief_dlg.close()


def test_gun_roles_follow_engine_rules_and_building_ids_stay_in_range():
    from map_editor.core.building_defs import gun_subtype
    from sector_editor.building_store import MAX_BUILDING_ID, VehicleInfo, suggest_free_building_id

    assert gun_subtype("gun") == "flak"
    assert gun_subtype("module", "spawner") == "spawner"
    assert gun_subtype("gun", "laser") == "flak"  # unknown gun_type: engine keeps the flak default
    assert gun_subtype("tank", "spawner") == ""
    assert VehicleInfo(id=1, model="tank").effective_gun_type == "vehicle"
    assert VehicleInfo(id=2, model="module", gun_type="radar").effective_gun_type == "radar"
    assert suggest_free_building_id({1: None, 2: None}) == 3
    assert suggest_free_building_id(set(range(1, MAX_BUILDING_ID + 1))) is None


def test_turret_badges_reuse_the_map_editor_game_icons(monkeypatch):
    from PySide6.QtCore import QPointF
    from PySide6.QtGui import QColor, QImage, QPainter
    from map_editor.ui import game_icons
    from sector_editor import building_dialogs

    _qt_app()
    try:
        game_icons.bootstrap.game_data_dir()
    except RuntimeError:
        import pytest
        pytest.skip("Set NME_GAME_DATA to a game Data folder")
    spawner = game_icons.game_icon("spawner")
    # Smooth vector glyph at the power glyph's resolution, with no offset drop shadow:
    # its opacity stays centred (a bottom-right shadow would pull the centroid away).
    assert not spawner.isNull() and spawner.width() >= 32 and spawner.width() == spawner.height()
    points = [(x, y, spawner.pixelColor(x, y).alpha())
              for x in range(spawner.width()) for y in range(spawner.height())]
    total = sum(a for _, _, a in points)
    centre = (spawner.width() - 1) / 2
    assert abs(sum(x*a for x, _, a in points)/total - centre) < 0.75
    assert abs(sum(y*a for _, y, a in points)/total - centre) < 0.75
    drawn = []
    from studio.rendering import turret_mounts
    monkeypatch.setattr(turret_mounts, "draw_game_badge",
                        lambda painter, center, size, kind, color, moment: drawn.append(kind) or True)
    image = QImage(64, 64, QImage.Format.Format_ARGB32_Premultiplied)
    painter = QPainter(image)
    for kind in ("flak", "mg", "radar", "power", "spawner", "dummy"):
        building_dialogs.draw_gun_badge(painter, QPointF(32, 32), 24, kind, QColor(200, 160, 60))
    painter.end()
    assert drawn == ["flak", "flak", "radar", "power", "spawner", "flak"]


def _real_library():
    import pytest
    from map_editor import bootstrap
    from map_editor.core.asset_bridge import SetAssets
    from map_editor.core.game_installation import GameInstallation
    from map_editor.render.sector_mesh import SectorMeshLibrary
    from unittest.mock import patch

    try:
        data = bootstrap.game_data_dir()
    except RuntimeError:
        pytest.skip("Set NME_GAME_DATA to a game Data folder")
    install = GameInstallation.suggest(data)
    sets = install.set_directories()
    if not sets:
        pytest.skip("NME_GAME_DATA has no set assets")
    number, folder = min(sets.items())
    with patch.object(bootstrap, "_installation", install):
        assets = SetAssets(number, set_dir=folder).load()
        return SectorMeshLibrary(assets, set_only=True), install


def test_flak_thumbnails_render_at_full_size_and_sector_preview_is_not_empty():
    import os
    os.environ.setdefault("NME_RENDERER", "software")
    from unittest.mock import patch
    from map_editor import bootstrap
    from sector_editor.building_dialogs import AddFlakDialog, SectorPreviewDialog, render_vehicle_thumbnail
    from sector_editor.building_store import VehicleInfo

    app = _qt_app()
    library, install = _real_library()
    with patch.object(bootstrap, "_installation", install):
        gun = next(vid for vid, visual in library.vehicles.items()
                   if visual.gun_subtype and library.vehicle_mesh(vid).faces)
        image = render_vehicle_thumbnail(library, gun, 160)
        assert image is not None and (image.width(), image.height()) == (160, 160)
        dlg = AddFlakDialog(None, {gun: VehicleInfo(id=gun, name="Turret", model="gun")}, library=library)
        assert "Compatibility: Vanilla" in dlg.detail_info.text()
        assert dlg.detail_preview.pixmap().width() >= AddFlakDialog.DETAIL_PREVIEW
        dlg.close()

        sector = min(library.assets.sdf.sectors)
        preview = SectorPreviewDialog(None, library, [], sectors=[(sector, "")], current_sector=sector)
        preview.show()
        app.processEvents()
        assert preview.viewport.doc is not None  # the grey preview had no map document
        bare = len(preview.viewport.lib.mesh(sector).faces)
        assert bare
        preview.close()
        # The building's turret models are drawn on the sector being tried, not only their badges.
        from sector_editor.building_store import BuildingGun
        armed = SectorPreviewDialog(None, library, [BuildingGun(vehicle=gun, pos=(0.0, -300.0, 0.0))],
                                    sectors=[(sector, "")], current_sector=sector)
        armed.show()
        app.processEvents()
        assert len(armed.viewport.lib.mesh(sector).faces) > bare
        armed.close()


def test_compact_spin_box_hides_trailing_zeros():
    from PySide6.QtCore import QLocale
    from studio.ui.widgets import CompactDoubleSpinBox

    _qt_app()
    spin = CompactDoubleSpinBox()
    spin.setLocale(QLocale(QLocale.Language.Italian))
    spin.setRange(-1000, 1000)
    spin.setDecimals(2)
    for value, text in ((300.0, "300"), (-1.0, "-1"), (0.5, "0,5"), (12.25, "12,25"), (0.0, "0")):
        spin.setValue(value)
        assert spin.text() == text
    assert spin.valueFromText("42,5") == 42.5


def _history_host(records):
    """Buildings tab host with a real browser and the Sector Editor's one undo history."""
    from types import SimpleNamespace

    from sector_editor.document import SetDocument

    class History:
        record_outside_edit = SetDocument.record_outside_edit
        undo = SetDocument.undo
        redo = SetDocument.redo

        def __init__(self):
            self._undo, self._redo = [], []

    host = _overwrite_host(records)
    host.document = History()
    host.building_browser = BuildingBrowserWidget()
    host.building_browser.buildingSelected.connect(host._on_building_selected)
    host.preview_timer = SimpleNamespace(start=lambda: None)
    host._update_undo_actions = lambda: None
    host.building_browser.set_buildings(records, select_id=1)
    return host


def _answer_next_box(text):
    """Answer the next QMessageBox by clicking the button with ``text``."""
    from unittest.mock import patch

    from PySide6.QtWidgets import QMessageBox

    def exec_(box):
        for button in box.buttons():
            if button.text().replace("&", "").startswith(text):
                button.click()
                return 0
        raise AssertionError(f"no {text!r} button")
    return patch.object(QMessageBox, "exec", exec_)


def test_building_edits_and_flaks_are_undoable():
    _qt_app()
    saved = BuildingRecord(id=1, source="build.scr", name="Tower", model="building", sec_type=20, energy=60000,
                           guns=[BuildingGun(vehicle=56, pos=(0.0, -80.0, 0.0))])
    host = _history_host({1: saved, 2: BuildingRecord(id=2, source="build.scr", name="Other", sec_type=21)})
    editor = host.building_editor
    assert editor.collect_record().id == 1

    editor.energy_spin.setValue(70000)
    editor.energy_spin.setValue(75000)  # same pause: one step
    host._commit_building_undo()
    editor.set_selected_flak_position(0.0, -300.0, 0.0)
    host._commit_building_undo()
    assert [edit.label for edit in host.document._undo] == ["Edit building 1", "Flak edit on building 1"]

    host.document.undo()
    assert editor.collect_record().guns[0].pos == (0.0, -80.0, 0.0)
    assert editor.collect_record().energy == 75000
    host.document.undo()
    assert editor.collect_record() == saved
    host.document.redo()
    host.document.redo()
    assert editor.collect_record().guns[0].pos == (0.0, -300.0, 0.0)
    assert host.actions["overwrite_building"].isEnabled()


def test_leaving_an_edited_building_asks_to_overwrite_it():
    _qt_app()
    saved = BuildingRecord(id=1, source="build.scr", name="Tower", sec_type=20, energy=60000)
    other = BuildingRecord(id=2, source="build.scr", name="Other", sec_type=21)
    host = _history_host({1: saved, 2: other})
    editor = host.building_editor
    editor.energy_spin.setValue(70000)

    with _answer_next_box("Cancel"):
        host.building_browser.select_building(2)
        host._on_building_selected(2)
    assert editor.collect_record().energy == 70000
    assert host.building_browser.current_building_id() == 1

    saves = []
    host._save_current_building = lambda: saves.append(editor.collect_record()) or False
    with _answer_next_box("Overwrite Building"):
        host._on_building_selected(2)
    assert saves and saves[0].energy == 70000 and editor.collect_record().id == 1  # save cancelled: stay

    with _answer_next_box("Discard"):
        host._on_building_selected(2)
    assert editor.collect_record().id == 2
    # Undo still brings the discarded edit back, on its own building.
    host.document.undo()
    assert editor.collect_record().id == 1 and editor.collect_record().energy == 60000
    host.document.redo()
    assert editor.collect_record().energy == 70000
    assert host.building_browser.current_building_id() == 1


def test_building_ui_controls_and_particle_fx_undo_and_overwrite():
    from types import SimpleNamespace
    from entity_designer.script_model import (
        CollisionProject,
        TurretLimits,
        VEHICLE,
        _SCRIPT_TAB_GUN,
        apply_editable_overwrite_preview,
        build_editable_overwrite_preview,
    )
    from studio.assets.sector_map_icons import is_empty, model_icons

    _qt_app()
    saved = BuildingRecord(id=1, source="build.scr", name="Tower", model="building", sec_type=20, energy=60000)
    other = BuildingRecord(id=2, source="build.scr", name="Other", sec_type=21)
    host = _history_host({1: saved, 2: other})
    editor = host.building_editor
    editor.set_used_records({1: saved, 2: other})

    # Building time cannot go negative (steps Vanilla -> 0.0 and clamps -0.2 -> 0.0)
    assert editor.build_time_spin.value() == -0.5
    editor.build_time_spin.stepUp()
    assert editor.build_time_spin.value() == 0.0
    editor.build_time_spin.setValue(-0.2)
    assert editor.build_time_spin.value() == 0.0

    # Power 4+ at >= 200
    editor.power_spin.setValue(200)
    assert editor.power_bars._levels == 4

    # Building ID validation (neutral on own ID, red on taken, green on free)
    assert editor.id_status_label.isHidden()
    editor.id_spin.setValue(2)
    assert not editor.id_status_label.isHidden() and "already taken" in editor.id_status_label.text()
    editor.id_spin.setValue(3)
    assert "Slot 3 is available." in editor.id_status_label.text()
    editor.id_spin.setValue(1)
    assert editor.id_status_label.isHidden()

    # Briefing summary fields are read-only
    assert editor.brief_size_spin.isReadOnly()
    assert all(sp.isReadOnly() for sp in editor.brief_xyz)

    # Particle FX gizmo nudge with pfx_step_slider / pfx_gizmo_step + undo/redo
    editor._pfx_config = {"particle_fx_mode": "rise", "particle_fx_size": "35~55"}
    editor._rebuild_pfx_ui(select=True)
    editor.pfx_step_slider.setValue(25)
    assert editor.pfx_gizmo_step.value() == 25.0
    editor._nudge_pfx((1, 0, -1))
    host._commit_building_undo()
    assert editor.collect_record().particle_fx["particle_fx_offset_xyz"] == "25|0|-25"
    host.document.undo()
    assert editor.collect_record().particle_fx == {}
    host.document.redo()
    assert editor.collect_record().particle_fx["particle_fx_offset_xyz"] == "25|0|-25"

    # Dynamic flat-ground map icons are never empty when an object is provided
    dummy_obj = SimpleNamespace(base_object=SimpleNamespace(transform=None), kids=())
    icons = model_icons([], single=False, obj=dummy_obj, family=None)
    assert len(icons) == 3 and not is_empty(icons)

    # Gun vehicle Overwrite Loaded Definition roundtrip
    source_text = (
        "new_vehicle 103\n"
        "    model = gun\n"
        "    gun_side_angle = 3200\n"
        "    gun_up_angle = 100\n"
        "    gun_down_angle = 1500\n"
        "end\n"
    )
    proj = CollisionProject(target_category=VEHICLE)
    proj.turret_limits[103] = TurretLimits(
        vehicle_id=103, enabled=True, side=2595, up=214, down=1500,
        dirty=True, source_kind="new_vehicle", source_name="Rosenkranz_turret",
    )
    patch = build_editable_overwrite_preview("new_vehicle", 103, proj, {_SCRIPT_TAB_GUN})
    assert patch.count("new_vehicle 103") == 1
    assert "gun_side_angle = 2595" in patch
    updated, groups = apply_editable_overwrite_preview(source_text, patch, "new_vehicle", 103)
    assert _SCRIPT_TAB_GUN in groups
    assert "gun_side_angle = 2595" in updated
    assert "gun_up_angle = 214" in updated
