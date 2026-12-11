"""Particle-only BASEs, native animation seeking and resource-list playback."""

import os
from dataclasses import replace
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest
from PySide6.QtCore import QSize, QTimer, Qt
from PySide6.QtGui import QColor, QImage
from PySide6.QtTest import QTest
from PySide6.QtWidgets import QApplication, QDialog, QSpinBox, QTreeWidgetItem

from studio.assets.family import (
    AssetFamily, FamilyObject, animation_preview_family, load_asset_family,
)
from studio.formats.animation import ParticleAttributes, VanmData, VanmFrame
from studio.formats.base_format import AmeshBlock, BaseObject, TextureRef
from studio.formats.images import IlbmImage
from studio.formats.sklt import SkltModel
from studio.rendering.asset_viewport import PREVIEW_SCALE, AssetViewport
from tests.synthetic_indexed_profile import attach_synthetic_indexed_profile


@pytest.fixture(scope="module")
def app():
    return QApplication.instance() or QApplication([])


@pytest.fixture
def effect(tmp_path):
    a = ParticleAttributes(1, (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0),
                           0, 70, 1, 1000, 0, 200, 50, 800, 40, 2, 0)
    stage = AmeshBlock(
        class_id="area.class", polflags=0x7A,
        texture=TextureRef(kind="ilbm", name="sprite.ilbm",
                           outline_uvs=[(0, 0), (0, 255), (255, 255), (255, 0)]))
    block = AmeshBlock(class_id="particle.class", particle_attributes=a,
                       particle_stages=[stage])
    skeleton = SkltModel(source_name="emitter.sklt", points=[(0.0, 0.0, 0.0)])
    obj = FamilyObject(BaseObject(name="effect.base", ades=[block]),
                       skeleton=skeleton)
    family = AssetFamily(root_object=obj)
    family.textures["sprite.ilbm"] = IlbmImage(
        width=4, height=4, pixels=bytes([8] * 16))
    attach_synthetic_indexed_profile(family, tmp_path)
    return family


def test_particle_only_base_renders_and_seeks_repeatably(app, effect):
    viewport = AssetViewport()
    try:
        viewport.load_family(effect)
        assert viewport.has_model and viewport.has_animation
        assert not effect.root_object.skeleton.polygons
        viewport.apply_snapshot_preset("Front", QSize(96, 96))
        camera = viewport._camera_state()
        viewport.seek_animation(150)
        first = viewport.render_snapshot(QSize(96, 96), None)
        assert any(first.pixelColor(x, y).alpha()
                   for x in range(96) for y in range(96))
        first_faces = [face.vertices for face in viewport._faces]
        viewport.seek_animation(600)
        assert [face.vertices for face in viewport._faces] != first_faces
        viewport.seek_animation(150)
        assert viewport.render_snapshot(QSize(96, 96), None) == first
        assert viewport._camera_state() == camera
        assert viewport._last_effective_renderer == "retail_indexed_reconstructed"
    finally:
        viewport.close()


def test_export_animation_state_restores_particles_and_playback(app, effect):
    viewport = AssetViewport()
    try:
        viewport.load_family(effect)
        viewport.seek_animation(220)
        viewport.set_animation_speed(1.5)
        viewport.play_animation(True)
        before = viewport.capture_animation_state()
        faces = [face.vertices for face in viewport._faces]
        viewport.play_animation(False)
        viewport.seek_animation(600)
        viewport.restore_animation_state(before)
        assert viewport.capture_animation_state() == before
        assert viewport._anim_timer.isActive()
        assert [face.vertices for face in viewport._faces] == faces
    finally:
        viewport.close()


