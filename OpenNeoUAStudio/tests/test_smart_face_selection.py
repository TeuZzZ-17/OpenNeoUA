"""Textured back-face selection and face-scoped VANM speed edits."""

import os
from pathlib import Path
from unittest.mock import patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest
from PySide6.QtCore import Qt
from PySide6.QtTest import QTest
from PySide6.QtWidgets import QApplication, QMessageBox

from studio.assets.family import load_asset_family
from studio.assets.mapping import MappingIndex
from studio.exchange.portable import ResolvedFile
from studio.formats.animation import export_anm_bytes, parse_anm_file
from studio.formats.base_format import parse_base_file
from studio.rendering.geometry import (
    append_fx_element_clipboard, build_fx_element_clipboard, detect_fx_elements,
)
from studio.workbench.window import AssemblyWindow
from tests.test_fx_clipboard_v3 import _writable_family


DATA = Path(__file__).resolve().parents[2] / "Data"
CRUSHER = (DATA / "Models/Base/Original_Refined/Mykonian/Crusher/Crusher_Normal_Fire"
           / "VP_MMYKO_NORMAL.BASE")
SETBAS = DATA / "Sets/Set1/Objects/Set.BAS"


@pytest.fixture
def editor():
    app = QApplication.instance() or QApplication([])
    window = AssemblyWindow()
    yield window
    window.close()
    app.processEvents()


def open_model(editor, family):
    editor._set_family(family)
    editor._show_model_editor()


def duration(family, poly_id):
    ref, = MappingIndex(family.root_object).refs[poly_id]
    return round(family.animations[ref.block.texture.name].frames[0].duration_ms)


def test_typed_speed_updates_running_viewport_after_rebinding(editor, tmp_path):
    family, obj = _writable_family(tmp_path, "FX2", vanm=True)
    family.animation_refs["GLOW.ANM"] = ResolvedFile(
        logical_name="GLOW.ANM", status="found", path=tmp_path / "GLOW.ANM")
    open_model(editor, family)
    editor._on_polygon_picked(0)
    editor.play_button.setChecked(True)
    view = editor.viewport
    view.set_animation_speed(1.0)
    speed = editor.uv_speed_spin.lineEdit()

    def type_duration(milliseconds):
        speed.selectAll()
        QTest.keyClicks(speed, str(milliseconds))
        QTest.keyClick(speed, Qt.Key.Key_Return)

    def advance(milliseconds):
        now = view._anim_last_time + milliseconds / 1000
        with patch("studio.rendering.asset_viewport_view.time.perf_counter", return_value=now):
            view._advance_animation()
        return view.current_animation_index("root", 0)

    type_duration(9000)
    assert duration(family, 0) == 9000
    assert view._anim_timer.isActive()
    assert advance(400) == 0
    assert advance(9000) == 1

    type_duration(9)
    assert duration(family, 0) == 9
    assert view._anim_timer.isActive()
    assert advance(11) == 1
    assert obj.base_object.ades[0].texture.name != "GLOW.ANM"


def test_static_face_selects_near_back_but_ctrl_leaves_one_face(editor, tmp_path):
    family, obj = _writable_family(tmp_path, "STONE", bilateral=True)
    model = obj.skeleton
    model.points[:] = [(40 * x, 40 * y, 40 * z) for x, y, z in model.points]
    model.points.extend((x + 1.6, y, z) for x, y, z in model.points[:4])
    model.polygons[1] = [7, 6, 5, 4]
    obj.base_object.transform.scale = (1.0, 1.0, 1.0)
    open_model(editor, family)
    editor.show()
    editor.viewport._scale = 1.0
    QTest.qWait(100)
    editor.viewport.repaint()
    hit = editor.viewport._pick_shapes[0]
    point = hit.polygon.boundingRect().center().toPoint()
    front = hit.face.poly_id
    back = 1 - front
    QTest.mouseClick(editor.viewport, Qt.MouseButton.LeftButton, pos=point)
    assert editor._selected_polys == {0, 1}
    assert editor.viewport._nearest_edit_vertex(point) is None
    QTest.qWait(QApplication.doubleClickInterval() + 10)
    QTest.mouseClick(editor.viewport, Qt.MouseButton.LeftButton, Qt.KeyboardModifier.ControlModifier, point)
    assert editor._resolved_geometry_polys() == {back}
    assert len(editor._uv_contexts) == 1
    QTest.qWait(QApplication.doubleClickInterval() + 10)
    QTest.mouseClick(editor.viewport, Qt.MouseButton.LeftButton, Qt.KeyboardModifier.ControlModifier, point)
    assert editor._resolved_geometry_polys() == {0, 1}


