"""Fire Area (ai_fire_trigger_*): script reading/writing, engine rules and geometry."""

import math

from entity_designer import fire_area as fa
from entity_designer.script_model import (
    VEHICLE,
    WEAPON,
    CollisionProject,
    apply_editable_overwrite_preview,
    build_editable_overwrite_preview,
    find_script_blocks,
    import_fire_area_block,
    plan_script_update,
    validate_project,
)

WEAPON_SCRIPT = (
    "new_weapon 7\n"
    "    name = Bomb\n"
    "    model = bomb\n"
    "    ai_fire_trigger_cone_below_xyz = 30|20|1200\n"
    "    ai_fire_trigger_dead_zone = 150\n"
    "    begin_fx\n"
    "        offset_xyz = 9|8|7\n"
    "    end\n"
    "end\n"
)


def _read(text):
    return import_fire_area_block(text, find_script_blocks(text)[0])


def test_import_reads_values_like_the_engine():
    area = _read(WEAPON_SCRIPT)
    assert area.cone_below == (30.0, 20.0, 1200.0)
    assert area.dead_zone == 150.0
    assert area.active_shape() == fa.CONE_BELOW


def test_invalid_and_zero_values_stay_absent():
    for raw in ("0", "1|2", "a|b|c", "-1|2|3", "0|2|3", "nan|1|1"):
        text = f"new_weapon 1\nai_fire_trigger_box_forward_xyz = {raw}\nend\n"
        assert _read(text).box_forward is None
    # A cone needs angles below 180.
    text = "new_weapon 1\nai_fire_trigger_cone_forward_xyz = 180|20|100\nend\n"
    assert _read(text).cone_forward is None
    text = "new_weapon 1\nai_fire_trigger_forward_max_inclination = 90\nend\n"
    assert _read(text).max_inclination == 0.0


def test_several_volumes_have_no_active_shape():
    text = ("new_weapon 1\nai_fire_trigger_box_below_xyz = 1|2|3\n"
            "ai_fire_trigger_box_forward_xyz = 1|2|3\nend\n")
    area = _read(text)
    assert area.active_shape() is None and len(area.authored_shapes()) == 2
    project = CollisionProject(name="W", source_model="m", target_category=WEAPON,
                               fire_area=area)
    errors, warnings = validate_project(project, None)
    assert not errors and any("più volumi" in warning for warning in warnings)


def test_with_only_keeps_one_volume_and_uses_the_guide_default():
    area = fa.FireArea(box_below=(1, 2, 3), dead_zone=5.0)
    forward = area.with_only(fa.BOX_FORWARD)
    assert forward.authored_shapes() == (fa.BOX_FORWARD,)
    assert forward.box_forward == fa.DEFAULT_SIZES[fa.BOX_FORWARD]
    assert forward.dead_zone == 5.0
    assert area.with_only(fa.BOX_BELOW).box_below == (1.0, 2.0, 3.0)


def test_dead_zone_is_always_whole_rounded_half_up():
    assert [fa.whole_dead_zone(v) for v in (280.24793, 280.5, 280.6, 280.4, 0.49)] == [
        280.0, 281.0, 281.0, 280.0, 0.0]
    assert _read("new_weapon 7\n    ai_fire_trigger_cone_forward_xyz = 20|20|1400\n"
                 "    ai_fire_trigger_dead_zone = 280.24793\nend\n").dead_zone == 280.0
    assert fa.dragged(fa.CONE_FORWARD, (20, 20, 1400), 100.0, "dead_zone", 0.5)[1] == 101.0


def test_writers_replace_only_the_fire_area_and_keep_nested_blocks():
    project = CollisionProject(
        name="Bomb", source_model="m", target_category=WEAPON,
        fire_area=fa.FireArea(box_below=(200, 1200, 400), dead_zone=100,
                              max_inclination=0))
    for canonical in (False, True):
        text, _, _ = plan_script_update(
            WEAPON_SCRIPT, "new_weapon", 7, project, replace_all_managed=canonical)
        assert "ai_fire_trigger_box_below_xyz = 200|1200|400" in text
        assert "ai_fire_trigger_cone_below_xyz" not in text
        assert text.count("ai_fire_trigger_dead_zone = 100") == 1
        assert "offset_xyz = 9|8|7" in text
        assert _read(text) == project.fire_area


def test_editable_overwrite_round_trip_and_vehicle_rejection():
    project = CollisionProject(
        name="Bomb", source_model="m", target_category=WEAPON,
        fire_area=fa.FireArea(cone_forward=(40, 20, 900), max_inclination=25))
    patch = build_editable_overwrite_preview("new_weapon", 7, project, {"fire_area"})
    assert "; [Tab: Fire Area]" in patch
    text, groups = apply_editable_overwrite_preview(WEAPON_SCRIPT, patch, "new_weapon", 7)
    assert groups == {"fire_area"}
    assert _read(text).cone_forward == (40.0, 20.0, 900.0)
    assert _read(text).cone_below is None
    # A vehicle has no Fire Area tab.
    vehicle = CollisionProject(name="V", source_model="m", target_category=VEHICLE)
    assert build_editable_overwrite_preview("new_vehicle", 1, vehicle, {"fire_area"}) == ""


def test_snapshot_restore_keeps_the_area():
    project = CollisionProject(target_category=WEAPON, fire_area=fa.FireArea(box_below=(1, 2, 3)))
    state = project.snapshot()
    project.fire_area = fa.FireArea()
    project.restore(state)
    assert project.fire_area.box_below == (1.0, 2.0, 3.0)


def test_box_has_twelve_edges_and_the_engine_corners():
    segments = fa.volume_segments(fa.BOX_FORWARD, (100, 80, 1200), 150)
    assert len(segments) == 12
    points = {point for segment in segments for point in segment}
    assert (-50.0, -40.0, 150.0) in points and (50.0, 40.0, 1200.0) in points


def test_below_box_goes_down_and_is_long_along_z():
    points = {p for s in fa.volume_segments(fa.BOX_BELOW, (200, 1200, 400), 0) for p in s}
    assert (-100.0, 0.0, -200.0) in points and (100.0, 1200.0, 200.0) in points