def test_unassigned_anm_has_a_textured_preview_without_mutating_family(app, effect):
    effect.animations["orphan.anm"] = VanmData(
        bitmap_names=["sprite.ilbm"],
        texcoord_groups=[[(0, 0), (255, 0), (255, 255), (0, 255)]],
        frames=[VanmFrame(100, 0, 0), VanmFrame(100, 0, 0)])
    original = effect.root_object
    preview = animation_preview_family(effect, "orphan.anm")
    assert effect.root_object is original
    assert preview.root_object is not original
    assert preview.base_asset is None
    viewport = AssetViewport()
    try:
        viewport.load_family(preview)
        viewport.apply_snapshot_preset("Front", QSize(64, 64))
        assert viewport.has_animation
        image = viewport.render_snapshot(QSize(64, 64), None)
        assert image.pixelColor(32, 32).alpha() > 0
        viewport.seek_animation(110)
        assert viewport._anim_states[0][0] == 1
    finally:
        viewport.close()


def test_both_resource_lists_use_enter_for_play_pause(app, effect):
    from snapshot_studio.window import SnapshotStudioWindow
    from studio.workbench.window import _BAS_KIND_ROLE
    window = SnapshotStudioWindow()
    try:
        window.viewport.load_family(effect)
        window._sync_animation_controls()
        for tree in (window.setbas_tree, window.entity_browser.tree):
            item = QTreeWidgetItem(["Animated effect"])
            item.setData(0, _BAS_KIND_ROLE, "base")
            tree.addTopLevelItem(item)
            tree.setCurrentItem(item)
            QTest.keyClick(tree, Qt.Key.Key_Return)
            assert window.viewport._anim_playing
            QTest.keyClick(tree, Qt.Key.Key_Return)
            assert not window.viewport._anim_playing
    finally:
        window.close()


def test_bas_menu_play_is_disabled_for_static_rows(app, effect):
    from studio.workbench.window import AssemblyWindow, _BAS_KIND_ROLE, _BAS_NAME_ROLE
    window = AssemblyWindow()
    try:
        window._setbas = SimpleNamespace(resources=[], path=Path("Set.BAS"))
        window._setbas_preview_cache = window._setbas, effect
        animated = QTreeWidgetItem(["effect.base"])
        animated.setData(0, _BAS_KIND_ROLE, "base")
        animated.setData(0, _BAS_NAME_ROLE, "effect.base")
        static = QTreeWidgetItem(["sprite.ilbm"])
        static.setData(0, _BAS_KIND_ROLE, "ilbm.class")
        with patch.object(window, "_resolve_setbas_base",
                          return_value=(effect, effect.root_object, -1)):
            assert window._setbas_item_has_animation(animated)
            assert not window._setbas_item_has_animation(static)
    finally:
        window.close()


def test_particle_simulator_is_shared_with_entity_designer():
    from entity_designer.destruction_fx import EmitterSpec as original
    from studio.rendering.particles import EmitterSpec
    assert original is EmitterSpec


def test_particle_preview_uses_engine_rgba_override(app, effect, tmp_path):
    emitter = effect.root_object.base_object.ades[0]
    emitter.particle_attributes = replace(emitter.particle_attributes, start_speed=0)
    emitter.particle_stages[0].polflags = 0x8A
    image = QImage(16, 16, QImage.Format.Format_ARGB32)
    image.fill(QColor(255, 0, 0))
    path = tmp_path / "sprite.png"
    assert image.save(str(path))
    effect.effect_override_paths["sprite.ilbm"] = path
    viewport = AssetViewport()
    try:
        viewport.load_family(effect)
        viewport.apply_snapshot_preset("Front", QSize(64, 64))
        result = viewport.render_snapshot(QSize(64, 64), None)
        color = result.pixelColor(32, 32)
        assert color.red() > 200 and color.green() < 10
        assert viewport._last_effective_renderer == "retail_indexed_with_additive_tracy"
    finally:
        viewport.close()


