"""Genesis conversion, native serialization, and editor history contracts."""

import copy
import hashlib
import os
from pathlib import Path
import tempfile
from unittest.mock import patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication, QMenu, QTreeWidgetItem
from PySide6.QtCore import Qt
import pytest

from studio.formats.animation import export_anm_bytes, parse_anm_bytes
from studio.assets.family import AssetFamily, FamilyObject
from studio.assets.mapping import MappingEditError
from studio.formats.base_format import BaseObject
from studio.workbench.window import _BAS_KIND_ROLE, AssemblyWindow
from model_editor.genesis_generator import generate_genesis
from model_editor import genesis_reference
from model_editor.window import ModelEditorWindow
from studio.formats.sklt import create_minimal_sklt_model


def model():
    skeleton = create_minimal_sklt_model()
    skeleton.points = [(0., 0., 0.), (2., 0., 0.), (2., 2., 0.),
                       (1., 3., 0.), (0., 2., 0.)]
    skeleton.polygons = [[0, 1, 4], [0, 1, 2, 4], [0, 1, 2, 3, 4]]
    skeleton.parsed_polygon_count = 3
    obj = FamilyObject(BaseObject(), skeleton=skeleton)
    return AssetFamily(root_object=obj), obj


def test_conversion_keeps_geometry_and_uses_reference_timeline():
    family, obj = model()
    geometry = copy.deepcopy((obj.skeleton.points, obj.skeleton.polygons))
    generate_genesis(family, obj)
    assert (obj.skeleton.points, obj.skeleton.polygons) == geometry
    assert [b.ade_poly_id for b in obj.base_object.ades] == [0, 1, 2]
    assert all(b.polflags == 0x8a and b.texture.anim_type == 0
               for b in obj.base_object.ades)
    for block in obj.base_object.ades:
        animation = family.animations[block.texture.name]
        parsed = parse_anm_bytes(export_anm_bytes(animation))
        assert [f.frame_time for f in parsed.frames] == [80] * 5
        assert all(len(uvs) == len(obj.skeleton.polygons[block.ade_poly_id])
                   for uvs in parsed.texcoord_groups)
        assert parsed.bitmap_names == ["FX2.ILBM"]
    assert family.textures["FX2.ILBM"].has_body


def test_quad_animation_does_not_embed_removed_asset():
    family, obj = model()
    generate_genesis(family, obj)
    block = obj.base_object.ades[1]
    data = export_anm_bytes(family.animations[block.texture.name])
    assert hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest() != "1605d43c99eca1582ce37eac324827bebe44b175"
    assert not hasattr(genesis_reference, "QUAD_ANIMATION")


def test_shared_animation_collision_gets_new_name_without_overwrite():
    family, obj = model()
    original = parse_anm_bytes(genesis_reference.TRIANGLE_ANIMATION, "GENES3-1.ANM")
    original.texcoord_groups[0][0] = (0, 0)
    family.animations["GENES3-1.ANM"] = original
    generate_genesis(family, obj)
    assert family.animations["GENES3-1.ANM"] is original
    assert original.texcoord_groups[0][0] == (0, 0)
    assert obj.base_object.ades[0].texture.name != "GENES3-1.ANM"


def test_invalid_polygon_refuses_before_resources_or_materials_change():
    family, obj = model()
    obj.skeleton.polygons[1][0] = 900
    with pytest.raises(MappingEditError, match="invalid vertex"):
        generate_genesis(family, obj)
    assert not family.animations and not family.textures
    assert not obj.base_object.ades


def test_existing_fx_atlas_case_is_kept_and_animation_exports_that_name():
    from studio.formats.images import parse_ilbm_bytes
    family, obj = model()
    atlas = parse_ilbm_bytes(genesis_reference.synthetic_fx_texture())
    family.textures["fx2.ilbm"] = atlas
    generate_genesis(family, obj)
    assert list(family.textures) == ["fx2.ilbm"]
    assert family.textures["fx2.ilbm"] is atlas
    for animation in family.animations.values():
        assert parse_anm_bytes(export_anm_bytes(animation)).bitmap_names == ["fx2.ilbm"]


def test_loose_fx_extension_alias_is_resolved_through_family_loader(tmp_path):
    family, obj = model()
    atlas = tmp_path / "FX2.ILB"
    atlas.write_bytes(genesis_reference.synthetic_fx_texture())
    family.search_roots = [str(tmp_path)]
    generate_genesis(family, obj)
    assert family.texture_refs["FX2.ILBM"].path == atlas