def test_cone_rims_and_longitudinal_lines():
    segments = fa.volume_segments(fa.CONE_FORWARD, (90, 90, 1000), 200)
    # Far rim, near rim and four lengthwise lines.
    assert len(segments) == 32 + 32 + 4
    half = math.tan(math.radians(45.0)) * 1000.0
    far = [p for s in segments for p in s if abs(p[2] - 1000.0) < 1e-6]
    assert math.isclose(max(p[0] for p in far), half)
    assert fa.volume_segments(fa.CONE_FORWARD, (90, 90, 1000), 0).__len__() == 32 + 4


def test_tilt_turns_a_forward_volume_toward_the_ground():
    flat = fa.volume_faces(fa.BOX_FORWARD, (10, 10, 100), 0)
    tilted = fa.volume_faces(fa.BOX_FORWARD, (10, 10, 100), 0, tilt_deg=30)
    assert max(p[1] for f in flat for p in f) < max(p[1] for f in tilted for p in f)


def test_handles_drag_values():
    size, near = fa.dragged(fa.BOX_FORWARD, (100, 80, 1200), 0.0, "width", 10.0)
    assert size == (120.0, 80.0, 1200.0)
    size, near = fa.dragged(fa.BOX_BELOW, (200, 1200, 400), 0.0, "height", 25.0)
    assert size == (200.0, 1200.0, 450.0)
    size, near = fa.dragged(fa.BOX_BELOW, (200, 1200, 400), 0.0, "depth", -200.0)
    assert size == (200.0, 1000.0, 400.0)
    size, near = fa.dragged(fa.CONE_FORWARD, (30, 20, 1000), 0.0, "dead_zone", 5000.0)
    assert near == 999.0
    size, _ = fa.dragged(fa.CONE_FORWARD, (30, 20, 1000), 0.0, "angle_x", 0.0)
    assert size[0] == 30.0
    handles = {h.key: h for h in fa.volume_handles(fa.CONE_FORWARD, (90, 90, 1000), 0.0)}
    assert math.isclose(handles["angle_x"].point[0], 1000.0)
    assert handles["depth"].point == (0.0, 0.0, 1000.0)


def test_opposite_fire_area_handles_resize_outwards():
    for shape, size, first, second in (
        (fa.CONE_FORWARD, (30, 20, 1000), "angle_x", "angle_y"),
        (fa.CONE_BELOW, (30, 20, 1000), "angle_x", "angle_y"),
        (fa.BOX_FORWARD, (100, 80, 1000), "width", "height"),
        (fa.BOX_BELOW, (100, 1000, 80), "width", "height"),
    ):
        handles = {h.key: h for h in fa.volume_handles(shape, size, 0, x_span=(-30, 50))}
        for key in (first, second):
            positive = handles[key]
            negative = handles[key + "_opposite"]
            assert negative.axis == tuple(-v for v in positive.axis)
            assert fa.dragged(shape, size, 0, negative.key, 10) == fa.dragged(
                shape, size, 0, positive.key, 10)
        assert handles[first + "_opposite"].point[0] < -30


# -- window integration (no game data needed) -------------------------------------


def _weapon_window(area):
    import pytest
    from PySide6.QtWidgets import QApplication
    from entity_designer.editor import CollisionEditorWindow

    app = QApplication.instance() or QApplication([])
    window = CollisionEditorWindow()
    window.project = CollisionProject(
        name="Bomb", source_model="m", target_category=WEAPON, fire_area=area)
    window._capture_tab_reset_baseline()
    window._sync_all()
    return app, window, pytest


def _close(app, window):
    window._modified = False
    window.close()
    app.processEvents()


def test_tab_is_only_for_weapons_and_drag_nudge_undo_work():
    from entity_designer.script_model import _SCRIPT_TAB_FIRE_AREA

    app, window, _pytest = _weapon_window(fa.FireArea(box_forward=(100, 80, 1200)))
    try:
        tabs = window.properties_tabs
        assert tabs.isTabEnabled(window.fire_area_tab_index)
        tabs.setCurrentIndex(window.fire_area_tab_index)
        assert window._is_fire_area_tab_active()
        assert window.viewport._fire_area_visible
        # Entering the tab closes in on the unit (the volume is 1200 deep).
        assert window.viewport._scale >= 1.0 / 400.0
        assert window.transform_box.isHidden()
        assert window._changed_script_tabs() == set()

        # Grip drag: computed from the drag start, one undo step for the whole drag.
        window._fire_area_drag_started("depth")
        window._fire_area_dragged("depth", 100.0)
        window._fire_area_dragged("depth", 250.0)
        assert window.project.fire_area.box_forward == (100.0, 80.0, 1450.0)
        assert _SCRIPT_TAB_FIRE_AREA in window._changed_script_tabs()
        window.undo()
        assert window.project.fire_area.box_forward == (100.0, 80.0, 1200.0)
        assert window._changed_script_tabs() == set()

        # Dragging can produce fractions even where the UI uses whole units.
        from entity_designer.script_model import fire_area_data_lines
        window._fire_area_drag_started("dead_zone")
        window._fire_area_dragged("dead_zone", 109.748675)
        shown = window.fire_area_panel.dead_zone_spin.value()
        assert shown == 110
        lines = fire_area_data_lines(window.project)
        assert f"ai_fire_trigger_dead_zone = {int(shown)}" in lines
        assert window.fire_area_panel.output.text().splitlines() == lines
        window.undo()

        # Gizmo nudge moves the selected grip along its own axis.
        window._fire_area_handle_picked("width")
        window._fire_area_nudge((1, 0, 0), 10.0)
        assert window.project.fire_area.box_forward == (120.0, 80.0, 1200.0)
        window._fire_area_nudge((0, 0, 1), 10.0)  # not the width axis: nothing
        assert window.project.fire_area.box_forward == (120.0, 80.0, 1200.0)

        # Choosing another volume keeps only that one.
        window._fire_area_shape_chosen(fa.CONE_FORWARD)
        assert window.project.fire_area.authored_shapes() == (fa.CONE_FORWARD,)
        window._fire_area_value_edited("dead_zone", 200.0)
        assert window.project.fire_area.dead_zone == 200.0
        window._fire_area_value_edited("size0", 44.0)
        assert window.project.fire_area.cone_forward[0] == 44.0

        # Reset Current Tab brings back the loaded state.
        assert window._current_tab_has_changes()
    finally:
        _close(app, window)