@pytest.mark.parametrize("red,alpha", [(48, 255), (5, 128), (48, 0)])
def test_flat_tracy_particle_adds_color_without_dimming_background(
        app, effect, tmp_path, red, alpha):
    emitter = effect.root_object.base_object.ades[0]
    emitter.particle_attributes = replace(emitter.particle_attributes, start_speed=0)
    emitter.particle_stages[0].polflags = 0x8A
    image = QImage(16, 16, QImage.Format.Format_ARGB32)
    image.fill(QColor(red, 0, 0, alpha))
    path = tmp_path / "dark_red_sprite.png"
    assert image.save(str(path))
    effect.effect_override_paths["sprite.ilbm"] = path
    viewport = AssetViewport()
    try:
        viewport.load_family(effect)
        size = QSize(64, 64)
        viewport.apply_snapshot_preset("Front", size)
        background = QColor(20, 100, 150)
        result = viewport.render_snapshot(size, background)
        color = result.pixelColor(32, 32)
        assert color.red() == result.pixelColor(0, 0).red() + (red if alpha else 0)
        assert color.green() == result.pixelColor(0, 0).green()
        assert color.blue() == result.pixelColor(0, 0).blue()
    finally:
        viewport.close()


def test_flat_tracy_mesh_adds_light_and_is_hidden_by_nearer_opaque(app, tmp_path):
    """Engine One/One: black texels leave the scene unchanged, opaque faces in front cut it."""
    from studio.assets.family import MaterialGroup
    from studio.formats.base_format import AttsEntry
    image = QImage(16, 16, QImage.Format.Format_ARGB32)
    image.fill(QColor(0, 0, 0))
    for x in range(8, 16):
        for y in range(16):
            image.setPixelColor(x, y, QColor(255, 0, 0))
    path = tmp_path / "glow.png"
    assert image.save(str(path))
    uvs = [(0, 0), (255, 0), (255, 255), (0, 255)]

    def render(front_z):
        glow = AmeshBlock(class_id="amesh.class", polflags=0x88,
                          texture=TextureRef(kind="ilbm", name="glow.ilbm"),
                          atts=[AttsEntry(0, 0, 0, 0, 0)], olpl=[list(uvs)])
        solid = AmeshBlock(class_id="amesh.class", polflags=0x08,
                           texture=TextureRef(kind="ilbm", name="solid.ilbm"),
                           atts=[AttsEntry(1, 0, 0, 0, 0)], olpl=[list(uvs)])
        points = [(-50, -50, 0), (50, -50, 0), (50, 50, 0), (-50, 50, 0),
                  (-60, -60, front_z), (60, -60, front_z), (60, 0, front_z), (-60, 0, front_z)]
        skeleton = SkltModel(source_name="glow.sklt", points=[tuple(map(float, p)) for p in points],
                             polygons=[[3, 2, 1, 0], [7, 6, 5, 4]])
        materials = [MaterialGroup(block.texture.name, texture_name=block.texture.name,
                                   kind="ilbm", block=block, faces=[(poly, list(uvs), 0)])
                     for poly, block in enumerate((glow, solid))]
        family = AssetFamily(root_object=FamilyObject(
            BaseObject(name="glow.base", ades=[glow, solid]), skeleton=skeleton,
            materials=materials))
        family.textures["glow.ilbm"] = IlbmImage(width=4, height=4, pixels=bytes(16))
        family.textures["solid.ilbm"] = IlbmImage(width=4, height=4, pixels=bytes([200] * 16))
        family.effect_override_paths["glow.ilbm"] = path
        attach_synthetic_indexed_profile(family, tmp_path)
        viewport = AssetViewport()
        try:
            viewport.load_family(family)
            viewport.apply_snapshot_preset("Front", QSize(64, 64))
            result = viewport.render_snapshot(QSize(64, 64), QColor(40, 60, 80))
            return result, viewport._last_effective_renderer
        finally:
            viewport.close()

    # The solid quad sits in front on one side of the glow quad, behind it on the other.
    results = [render(z) for z in (-30, 30)]
    assert all(name == "retail_indexed_with_additive_tracy" for _image, name in results)
    occluded = [image for image, _name in results
                if image.pixelColor(44, 20).red() < 230]
    visible = [image for image, _name in results
               if image.pixelColor(44, 20).red() >= 230]
    assert len(occluded) == len(visible) == 1
    image = visible[0]
    assert image.pixelColor(20, 44).getRgb()[:3] == (40, 60, 80)
    red = image.pixelColor(44, 44)
    assert red.red() >= 250 and (red.green(), red.blue()) == (60, 80)


