"""Mirror ANM: a one-sided ANM face gets an opposite-winding twin so it shows from both sides."""

import math
import os
import unittest
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication

from studio.rendering.geometry import (
    GeometryClipboardError, append_fx_bilateral_twins, detect_fx_elements,
    fx_bilateral_twin_polygon, fx_has_bilateral_twin, fx_mirrored_corners)

DATA = Path(__file__).resolve().parents[2] / "Data"
BASE = DATA / "Models/Base/New/Mykonian/Myko_Plate_Bolt/Myko_Plate_Bolt_Normal.BASE"
SETBAS = DATA / "Sets/Set1/Objects/Set.BAS"


class TwinPolygonTest(unittest.TestCase):
    def test_vertical_face_flips_along_the_horizontal_axis(self):
        # the bolt's side face: edge 0-1 runs along z (horizontal), edge 1-2 along y (vertical)
        points = [(0, -4, -5), (0, -11, -35), (0, 5, -35), (0, 11, -5)]
        self.assertEqual(fx_bilateral_twin_polygon([0, 1, 2, 3], points), [1, 0, 3, 2])

    def test_diamond_face_flips_across_the_vertical_line(self):
        # the bolt's cross face is a diamond in the xy plane: x is the horizontal axis
        points = [(-16, 0, 0), (3, -13, 0), (16, 3, 0), (-3, 13, 0)]
        self.assertEqual(fx_bilateral_twin_polygon([0, 1, 2, 3], points), [2, 1, 0, 3])

    def test_face_rotated_by_one_gives_the_same_picture(self):
        # the same vertical face with its vertices listed from another corner
        points = [(0, -11, -35), (0, 5, -35), (0, 11, -5), (0, -4, -5)]
        self.assertEqual(fx_bilateral_twin_polygon([0, 1, 2, 3], points), [3, 2, 1, 0])

    def test_without_points_it_keeps_the_plain_reversal(self):
        self.assertEqual(fx_bilateral_twin_polygon([10, 11, 12, 13]), [11, 10, 13, 12])


@unittest.skipUnless(BASE.is_file() and SETBAS.is_file(), "needs the game data")
class BilateralTwinModelTest(unittest.TestCase):
    def _family(self):
        QApplication.instance() or QApplication([])
        from studio.assets.family import load_asset_family
        return load_asset_family(BASE, setbas=SETBAS, active_set=1)

    def test_mirror_gives_an_identical_back_and_is_not_offered_twice(self):
        family = self._family()
        fam_obj = next(obj for obj in family.all_objects() if obj.skeleton is not None
                       and detect_fx_elements(obj, family.animations))
        elements = [e for e in detect_fx_elements(fam_obj, family.animations)
                    if e.shared_state == "exclusive" and len(e.poly_ids) == 1]
        self.assertTrue(elements, "the bolt model has one-sided ANM faces")
        before = len(fam_obj.skeleton.polygons)
        result = append_fx_bilateral_twins(fam_obj, elements)
        self.assertEqual(len(result.polygon_indices), len(elements))
        self.assertEqual(len(fam_obj.skeleton.polygons), before + len(elements))
        for block in fam_obj.base_object.ades:
            if block.olpl:
                self.assertEqual(len(block.atts), len(block.olpl))
        # every twin corner k sits on the reflection of corner k (same picture from behind)
        model = fam_obj.skeleton
        for original, twin in zip([e.poly_ids[0] for e in elements], result.polygon_indices):
            targets, _order, _err, _size = fx_mirrored_corners(model.polygons[original], model.points)
            for index, target in zip(model.polygons[twin], targets):
                self.assertLess(math.dist(model.points[index], target), 1e-6 + 0.5)
        after = detect_fx_elements(fam_obj, family.animations)
        for element in after:
            if len(element.poly_ids) == 1 and element.shared_state == "exclusive":
                self.assertTrue(fx_has_bilateral_twin(fam_obj, element))
        with self.assertRaises(GeometryClipboardError):
            append_fx_bilateral_twins(fam_obj, [e for e in after if len(e.poly_ids) == 1][:1])


if __name__ == "__main__":
    unittest.main()