def test_fire_area_tab_is_open_when_empty_and_grey_on_a_loaded_vehicle():
    from PySide6.QtWidgets import QApplication
    from entity_designer.editor import CollisionEditorWindow

    app = QApplication.instance() or QApplication([])
    window = CollisionEditorWindow()
    try:
        # Nothing loaded yet: the tab is open (empty), like Visuals & FX.
        assert window.project.target_category == VEHICLE
        assert window.properties_tabs.isTabEnabled(window.fire_area_tab_index)
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        window._sync_all()
        assert window.properties_tabs.currentIndex() == window.fire_area_tab_index
        # A loaded vehicle definition owns no ai_fire_trigger_*: the tab goes grey.
        window._active_script_kind = "new_vehicle"
        window._sync_all()
        assert not window.properties_tabs.isTabEnabled(window.fire_area_tab_index)
        assert window.properties_tabs.currentIndex() != window.fire_area_tab_index
        assert window.viewport._fire_area_shape is None
    finally:
        _close(app, window)


def test_fire_area_sliders_and_double_click_deselect():
    from PySide6.QtCore import QPointF, Qt, QEvent
    from PySide6.QtGui import QMouseEvent

    app, window, _pytest = _weapon_window(fa.FireArea(cone_forward=(30, 20, 1200)))
    try:
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        panel = window.fire_area_panel
        # Default edit step is 10: sliders land on multiples of it.
        assert panel.step_slider.value() == 10
        panel.size_sliders[0].setValue(425)
        assert window.project.fire_area.cone_forward[0] == 40
        assert panel.size_sliders[0].value() == 400
        panel.dead_zone_slider.setValue(150)
        assert window.project.fire_area.dead_zone == 150
        panel.dead_zone_slider.setValue(153)
        assert window.project.fire_area.dead_zone == 150
        panel.step_slider.setValue(1)
        panel.dead_zone_slider.setValue(153)
        assert window.project.fire_area.dead_zone == 153
        assert panel.dead_zone_spin.singleStep() == 1
        panel.step_slider.setValue(10)
        panel.inclination_slider.setValue(300)
        assert window.project.fire_area.max_inclination == 30.0
        panel.size_spins[2].setValue(7500)
        assert window.project.fire_area.cone_forward[2] == 7500
        assert panel.size_sliders[2].value() == 75000
        window._fire_area_handle_picked("dead_zone")
        window.viewport._hit_fire_area_handle = lambda _point: "dead_zone"
        event = QMouseEvent(QEvent.Type.MouseButtonDblClick, QPointF(5, 5), QPointF(5, 5),
                            Qt.MouseButton.LeftButton, Qt.MouseButton.LeftButton,
                            Qt.KeyboardModifier.NoModifier)
        window.viewport.mouseDoubleClickEvent(event)
        assert window._fire_area_handle == "dead_zone"
        window.viewport._hit_fire_area_handle = lambda _point: ""
        window.viewport.mouseDoubleClickEvent(event)
        assert window._fire_area_handle == ""
        assert window.viewport._fire_area_handle == ""
    finally:
        _close(app, window)


# -- firing unit, shot and fire_x range ----------------------------------------------


def test_x_span_widens_box_and_cone():
    span = fa.x_span_of(-30.0)
    assert span == (-30.0, 30.0)
    points = {p for s in fa.volume_segments(fa.BOX_FORWARD, (100, 80, 1200), 0, x_span=span)
              for p in s}
    assert (-80.0, -40.0, 0.0) in points and (80.0, 40.0, 1200.0) in points
    cone = fa.volume_segments(fa.CONE_FORWARD, (90, 90, 1000), 0, x_span=span)
    # The lengthwise lines plus the line over the muzzle range at the near end.
    assert len(cone) == 32 + 4 + 1
    assert fa.volume_handles(fa.BOX_FORWARD, (100, 80, 1200), 0, x_span=span)[0].point[0] == 80.0


def test_volume_faces_close_box_and_cone_on_the_same_points_as_the_lines():
    box = fa.volume_faces(fa.BOX_FORWARD, (100, 80, 1200), 150)
    assert len(box) == 6 and all(len(face) == 4 for face in box)
    lines = {p for s in fa.volume_segments(fa.BOX_FORWARD, (100, 80, 1200), 150) for p in s}
    assert {p for face in box for p in face} == lines
    cone = fa.volume_faces(fa.CONE_FORWARD, (90, 90, 1000), 200, tilt_deg=25.0)
    # One side face per segment, the far cap and the near cap (dead zone > 0).
    assert len(cone) == 32 + 2
    assert len(fa.volume_faces(fa.CONE_FORWARD, (90, 90, 1000), 0)) == 32 + 1
    assert fa.volume_faces(fa.BOX_FORWARD, (0, 80, 1200), 0) == []


def test_max_tilt_is_only_for_flying_units():
    from entity_designer.fire_area_units import FiringUnit

    app, window, _pytest = _weapon_window(
        fa.FireArea(box_forward=(100, 80, 1000), max_inclination=25.0))
    try:
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        panel, viewport = window.fire_area_panel, window.viewport
        # A bare weapon may be flown: the tilt is shown.
        assert panel.inclination_spin.isEnabled() and viewport._fire_area_tilt_faces()
        tank = FiringUnit(5, "Tank", 30, (0.0, -5.0, 18.0), "tank", 10.0, (1, 1, 1), (0, 0, 0))
        plane = FiringUnit(6, "Plane", 31, (0.0, -5.0, 18.0), "plane", 10.0, (1, 1, 1), (0, 0, 0))
        window._fire_area_units = [tank, plane]
        window._fire_area_unit_chosen(5)
        assert not panel.inclination_spin.isEnabled()
        assert not panel.inclination_slider.isEnabled()
        assert viewport._fire_area_tilt_faces() == []
        # Without the tilt the low shot flies the plain volume depth, not down to the ground.
        assert window._fire_area_shots()[0][1][2] == window._fire_area_muzzle()[2] + 1000.0
        window._fire_area_unit_chosen(6)
        assert panel.inclination_spin.isEnabled() and viewport._fire_area_tilt_faces()
        # The tilt is only the translucent fill: the outline is the untilted volume alone.
        assert len(viewport._fire_area_lines()) == len(
            fa.volume_segments(fa.BOX_FORWARD, (100, 80, 1000), 0.0, viewport._fire_area_origin(),
                               viewport._fire_area_x_span))
    finally:
        _close(app, window)