def test_generated_fx_atlas_uses_set_hi_alpha_override(tmp_path):
    """The engine draws the Genesis plasma from HI/ALPHA/FX2.PNG (blue), not the raw atlas."""
    family, obj = model()
    (tmp_path / "FX2.ILBM").write_bytes(genesis_reference.synthetic_fx_texture())
    override = tmp_path / "HI" / "ALPHA" / "FX2.PNG"
    override.parent.mkdir(parents=True)
    override.write_bytes(b"png")
    family.search_roots = [str(tmp_path)]
    generate_genesis(family, obj)
    assert family.effect_override_paths["fx2.ilbm"] == override


def test_ngon_animation_collision_stays_within_native_name_capacity():
    family, obj = model()
    original = parse_anm_bytes(genesis_reference.TRIANGLE_ANIMATION)
    family.animations["GNS00002.ANM"] = original
    generate_genesis(family, obj)
    block = obj.base_object.ades[2]
    assert block.texture.name == "G0002001.ANM"
    assert family.animations["GNS00002.ANM"] is original
    assert len(block.texture.name.encode("latin-1")) + 1 <= block.texture.name_capacity


@pytest.fixture(scope="module")
def app():
    return QApplication.instance() or QApplication([])


def test_the_model_editor_uses_the_shared_wireframe_tab(app):
    from entity_designer.wireframe_panel import WireframePanel
    window = ModelEditorWindow()
    try:
        assert not hasattr(window, "generate_wireframe_action")
        assert isinstance(window.wireframe_panel, WireframePanel)
        assert "Generate Wireframe" not in [a.text() for a in window.file_menu.actions()]
        titles = [window._editor_tabs.tabText(i) for i in range(window._editor_tabs.count())]
        assert titles == ["Models and Textures", "Wireframe Generator"]
        assert window._editor_tabs.widget(1) is window.wireframe_panel
    finally:
        window.close()


def test_context_actions_only_allow_model_resources_and_share_current_commands(app):
    window = ModelEditorWindow()
    try:
        for kind, enabled in (("base", True), ("sklt.class", True),
                              ("ilbm.class", False), ("bmpanim.class", False)):
            item = QTreeWidgetItem(["test"])
            item.setData(0, _BAS_KIND_ROLE, kind)
            menu = QMenu()
            window._add_model_generator_context_actions(menu, item)
            actions = [a for a in menu.actions() if not a.isSeparator()]
            assert [a.text() for a in actions] == ["Generate Model Genesis"]
            assert all(a.isEnabled() == enabled for a in actions)
            if enabled:
                with patch.object(window, "_generate_from_setbas_item") as handler:
                    actions[0].trigger()
                    handler.assert_called_once_with(item)
        snapshot_menu = QMenu()
        AssemblyWindow._add_model_generator_context_actions(window, snapshot_menu, item)
        assert not snapshot_menu.actions()
    finally:
        window.close()


def test_viewport_menu_reuses_generator_actions_and_labels_without_ellipsis(app):
    window = ModelEditorWindow()
    try:
        menu = window._create_viewport_context_menu()
        actions = menu.actions()
        assert window.generate_genesis_action in actions
        assert "Generate Wireframe" not in [a.text() for a in actions]
        assert not window.generate_genesis_action.isEnabled()
        shared = AssemblyWindow._create_viewport_context_menu(window)
        assert window.generate_genesis_action not in shared.actions()
    finally:
        window.close()


def test_failed_or_cancelled_resource_activation_does_not_generate_stale_model(app):
    window = ModelEditorWindow()
    try:
        from types import SimpleNamespace
        window._setbas = SimpleNamespace(resources=[SimpleNamespace(class_id="sklt.class")])
        item = QTreeWidgetItem(["test"])
        item.setData(0, _BAS_KIND_ROLE, "sklt.class")
        item.setData(0, Qt.ItemDataRole.UserRole, 0)
        with patch.object(window, "_confirm_discard_geometry", return_value=False), \
                patch.object(window, "_generate_genesis") as generator:
            window._generate_from_setbas_item(item)
            generator.assert_not_called()
        with patch.object(window, "_confirm_discard_geometry", return_value=True), \
                patch.object(window, "_preview_setbas_skeleton", return_value=False), \
                patch.object(window, "_generate_genesis") as generator:
            window._generate_from_setbas_item(item)
            generator.assert_not_called()
    finally:
        window._setbas = None
        window.close()


