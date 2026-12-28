"""Applying the changes of one model state to the others, on the real Flak states."""

from __future__ import annotations

import os
from pathlib import Path
import shutil
from types import SimpleNamespace

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from model_editor.state_discovery import (
    family_key,
    merge_states,
    nearby_models,
    StateCandidate,
    states_by_name,
    state_word,
)
from studio.assets.family import load_asset_family
from studio.exchange.portable import DirectoryIndex
from studio_mcp.loose import LooseModel
from studio_mcp.state_sync import (
    apply_plan,
    build_plan,
    static_faces,
    SyncOptions,
    texture_files,
)


@pytest.fixture
def flak(tmp_path):
    data = Path(os.environ.get("NME_GAME_DATA", ""))
    original = data / "Models/Base/New/Ghorkov/Ghor_Flak"
    if not original.is_dir():
        pytest.skip("Flak reference assets are not installed")
    shutil.copytree(original, tmp_path / "Ghor_Flak")
    for extra in (tmp_path / "Ghor_Flak").glob("Ghor_Flak_Genesis*"):
        extra.unlink()
    return tmp_path / "Ghor_Flak"


def load(folder, state):
    DirectoryIndex.clear_cache()
    family = load_asset_family(folder / f"Ghor_Flak_{state}.BASE")
    return family, family.root_object


def uv_at_positions(obj, poly_id):
    block = next(b for b in obj.base_object.ades for e in b.atts if e.poly_id == poly_id)
    index = [e.poly_id for e in block.atts].index(poly_id)
    corners = obj.skeleton.polygons[poly_id]
    return {tuple(round(v, 2) for v in obj.skeleton.points[c]): tuple(uv)
            for c, uv in zip(corners, block.olpl[index])}


def test_state_names_are_recognised():
    assert state_word("Ghor_Flak_Fire") == "Fire"
    assert state_word("ALPHA_VP_NOCTU_GENESIS") == "Genesis"
    assert state_word("Firewall_Normal") == "Normal"
    assert state_word("Ghor_Flak") == ""
    assert family_key("Ghor_Flak_Fire") == family_key("ghor_flak_NORMAL")
    assert family_key("Ghor_Bunker_Fire") != family_key("Ghor_Flak_Fire")


def test_shared_animated_faces_copy_points_without_copying_the_animation():
    polygons = [[0, 1, 2], [3, 4, 5], [6, 7, 8]]
    points = [(x, y, 0) for x in (0, 10, 20) for y in range(3)]
    points[2] = (1, 0, 0)
    points[5] = (11, 0, 0)
    points[8] = (21, 0, 0)

    def model(vertices, last_animation):
        blocks = []
        for poly_id, name in enumerate(("HULL.ILBM", "REACTOR.ANM", last_animation)):
            animated = poly_id != 0
            blocks.append(SimpleNamespace(
                class_id="area.class" if animated else "amesh.class",
                uses_atts_only_mapping=animated, ade_flags=0, polflags=0,
                texture=SimpleNamespace(name=name, kind="bmpanim" if animated else "ilbm",
                                        anim_type=None),
                tracy_texture=None,
                atts=[SimpleNamespace(poly_id=poly_id, color_val=0, shade_val=0,
                                      tracy_val=0, pad=0)],
                olpl=[] if animated else [[(0, 0), (0, 1), (1, 0)]],
            ))
        return SimpleNamespace(
            skeleton=SimpleNamespace(points=vertices, polygons=polygons, parsed_polygon_count=3),
            base_object=SimpleNamespace(ades=blocks),
        )

    moved = list(points)
    moved[5] = (11, 0, 7)
    moved[8] = (21, 0, 7)
    destination = model(points, "FIRE.ANM")
    plan = build_plan(model(moved, "NORMAL.ANM"), destination)
    assert plan.moved_points == {5: moved[5]}
    assert plan.counts(SyncOptions(state_faces=True, state_textures=True)) == {
        "textures": 0, "points": 1, "added": 0, "removed": 0,
    }


def test_the_folder_finds_the_other_state_without_any_script(flak):
    found = states_by_name(flak / "Ghor_Flak_Fire.BASE")
    assert [candidate.label for candidate in found] == ["Normal"]
    assert found[0].writable


