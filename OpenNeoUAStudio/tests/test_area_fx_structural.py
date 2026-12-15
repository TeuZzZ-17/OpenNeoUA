import os
import struct
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtCore import Qt
from PySide6.QtWidgets import QApplication, QMessageBox

from studio.workbench.window import AssemblyWindow
from tests.window_helpers import dispose_window
from studio.assets.family import AssetFamily, FamilyObject, rebuild_materials
from studio.formats.animation import parse_anm_bytes
from studio.assets.mapping import MappingIndex
from studio.formats.base_format import AmeshBlock, parse_base_bytes
from studio.rendering.geometry import (
    append_fx_element_clipboard,
    build_fx_element_clipboard,
    detect_fx_elements,
)
from studio.rendering.geometry import (
    GeometryClipboardError,
    apply_delete_geometry,
    append_geometry_clipboard,
    build_geometry_clipboard,
    plan_delete_geometry,
)
from studio.assets.mapping import (
    build_polygon_reference_graph,
    diagnose_polygon_references,
    plan_polygon_renumber,
    rewrite_ade_point_template,
    save_model_base_copy,
)
from studio.rendering.geometry import build_topology_states
from tests.test_particle_dependencies import _particle_base_bytes
from studio.formats.sklt import (
    create_minimal_sklt_model,
    parse_sklt_file,
    save_sklt_with_poo2_pol2_structure,
)
from studio.formats.images import parse_ilbm_bytes
from tests.synthetic_indexed_profile import attach_synthetic_indexed_profile


UVS = ((0, 0), (255, 0), (255, 255), (0, 255))


def _chunk(tag, payload):
    result = tag + struct.pack(">I", len(payload)) + payload
    return result + (b"\0" if len(payload) & 1 else b"")


def _form(form_type, children):
    return _chunk(b"FORM", form_type + children)


def _vbmp_bytes(pixel):
    return _form(
        b"VBMP",
        _chunk(b"HEAD", struct.pack(">HHH", 1, 1, 0))
        + _chunk(b"BODY", bytes((pixel,))),
    )


def _vanm_bytes():
    bitmap_class = b"ilbm.class\0"
    bitmap_names = b"STONE.ILBM\0"
    stream = (
        struct.pack(">h", len(bitmap_class)) + bitmap_class
        + struct.pack(">h", len(bitmap_names)) + bitmap_names
        + struct.pack(">hh", len(UVS) + 1, len(UVS))
        + bytes(value for uv in UVS for value in uv)
        + struct.pack(">hihh", 1, 128, 0, 0)
    )
    return _form(b"VANM", _chunk(b"DATA", stream))


def _area_objt(poly_id, texture_name):
    if texture_name.upper().endswith(".ANM"):
        texture = _form(
            b"OBJT",
            _chunk(b"CLID", b"bmpanim.class\0")
            + _form(
                b"BANI",
                _chunk(
                    b"STRC",
                    struct.pack(">hhh", 1, 6, 1)
                    + texture_name.encode("ascii") + b"\0")),
        )
    else:
        texture = _form(
            b"OBJT",
            _chunk(b"CLID", b"ilbm.class\0")
            + _form(
                b"CIBO",
                _chunk(b"NAM2", texture_name.encode("ascii") + b"\0")
                + _chunk(
                    b"OTL2",
                    bytes(value for uv in UVS for value in uv))),
        )
    ade = _form(
        b"ADE ",
        _chunk(
            b"STRC",
            struct.pack(">hbbhhh", 1, 0, 0, -1, poly_id, 0)),
    )
    area = _form(
        b"AREA",
        ade
        + _chunk(
            b"STRC",
            struct.pack(">hHHBBBB", 1, 0, 0x88, 0, 255, 0, 255))
        + texture,
    )
    return _form(
        b"OBJT", _chunk(b"CLID", b"area.class\0") + area)