def test_shot_path_drops_bombs_and_fires_ahead_within_the_tilt_limit():
    launch, target = fa.shot_path(fa.CONE_BELOW, (15, 15, 1800), (0, -500, 10))
    assert launch == (0.0, -500.0, 10.0) and target == (0.0, 0.0, 10.0)
    launch, target = fa.shot_path(fa.BOX_FORWARD, (100, 80, 1000), (0, -80, 0))
    assert target == (0.0, 0.0, 1000.0)
    # From 500 up with a 25 degree limit the ground is reached no closer than 500 / tan(25).
    _launch, target = fa.shot_path(fa.BOX_FORWARD, (100, 80, 2000), (0, -500, 0), 0.0, 25.0)
    assert target[2] == 2000.0
    _launch, target = fa.shot_path(fa.BOX_FORWARD, (100, 80, 300), (0, -500, 0), 0.0, 25.0)
    assert math.isclose(target[2], 500.0 / math.tan(math.radians(25.0)))


def test_firing_units_come_from_the_catalog_and_the_script():
    from types import SimpleNamespace

    from entity_designer.fire_area_units import find_firing_units

    catalog = [
        SimpleNamespace(kind="vehicle", object_id=5, values={
            "name": "Hawk", "weapon": "38", "vp_normal": "163", "fire_x": "-12",
            "fire_y": "45", "fire_z": "-10", "model": "plane", "overeof": "25"}),
        SimpleNamespace(kind="vehicle", object_id=6, values={
            "name": "Other", "weapon": "1", "vp_normal": "9"}),
        SimpleNamespace(kind="vehicle", object_id=7, values={
            "name": "Two guns", "weapon": "1", "weapon_2": "38", "vp_normal": "9"}),
        SimpleNamespace(kind="weapon", object_id=38, values={"weapon": "38", "vp_normal": "1"}),
    ]
    script = "new_vehicle 5\n name = Script Hawk\n weapon = 38\n vp_normal = 170\nend\n"
    units = find_firing_units(38, catalog, script)
    # Sorted by name; the script vehicle replaces the catalog one with the same id.
    assert [(u.vehicle_id, u.name, u.vp) for u in units] == [
        (5, "Script Hawk", 170), (7, "Two guns", 9)]
    assert units[0].flies is False
    catalog_only = next(u for u in find_firing_units(38, catalog) if u.vehicle_id == 5)
    assert catalog_only.fire == (-12.0, 45.0, -10.0) and catalog_only.flies


def test_firing_unit_preview_prefers_external_models_and_keeps_vp_fallback():
    from entity_designer.fire_area_units import unit_from_values

    values = {
        "name": "Air Cube", "weapon": "41", "vp_normal": "6",
        "base_normal": "Data/Models/AirCube.BASE",
        "3ds_normal": "Data/Models/AirCube.3DS",
    }
    unit = unit_from_values(149, values, 41)
    app, window, _pytest = _weapon_window(fa.FireArea(box_forward=(80, 80, 950)))
    try:
        window._fire_area_units = [unit]
        window._fire_area_unit_id = 149
        item = window._fire_area_unit_items()[0]
        assert item.external == ("Data/Models/AirCube.3DS", "Data/Models/AirCube.BASE")
        assert item.vp == 6
        values.pop("3ds_normal")
        values.pop("vp_normal")
        external_only = unit_from_values(149, values, 41)
        assert external_only is not None
        window._fire_area_units = [external_only]
        assert window._fire_area_unit_items()[0].external == ("Data/Models/AirCube.BASE",)
        assert window._fire_area_unit_items()[0].vp == 0
    finally:
        _close(app, window)


def test_firing_unit_can_use_explicit_vp_zero():
    from entity_designer.fire_area_units import unit_from_values
    unit = unit_from_values(64, {"name": "Quadda", "weapon": "64",
                                 "vp_normal": "0"}, 64)
    assert unit is not None and unit.vp == 0 and unit.vp_zero_valid
    assert unit_from_values(64, {"weapon": "64"}, 64) is None


def test_simulation_fires_the_weapon_from_the_muzzle():
    from entity_designer import destruction_fx as fx

    unit = fx.UnitPhases(weapon=True, normal=fx.VisualRef(vp=5))
    shot = ((0.0, -80.0, 18.0), (0.0, 0.0, 1018.0))
    simulation = fx.PreviewSimulation(
        fx.FxDocument(), fx.CONTEXT_WEAPON, fx.WEAPON_HIT_GROUND, unit=unit, shot=shot)
    start = next(i for i in simulation.items_at(0.0) if i.kind == "unit")
    assert start.position == shot[0]
    last = simulation.duration - 1.0
    near_end = [i for i in simulation.items_at(last) if i.kind == "unit"]
    assert near_end and near_end[0].position[2] > 900.0
    # Without a shot the weapon still falls straight onto its target.
    fall = fx.PreviewSimulation(fx.FxDocument(), fx.CONTEXT_WEAPON, fx.WEAPON_HIT_GROUND, unit=unit)
    assert next(i for i in fall.items_at(0.0) if i.kind == "unit").position[2] == 0.0


