"""Turret direction controls shared by the Sector Editor and the Entity Designer."""

from __future__ import annotations

import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import math
from unittest.mock import MagicMock

from PySide6.QtCore import QEvent, QPointF, Qt
from PySide6.QtGui import QMouseEvent
from PySide6.QtWidgets import QApplication

from entity_designer.gun_direction import (
    GUN_DIRECTION_LABELS,
    GUN_DIRECTION_SEQUENCE,
    GunDirectionSlider,
    gun_direction_index,
)
from studio.rendering.direction_handles import (
    aim_direction,
    direction_handle_at,
    direction_handles,
    draw_direction_handles,
    screen_plane_offset,
    step_direction,
)


def _app():
    return QApplication.instance() or QApplication([])


def _click(widget, point, *, move_to=None):
    app = _app()
    events = [(QEvent.Type.MouseButtonPress, point, Qt.MouseButton.LeftButton)]
    if move_to is not None:
        events.append((QEvent.Type.MouseMove, move_to, Qt.MouseButton.LeftButton))
    end = move_to if move_to is not None else point
    events.append((QEvent.Type.MouseButtonRelease, end, Qt.MouseButton.NoButton))
    for kind, pos, buttons in events:
        app.sendEvent(widget, QMouseEvent(
            kind, pos, pos, Qt.MouseButton.LeftButton, buttons, Qt.KeyboardModifier.NoModifier))


def _mid(handle):
    center, tip = handle
    return QPointF((center.x() + tip.x()) * 0.5, (center.y() + tip.y()) * 0.5)


def test_slider_shows_steps_and_emits_xz_pairs():
    _app()
    slider = GunDirectionSlider()
    seen = []
    slider.changed.connect(lambda x, z: seen.append((x, z)))
    slider.set_direction(1.0, 0.0)
    assert slider.value() == 2 and slider.text() == GUN_DIRECTION_LABELS[2]
    assert seen == []
    slider.slider.setValue(5)
    assert seen == [GUN_DIRECTION_SEQUENCE[5]]
    slider.set_direction(0.3, 0.9)
    assert slider.value() == 0 and slider.text() == GUN_DIRECTION_LABELS[0]
    slider.set_direction(0.0, 0.0, 1.0)
    assert slider.text() == "Custom"
    slider.set_direction(0.0, 0.0)
    assert slider.text() == "Unset"
    slider.clear()
    assert slider.text() == "" and slider.value() == 0


def test_slider_press_snaps_custom_direction():
    _app()
    slider = GunDirectionSlider()
    seen = []
    slider.pressed.connect(lambda: seen.append("pressed"))
    slider.changed.connect(lambda x, z: seen.append((x, z)))
    slider.set_direction(0.0, 0.0, -1.0)
    assert slider.text() == "Custom"
    slider.slider.sliderPressed.emit()
    assert seen == ["pressed", GUN_DIRECTION_SEQUENCE[0]]
    seen.clear()
    slider.slider.sliderPressed.emit()
    assert seen == ["pressed"]


def test_handles_geometry_and_hit():
    assert direction_handles(QPointF(0, 0), QPointF(5, 0)) == {}
    handles = direction_handles(QPointF(0, 0), QPointF(100, 0))
    assert set(handles) == {"ccw", "cw"}
    assert direction_handle_at(_mid(handles["ccw"]), handles) == "ccw"
    assert direction_handle_at(_mid(handles["cw"]), handles) == "cw"
    assert direction_handle_at(QPointF(-50, -50), handles) is None
    painter = MagicMock()
    draw_direction_handles(painter, handles, "cw")
    assert painter.drawPolygon.call_count == 2