def test_entity_designer_browser_shares_enter_and_play_menu(app, effect):
    from entity_designer.editor import CollisionEditorWindow
    from studio.ui.browsers import GAME_OBJECT_ROLE
    window = CollisionEditorWindow()
    try:
        window.viewport.load_family(effect)
        window._sync_animation_controls()
        browser = window.game_object_browser
        item = QTreeWidgetItem(["Effect", "Weapon", "3"])
        item.setData(0, GAME_OBJECT_ROLE, SimpleNamespace(
            name="Effect", object_id=3, kind="weapon", source=Path("test.cfg")))
        browser.tree.blockSignals(True)
        browser.tree.addTopLevelItem(item)
        browser.tree.setCurrentItem(item)
        browser.tree.blockSignals(False)
        QTest.keyClick(browser.tree, Qt.Key.Key_Return)
        assert window.viewport._anim_playing
        menu = browser._context_menu(item)
        pause = next(action for action in menu.actions() if action.text() == "Pause")
        assert pause.isEnabled()
        pause.trigger()
        assert not window.viewport._anim_playing
    finally:
        window._modified = False
        window.close()


@pytest.fixture(scope="module")
def retail_family():
    path = Path(__file__).resolve().parents[2] / "Data/Sets/Set1/Objects/Set.BAS"
    if not path.is_file():
        pytest.skip("Local Set1 fixture is not installed")
    return load_asset_family(path)


def test_hubi5_emitter_keeps_color_in_the_3d_view(app, retail_family, monkeypatch):
    obj = next(o for o in retail_family.all_objects()
               if o.display_name.casefold() == "vpxhubi5.sklt")
    monkeypatch.setattr(obj.base_object, "ades", [obj.base_object.ades[2]])
    viewport = AssetViewport()
    try:
        viewport.load_family(retail_family, {obj.owner_path}, primary_owner=obj.owner_path)
        size = QSize(256, 256)
        viewport.seek_animation(500)
        viewport.apply_snapshot_preset("Front", size)
        # One real sprite tests its texture color without saturation from
        # additive overlap with the other sprites in the same emitter.
        sprites = [face for face in viewport._faces if face.billboard_center is not None]
        assert sprites
        viewport._faces = [sprites[0]]
        image = viewport.render_snapshot(size, None)
        pixels = [image.pixelColor(x, y)
                  for y in range(size.height()) for x in range(size.width())]
        assert any(c.alpha() > 24 and c.red() > c.blue() + 40 for c in pixels)
        white_pixels = sum(c.alpha() > 240 and min(c.red(), c.green(), c.blue()) > 235
                           for c in pixels)
        assert white_pixels < size.width()
    finally:
        viewport.close()


@pytest.mark.parametrize("accept", [False, True])
def test_emitter_settings_preview_is_temporary_until_ok(app, retail_family, monkeypatch, accept):
    from studio.workbench.window import AssemblyWindow

    obj = next(o for o in retail_family.all_objects()
               if o.display_name.casefold() == "vpxhubi5.sklt")
    block = obj.base_object.ades[2]
    original = block.particle_attributes
    monkeypatch.setattr(obj.base_object, "ades", [block])
    window = AssemblyWindow()
    viewport = window.viewport
    try:
        window._workbench_obj = obj
        viewport.load_family(retail_family, {obj.owner_path}, primary_owner=obj.owner_path)
        viewport.seek_animation(500)
        before = viewport.capture_animation_state()
        monkeypatch.setattr(window, "_selected_emitter", lambda: (0, block))
        monkeypatch.setattr(window, "_material_structure_reason", lambda: "")
        committed = []
        monkeypatch.setattr(window, "_edit_emitter_blocks",
                            lambda _label, operation: committed.append(operation()))
        seen = []
        exec_dialog = QDialog.exec

        def edit(dialog):
            dialog.findChildren(QSpinBox)[0].setValue(original.start_speed + 30)

            def finish():
                seen.extend((viewport._particle_emitters[0].attributes.start_speed,
                             obj.base_object.ades[0], viewport._anim_playing))
                dialog.accept() if accept else dialog.reject()

            QTimer.singleShot(100, finish)
            return exec_dialog(dialog)

        monkeypatch.setattr(QDialog, "exec", edit)
        window._edit_emitter_settings()
        assert seen == [original.start_speed + 30, block, True]
        assert viewport.capture_animation_state() == before
        assert viewport._particle_emitters[0].attributes == original
        assert committed == ([0] if accept else [])
        assert obj.base_object.ades[0].particle_attributes.start_speed == (
            original.start_speed + 30 if accept else original.start_speed)
    finally:
        window.close()