def test_the_shot_only_runs_while_the_tab_is_open():
    from entity_designer.fire_area_units import FiringUnit

    app, window, _pytest = _weapon_window(fa.FireArea(box_forward=(100, 80, 1200)))
    try:
        window._fire_area_units = [FiringUnit(
            5, "Plane", 30, (0.0, -5.0, 18.0), "plane", 10.0, (1, 1, 1), (0, 0, 0))]
        window._fire_area_unit_id = 5
        window._fire_area_reset_height()
        assert window.fx_panel.shot is None
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        launch, target = window.fx_panel.shot
        assert launch == (0.0, -1015.0, 18.0) and target == (0.0, 0.0, 1218.0)
        assert window.viewport._fire_area_muzzle == launch
        assert window._fire_area_unit_items()[0].position == (0.0, -1010.0, 0.0)
        assert window.fire_area_panel.height_slider.maximum() == 5000
        assert window.fire_area_panel.height_value.value() == 1000
        window.fire_area_panel.height_value.setValue(650)
        assert window.fire_area_panel.height_slider.value() == 650
        assert window._fire_area_height == 650.0
        floor = window.viewport._ground_grid_spec()
        window.viewport._scale *= 2.0
        assert window.viewport._ground_grid_spec() == floor
        # The open project is the weapon: its scale must not stretch the vehicle.
        window.project.model_scale_x = 2.0
        window.project.model_scale_z = 2.4
        assert window._fire_area_unit_items()[0].scale == (1.0, 1.0, 1.0)
        # The vehicle's own scale_xyz is the only one applied, through the matrix.
        window._fire_area_units[0] = FiringUnit(
            5, "Plane", 30, (0.0, -5.0, 18.0), "plane", 10.0, (1, 1, 3), (0, 0, 0))
        assert window._fire_area_unit_items()[0].rotation[2][2] == 3.0
        # Choosing "None" in the preview drops the unit and starts the shot at the weapon.
        window._fire_area_unit_chosen(None)
        assert window.fx_panel.shot[0] == (0.0, -1000.0, 0.0)
        assert window._fire_area_unit_items() == []
        window.properties_tabs.setCurrentIndex(window.collision_tab_index)
        assert window.fx_panel.shot is None
    finally:
        _close(app, window)


def test_ground_units_stand_on_the_floor_and_flyers_keep_the_default_height():
    from entity_designer.fire_area_units import FiringUnit

    app, window, _pytest = _weapon_window(fa.FireArea(box_forward=(100, 80, 1200)))
    try:
        tank = FiringUnit(5, "Tank", 30, (0.0, -5.0, 18.0), "tank", 10.0, (1, 1, 1), (0, 0, 0))
        plane = FiringUnit(6, "Plane", 31, (0.0, -5.0, 18.0), "plane", 10.0, (1, 1, 1), (0, 0, 0))
        window._fire_area_units = [tank, plane]
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        window._fire_area_unit_chosen(5)
        assert window._fire_area_height == 0.0
        # Rests on its own ground offset (overeof), not in the air.
        assert window._fire_area_unit_items()[0].position == (0.0, -10.0, 0.0)
        window._fire_area_unit_chosen(6)
        assert window._fire_area_height == 1000.0
        window._fire_area_unit_chosen(None)
        assert window._fire_area_height == 1000.0
    finally:
        _close(app, window)


def test_edits_keep_the_camera_and_a_new_definition_focuses_the_volume():
    app, window, _pytest = _weapon_window(fa.FireArea(cone_forward=(30, 20, 1200)))
    try:
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        viewport = window.viewport
        # Entering the tab frames the unit.
        assert viewport._scale >= 1.0 / 400.0
        moved = {"center": (11.0, 22.0, 33.0), "scale": 0.0123, "zoom": 2.0}
        viewport._center, viewport._scale, viewport._zoom = (
            moved["center"], moved["scale"], moved["zoom"])
        edits = (
            lambda: window._fire_area_value_edited("size0", 44.0),
            lambda: window._fire_area_value_edited("dead_zone", 200.0),
            lambda: window._fire_area_value_edited("height", 300.0),
            lambda: window._fire_area_shape_chosen(fa.BOX_FORWARD),
            lambda: window._fire_area_unit_chosen(None),
            lambda: (window._fire_area_drag_started("depth"),
                     window._fire_area_dragged("depth", 50.0)),
        )
        for edit in edits:
            edit()
            app.processEvents()
            assert (viewport._center, viewport._scale, viewport._zoom) == (
                moved["center"], moved["scale"], moved["zoom"])
        # Opening another weapon asks for a new framing on the volume.
        window._fire_area_load_defaults("", type("Block", (), {
            "start_line": 0, "end_line": 0, "object_id": 1, "kind": "new_weapon"})())
        assert window._fire_area_frame_pending
    finally:
        _close(app, window)


def test_each_volume_keeps_its_edit_and_reset_goes_back_to_the_script():
    app, window, _pytest = _weapon_window(fa.FireArea(cone_below=(30, 20, 1200)))
    try:
        window._fire_area_loaded = window.project.fire_area
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        window._fire_area_value_edited("size0", 0.1)
        window._fire_area_value_edited("size1", 0.1)
        assert window.project.fire_area.cone_below == (0.1, 0.1, 1200.0)
        window._fire_area_shape_chosen(fa.BOX_FORWARD)
        assert window.project.fire_area.authored_shapes() == (fa.BOX_FORWARD,)
        window._fire_area_value_edited("size2", 777.0)
        window._fire_area_shape_chosen(fa.CONE_BELOW)
        assert window.project.fire_area.cone_below == (0.1, 0.1, 1200.0)
        window._fire_area_shape_chosen(fa.BOX_FORWARD)
        assert window.project.fire_area.box_forward[2] == 777.0
        # A volume never edited here comes from the script, else the guide default.
        window._fire_area_shape_chosen(fa.CONE_BELOW)
        window._fire_area_shape_chosen(fa.BOX_BELOW)
        assert window.project.fire_area.box_below == fa.DEFAULT_SIZES[fa.BOX_BELOW]
        # Reset: the shown volume and the remembered ones return to the script sizes.
        window._fire_area_shape_chosen(fa.CONE_BELOW)
        window._fire_area_reset_all()
        assert window.project.fire_area.cone_below == (30.0, 20.0, 1200.0)
        window._fire_area_shape_chosen(fa.BOX_FORWARD)
        assert window.project.fire_area.box_forward == fa.DEFAULT_SIZES[fa.BOX_FORWARD]
        window.undo()
        assert window.project.fire_area.cone_below is not None
    finally:
        _close(app, window)