def test_a_state_found_twice_is_one_row_with_both_sources(tmp_path):
    path = tmp_path / "Model_Fire.BASE"
    merged = merge_states([StateCandidate("Fire", path, found_by=["Folder"])],
                          [StateCandidate("Fire — VP", path, found_by=["Entity List"])])
    assert len(merged) == 1
    assert merged[0].found_by == ["Folder", "Entity List"]


def test_archive_objects_match_the_script_names_with_or_without_the_base_suffix(tmp_path):
    """Scripts say 'VP_BRGR2.base', the objects inside SET.BAS are called 'VP_BRGR2'."""
    archive = tmp_path / "SET.BAS"
    merged = merge_states([StateCandidate("Fire", archive, "VPfBRGR2", ["Bas Manager"])],
                          [StateCandidate("Fire — VP 7", archive, "VPfBRGR2.base", ["Entity List"])])
    assert len(merged) == 1
    assert merged[0].found_by == ["Bas Manager", "Entity List"]


def test_a_model_without_state_names_still_finds_its_neighbours(flak):
    found = nearby_models(flak / "Ghor_Flak_Fire.BASE", set())
    assert [path.name for path in found] == ["Ghor_Flak_Normal.BASE"]


def test_most_of_the_real_states_pair_up_and_nothing_changes_on_identical_files(flak):
    _, fire = load(flak, "Fire")
    _, normal = load(flak, "Normal")
    plan = build_plan(fire, normal)
    assert plan.match_share > 0.5
    assert not plan.moved_points
    _, again = load(flak, "Fire")
    same = build_plan(fire, again, again)
    assert same.match_share == 1.0
    assert not same.has_work(SyncOptions(state_faces=True))


def test_texture_and_uv_follow_the_corner_even_with_reordered_faces(flak):
    fire_family, fire = load(flak, "Fire")
    normal_family, normal = load(flak, "Normal")
    plan = build_plan(fire, normal, load(flak, "Fire")[1])
    link = plan.links[0]
    source_face = plan.source_faces[link.source]
    block = fire.base_object.ades[source_face.block_index]
    block.olpl[source_face.atts_index] = [
        (10 + 7 * k, 20 + 5 * k) for k in range(len(source_face.corners))]
    expected = uv_at_positions(fire, link.source)
    untouched = plan.links[1].target
    before = uv_at_positions(normal, untouched)

    plan = build_plan(fire, normal, load(flak, "Fire")[1])
    assert [change.source for change in plan.material_changes] == [link.source]
    lm = LooseModel.from_family(normal_family, normal)
    apply_plan(lm, plan, fire_family, fire)
    assert lm.commit("test")["written"]

    _, saved = load(flak, "Normal")
    assert uv_at_positions(saved, link.target) == expected
    assert uv_at_positions(saved, untouched) == before


def test_a_moved_vertex_is_followed_and_keeps_faces_welded(flak):
    fire_family, fire = load(flak, "Fire")
    normal_family, normal = load(flak, "Normal")
    saved_fire = load(flak, "Fire")[1]
    link = build_plan(fire, normal).links[0]
    corner = fire.skeleton.polygons[link.source][0]
    x, y, z = fire.skeleton.points[corner]
    fire.skeleton.points[corner] = (x + 13.0, y - 7.0, z)

    plan = build_plan(fire, normal, saved_fire)
    assert plan.moved_points
    assert not plan.added_faces, "a moved vertex must not look like new faces"
    lm = LooseModel.from_family(normal_family, normal)
    apply_plan(lm, plan, fire_family, fire)
    assert lm.commit("test")["written"]
    _, saved = load(flak, "Normal")
    positions = {tuple(round(v, 2) for v in point) for point in saved.skeleton.points}
    assert (round(x + 13.0, 2), round(y - 7.0, 2), round(z, 2)) in positions
    assert (round(x, 2), round(y, 2), round(z, 2)) not in positions


