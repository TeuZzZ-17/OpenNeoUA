from __future__ import annotations

import json
import os
from pathlib import Path
import struct
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication

from studio.workbench.window import AssemblyWindow
from studio.assets.family import load_asset_family
from studio.exchange.portable import MANIFEST_NAME
from studio.exchange.portable import AssetFamilyPackageError
from studio.assets.family import PackageEntry, validate_family_package, write_package_manifest
from studio.exchange.portable import package_relative_path
from studio.formats.setbas import SetBasArchive, SetBasResource
from studio.formats.sklt import create_minimal_sklt_model, save_sklt_with_poo2_pol2_structure


def _chunk(tag: bytes, payload: bytes) -> bytes:
    encoded = tag + struct.pack(">I", len(payload)) + payload
    return encoded + (b"\0" if len(payload) & 1 else b"")


def _form(form_type: bytes, children: bytes) -> bytes:
    return _chunk(b"FORM", form_type + children)


def _base_bytes(texture_name: bytes = b"Texture:STATIC.ILB") -> bytes:
    atts = struct.pack(">hBBBB", 0, 1, 2, 3, 0)
    olpl = struct.pack(">hBBBBBB", 3, 0, 0, 255, 0, 0, 255)
    texture = _form(
        b"OBJT",
        _chunk(b"CLID", b"ilbm.class\0")
        + _form(
            b"CIBO",
            _chunk(b"NAM2", texture_name + b"\0")
            + _chunk(b"OTL2", bytes((0, 0, 255, 0, 0, 255)))))
    area = _form(
        b"AREA",
        _chunk(
            b"STRC",
            struct.pack(">hHHBBBB", 1, 0, 0x08, 0, 255, 0, 0))
        + texture)
    amesh = _form(
        b"AMSH", area + _chunk(b"ATTS", atts) + _chunk(b"OLPL", olpl))
    material = _form(
        b"OBJT", _chunk(b"CLID", b"amesh.class\0") + amesh)
    skeleton = _form(
        b"OBJT",
        _chunk(b"CLID", b"sklt.class\0")
        + _form(b"SKLC", _chunk(b"NAME", b"Skeleton:TEST.SKLT\0")))
    transform = bytearray(62)
    struct.pack_into(">ii", transform, 54, 1400, 255)
    base = _form(
        b"BASE",
        _form(b"ROOT", _chunk(b"NAME", b"TEST\0"))
        + _chunk(b"STRC", bytes(transform)) + skeleton
        + _form(b"ADES", material))
    return _form(
        b"MC2 ", _form(
            b"OBJT", _chunk(b"CLID", b"base.class\0") + base))


def _vbmp(width: int, height: int, pixels: bytes) -> bytes:
    return _form(
        b"VBMP",
        _chunk(b"HEAD", struct.pack(">HHH", width, height, 0))
        + _chunk(b"BODY", pixels))


def _palette_bytes() -> bytes:
    cmap = bytes(channel for index in range(256)
                 for channel in (index, index, index))
    return _form(b"ILBM", _chunk(b"CMAP", cmap))


def _shader_bytes() -> bytes:
    data = bytearray(bytes(range(256)) * 256)
    for shade in range(256):
        data[shade * 256] = 0
    data[6] = 0
    data[255 * 256:] = bytes(256)
    return _vbmp(256, 256, bytes(data))


def _tracy_bytes() -> bytes:
    data = bytearray()
    for background in range(256):
        data.extend(bytes((background,)) * 256)
    for source in (8, 10, 11, 12, 14, 15):
        for background in range(256):
            data[background * 256 + source] = source
    for background in range(256):
        data[background * 256] = 0 if background == 13 else background
    for source in range(256):
        data[13 * 256 + source] = source
    for (background, source), output in {
        (31, 220): 212,
        (220, 31): 200,
        (13, 255): 255,
        (255, 13): 177,
        (156, 185): 54,
        (159, 185): 106,
        (0, 156): 223,
        (0, 159): 255,
        (223, 159): 207,
        (255, 156): 191,
    }.items():
        data[background * 256 + source] = output
    return _vbmp(256, 256, bytes(data))