def test_step_follows_the_clicked_side_on_screen():
    # Screen: +X to the right, +Z up (screen Y down), then a mirrored X camera.
    for x_axis in ((1.0, 0.0), (-1.0, 0.0)):
        z_axis = (0.0, -1.0)
        direction = (0.0, 0.0, 1.0)
        handles = direction_handles(QPointF(0, 0), QPointF(0, -100))
        for side in ("ccw", "cw"):
            turned = step_direction(direction, side, x_axis, z_axis, 45.0)
            center = handles[side][0]
            screen_x = turned[0] * x_axis[0] + turned[2] * z_axis[0]
            # The turned tip moves toward the clicked handle's side of the line.
            assert screen_x * center.x() > 0
            assert math.isclose(math.hypot(turned[0], turned[2]), 1.0, abs_tol=1e-3)


def test_aim_keeps_elevation_and_screen_offset_inverts_projection():
    offset = screen_plane_offset(QPointF(10, 10), QPointF(30, 10), (2.0, 0.0), (0.0, -2.0))
    assert offset == (10.0, 0.0)
    assert screen_plane_offset(QPointF(0, 0), QPointF(1, 1), (1.0, 0.0), (2.0, 0.0)) is None
    aimed = aim_direction((0.0, -0.5, 1.0), 3.0, 0.0)
    assert aimed[2] == 0.0 and aimed[0] > 0
    assert math.isclose(aimed[1], round(-0.5 / math.sqrt(1.25), 3), abs_tol=1e-3)
    assert aim_direction((0, 0, 1), 0.0, 0.0) is None


def test_sector_slider_sets_every_selected_flak_and_keeps_their_y():
    from sector_editor.building_store import BuildingGun, BuildingRecord
    from sector_editor.buildings_editor import BuildingEditorWidget

    _app()
    editor = BuildingEditorWidget()
    assert not hasattr(editor, "flak_dir_btns")
    assert not hasattr(editor, "update_camera_vectors")
    editor.load_record(BuildingRecord(
        id=9, name="Flak_Site", model="power", sec_type=10,
        guns=[BuildingGun(vehicle=65, pos=(0.0, -80.0, 0.0), direction=(0.0, 0.25, 1.0)),
              BuildingGun(vehicle=65, pos=(50.0, -80.0, 0.0), direction=(0.0, -0.5, 1.0))]))
    editor.select_flaks([0, 1], primary=0)
    assert editor.flak_dir_slider.isEnabled()
    assert editor.flak_dir_slider.value() == 0
    editor.flak_dir_slider.slider.setValue(2)
    guns = editor.collect_record().guns
    assert guns[0].direction == (1.0, 0.25, 0.0)
    assert guns[1].direction == (1.0, -0.5, 0.0)
    assert editor.flak_dir[0].value() == 1.0 and editor.flak_dir[2].value() == 0.0
    editor.set_selected_flak_direction(-1.0, 0.25, 0.0)
    assert editor.flak_dir_slider.value() == 6
    editor.close()


def _entity_window():
    from entity_designer import CollisionEditorWindow
    from entity_designer.script_model import GunPoint, VEHICLE

    _app()
    window = CollisionEditorWindow()
    window.project.target_category = VEHICLE
    window.project.gun_points_enabled = True
    window.project.gun_points = [GunPoint(scheme="unit", x=0, y=0, z=0, dir_z=1, gun_type=90, name="Flak")]
    window.properties_tabs.setCurrentIndex(window.gun_points_tab_index)
    window._select_gun_point(0)
    window.resize(1200, 800)
    window.show()
    _app().processEvents()
    viewport = window.viewport
    viewport._ground_alignment_source_loaded = True
    viewport._gun_points_visible = True
    viewport._scale = 0.01  # a fitted vehicle-sized model: the 55-unit arrow stays on screen
    return window, viewport


def _close(window):
    window._modified = False
    window.close()