def test_added_faces_are_copied_but_state_only_faces_stay_home(flak):
    fire_family, fire = load(flak, "Fire")
    normal_family, normal = load(flak, "Normal")
    saved_fire = load(flak, "Fire")[1]
    lm_source = LooseModel.from_family(fire_family, fire)
    block, _ = lm_source.polygon_slot(next(iter(static_faces(fire))))
    a = lm_source.append_point((500.0, 0.0, 0.0))
    b = lm_source.append_point((510.0, 0.0, 0.0))
    c = lm_source.append_point((500.0, 0.0, 10.0))
    new_face = lm_source.append_polygon([a, b, c], block, (0, 0, 0, 0), [(1, 1), (9, 1), (1, 9)])

    plan = build_plan(fire, normal, saved_fire)
    assert plan.added_faces == [new_face]
    faces_before = len(normal.skeleton.polygons)
    lm = LooseModel.from_family(normal_family, normal)
    apply_plan(lm, plan, fire_family, fire)
    assert lm.commit("test")["written"]
    _, saved = load(flak, "Normal")
    assert len(saved.skeleton.polygons) == faces_before + 1


def test_deleted_faces_leave_the_other_state_too(flak):
    fire_family, fire = load(flak, "Fire")
    normal_family, normal = load(flak, "Normal")
    saved_fire = load(flak, "Fire")[1]
    victim = build_plan(fire, normal).links[0]
    lm_source = LooseModel.from_family(fire_family, fire)
    lm_source.delete_polygons([victim.source])

    plan = build_plan(fire, normal, saved_fire)
    assert plan.deleted_faces == [victim.target]
    faces_before = len(normal.skeleton.polygons)
    lm = LooseModel.from_family(normal_family, normal)
    apply_plan(lm, plan, fire_family, fire)
    assert lm.commit("test")["written"]
    _, saved = load(flak, "Normal")
    assert len(saved.skeleton.polygons) == faces_before - 1


def test_options_decide_what_travels(flak):
    fire_family, fire = load(flak, "Fire")
    normal_family, normal = load(flak, "Normal")
    saved_fire = load(flak, "Fire")[1]
    link = build_plan(fire, normal).links[0]
    corner = fire.skeleton.polygons[link.source][0]
    x, y, z = fire.skeleton.points[corner]
    fire.skeleton.points[corner] = (x + 3.0, y, z)
    plan = build_plan(fire, normal, saved_fire)
    options = SyncOptions(shape=False)
    assert plan.counts(options)["points"] == 0
    before = list(normal.skeleton.points)
    apply_plan(LooseModel.from_family(normal_family, normal), plan, fire_family, fire, options)
    assert normal.skeleton.points == before


def test_a_texture_the_destination_cannot_find_is_copied_beside_it(flak):
    fire_family, fire = load(flak, "Fire")
    normal_family, normal = load(flak, "Normal")
    plan = build_plan(fire, normal)
    if not plan.state_faces:
        pytest.skip("this Fire state has no extra static faces")
    lm = LooseModel.from_family(normal_family, normal)
    lm.family.search_roots = []
    lm.family.setbas_archive = None
    files = texture_files(lm, plan, fire_family, fire, SyncOptions(state_faces=True))
    assert all(data for data in files.values())