def test_the_unit_animation_follows_play_and_pause_of_the_shot():
    app, window, _pytest = _weapon_window(fa.FireArea(box_forward=(100, 80, 1200)))
    try:
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        assert not window.play_button.isChecked()
        window.fx_panel.play_button.setChecked(True)
        assert window.play_button.isChecked()
        window.fx_panel.play_button.setChecked(False)
        assert not window.play_button.isChecked()
        # Leaving the tab stops following the shot.
        window.properties_tabs.setCurrentIndex(window.collision_tab_index)
        window.fx_panel.play_button.setChecked(True)
        assert not window.play_button.isChecked()
        window.fx_panel.play_button.setChecked(False)
    finally:
        _close(app, window)


def _unit(**values):
    from entity_designer.fire_area_units import unit_from_values

    base = {"name": "U", "weapon": "9", "vp_normal": "5", "fire_x": "-30"}
    base.update({key: str(value) for key, value in values.items()})
    return unit_from_values(1, base, 9)


def test_muzzle_positions_follow_fire_x_and_its_modes_like_the_engine():
    # Vanilla: one projectile at fire_x, several spread evenly over +-|fire_x|.
    assert _unit().muzzle_xs() == [-30.0] and _unit().x_span == (-30.0, 30.0)
    assert _unit(num_weapons=3).muzzle_xs() == [-30.0, 0.0, 30.0]
    # num_weapons accepts a min_max range (the preview uses the minimum).
    assert len(_unit(num_weapons="2~4").muzzle_xs()) == 2
    # Salve modes: the whole salvo on one side, or half and half with the odd one centred.
    assert _unit(fire_x_mode="salve_sequence", num_weapons=2).muzzle_xs() == [-30.0, -30.0]
    assert _unit(fire_x_mode="salve_mirror", num_weapons=5).muzzle_xs() == [
        -30.0, -30.0, 30.0, 30.0, 0.0]
    # Simple sequence alternates, starting on the opposite side of fire_x.
    assert _unit(fire_x_mode="sequence", num_weapons=2).muzzle_xs() == [30.0, -30.0]
    # Advanced rack: start + slot * step, and the span is the rack itself.
    rack = _unit(fire_x_mode="sequence", fire_x_start=-20, fire_x_step=10,
                 fire_x_slots=3, num_weapons=4)
    assert rack.muzzle_xs() == [-20.0, -10.0, 0.0, -20.0] and rack.x_span == (-20.0, 0.0)
    # An invalid rack falls back to the simple mode, like the engine.
    bad = _unit(fire_x_mode="random", fire_x_start=0, fire_x_step=5, fire_x_slots=0)
    assert bad.rack is None and bad.x_span == (-30.0, 30.0)
    # The second weapon slot reads num_weapons_2.
    second = _unit(weapon=1, weapon_2=9, num_weapons=1, num_weapons_2=3)
    assert len(second.muzzle_xs()) == 3


def test_a_volley_flies_every_projectile_of_the_salvo():
    from entity_designer import destruction_fx as fx

    unit = fx.UnitPhases(weapon=True, normal=fx.VisualRef(vp=5))
    shot = ((-30.0, -80.0, 18.0), (-30.0, 0.0, 1018.0))
    volley = (((30.0, -80.0, 18.0), (30.0, 0.0, 1018.0)),)
    simulation = fx.PreviewSimulation(
        fx.FxDocument(), fx.CONTEXT_WEAPON, fx.WEAPON_HIT_GROUND, unit=unit,
        shot=shot, volley=volley)
    starts = {i.position[0] for i in simulation.items_at(0.0) if i.kind == "unit"}
    assert starts == {-30.0, 30.0}


def test_forward_shot_can_go_to_the_low_or_the_high_zone():
    app, window, _pytest = _weapon_window(
        fa.FireArea(box_forward=(100, 80, 1000), max_inclination=25.0))
    try:
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        launch, low = window._fire_area_shots()[0]
        assert low[1] == 0.0 and window.fire_area_panel.aim_combo.isEnabled()
        window.fire_area_panel.aim_combo.setCurrentIndex(1)
        assert window._fire_area_aim == fa.AIM_HIGH
        launch, high = window._fire_area_shots()[0]
        assert high == (launch[0], launch[1], launch[2] + 1000.0)
        assert window.fx_panel.shot == (launch, high)
        # Below volumes always fall straight down: the choice is disabled.
        window._fire_area_shape_chosen(fa.CONE_BELOW)
        assert not window.fire_area_panel.aim_combo.isEnabled()
        assert window._fire_area_shots()[0][1][1] == 0.0
    finally:
        _close(app, window)


def test_reset_brings_back_every_value_of_the_tab():
    area = fa.FireArea(cone_forward=(30, 20, 1200), dead_zone=100.0, max_inclination=20.0)
    app, window, _pytest = _weapon_window(area)
    try:
        window._fire_area_loaded = area
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        window._fire_area_value_edited("size0", 5.0)
        window._fire_area_value_edited("dead_zone", 350.0)
        window._fire_area_value_edited("max_inclination", 42.3)
        window._fire_area_value_edited("height", 1260.0)
        window._fire_area_aim_chosen(fa.AIM_HIGH)
        window._fire_area_shape_chosen(fa.BOX_FORWARD)
        window._fire_area_reset_all()
        assert window.project.fire_area == area
        assert window._fire_area_aim == fa.AIM_LOW and window._fire_area_height == 1000.0
        window.undo()
        assert window.project.fire_area.box_forward is not None
        # A script without a volume: back to no volume at all, like when it was opened.
        window._fire_area_loaded = fa.FireArea()
        window._fire_area_reset_all()
        assert window.project.fire_area == fa.FireArea()
        assert window.fire_area_panel.reset_button.isEnabled()
    finally:
        _close(app, window)