def test_entity_slider_still_edits_with_one_undo_step():
    window, _viewport = _entity_window()
    try:
        undo_before = len(window._undo)
        slider = window.gun_direction_slider
        slider.slider.sliderPressed.emit()
        slider.slider.setValue(1)
        slider.slider.setValue(2)
        slider.slider.sliderReleased.emit()
        point = window.project.gun_points[0]
        assert (point.dir_x, point.dir_z) == (1.0, 0.0)
        assert len(window._undo) == undo_before + 1
        assert slider.text() == GUN_DIRECTION_LABELS[2]
    finally:
        _close(window)


def test_entity_gun_point_arrows_step_and_drag_with_undo():
    window, viewport = _entity_window()
    try:
        handles = viewport._gun_direction_handles()
        assert set(handles) == {"ccw", "cw"}
        undo_before = len(window._undo)
        _click(viewport, _mid(handles["cw"]))
        point = window.project.gun_points[0]
        first = gun_direction_index(point.dir_x, point.dir_z)
        assert first in (1, 7)
        assert (point.dir_x, point.dir_z) == GUN_DIRECTION_SEQUENCE[first]
        assert len(window._undo) == undo_before + 1

        # Dragging aims the gun at the pointer: here straight along -Z, one undo step.
        handles = viewport._gun_direction_handles()
        origin, x_axis, z_axis = viewport._gun_direction_axes()
        target = QPointF(origin.x() - z_axis[0] * 80.0, origin.y() - z_axis[1] * 80.0)
        _click(viewport, _mid(handles["ccw"]), move_to=target)
        assert (point.dir_x, point.dir_z) == GUN_DIRECTION_SEQUENCE[4]
        assert len(window._undo) == undo_before + 2
        assert window.gun_direction_slider.value() == 4
        assert viewport._gun_direction_side is None
    finally:
        _close(window)


def test_shared_turn_and_aim_land_on_the_eight_script_directions():
    from studio.rendering.turret_mounts import aim_mount, snap_mount_direction, turn_mount

    x_axis, z_axis = (1.0, 0.0), (0.0, -1.0)
    turned = turn_mount((0.0, 0.0, 1.0), "cw", x_axis, z_axis)
    assert (turned[0], turned[2]) in (GUN_DIRECTION_SEQUENCE[1], GUN_DIRECTION_SEQUENCE[7])
    # A free aim between two steps snaps to the nearest one and keeps the vertical part.
    assert aim_mount((0.0, -0.2, 1.0), 10.0, 1.0)[::2] == GUN_DIRECTION_SEQUENCE[2]
    assert snap_mount_direction((0.0, 0.5, 0.0)) is None


def test_entity_gun_point_move_arrows_drag_with_one_undo_step():
    window, viewport = _entity_window()
    try:
        handles = viewport._gun_axis_handles()
        assert set(handles) == {"X", "Y", "Z"}
        point = window.project.gun_points[0]
        start = point.position
        undo_before = len(window._undo)
        center, tip = handles["X"]
        grab = QPointF(center.x() + (tip.x() - center.x()) * 0.8, center.y() + (tip.y() - center.y()) * 0.8)
        _center, vectors = viewport._gun_axis_vectors(viewport._gun_points[0])
        _click(viewport, grab, move_to=QPointF(grab.x() + vectors["X"][0] * 30.0, grab.y() + vectors["X"][1] * 30.0))
        assert abs(point.x - (start[0] + 30.0)) < 0.2
        assert (point.y, point.z) == start[1:]
        assert len(window._undo) == undo_before + 1
        assert viewport._gun_move_press is None
    finally:
        _close(window)


def test_entity_gun_point_menu_duplicates_and_removes_all():
    window, _viewport = _entity_window()
    try:
        count = len(window.project.gun_points)
        window.duplicate_gun_point()
        assert len(window.project.gun_points) == count + 1
        assert window.project.gun_points[-1].x == round(window.project.gun_points[0].x + 60.0, 1)
        window.remove_all_gun_points()
        assert window.project.gun_points == [] and window.project.gun_points_enabled
    finally:
        _close(window)