def test_real_vp129_renders_in_all_canonical_views(app, retail_family):
    from studio.rendering.asset_viewport import VIEW_PRESET_ANGLES
    obj = next(o for o in retail_family.all_objects()
               if o.base_object.name.casefold() == "vpdbrgro")
    assert not obj.skeleton.polygons
    viewport = AssetViewport()
    try:
        viewport.load_family(retail_family, {obj.owner_path}, primary_owner=obj.owner_path)
        assert len(viewport._particle_emitters) == 10
        viewport.seek_animation(300)
        for view in VIEW_PRESET_ANGLES:
            viewport.apply_snapshot_preset(view, QSize(80, 80))
            assert not viewport.render_snapshot(QSize(80, 80), None).isNull()
            assert not viewport._last_render_error
    finally:
        viewport.close()


def test_archive_opens_first_base_and_collapses_other_groups(app, retail_family):
    from studio.workbench.window import AssemblyWindow, _BAS_KIND_ROLE
    window = AssemblyWindow()
    try:
        window.open_setbas(retail_family.base_path)
        current = window.setbas_tree.currentItem()
        assert current.data(0, _BAS_KIND_ROLE) == "base"
        assert current is current.parent().child(0)
        assert current.parent().isExpanded()
        assert all(not window.setbas_tree.topLevelItem(i).isExpanded()
                   for i in range(window.setbas_tree.topLevelItemCount())
                   if window.setbas_tree.topLevelItem(i) is not current.parent())
        assert window.viewport.has_model
    finally:
        window.close()


def _smoke_family(tmp_path, *, with_mesh):
    """A rising smoke emitter at the origin; optionally a small solid body below it."""
    attributes = ParticleAttributes(
        1, (0, -6, 0), (0, -6, 0), (0, -1, 0), (0, -1, 0), 0, 300, 1, 1000, 0, 400, 50, 1500,
        40, 40, 0)
    stage = AmeshBlock(
        class_id="area.class", polflags=0x7A,
        texture=TextureRef(kind="ilbm", name="sprite.ilbm",
                           outline_uvs=[(0, 0), (0, 255), (255, 255), (255, 0)]))
    block = AmeshBlock(class_id="particle.class", particle_attributes=attributes,
                       particle_stages=[stage])
    points = [(0.0, 0.0, 0.0)] + ([(100.0, 0.0, 0.0), (0.0, 100.0, 0.0)] if with_mesh else [])
    skeleton = SkltModel(source_name="smoke.sklt", points=points,
                         polygons=[[0, 1, 2]] if with_mesh else [])
    family = AssetFamily(root_object=FamilyObject(
        BaseObject(name="smoke.base", ades=[block]), skeleton=skeleton))
    family.textures["sprite.ilbm"] = IlbmImage(width=4, height=4, pixels=bytes([8] * 16))
    attach_synthetic_indexed_profile(family, tmp_path)
    return family