def _make_package(root: Path):
    (root / "Skeleton").mkdir(parents=True)
    (root / "Texture").mkdir(parents=True)
    (root / "PALETTE").mkdir(parents=True)
    (root / "REMAP").mkdir(parents=True)
    base = root / "TEST.BASE"
    base.write_bytes(_base_bytes())
    model = create_minimal_sklt_model()
    save_sklt_with_poo2_pol2_structure(
        model,
        [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0),
         (0.0, 1.0, 0.0)],
        [[0, 1, 2]], root / "Skeleton" / "TEST.SKLT")
    (root / "Texture" / "STATIC.ILB").write_bytes(
        _vbmp(1, 1, b"\x08"))
    (root / "PALETTE" / "STANDARD.PAL").write_bytes(_palette_bytes())
    (root / "REMAP" / "SHADERMP.ILB").write_bytes(_shader_bytes())
    (root / "REMAP" / "TRACYRMP.ILB").write_bytes(_tracy_bytes())
    family = load_asset_family(base, isolated_root=root)
    entries = [
        PackageEntry(
            "TEST.BASE", "base.class", "fixture", "TEST.BASE",
            "entry point"),
        PackageEntry(
            "Skeleton:TEST.SKLT", "sklt.class", "fixture",
            "Skeleton/TEST.SKLT", "OBJT sklt.class NAME"),
        PackageEntry(
            "Texture:STATIC.ILB", "ilbm.class", "fixture",
            "Texture/STATIC.ILB", "ADES texture"),
        PackageEntry(
            "SET palette", "palette.class", "fixture",
            "PALETTE/STANDARD.PAL", "Retail indexed palette"),
        PackageEntry(
            "SHADERMP", "shadermap.class", "fixture",
            "REMAP/SHADERMP.ILB", "Retail shade lookup"),
        PackageEntry(
            "TRACYRMP", "tracymap.class", "fixture",
            "REMAP/TRACYRMP.ILB", "Retail transparency lookup"),
    ]
    write_package_manifest(root, base, family, entries)
    return family


def _make_package_with_ilbm_texture(root: Path):
    """Like _make_package, but the texture is a real .ILBM reference: the
    only extension the engine-order resolver (and its active-set lookup)
    actually applies to (see family._applies_external_texture_order)."""

    (root / "Skeleton").mkdir(parents=True)
    (root / "PALETTE").mkdir(parents=True)
    (root / "REMAP").mkdir(parents=True)
    base = root / "TEST.BASE"
    base.write_bytes(_base_bytes(b"HUBI.ILBM"))
    model = create_minimal_sklt_model()
    save_sklt_with_poo2_pol2_structure(
        model,
        [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0),
         (0.0, 1.0, 0.0)],
        [[0, 1, 2]], root / "Skeleton" / "TEST.SKLT")
    (root / "HUBI.ILBM").write_bytes(_vbmp(1, 1, b"\x08"))
    (root / "PALETTE" / "STANDARD.PAL").write_bytes(_palette_bytes())
    (root / "REMAP" / "SHADERMP.ILB").write_bytes(_shader_bytes())
    (root / "REMAP" / "TRACYRMP.ILB").write_bytes(_tracy_bytes())
    family = load_asset_family(base, isolated_root=root)
    entries = [
        PackageEntry(
            "TEST.BASE", "base.class", "fixture", "TEST.BASE",
            "entry point"),
        PackageEntry(
            "Skeleton:TEST.SKLT", "sklt.class", "fixture",
            "Skeleton/TEST.SKLT", "OBJT sklt.class NAME"),
        PackageEntry(
            "HUBI.ILBM", "ilbm.class", "fixture",
            "HUBI.ILBM", "ADES texture"),
        PackageEntry(
            "SET palette", "palette.class", "fixture",
            "PALETTE/STANDARD.PAL", "Retail indexed palette"),
        PackageEntry(
            "SHADERMP", "shadermap.class", "fixture",
            "REMAP/SHADERMP.ILB", "Retail shade lookup"),
        PackageEntry(
            "TRACYRMP", "tracymap.class", "fixture",
            "REMAP/TRACYRMP.ILB", "Retail transparency lookup"),
    ]
    write_package_manifest(root, base, family, entries)
    return family


class CompleteAssetFamilyPackageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])

    def test_logical_paths_preserve_case_aliases_and_reject_traversal(self):
        self.assertEqual(
            package_relative_path(
                "Skeleton:Mixed/Ship.SKL", default_name="MODEL.SKLT",
                extensions=(".SKLT", ".SKL")),
            Path("Skeleton/Mixed/Ship.SKL"))
        with self.assertRaises(AssetFamilyPackageError):
            package_relative_path(
                "../escape.SKLT", default_name="MODEL.SKLT",
                extensions=(".SKLT", ".SKL"))

    def test_manifest_hashes_and_isolated_semantic_reload(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "package"
            root.mkdir()
            _make_package(root)

            validation = validate_family_package(root)

            self.assertTrue(validation.valid, validation.errors)
            self.assertIsNotNone(validation.family.root_object.skeleton)
            self.assertEqual(
                validation.family.root_object.base_object.transform.vis_limit,
                1400)
            manifest = json.loads(
                (root / MANIFEST_NAME).read_text(encoding="utf-8"))
            self.assertTrue(manifest["semantic_sha256"])
            self.assertEqual(len(manifest["entries"]), 6)
            self.assertTrue(all(
                entry["sha256"] for entry in manifest["entries"]))

    def test_tamper_and_sibling_dependency_are_not_accepted(self):
        with tempfile.TemporaryDirectory() as tmp:
            parent = Path(tmp)
            root = parent / "package"
            root.mkdir()
            _make_package(root)
            # A sibling with the same basename must never rescue a missing
            # package-local dependency during isolated validation.
            sibling = parent / "poison"
            sibling.mkdir()
            (sibling / "TEST.SKLT").write_bytes(b"not a skeleton")
            (root / "Skeleton" / "TEST.SKLT").unlink()

            validation = validate_family_package(root)

            self.assertFalse(validation.valid)
            self.assertTrue(any(
                "missing exported file" in error
                for error in validation.errors))

    def test_manifest_must_hash_and_identify_the_entry_base(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "package"
            root.mkdir()
            _make_package(root)
            manifest_path = root / MANIFEST_NAME
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
            manifest["entries"] = [
                item for item in manifest["entries"]
                if item["asset_class"] != "base.class"]
            manifest_path.write_text(
                json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

            validation = validate_family_package(root)

            self.assertFalse(validation.valid)
            self.assertTrue(any(
                "exactly one exported base.class" in error
                for error in validation.errors))

    def test_window_export_builds_the_validated_portable_layout(self):
        with tempfile.TemporaryDirectory() as tmp:
            parent = Path(tmp)
            source = parent / "source"
            source.mkdir()
            family = _make_package(source)
            source_bytes = (source / "TEST.BASE").read_bytes()
            output = parent / "exported"
            window = AssemblyWindow()
            try:
                window._set_family(family)
                with patch.object(window, "_notify"), \
                        patch("studio.workbench.window.QMessageBox.critical") as critical:
                    exported = window._write_model_files(
                        "root", family, family.root_object,
                        output / "Skeleton" / "TEST.SKLT",
                        output / "TEST.BASE", ask_replace=False)
                self.assertTrue(exported)
                critical.assert_not_called()
                # The manifest is a staging/verification aid only and is never
                # left inside an exported asset family folder.
                self.assertFalse((output / MANIFEST_NAME).exists())
                committed = load_asset_family(
                    window._last_export_base_target, isolated_root=output)
                self.assertIsNotNone(committed.root_object)
                self.assertEqual(
                    [dep.status for dep in committed.dependencies
                     if dep.status in ("missing", "ambiguous", "failed_load")],
                    [])
                self.assertEqual(
                    (source / "TEST.BASE").read_bytes(), source_bytes)
            finally:
                window.close()

    def test_window_export_places_textures_under_active_set_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            parent = Path(tmp)
            source = parent / "source"
            source.mkdir()
            family = _make_package_with_ilbm_texture(source)
            family.active_set_number = 3
            output = parent / "exported"
            window = AssemblyWindow()
            try:
                window._set_family(family)
                with patch.object(window, "_notify"), \
                        patch("studio.workbench.window.QMessageBox.critical") as critical:
                    exported = window._write_model_files(
                        "root", family, family.root_object,
                        output / "Skeleton" / "TEST.SKLT",
                        output / "TEST.BASE", ask_replace=False)
                self.assertTrue(exported, critical.call_args_list)
                critical.assert_not_called()
                texture_files = list(
                    (output / "Textures" / "Set3").glob("*.ILBM"))
                self.assertEqual(len(texture_files), 1)
                self.assertFalse((output / "HUBI.ILBM").exists())
                committed = load_asset_family(
                    window._last_export_base_target, isolated_root=output,
                    active_set=3)
                self.assertEqual(
                    [dep.status for dep in committed.dependencies
                     if dep.status in ("missing", "ambiguous", "failed_load")],
                    [])
            finally:
                window.close()

    def test_export_with_installed_set_omits_shared_files_but_keeps_custom_texture(self):
        with tempfile.TemporaryDirectory() as tmp:
            parent = Path(tmp)
            source = parent / "source"
            _make_package_with_ilbm_texture(source)
            set_root = parent / "Set1"
            for path in (*source.glob("PALETTE/*"), *source.glob("REMAP/*")):
                target = set_root / path.relative_to(source)
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(path.read_bytes())
            pixels = _vbmp(1, 1, b"\x08")
            resource = SetBasResource(
                0, "ilbm.class", "HUBI.ILBM", 0, payload_size=len(pixels),
                payload_source="inline")
            provider = SetBasArchive(
                set_root / "Objects" / "SET.BAS", pixels, [resource],
                _by_name={"hubi.ilbm": [resource]})
            window = AssemblyWindow()
            try:
                for label, pixel in (("shared", b"\x08"), ("custom", b"\x0a")):
                    with self.subTest(label=label):
                        (source / "HUBI.ILBM").write_bytes(_vbmp(1, 1, pixel))
                        family = load_asset_family(source / "TEST.BASE", setbas=provider)
                        window._set_family(family)
                        output = parent / label
                        with patch.object(window, "_notify"), \
                                patch("studio.workbench.window.QMessageBox.critical") as critical:
                            exported = window._write_model_files(
                                "root", family, family.root_object,
                                output / "TEST.SKLT", output / "TEST.BASE",
                                ask_replace=False, use_installed_set=True)
                        self.assertTrue(exported, critical.call_args_list)
                        self.assertFalse((output / "PALETTE").exists())
                        self.assertFalse((output / "REMAP").exists())
                        self.assertEqual(
                            (output / "Textures" / "Set1" / "HUBI.ILBM").is_file(),
                            label == "custom")
                        reloaded = load_asset_family(
                            window._last_export_base_target, setbas=provider,
                            search_parent=False)
                        self.assertEqual(reloaded.textures["HUBI.ILBM"].pixels, pixel)
            finally:
                window.close()

    def test_window_export_normalizes_edited_geometry_to_sklt_storage(self):
        with tempfile.TemporaryDirectory() as tmp:
            parent = Path(tmp)
            source = parent / "source"
            source.mkdir()
            family = _make_package(source)
            obj = family.root_object
            obj.skeleton.points[0] = (
                0.123456789, -0.987654321, 0.333333333)
            output = parent / "edited"
            window = AssemblyWindow()
            try:
                window._set_family(family)
                with patch.object(window, "_notify"), \
                        patch("studio.workbench.window.QMessageBox.critical") as critical:
                    exported = window._write_model_files(
                        "root", family, obj,
                        output / "Skeleton" / "TEST.SKLT",
                        output / "TEST.BASE", ask_replace=False)
                self.assertTrue(exported)
                critical.assert_not_called()
                self.assertFalse((output / MANIFEST_NAME).exists())
                committed = load_asset_family(
                    window._last_export_base_target, isolated_root=output)
                self.assertIsNotNone(committed.root_object)
                self.assertAlmostEqual(
                    committed.root_object.skeleton.points[0][0],
                    0.123456789, places=6)
            finally:
                window.close()
                window.deleteLater()

    def test_window_export_final_reload_failure_restores_previous_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            parent = Path(tmp)
            source = parent / "source"
            source.mkdir()
            family = _make_package(source)
            output = parent / "exported"
            output.mkdir()
            previous_base = output / "TEST.BASE"
            previous_base.write_bytes(b"previous user BASE")
            real_load = load_asset_family

            def fail_destination(base_target, **kwargs):
                # Simulate a final destination whose committed family cannot be
                # reopened: the exporter must roll back every written file.
                # The export names its BASE with a fresh code inside the folder.
                if Path(base_target).resolve().parent == output.resolve():
                    return SimpleNamespace(root_object=None, dependencies=())
                return real_load(base_target, **kwargs)

            window = AssemblyWindow()
            try:
                window._set_family(family)
                with patch.object(window, "_notify"), patch(
                        "studio.workbench.window.QMessageBox.critical") as critical, \
                        patch(
                            "studio.workbench.window_model_io.load_asset_family",
                            side_effect=fail_destination):
                    exported = window._write_model_files(
                        "root", family, family.root_object,
                        output / "Skeleton" / "TEST.SKLT",
                        previous_base, ask_replace=False)
                self.assertFalse(exported)
                critical.assert_called_once()
                self.assertEqual(
                    previous_base.read_bytes(), b"previous user BASE")
                self.assertEqual(
                    sorted(path.relative_to(output).as_posix()
                           for path in output.rglob("*") if path.is_file()),
                    ["TEST.BASE"])
            finally:
                window.close()
                window.deleteLater()


if __name__ == "__main__":
    unittest.main()