def _area_base_bytes():
    # ADES[4]/[5] are the concrete bilateral FX2 POL2 19/20 pair.
    materials = b"".join(
        _area_objt(
            poly_id,
            "FX2.ILBM" if poly_id in (19, 20)
            else "MODEL.ANM" if poly_id == 15
            else "STONE.ILBM")
        for poly_id in range(15, 22)
    )
    skeleton = _form(
        b"OBJT",
        _chunk(b"CLID", b"sklt.class\0")
        + _form(b"SKLC", _chunk(b"NAME", b"FXTEST.SKLT\0")),
    )
    base = _form(
        b"BASE",
        _chunk(b"STRC", bytes(62))
        + skeleton
        + _form(b"ADES", materials),
    )
    return _form(
        b"MC2 ",
        _form(
            b"OBJT",
            _chunk(b"CLID", b"base.class\0") + base),
    )


def _topology():
    points = []
    polygons = []
    for poly_id in range(19):
        first = len(points)
        x = float(poly_id * 2)
        points.extend([
            (x, 0.0, 0.0),
            (x + 1.0, 0.0, 0.0),
            (x + 1.0, 1.0, 0.0),
            (x, 1.0, 0.0),
        ])
        polygons.append([first, first + 1, first + 2, first + 3])
    first = len(points)
    points.extend([
        (50.0, -1.0, -1.0),
        (50.0, 1.0, -1.0),
        (50.0, 1.0, 1.0),
        (50.0, -1.0, 1.0),
    ])
    polygons.append([first, first + 1, first + 2, first + 3])
    polygons.append([first + 3, first + 2, first + 1, first])
    first = len(points)
    points.extend([
        (60.0, 0.0, 0.0),
        (61.0, 0.0, 0.0),
        (61.0, 1.0, 0.0),
        (60.0, 1.0, 0.0),
    ])
    polygons.append([first, first + 1, first + 2, first + 3])
    return points, polygons


def _family(root):
    sklt_path = root / "FXTEST.SKLT"
    base_path = root / "FXTEST.BASE"
    points, polygons = _topology()
    save_sklt_with_poo2_pol2_structure(
        create_minimal_sklt_model(), points, polygons, sklt_path)
    original_base = _area_base_bytes()
    base_path.write_bytes(original_base)
    base_asset = parse_base_bytes(original_base, str(base_path))
    obj = FamilyObject(
        base_object=base_asset.root,
        skeleton_ref=SimpleNamespace(
            path=sklt_path, status="found", source="loose"),
        skeleton=parse_sklt_file(sklt_path),
        owner_path="root",
    )
    family = AssetFamily(
        base_path=base_path,
        base_asset=base_asset,
        root_object=obj,
    )
    family.animations["MODEL.ANM"] = parse_anm_bytes(
        _vanm_bytes(), "MODEL.ANM")
    family.textures.update({
        "FX2.ILBM": parse_ilbm_bytes(
            _vbmp_bytes(8), "FX2.ILBM"),
        "STONE.ILBM": parse_ilbm_bytes(
            _vbmp_bytes(9), "STONE.ILBM"),
    })
    attach_synthetic_indexed_profile(family, root)
    rebuild_materials(obj, family)
    return family, obj, original_base


class AreaFxStructuralTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])

    def test_particle_anchor_survives_delete_undo_redo_and_save(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            family, obj, original_base = _family(root)
            original_point = (123.0, 45.0, 67.0)
            obj.skeleton.points.append(original_point)
            old_id = len(obj.skeleton.points) - 1
            emitter = parse_base_bytes(_particle_base_bytes(), "particle.base").root.ades[0]
            emitter.source_objt_bytes = rewrite_ade_point_template(emitter, old_id)
            emitter.ade_point_id = old_id
            obj.base_object.ades.append(emitter)
            plan = plan_delete_geometry(obj, {0}, MappingIndex(obj))

            window = AssemblyWindow()
            try:
                window._family = family
                window._owner_to_obj = {"root": obj}
                window._selected_owner = "root"
                window._workbench_obj = obj
                window.viewport.load_family(family, primary_owner="root")
                window.viewport.set_selected_owner("root")
                window._show_model_editor()
                window._apply_delete_plan("root", obj, plan, label="Delete geometry")
                self.assertEqual(obj.base_object.ades[-1].ade_point_id, old_id - 4)
                self.assertEqual(obj.skeleton.points[old_id - 4], original_point)
                window._undo_edit()
                self.assertEqual(obj.base_object.ades[-1].ade_point_id, old_id)
                self.assertEqual(obj.skeleton.points[old_id], original_point)
                window._redo_edit()
                self.assertEqual(obj.base_object.ades[-1].ade_point_id, old_id - 4)

                out_base = root / "saved.BASE"
                out_sklt = root / "saved.SKLT"
                states = build_topology_states(original_base, obj, family.animations)
                save_model_base_copy(original_base, [], [], out_base, structural_blocks=states)
                save_sklt_with_poo2_pol2_structure(
                    obj.skeleton, obj.skeleton.points, obj.skeleton.polygons, out_sklt)
                saved = parse_base_bytes(out_base.read_bytes(), str(out_base))
                saved_model = parse_sklt_file(out_sklt)
                point_id = saved.root.ades[-1].ade_point_id
                self.assertEqual(point_id, old_id - 4)
                self.assertEqual(saved_model.points[point_id], original_point)
            finally:
                dispose_window(window)

    def test_reference_graph_area_amesh_particle_and_unknown(self):
        with tempfile.TemporaryDirectory() as temp:
            _family_value, obj, _original = _family(Path(temp))
            graph = build_polygon_reference_graph(
                obj, detect_fx_elements(obj))
            refs = graph.references_for_polygon(19)
            self.assertEqual(len(refs), 1)
            self.assertEqual(
                (refs[0].class_id, refs[0].block_index, refs[0].location),
                ("area.class", 4, "FORM AREA/FORM ADE/STRC.polyID"))
            plan = plan_polygon_renumber(
                graph,
                {old: old if old < 19 else old - 2
                 for old in range(22) if old not in (19, 20)},
                {19, 20})
            self.assertEqual(plan.removed_block_indices, (4, 5))
            self.assertEqual(
                [block.ade_poly_id for block in plan.blocks],
                [15, 16, 17, 18, 19])

            obj.base_object.ades.append(AmeshBlock(
                class_id="mystery.class", payload_form_type="MYST"))
            with self.assertRaisesRegex(
                    GeometryClipboardError,
                    r"mystery\.class.*root/ADES\[7\]/MYST.*polyIDs"):
                plan_delete_geometry(obj, {19, 20}, MappingIndex(obj))

    def test_delete_19_20_compacts_area_refs_points_and_undo_redo(self):
        with tempfile.TemporaryDirectory() as temp:
            family, obj, _original = _family(Path(temp))
            elements = detect_fx_elements(obj)
            bilateral = next(element for element in elements
                             if element.poly_ids == (19, 20))
            self.assertTrue(bilateral.bilateral)
            plan = plan_delete_geometry(
                obj, set(bilateral.poly_ids), MappingIndex(obj))
            self.assertEqual(plan.deleted_polygon_indices, (19, 20))
            self.assertEqual(
                [block.ade_poly_id for block in plan.blocks],
                [15, 16, 17, 18, 19])
            old_point_count = len(obj.skeleton.points)

            window = AssemblyWindow()
            try:
                window._family = family
                window._owner_to_obj = {"root": obj}
                window._selected_owner = "root"
                window._workbench_obj = obj
                window.viewport.load_family(family, primary_owner="root")
                window.viewport.set_selected_owner("root")
                window._show_model_editor()
                window._apply_delete_plan(
                    "root", obj, plan, label="Delete FX2 ANM")
                self.assertEqual(len(obj.skeleton.polygons), 20)
                self.assertEqual(len(obj.skeleton.points), old_point_count - 4)
                self.assertEqual(len(obj.base_object.ades), 5)
                self.assertEqual(
                    [block.ade_poly_id for block in obj.base_object.ades],
                    [15, 16, 17, 18, 19])
                self.assertEqual(diagnose_polygon_references(obj), [])

                window._undo_edit()
                self.assertEqual(len(obj.skeleton.polygons), 22)
                self.assertEqual(len(obj.base_object.ades), 7)
                self.assertEqual(
                    [block.ade_poly_id for block in obj.base_object.ades],
                    list(range(15, 22)))
                window._redo_edit()
                self.assertEqual(len(obj.skeleton.polygons), 20)
                self.assertEqual(len(obj.base_object.ades), 5)
            finally:
                dispose_window(window)

    def test_copy_cut_paste_and_add_clone_typed_area_blocks(self):
        with tempfile.TemporaryDirectory() as temp:
            _family_value, obj, _original = _family(Path(temp))
            bilateral = next(
                element for element in detect_fx_elements(obj)
                if element.poly_ids == (19, 20))
            clipboard = build_fx_element_clipboard(obj, bilateral)
            self.assertTrue(all(
                polygon.block_class_id == "area.class"
                and polygon.block_template is not None
                for polygon in clipboard.polygons))

            delete = plan_delete_geometry(
                obj, set(bilateral.poly_ids), MappingIndex(obj))
            apply_delete_geometry(
                obj.skeleton, obj.base_object.ades, delete)
            pasted = append_fx_element_clipboard(
                obj, clipboard, (5.0, 0.0, 0.0))
            self.assertEqual(len(pasted.polygon_indices), 2)
            self.assertEqual(len(obj.base_object.ades), 7)
            pasted_element = next(
                element for element in detect_fx_elements(obj)
                if set(element.poly_ids) == set(pasted.polygon_indices))
            self.assertTrue(pasted_element.bilateral)

            added = build_fx_element_clipboard(obj, pasted_element, {})
            second = append_fx_element_clipboard(
                obj, added, (10.0, 0.0, 0.0))
            self.assertEqual(len(second.polygon_indices), 2)
            self.assertEqual(len(obj.base_object.ades), 9)
            self.assertEqual(diagnose_polygon_references(obj), [])

    def test_normal_area_geometry_copy_cut_paste_delete_and_renumber(self):
        with tempfile.TemporaryDirectory() as temp:
            _family_value, obj, _original = _family(Path(temp))
            clipboard = build_geometry_clipboard(
                obj, "root", {15, 16}, MappingIndex(obj))
            self.assertTrue(all(
                polygon.block_class_id == "area.class"
                and polygon.block_template is not None
                for polygon in clipboard.polygons))
            appended = append_geometry_clipboard(
                obj.skeleton, obj.base_object.ades,
                clipboard, (0.0, 5.0, 0.0))
            self.assertEqual(appended.polygon_indices, (22, 23))
            self.assertEqual(
                [block.ade_poly_id for block in obj.base_object.ades],
                list(range(15, 24)))

            cut_clipboard = build_geometry_clipboard(
                obj, "root", {16}, MappingIndex(obj))
            delete = plan_delete_geometry(
                obj, {16}, MappingIndex(obj))
            apply_delete_geometry(
                obj.skeleton, obj.base_object.ades, delete)
            self.assertEqual(
                [block.ade_poly_id for block in obj.base_object.ades],
                list(range(15, 23)))
            restored = append_geometry_clipboard(
                obj.skeleton, obj.base_object.ades,
                cut_clipboard, (0.0, 10.0, 0.0))
            self.assertEqual(restored.polygon_indices, (23,))
            self.assertEqual(obj.base_object.ades[-1].class_id, "area.class")
            self.assertEqual(obj.base_object.ades[-1].ade_poly_id, 23)
            self.assertEqual(diagnose_polygon_references(obj), [])
            fx = next(
                element for element in detect_fx_elements(obj)
                if element.bilateral)
            self.assertEqual(fx.poly_ids, (18, 19))

    def test_area_delete_save_reload_and_set_source_stays_identical(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            family, obj, original_base = _family(root)
            bilateral = next(
                element for element in detect_fx_elements(obj)
                if element.poly_ids == (19, 20))
            plan = plan_delete_geometry(
                obj, set(bilateral.poly_ids), MappingIndex(obj))
            apply_delete_geometry(
                obj.skeleton, obj.base_object.ades, plan)
            window = AssemblyWindow()
            try:
                window._family = family
                window._owner_to_obj = {"root": obj}
                window._selected_owner = "root"
                window._workbench_obj = obj
                target_sklt = root / "out" / "FXTEST.SKLT"
                target_base = root / "out" / "FXTEST.BASE"
                self.assertTrue(window._write_model_files(
                    "root", family, obj, target_sklt, target_base,
                    ask_replace=False))
                actual_base = window._last_export_base_target
                saved_base = parse_base_bytes(actual_base.read_bytes()).root
                saved_model = parse_sklt_file(
                    actual_base.parent / saved_base.skeleton_name)
                self.assertEqual(len(saved_model.polygons), 20)
                self.assertEqual(len(saved_base.ades), 5)
                self.assertEqual(
                    [block.ade_poly_id for block in saved_base.ades],
                    [15, 16, 17, 18, 19])
                reloaded = FamilyObject(
                    base_object=saved_base,
                    skeleton=saved_model,
                    owner_path="root")
                self.assertEqual(diagnose_polygon_references(reloaded), [])
                self.assertEqual(family.base_asset.tree.data, original_base)
                self.assertEqual(family.base_path.read_bytes(), original_base)
            finally:
                dispose_window(window)

    def test_area_fx_capability_label_tooltip_and_context_menu(self):
        with tempfile.TemporaryDirectory() as temp:
            family, obj, _original = _family(Path(temp))
            window = AssemblyWindow()
            try:
                window._family = family
                window._owner_to_obj = {"root": obj}
                window._selected_owner = "root"
                window._workbench_obj = obj
                window.viewport.load_family(family, primary_owner="root")
                window.viewport.set_selected_owner("root")
                window.viewport.enter_edit_mode("root")
                window._rebuild_workbench(family, "root")
                window._refresh_fx_elements()
                index = next(
                    value for value in range(1, window.fx_combo.count())
                    if window.fx_combo.itemData(value).poly_ids == (19, 20))
                self.assertIn(
                    "Bilateral | Editable | Delete supported",
                    window.fx_combo.itemText(index))
                tooltip = window.fx_combo.itemData(
                    index, Qt.ItemDataRole.ToolTipRole)
                self.assertIn("area.class", tooltip)
                window.fx_combo.setCurrentIndex(index)
                window._select_highlight_fx()
                self.assertEqual(window._delete_geometry_reason(), "")
                menu = window._create_viewport_context_menu()
                labels = [action.text() for action in menu.actions()]
                self.assertIn("Clone ANM", labels)
                self.assertIn("Move", labels)
                self.assertIn("Delete ANM", labels)
                self.assertIn("Add ANM", labels)
            finally:
                dispose_window(window)

    def test_select_all_fx_selects_every_fx_element_and_no_other_polygon(self):
        with tempfile.TemporaryDirectory() as temp:
            family, obj, _original = _family(Path(temp))
            window = AssemblyWindow()
            try:
                window._family = family
                window._owner_to_obj = {"root": obj}
                window._selected_owner = "root"
                window._workbench_obj = obj
                window.viewport.load_family(family, primary_owner="root")
                window.viewport.set_selected_owner("root")
                window.viewport.enter_edit_mode("root")
                window._rebuild_workbench(family, "root")
                window._refresh_fx_elements()
                fx_polys = {
                    poly_id
                    for element in window._fx_elements
                    for poly_id in element.poly_ids}
                self.assertTrue(fx_polys)
                self.assertTrue(window.select_all_fx_action.isEnabled())
                self.assertIn(
                    "Select All ANM",
                    [action.text() for action in window.edit_menu.actions()])
                self.assertIn(
                    "Select All ANM",
                    [action.text()
                     for action in
                     window._create_viewport_context_menu().actions()])

                window._select_all_fx_elements()
                self.assertEqual(window._selected_polys, fx_polys)
                # Every plain polygon of the model stays out of the selection.
                self.assertLess(
                    window._selected_polys,
                    set(range(len(obj.skeleton.polygons))))
                fx_vertices = {
                    vertex
                    for element in window._fx_elements
                    for vertex in element.vertex_indices}
                self.assertEqual(
                    set(window.viewport.edit_session.selection), fx_vertices)

                # The neutral entry names the real multi selection and Delete
                # Selected FX is available for it.
                self.assertGreater(len(window._fx_elements), 1)
                self.assertEqual(
                    window.fx_combo.itemText(0), "Multiple ANM selected")
                self.assertEqual(
                    window.fx_combo.currentText(), "Multiple ANM selected")
                self.assertTrue(window.delete_fx_button.isEnabled())

                # One click removes every selected FX element at once.
                fx_count = len(window._fx_elements)
                with patch.object(
                        QMessageBox, "question",
                        return_value=QMessageBox.StandardButton.Yes):
                    window.delete_fx_button.click()
                self.assertLess(len(window._fx_elements), fx_count)
            finally:
                dispose_window(window)


if __name__ == "__main__":
    unittest.main()