def test_file_menu_genesis_works_on_the_bas_manager_selection(app):
    from types import SimpleNamespace
    window = ModelEditorWindow()
    try:
        window._setbas = SimpleNamespace(resources=[])
        item = QTreeWidgetItem(["VP_TEST"])
        item.setData(0, _BAS_KIND_ROLE, "base")
        window.setbas_tree.addTopLevelItem(item)
        window.setbas_tree.setCurrentItem(item)
        # On the Editor tab nothing is loaded: the action stays disabled.
        window._right_tabs.setCurrentWidget(window._editor_tabs)
        window._sync_generator_actions()
        assert not window.generate_genesis_action.isEnabled()
        # On the Bas Manager tab it acts on the selected model, like its context menu.
        window._right_tabs.setCurrentWidget(window._resources_tabs)
        window._resources_tabs.setCurrentWidget(window._bas_panel)
        window._sync_generator_actions()
        assert window.generate_genesis_action.isEnabled()
        with patch.object(window, "_generate_from_setbas_item") as handler:
            window.generate_genesis_action.trigger()
            handler.assert_called_once_with(item)
        # A resource that is not a model (a texture) keeps it disabled.
        item.setData(0, _BAS_KIND_ROLE, "ilbm.class")
        window._sync_generator_actions()
        assert not window.generate_genesis_action.isEnabled()
    finally:
        window._setbas = None
        window.close()


def test_real_family_genesis_undo_redo_and_export_roundtrip(app):
    archive = Path(__file__).resolve().parents[2] / "Data/Sets/Set3/Objects/SET.BAS"
    if not archive.exists():
        pytest.skip("Local game reference is unavailable")
    from studio.assets.family import load_asset_family
    family = load_asset_family(archive, setbas=archive)
    obj = next(o for o in family.all_objects()
               if o.base_object.skeleton_name.casefold().endswith("/vp_hubi5.sklt"))
    dead = next(o for o in family.all_objects() if o.owner_path == "root/kid[0]/kid[331]")
    emitter = copy.deepcopy(next(b for b in dead.base_object.ades
                                if b.class_id == "particle.class"))
    obj.base_object.ades.append(emitter)
    window = ModelEditorWindow()
    try:
        window._set_family(family)
        window._select_owner(obj.owner_path)
        window._right_tabs.setCurrentWidget(window._editor_tabs)
        window._editor_tabs.setCurrentWidget(window._model_editor_panel)
        window._sync_tab_edit_mode()
        menu = window._create_viewport_context_menu()
        assert window.generate_genesis_action in menu.actions()
        assert window.generate_genesis_action.isEnabled()
        uv_key = (obj.owner_path, 4, 0)
        original_uvs = copy.deepcopy(obj.base_object.ades[4].olpl[0])
        window._uv_original[uv_key] = original_uvs
        obj.base_object.ades[4].olpl[0][0] = (11, 17)
        before = copy.deepcopy(obj.base_object.ades)
        points = copy.deepcopy(obj.skeleton.points)
        assert window.generate_genesis_action in window.edit_menu.actions()
        assert window.generate_genesis_action not in window.file_menu.actions()
        window._on_polygon_picked(0)
        window._create_viewport_context_menu()
        assert window.generate_genesis_action.isEnabled()
        window.generate_genesis_action.trigger()
        assert window.play_button.isEnabled()   # the Genesis animation can be played at once
        assert len(window._edit_undo_stack) == 1
        assert len(obj.base_object.ades) == len(obj.skeleton.polygons) + 1
        assert obj.base_object.ades[-1] == emitter
        assert uv_key not in window._uv_original
        after = copy.deepcopy(obj.base_object.ades)
        window._undo_edit()
        assert obj.base_object.ades == before
        assert window._uv_original[uv_key] == original_uvs
        window._redo_edit()
        assert obj.base_object.ades == after and obj.skeleton.points == points
        assert uv_key not in window._uv_original
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            assert window._write_model_files(
                obj.owner_path, family, obj, root / "Skeleton/VP_HUBI5.sklt",
                root / "Genesis.BASE", ask_replace=False)
            reopened = load_asset_family(root / "Genesis.BASE")
            assert reopened.root_object.skeleton.points == points
            assert len(reopened.root_object.base_object.ades) == len(after)
            assert all(len(reopened.animations[block.texture.name].frames) == 5
                       for block in reopened.root_object.base_object.ades
                       if block.class_id == "area.class")
            assert reopened.root_object.base_object.ades[-1].class_id == "particle.class"
            assert reopened.textures["FX2.ILBM"].has_body
    finally:
        window._geom_dirty.clear()
        window.close()


