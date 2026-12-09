"""The ANM texture preview shows the effect atlas the way the game draws it (blue lightning)."""

import os
import unittest
from pathlib import Path
from types import SimpleNamespace

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication

DATA = Path(__file__).resolve().parents[2] / "Data"
BASE = DATA / "Models/Base/New/Mykonian/Myko_Plate_Bolt/Myko_Plate_Bolt_Normal.BASE"
SETBAS = DATA / "Sets/Set1/Objects/Set.BAS"


@unittest.skipUnless(BASE.is_file() and SETBAS.is_file(), "needs the game data")
class UvPreviewEffectColorsTest(unittest.TestCase):
    def test_effect_atlas_uses_the_blue_override(self):
        QApplication.instance() or QApplication([])
        from studio.assets.family import load_asset_family
        from studio.workbench import window_mapping

        family = load_asset_family(BASE, setbas=SETBAS, active_set=1)
        self.assertIn("fx2.ilbm", family.effect_override_paths)
        obj = next(o for o in family.all_objects() if o.skeleton is not None)
        stub = SimpleNamespace(_family=family, _texture_qimage_cache={}, _owner_to_obj={'root': obj})
        owner_cls = next(c for c in vars(window_mapping).values() if isinstance(c, type) and '_texture_drawn_additive' in vars(c))
        stub._texture_drawn_additive = lambda *a: owner_cls._texture_drawn_additive(stub, *a)
        image = window_mapping.WindowMappingMixin._texture_qimage(stub, "FX2.ILBM") \
            if hasattr(window_mapping, "WindowMappingMixin") else None
        if image is None:
            owner = next(cls for cls in vars(window_mapping).values()
                         if isinstance(cls, type) and "_texture_qimage" in vars(cls))
            image = owner._texture_qimage(stub, "FX2.ILBM")
        blue = other = 0
        for y in range(0, 60):
            for x in range(0, 256):
                c = image.pixelColor(x, y)
                if c.alpha() > 40 and c.blue() > 120:
                    blue += 1 if c.blue() > c.red() + 40 else 0
                    other += 1 if c.red() > c.blue() + 40 else 0
        self.assertGreater(blue, other)  # the lightning row of the atlas is blue, not orange


if __name__ == "__main__":
    unittest.main()