def test_shared_amesh_speed_creates_native_variant_and_preserves_source(editor, tmp_path):
    family, obj = _writable_family(tmp_path, "FX2", vanm=True, bilateral=True)
    original_anm = tmp_path / "GLOW.ANM"
    original_bytes = export_anm_bytes(family.animations[original_anm.name])
    original_anm.write_bytes(original_bytes)
    family.animation_refs[original_anm.name] = ResolvedFile(
        logical_name=original_anm.name, status="found", path=original_anm)
    original_duration = duration(family, 0)
    element, = detect_fx_elements(obj, family.animations)
    clipboard = build_fx_element_clipboard(obj, element, family.animations)
    append_fx_element_clipboard(obj, clipboard, (12, 0, 0), family.animations)
    open_model(editor, family)
    editor._on_polygon_picked(0)
    assert editor._selected_polys == {0, 1}
    editor.uv_speed_spin.setValue(170)
    assert [duration(family, i) for i in range(4)] == [170, 170] + [original_duration] * 2, (
        editor.statusBar().currentMessage(), editor.uv_speed_spin.isEnabled(), editor._uv_speed_targets())
    editor._on_polygon_picked(0, additive=True)
    editor.uv_speed_spin.setValue(220)
    assert [duration(family, i) for i in range(4)] == [170, 220] + [original_duration] * 2
    editor._undo_edit()
    assert [duration(family, i) for i in (0, 1)] == [170, 170]
    editor._redo_edit()
    assert [duration(family, i) for i in (0, 1)] == [170, 220]

    saved_base = tmp_path / "saved" / "FXTEST.BASE"
    with patch.object(QMessageBox, "critical", side_effect=lambda *args: pytest.fail(str(args[1:]))):
        assert editor._write_model_files(
            "root", family, obj, saved_base.with_suffix(".SKLT"), saved_base, ask_replace=False)
    assert original_anm.read_bytes() == original_bytes
    original = parse_anm_file(original_anm)
    time_offset = original.texcoord_offsets[-1] + 2 * len(original.texcoord_groups[-1]) + 2
    time_bytes = {time_offset + frame * 8 + byte
                  for frame in range(len(original.frames)) for byte in range(4)}
    saved = parse_base_file(saved_base)
    actual = {}
    for block in saved.root.ades:
        anm = parse_anm_file(saved_base.parent / block.texture.name)
        assert anm.has_form == original.has_form
        assert anm.bitmap_names == original.bitmap_names
        assert anm.texcoord_groups == original.texcoord_groups
        assert len(anm.original_data) == len(original_bytes)
        assert all(index in time_bytes for index, (before, after) in
                   enumerate(zip(original_bytes, anm.original_data)) if before != after)
        for entry in block.atts:
            actual[entry.poly_id] = round(anm.frames[0].duration_ms)
    assert actual == {0: 170, 1: 220, 2: original_duration, 3: original_duration}


@pytest.mark.skipif(not CRUSHER.is_file() or not SETBAS.is_file(), reason="local Crusher model required")
def test_local_crusher_selects_18_and_20_without_retiming_other_segments(editor):
    family = load_asset_family(CRUSHER, setbas=SETBAS, active_set=1)
    open_model(editor, family)
    editor._on_polygon_picked(18)
    assert editor._selected_polys == {18, 20}
    untouched = {i: duration(family, i) for i in (12, 15, 19, 21)}
    editor.uv_speed_spin.setValue(150)
    assert [duration(family, i) for i in (18, 20)] == [150, 150]
    assert {i: duration(family, i) for i in untouched} == untouched