def test_the_dialog_previews_in_memory_and_writes_only_ticked_states(flak):
    from unittest.mock import patch
    from PySide6.QtCore import Qt
    from PySide6.QtWidgets import QApplication, QMainWindow
    from model_editor.state_sync_dialog import StateSyncDialog

    app = QApplication.instance() or QApplication([])
    family, fire = load(flak, "Fire")
    link = build_plan(fire, load(flak, "Normal")[1]).links[0]
    face = static_faces(fire)[link.source]
    block = fire.base_object.ades[face.block_index]
    block.olpl[face.atts_index] = [(9 + k, 9 + 2 * k) for k in range(len(face.corners))]
    normal_path = flak / "Ghor_Flak_Normal.BASE"
    disk_before = normal_path.read_bytes()

    window = QMainWindow()
    window._family = family
    window._owner_to_obj = {fire.owner_path: fire}
    window._selected_owner = fire.owner_path
    window._workbench_obj = fire
    window._extra_roots = []
    window._setbas = None
    before = list(fire.skeleton.points)
    offset = (10.0, -4.0, 2.0)
    fire.skeleton.points[:] = [
        tuple(a + b for a, b in zip(point, offset)) for point in before]
    window._pending_origin_deltas = {fire.owner_path: offset}
    normal_before = list(load(flak, "Normal")[1].skeleton.points)
    with patch("model_editor.state_sync_dialog.discover_states",
               lambda *a: states_by_name(flak / "Ghor_Flak_Fire.BASE")):
        dialog = StateSyncDialog(window)
    assert dialog.states.topLevelItemCount() == 1
    item = dialog.states.topLevelItem(0)
    assert item.text(1) == "1 material edits"
    assert not hasattr(dialog, "origin_check")
    assert dialog._current_slot().fam_obj.skeleton.points == normal_before
    assert not dialog.apply_button.isEnabled()
    assert normal_path.read_bytes() == disk_before, "a preview must not write"
    slot = dialog._current_slot()
    dialog.original_button.click()
    assert all(group.block is block for group, block in
               zip(slot.fam_obj.materials, slot.fam_obj.base_object.ades))
    dialog.result_button.click()
    assert "After" in dialog.preview_status.text()

    wait_path = flak / "Ghor_Flak_Wait.BASE"
    wait_path.write_bytes(disk_before)
    other = dialog._add_slot(StateCandidate("Wait", wait_path))
    dialog.textures_check.setChecked(False)
    dialog.states.setCurrentItem(other)
    assert dialog.textures_check.isChecked()
    dialog.states.setCurrentItem(item)
    assert not dialog.textures_check.isChecked()
    dialog.textures_check.setChecked(True)

    with patch("model_editor.state_sync_dialog.os.access", return_value=False):
        dialog._refresh_rows()
        assert item.text(1) == "Files are read-only"
        assert not item.flags() & Qt.ItemFlag.ItemIsUserCheckable
    dialog._refresh_rows()
    item.setCheckState(0, Qt.CheckState.Checked)
    assert dialog.apply_button.isEnabled()
    dialog._apply()
    assert normal_path.read_bytes() != disk_before
    assert wait_path.read_bytes() == disk_before
    normal_after = load(flak, "Normal")[1].skeleton.points
    assert normal_after == normal_before
    dialog.preview.clear()
    dialog.close()


@pytest.mark.parametrize("selection_only", [False, True])
def test_overwrite_keeps_saved_origins_independent(flak, monkeypatch, selection_only):
    from PySide6.QtWidgets import QApplication, QMessageBox
    from model_editor.window import ModelEditorWindow
    from studio.formats.setbas import read_setbas
    from studio.formats.sklt import parse_sklt_file

    app = QApplication.instance() or QApplication([])
    source = flak / "Ghor_Flak_Fire.BASE"
    nested = flak / "Variants" / "Level" / "Normal"
    nested.mkdir(parents=True)
    target = nested / "Ghor_Flak_Normal.BASE"
    source_sklt = load(flak, "Normal")[1].skeleton_ref.path
    (flak / target.name).rename(target)
    sklt = nested / source_sklt.name
    source_sklt.rename(sklt)
    before = parse_sklt_file(sklt)
    base_before = target.read_bytes()
    skeleton_before = sklt.read_bytes()
    window = ModelEditorWindow()
    try:
        archive = Path(os.environ["NME_GAME_DATA"]) / "Sets/Set1/Objects/Set.BAS"
        window._setbas = read_setbas(archive)
        window.open_base(source, confirm_discard=False)
        window.edit_toggle_action.setChecked(True)
        assert window.viewport.enter_edit_mode("root")
        session = window.viewport.edit_session
        index = next(i for i, p in enumerate(session.model.points) if any(p))

        if selection_only:
            window.viewport.select_edit_vertices([index])
            window._set_selection_as_origin()
            assert session.model.points[index] == (0.0, 0.0, 0.0)
        else:
            window._set_origin_to_model_center()
        expected = list(session.model.points)
        assert window._pending_origin_deltas
        monkeypatch.setattr(QMessageBox, "question", lambda *args: QMessageBox.StandardButton.Yes)
        monkeypatch.setattr(QMessageBox, "critical", lambda *args: pytest.fail(args[2]))
        window._overwrite_model()
        assert target.read_bytes() == base_before
        assert sklt.read_bytes() == skeleton_before
        assert parse_sklt_file(sklt).points == before.points
        assert not window._pending_origin_deltas
        source_sklt = window._family.root_object.skeleton_ref.path
        source_bytes = source_sklt.read_bytes()
        window.open_base(target, confirm_discard=False)
        window.edit_toggle_action.setChecked(True)
        assert window.viewport.enter_edit_mode("root")
        window._set_origin_to_model_center()
        window._overwrite_model()
        assert source_sklt.read_bytes() == source_bytes
        window.open_base(source, confirm_discard=False)
        for actual, saved in zip(window._family.root_object.skeleton.points, expected, strict=True):
            assert actual == pytest.approx(saved, abs=1e-5)
    finally:
        window._geom_dirty.clear()
        window.close()