def test_middle_click_keeps_the_camera_and_double_click_switches_focus():
    from PySide6.QtCore import QPointF, Qt, QEvent
    from PySide6.QtGui import QMouseEvent

    app, window, _pytest = _weapon_window(fa.FireArea(cone_below=(15, 15, 1800)))
    try:
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        viewport = window.viewport
        assert window._fire_area_focus_on_unit
        before = (viewport._center, viewport._scale, viewport._zoom, viewport._pan)

        def middle(kind):
            return QMouseEvent(kind, QPointF(5, 5), QPointF(5, 5), Qt.MouseButton.MiddleButton,
                               Qt.MouseButton.MiddleButton, Qt.KeyboardModifier.NoModifier)

        # A single middle click must not run the viewport's Reset View.
        viewport.mousePressEvent(middle(QEvent.Type.MouseButtonPress))
        assert (viewport._center, viewport._scale, viewport._zoom, viewport._pan) == before
        # Double middle click: Focus Unit -> Focus Volume -> Focus Unit.
        viewport.mouseDoubleClickEvent(middle(QEvent.Type.MouseButtonDblClick))
        assert not window._fire_area_focus_on_unit
        wide = viewport._scale
        viewport.mouseDoubleClickEvent(middle(QEvent.Type.MouseButtonDblClick))
        assert window._fire_area_focus_on_unit and viewport._scale > wide
    finally:
        _close(app, window)


def test_edit_step_does_not_touch_the_3d_grips():
    app, window, _pytest = _weapon_window(fa.FireArea(box_forward=(100, 80, 1200)))
    try:
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        panel = window.fire_area_panel
        panel.step_slider.setValue(25)
        assert panel.size_spins[2].singleStep() == 25
        window._fire_area_drag_started("depth")
        window._fire_area_dragged("depth", 7.0)
        # Dragging a grip in the 3D view keeps its own precision.
        assert window.project.fire_area.box_forward == (100.0, 80.0, 1207.0)
    finally:
        _close(app, window)


def test_labels_of_close_grips_do_not_overlap():
    from PySide6.QtCore import QPointF, QRectF
    from PySide6.QtGui import QImage, QPainter

    app, window, _pytest = _weapon_window(fa.FireArea(cone_forward=(30, 20, 1200)))
    try:
        viewport = window.viewport
        image = QImage(400, 300, QImage.Format.Format_ARGB32)
        painter = QPainter(image)
        handles = [fa.AreaHandle(key, "9999", (0.0, 0.0, 0.0), (1.0, 0.0, 0.0))
                   for key in ("angle_x", "angle_y", "depth", "dead_zone")]
        # Four grips almost on top of each other, as seen from a flat camera angle.
        visible = [(handle, QPointF(200 + index * 4, 150)) for index, handle in enumerate(handles)]
        viewport._fire_area_visible = True
        positions = viewport._fire_area_label_positions(painter, visible)
        metrics = painter.fontMetrics()
        boxes = [QRectF(point.x(), point.y() - metrics.ascent(),
                        metrics.horizontalAdvance(text), metrics.height())
                 for text, point in positions.values()]
        painter.end()
        assert len(boxes) == 4
        assert not any(a.intersects(b) for i, a in enumerate(boxes) for b in boxes[i + 1:])
    finally:
        _close(app, window)


def test_a_file_reload_never_starts_the_animation():
    from PySide6.QtCore import QSignalBlocker
    app, window, _pytest = _weapon_window(fa.FireArea(box_forward=(100, 80, 1200)))
    try:
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        with QSignalBlocker(window.play_button):
            window.play_button.setChecked(False)
        # A reload changes the autoplay key; the play state the user left must stay.
        window._fx_reloading = True
        window._fx_autoplay_key = None
        window._sync_animation_controls()
        assert not window.play_button.isChecked()
        window._fx_reloading = False
        # The reload entry point always clears its flag, even when it stops early.
        window.reload_fx_from_file()
        assert not window._fx_reloading
    finally:
        _close(app, window)


def test_script_reload_outside_fx_merges_unedited_fire_area_values(tmp_path):
    from PySide6.QtTest import QTest
    from entity_designer.script_model import VehicleModelReference

    original = ("new_weapon 7\n    vp_normal = 20\n"
                "    ai_fire_trigger_box_forward_xyz = 100|80|1200\n"
                "    ai_fire_trigger_dead_zone = 100\nend\n")
    path = tmp_path / "Weapons.cfg"
    path.write_text(original, encoding="utf-8")
    area = _read(original)
    app, window, _pytest = _weapon_window(area)
    try:
        block = find_script_blocks(original)[0]
        reference = VehicleModelReference(block=block, vp_normal=20)
        window._active_script_path = path
        window._active_script_id = 7
        window._active_script_kind = "new_weapon"
        window._active_model_reference = reference
        window._load_fx_context(original, block, reference)
        window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
        window._fire_area_value_edited("dead_zone", 150)
        path.write_text(original.replace("100|80|1200", "110|90|1400")
                        .replace("dead_zone = 100", "dead_zone = 200"), encoding="utf-8")
        QTest.qWait(1200)
        assert window.project.fire_area.box_forward == (110, 90, 1400)
        assert window.project.fire_area.dead_zone == 150
        window._fire_area_reset_all()
        assert window.project.fire_area.dead_zone == 200
        assert window.project.fire_area.box_forward == (110, 90, 1400)
    finally:
        _close(app, window)


def test_external_fire_area_update_keeps_unsaved_effect_code(tmp_path):
    from PySide6.QtTest import QTest
    from entity_designer.script_model import VehicleModelReference

    original = ("new_weapon 7\n    vp_normal = 20\n"
                "    ai_fire_trigger_box_forward_xyz = 100|80|1200\n"
                "begin_fx\n    trigger = detonate\n    mode = visual\n"
                "    vp_model = 5\n    duration = 400\nend\nend\n")
    path = tmp_path / "Weapons.cfg"
    path.write_text(original, encoding="utf-8")
    app, window, _pytest = _weapon_window(_read(original))
    try:
        block = find_script_blocks(original)[0]
        reference = VehicleModelReference(block=block, vp_normal=20)
        window._active_script_path = path
        window._active_script_id = 7
        window._active_script_kind = "new_weapon"
        window._active_model_reference = reference
        window._load_fx_context(original, block, reference)
        window.fx_panel.edit_effect_code(0)
        drawer = window.fx_panel.code_drawer
        draft = drawer.code.toPlainText().replace("400", "600")
        drawer.code.setPlainText(draft)
        assert window.fx_panel.has_unsaved_text
        path.write_text(original.replace("100|80|1200", "110|90|1400"), encoding="utf-8")
        QTest.qWait(1200)
        assert window.project.fire_area.box_forward == (110, 90, 1400)
        assert drawer.code.toPlainText() == draft
        assert window.fx_panel.has_unsaved_text
    finally:
        if window.fx_panel.text_session.dirty:
            window.fx_panel.text_session.revert(0)
        _close(app, window)


