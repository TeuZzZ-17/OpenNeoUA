import os
from pathlib import Path
import tempfile
import unittest
import unittest.mock
from unittest.mock import patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtCore import QEvent, QPoint, QPointF, QSignalBlocker, Qt
from PySide6.QtGui import QColor, QImage, QMouseEvent, QPainter, QWheelEvent
from PySide6.QtTest import QTest
from PySide6.QtWidgets import QApplication, QMenu, QMessageBox, QTreeWidgetItem

from studio.rendering.asset_viewport import MODEL_EDIT_SELECTION_RED
from studio.workbench.outline import OutlineCanvas, OutlineEditor
from tests.split_source import module_source
from studio.formats.sklt import create_minimal_sklt_model
from wireframe_editor.window import WireframeEditorWindow


class WireframeEditorUiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])

    def _window(self):
        window = WireframeEditorWindow()
        self.addCleanup(window.close)
        self.addCleanup(window.outline_editor.mark_clean)
        return window

    def test_copy_path_context_menu_uses_clicked_row_without_opening_it(self):
        window = self._window()
        tree = window.game_file_browser.tree
        with QSignalBlocker(tree):
            tree.clear()
            current = QTreeWidgetItem([r"Wireless\FIRST.SKL"])
            clicked = QTreeWidgetItem([r"HUD  ·  Wireless\New\SECOND.SKL"])
            clicked.setData(0, Qt.ItemDataRole.UserRole + 1, r"Wireless\New\SECOND.SKL")
            tree.addTopLevelItems([current, clicked])
            tree.setCurrentItem(current)
        window.show()
        self.app.processEvents()
        clipboard = self.app.clipboard()
        old_clipboard = clipboard.text()
        self.addCleanup(clipboard.setText, old_clipboard)
        # Patching QMenu.exec on the class does not reach the real call here (it then waits
        # for a click forever): replace the menu class the window uses instead.
        shown = []

        class CapturingMenu(QMenu):
            def exec(self, *_args):
                shown.append(self)
                return self.actions()[0]

        with patch("wireframe_editor.window.QMenu", CapturingMenu):
            QTest.mouseClick(tree.viewport(), Qt.MouseButton.RightButton,
                             pos=tree.visualItemRect(clicked).center())
        self.assertEqual(len(shown), 1)
        self.assertEqual(shown[0].actions()[0].text(), "Copy Path")
        self.assertEqual(clipboard.text(), r"Wireless\New\SECOND.SKL")
        self.assertEqual(window.statusBar().currentMessage(),
                         r"Path copied: Wireless\New\SECOND.SKL")
        self.assertIs(tree.currentItem(), current)
        self.assertIsNone(window._current_file_path)

    def test_copy_path_context_menu_ignores_empty_space(self):
        window = self._window()
        with QSignalBlocker(window.game_file_browser.tree):
            window.game_file_browser.tree.clear()
        with patch.object(QMenu, "exec", autospec=True) as execute:
            window._show_game_file_context_menu(QPoint(5, 5))
        execute.assert_not_called()

    def test_add_component_menu_keeps_all_types_available(self):
        from studio.assets.catalog import GameObject
        window = self._window()
        window._open_game_object(GameObject("vehicle", 123, Path("Vehicles.cfg")))
        self.addCleanup(window._leave_game_object)
        self.assertEqual(set(window.component_add_actions), {
            "hud_wireframe", "mg_wireframe", "wpn_wireframe_1",
            "wpn_wireframe_2", "wireframe"})
        self.assertTrue(all(action.isEnabled() for action in window.component_add_actions.values()))

    def test_add_menu_marks_present_and_unsupported_components_disabled(self):
        from studio.assets.catalog import GameObject
        window = self._window()
        self.assertTrue(all(not action.isEnabled() for action in window.component_add_actions.values()))
        self.addCleanup(window._leave_game_object)
        window._open_game_object(GameObject("vehicle", 123, Path("Vehicles.cfg")))
        window._add_component_model("mg_wireframe", create_minimal_sklt_model(), Path("example.SKL"))
        self.assertFalse(window.component_add_actions["mg_wireframe"].isEnabled())
        self.assertTrue(window.component_add_actions["hud_wireframe"].isEnabled())
        menu = QMenu()
        window.outline_editor._add_add_actions_to_menu(menu)
        submenu = menu.actions()[0].menu()
        items = {a.text(): a for a in submenu.actions()}
        self.assertFalse(items["Add MG wireframe…"].isEnabled())
        self.assertTrue(items["Add HUD wireframe…"].isEnabled())
        self.assertNotIn("Add MGUN wireframe…", items)

    def test_weapon_allows_only_its_wireframe(self):
        from studio.assets.catalog import GameObject
        window = self._window()
        self.addCleanup(window._leave_game_object)
        window._open_game_object(GameObject("weapon", 7, Path("Weapons.cfg")))
        self.assertTrue(window.component_add_actions["wireframe"].isEnabled())
        for key in ("hud_wireframe", "mg_wireframe", "wpn_wireframe_1", "wpn_wireframe_2"):
            self.assertFalse(window.component_add_actions[key].isEnabled())

    def test_missing_component_is_added_as_separate_unsaved_part(self):
        from studio.assets.catalog import GameObject
        window = self._window()
        obj = GameObject("vehicle", 123, Path("Vehicles.cfg"), {"name": "Example"})
        window._open_game_object(obj)
        self.addCleanup(window._leave_game_object)
        model = create_minimal_sklt_model()
        window._add_component_model("mg_wireframe", model, Path("example.SKL"))
        self.assertEqual(window._game_object, obj)
        self.assertEqual(window._components[-1].key, "mg_wireframe")
        self.assertTrue(window._dirty_names())

    def test_new_component_save_writes_file_and_association(self):
        from studio.assets.catalog import GameObject
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            script = root / "Vehicles.cfg"
            script.write_text("new_vehicle 123\n name = Example\nend\n", encoding="utf-8")
            obj = GameObject("vehicle", 123, script, {"name": "Example"}, body_sources=[(script, 0, 2)])
            window = self._window()
            self.addCleanup(window._leave_game_object)
            window._open_game_object(obj)
            output = root / "mg.SKL"
            window._pending_component_values["mg_wireframe"] = "wireless/mg.SKL"
            window._script_snapshots[script] = script.read_bytes()
            window._add_component_model("mg_wireframe", create_minimal_sklt_model(), output)
            with patch("wireframe_editor.window.QMessageBox"):
                window.save_current_file()
            self.assertTrue(output.exists())
            self.assertIn("mg_wireframe = wireless/mg.SKL", script.read_text())
            self.assertFalse(window._dirty_names())
            self.assertEqual(window.game_file_browser.tree.currentItem().data(0, Qt.ItemDataRole.UserRole), output.resolve())
            self.assertIn("MG", window.game_file_browser.tree.currentItem().text(0))

    def test_export_in_entity_mode_switches_part_and_queues_script_link(self):
        from types import SimpleNamespace
        from studio.assets.catalog import GameObject
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            script = root / "Vehicles.cfg"
            script.write_text("new_vehicle 123\n name = Example\nend\n", encoding="utf-8")
            obj = GameObject("vehicle", 123, script, {"name": "Example"}, body_sources=[(script, 0, 2)])
            window = self._window()
            self.addCleanup(window._leave_game_object)
            window._open_game_object(obj)
            window._add_component_model("mg_wireframe", create_minimal_sklt_model(), root / "old.SKL")
            window._pending_component_values.clear()
            exported = root / "Wireless" / "New" / "mg2.SKL"
            exported.parent.mkdir(parents=True)
            with patch("map_editor.bootstrap.installation", return_value=SimpleNamespace(data=root, folders={})), \
                    patch("wireframe_editor.window.QFileDialog") as dialog, \
                    patch("wireframe_editor.window.QMessageBox"):
                dialog.getSaveFileName.return_value = (str(exported), "")
                window.save_outline_as()
                # The part now points at the exported file, and Overwrite is available.
                self.assertEqual(window._components[window._active_component].path, exported)
                self.assertEqual(window._pending_component_values["mg_wireframe"], "Wireless/New/mg2.SKL")
                self.assertTrue(window._dirty_names())
                window.save_current_file()
            self.assertIn("mg_wireframe = Wireless/New/mg2.SKL", script.read_text())
            self.assertFalse(window._dirty_names())

    def test_new_component_does_not_save_over_externally_changed_script(self):
        from studio.assets.catalog import GameObject
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            script = root / "Vehicles.cfg"
            script.write_text("new_vehicle 123\n name = Example\nend\n", encoding="utf-8")
            obj = GameObject("vehicle", 123, script, {"name": "Example"}, body_sources=[(script, 0, 2)])
            window = self._window()
            self.addCleanup(window._leave_game_object)
            window._open_game_object(obj)
            output = root / "mg.SKL"
            window._pending_component_values["mg_wireframe"] = "wireless/mg.SKL"
            window._script_snapshots[script] = script.read_bytes()
            window._add_component_model("mg_wireframe", create_minimal_sklt_model(), output)
            script.write_text("changed outside editor", encoding="utf-8")
            with patch("wireframe_editor.window.QMessageBox"):
                window.save_current_file()
            self.assertFalse(output.exists())
            self.assertEqual(script.read_text(), "changed outside editor")
            self.assertTrue(window._dirty_names())

    def test_component_picker_previews_game_entity_wireframe(self):
        from studio.assets.catalog import GameObject
        from wireframe_editor.window import ComponentPicker, _write_wireframe
        from studio.workbench.outline import EditorState
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "mg.SKL"
            state = EditorState("poo2", (), ((0., 0., 0.), (20., 0., 20.)), ((0, 1),), -1, (), ())
            _write_wireframe(create_minimal_sklt_model(), state, path)
            obj = GameObject("vehicle", 123, root / "Vehicles.cfg", {"name": "Example", "mg_wireframe": str(path)})
            picker = ComponentPicker([obj], "mg_wireframe")
            picker.items.setCurrentRow(0)
            self.assertEqual(picker.source_path, path)
            self.assertIsNotNone(picker.preview.pixmap())
            self.assertTrue(picker.buttons.button(picker.buttons.StandardButton.Ok).isEnabled())

    def test_file_menu_uses_import_and_export_labels(self):
        window = self._window()
        file_menu = window.file_menu
        labels = [
            action.text().replace("&", "")
            for action in file_menu.actions()
            if not action.isSeparator()
        ]
        self.assertEqual(
            labels, ["New", "Import", "Overwrite", "Export", "Exit"])
        self.assertIs(window.overwrite_action, window.save_action)
        self.assertIs(window.export_action, window.save_as_action)
        self.assertFalse(hasattr(window, "export_as_action"))


    def test_export_as_stays_available_without_pending_edits(self):
        window = self._window()
        self.assertFalse(window.outline_editor.is_dirty)
        self.assertFalse(window.save_action.isEnabled())
        self.assertTrue(window.save_as_action.isEnabled())

    def test_dirty_prompt_offers_overwrite(self):
        window = self._window()
        window.outline_editor.mark_dirty()
        box = unittest.mock.MagicMock()
        box.exec.return_value = QMessageBox.StandardButton.Cancel
        with patch("wireframe_editor.window.QMessageBox") as message_class:
            message_class.return_value = box
            message_class.StandardButton = QMessageBox.StandardButton
            self.assertFalse(window._maybe_save_dirty())
        box.setText.assert_called_once()
        self.assertTrue(box.setText.call_args.args[0].startswith("Overwrite changes to"))
        box.button.return_value.setText.assert_called_with("Overwrite")

    def test_dirty_entity_prompt_refers_to_layout(self):
        from studio.assets.catalog import GameObject
        window = self._window()
        self.addCleanup(window._leave_game_object)
        window._open_game_object(GameObject("vehicle", 123, Path("Vehicles.cfg"), {"name": "Tiger"}))
        window._add_component_model("mg_wireframe", create_minimal_sklt_model(), Path("example.SKL"))
        box = unittest.mock.MagicMock()
        box.exec.return_value = QMessageBox.StandardButton.Cancel
        with patch("wireframe_editor.window.QMessageBox") as message_class:
            message_class.return_value = box
            message_class.StandardButton = QMessageBox.StandardButton
            self.assertFalse(window._maybe_save_dirty())
        self.assertIn("Tiger", box.setText.call_args.args[0])
        self.assertIn("layout", box.setText.call_args.args[0].lower())
        self.assertNotIn("example.SKL", box.setText.call_args.args[0])
        box.button.return_value.setText.assert_called_with("Update Layout")

    def test_pending_pinned_file_displays_path_relative_to_data(self):
        from types import SimpleNamespace
        from studio.ui.browsers import GameFileBrowser
        with tempfile.TemporaryDirectory() as directory:
            data = Path(directory).resolve()
            target = data / "Wireless" / "New" / "example.SKL"
            with patch("studio.ui.browsers.bootstrap.installation", return_value=SimpleNamespace(data=data, folders={})):
                browser = GameFileBrowser({".skl"})
                browser.set_pinned([(target, "MG")])
                item = browser.tree.topLevelItem(0)
                self.assertEqual(item.text(0), f"MG  ·  {target.relative_to(data)}")
                self.assertEqual(item.toolTip(0), str(target.relative_to(data)))
                target.parent.mkdir(parents=True)
                target.write_bytes(b"")
                browser.reload()
                item = browser.tree.topLevelItem(0)
                self.assertEqual(item.text(0), f"MG  ·  {target.relative_to(data)}")
                self.assertEqual(item.toolTip(0), str(target.relative_to(data)))

    def test_export_saves_a_copy_and_switches_to_it(self):
        window = self._window()
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "source.SKL"
            copy = Path(directory) / "copy.SKL"
            model = create_minimal_sklt_model()
            window.outline_editor.set_model(model)
            window._current_model = model
            window._write_edited_file(source)
            window.open_file(source)
            window.outline_editor.mark_dirty()
            with patch("wireframe_editor.window.QFileDialog") as dialog, \
                    patch("wireframe_editor.window.QMessageBox"):
                dialog.getSaveFileName.return_value = (str(copy), "")
                window.save_outline_as()
            self.assertTrue(copy.exists())
            # The editor continues on the exported file, freshly loaded and clean.
            self.assertEqual(window._current_file_path, copy)
            self.assertFalse(window.outline_editor.is_dirty)
            self.assertEqual(window.file_value.text(), "copy.SKL")

    def test_wireframe_editor_has_no_mode_menu(self):
        window = self._window()
        labels = [
            action.text().replace("&", "")
            for action in window.menuBar().actions()
        ]
        self.assertNotIn("Mode", labels)
        self.assertFalse(hasattr(window, "rotate_mode_action"))
        self.assertFalse(hasattr(window, "resize_mode_action"))

    def test_no_warnings_occupies_no_status_space(self):
        window = self._window()
        self.assertFalse(hasattr(window, "warning_box"))
        self.assertTrue(window.warning_status_label.isHidden())
        self.assertEqual(window.warning_status_label.text(), "")

    def test_toolbar_ends_before_vertex_details(self):
        window = self._window()
        widgets = [
            window.edit_toolbar.widgetForAction(action)
            for action in window.edit_toolbar.actions()
            if not action.isSeparator()
            and window.edit_toolbar.widgetForAction(action) is not None
        ]
        self.assertEqual(
            widgets,
            [
                window.outline_editor.undo_button,
                window.outline_editor.redo_button,
                window.outline_editor.reset_button,
                window.outline_editor.show_indices_check,
                window.outline_editor.auto_align_check,
                window.mirror_symmetry_check,
            ],
        )
        self.assertFalse(window.outline_editor.show_indices_check.isChecked())
        self.assertFalse(window.outline_editor.canvas._show_vertex_indices)
        self.assertFalse(hasattr(window, "mode_3d_check"))
        self.assertFalse(hasattr(window, "viewer"))
        self.assertNotIn(window.outline_editor.selected_label, widgets)
        self.assertNotIn(window.outline_editor.x_spin, widgets)
        self.assertNotIn(window.outline_editor.y_spin, widgets)
        self.assertNotIn(window.outline_editor.z_spin, widgets)
        self.assertNotIn(window.outline_editor.status_label, widgets)

    def test_summary_panel_hides_parser_details(self):
        window = self._window()
        self.assertEqual(window.edit_mode_value.text(), "HUD Wireframe")
        self.assertEqual(window.status_value.text(), "Ready")
        self.assertEqual(window.selection_value.text(), "No selection")
        self.assertEqual(window.file_value.text(), "Untitled.SKL")
        self.assertFalse(hasattr(window, "chunk_tree"))
        self.assertFalse(hasattr(window, "rendered_polygons_value"))

    def test_startup_is_immediately_an_editable_empty_new_session(self):
        window = self._window()
        self.assertIsNotNone(window._current_model)
        self.assertIsNone(window._current_file_path)
        self.assertEqual(window.outline_editor.save_mode, "poo2")
        self.assertEqual(window.outline_editor.projected_points, [])
        self.assertEqual(window.outline_editor.polygons, [])
        self.assertFalse(window.outline_editor.is_dirty)
        self.assertTrue(window.add_vertex_action.isEnabled())


    def test_empty_startup_workspace_accepts_wheel_zoom(self):
        window = self._window()
        canvas = window.outline_editor.canvas
        canvas.resize(640, 480)
        self.assertEqual(canvas._points, [])
        zoom_before = canvas._zoom
        position = QPointF(320.0, 240.0)
        event = QWheelEvent(
            position, position, QPointF(0.0, 0.0).toPoint(), QPointF(0.0, 120.0).toPoint(),
            Qt.MouseButton.NoButton, Qt.KeyboardModifier.NoModifier,
            Qt.ScrollPhase.NoScrollPhase, False,
        )
        canvas.wheelEvent(event)
        self.assertGreater(canvas._zoom, zoom_before)

    def test_auto_align_magnet_snaps_both_axes_to_unconnected_vertex(self):
        editor = self._poo2_editor(
            [(0.0, 0.0, 0.0), (100.0, 0.0, 100.0)],
            [],
        )
        editor.auto_align_check.setChecked(True)
        editor.move_projected_points({1: (2.0, 3.0)}, True)
        self.assertEqual(editor.projected_points[1], (0.0, 0.0, 0.0))

    def test_auto_align_never_collapses_connected_link_even_with_two_axis_magnet(self):
        editor = self._poo2_editor(
            [(0.0, 0.0, 0.0), (100.0, 0.0, 100.0)],
            [[0, 1]],
        )
        editor.auto_align_check.setChecked(True)
        editor.move_projected_points({1: (2.0, 3.0)}, True)
        self.assertNotEqual(editor.projected_points[1], editor.projected_points[0])
        self.assertEqual(editor.polygons, [[0, 1]])

    def test_selected_elements_panel_remains_readable(self):
        window = self._window()
        # Small on purpose: the wireframe browser above it gets the space.
        self.assertGreaterEqual(window.selected_elements_list.minimumHeight(), 60)


    def test_empty_editor_does_not_show_obsolete_no_data_message(self):
        window = self._window()
        self.assertEqual(window.outline_editor.canvas._message, "")

    def test_empty_context_uses_clicked_world_position_for_first_vertex_here(self):
        canvas = OutlineCanvas()
        canvas.resize(640, 480)
        canvas.set_view([], [], -1, "", False)
        target = QPointF(500.0, 160.0)
        expected = canvas._from_screen(target)
        emitted = []
        canvas.emptyContextMenuRequested.connect(
            lambda x, z, _global: emitted.append((x, z))
        )

        press = QMouseEvent(
            QEvent.Type.MouseButtonPress, target, target, target,
            Qt.MouseButton.RightButton, Qt.MouseButton.RightButton,
            Qt.KeyboardModifier.NoModifier,
        )
        canvas.mousePressEvent(press)
        release = QMouseEvent(
            QEvent.Type.MouseButtonRelease, target, target, target,
            Qt.MouseButton.RightButton, Qt.MouseButton.NoButton,
            Qt.KeyboardModifier.NoModifier,
        )
        canvas.mouseReleaseEvent(release)

        self.assertEqual(len(emitted), 1)
        self.assertAlmostEqual(emitted[0][0], expected[0])
        self.assertAlmostEqual(emitted[0][1], expected[1])
        self.assertNotEqual(emitted[0], (0.0, 0.0))

    def test_empty_space_right_click_uses_selection_context_when_selection_exists(self):
        canvas = OutlineCanvas()
        canvas.resize(640, 480)
        canvas.set_view(
            [(0.0, 0.0), (100.0, 0.0)],
            [[0, 1]],
            selected_index=0,
            selected_indices={0},
        )
        selection_menus = []
        empty_menus = []
        canvas.selectionContextMenuRequested.connect(
            lambda x, z, _global: selection_menus.append((x, z))
        )
        canvas.emptyContextMenuRequested.connect(
            lambda x, z, _global: empty_menus.append((x, z))
        )

        target = QPointF(560.0, 420.0)
        press = QMouseEvent(
            QEvent.Type.MouseButtonPress, target, target, target,
            Qt.MouseButton.RightButton, Qt.MouseButton.RightButton,
            Qt.KeyboardModifier.NoModifier,
        )
        canvas.mousePressEvent(press)
        release = QMouseEvent(
            QEvent.Type.MouseButtonRelease, target, target, target,
            Qt.MouseButton.RightButton, Qt.MouseButton.NoButton,
            Qt.KeyboardModifier.NoModifier,
        )
        canvas.mouseReleaseEvent(release)

        self.assertEqual(len(selection_menus), 1)
        self.assertEqual(empty_menus, [])

    def test_selected_elements_panel_lists_all_selected_vertices_and_connections(self):
        window = self._window()
        model = create_minimal_sklt_model()
        model.points = [
            (0.0, 0.0, 0.0),
            (100.0, 0.0, 25.0),
            (200.0, 0.0, 50.0),
        ]
        model.polygons = [[0, 1], [1, 2]]
        window._current_model = model
        window.outline_editor.set_model(model)
        window.outline_editor.select_box({0, 2}, {(1, 2)}, False)
        window._update_edit_controls()

        items = [
            window.selected_elements_list.item(i).text()
            for i in range(window.selected_elements_list.count())
        ]
        self.assertTrue(any(text.startswith("Vertex 0 ") for text in items))
        self.assertTrue(any(text.startswith("Vertex 2 ") for text in items))
        self.assertIn("Connection 1 ↔ 2", items)

    def test_selection_context_menus_expose_copy(self):
        source = module_source("studio/workbench/outline.py")
        self.assertGreaterEqual(source.count('menu.addAction("Copy")'), 3)
        self.assertIn("selectionContextMenuRequested.emit", source)

    def test_wireframe_selected_vertices_use_model_editor_selection_red(self):
        self.assertEqual(MODEL_EDIT_SELECTION_RED, QColor(255, 32, 48))
        source = module_source("studio/workbench/outline.py")
        self.assertIn("painter.setBrush(MODEL_EDIT_SELECTION_RED)", source)

    def test_canvas_keeps_view_scale_while_points_move(self):
        canvas = OutlineCanvas()
        canvas.resize(640, 480)
        canvas.set_view([(0.0, 0.0), (100.0, 100.0)], [[0, 1]], 0)
        transform_before = canvas._make_transform()
        screen_before = canvas._to_screen((0.0, 0.0), transform_before)

        canvas.set_view([(20.0, 0.0), (100.0, 100.0)], [[0, 1]], 0)
        transform_after = canvas._make_transform()
        screen_after = canvas._to_screen((20.0, 0.0), transform_after)

        self.assertEqual(transform_after[1], transform_before[1])
        self.assertAlmostEqual(
            screen_after.x() - screen_before.x(), 20.0 * transform_before[1])
        self.assertAlmostEqual(screen_after.y(), screen_before.y())


    def _poo2_editor(self, points, polygons):
        model = create_minimal_sklt_model()
        model.points = list(points)
        model.polygons = [list(group) for group in polygons]
        editor = OutlineEditor()
        self.addCleanup(editor.close)
        editor.canvas.resize(640, 480)
        editor.set_model(model)
        return editor

    def test_structural_addition_refits_only_when_new_vertices_are_outside_view(self):
        editor = self._poo2_editor(
            [(0.0, 0.0, 0.0), (10.0, 0.0, 0.0)],
            [[0, 1]],
        )
        old_bounds = editor.canvas._view_bounds
        self.assertIsNotNone(old_bounds)

        editor.add_shape_at_projected("triangle", 5000.0, 0.0)

        self.assertEqual(len(editor.projected_points), 5)
        self.assertEqual(len(editor.polygons), 2)
        self.assertNotEqual(editor.canvas._view_bounds, old_bounds)
        transform = editor.canvas._make_transform()
        visible = editor.canvas.rect().adjusted(20, 20, -20, -20)
        for index in editor._selected_indices:
            point = editor.canvas._to_screen(editor.canvas._points[index], transform).toPoint()
            self.assertTrue(visible.contains(point))

    def test_committed_overlap_does_not_implicitly_delete_vertex(self):
        editor = self._poo2_editor(
            [(0.0, 0.0, 0.0), (100.0, 0.0, 0.0)],
            [[0, 1]],
        )
        editor.auto_align_check.setChecked(False)

        editor.move_projected_points({1: (0.0, 0.0)}, True)

        self.assertEqual(len(editor.projected_points), 2)
        self.assertEqual(editor.projected_points[0], editor.projected_points[1])
        self.assertEqual(editor.polygons, [[0, 1]])

    def test_delete_on_link_only_selection_keeps_the_endpoints(self):
        editor = self._poo2_editor(
            [(0.0, 0.0, 0.0), (100.0, 0.0, 0.0)],
            [[0, 1]],
        )
        editor.select_link(0, 1)

        editor.delete_selection()

        # Canc on a link-only selection is an unlink: only the link goes away.
        self.assertEqual(len(editor.projected_points), 2)
        self.assertEqual(editor.polygons, [])

    def test_cancel_on_link_only_selection_keeps_shared_endpoints(self):
        editor = self._poo2_editor(
            [(0.0, 0.0, 0.0), (100.0, 0.0, 0.0), (200.0, 0.0, 0.0)],
            [[0, 1], [1, 2]],
        )
        editor.select_link(0, 1)

        editor.delete_selection()

        # Canc is an unlink here as well: shared endpoint 1 and its link 1-2
        # survive untouched and no orphan vertex is destroyed.
        self.assertEqual(len(editor.projected_points), 3)
        self.assertEqual(editor.polygons, [[1, 2]])

    def test_unlink_removes_only_the_selected_link_and_keeps_vertices(self):
        editor = self._poo2_editor(
            [(0.0, 0.0, 0.0), (100.0, 0.0, 0.0), (200.0, 0.0, 0.0)],
            [[0, 1], [1, 2]],
        )
        editor.select_link(0, 1)

        editor.delete_selected_link()

        self.assertEqual(len(editor.projected_points), 3)
        self.assertEqual(editor.polygons, [[1, 2]])
        self.assertFalse(editor.has_selected_link)

    def _captured_menu(self, handler, *args):
        captured = {}

        class CapturingMenu(QMenu):
            def exec(self, _position):
                captured["menu"] = self
                return None

        with patch("studio.workbench.outline.QMenu", CapturingMenu):
            handler(*args)
        return captured["menu"]

    def test_menu_entries_follow_the_selected_element_kind(self):
        editor = self._poo2_editor(
            [(0.0, 0.0, 0.0), (100.0, 0.0, 0.0), (200.0, 0.0, 0.0)],
            [[0, 1], [1, 2]],
        )
        editor.select_link(0, 1)
        link_menu = self._captured_menu(
            editor._show_link_context_menu, 0, 1, 0.0, 0.0, QPoint())
        labels = [action.text() for action in link_menu.actions()]
        self.assertIn("Unlink", labels)
        # Links are unlinked, never deleted: Delete is hidden for them.
        self.assertNotIn("Delete", labels)
        selection_menu = self._captured_menu(
            editor._show_selection_context_menu, 0.0, 0.0, QPoint())
        labels = [action.text() for action in selection_menu.actions()]
        self.assertIn("Unlink", labels)
        self.assertNotIn("Delete", labels)

        editor.select_point(2)
        selection_menu = self._captured_menu(
            editor._show_selection_context_menu, 0.0, 0.0, QPoint())
        labels = [action.text() for action in selection_menu.actions()]
        self.assertNotIn("Unlink", labels)
        self.assertIn("Delete", labels)

    def test_generic_delete_of_mixed_selection_removes_vertices_and_incident_links(self):
        editor = self._poo2_editor(
            [
                (0.0, 0.0, 0.0),
                (100.0, 0.0, 0.0),
                (200.0, 0.0, 0.0),
                (300.0, 0.0, 0.0),
            ],
            [[0, 1], [1, 2], [2, 3]],
        )
        editor.select_box({3}, {(0, 1)}, False)

        editor.delete_selection()

        # Explicitly selected vertex 3 is deleted with its incident link 2-3.
        # The selected link 0-1 goes away too and only its orphan endpoint 0
        # follows: vertex 1 survives because link 1-2 still needs it.
        self.assertEqual(len(editor.projected_points), 2)
        self.assertEqual(editor.projected_points[0], (100.0, 0.0, 0.0))
        self.assertEqual(editor.projected_points[1], (200.0, 0.0, 0.0))
        self.assertEqual(editor.polygons, [[0, 1]])

    def test_linking_new_vertices_preserves_both_vertices(self):
        editor = self._poo2_editor([(0.0, 0.0, 0.0)], [])
        editor.add_point_at_projected(100.0, 0.0)
        first = editor.selected_index
        editor.add_point_at_projected(200.0, 0.0)
        second = editor.selected_index
        point_count = len(editor.projected_points)

        editor.select_point(first)
        editor.start_link()
        editor.select_point(second)

        self.assertEqual(len(editor.projected_points), point_count)
        self.assertTrue(editor._has_edge(first, second))

    def test_new_document_starts_empty_and_reset_returns_to_empty(self):
        window = self._window()
        window.new_file()

        self.assertEqual(window.outline_editor.save_mode, "poo2")
        self.assertEqual(window.outline_editor.projected_points, [])
        self.assertEqual(window.outline_editor.polygons, [])

        window.outline_editor.add_point_at_projected(100.0, 50.0)
        self.assertEqual(len(window.outline_editor.projected_points), 1)
        window.outline_editor.reset_to_loaded()

        self.assertEqual(window.outline_editor.projected_points, [])
        self.assertEqual(window.outline_editor.polygons, [])

    def test_dragging_linked_vertex_preserves_link_topology(self):
        editor = self._poo2_editor(
            [
                (0.0, 0.0, 0.0),
                (100.0, 0.0, 0.0),
                (200.0, 0.0, 0.0),
                (-100.0, 0.0, 0.0),
            ],
            [[3, 2]],
        )
        before_groups = editor.polygons

        editor.select_point(3)
        editor.move_projected_points({3: (-40.0, 80.0)}, False)
        editor.move_projected_points({3: (25.0, 60.0)}, True)

        self.assertEqual(editor.polygons, before_groups)
        self.assertTrue(editor._has_edge(3, 2))
        self.assertFalse(editor._has_edge(3, 0))

        editor.undo()
        self.assertEqual(editor.polygons, before_groups)
        self.assertTrue(editor._has_edge(3, 2))
        editor.redo()
        self.assertEqual(editor.polygons, before_groups)
        self.assertTrue(editor._has_edge(3, 2))

    def test_mouse_drag_vertex3_does_not_rewrite_its_link(self):
        editor = self._poo2_editor(
            [
                (0.0, 0.0, 0.0),
                (100.0, 0.0, 0.0),
                (200.0, 0.0, 0.0),
                (-100.0, 0.0, 0.0),
            ],
            [[3, 2]],
        )
        canvas = editor.canvas
        canvas.resize(640, 480)
        transform = canvas._make_transform()
        start = canvas._to_screen(canvas._points[3], transform)
        target = canvas._to_screen(canvas._points[0], transform)

        press = QMouseEvent(
            QEvent.Type.MouseButtonPress, start, start, start,
            Qt.MouseButton.LeftButton, Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.NoModifier,
        )
        canvas.mousePressEvent(press)
        move = QMouseEvent(
            QEvent.Type.MouseMove, target, target, target,
            Qt.MouseButton.NoButton, Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.NoModifier,
        )
        canvas.mouseMoveEvent(move)
        release = QMouseEvent(
            QEvent.Type.MouseButtonRelease, target, target, target,
            Qt.MouseButton.LeftButton, Qt.MouseButton.NoButton,
            Qt.KeyboardModifier.NoModifier,
        )
        canvas.mouseReleaseEvent(release)

        self.assertEqual(editor.polygons, [[3, 2]])
        self.assertTrue(editor._has_edge(3, 2))
        self.assertFalse(editor._has_edge(3, 0))

    def test_reset_restores_loaded_wireframe_through_shared_history(self):
        editor = self._poo2_editor(
            [(0.0, 0.0, 0.0), (100.0, 0.0, 0.0)],
            [[0, 1]],
        )
        loaded_points = editor.projected_points
        loaded_groups = editor.polygons

        editor.select_point(1)
        editor.move_projected_points({1: (250.0, 50.0)}, True)
        editor.add_point_at_projected(300.0, 100.0)
        self.assertNotEqual(editor.projected_points, loaded_points)

        editor.reset_to_loaded()
        self.assertEqual(editor.projected_points, loaded_points)
        self.assertEqual(editor.polygons, loaded_groups)
        self.assertTrue(editor.can_undo)

        editor.undo()
        self.assertNotEqual(editor.projected_points, loaded_points)
        editor.redo()
        self.assertEqual(editor.projected_points, loaded_points)
        self.assertEqual(editor.polygons, loaded_groups)


    def test_auto_align_uses_grid_origin_as_snap_anchor(self):
        editor = self._poo2_editor(
            [(100.0, 0.0, 100.0)],
            [],
        )
        editor.auto_align_check.setChecked(True)
        editor.canvas.resize(640, 480)

        transform = editor.canvas._make_transform()
        scale = max(abs(transform[1]), 1.0e-9)
        near_origin = 5.0 / scale
        editor.select_point(0)
        editor.move_projected_points({0: (near_origin, -near_origin)}, True)

        self.assertAlmostEqual(editor.projected_points[0][0], 0.0)
        self.assertAlmostEqual(editor.projected_points[0][1], 0.0)
        self.assertIn("origin", editor._last_auto_align_message)

    def test_auto_align_near_connected_vertex_does_not_collapse_link(self):
        editor = self._poo2_editor(
            [
                (0.0, 0.0, 0.0),
                (100.0, 0.0, 0.0),
                (200.0, 0.0, 0.0),
                (-100.0, 0.0, 0.0),
            ],
            [[3, 2]],
        )
        editor.auto_align_check.setChecked(True)
        editor.canvas.resize(640, 480)

        # Old Auto Align snapped both coordinates onto v2 at commit, making
        # the v3-v2 connection zero-length and apparently disappear.
        editor.select_point(3)
        editor.move_projected_points({3: (199.0, 0.0)}, True)

        self.assertEqual(editor.polygons, [[3, 2]])
        self.assertTrue(editor._has_edge(3, 2))
        self.assertNotEqual(editor.projected_points[3], editor.projected_points[2])


    def test_first_vertex_here_preserves_empty_workspace_framing(self):
        editor = self._poo2_editor([], [])
        editor.canvas.resize(640, 480)
        before_bounds = editor.canvas._view_bounds
        before_zoom = editor.canvas._zoom
        before_pan = QPointF(editor.canvas._pan)
        target_screen = QPointF(500.0, 160.0)
        target_world = editor.canvas._from_screen(target_screen)

        editor.add_point_at_projected(*target_world)

        self.assertEqual(editor.canvas._view_bounds, before_bounds)
        self.assertEqual(editor.canvas._zoom, before_zoom)
        self.assertEqual(editor.canvas._pan, before_pan)
        transform = editor.canvas._make_transform()
        actual_screen = editor.canvas._to_screen(
            editor.canvas._points[editor.selected_index], transform
        )
        self.assertAlmostEqual(actual_screen.x(), target_screen.x(), delta=1.0)
        self.assertAlmostEqual(actual_screen.y(), target_screen.y(), delta=1.0)

    def test_reset_is_disabled_until_geometry_differs_from_loaded_state(self):
        editor = self._poo2_editor([], [])
        self.assertFalse(editor.can_reset)
        self.assertFalse(editor.reset_button.isEnabled())

        editor.add_point_at_projected(25.0, 40.0)
        self.assertTrue(editor.can_reset)
        self.assertTrue(editor.reset_button.isEnabled())

        editor.reset_to_loaded()
        self.assertFalse(editor.can_reset)
        self.assertFalse(editor.reset_button.isEnabled())

    def test_empty_canvas_keeps_origin_centered_for_grid_workspace(self):
        canvas = OutlineCanvas()
        canvas.resize(640, 480)
        canvas.set_view([], [], -1, "", False)
        transform = canvas._make_transform()
        origin = canvas._to_screen((0.0, 0.0), transform)

        self.assertAlmostEqual(origin.x(), 320.0, delta=1.0)
        self.assertAlmostEqual(origin.y(), 240.0, delta=1.0)
        self.assertEqual(canvas._message, "")

    def test_grid_paint_defines_axis_pen(self):
        canvas = OutlineCanvas()
        canvas.resize(640, 480)
        canvas.set_view([(0.0, 0.0), (100.0, 100.0)], [[0, 1]], 0)
        image = QImage(640, 480, QImage.Format.Format_ARGB32)
        painter = QPainter(image)
        try:
            canvas._draw_grid(painter, canvas._make_transform())
        finally:
            painter.end()

    def test_canvas_drag_uses_mouse_grab_point_and_blocks_wheel_zoom(self):
        canvas = OutlineCanvas()
        canvas.resize(640, 480)
        canvas.set_view([(0.0, 0.0), (100.0, 100.0)], [[0, 1]], 0)
        transform = canvas._make_transform()
        vertex_screen = canvas._to_screen((0.0, 0.0), transform)
        press_position = vertex_screen + QPointF(5.0, 4.0)
        press = QMouseEvent(
            QEvent.Type.MouseButtonPress,
            press_position,
            press_position,
            press_position,
            Qt.MouseButton.LeftButton,
            Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.NoModifier,
        )
        canvas.mousePressEvent(press)
        self.assertEqual(canvas._drag_start_screen, press_position)

        moved = []
        canvas.pointsMoved.connect(lambda positions, _commit: moved.append(positions))
        move_position = press_position + QPointF(30.0, -15.0)
        move = QMouseEvent(
            QEvent.Type.MouseMove,
            move_position,
            move_position,
            move_position,
            Qt.MouseButton.NoButton,
            Qt.MouseButton.LeftButton,
            Qt.KeyboardModifier.NoModifier,
        )
        canvas.mouseMoveEvent(move)
        self.assertTrue(moved)
        self.assertAlmostEqual(
            moved[-1][0][0], 30.0 / transform[1])
        self.assertAlmostEqual(
            moved[-1][0][1], 15.0 / transform[1])

        wheel = type("WheelEvent", (), {"accept": lambda self: None})()
        previous_zoom = canvas._zoom
        canvas.wheelEvent(wheel)
        self.assertEqual(canvas._zoom, previous_zoom)

        release = QMouseEvent(
            QEvent.Type.MouseButtonRelease,
            move_position,
            move_position,
            move_position,
            Qt.MouseButton.LeftButton,
            Qt.MouseButton.NoButton,
            Qt.KeyboardModifier.NoModifier,
        )
        canvas.mouseReleaseEvent(release)


