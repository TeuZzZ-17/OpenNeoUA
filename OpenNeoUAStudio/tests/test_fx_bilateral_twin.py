"""Mirror ANM: a one-sided ANM face gets an opposite-winding twin so it shows from both sides."""

import math
import os
import tempfile
import unittest
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication

from studio.assets.family import FamilyObject
from studio.formats.base_format import parse_base_bytes
from studio.formats.sklt import parse_sklt_file
from studio.rendering.geometry import (
    detect_fx_elements, fx_has_bilateral_twin, fx_mirrored_corners)
from studio.workbench.window import AssemblyWindow
from tests.test_fx_clipboard_v3 import _writable_family

DATA = Path(__file__).resolve().parents[2] / "Data"
BASE = DATA / "Models/Base/New/Mykonian/Myko_Bolt/Myko_Bolt_Normal.BASE"
SETBAS = DATA / "Sets/Set1/Objects/Set.BAS"


class TwinPolygonTest(unittest.TestCase):
    def test_angled_face_keeps_the_front_to_back_direction(self):
        points = [(0, -4, -5), (0, -11, -35), (0, 5, -35), (0, 11, -5)]
        targets, _, _, _ = fx_mirrored_corners([0, 1, 2, 3], points)
        self.assertEqual([point[2] for point in targets], [point[2] for point in points])
        self.assertLess(targets[2][1], targets[1][1])
        self.assertEqual(math.dist(targets[1], targets[2]), math.dist(points[1], points[2]))

    def test_flat_face_keeps_the_direction_of_the_long_edge(self):
        points = [(-1, 0, -8), (1, 0, -8), (1, 0, 8), (-1, 0, 8)]
        for polygon in ([0, 1, 2, 3], [1, 2, 3, 0]):
            targets, order, error, _ = fx_mirrored_corners(polygon, points)
            self.assertEqual(error, 0)
            self.assertEqual(targets, [points[i] for i in order])
            self.assertEqual([p[2] for p in targets], [points[i][2] for i in polygon])


class MirrorAnmActionTest(unittest.TestCase):
    def test_action_keeps_direction_and_animation_through_undo_and_save(self):
        app = QApplication.instance() or QApplication([])
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            family, obj = _writable_family(root, "FX2", vanm=True)
            points = [(0.0, -4.0, -5.0), (0.0, -11.0, -35.0),
                      (0.0, 5.0, -35.0), (0.0, 11.0, -5.0)]
            obj.skeleton.points[:] = points
            animation = family.animations["GLOW.ANM"]
            window = AssemblyWindow()
            try:
                window._set_family(family)
                window._show_model_editor()
                window.fx_combo.setCurrentIndex(1)
                self.assertTrue(window.mirror_fx_action.isEnabled(), window._mirror_fx_reason())
                window.mirror_fx_action.trigger()
                self.assertEqual(len(obj.skeleton.polygons), 2)
                window._undo_edit()
                self.assertEqual(obj.skeleton.polygons, [[0, 1, 2, 3]])
                self.assertEqual(obj.skeleton.points, points)
                window._redo_edit()
                saved_base = root / "saved" / "FXTEST.BASE"
                saved_sklt = saved_base.with_suffix(".SKLT")
                self.assertTrue(window._write_model_files(
                    "root", family, obj, saved_sklt, saved_base, ask_replace=False))
                actual_base = window._last_export_base_target
                saved_root = parse_base_bytes(actual_base.read_bytes()).root
                saved = FamilyObject(base_object=saved_root,
                                     skeleton=parse_sklt_file(actual_base.parent / saved_root.skeleton_name),
                                     owner_path="root")
                original, twin = saved.skeleton.polygons
                self.assertEqual(original, [0, 1, 2, 3])
                self.assertEqual([saved.skeleton.points[i][2] for i in twin], [p[2] for p in points])
                self.assertIs(family.animations["GLOW.ANM"], animation)
                elements = detect_fx_elements(saved, family.animations)
                self.assertEqual(len(elements), 2)
                for element in elements:
                    self.assertEqual(element.material_names, (saved_root.ades[0].texture.name,))
                    self.assertTrue(saved_root.ades[0].texture.name.endswith(".ANM"))
                    self.assertTrue(fx_has_bilateral_twin(saved, element))
            finally:
                window.close()
                app.processEvents()


@unittest.skipUnless(BASE.is_file() and SETBAS.is_file(), "needs the game data")
class BilateralTwinModelTest(unittest.TestCase):
    def _family(self):
        QApplication.instance() or QApplication([])
        from studio.assets.family import load_asset_family
        return load_asset_family(BASE, setbas=SETBAS, active_set=1)

    def test_existing_bolt_back_is_still_recognized(self):
        family = self._family()
        fam_obj = next(obj for obj in family.all_objects() if obj.skeleton is not None
                       and detect_fx_elements(obj, family.animations))
        elements = [e for e in detect_fx_elements(fam_obj, family.animations)
                    if e.shared_state == "exclusive" and len(e.poly_ids) == 1]
        self.assertTrue(elements, "the Bolt has ANM faces with separate vertex sets")
        for element in elements:
            self.assertTrue(fx_has_bilateral_twin(fam_obj, element))


if __name__ == "__main__":
    unittest.main()