def test_the_mcp_copies_from_another_state(flak, monkeypatch):
    monkeypatch.setenv("ONUA_MCP_WRITE_ROOTS", str(flak))
    from studio_mcp import edit

    fire = flak / "Ghor_Flak_Fire.BASE"
    normal = flak / "Ghor_Flak_Normal.BASE"
    # Guarantee a real UV/texture diff between Fire and Normal regardless of live Data state.
    edit.run(str(fire), [{"op": "set_uvs", "select": "all", "mode": "adjust", "offset": [10, 0]}], "seed uv diff")
    before = normal.read_bytes()
    result = edit.run(str(normal), [{"op": "copy_from_state", "source": str(fire)}], "test")
    assert result["results"][0]["match"] > 0.5
    assert result["results"][0]["textures"]
    assert normal.read_bytes() != before


def test_a_genesis_takes_the_whole_shape_of_the_source_and_stays_a_genesis(tmp_path):
    from unittest.mock import patch
    from PySide6.QtCore import Qt
    from PySide6.QtWidgets import QApplication, QMainWindow
    from model_editor.state_sync_dialog import StateSyncDialog

    app = QApplication.instance() or QApplication([])
    data = Path(os.environ.get("NME_GAME_DATA", ""))
    original = data / "Models/Base/New/Ghorkov/Ghor_Radar"
    if not original.is_dir():
        pytest.skip("Radar reference assets are not installed")
    folder = shutil.copytree(original, tmp_path / "Radar")
    DirectoryIndex.clear_cache()
    normal = load_asset_family(folder / "Ghor_Radar_Normal.BASE")
    source = normal.root_object
    source.skeleton.points[0] = (500.0, 0.0, 0.0)   # the person reshaped the model
    path = folder / "Ghor_Radar_Genesis.BASE"
    window = QMainWindow()
    window._family = normal
    window._owner_to_obj = {source.owner_path: source}
    window._selected_owner = source.owner_path
    window._workbench_obj = source
    window._extra_roots = []
    window._setbas = None
    with patch("model_editor.state_sync_dialog.discover_states",
               return_value=[StateCandidate("Genesis", path)]):
        dialog = StateSyncDialog(window)
    item = dialog.states.currentItem()
    assert item.text(1) == "Shared skeleton"
    assert not item.flags() & Qt.ItemFlag.ItemIsUserCheckable
    target = dialog._current_slot().fam_obj
    old_reference = target.base_object.skeleton_name
    old_skeleton = Path(target.skeleton_ref.path)
    new_name = "_" + old_skeleton.name[1:]
    (old_skeleton.parent / new_name).write_bytes(old_skeleton.read_bytes())
    old_filename = old_reference.replace("\\", "/").rsplit("/", 1)[-1]
    new_reference = old_reference[:-len(old_filename)] + new_name
    path.write_bytes(path.read_bytes().replace(
        old_reference.encode("latin-1"), new_reference.encode("latin-1"), 1))
    dialog.close()
    DirectoryIndex.clear_cache()
    with patch("model_editor.state_sync_dialog.discover_states",
               return_value=[StateCandidate("Genesis", path)]):
        dialog = StateSyncDialog(window)
    item = dialog.states.currentItem()
    assert item.text(1) == "Rebuild Genesis shape"
    dialog.original_button.click()
    assert dialog._current_slot().fam_obj.skeleton.points[0] != (500.0, 0.0, 0.0)
    dialog.result_button.click()
    assert dialog._current_slot().fam_obj.skeleton.points[0] == (500.0, 0.0, 0.0)
    item.setCheckState(0, Qt.CheckState.Checked)
    assert dialog.apply_button.isEnabled()
    dialog._apply()
    dialog.preview.clear()
    dialog.close()
    DirectoryIndex.clear_cache()
    saved = load_asset_family(path).root_object
    assert saved.skeleton.polygons == source.skeleton.polygons
    assert saved.skeleton.points[0] == pytest.approx((500.0, 0.0, 0.0))
    blocks = [b for b in saved.base_object.ades if (b.class_id or "").casefold() == "area.class"]
    assert len(blocks) == len(source.skeleton.polygons)    # one Genesis face per polygon
