import os
import struct
from pathlib import Path
import tempfile
import unittest
from dataclasses import replace
from types import SimpleNamespace
from unittest.mock import MagicMock, patch

from studio.rendering.playback import DEFAULT_ANIMATION_SPEED

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtCore import QEvent, QPoint, QPointF, QRectF, Qt
from PySide6.QtGui import (
    QColor, QFont, QFontMetricsF, QKeyEvent, QImage, QMouseEvent, QPainter, QWheelEvent,
)
from PySide6.QtWidgets import (
    QAbstractItemView, QApplication, QCheckBox, QDialog, QGridLayout, QHeaderView, QLabel,
    QMessageBox, QSizePolicy, QPushButton, QToolBar, QToolButton,
    QTreeWidgetItem,
)

from studio.assets.family import AssetFamily, FamilyObject, MaterialGroup
from studio.formats.base_format import AmeshBlock, BaseObject
from studio.rendering.asset_viewport import PREVIEW_SCALE, ViewMaterial
from studio.rendering.indexed import IndexedSurface
from studio.rendering.asset_viewport import VIEW_PRESETS
import entity_designer.editor as editor_module
import entity_designer.editor_common as editor_common_module
import entity_designer.editor_files as editor_files_module
import entity_designer.script_model as script_module
import entity_designer.viewport as viewport_module
from entity_designer import (
    ApplyScriptDialog,
    CollisionEditorWindow,
    CollisionProject,
    CollisionScriptError,
    CollisionSphere,
    CollisionViewport,
    GunPoint,
    TurretLimits,
    OpenScriptObjectDialog,
    OPENNEOUA_SCRIPT_FILE_FILTER,
    LEGACY,
    OPENNEOUA,
    VEHICLE,
    WEAPON,
    TYPE_COLORS,
    FIRE_POINT_COLOR,
    GUN_POINT_COLOR,
    apply_editable_overwrite_preview,
    build_editable_overwrite_preview,
    effective_runtime_radius,
    export_collision_text,
    fire_point_positions,
    find_script_blocks,
    import_collision_block,
    import_cockpit_camera_block,
    import_fire_points_block,
    import_gun_points_block,
    import_overeof_block,
    import_turret_limits,
    plan_script_update,
    read_script_file,
    runtime_vp_table,
    script_model_references,
    turret_limit_grid,
    validate_project,
    vehicle_model_references,
    weapon_model_references,
    write_script_file,
)
from entity_designer.shape import CollisionHull, CollisionShape
from studio.formats.sklt import SkltModel


def _family():
    root_base = BaseObject(name="Root", skeleton_name="models/root.sklt")
    kid_base = BaseObject(name="Kid", skeleton_name="models/kid.sklt")
    root = FamilyObject(
        root_base,
        skeleton=SkltModel(
            source_name="root.sklt",
            points=[(-2, -1, -1), (2, -1, -1), (0, 2, 1)],
            polygons=[[0, 1, 2]],
        ),
        owner_path="root",
    )
    kid = FamilyObject(
        kid_base,
        skeleton=SkltModel(
            source_name="kid.sklt",
            points=[(-1, -1, 0), (1, -1, 0), (0, 1, 0)],
            polygons=[[0, 1, 2]],
        ),
        owner_path="root/kid[0]",
    )
    root.kids.append(kid)
    return AssetFamily(root_object=root, textures={"dummy.ilbm": object()})


def _mixed_project():
    return CollisionProject(
        name="Wasp",
        source_model="wasp.sklt",
        source_base="user.base",
        legacy=CollisionSphere(LEGACY, radius=35),
        compound=[
            CollisionSphere(OPENNEOUA, 0, -50, 120, 85),
            CollisionSphere(OPENNEOUA, 80, -15, 10, 45),
        ],
    )


def _right_click(viewport, pos, hit_index):
    """Send one still right-click, stubbing the sphere hit test."""

    press = QMouseEvent(
        QEvent.Type.MouseButtonPress, pos, pos, pos,
        Qt.MouseButton.RightButton, Qt.MouseButton.RightButton,
        Qt.KeyboardModifier.NoModifier)
    release = QMouseEvent(
        QEvent.Type.MouseButtonRelease, pos, pos, pos,
        Qt.MouseButton.RightButton, Qt.MouseButton.NoButton,
        Qt.KeyboardModifier.NoModifier)
    with patch.object(viewport, "_hit_sphere", return_value=hit_index):
        viewport.mousePressEvent(press)
        viewport.mouseReleaseEvent(release)


def _sample_shape():
    return CollisionShape(
        source="Model",
        source_hash="",
        scale=(1.0, 1.0, 1.0),
        rotation=(0.0, 0.0, 0.0),
        hulls=(CollisionHull(
            vertices=((0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0)),
            faces=((0, 1, 2),)),),
    )


class CollisionEditorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])

    def _window(self):
        window = CollisionEditorWindow()
        self.addCleanup(self._close_window, window)
        return window

    @staticmethod
    def _close_window(window):
        window._modified = False
        window.close()

    def test_01_base_lists_every_resolved_model(self):
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=_family()):
            window.open_base("sample.base")
        self.assertEqual(window.model_tree.topLevelItemCount(), 2)
        self.assertEqual(
            window.model_tree.topLevelItem(0).text(0), "models/root.sklt")
        self.assertEqual(window.model_tree.topLevelItem(0).text(1), "0")
        self.assertEqual(window.model_tree.topLevelItem(1).text(1), "1")

    def test_02_model_search_filters_names_and_restores_list(self):
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=_family()):
            window.open_base("sample.base")
        self.assertEqual(
            window.model_search.placeholderText(), "Search model names")
        window.model_search.setText("Kid")
        self.assertTrue(window.model_tree.topLevelItem(0).isHidden())
        self.assertFalse(window.model_tree.topLevelItem(1).isHidden())
        window.model_search.setText("root/kid[0]")
        self.assertTrue(window.model_tree.topLevelItem(0).isHidden())
        self.assertFalse(window.model_tree.topLevelItem(1).isHidden())
        window.model_search.clear()
        self.assertFalse(window.model_tree.topLevelItem(0).isHidden())
        self.assertFalse(window.model_tree.topLevelItem(1).isHidden())

    def test_02_switch_model_without_closing_editor(self):
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=_family()):
            window.open_base("sample.base")
        second = window.model_tree.topLevelItem(1)
        window.model_tree.setCurrentItem(second)
        self.assertEqual(window.project.source_model, "kid.sklt")
        self.assertEqual(window._current_owner, "root/kid[0]")

    def test_02a_model_browser_is_greyed_until_normal_resource_import(self):
        window = self._window()
        self.assertFalse(window.model_tree.isEnabled())
        self.assertFalse(window.model_search.isEnabled())
        with patch("entity_designer.load_asset_family", return_value=_family()):
            window.open_base("sample.base")
        self.assertTrue(window.model_tree.isEnabled())
        self.assertTrue(window.model_search.isEnabled())
        window._set_model_browser_enabled(False)
        self.assertFalse(window.model_tree.isEnabled())
        self.assertFalse(window.model_search.isEnabled())

    def test_03_base_texture_family_reaches_existing_viewport(self):
        family = _family()
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=family):
            window.open_base("sample.base")
        self.assertIs(window.viewport._family_ref, family)
        self.assertIn("dummy.ilbm", window.viewport._family_ref.textures)
        self.assertEqual(window.viewport._mode, "textured")

    def test_04_external_sklt_uses_manual_family_loader(self):
        family = _family()
        family.root_object.kids.clear()
        window = self._window()
        with patch("entity_designer.load_manual_family",
                   return_value=family) as loader:
            window.open_sklt("loose.sklt")
        loader.assert_called_once_with("loose.sklt", [], [])
        self.assertEqual(window.model_tree.topLevelItemCount(), 1)

    def test_05_f10_geometry_has_three_twelve_segment_rings(self):
        viewport = CollisionViewport()
        sphere = CollisionSphere(OPENNEOUA, radius=1)
        self.assertEqual(viewport.RING_SEGMENTS, 12)
        self.assertEqual(
            [len(viewport._ring_points(sphere, axis)) for axis in range(3)],
            [13, 13, 13],
        )

    def test_06_f10_colors_match_the_sphere_types(self):
        # One compound type only: vehicle/weapon are target categories, not
        # sphere types, so OpenNeoUA keeps the single compound green.
        self.assertEqual(TYPE_COLORS[LEGACY], QColor(220, 60, 60))
        self.assertEqual(TYPE_COLORS[OPENNEOUA], QColor(60, 220, 60))

    def test_07_add_single_legacy_radius_at_runtime_origin(self):
        window = self._window()
        window.add_legacy()
        window.add_legacy()
        self.assertEqual(len(window.project.spheres()), 1)
        self.assertEqual(window.project.legacy.center, (0.0, 0.0, 0.0))
        self.assertFalse(window.gizmo.isEnabled())
        self.assertFalse(hasattr(window, "x_spin"))

    def test_08_add_compound_creates_openneoua_spheres(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        window.add_compound(OPENNEOUA)
        self.assertEqual(
            [sphere.category for sphere in window.project.compound],
            [OPENNEOUA, OPENNEOUA],
        )

    def test_09_move_gizmo_updates_compound_coordinates(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        window.move_strength_slider.setValue(3)
        window._gizmo_nudge((1, 0, 0))
        window._gizmo_nudge((0, -1, 0))
        self.assertEqual(
            window.project.compound[0].center, (3.0, -3.0, 0.0))

    def test_10_move_does_not_invent_legacy_offsets(self):
        window = self._window()
        window.add_legacy()
        window._gizmo_nudge((1, 0, 0))
        self.assertEqual(window.project.legacy.center, (0.0, 0.0, 0.0))

    def test_11_radius_slider_scales_one_effective_radius(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        slider_value = window._radius_to_slider(85.0)
        expected = round(window._slider_to_radius(slider_value))
        window._begin_radius_slider()
        window.radius_slider.setValue(slider_value)
        window._finish_radius_slider()
        self.assertAlmostEqual(
            window.project.compound[0].radius, expected, places=8)
        self.assertAlmostEqual(window.radius_spin.value(), expected, places=4)

    def test_12_duplicate_and_delete_keep_dense_order(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        window.duplicate_sphere()
        window.add_compound(OPENNEOUA)
        window._selected = 1
        window.delete_sphere()
        output = export_collision_text(window.project)
        self.assertIn("coll_num = 2", output)
        self.assertEqual(output.count("coll_act = 0"), 1)
        self.assertEqual(output.count("coll_act = 1"), 1)
        self.assertNotIn("coll_act = 2", output)

    def test_13_export_without_radius(self):
        project = _mixed_project()
        project.legacy = None
        output = export_collision_text(project)
        self.assertNotIn("\nradius =", output)
        self.assertIn("coll_num = 2", output)

    def test_14_export_without_compound(self):
        project = _mixed_project()
        project.compound.clear()
        output = export_collision_text(project)
        self.assertIn("radius = 35", output)
        self.assertNotIn("coll_num", output)
        self.assertNotIn("coll_act", output)

    def test_15_green_and_blue_export_identically(self):
        green = CollisionProject(
            name="A", source_model="a.sklt",
            compound=[CollisionSphere(OPENNEOUA, 1, 2, 3, 4)])
        blue = CollisionProject(
            name="A", source_model="a.sklt",
            compound=[CollisionSphere(OPENNEOUA, 1, 2, 3, 4)])
        green_data = export_collision_text(green).split("coll_num", 1)[1]
        blue_data = export_collision_text(blue).split("coll_num", 1)[1]
        self.assertEqual(green_data, blue_data)
        self.assertNotIn("green", green_data.lower())
        self.assertNotIn("blue", blue_data.lower())

    def test_16_import_new_vehicle(self):
        text = (
            "new_vehicle 5\n name = Wasp\n radius = 35\n coll_num = 1\n"
            " coll_act = 0\n coll_xyz = 1|2|3\n"
            " coll_radius = 4\nend\n")
        block = find_script_blocks(text)[0]
        legacy, compound, warnings = import_collision_block(
            text, block, OPENNEOUA)
        self.assertEqual(legacy.radius, 35)
        self.assertEqual(compound[0].center, (1, 2, 3))
        self.assertEqual(compound[0].category, OPENNEOUA)
        self.assertFalse(warnings)

    def test_17_import_new_weapon_is_editor_blue_only(self):
        text = (
            "new_weapon 9\n coll_num = 1\n coll_act = 0\n"
            " coll_xyz = 0|0|0\n"
            " coll_radius = 8\nend\n")
        block = find_script_blocks(text)[0]
        _legacy, compound, _warnings = import_collision_block(
            text, block, OPENNEOUA)
        self.assertEqual(compound[0].category, OPENNEOUA)

    def test_18_nested_begin_end_does_not_truncate_target(self):
        text = (
            "modify_vehicle 3\n begin_fx hit\n"
            "  radius = 999\n end\n radius = 7\nend\n")
        blocks = find_script_blocks(text)
        self.assertEqual(len(blocks), 1)
        self.assertTrue(blocks[0].complete)
        self.assertEqual(blocks[0].end_line, 5)
        updated, _preview, _name = plan_script_update(
            text, "modify_vehicle", 3, _mixed_project())
        self.assertIn("  radius = 999", updated)
        self.assertIn(" radius = 35", updated)

    def test_19_script_update_changes_only_target_collision_keys(self):
        text = (
            "; header\nnew_vehicle 1\n mass = 11\n radius = 2\nend\n\n"
            "new_vehicle 2\n ; keep this\n mass = 22\n radius = 3\nend\n")
        updated, _preview, _name = plan_script_update(
            text, "new_vehicle", 2, _mixed_project())
        self.assertIn("new_vehicle 1\n mass = 11\n radius = 2\nend", updated)
        self.assertIn("; keep this", updated)
        self.assertIn("mass = 22", updated)
        self.assertIn("radius = 35", updated)

    def test_20_missing_collision_data_is_commented_not_deleted(self):
        text = (
            "modify_weapon 4\n radius = 9\n coll_num = 1\n"
            " coll_act = 0\n coll_xyz = 1|2|3\n"
            " coll_radius = 4\nend\n")
        project = CollisionProject(name="Empty", source_model="x.sklt")
        updated, _preview, _name = plan_script_update(
            text, "modify_weapon", 4, project, comment_missing=True)
        self.assertIn("; Entity Designer disabled: legacy radius", updated)
        self.assertIn("; radius = 9", updated)
        self.assertIn("; coll_radius = 4", updated)

    def test_21_missing_target_and_ambiguous_id_are_rejected(self):
        project = _mixed_project()
        with self.assertRaises(CollisionScriptError):
            plan_script_update(
                "new_vehicle 1\nend\n", "new_vehicle", 2, project)
        duplicate = "new_vehicle 1\nend\nnew_vehicle 1\nend\n"
        with self.assertRaises(CollisionScriptError):
            plan_script_update(
                duplicate, "new_vehicle", 1, project)

    def test_22_incomplete_and_nonnumeric_parse_are_rejected(self):
        incomplete = "new_weapon 2\n radius = 3\n"
        block = find_script_blocks(incomplete)[0]
        with self.assertRaises(CollisionScriptError):
            import_collision_block(incomplete, block, OPENNEOUA)
        bad = "new_weapon 2\n radius = nope\nend\n"
        with self.assertRaises(CollisionScriptError):
            import_collision_block(
                bad, find_script_blocks(bad)[0], OPENNEOUA)

    def test_24_script_encoding_and_bom_are_preserved(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "Weapons.cfg"
            path.write_bytes(b"\xef\xbb\xbfnew_weapon 1\r\nend\r\n")
            text, encoding, bom = read_script_file(path)
            self.assertTrue(bom)
            write_script_file(path, text, encoding, bom)
            self.assertTrue(path.read_bytes().startswith(b"\xef\xbb\xbf"))
            self.assertIn(b"\r\n", path.read_bytes())

    def test_25_preview_cancel_does_not_write(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "Vehicles.txt"
            original = "modify_vehicle 1\n radius = 2\nend\n"
            path.write_text(original, encoding="utf-8")
            dialog = ApplyScriptDialog(None, _mixed_project())
            dialog.path_edit.setText(str(path))
            dialog.id_spin.setValue(1)
            dialog.refresh_preview()
            self.assertTrue(dialog.preview.toPlainText())
            dialog.reject()
            self.assertEqual(path.read_text(encoding="utf-8"), original)

    def test_25b_apply_dialog_searches_and_writes_when_apply_is_clicked(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "Vehicles.txt"
            path.write_text(
                "new_vehicle 1\n name = Wasp\n radius = 2\nend\n"
                "modify_vehicle 14\n name = Dragonfly\n radius = 3\nend\n",
                encoding="utf-8")
            dialog = ApplyScriptDialog(
                None, _mixed_project(), initial_path=path)
            self.addCleanup(dialog.close)
            dialog.search_edit.setText("dragonfly")
            self.assertEqual(dialog.block_combo.count(), 1)
            self.assertEqual(dialog.id_spin.value(), 14)
            self.assertEqual(dialog.detected_name.text(), "Dragonfly")
            self.assertTrue(dialog.apply_button.isEnabled())
            dialog.apply_button.click()
            self.assertEqual(dialog.result(), QDialog.DialogCode.Accepted)
            self.assertFalse(Path(str(path) + ".bak").exists())
            self.assertIn("coll_num", path.read_text(encoding="utf-8"))

    def test_26_validation_reports_missing_name_model_and_bad_radius(self):
        project = CollisionProject(
            legacy=CollisionSphere(LEGACY, radius=0))
        errors, warnings = validate_project(project, None)
        self.assertTrue(any("Name" in error for error in errors))
        self.assertTrue(any("model" in error for error in errors))
        self.assertTrue(any("radius" in error for error in errors))
        self.assertFalse(warnings)

    def test_27_validation_warns_for_distant_sphere(self):
        project = CollisionProject(
            name="Far", source_model="far.sklt",
            compound=[CollisionSphere(OPENNEOUA, 1000, 0, 0, 1)])
        _errors, warnings = validate_project(
            project, (-1, -1, -1, 1, 1, 1))
        self.assertTrue(any("far" in warning for warning in warnings))

    def test_28_tools_menu_exposes_entity_designer(self):
        from studio.workbench.window import AssemblyWindow
        window = AssemblyWindow()
        self.addCleanup(window.close)
        labels = []
        for menu_action in window.menuBar().actions():
            if menu_action.text().replace("&", "") == "Tools":
                labels = [
                    action.text() for action in menu_action.menu().actions()]
                break
        self.assertIn("Entity Designer", labels)

    def test_29_window_is_an_autonomous_top_level_window(self):
        from wireframe_editor.window import WireframeEditorWindow
        collision = self._window()
        wireframe = WireframeEditorWindow()
        self.addCleanup(wireframe.close)
        collision.show()
        wireframe.show()
        QApplication.processEvents()
        # Standalone top level window sized around its own layout, not a copy
        # of the wireframe window geometry.
        self.assertIsNone(collision.parent())
        self.assertTrue(collision.isWindow())
        self.assertGreaterEqual(collision.size().width(), 1000)
        self.assertGreaterEqual(collision.size().height(), 700)

    def test_30_top_menu_order_and_information_menus(self):
        window = self._window()
        self.assertEqual([
            action.text().replace("&", "")
            for action in window.menuBar().actions()
        ], ["File", "Edit", "Add", "Viewpoint", "Project Summary"])
        self.assertEqual([
            action.text() for action in window.add_menu.actions()
        ], [
            "Add Legacy Radius",
            "Add OpenNeoUA Collision",
            "Generate Collision Spheres",
        ])
        self.assertEqual([
            action.text()
            for action in window.generate_collision_spheres_menu.actions()
        ], [
            "Low Accuracy", "Medium Accuracy",
            "High Accuracy", "Ultra Accuracy",
        ])
        self.assertTrue(all(
            action.isCheckable()
            for action in window.viewpoint_menu.actions()))
        window.project.name = "Wasp"
        window.project.source_model = "wasp.sklt"
        window.add_compound(OPENNEOUA)
        summary = [
            action.text() for action in window.project_summary_menu.actions()]
        self.assertIn("Project: Wasp", summary)
        self.assertIn("Total Compound Spheres: 1", summary)
        self.assertTrue(all(
            not action.isEnabled()
            for action in window.project_summary_menu.actions()))

    def test_30a_add_collision_actions_switch_to_collision_tab(self):
        window = self._window()
        window.properties_tabs.setCurrentIndex(window.gun_points_tab_index)
        window.add_openneoua_action.trigger()
        self.assertEqual(
            window.properties_tabs.currentIndex(), window.collision_tab_index)
        window.properties_tabs.setCurrentIndex(window.fire_points_tab_index)
        window.add_openneoua_action.trigger()
        self.assertEqual(
            window.properties_tabs.currentIndex(), window.collision_tab_index)

    def test_31_entity_designer_keeps_view_preset_on_preview_toolbar(self):
        window = self._window()
        self.assertIsNone(window.findChild(QToolBar, "collisionTools"))
        toolbar = window.findChild(QToolBar, "modelPreviewScaleTools")
        self.assertIsNotNone(toolbar)
        self.assertEqual(
            window.toolbar_view_preset_combo.count(), len(VIEW_PRESETS))
        self.assertIs(
            window.toolbar_view_preset_combo.parentWidget(),
            window.model_preview_scale_toolbar)

    def test_32_model_list_has_only_internal_path_and_vp(self):
        window = self._window()
        self.assertEqual(window.model_tree.columnCount(), 2)
        self.assertEqual([
            window.model_tree.headerItem().text(index)
            for index in range(2)
        ], ["Internal path", "VP"])
        file_labels = [
            action.text() for action in window.file_import_menu.actions()]
        self.assertIn("Import BAS Archive", file_labels)
        self.assertNotIn("Open BASE...", file_labels)

    def test_33_sphere_list_selects_named_sphere_and_shows_radius(self):
        window = self._window()
        window.add_legacy()
        window.add_compound(OPENNEOUA)
        window.add_compound(OPENNEOUA)
        self.assertEqual(window.sphere_tree.topLevelItemCount(), 3)
        self.assertEqual(
            window.sphere_tree.topLevelItem(0).text(0), "Legacy Radius")
        self.assertEqual(
            window.sphere_tree.topLevelItem(1).text(0),
            "OpenNeoUA Collision")
        self.assertEqual(window.sphere_tree.topLevelItem(1).text(2), "Visible")
        self.assertEqual(window.sphere_tree.topLevelItem(1).text(6), "0")
        third = window.sphere_tree.topLevelItem(2)
        window.sphere_tree.setCurrentItem(third)
        self.assertEqual(window._selected, 2)
        self.assertEqual(window.type_value.text(), "OpenNeoUA Collision")
        self.assertEqual(third.text(2), "Visible")
        self.assertEqual(third.text(6), "1")
        self.assertEqual(
            float(third.text(1)), window.project.compound[1].radius)
        window.sphere_tree.setCurrentItem(
            window.sphere_tree.topLevelItem(1))
        for category in (VEHICLE, WEAPON):
            window.project.target_category = category
            window._sync_all()
            self.assertFalse(any(
                check.text() == "Active / Visible"
                for check in window.findChildren(QCheckBox)))
        window.hide_spheres_button.click()
        self.assertEqual(window.sphere_tree.topLevelItem(1).text(2), "Hidden")
        window.hide_spheres_button.click()
        self.assertEqual(
            window.sphere_tree.topLevelItem(1).text(2), "Visible")

    def test_34_move_gizmo_is_compact_but_readable_and_tracks_camera(self):
        window = self._window()
        self.assertGreaterEqual(window.gizmo.minimumWidth(), 300)
        self.assertGreaterEqual(window.gizmo.minimumHeight(), 150)
        self.assertEqual(window.transform_box.minimumHeight(), 248)
        self.assertEqual(window.transform_box.maximumHeight(), 248)
        self.assertEqual(
            window.gizmo.sizePolicy().verticalPolicy(),
            QSizePolicy.Policy.Expanding)
        self.assertGreater(window.gizmo._handle_scale, 1.0)
        self.assertEqual(window.gizmo.directions, (
            (0, 0, 1), (0, 1, 0), (1, 0, 0),
            (0, 0, -1), (0, -1, 0), (-1, 0, 0),
        ))
        window.viewport._yaw = 72.0
        window.viewport._pitch = -18.0
        window.viewport.manualCameraChanged.emit()
        self.assertEqual(window.gizmo._yaw, 72.0)
        self.assertEqual(window.gizmo._pitch, -18.0)

    def test_35_models_stay_view_only_while_spheres_remain_editable(self):
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=_family()):
            window.open_base("sample.base")
        key = QKeyEvent(
            QEvent.Type.KeyPress, Qt.Key.Key_Tab,
            Qt.KeyboardModifier.NoModifier)
        QApplication.sendEvent(window.viewport, key)
        self.assertFalse(window.viewport.is_edit_mode)
        window.add_compound(OPENNEOUA)
        window._gizmo_nudge((1, 0, 0))
        self.assertEqual(window.project.compound[0].x, 1.0)
        self.assertFalse(window.viewport.edit_mode_available)
        self.assertFalse(window.viewport.enter_edit_mode())
        self.assertIsNone(window.viewport._mode_label_rect)

    def test_36_view_presets_match_existing_viewport_functions(self):
        window = self._window()
        window.toolbar_view_preset_combo.setCurrentText("Front")
        self.assertEqual(window.viewport._yaw, 0.0)
        self.assertEqual(window.viewport._pitch, 0.0)
        self.assertEqual(window.gizmo._yaw, 0.0)
        window.viewport._yaw = 33.0
        window.viewport.manualCameraChanged.emit()
        self.assertEqual(
            window.toolbar_view_preset_combo.currentText(), "Current View")

    def test_37_selected_sphere_has_visible_white_outline(self):
        viewport = CollisionViewport()
        viewport.resize(420, 260)
        viewport.set_collision_spheres([
            CollisionSphere(OPENNEOUA, radius=0.7)], -1)
        viewport.show()
        QApplication.processEvents()
        plain = viewport.grab().toImage()
        viewport.set_collision_spheres(viewport._collision_spheres, 0)
        QApplication.processEvents()
        selected = viewport.grab().toImage()

        def white_pixels(image):
            count = 0
            for y in range(image.height()):
                for x in range(image.width()):
                    color = image.pixelColor(x, y)
                    if color.red() > 245 and color.green() > 245 \
                            and color.blue() > 245:
                        count += 1
            return count

        self.assertGreater(white_pixels(selected), white_pixels(plain) + 20)
        viewport.close()

    def test_38_tools_menu_places_materials_after_map_editor(self):
        from studio.workbench.window import AssemblyWindow
        window = AssemblyWindow()
        self.addCleanup(window.close)
        labels = []
        for menu_action in window.menuBar().actions():
            if menu_action.text().replace("&", "") == "Tools":
                labels = [
                    action.text() for action in menu_action.menu().actions()]
                break
        self.assertLess(
            labels.index("Map Editor"), labels.index("Materials"))

    def test_39_file_commands_are_not_repeated_in_a_collision_toolbar(self):
        window = self._window()
        self.assertIsNone(window.findChild(QToolBar, "collisionTools"))
        file_labels = [
            action.text() for action in window.file_import_menu.actions()]
        self.assertIn("Import BAS Archive", file_labels)
        self.assertNotIn("Import SKLT", file_labels)
        self.assertEqual(window.undo_action.iconText(), "< Undo")
        self.assertEqual(window.redo_action.iconText(), "Redo >")
        self.assertEqual(window.undo_button.text(), "Undo")
        self.assertEqual(window.redo_button.text(), "Redo")
        self.assertEqual(window.toolbar_undo_button.text(), "< Undo")
        self.assertEqual(window.toolbar_redo_button.text(), "Redo >")

    def test_40_legacy_radius_stays_whole_compound_radius_uses_two_decimals(self):
        project = CollisionProject(
            name="Rounded", source_model="rounded.sklt",
            legacy=CollisionSphere(LEGACY, radius=89.1251),
            compound=[
                CollisionSphere(OPENNEOUA, radius=78.379051),
            ])
        output = export_collision_text(project)
        self.assertIn("radius = 89", output)
        self.assertIn("coll_radius = 78.38\n", output)
        self.assertNotIn("89.1251", output)
        self.assertNotIn("78.379051", output)
        window = self._window()
        window.project = project
        window._selected = 1
        window._sync_all()
        self.assertEqual(window.sphere_tree.topLevelItem(0).text(1), "89")
        self.assertEqual(window.sphere_tree.topLevelItem(1).text(1), "78.38")
        self.assertEqual(window.radius_spin.decimals(), 2)
        self.assertEqual(window.radius_spin.value(), 78.38)
        self.assertEqual(project.compound[0].radius, 78.379051)
        window.radius_spin.setValue(78.1)
        self.assertEqual(project.compound[0].radius, 78.1)

    def test_40b_manual_compound_precision_round_trips_through_helpers(self):
        project = CollisionProject(
            name="Fractional", source_model="fractional.sklt",
            legacy=CollisionSphere(LEGACY, radius=89.1251),
            compound=[CollisionSphere(
                OPENNEOUA, 1.23456, -0.0004, -2.34567, 78.379051)])
        data = script_module.collision_data_lines(project)
        self.assertIn("radius = 89", data)
        self.assertIn("coll_xyz = 1.23|0|-2.35", data)
        self.assertIn("coll_radius = 78.38", data)
        script = "new_vehicle 7\n" + "\n".join(data) + "\nend\n"
        block = find_script_blocks(script)[0]
        legacy, compound, warnings = import_collision_block(
            script, block, OPENNEOUA)
        self.assertEqual(warnings, [])
        self.assertEqual(legacy.radius, 89.0)
        self.assertEqual(
            (compound[0].x, compound[0].y, compound[0].z,
             compound[0].radius),
            (1.23, 0.0, -2.35, 78.38),
        )

    def test_41_delete_all_collisions_is_undoable_and_not_in_edit_menu(self):
        window = self._window()
        window.add_legacy()
        window.add_compound(OPENNEOUA)
        with patch(
                "entity_designer.QMessageBox.question",
                return_value=QMessageBox.StandardButton.Yes):
            window.delete_all_collisions()
        self.assertFalse(window.project.spheres())
        window.undo()
        self.assertEqual(len(window.project.spheres()), 2)
        edit_menu_action = window.menuBar().actions()[1]
        edit_labels = [
            action.text() for action in edit_menu_action.menu().actions()]
        self.assertEqual(edit_labels, ["Undo", "Redo"])
        self.assertNotIn("Add OpenNeoUA Collision", edit_labels)
        self.assertIn(
            "Add OpenNeoUA Collision",
            [action.text() for action in window.add_menu.actions()])

    def test_42_context_menu_reuses_full_toolbar_action_set(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        labels = [
            action.text()
            for action in window._create_sphere_context_menu(0).actions()]
        for label in (
                "Undo", "Redo", "Add Legacy Radius",
                "Add OpenNeoUA Collision",
                "Duplicate Sphere", "Delete Sphere",
                "Reset View", "Import BAS Archive",
                "View Preset"):
            self.assertIn(label, labels)
        self.assertNotIn("Delete All Collisions", labels)

    def test_43_mouse_drag_on_sphere_does_not_move_collision(self):
        viewport = CollisionViewport()
        viewport.resize(500, 350)
        sphere = CollisionSphere(OPENNEOUA, radius=0.7)
        viewport.set_collision_spheres([sphere], 0)
        press_point = viewport._ring_points(sphere, 0)[0]
        original = sphere.center
        press = QMouseEvent(
            QEvent.Type.MouseButtonPress,
            press_point, press_point, press_point,
            Qt.MouseButton.LeftButton, Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.NoModifier)
        viewport.mousePressEvent(press)
        target = press_point + QPointF(30, 15)
        move = QMouseEvent(
            QEvent.Type.MouseMove, target, target, target,
            Qt.MouseButton.NoButton, Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.NoModifier)
        viewport.mouseMoveEvent(move)
        release = QMouseEvent(
            QEvent.Type.MouseButtonRelease, target, target, target,
            Qt.MouseButton.LeftButton, Qt.MouseButton.NoButton,
            Qt.KeyboardModifier.NoModifier)
        viewport.mouseReleaseEvent(release)
        self.assertEqual(sphere.center, original)
        self.assertFalse(hasattr(viewport, "sphereDragStarted"))

    def test_44_sphere_labels_are_removed_and_move_uses_slider(self):
        window = self._window()
        self.assertNotIn("Show Sphere Labels", window.viewpoint_actions)
        self.assertFalse(hasattr(window, "step_spin"))
        window.add_compound(OPENNEOUA)
        window.move_strength_slider.setValue(140)
        window._gizmo_nudge((0, 0, 1))
        self.assertEqual(window.project.compound[0].z, 140.0)
        self.assertEqual(window.move_strength_value.text(), "140")

    def test_45_center_handle_still_selects_without_direct_drag(self):
        viewport = CollisionViewport()
        viewport.resize(500, 350)
        sphere = CollisionSphere(OPENNEOUA, radius=0.7)
        viewport.set_collision_spheres([sphere], -1)
        selected = []
        viewport.spherePicked.connect(selected.append)
        center = viewport._project(viewport._camera_vertex(sphere.center))
        press = QMouseEvent(
            QEvent.Type.MouseButtonPress, center, center, center,
            Qt.MouseButton.LeftButton, Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.NoModifier)
        viewport.mousePressEvent(press)
        target = center + QPointF(10, 5)
        move = QMouseEvent(
            QEvent.Type.MouseMove, target, target, target,
            Qt.MouseButton.NoButton, Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.NoModifier)
        viewport.mouseMoveEvent(move)
        self.assertEqual(selected, [0])
        self.assertEqual(sphere.center, (0.0, 0.0, 0.0))

    def test_46_double_click_empty_space_deselects_every_sphere(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        self.assertEqual(window._selected, 0)
        empty = QPointF(3.0, 3.0)
        event = QMouseEvent(
            QEvent.Type.MouseButtonDblClick,
            empty, empty, empty,
            Qt.MouseButton.LeftButton, Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.NoModifier)
        window.viewport.mouseDoubleClickEvent(event)
        self.assertEqual(window._selected, -1)
        self.assertEqual(window.type_value.text(), "None")
        self.assertIsNone(window.sphere_tree.currentItem())

    def test_47_sphere_list_uses_all_available_vertical_space(self):
        window = self._window()
        self.assertGreaterEqual(window.sphere_tree.minimumHeight(), 80)
        self.assertLessEqual(window.sphere_tree.minimumHeight(), 160)
        self.assertGreater(window.sphere_tree.maximumHeight(), 10000)
        self.assertEqual(
            window.sphere_tree.sizePolicy().verticalPolicy(),
            QSizePolicy.Policy.Expanding)
        self.assertEqual(
            window.spheres_box.sizePolicy().verticalPolicy(),
            QSizePolicy.Policy.Expanding)

    def test_selected_element_panel_is_removed_from_every_tab(self):
        window = self._window()
        self.assertFalse(hasattr(window, "selected_box"))
        for index in range(window.properties_tabs.count()):
            window.properties_tabs.setCurrentIndex(index)
            self.assertTrue(window.selected_element_label.isHidden())

    def test_48_identical_spheres_keep_distinct_dense_indices(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        window.duplicate_sphere()
        window.duplicate_sphere()
        indices = [
            window.sphere_tree.topLevelItem(index).text(6)
            for index in range(window.sphere_tree.topLevelItemCount())]
        self.assertEqual(indices, ["0", "1", "2"])
        self.assertTrue(all(
            window.sphere_tree.topLevelItem(index).text(0)
            == "OpenNeoUA Collision"
            for index in range(window.sphere_tree.topLevelItemCount())))
        window._selected = 1
        window.delete_sphere()
        self.assertEqual(len(window.project.compound), 2)

    def test_49_source_panel_and_vp_column_are_readable(self):
        window = self._window()
        window.show()
        QApplication.processEvents()
        source_panel = window.main_splitter.widget(0)
        self.assertGreaterEqual(source_panel.minimumWidth(), 230)
        self.assertGreaterEqual(window.main_splitter.sizes()[0], 230)
        self.assertEqual(
            window.model_tree.header().sectionResizeMode(0),
            QHeaderView.ResizeMode.Stretch)
        self.assertEqual(
            window.model_tree.header().sectionResizeMode(1),
            QHeaderView.ResizeMode.ResizeToContents)
        self.assertEqual(
            window.model_tree.textElideMode(), Qt.TextElideMode.ElideNone)

    def test_50_compatibility_box_replaces_project_fields(self):
        window = self._window()
        self.assertFalse(hasattr(window, "name_edit"))
        self.assertFalse(hasattr(window, "target_combo"))
        window.properties_tabs.setCurrentIndex(window.cockpit_tab_index)
        self.assertEqual(window._tab_compatibility[window.cockpit_tab][0], "openneoua")
        self.assertFalse(hasattr(window, "compat_section"))

    def test_51_overlapping_spheres_cycle_on_repeated_clicks(self):
        viewport = CollisionViewport()
        viewport.resize(500, 350)
        spheres = [
            CollisionSphere(OPENNEOUA, radius=0.7),
            CollisionSphere(OPENNEOUA, radius=0.7),
        ]
        viewport.set_collision_spheres(spheres, -1)
        point = viewport._ring_points(spheres[0], 0)[0]
        self.assertEqual(viewport._hit_sphere(point), 0)
        self.assertEqual(viewport._hit_sphere(point), 1)
        self.assertEqual(viewport._hit_sphere(point), 0)

    def test_52_entity_designer_is_a_dedicated_package(self):
        import entity_designer
        from entity_designer import editor
        self.assertTrue(entity_designer.__file__.endswith("__init__.py"))
        self.assertTrue(
            Path(editor.__file__).as_posix().endswith(
                "entity_designer/editor.py"))
        self.assertFalse(
            (Path(editor.__file__).parents[1] / "entity_designer.py").exists())

    def test_53b_sphere_multiselect_syncs_tree_viewport_and_select_all(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        window.add_compound(OPENNEOUA)
        window.add_compound(OPENNEOUA)
        self.assertEqual(
            window.sphere_tree.selectionMode(),
            QAbstractItemView.SelectionMode.ExtendedSelection)

        window._select_sphere(0)
        window._toggle_sphere(2)
        self.assertEqual(window._selected_sphere_indices(), {0, 2})
        self.assertEqual(window._selected, 2)
        selected_tree = {
            item.data(0, editor_common_module._SPHERE_INDEX_ROLE)
            for item in window.sphere_tree.selectedItems()
        }
        self.assertEqual(selected_tree, {0, 2})
        self.assertEqual(
            window.viewport._collision_selected_indices, {0, 2})

        window.select_all_spheres()
        self.assertEqual(window._selected_sphere_indices(), {0, 1, 2})
        self.assertEqual(
            window.viewport._collision_selected_indices, {0, 1, 2})
        self.assertTrue(window.select_all_spheres_button.isEnabled())

    def test_53c_nudge_moves_all_selected_compound_spheres_once(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, 1, 2, 3, 10),
            CollisionSphere(OPENNEOUA, 4, 5, 6, 10),
            CollisionSphere(OPENNEOUA, 7, 8, 9, 10),
        ]
        window._selected = 0
        window._selected_spheres = {0, 2}
        window._sync_all()
        window.move_strength_spin.setValue(5)
        before = [sphere.center for sphere in window.project.compound]

        window._gizmo_nudge((1, 0, 0))

        self.assertEqual(window.project.compound[0].x, before[0][0] + 5)
        self.assertEqual(window.project.compound[1].center, before[1])
        self.assertEqual(window.project.compound[2].x, before[2][0] + 5)
        window.undo()
        self.assertEqual(
            [sphere.center for sphere in window.project.compound], before)

    def test_53d_ctrl_click_toggles_and_ctrl_drag_emits_marquee_selection(self):
        viewport = CollisionViewport()
        self.addCleanup(viewport.close)
        viewport.resize(500, 350)
        sphere = CollisionSphere(OPENNEOUA, radius=0.7)
        viewport.set_collision_spheres([sphere], -1)
        center = viewport._project(viewport._camera_vertex(sphere.center))
        toggled = []
        boxed = []
        viewport.sphereToggleRequested.connect(toggled.append)
        viewport.sphereBoxSelectionRequested.connect(
            lambda indices, additive: boxed.append((set(indices), additive)))

        press = QMouseEvent(
            QEvent.Type.MouseButtonPress, center, center, center,
            Qt.MouseButton.LeftButton, Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.ControlModifier)
        viewport.mousePressEvent(press)
        release = QMouseEvent(
            QEvent.Type.MouseButtonRelease, center, center, center,
            Qt.MouseButton.LeftButton, Qt.MouseButton.NoButton,
            Qt.KeyboardModifier.ControlModifier)
        viewport.mouseReleaseEvent(release)
        self.assertEqual(toggled, [0])

        start = QPointF(20, 20)
        end = QPointF(140, 130)
        press = QMouseEvent(
            QEvent.Type.MouseButtonPress, start, start, start,
            Qt.MouseButton.LeftButton, Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.ControlModifier)
        viewport.mousePressEvent(press)
        move = QMouseEvent(
            QEvent.Type.MouseMove, end, end, end,
            Qt.MouseButton.NoButton, Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.ControlModifier)
        with patch.object(
                viewport, "_sphere_selection_in_box",
                return_value={0}):
            viewport.mouseMoveEvent(move)
            release = QMouseEvent(
                QEvent.Type.MouseButtonRelease, end, end, end,
                Qt.MouseButton.LeftButton, Qt.MouseButton.NoButton,
                Qt.KeyboardModifier.ControlModifier)
            viewport.mouseReleaseEvent(release)
        self.assertEqual(boxed, [({0}, True)])

    def test_53e_radius_column_is_read_only_and_uses_controls_below(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        self.assertEqual(
            window.sphere_tree.editTriggers(),
            QAbstractItemView.EditTrigger.NoEditTriggers)
        item = window.sphere_tree.topLevelItem(0)
        self.assertFalse(bool(item.flags() & Qt.ItemFlag.ItemIsEditable))
        self.assertEqual(item.toolTip(1), "")

    def test_53f_context_click_selected_viewport_sphere_preserves_group(self):
        viewport = CollisionViewport()
        self.addCleanup(viewport.close)
        viewport.set_collision_spheres(
            [CollisionSphere(OPENNEOUA, radius=10),
             CollisionSphere(OPENNEOUA, x=30, radius=10),
             CollisionSphere(OPENNEOUA, x=60, radius=10)],
            selected=0, selected_indices={0, 1})
        picked = []
        context = []
        viewport.spherePicked.connect(picked.append)
        viewport.sphereContextMenuRequested.connect(
            lambda index, pos: context.append(index))
        pos = QPointF(40, 40)

        _right_click(viewport, pos, 1)
        self.assertEqual(picked, [])
        self.assertEqual(context, [1])
        self.assertEqual(viewport._collision_selected_indices, {0, 1})

        _right_click(viewport, pos, 2)
        self.assertEqual(picked, [2])
        self.assertEqual(context, [1, 2])

        _right_click(viewport, pos, -1)
        self.assertEqual(picked, [2])
        self.assertEqual(context, [1, 2, -1])

    def test_53fa_right_drag_pans_camera_and_skips_context_menu(self):
        viewport = CollisionViewport()
        self.addCleanup(viewport.close)
        viewport.resize(500, 350)
        viewport.set_collision_spheres(
            [CollisionSphere(OPENNEOUA, radius=10)], selected=-1)
        context = []
        viewport.sphereContextMenuRequested.connect(
            lambda index, pos: context.append(index))
        start = QPointF(40, 40)
        end = QPointF(90, 70)
        pan_before = QPointF(viewport._pan)

        press = QMouseEvent(
            QEvent.Type.MouseButtonPress, start, start, start,
            Qt.MouseButton.RightButton, Qt.MouseButton.RightButton,
            Qt.KeyboardModifier.NoModifier)
        viewport.mousePressEvent(press)
        move = QMouseEvent(
            QEvent.Type.MouseMove, end, end, end,
            Qt.MouseButton.NoButton, Qt.MouseButton.RightButton,
            Qt.KeyboardModifier.NoModifier)
        viewport.mouseMoveEvent(move)
        release = QMouseEvent(
            QEvent.Type.MouseButtonRelease, end, end, end,
            Qt.MouseButton.RightButton, Qt.MouseButton.NoButton,
            Qt.KeyboardModifier.NoModifier)
        viewport.mouseReleaseEvent(release)

        self.assertEqual(context, [])
        self.assertEqual(viewport._pan, pan_before + QPointF(50.0, 30.0))
        self.assertFalse(viewport._camera_interacting)

    def test_53g_duplicate_sphere_duplicates_entire_multiselection(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, x=10, radius=10),
            CollisionSphere(OPENNEOUA, x=20, radius=20),
            CollisionSphere(OPENNEOUA, x=30, radius=30),
        ]
        window._selected = 0
        window._selected_spheres = {0, 2}
        window._sync_all()

        window.duplicate_sphere()

        self.assertEqual(len(window.project.compound), 5)
        self.assertEqual(
            [sphere.x for sphere in window.project.compound],
            [10, 10, 20, 30, 30])
        self.assertEqual(window._selected_sphere_indices(), {1, 4})
        window.undo()
        self.assertEqual(
            [sphere.x for sphere in window.project.compound], [10, 20, 30])

    def test_53h_delete_sphere_deletes_all_selected_spheres(self):
        window = self._window()
        window.project.legacy = CollisionSphere(LEGACY, radius=40)
        window.project.compound = [
            CollisionSphere(OPENNEOUA, x=10, radius=10),
            CollisionSphere(OPENNEOUA, x=20, radius=20),
            CollisionSphere(OPENNEOUA, x=30, radius=30),
        ]
        window._selected = 0
        window._selected_spheres = {0, 1, 2, 3}
        window._sync_all()

        window.delete_sphere()

        self.assertEqual(window.project.spheres(), [])
        self.assertEqual(window._selected_sphere_indices(), set())
        window.undo()
        self.assertIsNotNone(window.project.legacy)
        self.assertEqual(len(window.project.compound), 3)

    def test_53i_mirror_sphere_mirrors_entire_multiselection(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, x=10, radius=10),
            CollisionSphere(OPENNEOUA, x=20, radius=20),
            CollisionSphere(OPENNEOUA, x=30, radius=30),
        ]
        window._selected = 0
        window._selected_spheres = {0, 2}
        window._sync_all()

        window.mirror_selected_sphere("x")

        self.assertEqual(
            [sphere.x for sphere in window.project.compound],
            [10, -10, 20, 30, -30])
        self.assertEqual(window._selected_sphere_indices(), {1, 4})

    def test_53j_change_type_applies_to_valid_multiselection(self):
        window = self._window()
        legacy = CollisionSphere(LEGACY, radius=40)
        vehicle = CollisionSphere(OPENNEOUA, x=10, radius=10)
        window.project.legacy = legacy
        window.project.compound = [vehicle]
        window._selected = 0
        window._selected_spheres = {0, 1}
        window._sync_all()

        window.change_sphere_type(OPENNEOUA)

        self.assertIsNone(window.project.legacy)
        self.assertEqual(len(window.project.compound), 2)
        self.assertTrue(
            all(sphere.category == OPENNEOUA
                for sphere in window.project.compound))
        self.assertEqual(window._selected_sphere_indices(), {0, 1})

    def test_53k_multiselect_disables_ambiguous_common_radius_controls(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, radius=10),
            CollisionSphere(OPENNEOUA, radius=20),
        ]
        window._selected = 0
        window._selected_spheres = {0, 1}
        window._sync_all()
        self.assertFalse(window.radius_spin.isEnabled())
        self.assertFalse(window.radius_slider.isEnabled())
        self.assertIn("different radii", window.radius_spin.toolTip())
        self.assertEqual(
            window.selected_element_label.text(),
            "2 Collision Spheres Selected")

    def test_53ka_equal_radius_multiselect_edits_every_selected_sphere(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, radius=10),
            CollisionSphere(OPENNEOUA, radius=10),
            CollisionSphere(OPENNEOUA, radius=30),
        ]
        window._selected = 0
        window._selected_spheres = {0, 1}
        window._sync_all()
        self.assertTrue(window.radius_spin.isEnabled())
        self.assertTrue(window.radius_slider.isEnabled())

        window.radius_spin.setValue(12.5)
        window._finish_radius_spin_edit()
        self.assertEqual(
            [sphere.radius for sphere in window.project.compound],
            [12.5, 12.5, 30])
        window.undo()
        self.assertEqual(
            [sphere.radius for sphere in window.project.compound],
            [10, 10, 30])

        window._begin_radius_slider()
        window.radius_slider.setValue(window._radius_to_slider(18))
        window._finish_radius_slider()
        self.assertEqual(window.project.compound[0].radius,
                         window.project.compound[1].radius)
        self.assertEqual(window.project.compound[2].radius, 30)

    def test_53l_tree_right_click_selected_row_keeps_multiselection(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, radius=10),
            CollisionSphere(OPENNEOUA, radius=20),
            CollisionSphere(OPENNEOUA, radius=30),
        ]
        window._selected = 0
        window._selected_spheres = {0, 1}
        window._sync_all()
        window.sphere_tree.resize(500, 240)
        window.sphere_tree.show()
        self.app.processEvents()
        item = window.sphere_tree.topLevelItem(1)
        rect = window.sphere_tree.visualItemRect(item)
        pos = QPointF(rect.center())
        event = QMouseEvent(
            QEvent.Type.MouseButtonPress, pos, pos, pos,
            Qt.MouseButton.RightButton, Qt.MouseButton.RightButton,
            Qt.KeyboardModifier.NoModifier)

        window.sphere_tree.mousePressEvent(event)

        selected = {
            row.data(0, editor_common_module._SPHERE_INDEX_ROLE)
            for row in window.sphere_tree.selectedItems()
        }
        self.assertEqual(selected, {0, 1})
        self.assertEqual(window._selected_sphere_indices(), {0, 1})

    def test_53m_visibility_toggle_applies_to_complete_multiselection(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, radius=10, visible=True),
            CollisionSphere(OPENNEOUA, radius=20, visible=False),
            CollisionSphere(OPENNEOUA, radius=30, visible=True),
        ]
        window._selected = 0
        window._selected_spheres = {0, 1}
        window._sync_all()

        window.hide_spheres_button.click()

        self.assertFalse(window.project.compound[0].visible)
        self.assertFalse(window.project.compound[1].visible)
        self.assertTrue(window.project.compound[2].visible)

    def test_53n_hide_button_toggles_complete_multiselection(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, radius=10, visible=True),
            CollisionSphere(OPENNEOUA, radius=20, visible=True),
            CollisionSphere(OPENNEOUA, radius=30, visible=True),
        ]
        window._selected = 0
        window._selected_spheres = {0, 1}
        window._sync_all()

        self.assertEqual(window.hide_spheres_button.text(), "Hide Spheres")
        window.hide_spheres_button.click()
        self.assertFalse(window.project.compound[0].visible)
        self.assertFalse(window.project.compound[1].visible)
        self.assertTrue(window.project.compound[2].visible)
        self.assertEqual(window.hide_spheres_button.text(), "Show Spheres")
        window.hide_spheres_button.click()
        self.assertTrue(window.project.compound[0].visible)
        self.assertTrue(window.project.compound[1].visible)

    def test_53na_hide_all_button_toggles_every_sphere(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, radius=10, visible=True),
            CollisionSphere(OPENNEOUA, radius=20, visible=False),
            CollisionSphere(OPENNEOUA, radius=30, visible=True),
        ]
        window._selected = 0
        window._selected_spheres = {0}
        window._sync_all()

        self.assertEqual(
            window.hide_all_spheres_button.text(), "Hide All Spheres")
        window.hide_all_spheres_button.click()
        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [False, False, False])
        self.assertEqual(
            window.hide_all_spheres_button.text(), "Show All Spheres")

        window.hide_all_spheres_button.click()
        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [True, True, True])
        self.assertEqual(
            window.hide_all_spheres_button.text(), "Hide All Spheres")

    def test_53o_isolate_button_toggles_isolate_and_unisolate(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, radius=10, visible=True),
            CollisionSphere(OPENNEOUA, radius=20, visible=True),
            CollisionSphere(OPENNEOUA, radius=30, visible=True),
        ]
        window._selected = 1
        window._selected_spheres = {1}
        window._sync_all()

        self.assertTrue(window.isolate_sphere_button.isEnabled())
        self.assertEqual(window.isolate_sphere_button.text(), "Isolate Sphere")
        window.isolate_sphere_button.click()
        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [False, True, False])
        self.assertEqual(
            window.isolate_sphere_button.text(), "Unisolate Sphere")

        window.isolate_sphere_button.click()
        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [True, True, True])
        self.assertEqual(window.isolate_sphere_button.text(), "Isolate Sphere")

    def test_53ob_new_sphere_keeps_active_isolation_coherent(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, radius=10),
            CollisionSphere(OPENNEOUA, radius=20),
            CollisionSphere(OPENNEOUA, radius=30),
        ]
        window._selected = 1
        window._selected_spheres = {1}
        window._sync_all()
        window.isolate_sphere_button.click()

        self.assertTrue(window.project.sphere_isolation_active)
        window.add_compound(OPENNEOUA)

        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [False, True, False, True])
        self.assertTrue(window.project.sphere_isolation_active)
        self.assertTrue(window.isolate_sphere_button.isEnabled())
        self.assertEqual(
            window.isolate_sphere_button.text(), "Unisolate Sphere")

        window.isolate_sphere_button.click()
        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [True, True, True, True])
        self.assertFalse(window.project.sphere_isolation_active)

    def test_53oc_isolation_state_survives_undo_redo(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, radius=10),
            CollisionSphere(OPENNEOUA, radius=20),
            CollisionSphere(OPENNEOUA, radius=30),
        ]
        window._selected = 1
        window._selected_spheres = {1}
        window._sync_all()

        window.isolate_sphere_button.click()
        window.add_compound(OPENNEOUA)
        self.assertTrue(window.project.sphere_isolation_active)

        window.undo()
        self.assertTrue(window.project.sphere_isolation_active)
        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [False, True, False])

        window.undo()
        self.assertFalse(window.project.sphere_isolation_active)
        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [True, True, True])

        window.redo()
        self.assertTrue(window.project.sphere_isolation_active)
        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [False, True, False])

    def test_53oa_isolate_button_supports_multiselection(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA),
            CollisionSphere(OPENNEOUA),
            CollisionSphere(OPENNEOUA),
        ]
        window._selected = 0
        window._selected_spheres = {0, 1}
        window._sync_all()

        self.assertTrue(window.isolate_sphere_button.isEnabled())
        self.assertEqual(window.isolate_sphere_button.text(), "Isolate Spheres")
        window.isolate_sphere_button.click()
        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [True, True, False])
        window.undo()
        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [True, True, True])

    def test_53oab_context_menu_isolates_complete_multiselection(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA),
            CollisionSphere(OPENNEOUA),
            CollisionSphere(OPENNEOUA),
        ]
        window._selected = 0
        window._selected_spheres = {0, 1}
        window._sync_all()

        menu = window._create_sphere_context_menu(0)
        self.assertIn("Change Sphere Types",
                      [action.text() for action in menu.actions()])
        self.assertIn("Mirror Selected Spheres",
                      [action.text() for action in menu.actions()])
        self.assertEqual(window.change_type_button.text(),
                         "Change Sphere Types")
        self.assertEqual(window.mirror_sphere_button.text(),
                         "Mirror Selected Spheres")
        self.assertEqual(window.transform_box.title(),
                         "Move Collision Spheres")
        action = next(action for action in menu.actions()
                      if action.text() == "Isolate Spheres")
        action.trigger()
        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [True, True, False])

    def test_53o_sphere_context_menu_exposes_hide_and_show(self):
        window = self._window()
        window.project.compound = [CollisionSphere(OPENNEOUA, visible=True)]
        window._selected = 0
        window._selected_spheres = {0}
        window._sync_all()
        menu = window._create_sphere_context_menu(0)
        self.assertIn("Hide Sphere", [action.text() for action in menu.actions()])
        self.assertIn(
            "Hide All Spheres", [action.text() for action in menu.actions()])
        self.assertIn(
            "Show All Spheres", [action.text() for action in menu.actions()])

        window._toggle_selected_sphere_visibility()
        menu = window._create_sphere_context_menu(0)
        self.assertIn("Show Sphere", [action.text() for action in menu.actions()])

    def test_53p_context_menu_isolate_sphere_hides_every_other_sphere(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, radius=10, visible=True),
            CollisionSphere(OPENNEOUA, radius=20, visible=False),
            CollisionSphere(OPENNEOUA, radius=30, visible=True),
        ]
        window._selected = 1
        window._selected_spheres = {1}
        window._sync_all()

        menu = window._create_sphere_context_menu(1)
        action = next(
            action for action in menu.actions()
            if action.text() == "Isolate Sphere")
        action.trigger()

        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [False, True, False])

    def test_53q_context_menu_isolate_sphere_only_appears_on_sphere(self):
        window = self._window()
        window.project.compound = [CollisionSphere(OPENNEOUA)]
        window._selected = -1
        window._selected_spheres.clear()
        window._sync_all()

        menu = window._create_sphere_context_menu(-1)
        self.assertNotIn(
            "Isolate Sphere", [action.text() for action in menu.actions()])

    def test_53r_context_menu_unisolate_sphere_restores_all_spheres(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, radius=10, visible=False),
            CollisionSphere(OPENNEOUA, radius=20, visible=True),
            CollisionSphere(OPENNEOUA, radius=30, visible=False),
        ]
        window.project.sphere_isolation_active = True
        window._selected = 1
        window._selected_spheres = {1}
        window._sync_all()

        menu = window._create_sphere_context_menu(1)
        action = next(
            action for action in menu.actions()
            if action.text() == "Unisolate Sphere")
        action.trigger()

        self.assertEqual(
            [sphere.visible for sphere in window.project.compound],
            [True, True, True])

    def test_53p_sphere_table_shows_xyz_and_hidden_state(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, 12.5, -3.25, 7.0, 20, False)]
        window._selected = 0
        window._selected_spheres = {0}
        window._sync_all()
        row = window.sphere_tree.topLevelItem(0)
        self.assertEqual(
            [row.text(index) for index in range(2, 7)],
            ["Hidden", "12.5", "-3.25", "7", "0"],
        )

    def test_54_move_strength_accepts_manual_values(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        window.move_strength_spin.setValue(1200)
        window._gizmo_nudge((1, 0, 0))
        self.assertEqual(window.project.compound[0].x, 1200.0)
        self.assertEqual(window.move_strength_slider.maximum(), 1200)
        window.move_strength_spin.setValue(12)
        self.assertEqual(window.move_strength_slider.maximum(), 500)

    def test_55_compound_disables_legacy_preview_and_f10_red_sphere(self):
        project = CollisionProject(
            name="Weasel", source_model="weasel.sklt",
            legacy=CollisionSphere(LEGACY, radius=90),
            compound=[
                CollisionSphere(
                    OPENNEOUA, 2.459262, -3.46734, 57.795378, 59),
                CollisionSphere(
                    OPENNEOUA, -0.805237, -4.454739, -3.599648, 59),
                CollisionSphere(OPENNEOUA, 0, -9.5, 11.5, 90),
            ],
        )
        self.assertAlmostEqual(effective_runtime_radius(project), 116.95, 1)
        window = self._window()
        window.project = project
        window._selected = 0
        window._sync_all()
        legacy_preview = window.viewport._collision_spheres[0]
        self.assertEqual(legacy_preview.radius, 90)
        self.assertFalse(legacy_preview.visible)
        self.assertEqual(window.sphere_tree.topLevelItem(0).text(1), "90")
        self.assertIn("disabled", window.runtime_radius_value.text().lower())
        self.assertNotIn("117", window.runtime_radius_value.text())

    def test_55b_compound_broad_extent_ignores_larger_legacy_radius(self):
        project = CollisionProject(
            legacy=CollisionSphere(LEGACY, radius=200),
            compound=[CollisionSphere(OPENNEOUA, 0, 0, 0, 10)],
        )
        self.assertEqual(effective_runtime_radius(project), 10)
        project.compound.clear()
        self.assertEqual(effective_runtime_radius(project), 200)

    def test_56_selected_panel_is_compact_and_index_is_in_table(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        self.assertTrue(window.type_value.isHidden())
        self.assertTrue(window.index_value.isHidden())
        self.assertEqual(window.sphere_tree.columnCount(), 7)
        self.assertEqual(
            [window.sphere_tree.headerItem().text(index) for index in range(7)],
            ["Sphere", "Radius", "Visible", "X", "Y", "Z", "Index"],
        )
        header = window.sphere_tree.header()
        self.assertFalse(header.stretchLastSection())
        self.assertEqual(
            header.sectionResizeMode(0), QHeaderView.ResizeMode.Interactive)
        self.assertEqual(
            header.sectionResizeMode(6), QHeaderView.ResizeMode.Fixed)
        self.assertLessEqual(window.sphere_tree.columnWidth(6), 48)
        self.assertFalse(window.sphere_tree.rootIsDecorated())
        self.assertEqual(window.sphere_tree.indentation(), 0)

    def test_57_vp_values_are_right_aligned_without_widening_panel(self):
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=_family()):
            window.open_base("sample.base")
        item = window.model_tree.topLevelItem(0)
        alignment = item.textAlignment(1)
        self.assertTrue(alignment & int(Qt.AlignmentFlag.AlignRight))
        self.assertGreaterEqual(window.main_splitter.widget(0).minimumWidth(), 230)
        self.assertLessEqual(window.main_splitter.widget(0).maximumWidth(), 600)
        self.assertFalse(window.model_tree.header().stretchLastSection())
        self.assertEqual(item.toolTip(0), "models/root.sklt")

    def test_58_collision_compatibility_is_explained_in_the_box(self):
        window = self._window()
        window.properties_tabs.setCurrentIndex(window.collision_tab_index)
        from studio.ui.shell import compatibility_entries
        title = window.properties_tabs.tabText(window.collision_tab_index)
        _, level, note = next(entry for entry in compatibility_entries(window, "entity_designer")
                              if entry[0] == title)
        self.assertEqual(level, "mixed")
        self.assertIn("vanilla Urban Assault", note)
        self.assertIn("Legacy Radius", note)
        self.assertIn("OpenNeoUA", note)

    def test_59_model_preview_scale_defaults_to_identity(self):
        window = self._window()
        self.assertEqual(
            (window.project.model_scale_x, window.project.model_scale_y,
             window.project.model_scale_z),
            (1.0, 1.0, 1.0))
        self.assertEqual(window.viewport.model_preview_scale, (1.0, 1.0, 1.0))
        self.assertEqual(window.model_scale_x_spin.value(), 1.0)
        self.assertEqual(window.model_scale_y_spin.value(), 1.0)
        self.assertEqual(window.model_scale_z_spin.value(), 1.0)

    def test_60_model_preview_scale_changes_model_not_collision_spheres(self):
        family = _family()
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=family):
            window.open_base("sample.base")
        window.add_compound(OPENNEOUA)
        sphere_before = window.project.compound[0].clone()
        source_points = list(family.root_object.skeleton.points)
        window.model_scale_x_spin.setValue(2.0)
        window.model_scale_y_spin.setValue(1.5)
        window.model_scale_z_spin.setValue(0.5)
        self.assertEqual(window.viewport.model_preview_scale, (2.0, 1.5, 0.5))
        self.assertEqual(window.project.compound[0].center, sphere_before.center)
        self.assertEqual(window.project.compound[0].radius, sphere_before.radius)
        self.assertEqual(family.root_object.skeleton.points, source_points)
        bounds = window._model_bounds()
        self.assertEqual(bounds, (-4.0, -1.5, -0.5, 4.0, 3.0, 0.5))

    def test_61_generator_geometry_ignores_model_preview_scale(self):
        family = _family()
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=family):
            window.open_base("sample.base")
        triangles_before = window.viewport.local_owner_triangles(
            window._current_owner)
        window.model_scale_x_spin.setValue(3.0)
        window.model_scale_y_spin.setValue(1.0)
        window.model_scale_z_spin.setValue(1.0)
        triangles_after = window.viewport.local_owner_triangles(
            window._current_owner)
        self.assertEqual(triangles_after, triangles_before)

    def test_62_model_preview_scale_is_undoable_and_resettable(self):
        window = self._window()
        window.model_scale_x_spin.setValue(2.0)
        self.assertEqual(window.project.model_scale_x, 2.0)
        window.undo()
        self.assertEqual(window.project.model_scale_x, 1.0)
        window.redo()
        self.assertEqual(window.project.model_scale_x, 2.0)
        window._reset_model_preview_scale()
        self.assertEqual(
            (window.project.model_scale_x, window.project.model_scale_y,
             window.project.model_scale_z),
            (1.0, 1.0, 1.0))

    def test_63_collision_export_does_not_emit_preview_scale(self):
        project = _mixed_project()
        project.model_scale_x = 2.0
        project.model_scale_y = 1.5
        project.model_scale_z = 0.5
        output = export_collision_text(project)
        self.assertNotIn("vp_scale", output)
        self.assertNotIn("model_scale", output)
        self.assertIn("coll_num = 2", output)

    def test_64_project_summary_reports_visual_preview_scale(self):
        window = self._window()
        window.model_scale_x_spin.setValue(2.0)
        window.model_scale_y_spin.setValue(1.5)
        labels = [
            action.text() for action in window.project_summary_menu.actions()]
        self.assertIn("Model preview scale: X 2  Y 1.5  Z 1", labels)

    def test_65_change_sphere_type_uses_explicit_target_menu(self):
        window = self._window()
        window.add_legacy()
        window.add_compound(OPENNEOUA)
        window.change_sphere_type(OPENNEOUA)
        self.assertEqual(window.project.compound[0].category, OPENNEOUA)
        window.change_sphere_type(LEGACY)
        self.assertEqual(window.project.compound[0].category, OPENNEOUA)
        self.assertIsNotNone(window.project.legacy)
        window._select_sphere(0)
        window.change_sphere_type(OPENNEOUA)
        self.assertIsNone(window.project.legacy)
        self.assertEqual(window.project.compound[0].category, OPENNEOUA)
        window.change_sphere_type(OPENNEOUA)
        self.assertEqual(window.project.compound[0].category, OPENNEOUA)

    def test_66_radius_spin_updates_preview_while_value_changes(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        window.radius_spin.setValue(123)
        self.assertEqual(window.project.compound[0].radius, 123.0)
        self.assertEqual(window.viewport._collision_spheres[0].radius, 123.0)
        self.assertEqual(window.sphere_tree.topLevelItem(0).text(1), "123")
        window._finish_radius_spin_edit()
        window.undo()
        self.assertNotEqual(window.project.compound[0].radius, 123.0)

    def test_67_arrow_keys_request_nudges_at_current_strength(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        window.move_strength_spin.setValue(7)
        for key in (Qt.Key.Key_Right, Qt.Key.Key_Down):
            event = QKeyEvent(
                QEvent.Type.KeyPress, key,
                Qt.KeyboardModifier.NoModifier)
            QApplication.sendEvent(window.viewport, event)
        self.assertEqual(window.project.compound[0].center, (7.0, 0.0, 7.0))

    def test_68_model_preview_scale_uses_full_width_toolbar(self):
        window = self._window()
        toolbar = window.findChild(QToolBar, "modelPreviewScaleTools")
        self.assertIsNotNone(toolbar)
        window.resize(1920, 800)
        window.show()
        self.app.processEvents()
        self.assertFalse(window.toolBarBreak(toolbar))
        self.assertEqual(window.reset_model_scale_button.text(), "Reset")
        for spin in (
                window.model_scale_x_spin, window.model_scale_y_spin,
                window.model_scale_z_spin):
            self.assertEqual(spin.minimumWidth(), spin.maximumWidth())
            self.assertEqual(spin.width(), window.model_scale_x_spin.width())
            self.assertTrue(spin.isVisible())
            self.assertEqual(spin.decimals(), 2)
        window.model_scale_x_spin.setValue(1.2)
        self.assertNotIn("00", window.model_scale_x_spin.text())
        self.assertIs(window.model_preview_scale_box, toolbar)

    def test_69_mirror_selected_sphere_supports_all_three_axes(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, 2.5, -3.0, 4.5, 10)]
        window._selected = 0
        window._sync_all()
        window.mirror_selected_sphere("x")
        self.assertEqual(window.project.compound[1].center, (-2.5, -3.0, 4.5))
        window.mirror_selected_sphere("y")
        self.assertEqual(window.project.compound[2].center, (-2.5, 3.0, 4.5))
        window.mirror_selected_sphere("z")
        self.assertEqual(window.project.compound[3].center, (-2.5, 3.0, -4.5))

    def test_70_change_type_and_mirror_use_explicit_submenus(self):
        window = self._window()
        window.add_compound(OPENNEOUA)
        change_labels = [
            action.text() for action in window.change_type_button.menu().actions()]
        self.assertEqual(change_labels, [
            "Change to Legacy Radius",
            "Change to OpenNeoUA Collision",
        ])
        self.assertEqual(window.change_type_button.text(), "Change Sphere Type")
        self.assertEqual(window.mirror_sphere_button.text(), "Mirror Selected Sphere")
        context = window._create_sphere_context_menu(0)
        submenus = {
            action.text(): action.menu() for action in context.actions()
            if action.menu() is not None
        }
        self.assertIn("Change Sphere Type", submenus)
        self.assertIn("Mirror Selected Sphere", submenus)
        self.assertEqual(
            [action.text() for action in
             submenus["Change Sphere Type"].actions()], change_labels)

    def test_71_selected_sphere_keeps_thick_color_inside_white_halo(self):
        self.assertGreater(
            CollisionViewport.SELECTED_COLOR_WIDTH, 1.0)
        self.assertGreater(
            CollisionViewport.SELECTED_HALO_WIDTH,
            CollisionViewport.SELECTED_COLOR_WIDTH)
        self.assertGreaterEqual(
            CollisionViewport.SELECTED_HALO_WIDTH
            - CollisionViewport.SELECTED_COLOR_WIDTH, 2.0)


    def test_72_overeof_defaults_to_unmanaged_vehicle_ground_preview(self):
        window = self._window()
        self.assertFalse(window.project.overeof_enabled)
        self.assertEqual(window.project.overeof, 0.0)
        self.assertEqual(window.viewport.overeof_preview_offset, 0.0)
        self.assertEqual(
            window.ground_alignment_box.title(), "Ground Alignment")
        self.assertEqual(window.ground_alignment_notice.text(), "")
        self.assertTrue(window.ground_alignment_notice.isHidden())
        self.assertIn("Show Ground Simulation", window.viewpoint_actions)
        self.assertIn("Show Overeof", window.viewpoint_actions)
        self.assertTrue(window.viewpoint_actions["Show Overeof"].isChecked())

    def test_73_vehicle_export_includes_overeof_only_when_enabled(self):
        project = CollisionProject(
            name="Tank", source_model="tank.sklt",
            target_category=VEHICLE,
            overeof_enabled=True, overeof=12.5,
            compound=[CollisionSphere(OPENNEOUA, 0, 0, 0, 20)],
        )
        output = export_collision_text(project)
        self.assertIn("overeof = 12.5", output)
        project.overeof_enabled = False
        self.assertNotIn("overeof", export_collision_text(project))
        project.overeof_enabled = True
        project.target_category = WEAPON
        self.assertNotIn("overeof", export_collision_text(project))

    def test_74_import_overeof_ignores_commented_values(self):
        text = (
            "new_vehicle 8\n ; overeof = 99\n overeof = 12.5\n"
            " coll_num = 0\nend\n")
        block = find_script_blocks(text)[0]
        enabled, value = import_overeof_block(text, block)
        self.assertTrue(enabled)
        self.assertEqual(value, 12.5)
        commented = "new_vehicle 8\n ; overeof = 99\nend\n"
        enabled, value = import_overeof_block(
            commented, find_script_blocks(commented)[0])
        self.assertFalse(enabled)
        self.assertEqual(value, 0.0)

    def test_75_script_update_manages_overeof_only_when_explicit(self):
        text = (
            "new_vehicle 3\n radius = 35\n overeof = 7\n"
            " coll_num = 0\nend\n")
        project = CollisionProject(
            name="Unit", source_model="unit.sklt",
            target_category=VEHICLE,
            overeof_enabled=True, overeof=14,
        )
        updated, _preview, _name = plan_script_update(
            text, "new_vehicle", 3, project)
        self.assertIn("overeof = 14", updated)
        project.overeof_enabled = False
        preserved, _preview, _name = plan_script_update(
            text, "new_vehicle", 3, project)
        self.assertIn("overeof = 7", preserved)
        self.assertNotIn("disabled: overeof", preserved)

    def test_76_overeof_moves_preview_model_and_spheres_not_authored_data(self):
        family = _family()
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=family):
            window.open_base("sample.base")
        window.project.compound = [
            CollisionSphere(OPENNEOUA, 1.0, 2.0, 3.0, 4.0)]
        window.project.overeof_enabled = True
        window.project.overeof = 12.0
        source_vertex_y = (
            window.viewport._model_preview_base_faces[0][0][1])
        window._sync_all()
        self.assertEqual(window.viewport.overeof_preview_offset, -12.0)
        self.assertEqual(
            window.viewport._faces[0].vertices[0][1], source_vertex_y - 12.0)
        self.assertEqual(window.project.compound[0].y, 2.0)
        self.assertEqual(window.viewport._collision_spheres[0].y, -10.0)
        self.assertEqual(
            window._model_bounds(),
            (-2.0, -1.0, -1.0, 2.0, 2.0, 1.0))

    def test_77_suggest_overeof_uses_scaled_lowest_model_point(self):
        family = _family()
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=family):
            window.open_base("sample.base")
        window.model_scale_y_spin.setValue(1.5)
        window._suggest_overeof_from_bounds()
        self.assertTrue(window.project.overeof_enabled)
        self.assertEqual(window.project.overeof, 3.0)
        self.assertEqual(window.viewport.overeof_preview_offset, -3.0)
        window.undo()
        self.assertFalse(window.project.overeof_enabled)
        self.assertEqual(window.project.overeof, 0.0)

    def test_ground_profile_tracks_bounds_scale_overeof_and_reset(self):
        window = self._window()
        profile = window.ground_profile
        self.assertIsNone(profile.bounds)
        with patch("entity_designer.load_asset_family", return_value=_family()):
            window.open_base("sample.base")
        self.assertEqual(profile.bounds[4], 2.0)
        self.assertFalse(profile.authored)
        self.assertEqual(profile.overeof, 0.0)
        window.model_scale_y_spin.setValue(1.5)
        self.assertEqual(profile.bounds[4], 3.0)
        window.overeof_check.setChecked(True)
        for value, status in ((2.0, "Below ground: 1"),
                              (3.0, "Touching ground"),
                              (4.0, "Above ground: 1")):
            window.overeof_spin.setValue(value)
            self.assertEqual(profile.overeof - profile.bounds[4], value - 3.0)
            self.assertEqual(profile.contact_status()[0], status)
            image = QImage(400, 240, QImage.Format.Format_ARGB32)
            profile.resize(image.size())
            profile.render(image)
        window._reset_overeof()
        self.assertFalse(profile.authored)
        self.assertEqual(profile.overeof, 0.0)

    def test_ground_profile_and_auto_ignore_additive_effects_and_unused_points(self):
        family = _family()
        model = family.root_object
        model.skeleton.points = [
            (-2, -10, 0), (-2, 20, 0), (2, 20, 0),
            (-1, -10, 0), (-1, 40, 0), (1, 40, 0),
            (0, 90, 0),  # No polygon uses this point.
        ]
        model.skeleton.polygons = [[0, 1, 2], [3, 4, 5]]
        model.materials = [
            MaterialGroup("body", block=AmeshBlock(polflags=0),
                          faces=[(0, [], 0)]),
            MaterialGroup("effect", block=AmeshBlock(polflags=0x80),
                          faces=[(1, [], 0)]),
        ]
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=family):
            window.open_base("sample.base")
        window.overeof_check.setChecked(True)
        window.overeof_spin.setValue(39)
        self.assertEqual(window.ground_profile.bounds[4], 20)
        self.assertEqual(window.ground_profile.contact_status()[0],
                         "Above ground: 19")
        window._suggest_overeof_from_bounds()
        self.assertEqual(window.project.overeof, 20)
        self.assertEqual(window.ground_profile.contact_status()[0],
                         "Touching ground")
        window.model_scale_y_spin.setValue(1.5)
        self.assertEqual(window.ground_profile.bounds[4], 30)
        window.viewport.set_model_preview_rotation(0, 0, 90)
        window._sync_all()
        self.assertAlmostEqual(window.ground_profile.bounds[4], 3.0)

    def test_ground_profile_marks_additive_only_model_as_estimate(self):
        family = _family()
        family.root_object.materials = [
            MaterialGroup("effect", block=AmeshBlock(polflags=0x80),
                          faces=[(0, [], 0)]),
        ]
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=family):
            window.open_base("sample.base")
        self.assertTrue(window.ground_profile.additive_only)
        self.assertEqual(window.ground_profile.bounds[4], 2)
        window._suggest_overeof_from_bounds()
        self.assertEqual(window.project.overeof, 2)

    def test_ground_tab_shows_automatic_overeof_until_authored(self):
        window = self._window()
        with patch("entity_designer.load_asset_family", return_value=_family()):
            window.open_base("sample.base")
        window._active_script_id = 1
        window.project.compound = [CollisionSphere("openneoua", y=3, radius=9)]
        window._sync_all()
        self.assertIn("Automatic: 12",window.overeof_mode_label.text())
        self.assertEqual(window.overeof_spin.value(), 12)
        self.assertFalse(window.project.overeof_enabled)

        window.overeof_check.setChecked(True)
        self.assertEqual(window.project.overeof, 12)
        self.assertIn("Manual", window.overeof_mode_label.text())

    def test_ground_profile_wheel_updates_overeof_and_undo(self):
        window = self._window()
        profile = window.ground_profile

        def scroll(delta):
            event = QWheelEvent(
                QPointF(20, 80), QPointF(20, 80), QPoint(), QPoint(0, delta),
                Qt.MouseButton.NoButton, Qt.KeyboardModifier.NoModifier,
                Qt.ScrollPhase.NoScrollPhase, False)
            QApplication.sendEvent(profile, event)

        scroll(120)
        self.assertFalse(window.project.overeof_enabled)
        with patch("entity_designer.load_asset_family", return_value=_family()):
            window.open_base("sample.base")
        self.assertEqual(window.suggest_overeof_button.text(), "From model")
        scroll(60)
        self.assertFalse(window.project.overeof_enabled)
        scroll(60)
        self.assertTrue(window.project.overeof_enabled)
        self.assertEqual(window.project.overeof, 1.0)
        self.assertEqual(window.viewport.overeof_preview_offset, -1.0)
        window.undo()
        self.assertFalse(window.project.overeof_enabled)
        self.assertEqual(window.project.overeof, 0.0)
        scroll(-120)
        self.assertEqual(window.project.overeof, -1.0)
        self.assertEqual(window.overeof_spin.value(), -1.0)

    def test_78_overeof_numeric_edit_is_live_undoable_and_resettable(self):
        window = self._window()
        window.overeof_check.setChecked(True)
        revision_before = window.viewport._indexed_render_revision
        window.overeof_spin.setValue(18.5)
        self.assertTrue(window.project.overeof_enabled)
        self.assertEqual(window.project.overeof, 18.5)
        self.assertEqual(window.viewport.overeof_preview_offset, -18.5)
        self.assertGreater(
            window.viewport._indexed_render_revision, revision_before)
        window._finish_overeof_edit()
        window.undo()
        self.assertNotEqual(window.project.overeof, 18.5)
        window._reset_overeof()
        self.assertFalse(window.project.overeof_enabled)
        self.assertEqual(window.project.overeof, 0.0)

    def test_79_weapon_target_hides_ground_editor_and_ground_plane(self):
        window = self._window()
        window.project.target_category = WEAPON
        window.project.overeof_enabled = True
        window.project.overeof = 20.0
        window._sync_all()
        self.assertTrue(window.ground_alignment_box.isHidden())
        self.assertEqual(window.viewport.overeof_preview_offset, 0.0)
        self.assertFalse(window.viewport._ground_alignment_available)

    def test_80_compound_vehicle_without_overeof_gets_safety_warning(self):
        project = CollisionProject(
            name="Unit", source_model="unit.sklt",
            target_category=VEHICLE,
            compound=[CollisionSphere(OPENNEOUA, radius=10)],
        )
        _errors, warnings = validate_project(project, None)
        self.assertTrue(any("Overeof" in warning for warning in warnings))
        project.overeof_enabled = True
        _errors, warnings = validate_project(project, None)
        self.assertFalse(any("Overeof" in warning for warning in warnings))

    def test_81_project_summary_reports_ground_alignment(self):
        window = self._window()
        window.project.overeof_enabled = True
        window.project.overeof = 12.5
        window._sync_all()
        labels = [
            action.text() for action in window.project_summary_menu.actions()]
        self.assertIn("Ground alignment: Overeof 12.5", labels)

    def test_82_overeof_spin_uses_two_visible_decimals(self):
        window = self._window()
        self.assertEqual(window.overeof_spin.decimals(), 2)
        window.overeof_check.setChecked(True)
        window.overeof_spin.setValue(20.0)
        self.assertNotIn("0000", window.overeof_spin.text())

    def test_83_output_actions_live_only_in_file_menus(self):
        window = self._window()
        self.assertIsNone(window.findChild(QToolBar, "collisionTools"))
        self.assertIn(window.copy_output_action, window.file_export_menu.actions())
        self.assertIn(window.import_action, window.file_import_menu.actions())
        self.assertIn(window.apply_script_action, window.file_export_menu.actions())
        self.assertIn(
            window.save_loaded_script_action, window.file_export_menu.actions())
        export_actions = window.file_export_menu.actions()
        self.assertEqual(export_actions[0], window.copy_output_action)
        self.assertEqual(export_actions[1], window.export_collision_shape_action)
        self.assertTrue(export_actions[2].isSeparator())
        self.assertEqual(export_actions[3], window.apply_script_action)
        self.assertEqual(export_actions[4], window.save_loaded_script_action)
        self.assertFalse(hasattr(window, "export_action"))
        self.assertFalse(hasattr(window, "file_script_menu"))
        self.assertNotIn(
            "Script",
            [action.text().replace("&", "") for action in window.file_menu.actions()])
        self.assertEqual(window.generate_collision_spheres_button.text(),
                         "Generate Collision Spheres")
        for action in (
                window.copy_output_action,
                window.import_action, window.apply_script_action):
            self.assertNotIn(
                action, window.model_preview_scale_toolbar.actions())
        central_button_texts = {
            button.text() for button in (
                window.centralWidget().findChildren(QPushButton)
                + window.centralWidget().findChildren(QToolButton))}
        self.assertIn("Generate Collision Spheres", central_button_texts)
        self.assertNotIn("Export Collision Text", central_button_texts)
        self.assertNotIn("Copy Output to Clipboard", central_button_texts)
        self.assertNotIn("Import Collision Text", central_button_texts)
        self.assertNotIn("Apply to Script", central_button_texts)

    def test_82_ground_simulation_is_hidden_until_source_is_loaded(self):
        viewport = CollisionViewport()
        self.assertFalse(viewport._ground_alignment_source_loaded)
        viewport.clear()
        self.assertFalse(viewport._ground_alignment_source_loaded)

    def test_84_fire_point_distribution_matches_vanilla_runtime(self):
        project = CollisionProject(
            fire_points_enabled=True,
            fire_x=30.0, fire_y=-10.0, fire_z=50.0,
            num_weapons=4,
        )
        self.assertEqual(fire_point_positions(project), [
            (-30.0, -10.0, 50.0),
            (-10.0, -10.0, 50.0),
            (10.0, -10.0, 50.0),
            (30.0, -10.0, 50.0),
        ])
        project.num_weapons = 1
        project.fire_x = -12.0
        self.assertEqual(
            fire_point_positions(project), [(-12.0, -10.0, 50.0)])

    def test_85_export_fire_points_are_separate_from_coll_num(self):
        project = CollisionProject(
            name="Wasp", source_model="wasp.sklt",
            target_category=VEHICLE,
            fire_points_enabled=True,
            fire_x=25.0, fire_y=-8.0, fire_z=40.0,
            num_weapons=2,
            compound=[CollisionSphere(OPENNEOUA, radius=20.0)],
        )
        output = export_collision_text(project)
        self.assertIn("fire_x = 25", output)
        self.assertIn("fire_y = -8", output)
        self.assertIn("fire_z = 40", output)
        self.assertIn("num_weapons = 2", output)
        self.assertNotIn("death_damage", output)
        self.assertIn("coll_num = 1", output)
        self.assertEqual(output.count("coll_act ="), 1)

    def test_86_import_fire_parameters_ignores_comments(self):
        text = (
            "new_vehicle 8\n"
            " ; fire_x = 999\n fire_x = 30\n fire_y = -5\n"
            " fire_z = 44\n num_weapons = 3\nend\n"
        )
        block = find_script_blocks(text)[0]
        self.assertEqual(
            import_fire_points_block(text, block),
            (True, 30.0, -5.0, 44.0, 3, 3),
        )

    def test_86b_random_num_weapons_round_trips_and_previews_maximum(self):
        text = (
            "new_vehicle 8\n"
            " fire_x = 30\n fire_y = -5\n fire_z = 44\n"
            " num_weapons = 4~2\nend\n"
        )
        block = find_script_blocks(text)[0]
        self.assertEqual(
            import_fire_points_block(text, block),
            (True, 30.0, -5.0, 44.0, 2, 4),
        )
        project = CollisionProject(
            target_category=VEHICLE,
            fire_points_enabled=True,
            fire_x=30.0,
            fire_y=-5.0,
            fire_z=44.0,
            num_weapons=2,
            num_weapons_max=4,
        )
        output = export_collision_text(project)
        self.assertIn("num_weapons = 2~4", output)
        self.assertEqual(len(fire_point_positions(project)), 4)






    def test_87_script_update_preserves_unmanaged_obsolete_data(self):
        text = (
            "new_vehicle 3\n fire_x = 12\n fire_y = 2\n fire_z = 4\n"
            " num_weapons = 2\n death_damage = 1000\n"
            " death_damage_radius = 90\nend\n"
        )
        project = CollisionProject(
            name="Unit", source_model="unit.sklt",
            target_category=VEHICLE,
        )
        preserved, _preview, _name = plan_script_update(
            text, "new_vehicle", 3, project)
        self.assertIn("fire_x = 12", preserved)
        self.assertIn("death_damage_radius = 90", preserved)

        project.fire_points_enabled = True
        project.fire_x = 30
        project.fire_y = -6
        project.fire_z = 50
        project.num_weapons = 4
        updated, _preview, _name = plan_script_update(
            text, "new_vehicle", 3, project)
        self.assertIn("fire_x = 30", updated)
        self.assertIn("num_weapons = 4", updated)
        self.assertIn("death_damage_radius = 90", updated)

    def test_88_vehicle_spatial_controls_live_in_right_column(self):
        window = self._window()
        self.assertIsNone(
            window.findChild(QToolBar, "vehicleSpatialPreviewTools"))
        self.assertEqual(
            window.fire_points_box.title(), "Fire Points")
        self.assertEqual(
            window.add_fire_point_button.text(), "Add Fire Point")
        self.assertEqual(window.remove_fire_point_button.text(), "Remove")
        self.assertIsNone(getattr(window, "fire_points_check", None))
        self.assertIn("Show Fire Points", window.viewpoint_actions)
        self.assertNotIn("Show Death Damage AoE", window.viewpoint_actions)
        self.assertFalse(window.fire_points_box.isHidden())
        window.project.target_category = WEAPON
        window._sync_all()
        self.assertTrue(window.fire_points_box.isHidden())


    def test_89_fire_point_coordinates_share_one_row_and_range_is_marked(self):
        window = self._window()
        root_layout = window.fire_points_box.layout()
        fire_grid = None
        for index in range(root_layout.count()):
            candidate = root_layout.itemAt(index).layout()
            if isinstance(candidate, QGridLayout):
                fire_grid = candidate
                break
        self.assertIsNotNone(fire_grid)

        positions = {}
        for axis, spin in window.fire_point_spins.items():
            item_index = fire_grid.indexOf(spin)
            row, column, _row_span, _column_span = (
                fire_grid.getItemPosition(item_index))
            positions[axis] = (row, column)
        self.assertEqual(positions["x"][0], 0)
        self.assertEqual(positions["y"][0], 0)
        self.assertEqual(positions["z"][0], 0)
        self.assertFalse(hasattr(window, "fire_point_range_notice"))
        self.assertIn("Min/Max", window._tab_compatibility[window.fire_points_tab][1])

    def test_90_vehicle_model_reference_reads_vp_and_preview_scale(self):
        text = (
            "new_vehicle 17\n"
            " name = Wasp\n"
            " vp_normal = 42\n"
            " vp_wait = 43\n"
            " scale_xyz = 2|1.5|0.75\n"
            "end\n"
            "modify_vehicle 17\n vp_normal = 99\nend\n"
        )
        references = vehicle_model_references(text)
        self.assertEqual(len(references), 1)
        reference = references[0]
        self.assertEqual(reference.block.object_id, 17)
        self.assertEqual(reference.vp_normal, 42)
        self.assertEqual(reference.vp_wait, 43)
        self.assertEqual(
            (reference.scale_x, reference.scale_y, reference.scale_z),
            (2.0, 1.5, 0.75),
        )

    def test_90b_script_model_references_include_weapons_and_scales(self):
        text = (
            "new_vehicle 1\n name = Wasp\n vp_normal = 30\nend\n"
            "new_weapon 1\n name = Rocket\n vp_normal = 91\n"
            " scale_xyz = 1.25|0.5|3\nend\n"
            "modify_weapon 1\n vp_normal = 999\nend\n"
        )
        references = script_model_references(text)
        self.assertEqual(
            [(item.block.kind, item.block.object_id, item.vp_normal)
             for item in references],
            [("new_vehicle", 1, 30), ("new_weapon", 1, 91)],
        )
        weapons = weapon_model_references(text)
        self.assertEqual(len(weapons), 1)
        self.assertEqual(
            (weapons[0].scale_x, weapons[0].scale_y, weapons[0].scale_z),
            (1.25, 0.5, 3.0),
        )

    def test_90b2_obsolete_vp_scale_is_ignored(self):
        text = (
            "new_vehicle 9\n"
            " vp_normal = 11\n"
            " vp_scale_x = 9\n"
            " vp_scale_y = 9\n"
            " vp_scale_z = 9\n"
            " scale_xyz = 2|3|4\n"
            "end\n"
        )
        reference = vehicle_model_references(text)[0]
        self.assertEqual(
            (reference.scale_x, reference.scale_y, reference.scale_z),
            (2.0, 3.0, 4.0),
        )

    def test_90c_tutorial_labels_are_removed(self):
        window = self._window()
        self.assertTrue(window.ground_alignment_notice.isHidden())
        self.assertTrue(window.fire_point_notice.isHidden())

    def test_90d_file_action_names_are_compact(self):
        window = self._window()
        self.assertEqual(window.open_base_action.text(), "Import BAS Archive")
        self.assertEqual(
            window.close_bas_archive_action.text(), "Close Current Resource")
        self.assertFalse(window.close_bas_archive_action.isEnabled())
        self.assertEqual(
            window.open_vehicle_script_action.text(),
            "Import Vehicle / Weapon from Script")
        self.assertEqual(window.import_action.text(), "Import Collision Text")
        self.assertEqual(
            window.apply_script_action.text(), "Apply to Script")
        self.assertEqual(
            window.save_loaded_script_action.text(),
            "Overwrite to Existing Script")


    def test_90da_close_current_resource_clears_related_editor_data(self):
        window = self._window()
        window.project = _mixed_project()
        window.project.collision_shape = _sample_shape()
        window.project.collision_shape_path = (
            "Data/Collisions/Wasp.collision")
        window.project.collision_shape_file_path = (
            "C:/UA/Data/Collisions/Wasp.collision")
        window.project.fire_points_enabled = True
        window.project.fire_x = 4.0
        window.project.fire_y = 5.0
        window.project.fire_z = 6.0
        window.project.gun_points_enabled = True
        window.project.gun_points = [
            GunPoint(scheme="unit", x=7, y=8, z=9)]
        window._active_script_path = Path("C:/UA/Data/Scripts/Vehicles.cfg")
        window._active_script_kind = "new_vehicle"
        window._active_script_id = 1
        window._selected = 0
        window._selected_spheres = {0}
        window._selected_fire_point = 0
        window._selected_gun_point = 0
        window._undo.append((window.project.snapshot(), (0, (0,))))
        window._redo.append((window.project.snapshot(), (0, (0,))))
        window.family = AssetFamily()
        window._active_base_path = Path("C:/UA/Data/Set1/Objects/SET.BAS")
        window._vp_embedded = SimpleNamespace(source_path="C:/UA/Data/Set1/Objects/SET.BAS")
        window._vp_table = object()
        window._vp_table_source = "embedded test"
        window.model_tree.addTopLevelItem(
            QTreeWidgetItem(["Skeleton/test.sklt", "1"]))
        window.source_label.setText("SET.BAS loaded")
        window.model_search.setText("Wasp")
        window._sync_all()
        window._sync_close_archive_action()
        self.assertTrue(window.close_bas_archive_action.isEnabled())

        window.close_current_archive()

        self.assertIsNone(window.family)
        self.assertIsNone(window._active_base_path)
        self.assertIsNone(window._vp_embedded)
        self.assertIsNone(window._vp_table)
        self.assertIsNone(window._active_script_path)
        self.assertEqual(window.model_tree.topLevelItemCount(), 0)
        self.assertEqual(window.source_label.text(), "Source: —")
        self.assertEqual(window.model_search.text(), "")
        self.assertEqual(window.project.name, "")
        self.assertEqual(window.project.source_model, "")
        self.assertEqual(window.project.source_base, "")
        self.assertEqual(window.project.spheres(), [])
        self.assertIsNone(window.project.collision_shape)
        self.assertEqual(window.project.collision_shape_path, "")
        self.assertFalse(window.project.fire_points_enabled)
        self.assertFalse(window.project.gun_points_enabled)
        self.assertEqual(window.project.gun_points, [])
        self.assertEqual(window.sphere_tree.topLevelItemCount(), 0)
        self.assertEqual(window.fire_point_tree.topLevelItemCount(), 0)
        self.assertEqual(window.gun_point_tree.topLevelItemCount(), 0)
        self.assertEqual(
            window.collision_shape_status.text(), "No collision shape loaded.")
        self.assertEqual(window._selected, -1)
        self.assertEqual(window._selected_spheres, set())
        self.assertEqual(window._selected_fire_point, -1)
        self.assertEqual(window._selected_gun_point, -1)
        self.assertEqual(window._undo, [])
        self.assertEqual(window._redo, [])
        self.assertFalse(window._modified)
        self.assertFalse(window.close_bas_archive_action.isEnabled())

        # The shared action is resource-scoped, not SET.BAS-only.
        window.family = object()
        window._active_base_path = Path("C:/UA/Mods/Vehicle.BASE")
        window._sync_close_archive_action()
        self.assertTrue(window.close_bas_archive_action.isEnabled())

    def test_90e_script_dialog_filters_by_exact_id_or_name(self):
        text = (
            "new_vehicle 1\n name = Wasp\n vp_normal = 30\nend\n"
            "new_vehicle 10\n name = Firefly\n vp_normal = 48\nend\n"
            "new_weapon 1\n name = Rocket\n vp_normal = 91\nend\n"
        )
        dialog = OpenScriptObjectDialog(
            None, Path("objects.txt"), script_model_references(text))
        self.addCleanup(dialog.close)
        self.assertEqual(
            dialog.windowTitle(), "Import Vehicle / Weapon from Script")
        self.assertEqual(dialog.open_button.text(), "Import")
        dialog.search_edit.setText("rocket")
        self.assertEqual(dialog.block_combo.count(), 1)
        self.assertEqual(
            dialog.block_combo.currentData().block.kind, "new_weapon")
        dialog.search_edit.setText("1")
        self.assertEqual(dialog.block_combo.count(), 2)
        self.assertTrue(all(
            dialog.block_combo.itemData(index).block.object_id == 1
            for index in range(dialog.block_combo.count())))

    def test_90e2_cfg_is_in_the_shared_script_file_filter(self):
        self.assertIn("*.cfg", OPENNEOUA_SCRIPT_FILE_FILTER)
        self.assertTrue(OPENNEOUA_SCRIPT_FILE_FILTER.startswith(
            "OpenNeoUA scripts (*.cfg "))

    def test_90f_selected_multi_fire_rack_draws_white_halo_on_every_point(self):
        viewport = CollisionViewport()
        viewport._ground_alignment_source_loaded = True
        viewport.set_fire_points([(0, 0, 0), (10, 0, 0)], selected=0)
        painter = MagicMock()
        screens = [QPointF(20, 20), QPointF(60, 20)]
        with patch.object(
                viewport, "_fire_point_screen_positions",
                return_value=screens), patch.object(
                viewport, "_draw_fire_marker") as draw_marker:
            viewport._draw_fire_points_overlay(painter)
        self.assertEqual(draw_marker.call_count, 4)
        white_calls = [
            call for call in draw_marker.call_args_list
            if call.args[2].color() == QColor(255, 255, 255)
        ]
        self.assertEqual(len(white_calls), 2)
        self.assertEqual([call.args[1] for call in painter.drawText.call_args_list],
                         ["F1", "F2"])
        painter.drawPath.assert_not_called()

    def test_90g_mirrored_single_fire_point_is_same_selectable_point(self):
        viewport = CollisionViewport()
        viewport._ground_alignment_source_loaded = True
        viewport.set_fire_points([(28, 0, 11)], selected=0, mirrored=True)
        viewport._fire_points_visible = True
        with patch.object(viewport, "_project_visible_world",
                          side_effect=lambda p: QPointF(p[0] + 50, p[2] + 50)):
            self.assertEqual(viewport._hit_fire_point(QPointF(22, 61)), 0)
            self.assertEqual(viewport._hit_fire_point(QPointF(78, 61)), 0)
        self.assertEqual(len(viewport._fire_points), 1)

    def test_90h_mirror_only_for_modes_with_two_sides(self):
        from entity_designer.fire_area_units import mirrored_single_fire_point
        self.assertTrue(mirrored_single_fire_point({"model": "heli", "fire_x_mode": "sequence"}))
        self.assertTrue(mirrored_single_fire_point({"model": "heli"}))
        self.assertFalse(mirrored_single_fire_point({"model": "gun"}))
        self.assertFalse(mirrored_single_fire_point({"model": "heli", "fire_x_mode": "sequence", "fire_x_start": "0", "fire_x_step": "3", "fire_x_slots": "3"}))
        self.assertFalse(mirrored_single_fire_point({"model": "heli", "fire_x_mode": "salve_mirror"}))

    def test_90i_forward_arrow_follows_game_forward_axis(self):
        viewport = CollisionViewport()
        viewport.set_forward_arrow((3, -5, 7), 40, True)
        assert viewport._forward_arrow_points() == ((3, -5, 7), (3, -5, 47))
        viewport.set_forward_arrow((3, -5, 7), 40, False)
        assert viewport._forward_arrow_points() is None

    def test_90j_forward_indicator_survives_zoom_and_head_on_views(self):
        viewport = CollisionViewport()
        viewport.resize(640, 480)
        viewport.set_forward_arrow((1_000_000, 0, 0), 100, True)

        def render(yaw):
            viewport._yaw, viewport._pitch = yaw, 0
            image = QImage(640, 480, QImage.Format.Format_ARGB32)
            image.fill(Qt.GlobalColor.transparent)
            painter = QPainter(image)
            viewport._draw_forward_arrow(painter)
            painter.end()
            return image

        toward = render(0)
        away = render(180)
        side = render(90)
        for image in (toward, away, side):
            self.assertTrue(any(image.pixelColor(x, y).alpha() > 0
                                for x in range(8, 180) for y in range(392, 472)))
        self.assertNotEqual(toward, away)
        self.assertNotEqual(toward, side)

    def test_90m_forward_indicator_is_compact_at_bottom_left(self):
        viewport = CollisionViewport()
        viewport.resize(640, 480)
        viewport.set_forward_arrow((0, 0, 0), 100, True)

        def bounds(yaw):
            viewport._yaw, viewport._pitch = yaw, 0
            image = QImage(640, 480, QImage.Format.Format_ARGB32)
            image.fill(Qt.GlobalColor.transparent)
            painter = QPainter(image)
            viewport._draw_forward_arrow(painter)
            painter.end()
            pixels = [(x, y) for y in range(480) for x in range(200)
                      if image.pixelColor(x, y).alpha()]
            return (min(x for x, _ in pixels), min(y for _, y in pixels),
                    max(x for x, _ in pixels), max(y for _, y in pixels))

        side = bounds(90)
        depth = bounds(0)
        self.assertGreater(side[1], 405)
        # The box is as wide as its title needs (fonts differ, offscreen has none) plus fixed
        # padding, and 44 px tall plus the antialiased outline.
        title = QFont(QApplication.font())
        title.setBold(True)
        title.setPointSizeF(9.0)
        self.assertLessEqual(
            side[2] - side[0], 68 + QFontMetricsF(title).horizontalAdvance("FRONT +Z"))
        self.assertLessEqual(side[3] - side[1], 46)
        self.assertGreaterEqual(depth[3] - depth[1], side[3] - side[1])
        self.assertLessEqual(abs(depth[3] - side[3]), 1)

    def test_90k_overlapping_fire_point_labels_are_combined(self):
        viewport = CollisionViewport()
        viewport._ground_alignment_source_loaded = True
        viewport._fire_points_visible = True
        viewport.set_fire_points([(0, -5, 59)] * 11, selected=0)
        painter = MagicMock()
        with patch.object(viewport, "_fire_point_screen_positions",
                          return_value=[QPointF(80, 80)] * 11), \
             patch.object(viewport, "_draw_fire_marker"):
            viewport._draw_fire_points_overlay(painter)
        self.assertEqual([call.args[1] for call in painter.drawText.call_args_list],
                         ["F1–F11"])
        self.assertEqual(len(viewport._fire_points), 11)

    def test_90l_nearby_fire_point_labels_do_not_overlap(self):
        viewport = CollisionViewport()
        viewport._ground_alignment_source_loaded = True
        viewport._fire_points_visible = True
        viewport.set_fire_points([(0, 0, 0)] * 4, selected=0)
        painter = MagicMock()
        screens = [QPointF(80, 80), QPointF(82, 80),
                   QPointF(84, 80), QPointF(108, 80)]
        with patch.object(viewport, "_fire_point_screen_positions",
                          return_value=screens), \
             patch.object(viewport, "_draw_fire_marker"):
            viewport._draw_fire_points_overlay(painter)
        labels = painter.drawText.call_args_list
        self.assertEqual([call.args[1] for call in labels], ["F1–F3", "F4"])
        metrics = viewport.fontMetrics()
        rectangles = [QRectF(metrics.boundingRect(call.args[1])).translated(call.args[0])
                      for call in labels]
        self.assertFalse(rectangles[0].intersects(rectangles[1]))

    def test_91_canonical_save_replaces_all_active_managed_parameters(self):
        text = (
            "new_vehicle 17\n"
            " name = Wasp\n"
            " vp_normal = 42\n"
            " radius = 10\n"
            " radius = 20\n"
            " fire_x = 999\n"
            " mgun_energy = 800\n"
            " coll_num = 1\n"
            " coll_act = 0\n"
            " coll_xyz = 3|4|5\n"
            " coll_radius = 6\n"
            " ; radius = 777\n"
            " mass = 300\n"
            "end\n"
        )
        project = CollisionProject(
            name="Wasp", source_model="wasp.sklt",
            target_category=VEHICLE,
            overeof_enabled=True, overeof=12,
            fire_points_enabled=True,
            fire_x=30, fire_y=-5, fire_z=44, num_weapons=2,
            compound=[CollisionSphere(OPENNEOUA, 1, 2, 3, 40)],
        )
        updated, _preview, _name = plan_script_update(
            text, "new_vehicle", 17, project,
            replace_all_managed=True,
        )
        self.assertNotIn("radius = 10", updated)
        self.assertNotIn("radius = 20", updated)
        self.assertNotIn("fire_x = 999", updated)
        self.assertIn("mgun_energy = 800", updated)
        self.assertEqual(updated.count("coll_num ="), 1)
        self.assertEqual(updated.count("coll_act ="), 1)
        self.assertIn("fire_x = 30", updated)
        self.assertIn("mass = 300", updated)
        self.assertIn("vp_normal = 42", updated)
        self.assertIn("; radius = 777", updated)

    def test_92_script_object_actions_remain_in_file_menu(self):
        window = self._window()
        self.assertEqual(
            window.open_vehicle_script_action.text(),
            "Import Vehicle / Weapon from Script")
        self.assertEqual(
            window.save_loaded_script_action.text(),
            "Overwrite to Existing Script")
        self.assertIn(
            window.open_vehicle_script_action,
            window.file_import_menu.actions())
        self.assertIn(
            window.save_loaded_script_action,
            window.file_export_menu.actions())
        self.assertFalse(window.save_loaded_script_action.isEnabled())

    def test_93_runtime_vp_table_prefers_loose_visproto_base(self):
        from studio.assets.visproto import EmbeddedVPEntry, EmbeddedVPSet

        def chunk(tag: bytes, payload: bytes) -> bytes:
            result = tag + struct.pack(">I", len(payload)) + payload
            return result + (b"\0" if len(payload) & 1 else b"")

        def form(form_type: bytes, children: bytes = b"") -> bytes:
            return chunk(b"FORM", form_type + children)

        def base_object(name: str, kids: bytes = b"") -> bytes:
            root = (form(b"ROOT", chunk(b"NAME", name.encode("latin-1") + b"\0"))
                    if name else b"")
            root += chunk(b"STRC", bytes(62))
            if kids:
                root += form(b"KIDS", kids)
            return form(
                b"OBJT",
                chunk(b"CLID", b"base.class\0") + form(b"BASE", root),
            )

        with tempfile.TemporaryDirectory() as tmp:
            set_root = Path(tmp) / "Set1"
            objects = set_root / "OBJECTS"
            loose = set_root / "Loose"
            objects.mkdir(parents=True)
            loose.mkdir()
            set_bas = objects / "SET.BAS"
            set_bas.write_bytes(b"placeholder")
            (loose / "VISPROTO.LST").write_text(
                "Custom.base\n>\n", encoding="cp1252")
            embedded = EmbeddedVPSet(
                source_path=set_bas,
                container_source_offset=0,
                entries=(EmbeddedVPEntry(
                    0, "Embedded.base", "Skeleton/Embedded.sklt", 1),),
            )
            table, source, warnings = runtime_vp_table(set_bas, embedded)
            self.assertEqual(table.entry(0).base_name, "Custom.base")
            self.assertEqual(source, "Loose VISPROTO.LST")
            self.assertEqual(warnings, [])


    def test_94_view_preset_precedes_model_scale_on_second_toolbar(self):
        window = self._window()
        toolbar = window.model_preview_scale_toolbar
        widgets = [
            toolbar.widgetForAction(action) for action in toolbar.actions()]
        undo_index = widgets.index(window.toolbar_undo_button)
        redo_index = widgets.index(window.toolbar_redo_button)
        preset_index = widgets.index(window.toolbar_view_preset_combo)
        self.assertLess(undo_index, redo_index)
        self.assertLess(redo_index, preset_index)
        self.assertIs(window.model_scale_x_spin.parentWidget(), window.model_preview_scale_box)
        self.assertLess(preset_index, widgets.index(window.model_scale_x_spin))
        self.assertIsNone(window.findChild(QToolBar, "collisionTools"))

    def test_95_fire_points_are_listed_and_selectable(self):
        window = self._window()
        window.project.fire_points_enabled = True
        window.project.fire_x = 30.0
        window.project.fire_y = -6.0
        window.project.fire_z = 35.0
        window.project.num_weapons = 2
        window._sync_all()
        self.assertEqual(window.fire_point_tree.topLevelItemCount(), 2)
        second = window.fire_point_tree.topLevelItem(1)
        window.fire_point_tree.setCurrentItem(second)
        self.assertEqual(window._selected_fire_point, 1)
        self.assertEqual(window._selected, -1)
        self.assertTrue(window.gizmo.isEnabled())
        self.assertEqual(window.transform_box.title(), "Move Fire Point")
        self.assertEqual(window.viewport._fire_point_selected, 1)

    def test_95b_add_remove_fire_points_use_vanilla_num_weapons_rack(self):
        window = self._window()
        self.assertFalse(window.project.fire_points_enabled)
        self.assertFalse(window.fire_x_spin.isEnabled())
        self.assertFalse(window.remove_fire_point_button.isEnabled())

        window.add_fire_point()
        self.assertTrue(window.project.fire_points_enabled)
        self.assertEqual(window.project.num_weapons, 1)
        self.assertEqual(window.fire_point_tree.topLevelItemCount(), 1)
        self.assertEqual(window._selected_fire_point, 0)
        self.assertTrue(window.fire_x_spin.isEnabled())
        self.assertTrue(window.remove_fire_point_button.isEnabled())

        window.project.fire_x = 30.0
        window.add_fire_point()
        self.assertEqual(window.project.num_weapons, 2)
        self.assertEqual(fire_point_positions(window.project), [
            (-30.0, 0.0, 0.0),
            (30.0, 0.0, 0.0),
        ])
        self.assertEqual(window._selected_fire_point, 1)

        window.remove_fire_point()
        self.assertTrue(window.project.fire_points_enabled)
        self.assertEqual(window.project.num_weapons, 1)
        self.assertEqual(window.fire_point_tree.topLevelItemCount(), 1)

        window.remove_fire_point()
        self.assertFalse(window.project.fire_points_enabled)
        self.assertEqual(window.fire_point_tree.topLevelItemCount(), 0)
        self.assertEqual(window._selected_fire_point, -1)
        self.assertFalse(window.fire_x_spin.isEnabled())
        self.assertFalse(window.remove_fire_point_button.isEnabled())

    def test_95c_add_fire_point_after_disable_starts_with_one_point(self):
        window = self._window()
        window.project.fire_points_enabled = False
        window.project.num_weapons = 8
        window.project.fire_x = 25.0
        window._sync_all()
        window.add_fire_point()
        self.assertEqual(window.project.num_weapons, 1)
        self.assertEqual(fire_point_positions(window.project), [
            (25.0, 0.0, 0.0),
        ])

    def test_96_gizmo_moves_vanilla_fire_rack_without_inventing_offsets(self):
        window = self._window()
        window.project.fire_points_enabled = True
        window.project.fire_x = 30.0
        window.project.fire_y = -6.0
        window.project.fire_z = 35.0
        window.project.num_weapons = 2
        window._select_fire_point(1)
        window.move_strength_spin.setValue(5)
        window._gizmo_nudge((1, 0, 0))
        window._gizmo_nudge((0, -1, 0))
        window._gizmo_nudge((0, 0, 1))
        self.assertEqual(window.project.fire_x, 35.0)
        self.assertEqual(window.project.fire_y, -11.0)
        self.assertEqual(window.project.fire_z, 40.0)
        self.assertEqual(fire_point_positions(window.project), [
            (-35.0, -11.0, 40.0),
            (35.0, -11.0, 40.0),
        ])

    def test_97_center_fire_point_cannot_break_vanilla_symmetry(self):
        window = self._window()
        window.project.fire_points_enabled = True
        window.project.fire_x = 30.0
        window.project.num_weapons = 3
        window._select_fire_point(1)
        window._gizmo_nudge((1, 0, 0))
        self.assertEqual(window.project.fire_x, 30.0)
        self.assertEqual(fire_point_positions(window.project)[1][0], 0.0)

    def test_98_selected_fire_point_uses_white_outline_state(self):
        viewport = CollisionViewport()
        viewport.set_fire_points([(1.0, 2.0, 3.0)], selected=0)
        self.assertEqual(viewport._fire_point_selected, 0)
        viewport.set_fire_points([(1.0, 2.0, 3.0)], selected=-1)
        self.assertEqual(viewport._fire_point_selected, -1)



    def test_99_point_colors_and_near_plane_rejection(self):
        self.assertEqual(FIRE_POINT_COLOR, QColor(235, 60, 60))
        self.assertTrue(
            CollisionViewport._camera_point_is_projectable((0, 0, 3.7)))
        self.assertFalse(
            CollisionViewport._camera_point_is_projectable((0, 0, 3.9)))
        self.assertFalse(
            CollisionViewport._camera_point_is_projectable((0, 0, 5.0)))

    def test_100_selecting_a_sphere_clears_fire_point_selection(self):
        window = self._window()
        window.project.fire_points_enabled = True
        window.project.fire_x = 30.0
        window.project.num_weapons = 2
        window._select_fire_point(1)
        self.assertEqual(window._selected_fire_point, 1)
        window.add_compound(OPENNEOUA)
        self.assertEqual(window._selected_fire_point, -1)
        self.assertGreaterEqual(window._selected, 0)

    def test_101_overlay_projection_rejects_far_offscreen_points(self):
        viewport = CollisionViewport()
        viewport.resize(640, 480)
        self.assertIsNone(
            viewport._project_visible_world((1_000_000.0, 0.0, 0.0)))

    def test_102_imports_legacy_and_generic_gun_points(self):
        text = (
            "new_vehicle 7\n"
            " name = Carrier\n"
            " robo_num_guns = 1\n"
            " robo_act_gun = 0\n"
            " robo_gun_pos_x = 10\n"
            " robo_gun_pos_y = -2\n"
            " robo_gun_pos_z = 30\n"
            " robo_gun_dir_z = 1\n"
            " robo_gun_type = 22\n"
            " robo_gun_name = Flak\n"
            " unit_num_guns = 2\n"
            " unit_act_gun = 0\n"
            " unit_gun_pos_xyz = -15|0|0\n"
            " unit_gun_type = 40\n"
            " unit_act_gun = 1\n"
            " unit_gun_pos_xyz = 15|0|0\n"
            " unit_gun_dir_xyz = 0|1|0\n"
            " unit_gun_type = 41\n"
            " unit_gun_name = SideGun\n"
            "end\n"
        )
        block = find_script_blocks(text)[0]
        enabled, points = import_gun_points_block(text, block)
        self.assertTrue(enabled)
        self.assertEqual([point.scheme for point in points], [
            "robo", "unit", "unit"])
        self.assertEqual(points[0].position, (10.0, -2.0, 30.0))
        self.assertEqual(points[0].gun_type, 22)
        self.assertEqual(points[0].name, "Flak")
        self.assertEqual(points[2].direction, (0.0, 1.0, 0.0))
        self.assertEqual(points[2].name, "SideGun")

    def test_103_canonical_gun_save_preserves_mgun_energy(self):
        text = (
            "new_vehicle 17\n"
            " name = Carrier\n"
            " vp_normal = 42\n"
            " mgun_energy = 800\n"
            " unit_num_guns = 1\n"
            " unit_act_gun = 0\n"
            " unit_gun_pos_xyz = 999|0|0\n"
            " unit_gun_type = 3\n"
            "end\n"
        )
        project = CollisionProject(
            name="Carrier", source_model="carrier.sklt",
            target_category=VEHICLE, gun_points_enabled=True,
            gun_points=[GunPoint(
                scheme="unit", x=12, y=3, z=-5, dir_z=1,
                gun_type=44, name="Flak")],
        )
        updated, _preview, _name = plan_script_update(
            text, "new_vehicle", 17, project, replace_all_managed=True)
        self.assertIn("mgun_energy = 800", updated)
        self.assertNotIn("unit_gun_pos_xyz = 999|0|0", updated)
        self.assertIn("unit_num_guns = 1", updated)
        self.assertIn("unit_gun_pos_xyz = 12|3|-5", updated)
        self.assertIn("unit_gun_dir_xyz = 0|0|1", updated)
        self.assertIn("unit_gun_type = 44", updated)
        self.assertIn("unit_gun_name = Flak", updated)

    def test_104_gun_points_are_purple_listed_and_selectable(self):
        self.assertEqual(GUN_POINT_COLOR, QColor(178, 78, 238))
        window = self._window()
        # The gun point list is refreshed lazily, only while its tab is shown.
        window.properties_tabs.setCurrentIndex(window.gun_points_tab_index)
        window.project.gun_points_enabled = True
        window.project.gun_points = [
            GunPoint(scheme="unit", x=4, y=5, z=6, dir_z=1, gun_type=9)]
        window._sync_all()
        self.assertFalse(window.gun_points_box.isHidden())
        self.assertEqual(window.gun_point_tree.topLevelItemCount(), 1)
        item = window.gun_point_tree.topLevelItem(0)
        self.assertEqual(window.gun_point_tree.headerItem().text(1), "Family")
        self.assertEqual(item.text(1), "OpenNeoUA")
        window.gun_point_tree.setCurrentItem(item)
        self.assertEqual(window._selected_gun_point, 0)
        self.assertEqual(window._selected, -1)
        self.assertEqual(window.transform_box.title(), "Move Gun Point")
        self.assertEqual(window.viewport._gun_point_selected, 0)

    def test_105_gizmo_moves_selected_gun_point_directly(self):
        window = self._window()
        window.project.gun_points_enabled = True
        window.project.gun_points = [GunPoint(scheme="unit", x=1, y=2, z=3)]
        window._select_gun_point(0)
        window.move_strength_spin.setValue(5)
        window._gizmo_nudge((1, -1, 1))
        point = window.project.gun_points[0]
        self.assertEqual(point.position, (6.0, -3.0, 8.0))

    def test_106_new_gun_point_defaults_to_generic_unit_family(self):
        window = self._window()
        window.add_gun_point()
        self.assertTrue(window.project.gun_points_enabled)
        self.assertEqual(len(window.project.gun_points), 1)
        self.assertEqual(window.project.gun_points[0].scheme, "unit")
        self.assertEqual(window._selected_gun_point, 0)

        window.gun_point_type_combo.setCurrentIndex(
            window.gun_point_type_combo.findData("robo"))
        window.add_gun_point()
        self.assertEqual(window.project.gun_points[-1].scheme, "robo")

    def test_sector_gun_points_only_accept_flak_vehicles(self):
        from entity_designer.script_model import BUILDING
        from studio.assets.catalog import GameObject

        window = self._window()
        window.project.target_category = BUILDING
        window._building_had_mounts = True
        catalog = [
            GameObject("vehicle", 31, Path("Vehicles.cfg"), {"model": "flyer"}),
            GameObject("vehicle", 137, Path("Vehicles.cfg"), {"model": "Gun"}),
            GameObject("vehicle", 138, Path("Vehicles.cfg"), {"model": "gun"}),
        ]
        window.game_object_browser.objects = catalog
        window._sync_all()
        window.add_gun_point()

        point = window.project.gun_points[0]
        self.assertEqual((point.scheme, point.gun_type), ("sbact", 137))
        combo = window.sector_flak_combo
        self.assertEqual([combo.itemData(i) for i in range(combo.count())],
                         [137, 138])
        window._gun_type_changed(31)
        self.assertEqual(point.gun_type, 137)
        combo.setCurrentIndex(combo.findData(138))
        self.assertEqual(point.gun_type, 138)

        window.game_object_browser.objects = catalog[:1]
        window._sync_all()
        self.assertFalse(window.add_gun_point_button.isEnabled())
        window.add_gun_point()
        self.assertEqual(len(window.project.gun_points), 1)

    def test_host_station_gun_points_require_gun_class(self):
        from studio.assets.catalog import GameObject

        window = self._window()
        window._active_script_id = 200
        window.game_object_browser.objects = [
            GameObject("vehicle", 200, Path("Vehicles.cfg"), {"model": "robo"}),
            GameObject("vehicle", 31, Path("Vehicles.cfg"), {"model": "flyer"}),
            GameObject("vehicle", 137, Path("Vehicles.cfg"), {"model": "gun"}),
            GameObject("vehicle", 138, Path("Vehicles.cfg"), {"model": "gun"}),
        ]
        for scheme in ("robo", "unit"):
            window._new_gun_point_scheme = scheme
            window._sync_all()
            window.add_gun_point()
            point = window.project.gun_points[-1]
            self.assertEqual((point.scheme, point.gun_type), (scheme, 137))
            window._gun_type_changed(31)
            self.assertEqual(point.gun_type, 137)
            window.sector_flak_combo.setCurrentIndex(
                window.sector_flak_combo.findData(138))
            self.assertEqual(point.gun_type, 138)
            window._select_gun_point(-1)

    def test_gun_points_move_strength_starts_at_50(self):
        window = self._window()
        self.assertEqual(window.move_strength_spin.value(), 1)
        window.properties_tabs.setCurrentIndex(window.gun_points_tab_index)
        self.assertEqual(window.move_strength_spin.value(), 50)
        window.move_strength_spin.setValue(75)
        window.properties_tabs.setCurrentIndex(window.collision_tab_index)
        self.assertEqual(window.move_strength_spin.value(), 1)
        window.properties_tabs.setCurrentIndex(window.gun_points_tab_index)
        self.assertEqual(window.move_strength_spin.value(), 75)

    def test_107_weapon_target_hides_gun_point_editor(self):
        window = self._window()
        window.project.target_category = WEAPON
        window.project.gun_points_enabled = True
        window.project.gun_points = [GunPoint(scheme="unit")]
        window._sync_all()
        self.assertFalse(window.gun_points_box.isVisible())
        self.assertEqual(window.viewport._gun_points, [])

    def test_108_gizmo_lives_below_tabs_and_gun_fields_share_columns(self):
        window = self._window()
        self.assertIs(window.main_splitter.widget(1), window.viewport_panel)
        self.assertIs(
            window.transform_box.parentWidget(), window.properties_scroll.widget())
        self.assertLess(window.properties_scroll.widget().layout().indexOf(
            window.properties_tabs),
            window.properties_scroll.widget().layout().indexOf(
                window.transform_box))
        self.assertEqual(window.transform_box.minimumHeight(), 248)
        self.assertEqual(window.transform_box.maximumHeight(), 248)
        self.assertGreaterEqual(window.gizmo.minimumHeight(), 150)
        self.assertEqual(
            window.transform_box.sizePolicy().horizontalPolicy(),
            QSizePolicy.Policy.Expanding)

        grid = window.gun_fields_grid
        expected = {
            window.gun_point_spins["x"]: (0, 1),
            window.gun_point_spins["y"]: (0, 3),
            window.gun_point_spins["z"]: (0, 5),
            window.gun_dir_spins["x"]: (1, 1),
            window.gun_dir_spins["z"]: (1, 3),
            window.gun_type_spin: (3, 1),
        }
        for widget, position in expected.items():
            index = grid.indexOf(widget)
            self.assertGreaterEqual(index, 0)
            row, column, _row_span, _column_span = grid.getItemPosition(index)
            self.assertEqual((row, column), position)

    def test_109_gun_direction_controls_are_canonical_and_name_is_script_name(self):
        window = self._window()
        self.assertEqual(window.gun_points_box.title(),
                         "Gun Points")
        for spin in window.gun_dir_spins.values():
            self.assertEqual(spin.minimum(), -1.0)
            self.assertEqual(spin.maximum(), 1.0)
            self.assertEqual(spin.decimals(), 0)
            self.assertEqual(spin.singleStep(), 1.0)

        text = (
            "new_vehicle 56\n"
            " robo_num_guns = 1\n"
            " robo_act_gun = 0\n"
            " robo_gun_dir_z = 1\n"
            " robo_gun_type = 90\n"
            " robo_gun_name = FLAK1\n"
            "end\n"
        )
        block = find_script_blocks(text)[0]
        _enabled, points = import_gun_points_block(text, block)
        window.project.target_category = VEHICLE
        window.project.gun_points_enabled = True
        window.project.gun_points = points
        window.properties_tabs.setCurrentIndex(window.gun_points_tab_index)
        window._sync_all()
        self.assertEqual(window.gun_point_tree.topLevelItem(0).text(0), "G1")
        self.assertIn(
            "G1 — FLAK1", window.gun_point_tree.topLevelItem(0).toolTip(0))
        self.assertEqual(window.gun_point_tree.topLevelItem(0).text(1),
                         "Vanilla")

    def test_110_sphere_radius_controls_live_inside_spheres_panel(self):
        window = self._window()
        self.assertIs(window.radius_title.parentWidget(), window.spheres_box)
        self.assertTrue(window.radius_title.isHidden())
        self.assertIs(window.radius_slider.parentWidget(), window.spheres_box)
        self.assertIs(window.radius_spin.parentWidget(), window.spheres_box)
        self.assertEqual(window.radius_spin.decimals(), 2)
        self.assertGreaterEqual(
            window.radius_spin.width(),
            window.radius_spin.sizeHint().width())
        self.assertGreaterEqual(window.sphere_tree.minimumHeight(), 80)
        self.assertEqual(
            window.spheres_box.sizePolicy().verticalPolicy(),
            QSizePolicy.Policy.Expanding)

    def test_110a_compact_sphere_panel_keeps_type_and_radius_readable(self):
        window = self._window()
        window.resize(1365, 820)
        window.show()
        self.app.processEvents()

        type_label = "OpenNeoUA Collision"
        self.assertGreaterEqual(
            window.sphere_tree.header().sectionSize(0),
            window.sphere_tree.fontMetrics().horizontalAdvance(type_label)
            + 16)
        self.assertGreater(
            window.sphere_tree.horizontalScrollBar().maximum(), 0)

        spin = window.radius_spin
        self.assertEqual(spin.decimals(), 2)
        spin.setValue(spin.maximum())
        self.app.processEvents()
        self.assertGreaterEqual(
            spin.lineEdit().width(),
            spin.lineEdit().fontMetrics().horizontalAdvance(spin.text()))

    def test_111_right_properties_are_split_into_domain_tabs(self):
        window = self._window()
        self.assertEqual(
            [window.properties_tabs.tabText(index)
             for index in range(window.properties_tabs.count())],
            ["Collision Spheres", "Collision Shape", "Ground Alignment",
             "Fire Points", "Gun Points", "Cockpit View",
             "Briefing Model Settings", "Visuals && FX", "Wireframe Generator",
             "Icon Selector", "Fire Area", "Genesis", "Buildings"])
        self.assertIs(
            window.ground_alignment_box.parentWidget(), window.ground_tab)
        self.assertIs(window.spheres_box.parentWidget(), window.collision_tab)
        self.assertIs(
            window.collision_shape_box.parentWidget(),
            window.collision_shape_tab)
        self.assertIs(
            window.collision_geometry_widget.parentWidget(),
            window.collision_shape_tab)
        self.assertEqual(window.collision_tab_index, 0)
        self.assertEqual(window.collision_shape_tab_index, 1)
        self.assertEqual(window.collision_shape_quality.currentData(), "normal")
        self.assertEqual(
            window.generate_collision_shape_button.text(),
            "Generate OpenNeoUA Collision Shape")
        self.assertEqual(
            window.delete_collision_shape_button.text(), "Delete")
        self.assertIs(
            window.fire_points_box.parentWidget(), window.fire_points_tab)
        self.assertIs(
            window.gun_points_box.parentWidget(), window.gun_points_tab)
        self.assertIs(window.cockpit_box.parentWidget(), window.cockpit_tab)
        self.assertEqual(window.cockpit_model_state_combo.currentData(), "normal")
        self.assertLessEqual(window.sphere_tree.minimumHeight(), 90)
        self.assertLessEqual(window.fire_point_tree.minimumHeight(), 90)
        self.assertLessEqual(window.gun_point_tree.minimumHeight(), 90)

    def test_112_properties_column_is_stable_wide_and_vertically_scrollable(self):
        window = self._window()
        self.assertEqual(
            window.properties_scroll.horizontalScrollBarPolicy(),
            Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        self.assertEqual(
            window.properties_scroll.verticalScrollBarPolicy(),
            Qt.ScrollBarPolicy.ScrollBarAlwaysOn)  # always visible, disabled without overflow
        # The outer pane must be free to scroll. Qt uses this same scrollbar
        # for mouse-wheel navigation and to keep focused tab controls visible.
        vertical_bar = window.properties_scroll.verticalScrollBar()
        vertical_bar.setRange(0, 100)
        vertical_bar.setValue(50)
        self.assertEqual(vertical_bar.value(), 50)
        self.assertGreaterEqual(window.properties_scroll.minimumWidth(), 420)
        self.assertLessEqual(window.properties_scroll.minimumWidth(), 430)
        # Studio palette buttons replace the single-row tab bar.
        self.assertTrue(window.properties_tabs.tabBar().isHidden())
        strip = window.properties_tab_strip
        self.assertEqual([button.text() for button in strip.buttons()],
                         ["Collision Spheres", "Collision Shape", "Ground Alignment",
             "Fire Points", "Gun Points", "Cockpit View",
             "Briefing Model Settings", "Visuals && FX", "Wireframe Generator",
             "Icon Selector", "Fire Area", "Genesis"])
        self.assertGreaterEqual(strip.row_count(), 2)
        strip.buttons()[window.ground_tab_index].click()
        self.assertEqual(
            window.properties_tabs.currentIndex(), window.ground_tab_index)
        self.assertEqual(window._tab_compatibility[window.ground_tab][0], "vanilla")
        window.properties_tabs.setCurrentIndex(window.fire_points_tab_index)
        self.assertEqual(
            window.properties_tabs.currentIndex(), window.fire_points_tab_index)
        window.properties_tabs.setCurrentIndex(window.gun_points_tab_index)
        self.assertEqual(
            window.properties_tabs.currentIndex(), window.gun_points_tab_index)

    def test_113_gun_point_type_selector_converts_selected_point_and_output(self):
        window = self._window()
        combo = window.gun_point_type_combo
        self.assertEqual(combo.itemData(0), "robo")
        self.assertEqual(combo.itemData(1), "unit")
        self.assertIn("Robo only", combo.itemText(0))
        self.assertIn("All vehicle classes", combo.itemText(1))

        window.project.gun_points_enabled = True
        window.project.gun_points = [
            GunPoint(scheme="unit", dir_z=1, gun_type=90, name="FLAK1")]
        window._select_gun_point(0)
        combo.setCurrentIndex(combo.findData("robo"))

        self.assertEqual(window.project.gun_points[0].scheme, "robo")
        self.assertEqual(window._new_gun_point_scheme, "robo")
        self.assertEqual(window.gun_point_tree.topLevelItem(0).text(1),
                         "Vanilla")
        self.assertIn("robo_*", window.gun_family_value.text())

        output = export_collision_text(window.project)
        self.assertIn("robo_num_guns = 1", output)
        self.assertIn("robo_gun_type = 90", output)
        self.assertNotIn("unit_num_guns", output)

    def test_113a_collision_add_buttons_match_sphere_colors(self):
        window = self._window()
        for button, category in (
                (window.add_legacy_button, LEGACY),
                (window.add_openneoua_collision_button, OPENNEOUA)):
            color = TYPE_COLORS[category]
            expected = f"rgb({color.red()}, {color.green()}, {color.blue()})"
            self.assertIn(expected, button.styleSheet())


    def test_114_cockpit_parser_reads_partial_axes_with_zero_fallback(self):
        text = (
            "new_vehicle 7\n"
            " cockpit_camera_offset_xyz = 12.5|0|-40\n"
            "end\n"
        )
        block = find_script_blocks(text)[0]
        enabled, x, y, z = import_cockpit_camera_block(text, block)
        self.assertTrue(enabled)
        self.assertEqual((x, y, z), (12.5, 0.0, -40.0))

    def test_115_cockpit_output_is_openneoua_vehicle_only_and_opt_in(self):
        project = CollisionProject(
            name="Wasp", source_model="wasp.sklt",
            target_category=VEHICLE, cockpit_camera_enabled=True,
            cockpit_camera_offset_x=10, cockpit_camera_offset_y=-5,
            cockpit_camera_offset_z=30)
        output = export_collision_text(project)
        self.assertIn("cockpit_camera_offset_xyz = 10|-5|30", output)

        project.cockpit_camera_enabled = False
        self.assertNotIn("cockpit_camera_offset", export_collision_text(project))
        project.cockpit_camera_enabled = True
        project.target_category = WEAPON
        self.assertNotIn("cockpit_camera_offset", export_collision_text(project))

    def test_116_overwrite_replaces_only_managed_cockpit_parameters(self):
        text = (
            "new_vehicle 17\n"
            " name = Wasp\n"
            " cockpit_camera_offset_xyz = 999|888|777\n"
            " mgun_energy = 900\n"
            "end\n"
        )
        project = CollisionProject(
            name="Wasp", source_model="wasp.sklt",
            target_category=VEHICLE, cockpit_camera_enabled=True,
            cockpit_camera_offset_x=1, cockpit_camera_offset_y=-2,
            cockpit_camera_offset_z=3)
        updated, _preview, _name = plan_script_update(
            text, "new_vehicle", 17, project, replace_all_managed=True)
        self.assertIn("cockpit_camera_offset_xyz = 1|-2|3", updated)
        self.assertNotIn("cockpit_camera_offset_xyz = 999|888|777", updated)
        self.assertIn("mgun_energy = 900", updated)

        project.cockpit_camera_enabled = False
        removed, _preview, _name = plan_script_update(
            text, "new_vehicle", 17, project, replace_all_managed=True)
        self.assertNotIn("cockpit_camera_offset", removed)
        self.assertIn("mgun_energy = 900", removed)

    def test_117_cockpit_tab_enters_fixed_preview_and_restores_orbit_state(self):
        window = self._window()
        window.viewport._yaw = 23.0
        window.viewport._pitch = -17.0
        window.viewport._zoom = 2.5
        before = (
            window.viewport._yaw, window.viewport._pitch,
            window.viewport._zoom, QPointF(window.viewport._pan))

        window.properties_tabs.setCurrentIndex(window.cockpit_tab_index)
        self.assertTrue(window.viewport.cockpit_preview_active)
        self.assertEqual(window.transform_box.title(), "Move Cockpit Camera")
        self.assertFalse(window.toolbar_view_preset_combo.isEnabled())
        self.assertFalse(hasattr(window, "selected_box"))

        window.properties_tabs.setCurrentIndex(window.collision_tab_index)
        self.assertFalse(window.viewport.cockpit_preview_active)
        after = (
            window.viewport._yaw, window.viewport._pitch,
            window.viewport._zoom, QPointF(window.viewport._pan))
        self.assertEqual(after, before)
        self.assertTrue(window.toolbar_view_preset_combo.isEnabled())

    def test_117b_cockpit_tab_height_keeps_every_palette_row_visible(self):
        window = self._window()
        window.show()
        window.properties_tabs.setCurrentIndex(window.cockpit_tab_index)
        strip = window.properties_tabs._palette_strip
        # Narrow column: fewer palette columns, so more rows than the first fit.
        for width in (1600, 1100, 900):
            window.resize(width, 800)
            for _ in range(4):
                QApplication.processEvents()
            slot = strip.container
            needed = (strip.height() + slot.layout().spacing()
                      + window.cockpit_tab_layout.sizeHint().height())
            self.assertGreaterEqual(slot.maximumHeight(), needed)
            self.assertGreaterEqual(slot.height(), needed)

    def test_118_cockpit_gizmo_moves_xyz_and_auto_enables_output(self):
        window = self._window()
        window.properties_tabs.setCurrentIndex(window.cockpit_tab_index)
        window.move_strength_spin.setValue(5)
        window._gizmo_nudge((1, -1, 1))
        self.assertTrue(window.project.cockpit_camera_enabled)
        self.assertEqual(
            (window.project.cockpit_camera_offset_x,
             window.project.cockpit_camera_offset_y,
             window.project.cockpit_camera_offset_z),
            (5.0, -5.0, 5.0))
        output = window.cockpit_output.text()
        self.assertIn("cockpit_camera_offset_xyz = 5|-5|5", output)

    def test_118b_cockpit_runtime_aspect_selector_defaults_to_4_3(self):
        window = CollisionEditorWindow()
        self.addCleanup(window.close)
        self.assertFalse(hasattr(window, "cockpit_aspect_combo"))
        self.assertFalse(hasattr(window.viewport, "_cockpit_preview_aspect"))
        self.assertEqual(window.cockpit_runtime_aspect_combo.currentText(),
                         "4:3 (default / vanilla)")
        self.assertAlmostEqual(
            window.cockpit_runtime_aspect_combo.currentData(), 4.0 / 3.0)
        self.assertAlmostEqual(window.viewport._cockpit_runtime_aspect,
                               4.0 / 3.0)

    def test_118d_cockpit_output_is_centered_and_non_scrollable(self):
        window = self._window()
        window.project.cockpit_camera_enabled = True
        window._sync_all()
        self.assertIsInstance(window.cockpit_output, QLabel)
        self.assertEqual(
            window.cockpit_output.alignment(),
            Qt.AlignmentFlag.AlignHCenter | Qt.AlignmentFlag.AlignVCenter)
        self.assertEqual(
            window.cockpit_output.focusPolicy(), Qt.FocusPolicy.NoFocus)
        self.assertIn("cockpit_camera_offset_xyz", window.cockpit_output.text())

    def test_118c_restore_script_cockpit_position_uses_imported_baseline(self):
        window = self._window()
        window.project.cockpit_camera_enabled = True
        window.project.cockpit_camera_offset_x = 0.0
        window.project.cockpit_camera_offset_y = -40.0
        window.project.cockpit_camera_offset_z = 0.0
        window._capture_loaded_cockpit_camera()

        window.project.cockpit_camera_offset_x = 3.0
        window.project.cockpit_camera_offset_y = -44.0
        window.project.cockpit_camera_offset_z = 2.0
        window._sync_all()
        self.assertTrue(window.restore_script_cockpit_button.isEnabled())

        window._restore_loaded_cockpit_camera()
        self.assertTrue(window.project.cockpit_camera_enabled)
        self.assertEqual(
            (window.project.cockpit_camera_offset_x,
             window.project.cockpit_camera_offset_y,
             window.project.cockpit_camera_offset_z),
            (0.0, -40.0, 0.0))
        self.assertFalse(window.restore_script_cockpit_button.isEnabled())

        window._loaded_cockpit_camera_enabled = False
        window.project.cockpit_camera_offset_y = -45.0
        window._sync_all()
        self.assertFalse(window.restore_script_cockpit_button.isEnabled())

    def test_119_cockpit_projection_uses_local_plus_z_forward(self):
        viewport = CollisionViewport()
        self.addCleanup(viewport.close)
        # Cockpit math uses authored UA units, not the normal editor auto-fit
        # scale. This is what keeps the real one-unit near plane meaningful.
        viewport._scale = 0.01
        viewport.set_cockpit_camera_offset(10.0, -4.0, 20.0)
        viewport.set_cockpit_preview_active(True)
        # Ten units in front on vehicle-local +Z lands ten perspective units
        # ahead of the camera; X/Y are measured relative to the authored eye.
        self.assertEqual(
            viewport._camera_vertex((10.0, -4.0, 30.0)),
            (0.0, 0.0, -6.0))
        self.assertEqual(
            viewport._camera_vertex((12.0, -6.0, 30.0)),
            (2.0, 2.0, -6.0))
        self.assertEqual(viewport._camera_state()["near_distance"], 1.0)

    def test_119b_cockpit_uses_editor_viewport_and_runtime_aspect_only(self):
        viewport = CollisionViewport()
        self.addCleanup(viewport.close)
        viewport.resize(1000, 1000)
        viewport.set_cockpit_preview_active(True)

        # Physical preview always fills the editor viewport. Runtime logical
        # aspect defaults to 4:3, matching the vanilla-safe 640x480 vid.def.
        target = viewport._cockpit_render_rect()
        self.assertFalse(hasattr(viewport, "_cockpit_preview_aspect"))
        self.assertAlmostEqual(target.width(), 1000.0)
        self.assertAlmostEqual(target.height(), 1000.0)
        self.assertAlmostEqual(viewport._cockpit_runtime_aspect, 4.0 / 3.0)

        center = target.center()
        projected_43 = viewport._project((10.0, 10.0, -6.0), target)
        self.assertAlmostEqual(
            projected_43.x(), center.x() + target.width() * 0.5, places=5)
        self.assertAlmostEqual(
            projected_43.y(), center.y() - target.height() * 0.5, places=5)

        # Selecting a widescreen logical mode changes only OpenNeoUA's matrix
        # correction; the physical preview remains the same editor viewport.
        viewport.set_cockpit_runtime_aspect(16.0 / 10.0)
        runtime_target = viewport._cockpit_render_rect()
        self.assertAlmostEqual(runtime_target.width(), target.width())
        self.assertAlmostEqual(runtime_target.height(), target.height())
        projected_1610 = viewport._project((10.0, 10.0, -6.0), target)
        runtime_aspect = 16.0 / 10.0
        half = (runtime_aspect + 1.0) * 0.5
        corr_w = half * 1.1429 / runtime_aspect
        corr_h = half * 0.85715
        self.assertAlmostEqual(
            projected_1610.x(),
            center.x() + 10.0 * (target.width() * 0.5 * corr_w) / 10.0,
            places=5)
        self.assertAlmostEqual(
            projected_1610.y(),
            center.y() - 10.0 * (target.height() * 0.5 * corr_h) / 10.0,
            places=5)
        self.assertNotAlmostEqual(projected_43.y(), projected_1610.y())

    def test_119b1_cockpit_cache_tracks_offset_and_runtime_aspect(self):
        viewport = CollisionViewport()
        self.addCleanup(viewport.close)
        viewport.resize(800, 600)

        normal_camera = viewport._camera_state()
        normal_signature = viewport._indexed_view_cache_signature(
            800, 600, normal_camera)

        viewport.set_cockpit_preview_active(True)
        cockpit_camera = viewport._camera_state()
        cockpit_signature = viewport._indexed_view_cache_signature(
            800, 600, cockpit_camera)
        self.assertNotEqual(normal_signature, cockpit_signature)

        viewport.set_cockpit_camera_offset(3.0, -25.0, 20.0)
        moved_signature = viewport._indexed_view_cache_signature(
            800, 600, viewport._camera_state())
        self.assertNotEqual(cockpit_signature, moved_signature)

        viewport.set_cockpit_runtime_aspect(16.0 / 9.0)
        widescreen_signature = viewport._indexed_view_cache_signature(
            800, 600, viewport._camera_state())
        self.assertNotEqual(moved_signature, widescreen_signature)

    def test_119b1_cockpit_forces_gpu_style_perspective_uv_mapping(self):
        viewport = CollisionViewport()
        self.addCleanup(viewport.close)
        surface = IndexedSurface(
            name="cockpit.ilbm",
            kind="texture",
            indices=bytes([1]),
            width=1,
            height=1,
            solid_index=None,
            shade_mode="none",
            shade_value=0,
            tracy_mode="none",
            map_mode="linear",
        )
        adapter = MagicMock()
        adapter.resolve_surface.return_value = surface
        face = MagicMock()
        material = MagicMock()

        regular_surface = viewport._resolve_indexed_surface(
            adapter, face, material, 0)
        self.assertEqual(regular_surface.map_mode, "linear")

        viewport.set_cockpit_preview_active(True)
        cockpit_surface = viewport._resolve_indexed_surface(
            adapter, face, material, 0)
        self.assertEqual(cockpit_surface.map_mode, "depth")

    def test_119b2_cockpit_culling_matches_opengl_window_winding(self):
        viewport = CollisionViewport()
        self.addCleanup(viewport.close)
        viewport.resize(1000, 625)
        viewport.set_cockpit_camera_offset(0.0, -40.0, 0.0)
        viewport.set_cockpit_preview_active(True)
        target = QRectF(0.0, 0.0, 1000.0, 625.0)

        # Eisenhans VP_PANZ1 polygon 0, runtime fan triangle (0, 2, 1).
        # OpenNeoUA/OpenGL sees it as GL_CCW/front-facing. Converted to Qt
        # top-left coordinates its signed area is negative. The old
        # Cockpit View culled it and removed the lower nose panel.
        points = (
            (27.0, -30.0, 10.0),
            (-27.0, -3.0, 46.0),
            (-27.0, -30.0, 10.0),
        )
        camera_points = [
            viewport._camera_vertex(point) for point in points
        ]
        screen = [
            viewport._project(point, target) for point in camera_points
        ]
        area = sum(
            screen[index].x() * screen[(index + 1) % 3].y()
            - screen[(index + 1) % 3].x() * screen[index].y()
            for index in range(3)
        )
        self.assertLess(area, 0.0)
        self.assertTrue(viewport._front_facing_from_screen_area(area))
        # The shared renderer must not apply the normal Retail whole-face
        # cull first, otherwise cockpit-only OpenGL winding never gets a chance
        # to keep this panel.
        self.assertFalse(viewport._uses_retail_source_face_culling())
        self.assertTrue(viewport._render_piece_front_facing(
            camera_points, target, viewport._camera_state(), False))

        viewport.set_cockpit_preview_active(False)
        self.assertTrue(viewport._uses_retail_source_face_culling())
        self.assertFalse(viewport._front_facing_from_screen_area(area))

    def test_119c_window_title_reports_script_vehicle_base_and_archive(self):
        window = self._window()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            window.project.name = "Eisenhans"
            window._active_script_path = root / "Vehicles.txt"
            window._active_base_path = root / "SET.BAS"
            window._active_model_reference = MagicMock(vp_normal=18)
            window._vp_table = MagicMock()
            window._vp_table.entries = [None] * 19
            window._vp_table.entry.return_value.base_name = "VP_PANZ1.base"
            window._set_modified(False)
            title = window.windowTitle()
            self.assertIn("Eisenhans", title)
            self.assertIn("VP_PANZ1.base", title)
            self.assertIn("SET.BAS", title)
            self.assertIn(str((root / "SET.BAS").resolve()), title)

    def test_119d_model_bounds_stay_on_authored_owner_during_vp_preview(self):
        window = self._window()
        window._current_owner_base_bounds = (-2.0, -3.0, -4.0, 5.0, 6.0, 7.0)
        window.project.model_scale_x = 2.0
        window.project.model_scale_y = 3.0
        window.project.model_scale_z = 4.0
        self.assertEqual(
            window._model_bounds(),
            (-4.0, -9.0, -16.0, 10.0, 18.0, 28.0))

    def test_120_weapon_mode_disables_vehicle_only_tabs(self):
        window = self._window()
        window.project.target_category = WEAPON
        window.properties_tabs.setCurrentIndex(window.cockpit_tab_index)
        window._sync_all()
        self.assertEqual(
            window.properties_tabs.currentIndex(), window.collision_tab_index)
        self.assertFalse(
            window.properties_tabs.isTabEnabled(window.fire_points_tab_index))
        self.assertFalse(
            window.properties_tabs.isTabEnabled(window.gun_points_tab_index))
        self.assertFalse(
            window.properties_tabs.isTabEnabled(window.cockpit_tab_index))
        self.assertFalse(window.viewport.cockpit_preview_active)

    def test_121_fire_point_reset_creates_origin_and_resets_existing_rack(self):
        window = self._window()
        window.project.fire_points_enabled = False
        window.project.fire_x = 12.0
        window.project.fire_y = -3.0
        window.project.fire_z = 7.0
        window.project.num_weapons = 0
        window._reset_fire_point_position()
        self.assertTrue(window.project.fire_points_enabled)
        self.assertEqual(window.project.num_weapons, 1)
        self.assertEqual(
            (window.project.fire_x, window.project.fire_y,
             window.project.fire_z),
            (0.0, 0.0, 0.0))
        self.assertEqual(window._selected_fire_point, 0)

        window.project.fire_x = 50.0
        window.project.fire_y = 10.0
        window.project.fire_z = -20.0
        window.project.num_weapons = 3
        window._reset_fire_point_position()
        self.assertEqual(window.project.num_weapons, 3)
        self.assertEqual(
            (window.project.fire_x, window.project.fire_y,
             window.project.fire_z),
            (0.0, 0.0, 0.0))

    def test_122_gun_point_reset_changes_position_only(self):
        window = self._window()
        point = GunPoint(
            scheme="unit", x=12, y=-4, z=9,
            dir_x=1, dir_y=0, dir_z=-1,
            gun_type=90, name="FLAK1")
        window.project.gun_points_enabled = True
        window.project.gun_points = [point]
        window._capture_loaded_gun_points()
        window._select_gun_point(0)
        window._zero_gun_point_position()
        self.assertEqual(point.position, (0.0, 0.0, 0.0))
        window._reset_gun_point_position()
        self.assertEqual(point.position, (12, -4, 9))
        self.assertEqual((point.dir_x, point.dir_y, point.dir_z), (1, 0, -1))
        self.assertEqual(point.gun_type, 90)
        self.assertEqual(point.name, "FLAK1")
        self.assertEqual(point.scheme, "unit")

    def test_123_shared_gizmo_moves_only_active_tab_domain(self):
        window = self._window()
        window.project.compound = [
            CollisionSphere(OPENNEOUA, x=1, y=2, z=3, radius=10)]
        window.project.fire_points_enabled = True
        window.project.fire_x = 4
        window.project.fire_y = 5
        window.project.fire_z = 6
        window.project.num_weapons = 1
        window.project.gun_points_enabled = True
        window.project.gun_points = [GunPoint(scheme="unit", x=7, y=8, z=9)]
        window._selected = 0
        window._selected_fire_point = 0
        window._selected_gun_point = 0
        window.move_strength_spin.setValue(2)

        window.properties_tabs.setCurrentIndex(window.fire_points_tab_index)
        window._gizmo_nudge((1, 0, 0))
        self.assertEqual(window.project.fire_x, 6.0)
        self.assertEqual(window.project.compound[0].x, 1)
        self.assertEqual(window.project.gun_points[0].x, 7)

        window.properties_tabs.setCurrentIndex(window.gun_points_tab_index)
        window.move_strength_spin.setValue(2)               # every tab remembers its own step
        window._gizmo_nudge((1, 0, 0))
        self.assertEqual(window.project.gun_points[0].x, 9.0)
        self.assertEqual(window.project.compound[0].x, 1)

        window.properties_tabs.setCurrentIndex(window.collision_tab_index)
        window._gizmo_nudge((1, 0, 0))
        self.assertEqual(window.project.compound[0].x, 3)

    def test_124_cockpit_gizmo_is_oblique_and_user_orbit_is_independent(self):
        window = self._window()
        window.properties_tabs.setCurrentIndex(window.cockpit_tab_index)
        window._sync_gizmo_camera()
        self.assertEqual(window.gizmo._anchor_yaw, -35.0)
        self.assertEqual(window.gizmo._anchor_pitch, 20.0)

        original_viewport = (window.viewport._yaw, window.viewport._pitch)
        window.gizmo._view_yaw_offset = 25.0
        window.gizmo._view_pitch_offset = -10.0
        window.gizmo._apply_gizmo_view_orientation()
        self.assertEqual(
            (window.viewport._yaw, window.viewport._pitch), original_viewport)
        self.assertEqual(window.gizmo._yaw, -10.0)
        self.assertEqual(window.gizmo._pitch, 10.0)
        window.gizmo.reset_view_orientation()
        self.assertEqual(window.gizmo._yaw, -35.0)
        self.assertEqual(window.gizmo._pitch, 20.0)

    def test_125_domain_context_menus_reuse_existing_workspace_actions(self):
        window = self._window()
        self.assertEqual(
            window.ground_alignment_box.title(), "Ground Alignment")
        self.assertFalse(hasattr(window, "cockpit_hint"))

        fire_menu = window._create_fire_point_context_menu()
        fire_texts = [action.text() for action in fire_menu.actions()]
        self.assertIn("Add Fire Point", fire_texts)
        self.assertIn("Remove Selected Fire Point", fire_texts)
        self.assertIn("Reset Position to 0 / 0 / 0", fire_texts)
        self.assertIn("Show Fire Points", fire_texts)

        gun_menu = window._create_gun_point_context_menu()
        gun_texts = [action.text() for action in gun_menu.actions()]
        # Same turret menu as the Sector Editor Buildings tab, plus the script tools.
        for text in ("Add Gun Point", "Duplicate Selected", "Reset Position (0, 0, 0)",
                     "Remove Selected", "Remove All Gun Points", "Show Turret Limits",
                     "Show Gun Points", "Restore Loaded Position", "Reset All"):
            self.assertIn(text, gun_texts)
        self.assertNotIn("Add Legacy Radius", gun_texts)
        self.assertNotIn("Reset View", gun_texts)
        gun_submenus = {
            action.text(): action.menu() for action in gun_menu.actions()
            if action.menu() is not None
        }
        self.assertIn("Gun Point Type", gun_submenus)
        self.assertIn("View Preset", gun_submenus)

        cockpit_menu = window._create_cockpit_context_menu()
        cockpit_texts = [action.text() for action in cockpit_menu.actions()]
        self.assertIn("Enable Cockpit Camera Offset", cockpit_texts)
        self.assertIn("Reset Position to 0 / 0 / 0", cockpit_texts)
        self.assertIn("Restore Script Position", cockpit_texts)
        cockpit_submenus = {
            action.text(): action.menu() for action in cockpit_menu.actions()
            if action.menu() is not None
        }
        self.assertIn("Runtime Model", cockpit_submenus)
        self.assertIn("Runtime Aspect", cockpit_submenus)

    def test_126_turret_limits_follow_vehicle_override_order(self):
        text = (
            "new_vehicle 90\n"
            " name = Flak\n"
            " gun_side_angle = 1000\n"
            " gun_up_angle = 500\n"
            "end\n"
            "modify_vehicle 90\n"
            " gun_side_angle = 3200\n"
            " gun_down_angle = 300\n"
            "end\n"
            "new_vehicle 91\n"
            " name = Locked\n"
            "end\n"
            "new_vehicle 92\n"
            " gun_side_angle = 3211\n"
            " gun_up_angle = 9999\n"
            " gun_down_angle = 3201\n"
            "end\n"
        )
        limits = import_turret_limits(text)
        self.assertEqual(
            (limits[90].side, limits[90].up, limits[90].down),
            (3200, 500, 300))
        self.assertTrue(limits[90].enabled)
        self.assertEqual(limits[90].source_kind, "modify_vehicle")
        self.assertFalse(limits[91].enabled)
        self.assertEqual(limits[91].source_kind, "new_vehicle")
        self.assertEqual(
            (limits[92].side, limits[92].up, limits[92].down),
            (3200, 1600, 1600))

    def test_127_turret_update_patches_referenced_vehicle_not_mount(self):
        text = (
            "new_vehicle 56\n"
            " name = Carrier\n"
            " unit_num_guns = 1\n"
            " unit_act_gun = 0\n"
            " unit_gun_type = 90\n"
            "end\n"
            "new_vehicle 90\n"
            " name = Flak\n"
            " gun_side_angle = 1000\n"
            " gun_up_angle = 500\n"
            " gun_down_angle = 200\n"
            "end\n"
        )
        limits = import_turret_limits(text)
        limits[90].side = 2300
        limits[90].up = 1200
        limits[90].down = 900
        limits[90].dirty = True
        project = CollisionProject(
            name="Carrier", source_model="carrier.sklt",
            target_category=VEHICLE, gun_points_enabled=True,
            gun_points=[GunPoint(gun_type=90, dir_z=1)],
            turret_limits=limits,
        )
        updated, preview, _name = plan_script_update(
            text, "new_vehicle", 56, project)
        carrier_text, flak_text = updated.split("new_vehicle 90", 1)
        self.assertNotIn("gun_side_angle", carrier_text)
        self.assertIn("gun_side_angle = 2300", flak_text)
        self.assertIn("gun_up_angle = 1200", flak_text)
        self.assertIn("gun_down_angle = 900", flak_text)
        self.assertIn("new_vehicle 90", preview)

    def test_128_turret_grid_rotates_with_gun_direction(self):
        forward = turret_limit_grid(
            (1, 2, 3), (0, 0, 1), 1000, 500, 250, 10, segments=4)
        rotated = turret_limit_grid(
            (1, 2, 3), (1, 0, 0), 1000, 500, 250, 10, segments=4)
        self.assertEqual(forward["side"][0][2], (1.0, 2.0, 13.0))
        self.assertEqual(rotated["side"][0][2], (11.0, 2.0, 3.0))
        self.assertLess(forward["up"][0][2][1], 2.0)
        self.assertGreater(forward["down"][0][2][1], 2.0)
        self.assertEqual(turret_limit_grid(
            (0, 0, 0), (0, 0, 0), 1000, 500, 250, 10), {})

    def test_129_gun_point_table_keeps_family_and_adds_live_limits(self):
        window = self._window()
        window.project.gun_points_enabled = True
        window.project.gun_points = [
            GunPoint(scheme="unit", x=4, y=5, z=6, dir_z=1,
                     gun_type=90, name="Flak"),
            GunPoint(scheme="unit", x=-4, y=5, z=6, dir_z=1,
                     gun_type=90, name="Flak twin"),
        ]
        window.project.turret_limits = {
            90: TurretLimits(90, True, 2300, 1200, 900,
                             "new_vehicle", "Flak")}
        window._select_gun_point(0)
        headers = [
            window.gun_point_tree.headerItem().text(index)
            for index in range(window.gun_point_tree.columnCount())
        ]
        self.assertEqual(headers[:6], [
            "Gun", "Family", "Vehicle", "Side", "Up", "Down"])
        self.assertFalse(hasattr(window, "turret_limits_check"))
        self.assertEqual(window.reset_all_gun_points_button.text(), "Reset All")
        self.assertEqual(window.turret_limit_sliders["side"].maximum(), 3200)
        self.assertEqual(window.turret_limit_spins["side"].maximum(), 3200)
        self.assertEqual(window.turret_limit_sliders["up"].maximum(), 1600)
        self.assertEqual(window.turret_limit_spins["up"].maximum(), 1600)
        self.assertEqual(window.turret_limit_sliders["down"].maximum(), 1600)
        self.assertEqual(window.turret_limit_spins["down"].maximum(), 1600)
        self.assertFalse(window.gun_point_tree.rootIsDecorated())
        self.assertEqual(window.gun_point_tree.indentation(), 0)
        widths = [
            window.gun_point_tree.columnWidth(index)
            for index in range(window.gun_point_tree.columnCount())]
        self.assertEqual(widths[0], 38)
        self.assertGreaterEqual(widths[1], 76)
        self.assertGreaterEqual(widths[2], 56)
        self.assertEqual(sum(widths), max(
            398, window.gun_point_tree.viewport().width()))
        first = window.gun_point_tree.topLevelItem(0)
        self.assertEqual(
            [first.text(index) for index in range(1, 6)],
            ["OpenNeoUA", "90", "2300", "1200", "900"])

        window.turret_limit_sliders["side"].setValue(2400)
        self.assertEqual(window.project.turret_limits[90].side, 2400)
        self.assertTrue(window.project.turret_limits[90].dirty)
        self.assertEqual(window.turret_limit_spins["side"].value(), 2400)
        self.assertEqual(window.gun_point_tree.topLevelItem(0).text(3), "2400")
        self.assertEqual(window.gun_point_tree.topLevelItem(1).text(3), "2400")
        self.assertEqual(window.viewport._turret_limits[1], (0.0, 0.0, 1.0))

        window.gun_dir_spins["x"].setValue(1)
        window.gun_dir_spins["z"].setValue(0)
        self.assertEqual(window.viewport._turret_limits[1], (1.0, 0.0, 0.0))

        window.turret_limit_spins["up"].setValue(9999)
        self.assertEqual(window.project.turret_limits[90].up, 1600)

    def test_130_side_values_above_3100_render_as_full_rotation(self):
        grid = turret_limit_grid(
            (0, 0, 0), (0, 0, 1), 3200, 1200, 900, 10, segments=8)
        first = grid["side"][0][0]
        last = grid["side"][0][-1]
        self.assertAlmostEqual(first[0], last[0], places=7)
        self.assertAlmostEqual(first[2], last[2], places=7)
        self.assertEqual(len(grid["meridians"]), 4)

    def test_131_reset_all_restores_mounts_and_all_turret_angles(self):
        window = self._window()
        window.project.gun_points_enabled = True
        window.project.gun_points = [
            GunPoint(scheme="unit", x=4, y=5, z=6, dir_z=1,
                     gun_type=90, name="Flak"),
        ]
        window.project.turret_limits = {
            90: TurretLimits(90, True, 2300, 1200, 900,
                             "new_vehicle", "Flak"),
            91: TurretLimits(91, True, 3200, 750, 400,
                             "new_vehicle", "Flak 2"),
        }
        window._capture_loaded_gun_points()

        window.project.gun_points[0].x = 99
        window.project.turret_limits[90].side = 100
        window.project.turret_limits[90].dirty = True
        window.project.turret_limits[91].down = 2000
        window.project.turret_limits[91].dirty = True
        window._reset_all_gun_points()

        self.assertEqual(window.project.gun_points[0].position, (4, 5, 6))
        self.assertEqual(
            (window.project.turret_limits[90].side,
             window.project.turret_limits[90].up,
             window.project.turret_limits[90].down),
            (2300, 1200, 900))
        self.assertEqual(window.project.turret_limits[91].down, 400)
        self.assertFalse(window.project.turret_limits[90].dirty)
        self.assertFalse(window.project.turret_limits[91].dirty)



    def test_132_second_toolbar_has_tab_reset_reset_view_and_vanm_controls(self):
        window = self._window()
        toolbar = window.model_preview_scale_toolbar
        widgets = [
            toolbar.widgetForAction(action) for action in toolbar.actions()]
        reset_index = widgets.index(window.reset_tab_button)
        reset_view_index = widgets.index(window.toolbar_reset_view_button)
        play_index = widgets.index(window.play_button)
        step_index = widgets.index(window.step_button)
        speed_index = widgets.index(window.speed_spin)
        self.assertLess(reset_index, reset_view_index)
        self.assertLess(reset_view_index, play_index)
        self.assertLess(play_index, step_index)
        self.assertLess(step_index, speed_index)
        self.assertLess(speed_index, widgets.index(window.model_scale_x_spin))
        self.assertEqual(window.reset_tab_button.text(), "Reset")
        self.assertEqual(window.toolbar_reset_view_button.text(), "Reset View")
        self.assertEqual(window.play_button.text(), "Play")
        self.assertEqual(window.step_button.text(), ">>")
        self.assertEqual(window.speed_spin.value(), DEFAULT_ANIMATION_SPEED)

    def test_132a_collision_tab_owns_sphere_editing_and_history_buttons(self):
        window = self._window()
        labels = {
            button.text() for button in (
                window.spheres_box.findChildren(QPushButton)
                + window.spheres_box.findChildren(QToolButton))
        }
        for label in (
                "Add Legacy Radius", "Add OpenNeoUA Collision",
                "Duplicate Sphere", "Delete Sphere",
                "Generate Collision Spheres", "Select All Spheres",
                "Change Sphere Type",
                "Mirror Selected Sphere", "Undo", "Redo"):
            self.assertIn(label, labels)
        self.assertNotIn("Delete All Collisions", labels)
        self.assertIsNone(window.findChild(QToolBar, "collisionTools"))

    def test_132b_sphere_context_select_all_includes_legacy_and_compound(self):
        window = self._window()
        window.project.legacy = CollisionSphere(LEGACY, radius=10)
        window.project.compound = [
            CollisionSphere(OPENNEOUA, x=1, radius=2),
            CollisionSphere(OPENNEOUA, x=3, radius=4),
        ]
        window._sync_all()
        menu = window._create_sphere_context_menu(0)
        action = next(
            action for action in menu.actions()
            if action.text() == "Select All Spheres")
        self.assertTrue(action.isEnabled())
        action.trigger()
        self.assertEqual(window._selected_sphere_indices(), {0, 1, 2})
        self.assertEqual(
            window.properties_tabs.currentIndex(), window.collision_tab_index)
        menu.deleteLater()

    def test_132c_collision_overlays_follow_their_workspace_tabs(self):
        window = self._window()
        window.properties_tabs.setCurrentIndex(window.collision_shape_tab_index)
        self.assertTrue(window.viewport._collision_shape_overlay_visible)
        window.properties_tabs.setCurrentIndex(window.collision_tab_index)
        self.assertFalse(window.viewport._collision_shape_overlay_visible)
        window.properties_tabs.setCurrentIndex(window.fire_points_tab_index)
        self.assertFalse(window.viewport._collision_shape_overlay_visible)

    def test_133_reset_current_tab_keeps_other_workspace_changes(self):
        window = self._window()
        window.project.legacy = CollisionSphere(LEGACY, radius=10)
        window.project.fire_points_enabled = True
        window.project.fire_x = 12
        window._capture_tab_reset_baseline()

        window.project.legacy.radius = 99
        window.project.fire_x = 77
        window.properties_tabs.setCurrentIndex(window.collision_tab_index)
        window._sync_all()
        self.assertTrue(window.reset_tab_button.isEnabled())
        with patch(
                "entity_designer.editor.QMessageBox.question",
                return_value=QMessageBox.StandardButton.Yes):
            window._reset_current_tab()

        self.assertEqual(window.project.legacy.radius, 10)
        self.assertEqual(window.project.fire_x, 77)
        window.undo()
        self.assertEqual(window.project.legacy.radius, 99)

    def test_134_source_panel_has_no_diagnostic_context_label(self):
        window = self._window()
        window._sync_all()
        self.assertFalse(hasattr(window, "source_detail_label"))


    def test_135_host_station_export_updates_referenced_gun_vehicle(self):
        text = (
            "new_vehicle 56\n"
            "    model = robo\n"
            "    name = Resistance_Host_Station\n"
            "    shield = 70\n"
            "    robo_num_guns = 1\n"
            "    robo_act_gun = 0\n"
            "    robo_gun_pos_x = 0\n"
            "    robo_gun_pos_y = -200\n"
            "    robo_gun_pos_z = 55\n"
            "    robo_gun_dir_x = 0\n"
            "    robo_gun_dir_y = 0\n"
            "    robo_gun_dir_z = 1\n"
            "    robo_gun_type = 90\n"
            "    robo_gun_name = Resistance_Hs_Flak_1\n"
            "end\n\n"
            "new_vehicle 90\n"
            "    model = gun\n"
            "    name = Resistance_Hs_Flak_1\n"
            "    energy = 10000\n"
            "    gun_side_angle = 2550\n"
            "    gun_up_angle = 1500\n"
            "    gun_down_angle = 1000\n"
            "end\n"
        )
        carrier = find_script_blocks(text)[0]
        _enabled, points = import_gun_points_block(text, carrier)
        limits = import_turret_limits(text)
        self.assertEqual(points[0].gun_type, 90)
        self.assertEqual(limits[90].source_name, "Resistance_Hs_Flak_1")

        limits[90].side = 500
        limits[90].dirty = True
        project = CollisionProject(
            name="Resistance_Host_Station",
            source_model="VP_ROBO.sklt",
            target_category=VEHICLE,
            gun_points_enabled=True,
            gun_points=points,
            turret_limits=limits,
        )
        updated, preview, name = plan_script_update(
            text, "new_vehicle", 56, project, replace_all_managed=True)

        self.assertEqual(name, "Resistance_Host_Station")
        host_text, flak_text = updated.split("new_vehicle 90", 1)
        self.assertIn("shield = 70", host_text)
        self.assertIn("robo_gun_type = 90", host_text)
        self.assertNotIn("gun_side_angle", host_text)
        self.assertIn("name = Resistance_Hs_Flak_1", flak_text)
        self.assertIn("energy = 10000", flak_text)
        self.assertIn("gun_side_angle = 500", flak_text)
        self.assertIn("gun_up_angle = 1500", flak_text)
        self.assertIn("gun_down_angle = 1000", flak_text)
        self.assertNotIn("gun_side_angle = 2550", updated)
        self.assertIn("-    gun_side_angle = 2550", preview)
        self.assertIn("+    gun_side_angle = 500", preview)

    def test_unit_gun_flags_stay_on_their_own_mount(self):
        text = (
            "new_vehicle 80\n"
            "    model = plane\n"
            "    name = Zeppelin\n"
            "    unit_num_guns = 2\n"
            "    unit_act_gun = 0\n"
            "    unit_gun_pos_xyz = 0|-45|25\n"
            "    unit_gun_type = 106\n"
            "    unit_gun_protect = 1\n"
            "    unit_gun_show_ui = 1\n"
            "    unit_act_gun = 1\n"
            "    unit_gun_pos_xyz = 0|45|-52\n"
            "    unit_gun_type = 107\n"
            "    unit_gun_no_switch = maybe\n"
            "end\n"
        )
        block = find_script_blocks(text)[0]
        _enabled, points = import_gun_points_block(text, block)
        self.assertEqual(
            [(p.protect, p.no_switch, p.show_ui) for p in points],
            [(True, False, True), (False, False, False)])

        points[1].no_switch = True
        project = CollisionProject(
            name="Zeppelin", source_model="VP_ZEPP.sklt",
            target_category=VEHICLE, gun_points_enabled=True,
            gun_points=points)
        updated, _preview, _name = plan_script_update(
            text, "new_vehicle", 80, project, replace_all_managed=True)

        first, second = updated.split("unit_act_gun = 1", 1)
        self.assertIn("unit_gun_protect = 1", first)
        self.assertIn("unit_gun_show_ui = 1", first)
        self.assertNotIn("unit_gun_no_switch", first)
        self.assertIn("unit_gun_no_switch = 1", second)
        self.assertNotIn("unit_gun_protect", second)
        self.assertNotIn("unit_gun_show_ui", second)
        self.assertNotIn("maybe", updated)

    def test_136_export_round_trip_preserves_unmanaged_data_and_updates_all_workspaces(self):
        text = (
            "; preserve header\r\n"
            "new_vehicle 56\r\n"
            "    name = Resistance_Host_Station\r\n"
            "    mass = 10000\r\n"
            "    radius = 200\r\n"
            "    overeof = 150\r\n"
            "    fire_x = 10\r\n"
            "    fire_y = 20\r\n"
            "    fire_z = 30\r\n"
            "    num_weapons = 2\r\n"
            "    cockpit_camera_offset_xyz = 1_2_3\r\n"
            "    robo_num_guns = 1\r\n"
            "    robo_act_gun = 0\r\n"
            "    robo_gun_pos_x = 0\r\n"
            "    robo_gun_pos_y = -200\r\n"
            "    robo_gun_pos_z = 55\r\n"
            "    robo_gun_dir_x = 0\r\n"
            "    robo_gun_dir_y = 0\r\n"
            "    robo_gun_dir_z = 1\r\n"
            "    robo_gun_type = 90\r\n"
            "    robo_gun_name = Resistance_Hs_Flak_1\r\n"
            "    coll_num = 1\r\n"
            "    coll_act = 0\r\n"
            "    coll_xyz = 1_2_3\r\n"
            "    coll_radius = 100\r\n"
            "    begin_fx\r\n"
            "        offset_xyz = 999_0_0\r\n"
            "    end\r\n"
            "end\r\n"
            "new_vehicle 90\r\n"
            "    name = Resistance_Hs_Flak_1\r\n"
            "    gun_side_angle = 2550\r\n"
            "    gun_up_angle = 1500\r\n"
            "    gun_down_angle = 1000\r\n"
            "end\r\n"
        )
        limits = import_turret_limits(text)
        limits[90].down = 777
        limits[90].dirty = True
        project = CollisionProject(
            name="Resistance_Host_Station", source_model="VP_ROBO.sklt",
            target_category=VEHICLE,
            legacy=CollisionSphere(LEGACY, radius=222),
            compound=[CollisionSphere(OPENNEOUA, 11, 12, 13, 144)],
            overeof_enabled=True, overeof=175,
            fire_points_enabled=True, fire_x=40, fire_y=50, fire_z=60,
            num_weapons=3, num_weapons_max=5,
            cockpit_camera_enabled=True,
            cockpit_camera_offset_x=7, cockpit_camera_offset_y=8,
            cockpit_camera_offset_z=9,
            gun_points_enabled=True,
            gun_points=[GunPoint(
                scheme="robo", x=4, y=-210, z=65,
                dir_x=1, dir_y=0, dir_z=0,
                gun_type=90, name="Resistance_Hs_Flak_1")],
            turret_limits=limits,
        )
        updated, _preview, _name = plan_script_update(
            text, "new_vehicle", 56, project, replace_all_managed=True)

        self.assertIn("\r\n", updated)
        self.assertIn("mass = 10000", updated)
        self.assertIn("begin_fx\r\n        offset_xyz = 999_0_0\r\n    end", updated)
        for expected in (
                "radius = 222", "overeof = 175", "fire_x = 40",
                "fire_y = 50", "fire_z = 60", "num_weapons = 3~5",
                "cockpit_camera_offset_xyz = 7|8|9",
                "robo_gun_pos_x = 4", "robo_gun_pos_y = -210",
                "robo_gun_pos_z = 65", "robo_gun_dir_x = 1",
                "robo_gun_dir_z = 0", "robo_gun_type = 90",
                "coll_num = 1", "coll_xyz = 11|12|13", "coll_radius = 144",
                "gun_down_angle = 777"):
            self.assertIn(expected, updated)

    def test_137_vertical_turret_limits_clamp_to_1600_but_side_keeps_3200(self):
        text = (
            "new_vehicle 90\n"
            " gun_side_angle = 9999\n"
            " gun_up_angle = 9999\n"
            " gun_down_angle = 9999\n"
            "end\n"
        )
        limits = import_turret_limits(text)
        self.assertEqual(
            (limits[90].side, limits[90].up, limits[90].down),
            (3200, 1600, 1600))
        limits[90].dirty = True
        rendered = export_collision_text(CollisionProject(
            name="x", source_model="x.sklt", target_category=VEHICLE,
            turret_limits=limits))
        self.assertIn("gun_side_angle = 3200", rendered)
        self.assertIn("gun_up_angle = 1600", rendered)
        self.assertIn("gun_down_angle = 1600", rendered)

    def test_138_last_modify_vehicle_angle_override_is_patched(self):
        text = (
            "new_vehicle 56\n"
            " name = Carrier\n"
            " unit_num_guns = 1\n"
            " unit_act_gun = 0\n"
            " unit_gun_type = 90\n"
            "end\n"
            "new_vehicle 90\n"
            " name = Flak\n"
            " gun_side_angle = 1000\n"
            "end\n"
            "modify_vehicle 90\n"
            " gun_side_angle = 1400\n"
            "end\n"
            "modify_vehicle 90\n"
            " gun_side_angle = 2000\n"
            " gun_up_angle = 500\n"
            "end\n"
        )
        limits = import_turret_limits(text)
        self.assertEqual(limits[90].side, 2000)
        self.assertEqual(limits[90].source_kind, "modify_vehicle")
        limits[90].side = 500
        limits[90].dirty = True
        project = CollisionProject(
            name="Carrier", source_model="carrier.sklt",
            target_category=VEHICLE, gun_points_enabled=True,
            gun_points=[GunPoint(gun_type=90)], turret_limits=limits)
        updated, _preview, _name = plan_script_update(
            text, "new_vehicle", 56, project)
        self.assertEqual(updated.count("gun_side_angle = 1400"), 1)
        self.assertEqual(updated.count("gun_side_angle = 500"), 1)
        self.assertNotIn("gun_side_angle = 2000", updated)

    def test_138a_script_status_ignores_export_rounding_and_turret_metadata(self):
        window = self._window()
        window.project = CollisionProject(
            target_category=VEHICLE,
            gun_points_enabled=True,
            gun_points=[GunPoint(gun_type=90, x=1.123456789)],
            turret_limits={90: TurretLimits(
                vehicle_id=90, enabled=True, side=1200,
                source_kind="new_vehicle")},
        )
        window._capture_tab_reset_baseline()
        window.project.gun_points[0].x = 1.123457
        window.project.turret_limits[90].source_kind = "modify_vehicle"
        self.assertEqual(window._changed_script_tabs(), set())

        window.project.gun_points[0].x = 1.5
        self.assertEqual(window._changed_script_tabs(), {"gun"})

    def test_138b_disabled_tabs_ignore_non_authored_values(self):
        window = self._window()
        window.project = CollisionProject(target_category=VEHICLE)
        window._capture_tab_reset_baseline()
        window.project.cockpit_camera_offset_x = 1000
        window.project.fire_x = 500
        window.project.briefing_size = 777
        window.project.overeof = 50
        self.assertEqual(window._changed_script_tabs(), set())

    def test_138c_script_refresh_preserves_unapplied_tab_baselines(self):
        # A game browser may load an effective script merged from multiple
        # definitions. The saved file can omit unchanged Gun Points entirely.
        window = self._window()
        with tempfile.TemporaryDirectory() as temp:
            script = Path(temp) / "VEHICLE.SCR"
            script.write_text(
                "new_vehicle 56\n"
                "    name = Carrier\n"
                "    radius = 35\n"
                "end\n", encoding="utf-8")
            window._active_script_path = script
            window._active_script_kind = "new_vehicle"
            window._active_script_id = 56
            window.project = CollisionProject(
                target_category=VEHICLE,
                legacy=CollisionSphere(LEGACY, radius=30),
                gun_points_enabled=True,
                gun_points=[GunPoint(gun_type=90, x=12.0)],
                turret_limits={90: TurretLimits(
                    vehicle_id=90, enabled=True, side=1200)},
            )
            window._capture_tab_reset_baseline()
            window.project.legacy.radius = 35
            self.assertEqual(window._changed_script_tabs(), {"collision"})
            self.assertTrue(window._refresh_linked_script_baseline({"collision"}))
            self.assertEqual(window._changed_script_tabs(), set())
            self.assertTrue(window.project.gun_points_enabled)
            self.assertEqual(window.project.gun_points[0].gun_type, 90)

    def test_138d_preview_skipped_tabs_remain_pending(self):
        window = self._window()
        with tempfile.TemporaryDirectory() as temp:
            script = Path(temp) / "VEHICLE.SCR"
            script.write_text(
                "new_vehicle 56\n"
                "    name = Carrier\n"
                "    radius = 35\n"
                "end\n", encoding="utf-8")
            window._active_script_path = script
            window._active_script_kind = "new_vehicle"
            window._active_script_id = 56
            window.project = CollisionProject(
                target_category=VEHICLE,
                legacy=CollisionSphere(LEGACY, radius=30),
                gun_points_enabled=True,
                gun_points=[GunPoint(gun_type=90, x=10)],
            )
            window._capture_tab_reset_baseline()
            window.project.legacy.radius = 35
            window.project.gun_points[0].x = 20
            self.assertTrue(window._refresh_linked_script_baseline({"collision"}))
            self.assertEqual(window._changed_script_tabs(), {"gun"})

    def test_138e_gun_export_keeps_limits_from_other_catalog_sources(self):
        window = self._window()
        with tempfile.TemporaryDirectory() as temp:
            script = Path(temp) / "VEHICLE.SCR"
            script.write_text(
                "new_vehicle 56\n"
                "    name = Carrier\n"
                "    unit_num_guns = 1\n"
                "    unit_act_gun = 0\n"
                "    unit_gun_pos_xyz = 20|0|0\n"
                "    unit_gun_type = 90\n"
                "end\n", encoding="utf-8")
            window._active_script_path = script
            window._active_script_kind = "new_vehicle"
            window._active_script_id = 56
            window.project = CollisionProject(
                target_category=VEHICLE,
                gun_points_enabled=True,
                gun_points=[GunPoint(gun_type=90, x=10)],
                turret_limits={90: TurretLimits(
                    vehicle_id=90, enabled=True, side=1200)},
            )
            window._capture_tab_reset_baseline()
            window.project.gun_points[0].x = 20
            self.assertEqual(window._changed_script_tabs(), {"gun"})
            self.assertTrue(window._refresh_linked_script_baseline({"gun"}))
            self.assertEqual(window._changed_script_tabs(), set())
            self.assertEqual(window.project.turret_limits[90].side, 1200)

    def test_139_editable_overwrite_preview_contains_only_changed_tabs(self):
        project = CollisionProject(
            name="Leonid", source_model="leonid.sklt",
            target_category=VEHICLE,
            legacy=CollisionSphere(LEGACY, radius=30),
            compound=[CollisionSphere(OPENNEOUA, 1, 2, 3, 40)],
            fire_points_enabled=True, fire_x=10, fire_y=20, fire_z=30,
            num_weapons=2,
        )
        preview = build_editable_overwrite_preview(
            "new_vehicle", 37, project, {"collision"})
        self.assertIn("; [Tab: Collision]", preview)
        self.assertIn("radius = 30", preview)
        self.assertIn("coll_radius = 40", preview)
        self.assertNotIn("; [Tab: Fire Points]", preview)
        self.assertNotIn("fire_x =", preview)

    def test_ground_alignment_overwrite_preserves_collision_shape_alias_and_paths(self):
        window = self._window()
        source = (
            "new_vehicle 44\n    radius = 30\n    overeof = 0\n"
            "    collision_shape_normal = Data/Collisions/Static.collision ; keep\n"
            "    collision_shape_wait = Data/Collisions/Static_wait.collision\nend\n"
        )
        window.project = CollisionProject(
            target_category=VEHICLE, overeof_enabled=True, overeof=0,
            collision_shape_path="Data/Collisions/Static.collision",
            collision_shape_wait_path="Data/Collisions/Static_wait.collision",
        )
        window._capture_tab_reset_baseline()
        window.project.overeof = 6
        groups = window._changed_script_tabs()
        self.assertEqual(groups, {"ground"})
        preview = build_editable_overwrite_preview("new_vehicle", 44, window.project, groups)
        self.assertNotIn("collision_shape", preview)
        updated, applied = apply_editable_overwrite_preview(source, preview, "new_vehicle", 44)
        self.assertEqual(applied, {"ground"})
        self.assertEqual(updated, source.replace("overeof = 0", "overeof = 6"))

    def test_139a_collision_shape_path_marks_its_own_tab_as_changed(self):
        window = self._window()
        window.project = CollisionProject(
            target_category=VEHICLE,
            collision_shape_path="Data/Collisions/Weasel.collision",
        )
        window._capture_tab_reset_baseline()

        window.project.collision_shape_path = (
            "Data/Collisions/WeaselFF.collision")

        self.assertEqual(window._changed_script_tabs(), {"collision_shape"})
        preview = build_editable_overwrite_preview(
            "new_vehicle", 1, window.project, window._changed_script_tabs())
        self.assertIn(
            "collision_shape_normal = Data/Collisions/WeaselFF.collision",
            preview)

    def test_139b_overwrite_blocks_generated_shape_until_it_is_exported(self):
        window = self._window()
        window._active_script_path = Path("C:/UA/Data/Scripts/Vehicles.cfg")
        window._active_script_id = 1
        window._active_script_kind = "new_vehicle"
        window.project.target_category = VEHICLE
        window.project.collision_shape = _sample_shape()
        window.project.collision_shape_path = ""
        window.project.collision_shape_file_path = ""

        with patch.object(QMessageBox, "warning") as warning, patch.object(
                editor_files_module, "ApplyScriptDialog") as apply_dialog:
            window.overwrite_loaded_script()

        apply_dialog.assert_not_called()
        warning.assert_called_once()
        self.assertEqual(warning.call_args.args[1], "Export Collision Shape first")
        self.assertIn("has not been exported", warning.call_args.args[2])

    def test_139c_weapon_collision_shape_follows_the_vehicle_rules(self):
        window = self._window()
        window.project = CollisionProject(
            target_category=WEAPON,
            collision_shape_path="Data/Collisions/Rocket.collision",
        )
        window._capture_tab_reset_baseline()
        self.assertTrue(window.properties_tabs.isTabEnabled(window.collision_shape_tab_index))
        window.project.collision_shape_path = "Data/Collisions/RocketFF.collision"

        self.assertEqual(window._changed_script_tabs(), {"collision_shape"})
        preview = build_editable_overwrite_preview(
            "new_weapon", 5, window.project, window._changed_script_tabs())
        self.assertIn(
            "collision_shape = Data/Collisions/RocketFF.collision", preview)
        source = "new_weapon 5\n name = Rocket\n radius = 3\nend\n"
        updated, groups = apply_editable_overwrite_preview(
            source, preview, "new_weapon", 5)
        self.assertEqual(groups, {"collision_shape"})
        self.assertIn("collision_shape = Data/Collisions/RocketFF.collision", updated)

    def test_139c_laser_disables_shape_and_restores_it_for_rocket(self):
        text = ("new_weapon 7\n model = LaSeR\n name = Beam\n"
                " vp_normal = 1\n radius = 5\nend\n")
        window, script = self._script_unit_window(
            object_id=7, object_kind="new_weapon", script_text=text)
        tab = window.collision_shape_tab_index
        self.assertFalse(window.properties_tabs.isTabEnabled(tab))
        self.assertFalse(window.generate_collision_shape_button.isEnabled())
        self.assertFalse(window.export_collision_shape_action.isEnabled())
        with patch.object(window, "_refresh_collision_geometry_widget") as refresh:
            window.generate_collision_shape()
        refresh.assert_not_called()

        script.write_text(text.replace("LaSeR", "rocket"), encoding="utf-8")
        window.reload_fx_from_file()
        self.assertTrue(window.properties_tabs.isTabEnabled(tab))
        window.properties_tabs.setCurrentIndex(tab)
        script.write_text(text, encoding="utf-8")
        window.reload_fx_from_file()
        self.assertFalse(window.properties_tabs.isTabEnabled(tab))
        self.assertEqual(window.properties_tabs.currentIndex(), window.collision_tab_index)

    def test_139c_laser_collision_preview_uses_authored_tint(self):
        text = ("new_weapon 7\n model = laser\n name = Beam\n vp_normal = 1\n"
                " tint = 255|25|15|200\n scale_xyz = 0.05|0.05|0.6\nend\n")
        window, script = self._script_unit_window(
            object_id=7, object_kind="new_weapon", script_text=text)
        view = window.viewport
        self.assertEqual(view.model_preview_scale, (0.05, 0.05, 0.6))
        image = QImage(480, 360, QImage.Format.Format_ARGB32)
        painter = QPainter(image)
        try:
            with patch.object(view, "_draw_fx_layer") as layer:
                view._paint_viewport(painter)
            self.assertEqual(layer.call_args.args[-1], (255, 25, 15))
            self.assertAlmostEqual(layer.call_args.args[-2], 200 / 255)
        finally:
            painter.end()
        script.write_text(text.replace("255|25|15|200", "40|255|20|255"), encoding="utf-8")
        window.reload_fx_from_file()
        self.assertEqual(view.model_preview_tint, (40, 255, 20, 255))

    def test_139c_tinted_preview_keeps_animation_frames(self):
        text = ("new_weapon 7\n model = laser\n vp_normal = 1\n"
                " tint = 255|25|15|255\nend\n")
        window, _script = self._script_unit_window(
            object_id=7, object_kind="new_weapon", script_text=text)
        view = window.viewport
        view.resize(480, 360)
        view._show_grid = view._show_axes = False
        view._materials = [ViewMaterial("animated", anim_frames=[(100, 0, 0), (100, 1, 0)])]
        view._reset_animation_states()
        view.play_animation(True)
        self.assertTrue(view._anim_playing)
        rendered = []

        def draw_model(painter, target, *_args, **_kwargs):
            rendered.append(view._anim_states[0][0])
            painter.fillRect(QRectF(20, 20, 20, 20), QColor(10, 200, 100))

        try:
            for time_ms in (0, 110):
                view.seek_animation(time_ms)
                image = QImage(480, 360, QImage.Format.Format_ARGB32)
                painter = QPainter(image)
                try:
                    with patch.object(view, "_render_scene", side_effect=draw_model):
                        view._paint_viewport(painter)
                finally:
                    painter.end()
                pixel = image.pixelColor(25, 25)
                self.assertGreater(pixel.red(), pixel.green() * 3)
                self.assertGreater(pixel.red(), pixel.blue() * 3)
            self.assertEqual(rendered, [0, 1])
        finally:
            view.play_animation(False)

    def test_139d_overwrite_blocks_unexported_weapon_shape(self):
        window = self._window()
        window._active_script_path = Path("C:/UA/Data/Scripts/Weapons.cfg")
        window._active_script_id = 5
        window._active_script_kind = "new_weapon"
        window.project.target_category = WEAPON
        window.project.collision_shape = _sample_shape()
        window.project.collision_shape_path = ""
        window.project.collision_shape_file_path = ""

        with patch.object(QMessageBox, "warning") as warning, patch.object(
                editor_files_module, "ApplyScriptDialog") as apply_dialog:
            window.overwrite_loaded_script()

        apply_dialog.assert_not_called()
        self.assertEqual(warning.call_args.args[1], "Export Collision Shape first")

    def test_140_editable_overwrite_applies_manual_code_and_preserves_other_tabs(self):
        source = (
            "new_vehicle 37\n"
            "    name = Leonid\n"
            "    mass = 999\n"
            "    radius = 20\n"
            "    fire_x = 10\n"
            "    fire_y = 20\n"
            "    fire_z = 30\n"
            "    num_weapons = 2\n"
            "    coll_num = 1\n"
            "    coll_act = 0\n"
            "    coll_xyz = 1|2|3\n"
            "    coll_radius = 4\n"
            "end\n"
        )
        patch = (
            "new_vehicle 37\n"
            "    ; [Tab: Collision]\n"
            "    radius = 31\n"
            "    coll_num = 1\n"
            "    coll_act = 0\n"
            "    coll_xyz = 11|12|13\n"
            "    coll_radius = 44\n"
            "end\n"
        )
        updated, groups = apply_editable_overwrite_preview(
            source, patch, "new_vehicle", 37)
        self.assertEqual(groups, {"collision"})
        self.assertIn("radius = 31", updated)
        self.assertIn("coll_radius = 44", updated)
        self.assertIn("fire_x = 10", updated)
        self.assertIn("num_weapons = 2", updated)
        self.assertIn("mass = 999", updated)
        self.assertNotIn("radius = 20", updated)

    def test_141_deleting_a_tab_section_skips_that_tab(self):
        source = (
            "new_vehicle 37\n"
            "    radius = 20\n"
            "    fire_x = 10\n"
            "    fire_y = 20\n"
            "    fire_z = 30\n"
            "    num_weapons = 2\n"
            "end\n"
        )
        patch = (
            "new_vehicle 37\n"
            "    ; [Tab: Collision]\n"
            "    radius = 35\n"
            "end\n"
        )
        updated, groups = apply_editable_overwrite_preview(
            source, patch, "new_vehicle", 37)
        self.assertEqual(groups, {"collision"})
        self.assertIn("radius = 35", updated)
        self.assertIn("fire_x = 10", updated)
        self.assertIn("fire_y = 20", updated)
        self.assertIn("fire_z = 30", updated)
        self.assertIn("num_weapons = 2", updated)

    def test_142_empty_editable_main_block_makes_no_changes(self):
        source = "new_vehicle 37\n    radius = 20\nend\n"
        patch = "new_vehicle 37\nend\n"
        updated, groups = apply_editable_overwrite_preview(
            source, patch, "new_vehicle", 37)
        self.assertEqual(updated, source)
        self.assertFalse(groups)

    def test_143_removing_gun_tab_also_skips_referenced_turret_blocks(self):
        source = (
            "new_vehicle 56\n"
            "    unit_num_guns = 1\n"
            "    unit_act_gun = 0\n"
            "    unit_gun_type = 90\n"
            "end\n"
            "new_vehicle 90\n"
            "    gun_side_angle = 1000\n"
            "end\n"
        )
        patch = (
            "new_vehicle 56\n"
            "end\n"
            "new_vehicle 90\n"
            "    gun_side_angle = 1300\n"
            "end\n"
        )
        updated, groups = apply_editable_overwrite_preview(
            source, patch, "new_vehicle", 56)
        self.assertEqual(updated, source)
        self.assertFalse(groups)

    _SCRIPT_UNIT_TEXT = (
        "new_vehicle 1\n name = Wasp\n vp_normal = 0\n radius = 10\nend\n"
        "new_vehicle 2\n name = Firefly\n vp_normal = 1\n radius = 20\nend\n"
        "new_weapon 7\n name = Rocket\n vp_normal = 1\n radius = 5\nend\n"
    )

    def _script_unit_window(
            self, *, object_id, object_kind, script_text=None):
        """Import one definition on a fake SET.BAS exposing two VP models."""

        from studio.assets.visproto import EmbeddedVPEntry, EmbeddedVPSet, VPEntry, VPTable

        window = self._window()
        family = _family()
        window.family = family
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        set_bas = root / "SET.BAS"
        set_bas.write_bytes(b"placeholder")
        script = root / "Vehicles.cfg"
        script.write_text(
            self._SCRIPT_UNIT_TEXT if script_text is None else script_text,
            encoding="utf-8")
        window._vp_embedded = EmbeddedVPSet(
            source_path=set_bas,
            container_source_offset=0,
            entries=(
                EmbeddedVPEntry(0, "Root.base", "models/root.sklt"),
                EmbeddedVPEntry(1, "Kid.base", "models/kid.sklt"),
            ))
        window._vp_table = VPTable((
            VPEntry(0, "Root.base"), VPEntry(1, "Kid.base")))
        window._vp_table_source = "embedded test"
        window._fill_models(family)
        self.assertTrue(window.open_vehicle_script(
            script, object_id=object_id, object_kind=object_kind))
        return window, script

    def test_model_state_menu_lists_unit_states_and_switches_the_shown_model(self):
        text = (
            "new_vehicle 1\n name = Serp\n vp_normal = 0\n vp_wait = 1\n"
            " vp_dead = 0\n radius = 10\nend\n")
        window, _script = self._script_unit_window(
            object_id=1, object_kind="new_vehicle", script_text=text)
        combo = window.toolbar_model_state_combo
        # vp_dead repeats the normal model, so only Wait is a real extra state.
        self.assertEqual(
            [combo.itemData(index) for index in range(combo.count())],
            ["normal", "wait"])
        self.assertTrue(combo.isEnabled())
        normal_owner = window._current_owner

        camera = window.viewport._camera_state()
        combo.setCurrentIndex(1)
        # Only the model changes: the camera, and so the ground, stays put.
        self.assertEqual(window.viewport._camera_state(), camera)
        self.assertEqual(window._model_state, "wait")
        self.assertEqual(window._current_owner, window._owner_for_vp(1))
        self.assertNotEqual(window._current_owner, normal_owner)
        # The collision shape is generated from the state on screen.
        self.assertEqual(
            window._collision_shape_root_owner(), window._owner_for_vp(1))
        self.assertFalse(window._modified)
        # Cockpit View and Visuals & FX show the same state.
        self.assertEqual(window._cockpit_requested_vp(), (1, "vp_wait"))
        self.assertEqual(window.fx_panel.unit.normal.vp, 1)

        combo.setCurrentIndex(0)
        self.assertEqual(window.fx_panel.unit.normal.vp, 0)
        self.assertEqual(window._current_owner, normal_owner)
        self.assertEqual(
            window._collision_shape_root_owner(), window._owner_for_vp(0))

    def test_genesis_keeps_selected_state_when_switching_vehicle(self):
        text = (
            "new_vehicle 1\n name = Falcon\n vp_normal = 0\n vp_wait = 1\n vp_fire = 0\nend\n"
            "new_vehicle 2\n name = Scout\n vp_normal = 1\n vp_wait = 0\n vp_fire = 1\nend\n")
        window, script = self._script_unit_window(
            object_id=1, object_kind="new_vehicle", script_text=text)
        panel = window.genesis_panel
        with patch.object(panel, "_show"), patch(
                "model_editor.genesis_export.prepare_genesis") as generate:
            generate.side_effect = lambda family, obj, _set: MagicMock(obj=obj)
            window.properties_tabs.setCurrentIndex(window.genesis_tab_index)
            for state, falcon_vp, scout_vp in (
                    ("normal", 0, 1), ("wait", 1, 0), ("normal", 0, 1)):
                self.assertTrue(window.open_vehicle_script(
                    script, object_id=1, object_kind="new_vehicle"))
                panel.state_combo.setCurrentIndex(panel.state_combo.findData(state))
                self.assertEqual(panel.draft.obj.owner_path, window._owner_for_vp(falcon_vp))
                self.assertTrue(window.open_vehicle_script(
                    script, object_id=2, object_kind="new_vehicle"))
                self.assertEqual(panel.source_state, state)
                self.assertEqual(panel.draft.obj.owner_path, window._owner_for_vp(scout_vp))

    def test_genesis_camera_presets_and_state_switch_use_visible_viewport(self):
        from copy import copy
        text = ("new_vehicle 1\n name = Falcon\n vp_normal = 0\n"
                " vp_wait = 1\n vp_fire = 0\nend\n")
        window, _script = self._script_unit_window(
            object_id=1, object_kind="new_vehicle", script_text=text)
        panel = window.genesis_panel
        window.toolbar_view_preset_combo.setCurrentText("Front")
        main_camera = window.viewport._camera_state()
        with patch("model_editor.genesis_export.prepare_genesis") as generate:
            generate.side_effect = lambda family, obj, _set: MagicMock(
                obj=obj, family=copy(family))
            window.properties_tabs.setCurrentIndex(window.genesis_tab_index)
            self.assertEqual(window.toolbar_view_preset_combo.currentText(), "Current View")
            self.assertFalse(window.toolbar_model_state_combo.isEnabled())
            self.assertTrue(panel.state_combo.isEnabled())
            panel.state_combo.setCurrentIndex(panel.state_combo.findData("normal"))
            for preset, expected_yaw in (("Front", 0), ("Left", 90), ("Right", -90)):
                window.toolbar_view_preset_combo.setCurrentText(preset)
                self.assertEqual(panel.preview._yaw, expected_yaw)
            self.assertEqual(window.viewport._camera_state(), main_camera)
            panel.preview._pan = QPointF(37, -19)
            panel.preview._zoom = 1.7
            selected_camera = panel.preview._camera_state()
            for state in ("wait", "normal"):
                panel.state_combo.setCurrentIndex(panel.state_combo.findData(state))
                self.assertEqual(panel.preview._camera_state(), selected_camera)
            window.properties_tabs.setCurrentIndex(window.fire_points_tab_index)
            self.assertTrue(window.toolbar_model_state_combo.isEnabled())

    def test_ground_alignment_uses_wait_after_unit_reload(self):
        text = (
            "new_vehicle 1\n name = Serp\n vp_normal = 0\n vp_wait = 1\nend\n")
        window, script = self._script_unit_window(
            object_id=1, object_kind="new_vehicle", script_text=text)
        normal_owner = window._current_owner
        wait_owner = window._owner_for_vp(1)
        window.properties_tabs.setCurrentIndex(window.ground_tab_index)
        self.assertTrue(window.open_vehicle_script(
            script, object_id=1, object_kind="new_vehicle"))
        self.assertEqual(window.viewport.visible_owners(), {wait_owner})
        self.assertEqual(window._current_owner, normal_owner)
        self.assertFalse(window.toolbar_model_state_combo.isEnabled())
        self.assertEqual(window.ground_profile.bounds,
                         window.viewport.ground_contact_bounds(wait_owner)[0])
        window.properties_tabs.setCurrentIndex(window.fire_points_tab_index)
        self.assertEqual(window.viewport.visible_owners(), {normal_owner})
        self.assertTrue(window.toolbar_model_state_combo.isEnabled())
        self.assertFalse(window._modified)

    def test_ground_alignment_prefers_external_wait_model(self):
        text = (
            "new_vehicle 1\n name = Serp\n vp_normal = 0\n vp_wait = 1\n"
            " base_wait = Wait.BASE\nend\n")
        window, _script = self._script_unit_window(
            object_id=1, object_kind="new_vehicle", script_text=text)
        normal_family = window.family
        wait_family = _family()
        with patch.object(window, "_load_fx_external_model",
                          return_value=wait_family) as load:
            window.properties_tabs.setCurrentIndex(window.ground_tab_index)
        load.assert_called_once_with("Wait.BASE")
        self.assertIs(window.viewport._family_ref, wait_family)
        self.assertIs(window.family, normal_family)
        self.assertIsNotNone(window.ground_profile.bounds)
        window.properties_tabs.setCurrentIndex(window.fire_points_tab_index)
        self.assertIs(window.viewport._family_ref, normal_family)

    def test_ground_alignment_hides_model_when_wait_is_unavailable(self):
        window, _script = self._script_unit_window(
            object_id=1, object_kind="new_vehicle",
            script_text="new_vehicle 1\n name = Serp\n vp_normal = 0\nend\n")
        window.properties_tabs.setCurrentIndex(window.ground_tab_index)
        self.assertFalse(window.viewport._faces)
        self.assertIsNone(window.ground_profile.bounds)
        self.assertFalse(window.suggest_overeof_button.isEnabled())
        self.assertFalse(window.ground_alignment_notice.isHidden())

    def test_model_state_menu_is_disabled_without_extra_states(self):
        window, _script = self._script_unit_window(
            object_id=2, object_kind="new_vehicle")
        combo = window.toolbar_model_state_combo
        self.assertEqual(combo.count(), 1)
        self.assertFalse(combo.isEnabled())

    def test_144_script_import_lists_source_units_and_filters_by_name(self):
        window, _script = self._script_unit_window(
            object_id=2, object_kind="new_vehicle")

        self.assertEqual(window.model_tree.topLevelItemCount(), 3)
        self.assertEqual(
            [window.model_tree.topLevelItem(index).text(0)
             for index in range(3)],
            ["Wasp", "Firefly", "Rocket"])
        self.assertEqual(
            [window.model_tree.topLevelItem(index).text(1)
             for index in range(3)],
            ["0", "1", "1"])
        self.assertEqual(
            [window.model_tree.headerItem().text(index) for index in range(2)],
            ["Unit", "VP"])
        self.assertTrue(window.model_tree.isEnabled())
        self.assertTrue(window.model_search.isEnabled())
        self.assertEqual(
            window.model_search.placeholderText(),
            "Search vehicle / weapon names")
        self.assertEqual(window.project.name, "Firefly")
        self.assertEqual(window._active_script_kind, "new_vehicle")
        self.assertEqual(window._active_script_id, 2)
        self.assertEqual(window._active_model_reference.vp_normal, 1)
        self.assertFalse(window._modified)

        window.model_search.setText("wasp")
        self.assertFalse(window.model_tree.topLevelItem(0).isHidden())
        self.assertTrue(window.model_tree.topLevelItem(1).isHidden())
        self.assertTrue(window.model_tree.topLevelItem(2).isHidden())
        window.model_search.setText("rocket")
        self.assertTrue(window.model_tree.topLevelItem(0).isHidden())
        self.assertFalse(window.model_tree.topLevelItem(2).isHidden())
        window.model_search.setText("new_weapon")
        self.assertTrue(window.model_tree.topLevelItem(0).isHidden())
        self.assertTrue(window.model_tree.topLevelItem(1).isHidden())
        self.assertFalse(window.model_tree.topLevelItem(2).isHidden())
        window.model_search.clear()
        self.assertEqual(
            [window.model_tree.topLevelItem(index).isHidden()
             for index in range(3)],
            [False, False, False])

    def test_invalid_3ds_fallback_binds_active_unit_and_bake_to_vp_subtree(self):
        from studio.assets.visproto import EmbeddedVPEntry, EmbeddedVPSet, VPEntry, VPTable

        window = self._window()
        window.family = _family()
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        data = Path(temp.name) / "Data"
        script_path = data / "Scripts" / "Vehicles.cfg"
        set_bas = data / "Sets" / "Set1" / "Objects" / "SET.BAS"
        broken_3ds = data / "Models" / "Broken.3ds"
        for path in (script_path.parent, set_bas.parent, broken_3ds.parent):
            path.mkdir(parents=True, exist_ok=True)
        set_bas.write_bytes(b"placeholder")
        broken_3ds.write_bytes(b"not a 3DS file")
        script_path.write_text(
            "new_vehicle 77\n"
            "    name = Fallback Test\n"
            "    3ds_normal = Data/Models/Broken.3ds\n"
            "    vp_normal = 1\n"
            "end\n",
            encoding="utf-8")
        window._vp_embedded = EmbeddedVPSet(
            source_path=set_bas,
            container_source_offset=0,
            entries=(
                EmbeddedVPEntry(0, "Root.base", "models/root.sklt"),
                EmbeddedVPEntry(1, "Kid.base", "models/kid.sklt"),
            ))
        window._vp_table = VPTable((
            VPEntry(0, "Root.base"), VPEntry(1, "Kid.base")))
        window._vp_table_source = "embedded test"
        window._fill_models(window.family)

        with patch.object(
                script_module, "read_3ds",
                side_effect=ValueError("invalid 3DS mesh")):
            self.assertTrue(window.open_vehicle_script(
                script_path, object_id=77, object_kind="new_vehicle"))

        self.assertEqual(
            window._active_model_reference.three_ds_normal,
            "Data/Models/Broken.3ds")
        self.assertEqual(
            window._active_visual_reference.three_ds_normal, "")
        self.assertEqual(window._active_visual_reference.vp_normal, 1)
        active_row = window.model_tree.currentItem()
        self.assertIsNotNone(active_row)
        self.assertEqual(
            active_row.data(0, Qt.ItemDataRole.UserRole), "root/kid[0]")
        self.assertEqual(window._current_owner, "root/kid[0]")
        self.assertEqual(
            window._collision_shape_root_owner(), "root/kid[0]")

    def test_145_script_unit_list_scrolls_with_the_mouse_wheel(self):
        from PySide6.QtGui import QWheelEvent

        window = self._window()
        text = "".join(
            f"new_vehicle {index}\n name = Unit {index}\n vp_normal = 0\nend\n"
            for index in range(1, 41))
        window._fill_script_units(script_model_references(text))
        window._set_script_unit_mode(True)
        window.model_tree.resize(220, 120)
        bar = window.model_tree.verticalScrollBar()
        self.assertGreater(bar.maximum(), 0)
        start = bar.value()
        wheel = QWheelEvent(
            QPointF(40, 40), QPointF(40, 40),
            QPoint(0, 0), QPoint(0, -120),
            Qt.MouseButton.NoButton, Qt.KeyboardModifier.NoModifier,
            Qt.ScrollPhase.NoScrollPhase, False)
        QApplication.sendEvent(window.model_tree.viewport(), wheel)
        self.assertGreater(bar.value(), start)

    def test_effect_catalog_with_rising_particles_keeps_unit_switch_clean(self):
        from studio.assets.catalog import GameObject

        text = (
            "new_vehicle 1\n name = Wasp\n vp_normal = 0\n radius = 10\nend\n"
            "new_weapon 2\n name = Rocket\n vp_normal = 1\n"
            " begin_fx\n trigger = launch\n mode = visual\n vp_model = 1\n"
            " duration = 1000\n end\nend\n")
        window, script = self._script_unit_window(
            object_id=1, object_kind="new_vehicle", script_text=text)
        window.game_object_browser.objects = [
            GameObject("weapon", 3, script, bodies=[
                " particle_fx_mode = rise\n particle_fx_vp = 1\n"
                " particle_fx_random_max_offset = 80%\n"
                " particle_fx_rise_speed = 35\n"]),
        ]
        window.properties_tabs.setCurrentIndex(window.fx_tab_index)
        vehicle = window.model_tree.topLevelItem(0)
        weapon = window.model_tree.topLevelItem(1)
        with patch.object(QMessageBox, "question",
                          return_value=QMessageBox.StandardButton.No) as prompt:
            window.model_tree.setCurrentItem(weapon)
            QApplication.processEvents()
            self.assertEqual(window.project.name, "Rocket")
            self.assertEqual(len(window.fx_panel.document.items), 1)
            self.assertGreater(window.fx_panel.effects_list.count(), 0)
            smoke, _offset = window.fx_panel.weapons[3].unit.particle_rise
            self.assertEqual((smoke.spread, smoke.rise_speed), (80.0, 35.0))
            self.assertFalse(window._modified)
            window.model_tree.setCurrentItem(vehicle)
            QApplication.processEvents()
            self.assertEqual(window.project.name, "Wasp")
            prompt.assert_not_called()

    def test_146_script_unit_click_loads_another_unit_after_unsaved_guard(self):
        window, _script = self._script_unit_window(
            object_id=2, object_kind="new_vehicle")
        self.assertEqual(window.project.legacy.radius, 20)

        # Unexported work: the guard refuses and keeps the loaded unit.
        window.project.legacy.radius = 25
        window._set_modified(True)
        with patch("entity_designer.editor.QMessageBox.question",
                   return_value=QMessageBox.StandardButton.No):
            window.model_tree.setCurrentItem(window.model_tree.topLevelItem(0))
            QApplication.processEvents()
        self.assertEqual(window.project.name, "Firefly")
        self.assertEqual(window.model_tree.currentItem().text(0), "Firefly")

        # Accepted: the clicked unit loads with its own collision data.
        with patch("entity_designer.editor.QMessageBox.question",
                   return_value=QMessageBox.StandardButton.Yes):
            window.model_tree.setCurrentItem(window.model_tree.topLevelItem(0))
            QApplication.processEvents()
        self.assertEqual(window.project.name, "Wasp")
        self.assertEqual(window.project.legacy.radius, 10)
        self.assertEqual(window._active_script_id, 1)
        self.assertEqual(window._active_model_reference.vp_normal, 0)
        self.assertEqual(window.model_tree.currentItem().text(0), "Wasp")
        self.assertFalse(window._modified)

        # Weapons are listed too and switch the target category.
        window.model_tree.setCurrentItem(window.model_tree.topLevelItem(2))
        QApplication.processEvents()
        self.assertEqual(window.project.name, "Rocket")
        self.assertEqual(window.project.target_category, WEAPON)
        self.assertEqual(window._active_script_kind, "new_weapon")

    def test_146a_switch_after_restoring_shape_checks_does_not_prompt(self):
        window, _script = self._script_unit_window(object_id=2, object_kind="new_vehicle")
        hull = _sample_shape().hulls[0]
        window.project.collision_shape = replace(_sample_shape(), hulls=(
            replace(hull, source_component="part:1", enabled=False),
            *(replace(hull, source_component="part:2") for _ in range(13)),
            replace(hull, source_component="part:3", enabled=False)))
        window.project.collision_shape_path = "Data/Collisions/Loaded.collision"
        window.project.collision_shape_file_path = "C:/Game/Data/Collisions/Loaded.collision"
        window._sync_all()
        window._set_modified(False)
        root = window.collision_geometry_widget._shape_root
        for index, checked in ((2, True), (0, True), (2, False), (0, False)):
            root.child(index).setCheckState(
                0, Qt.CheckState.Checked if checked else Qt.CheckState.Unchecked)
            QApplication.processEvents()
        self.assertFalse(window._modified)
        with patch("entity_designer.editor.QMessageBox.question") as question:
            window.model_tree.setCurrentItem(window.model_tree.topLevelItem(0))
            QApplication.processEvents()
        question.assert_not_called()
        self.assertEqual(window.project.name, "Wasp")
        self.assertEqual(window.project.legacy.radius, 10)

    def test_147_mouse_click_keeps_list_scroll_position_and_selection(self):
        text = "".join(
            f"new_vehicle {index}\n name = Unit {index:02d}\n"
            f" vp_normal = {index % 2}\nend\n"
            for index in range(1, 41))
        window, _script = self._script_unit_window(
            object_id=10, object_kind="new_vehicle", script_text=text)
        tree = window.model_tree
        tree.resize(220, 300)
        tree.show()
        QApplication.processEvents()

        # Scroll deep into the list, then click a row near the top of the
        # viewport: the real click on a lower unit of a long list.
        tree.scrollTo(tree.indexFromItem(tree.topLevelItem(35)))
        QApplication.processEvents()
        bar = tree.verticalScrollBar()
        bar.setValue(bar.maximum())
        QApplication.processEvents()
        scrolled = bar.value()
        self.assertGreater(scrolled, 0)
        clicked_item = tree.topLevelItem(20)
        rect = tree.visualItemRect(clicked_item)
        pos = rect.center()
        press = QMouseEvent(
            QEvent.Type.MouseButtonPress, QPointF(pos),
            QPointF(tree.mapToGlobal(pos)),
            Qt.MouseButton.LeftButton, Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.NoModifier)
        QApplication.sendEvent(tree.viewport(), press)
        QApplication.processEvents()

        # The list must not jump and the clicked unit must stay selected,
        # exactly like a real click on a lower row of a long list. The
        # clicked row object must also survive: rebuilding the rows under
        # the running click is what scrambles scroll and selection.
        self.assertEqual(window.project.name, "Unit 21")
        self.assertEqual(bar.value(), scrolled)
        self.assertEqual(tree.currentItem().text(0), "Unit 21")
        self.assertEqual(
            [tree.indexOfTopLevelItem(item) for item in tree.selectedItems()],
            [20])
        self.assertIs(tree.topLevelItem(20), clicked_item)


    def test_148_unit_switch_frames_current_scale_and_ground_offset(self):
        cases = [(vp, kind, cockpit)
                 for vp, kind in ((1, "new_vehicle"), (0, "new_vehicle"),
                                  (1, "new_weapon"))
                 for cockpit in (False, True)]
        for next_vp, next_kind, cockpit in cases:
            with self.subTest(vp=next_vp, kind=next_kind, cockpit=cockpit):
                text = (
                    "new_vehicle 1\n name = First\n vp_normal = 0\n"
                    " scale_xyz = 4|2|3\n overeof = 100\nend\n"
                    f"{next_kind} 2\n name = Next\n vp_normal = {next_vp}\n"
                    " scale_xyz = 0.5|1.5|2\n overeof = 7\nend\n")
                window, _script = self._script_unit_window(
                    object_id=1, object_kind="new_vehicle", script_text=text)
                viewport = window.viewport
                viewport._yaw = 120.0
                viewport._pitch = -40.0
                viewport._zoom = 3.0
                viewport._pan = QPointF(80.0, -30.0)
                if cockpit:
                    window.properties_tabs.setCurrentIndex(
                        window.cockpit_tab_index)
                window.model_tree.setCurrentItem(
                    window.model_tree.topLevelItem(1))
                QApplication.processEvents()

                self.assertEqual(window.project.name, "Next")
                self.assertEqual(viewport.cockpit_preview_active,
                                 cockpit and next_kind == "new_vehicle")
                window.properties_tabs.setCurrentIndex(
                    window.collision_tab_index)
                x0, y0, z0, x1, y1, z1 = viewport._owner_bounds[
                    window._current_owner]
                expected_center = ((x0 + x1) / 2, (y0 + y1) / 2,
                                   (z0 + z1) / 2)
                self.assertEqual(viewport._center, expected_center)
                # Every unit is framed with the shared preview scale.
                self.assertAlmostEqual(viewport._scale, PREVIEW_SCALE)
                self.assertEqual(viewport._yaw, viewport.RESET_YAW)
                self.assertEqual(viewport._pitch, viewport.RESET_PITCH)
                self.assertEqual(viewport._pan, QPointF())
                self.assertEqual(viewport._zoom, 1.0)
                self.assertTrue(viewport.camera_is_reset)
                self.assertFalse(window.toolbar_reset_view_button.isEnabled())
                home = viewport._camera_state()

                # Ordinary property refreshes preserve the user's camera;
                # Reset View must still restore this unit's initial framing.
                viewport._yaw = 65.0
                viewport._zoom = 2.0
                viewport._pan = QPointF(20.0, 10.0)
                moved = viewport._camera_state()
                window._sync_all()
                self.assertEqual(viewport._camera_state(), moved)
                self.assertTrue(window.toolbar_reset_view_button.isEnabled())
                window._reset_view()
                self.assertEqual(viewport._camera_state(), home)

    def test_150_undo_redo_cover_generated_collision_shape(self):
        window = self._window()
        window.add_legacy()
        shape = _sample_shape()
        window._push_undo()
        window.project.collision_shape = shape
        window.project.legacy = None
        window._shape_preview_settings()
        window._sync_all()
        self.assertIs(window.viewport._collision_shape, shape)
        self.assertTrue(window.viewport._empty_hint_suppressed)
        self.assertTrue(window.undo_action.isEnabled())

        window.undo()
        self.assertIsNone(window.project.collision_shape)
        self.assertIsNone(window.viewport._collision_shape)
        self.assertFalse(window.viewport._empty_hint_suppressed)
        self.assertEqual(len(window.project.spheres()), 1)
        self.assertTrue(window.redo_action.isEnabled())

        window.redo()
        self.assertIs(window.project.collision_shape, shape)
        self.assertIs(window.viewport._collision_shape, shape)
        self.assertTrue(window.viewport._empty_hint_suppressed)
        self.assertFalse(window.project.spheres())

    def test_151_collision_shape_hides_empty_view_hint(self):
        viewport = CollisionViewport()
        self.addCleanup(viewport.close)
        reference = QImage(240, 180, QImage.Format.Format_ARGB32)
        reference.fill(QColor(24, 26, 32))

        def rendered():
            image = QImage(240, 180, QImage.Format.Format_ARGB32)
            painter = QPainter(image)
            viewport._render_scene(
                painter, QRectF(0, 0, 240, 180), QColor(24, 26, 32), False,
                viewport._camera_state())
            painter.end()
            return image

        self.assertNotEqual(rendered(), reference)
        viewport.set_collision_shape(_sample_shape())
        self.assertEqual(rendered(), reference)
        viewport.set_collision_shape(None)
        self.assertNotEqual(rendered(), reference)


if __name__ == "__main__":
    unittest.main()