def _set1_family():
    archive = Path(__file__).resolve().parents[2] / "Data/Sets/Set1/Objects/Set.BAS"
    if not archive.exists():
        pytest.skip("Local game reference is unavailable")
    from studio.assets.family import load_asset_family
    return load_asset_family(archive, setbas=archive), archive


def test_genesis_export_writes_only_own_files_and_reloads(tmp_path):
    """A SET model's Genesis is a new BASE plus new .ANM: set resources stay references."""
    from model_editor.genesis_export import prepare_genesis, write_genesis
    from studio.assets.family import load_asset_family
    family, archive = _set1_family()
    obj = next(o for o in family.all_objects()
               if o.skeleton is not None and o.base_object.name.casefold() == "vp_simpl")
    polygons = copy.deepcopy(obj.skeleton.polygons)
    blocks = list(obj.base_object.ades)
    draft = prepare_genesis(family, obj, archive)
    try:
        # The loaded model is untouched; the plasma uses the set's HI/ALPHA atlas.
        assert obj.base_object.ades == blocks
        assert draft.obj.skeleton.polygons == polygons
        assert "fx2.ilbm" in draft.family.effect_override_paths
        # The preview draws only Genesis materials, never the normal textures.
        assert all(group.block.polflags == 0x8a for group in draft.obj.materials
                   if group.block is not None and group.block.class_id == "area.class")
        assert not any(group.block.class_id == "amesh.class" for group in draft.obj.materials
                       if group.block is not None)
        files = write_genesis(draft, tmp_path / "VP_SIMPL_GENESIS.BASE")
    finally:
        draft.close()
    names = {path.name.casefold() for path in files}
    # One fresh code names the BASE and its new animation (A24721.BASE, A24721.ANM).
    assert len({path.stem for path in files}) == 1 and len(files[0].stem) == 6
    assert files[0].suffix == ".BASE" and any(path.suffix.casefold() == ".anm" for path in files)
    # Never a copy of a SET resource: skeleton, GENES3-1.ANM, FX2 and palettes resolve from the set.
    assert not names & {"genes3-1.anm", "fx2.ilbm", "standard.pal"}
    assert not any(name.endswith(".sklt") for name in names)
    assert {path.name.casefold() for path in tmp_path.iterdir()} == names
    reloaded = load_asset_family(files[0], setbas=archive)
    assert reloaded.root_object.skeleton.polygons == polygons
    assert all(block.polflags == 0x8a for block in reloaded.root_object.base_object.ades
               if block.class_id == "area.class")


def test_loose_model_genesis_keeps_its_set_textures_and_exports_beside_it(tmp_path):
    """A loose model with Textures/Set<N>/ textures: the draft and the export still find them."""
    import shutil
    from model_editor.genesis_export import prepare_genesis, write_genesis
    from studio.assets.family import load_asset_family
    _family, archive = _set1_family()
    source = (Path(__file__).resolve().parents[2]
              / "Data/Models/Base/New/Sulgogar/Red_Brood_Pool")
    if not source.is_dir():
        pytest.skip("Local Red_Brood_Pool model is unavailable")
    folder = tmp_path / "Red_Brood_Pool"
    shutil.copytree(source, folder)
    family = load_asset_family(folder / "Red_Brood_Pool_Normal.BASE", setbas=archive)
    draft = prepare_genesis(family, family.root_object, archive)
    try:
        assert all(ref.found for ref in draft.family.texture_refs.values())
        files = write_genesis(draft, folder / "Red_Brood_Pool_GENESIS.BASE")
    finally:
        draft.close()
    # One fresh code names the new BASE and its skeleton (A24721.BASE, A24721.sklt).
    assert len(files) == 2 and files[0].suffix == ".BASE" and files[1].suffix == ".sklt"
    assert files[0].stem == files[1].stem and len(files[0].stem) == 6
    assert not any("bak" in path.name.casefold() for path in folder.iterdir())