def test_origin_commands_keep_particle_effect_on_selected_emitter(app, tmp_path):
    from studio.workbench.window import AssemblyWindow

    family = _smoke_family(tmp_path, with_mesh=True)
    obj = family.root_object
    emitter = obj.base_object.ades[0]
    emitter.ade_point_id = 2
    obj.base_object.ades.append(replace(emitter, ade_point_id=1))
    window = AssemblyWindow()
    try:
        window._family = family
        window._owner_to_obj = {"root": obj}
        window._selected_owner = "root"
        window._workbench_obj = obj
        viewport = window.viewport
        viewport.load_family(family, primary_owner="root")
        window.edit_toggle_action.setChecked(True)
        assert viewport.enter_edit_mode("root")
        window._refresh_emitters()
        menu = window._create_viewport_context_menu()
        actions = {action.text(): action for action in menu.actions()}
        actions["Select All Emitters"].trigger()
        assert viewport.edit_session.selection == {1, 2}
        menu = window._create_viewport_context_menu()
        actions = {action.text(): action for action in menu.actions()}
        actions["Deselect All Emitters"].trigger()
        assert not viewport.edit_session.selection
        window._select_emitter_block(0)
        assert window._selected_emitter() is not None
        assert viewport.edit_session.selection == {2}
        menu = window._create_viewport_context_menu()
        assert window.edit_center_action in menu.actions()
        assert window.edit_center_selection_action in menu.actions()
        assert window.edit_center_action.isEnabled()
        assert window.edit_center_selection_action.isEnabled()

        viewport.seek_animation(150)

        def particle_positions():
            return [viewport._camera_vertex(face.billboard_center)
                    for face in viewport._faces if face.billboard_center is not None]

        before = particle_positions()
        assert before
        for action, point in (
                (window.edit_center_selection_action.trigger, (0.0, 0.0, 0.0)),
                (window._undo_edit, (0.0, 100.0, 0.0)),
                (window._redo_edit, (0.0, 0.0, 0.0))):
            action()
            assert obj.skeleton.points[2] == point
            assert [emitter.origin for emitter in viewport._particle_emitters] == [
                obj.skeleton.points[2], obj.skeleton.points[1]]
            after = particle_positions()
            assert len(after) == len(before)
            for actual, expected in zip(after, before):
                assert actual == pytest.approx(expected)
    finally:
        window.close()


def test_smoke_does_not_move_or_resize_the_model_it_comes_from(app, tmp_path):
    """A wreck with a tall smoke column keeps its own framing, bounds and ground."""
    viewport = AssetViewport()
    try:
        viewport.load_family(_smoke_family(tmp_path, with_mesh=True))
        assert viewport._particle_emitters
        # The model alone decides the bounds and the framing center.
        assert viewport._owner_bounds["root"] == (0.0, 0.0, 0.0, 100.0, 100.0, 0.0)
        assert viewport._center[1] == pytest.approx(50.0)
        assert viewport._scale == pytest.approx(PREVIEW_SCALE)
        # The ground is the bottom of the model, whatever the smoke does.
        lowest = max(point[1] for point in viewport._framing_points())
        assert viewport._ground_y == pytest.approx(lowest) == pytest.approx(100.0)
    finally:
        viewport.close()


def test_effect_only_vp_is_framed_and_grounded_on_its_particles(app, tmp_path):
    viewport = AssetViewport()
    try:
        viewport.load_family(_smoke_family(tmp_path, with_mesh=False))
        envelope = viewport._particle_bounds_points
        assert envelope and viewport._framing_points() == list(envelope)
        viewport.frame_owner("root")
        low = min(point[1] for point in envelope)
        high = max(point[1] for point in envelope)
        assert viewport._center[1] == pytest.approx((low + high) / 2)
        # The explosion rises from the grid: no particle is ever below it.
        assert viewport._ground_y == pytest.approx(high)
        assert all(point[1] <= viewport._ground_y + 1e-9 for point in envelope)
    finally:
        viewport.close()


def test_every_preview_uses_the_same_scale_whatever_the_size(app, tmp_path):
    """A small effect and a model keep their real proportions between VPs."""
    viewport = AssetViewport()
    try:
        viewport.load_family(_smoke_family(tmp_path, with_mesh=True))
        with_model = viewport._scale
        viewport.load_family(_smoke_family(tmp_path, with_mesh=False))
        effect_only = viewport._scale
        viewport.frame_all()
        framed_all = viewport._scale
        assert with_model == effect_only == framed_all == PREVIEW_SCALE
    finally:
        viewport.close()