class WireframeVehicleModeTests(unittest.TestCase):
    """A vehicle or weapon opens all of its wireframes together."""

    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])

    @staticmethod
    def _write_square(path, size):
        from studio.workbench.outline import EditorState
        from wireframe_editor.window import _write_wireframe

        points = ((-size, 0.0, -size), (size, 0.0, -size), (size, 0.0, size), (-size, 0.0, size))
        state = EditorState("poo2", (), points, ((0, 1, 2, 3),), -1, (), ())
        _write_wireframe(create_minimal_sklt_model(), state, path)

    def _open_vehicle(self, directory):
        from types import SimpleNamespace

        directory = Path(directory)
        for name, size in (("hud.SKL", 300.0), ("wpn.SKL", 500.0), ("unit.SKL", 900.0)):
            self._write_square(directory / name, size)
        vehicle = SimpleNamespace(
            kind="vehicle", object_id=1, name="Test", source=directory / "Vehicles.cfg",
            values={
                "hud_wireframe": str(directory / "hud.SKL"),
                "wpn_wireframe_1": str(directory / "wpn.SKL"),
                "wpn_wireframe_2": str(directory / "wpn.SKL"),
                "wireframe": str(directory / "unit.SKL"),
                "mg_wireframe": str(directory / "missing.SKL"),
            },
        )
        window = WireframeEditorWindow()
        self.addCleanup(window.close)
        self.addCleanup(window.outline_editor.mark_clean)
        window.outline_editor.auto_align_check.setChecked(False)
        window.mirror_symmetry_check.setChecked(False)
        window._open_game_object(vehicle)
        return window

    def test_parts_are_assembled_like_the_game_visor(self):
        from wireframe_editor.window import VISOR_ASPECT, assemble_parts

        keys = ["hud_wireframe", "wpn_wireframe_1", "mg_wireframe", "wireframe"]
        square = [(-500.0, -500.0), (500.0, 500.0)]
        hud, weapon, mg, unit = assemble_parts(keys, [square] * 4)
        self.assertEqual(hud, (0.99 * VISOR_ASPECT, 0.99, 0.0, 0.0))
        self.assertEqual(weapon, (0.3 * VISOR_ASPECT, 0.4, 0.0, 0.0))
        self.assertEqual(mg, weapon)
        # The unit outline keeps its size and hangs below the 4:3 screen.
        self.assertEqual(unit[:2], (1.0, 1.0))
        self.assertLess(unit[3] + 500.0, -1000.0)
        self.assertEqual(assemble_parts(["wireframe"], [square]), [(1.0, 1.0, 0.0, 0.0)])

    def test_vehicle_opens_each_file_once_and_shows_the_others(self):
        with tempfile.TemporaryDirectory() as directory:
            window = self._open_vehicle(directory)
            labels = [part.label for part in window._components]
            self.assertEqual(labels, ["HUD", "Weapon 1 + Weapon 2", "Unit"])
            tree = window.game_file_browser.tree
            self.assertEqual(tree.topLevelItemCount(), 3)
            self.assertTrue(all(tree.topLevelItem(i).background(0).style() != Qt.BrushStyle.NoBrush
                                for i in range(3)))
            self.assertFalse(window.component_add_actions["wpn_wireframe_2"].isEnabled())
            self.assertIn("missing.SKL", window.statusBar().currentMessage())
            window._activate_component(2)
            self.assertEqual(tree.currentItem().data(0, Qt.ItemDataRole.UserRole), Path(directory, "unit.SKL").resolve())
            window._activate_component(0)
            self.assertEqual(window._current_file_path.name, "hud.SKL")
            layers = window.outline_editor.canvas._reference_layers
            self.assertEqual(
                [layer.label for layer in layers], ["Screen", "Weapon 1 + Weapon 2", "Unit"])
            self.assertFalse(layers[0].selectable)

    def test_switching_parts_keeps_edits_and_overwrite_saves_them_all(self):
        from studio.formats.sklt import parse_sklt_file

        with tempfile.TemporaryDirectory() as directory:
            window = self._open_vehicle(directory)
            editor = window.outline_editor
            editor.move_projected_points({0: (-250.0, -250.0)}, True)
            window._activate_component(2)
            self.assertFalse(editor.is_dirty)
            self.assertEqual(window._dirty_names(), ["hud.SKL"])
            editor.move_projected_points({0: (-800.0, -800.0)}, True)
            self.assertTrue(window.save_action.isEnabled())

            window._activate_component(0)
            self.assertTrue(editor.can_undo)
            self.assertEqual(editor.projected_points[0], (-250.0, 0.0, -250.0))

            with patch("wireframe_editor.window.QMessageBox"):
                window.save_current_file()
            self.assertEqual(window._dirty_names(), [])
            hud = parse_sklt_file(Path(directory) / "hud.SKL")
            unit = parse_sklt_file(Path(directory) / "unit.SKL")
            self.assertEqual(tuple(hud.points[0]), (-250.0, 0.0, -250.0))
            self.assertEqual(tuple(unit.points[0]), (-800.0, 0.0, -800.0))

    def test_opening_a_single_file_leaves_vehicle_mode(self):
        with tempfile.TemporaryDirectory() as directory:
            window = self._open_vehicle(directory)
            window.open_file(Path(directory) / "wpn.SKL")
            self.assertEqual(window._components, [])
            self.assertEqual(window.outline_editor.canvas._reference_layers, [])
            self.assertEqual(window.file_value.text(), "wpn.SKL")


if __name__ == "__main__":
    unittest.main()