def test_vehicle_target_capacity_and_all_weapon_slots_are_read():
    from entity_designer.fire_area_units import find_firing_units
    script = ("new_vehicle 171\nmodel = plane\nname = Ying\nvp_normal = 242\n"
              "weapon_3 = 114\nnum_weapons = 4\nnum_weapons_3 = 3\nnum_targets = 2\nend\n")
    units = find_firing_units(114, (), script)
    assert len(units) == 1
    assert units[0].projectiles == 3 and units[0].num_targets == 2


def test_laser_preview_converges_distinct_muzzles_on_one_aim_point():
    from entity_designer.fire_area_units import FiringUnit
    app, window, _pytest = _weapon_window(fa.FireArea(box_forward=(100, 80, 1200)))
    try:
        window._fire_area_weapon_family = "both"
        window._fire_area_units = [FiringUnit(
            171, "Ying", 242, (30, 0, 20), "plane", 7, (1, 1, 1), (0, 0, 0), projectiles=3)]
        window._fire_area_unit_id = 171
        shots = window._fire_area_shots()
        assert len(shots) == 3
        assert len({launch for launch, target in shots}) == 3
        assert len({target for launch, target in shots}) == 1
    finally:
        _close(app, window)


def test_firing_unit_keeps_its_tint_and_spin():
    from entity_designer.fire_area_units import unit_from_values

    values = {"vp_normal": "177", "weapon": "21", "tint": "255|50|50|255",
              "spin_xyz": "0|0|3", "scale_xyz": "1|1|2", "name": "Red_Spore"}
    unit = unit_from_values(188, values, 21)
    assert unit.tint == (255, 50, 50, 255)
    assert unit.spin == (0.0, 0.0, 3.0) and unit.scale == (1.0, 1.0, 2.0)
    # No tint, or a neutral one, leaves the model untinted.
    assert unit_from_values(1, {"vp_normal": "5", "weapon": "21"}, 21).tint is None
    assert unit_from_values(1, {"vp_normal": "5", "weapon": "21",
                                "tint": "255|255|255|255"}, 21).tint is None


def test_gun_and_module_vehicles_edit_turret_limits_in_fire_area_tab(tmp_path):
    from types import SimpleNamespace
    from entity_designer.script_model import (
        VEHICLE,
        _SCRIPT_TAB_GUN,
        apply_editable_overwrite_preview,
        build_editable_overwrite_preview,
        export_collision_text,
        import_turret_limits,
    )

    app, window, _ = _weapon_window(fa.FireArea())
    try:
        for model_cls in ("gun", "module"):
            script_text = (
                f"new_vehicle 103\n"
                f"    model = {model_cls}\n"
                f"    name = Rosenkranz_turret\n"
                f"    gun_side_angle = 3200\n"
                f"    gun_up_angle = 100\n"
                f"    gun_down_angle = 1500\n"
                f"end\n"
            )
            window.game_object_browser.objects = [
                SimpleNamespace(
                    kind="vehicle", object_id=103, effective_text=script_text,
                    body_sources=(), values={"model": model_cls},
                ),
            ]
            window._active_script_id = 103
            window._active_script_kind = "new_vehicle"
            window.project.target_category = VEHICLE
            window.project.gun_points_enabled = False
            window.project.gun_points = []
            window.project.turret_limits = import_turret_limits(script_text)
            window._loaded_turret_limits = {k: v.clone() for k, v in window.project.turret_limits.items()}
            window._tab_reset_baseline = window.project.snapshot()
            window._sync_all()

            assert not window.properties_tabs.isTabEnabled(window.gun_points_tab_index)
            assert window.properties_tabs.isTabEnabled(window.fire_area_tab_index)
            window.properties_tabs.setCurrentIndex(window.fire_area_tab_index)
            window._sync_all()

            assert window.turret_limits_group.parentWidget() is window.fire_area_turret_page
            assert not window.fire_area_turret_page.isHidden()
            assert window.fire_area_panel.isHidden()
            assert window.turret_limit_spins["side"].isEnabled()
            assert window.turret_limit_spins["side"].value() == 3200

            window.turret_limit_spins["side"].setValue(2595)
            window.turret_limit_spins["up"].setValue(214)
            assert window.project.turret_limits[103].dirty
            assert _SCRIPT_TAB_GUN in window._changed_script_tabs()
            assert window._current_tab_has_changes()

            patch = build_editable_overwrite_preview("new_vehicle", 103, window.project, window._changed_script_tabs())
            updated, groups = apply_editable_overwrite_preview(script_text, patch, "new_vehicle", 103)
            assert _SCRIPT_TAB_GUN in groups
            assert "gun_side_angle = 2595" in updated and "gun_up_angle = 214" in updated
            copied = export_collision_text(window.project)
            assert "gun_side_angle = 2595" in copied

            # Switching to a normal tank restores Gun Points and disables Fire Area
            tank_text = "new_vehicle 10\n    model = tank\n    name = Tank\nend\n"
            window.game_object_browser.objects = [
                SimpleNamespace(
                    kind="vehicle", object_id=10, effective_text=tank_text,
                    body_sources=(), values={"model": "tank"},
                ),
            ]
            window._active_script_id = 10
            window.project.target_category = VEHICLE
            window.project.turret_limits = import_turret_limits(tank_text)
            window._loaded_turret_limits = {k: v.clone() for k, v in window.project.turret_limits.items()}
            window._tab_reset_baseline = window.project.snapshot()
            window._sync_all()
            assert window.properties_tabs.isTabEnabled(window.gun_points_tab_index)
            assert not window.properties_tabs.isTabEnabled(window.fire_area_tab_index)
            assert window.turret_limits_group.parentWidget() is window.gun_points_box
    finally:
        _close(app, window)
