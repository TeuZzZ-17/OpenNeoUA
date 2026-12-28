"""Textures made for OpenNeoUA follow the vanilla rule: indices of the set palette, no embedded copy.

Covers the writer (``embed_palette=False``), the alpha-safe remap used for imported pictures, the
dynamic check across every set palette, and a sentinel over the textures tracked in the repository.
"""

import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

from studio.formats.images import (
    IlbmImage, encode_ilbm, palette_stability_report, parse_ilbm_bytes, parse_ilbm_file,
    remap_indices_to_palette, set_palettes_under, write_image_as_ilbm,
)

REPO = Path(__file__).resolve().parents[2]


def _palette(**overrides):
    palette = [(i, i, i) for i in range(256)]
    palette[0] = (255, 255, 0)
    palette[16] = (0, 0, 1)
    for index, colour in overrides.items():
        palette[int(index[1:])] = colour
    return palette


def _image(palette, pixels):
    return IlbmImage(source_name="t.ILBM", kind="ILBM", width=len(pixels), height=1,
                     palette=palette, pixels=bytes(pixels))


def _has_cmap(data: bytes) -> bool:
    return b"CMAP" in data[:64]


class WriterTests(unittest.TestCase):
    def test_game_texture_is_written_without_a_palette(self):
        target = _palette()
        image = _image(target, [16, 40, 40, 90])
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "T.ILBM"
            write_image_as_ilbm(image, path, palette_override=target, embed_palette=False)
            data = path.read_bytes()
        self.assertFalse(_has_cmap(data))
        self.assertEqual(parse_ilbm_bytes(data).pixels, bytes([16, 40, 40, 90]))

    def test_copies_of_originals_keep_their_palette(self):
        target = _palette()
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "T.ILBM"
            write_image_as_ilbm(_image(target, [1, 2, 3, 4]), path, palette_override=target)
            self.assertTrue(_has_cmap(path.read_bytes()))

    def test_without_a_set_palette_the_colours_stay_in_the_file(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "T.ILBM"
            result = write_image_as_ilbm(_image(_palette(), [1, 2]), path, embed_palette=False)
            self.assertTrue(_has_cmap(path.read_bytes()))
            self.assertIn("own colours", result.warning)

    def test_foreign_palette_is_remapped_and_transparency_survives(self):
        theirs = _palette()
        theirs[16] = (0, 0, 0)            # their transparent background
        theirs[40] = (200, 30, 30)        # a red the set palette lacks at index 40
        target = _palette(i200=(210, 25, 25))
        image = _image(theirs, [16, 16, 40, 40])
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "T.ILBM"
            result = write_image_as_ilbm(image, path, palette_override=target, embed_palette=False)
            written = parse_ilbm_file(path)
        self.assertIn("remapped", result.warning)
        self.assertFalse(_has_cmap(path.read_bytes()) if path.exists() else False)
        self.assertEqual(written.pixels[0], 16)               # background stays a hole
        self.assertEqual(target[written.pixels[2]], (210, 25, 25))


class RemapTests(unittest.TestCase):
    def test_equal_colours_keep_their_index(self):
        palette = _palette()
        pixels, worst = remap_indices_to_palette(bytes([5, 90, 200]), palette, palette)
        self.assertEqual(pixels, bytes([5, 90, 200]))
        self.assertEqual(worst, 0)

    def test_transparent_never_becomes_opaque(self):
        source = _palette(i16=(0, 0, 0))
        target = _palette(i16=(120, 120, 120), i17=(0, 0, 2))
        pixels, _worst = remap_indices_to_palette(bytes([16]), source, target)
        self.assertLessEqual(max(target[pixels[0]]), 8)       # still a hole

    def test_opaque_never_becomes_transparent(self):
        source = _palette(i77=(9, 9, 9))
        target = _palette(i16=(0, 0, 1))
        pixels, _worst = remap_indices_to_palette(bytes([77]), source, target)
        self.assertGreater(max(target[pixels[0]]), 8)

    def test_two_shades_stay_two_shades(self):
        source = _palette(i13=(106, 203, 0), i14=(47, 177, 0), i15=(1, 151, 0))
        target = _palette(i12=(0, 217, 81), i21=(96, 199, 146), i117=(57, 119, 87))
        pixels, _worst = remap_indices_to_palette(bytes([13, 14, 15]), source, target)
        self.assertEqual(len(set(pixels)), 3)

    def test_index_zero_key_is_never_a_target(self):
        source = _palette(i77=(250, 250, 10))
        pixels, _worst = remap_indices_to_palette(bytes([77]), source, _palette(i77=(0, 0, 200)))
        self.assertNotEqual(pixels[0], 0)


class SetAuditTests(unittest.TestCase):
    def test_audit_lists_indices_that_change_between_sets(self):
        same = _palette()
        other = _palette(i40=(200, 0, 0))
        self.assertEqual(palette_stability_report(bytes([1, 2, 3]), {"A": same, "B": other}), [])
        notes = palette_stability_report(bytes([1, 40]), {"A": same, "B": other})
        self.assertEqual(len(notes), 1)
        self.assertIn("B differs from A", notes[0])

    def test_new_sets_are_found_without_a_list(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for name, case in (("Set9", "PALETTE"), ("MySet", "palette")):
                directory = root / name / case
                directory.mkdir(parents=True)
                cmap = bytes(b for i in range(256) for b in (i, i, i))
                payload = b"ILBM" + b"CMAP" + struct.pack(">I", 768) + cmap
                (directory / "standard.pal").write_bytes(b"FORM" + struct.pack(">I", len(payload)) + payload)
            self.assertEqual(sorted(set_palettes_under(root)), ["MySet", "Set9"])


class TrackedTexturesTests(unittest.TestCase):
    def test_tracked_textures_embed_no_palette(self):
        try:
            listing = subprocess.run(["git", "ls-files", "-z"], cwd=REPO, capture_output=True, check=True)
        except (OSError, subprocess.CalledProcessError):
            self.skipTest("git is not available")
        # A texture deleted but not yet committed is still listed by git: nothing to check there.
        names = [n for n in listing.stdout.decode().split("\0")
                 if n.lower().endswith(".ilbm") and (REPO / n).is_file()]
        if not names:
            self.skipTest("no tracked ILBM")
        embedded = [n for n in names if _has_cmap((REPO / n).read_bytes()[:64])]
        self.assertEqual(embedded, [], "tracked textures must use the set palette, not carry one")


if __name__ == "__main__":
    unittest.main()
