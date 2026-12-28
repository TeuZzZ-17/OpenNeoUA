"""External sectors (.sector folders and sector .onua archives): format, Sector Editor import/export.

The data tests run on a temporary copy of Set3 and Scripts, so the real game data is never written.
"""

import os
import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

STUDIO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(STUDIO))

from studio_mcp import core  # noqa: E402
from studio.formats.sector_file import (  # noqa: E402
    SectorFileError, format_sector, parse_sec_type, parse_sector_text, read_sector,
)

try:
    REAL_DATA = core.data_root()
    HAVE_DATA = all((REAL_DATA / part).is_dir() for part in ("Sets/Set3", "Scripts"))
except core.McpToolError:
    HAVE_DATA = False

OWN_MODEL = "Models/Base/New/Ghorkov/Ghor_Flak"

SAMPLE = """; sample
begin_sector
    cells = G|G|G|G|CORE|G|G|G|G
    ground = 0
    map_symbol = 3
end
begin_piece G
    states = ground
end
begin_piece CORE
    states = core|core|core|ground
    destructible = 1
end
begin_model ground
    visual = ST_EMPTY.base
end
begin_model core
    visual = Ghor_Flak_Normal.BASE
    collision = GHORFLKN1_9a5d20.sklt
    shield = 40
    explosion = 49|0|0|100
end
"""


class FormatTests(unittest.TestCase):
    def test_original_paths(self):
        from studio.assets.original_copies import is_original_path
        self.assertTrue(is_original_path("Original/ST_CITY1.base"))
        self.assertTrue(is_original_path(r"original\Textures\Set3\CITY1.ILBM"))
        self.assertFalse(is_original_path("Textures/Set3/Original_Grass.ILBM"))
        self.assertFalse(is_original_path(""))

    def test_sec_type_values(self):
        self.assertEqual(parse_sec_type("50"), ("", 50))
        self.assertEqual(parse_sec_type("Data/Models/Sectors/A/A.sector"), ("Data/Models/Sectors/A/A.sector", 0))
        self.assertEqual(parse_sec_type("data/Models/Sectors/A/A.sector"), ("Data/Models/Sectors/A/A.sector", 0))
        for bad in ("Models/A.sector", "Data/../A.sector", "Data/A.txt", "300", "Data/Models/Sectors/A/A.sector|50"):
            with self.assertRaises(SectorFileError):
                parse_sec_type(bad)

    def test_parse_and_round_trip(self):
        sector = parse_sector_text(SAMPLE)
        self.assertEqual(len(sector.cells), 9)
        self.assertEqual(sector.piece("core").state(3), "ground")
        self.assertEqual(sector.model("core").explosions, ((49, 0, 0, 100),))
        self.assertIsNone(sector.model("ground").shield)
        again = parse_sector_text(format_sector(sector))
        self.assertEqual((again.cells, again.pieces, again.models), (sector.cells, sector.pieces, sector.models))
        self.assertIn("begin_effects", format_sector(sector))
        effects_text = SAMPLE.replace(
            "    explosion = 49|0|0|100\n",
            "    begin_effects\n        explosion = 49|0|0|100\n    end\n",
        )
        self.assertEqual(parse_sector_text(effects_text).model("core").explosions, ((49, 0, 0, 100),))

    def test_own_transitions_round_trip_and_rejections(self):
        text = SAMPLE.replace("    map_symbol = 3\n",
                              "    map_symbol = 3\n    slurp = 5|SG05H.BASE\n    slurp = 0x29 | SG05V.BASE\n")
        sector = parse_sector_text(text)
        self.assertEqual(sector.slurps, {5: "SG05H.BASE", 41: "SG05V.BASE"})
        self.assertEqual(parse_sector_text(format_sector(sector)).slurps, sector.slurps)
        for bad in ("72|SG05H.BASE", "5|SG05H.3ds", "5", "x|SG05H.BASE"):
            with self.subTest(bad), self.assertRaises(SectorFileError):
                parse_sector_text(SAMPLE.replace("map_symbol = 3", f"map_symbol = 3\n    slurp = {bad}"))
        from studio.formats.sector_file import parse_slurp_overrides, slurp_grounds
        self.assertEqual(parse_slurp_overrides("slurp 5 A.bas ; x\n# slurp 6 B.bas\nslurp 72 C.bas\nlego 1 D.bas"),
                         {5: "A.bas"})
        self.assertEqual((slurp_grounds(5), slurp_grounds(66)), ((0, 5), (5, 0)))

    def test_engine_rejections(self):
        broken = {
            "unknown key": SAMPLE.replace("map_symbol = 3", "colour = 3"),
            "unknown piece": SAMPLE.replace("G|CORE|G", "G|NOPE|G"),
            "unknown model": SAMPLE.replace("core|core|core|ground", "core|core|nope|ground"),
            "two states": SAMPLE.replace("core|core|core|ground", "core|ground"),
            "duplicate": SAMPLE + "begin_piece G\n    states = ground\nend\n",
            "ground range": SAMPLE.replace("ground = 0", "ground = 9"),
            "unclosed": SAMPLE + "begin_model x\n    visual = y\n",
        }
        for label, text in broken.items():
            with self.subTest(label), self.assertRaises(SectorFileError):
                parse_sector_text(text)

    def test_transition_explosions_follow_the_engine(self):
        from entity_designer import destruction_fx as fx
        from sector_editor.transition_fx import effect_position, required_vps, transition_simulation
        catalog = {7: fx.legacy_vehicle_from_text(7, "new_vehicle 7\nvp_dead = 30\nvp_megadeth = 31\nmass = 50\nend")}
        self.assertEqual(effect_position((7, 10, 20, 250)), (10.0, -250.0, -20.0))
        self.assertIsNone(transition_simulation([(), ()], catalog))
        simulation = transition_simulation([((7, 0, 0, 200),)], catalog)
        self.assertGreater(simulation.duration, 0)
        self.assertEqual(required_vps(simulation), {30, 31})
        start = simulation.items_at(1.0)[0]
        self.assertEqual((start.vp, round(start.position[1])), (30, -200))
        missing = transition_simulation([((99, 0, 0, 0),)], catalog)
        self.assertTrue(any("99" in note for note in missing.notes))

    def test_with_map_icons_changes_only_icon_lines(self):
        from studio.formats.sector_file import with_map_icons
        text = SAMPLE.replace("    shield = 40\n", "    shield = 40\n    map_icon = Map_Icons/old.svg\n")
        updated = with_map_icons(text, ("s0.svg", "s1.svg"), {"CORE": ("a.svg", "b.svg", "c.svg"), "nope": ("x.svg",)})
        sector = parse_sector_text(updated)
        self.assertEqual(sector.map_icon, ("s0.svg", "s1.svg"))
        self.assertEqual(sector.model("core").map_icon, ("a.svg", "b.svg", "c.svg"))
        self.assertEqual(sector.model("ground").map_icon, ())
        self.assertEqual(updated.count("map_icon"), 2)
        self.assertEqual([line for line in updated.splitlines() if "map_icon" not in line], SAMPLE.splitlines())
        effects = SAMPLE.replace("    explosion = 49|0|0|100\n",
                                 "    begin_effects\n        explosion = 49|0|0|100\n    end\n")
        updated = with_map_icons(effects.replace("\n", "\r\n"), (), {"core": ("a.svg",)})
        self.assertIn("    map_icon = a.svg\r\n    begin_effects", updated)
        self.assertEqual(parse_sector_text(updated).model("core").map_icon, ("a.svg",))

    def test_names_may_repeat_between_models_and_pieces(self):
        text = SAMPLE.replace("begin_model core", "begin_model CORE")
        self.assertIsNotNone(parse_sector_text(text).model("core"))


def test_sector_visual_choices_follow_cell_states_and_exact_paths(tmp_path, monkeypatch):
    from types import SimpleNamespace

    from map_editor import bootstrap
    from studio.assets import catalog

    folder = tmp_path / "Models" / "Sectors" / "Post"
    folder.mkdir(parents=True)
    ground = folder / "ground" / "post.BASE"
    intact = tmp_path / "Models" / "Shared" / "post.BASE"
    for path in (ground, intact):
        path.parent.mkdir()
        path.touch()
    sector_file = folder / "post.sector"
    sector_file.write_text(SAMPLE.replace("ST_EMPTY.base", "GROUND/post.base")
                           .replace("Ghor_Flak_Normal.BASE", "data/models/shared/POST.base")
                           .replace("core|core|core|ground", "core|vp|named|ground")
                           + "begin_model vp\nvisual = 0\nend\n"
                             "begin_model named\nvisual = elsewhere/ARCHIVE.BASE\nend\n",
                           encoding="utf-8")
    archive = tmp_path / "Set.BAS"
    set_model = SimpleNamespace(base="Archive.BASE")
    sdf = SimpleNamespace(models=[set_model], sectors={}, buildings=[])
    assets = SimpleNamespace(
        sdf=sdf, setbas_path=archive, visual_proto_names=("VP.BASE",),
        _key=str.casefold, _loose_families={},
        base_object=lambda name, *, set_only: object() if set_only else None,
    )
    monkeypatch.setenv("NME_GAME_DATA", str(tmp_path))
    monkeypatch.setattr(bootstrap, "_installation", None)
    monkeypatch.setattr(catalog, "set_assets", lambda number: assets)
    building = catalog.GameObject("building", 1, tmp_path / "Buildings.cfg",
                                  {"sec_type": "Data/Models/Sectors/Post/post.sector"})

    choices = {choice.label: choice for choice in catalog.visual_choices(building, 1)}
    assert choices["Sector slot 1 — Intact"].path == ground
    assert choices["Sector slot 5 — Intact"].path == intact
    assert choices["Sector slot 5 — Damaged"].base_name == "VP.BASE"
    assert choices["Sector slot 5 — Heavy"].base_name == "Archive.BASE"
    assert choices["Sector slot 5 — Flat"].path == ground
    intact.unlink()
    assert catalog.visual_choices(building, 1) == []


@unittest.skipUnless(HAVE_DATA, "game data with Set3 and Scripts not found")
class SectorEditorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.saved_env = {key: os.environ.get(key) for key in ("ONUA_DATA", "NME_GAME_DATA")}
        cls.root = Path(tempfile.mkdtemp(prefix="onua-sector-test-"))
        cls.data = cls.root / "Data"
        for part in ("Sets/Set3", "Scripts"):
            shutil.copytree(REAL_DATA / part, cls.data / part)
        (cls.data / "Models" / "Sectors").mkdir(parents=True)
        os.environ["ONUA_DATA"] = os.environ["NME_GAME_DATA"] = str(cls.data)
        from studio_mcp import sets
        sets._prepare()

    @classmethod
    def tearDownClass(cls):
        for key, value in cls.saved_env.items():
            if value is None:
                os.environ.pop(key, None)
            else:
                os.environ[key] = value
        shutil.rmtree(cls.root, ignore_errors=True)

    def doc(self):
        from sector_editor.document import SetDocument
        return SetDocument.open(self.data / "Sets" / "Set3")

    def own_sector(self, name):
        folder = self.data / "Models" / "Sectors" / name
        folder.mkdir()
        for file in ("Ghor_Flak_Normal.BASE", "GHORFLKN1_9a5d20.sklt"):
            shutil.copy2(REAL_DATA / OWN_MODEL / file, folder / file)
        (folder / f"{name}.sector").write_text(SAMPLE, encoding="utf-8")
        return folder

    def test_vanilla_sector_exports_names_only(self):
        doc = self.doc()
        target = self.data / "Models" / "Sectors" / "City5"
        path = doc.export_external_sector(5, target)
        self.assertEqual(sorted(p.name for p in target.iterdir()), ["City5.sector", "Original"])
        sector = read_sector(path)
        # Set models travel as local copies in Original/: BASE, skeletons and set textures.
        copies = {p.relative_to(target / "Original").as_posix().casefold()
                  for p in (target / "Original").rglob("*") if p.is_file()}
        for model in sector.models:
            if model.visual.casefold().endswith(".base"):
                self.assertIn(model.visual.casefold(), copies)
            self.assertIn(model.collision.replace("\\", "/").casefold(), copies)
        self.assertTrue(any(name.startswith("textures/set3/") for name in copies))
        # The archive of the same sector carries our files only.
        from studio.exchange.onua_archive import write_sector_onua
        names = write_sector_onua(target, self.root / "City5.onua")
        self.assertEqual(names, ["City5.sector"])
        original = doc.sdf.sectors[5]
        self.assertEqual(len(sector.cells), len(original.subsects))
        self.assertTrue(all(not m.visual.casefold().endswith(".base") or
                            doc.assets._by_name.get(doc.assets._key(m.visual)) for m in sector.models))
        # Imported back, it rebuilds the same cells from the set's own rows.
        slot = doc.import_external_sector(target)
        self.assertNotEqual(slot, 5)
        self.assertEqual(doc.sdf.sectors[slot].subsects, original.subsects)
        self.assertEqual(doc.external_own, set())
        # Edited with a changed shield, then wiped: the helper rows never reach SET.SDF.
        before = doc.sdf.path.read_bytes()
        doc.wipe_sectors([slot])          # the first copy uses only set rows: a normal sector
        changed = re.sub(r"    shield = \d+", "    shield = 99", path.read_text(encoding="utf-8"), count=1)
        (target / "City5.sector").write_text(changed, encoding="utf-8")
        slot = doc.import_external_sector(target)
        self.assertTrue(doc.external_models)
        doc.wipe_sectors([slot])
        doc.save()
        self.assertEqual(doc.sdf.path.read_bytes(), before)

    def test_own_models_round_trip_and_save_guard(self):
        from studio.exchange.onua_archive import import_sector_onua, is_sector_archive
        doc = self.doc()
        sdf_before = doc.sdf.path.read_bytes()
        slot = doc.import_external_sector(self.own_sector("Flak_Post"))
        self.assertTrue(doc.external_own)
        self.assertEqual(doc.resource_issues(), [])
        with self.assertRaises(ValueError):
            doc.save()

        copy = self.data / "Models" / "Sectors" / "Flak_Post_Copy"
        doc.export_external_sector(slot, copy)
        names = {p.name.casefold() for p in copy.iterdir()}
        self.assertTrue({"flak_post_copy.sector", "ghor_flak_normal.base", "ghorflkn1_9a5d20.sklt"} <= names)
        exported = read_sector(copy / "Flak_Post_Copy.sector")
        core_model = next(m for m in exported.models if m.visual.casefold() == "ghor_flak_normal.base")
        self.assertEqual((core_model.shield, core_model.explosions), (40, ((49, 0, 0, 100),)))
        ground = next(m for m in exported.models if m is not core_model)
        self.assertEqual(ground.visual.casefold(), "st_empty.base")   # SET model: name only

        archive = self.root / "Flak_Post.onua"
        doc.export_external_sector(slot, archive)
        self.assertTrue(is_sector_archive(archive))
        unpacked = import_sector_onua(archive, self.root / "unpacked")
        self.assertEqual(read_sector(unpacked).cells, exported.cells)

        doc.wipe_sectors([slot])
        doc.save()
        self.assertEqual(doc.sdf.path.read_bytes(), sdf_before)

    def test_map_icons_generate_export_and_reimport(self):
        from PySide6.QtWidgets import QApplication
        from sector_editor.visual_aids import map_zoom_image
        QApplication.instance() or QApplication([])
        doc = self.doc()
        slot = doc.import_external_sector(self.own_sector("Icon_Post"))
        self.assertGreater(doc.generate_map_icons(slot), 0)
        own = next(iter(doc.external_own))
        self.assertEqual(len(doc.map_icons[("model", own)]), 3)
        # The small test turret vanishes at 4/8 px per sector: load the sector icon by hand.
        doc.set_map_icon("sector", slot, doc.map_icons[("model", own)][:2])
        self.assertEqual(len(doc.map_icons[("sector", slot)]), 2)
        for zoom, size in enumerate((4, 8, 12, 24, 48)):
            image = map_zoom_image(doc, slot, 0, zoom)
            self.assertEqual((image.width(), image.height()), (size, size))
        target = self.data / "Models" / "Sectors" / "Icon_Post_Out"
        doc.export_external_sector(slot, target)
        exported = read_sector(target / "Icon_Post_Out.sector")
        self.assertEqual(len(exported.map_icon), 2)
        icons = [m.map_icon for m in exported.models if m.map_icon]
        self.assertEqual([len(i) for i in icons], [3])
        self.assertTrue(all(f.startswith("Map_Icons/") and f.endswith(".svg") for f in (*exported.map_icon, *icons[0])))
        self.assertTrue(all((target / f).is_file() for f in (*exported.map_icon, *icons[0])))
        again = self.doc()
        slot = again.import_external_sector(target)
        self.assertIn(("sector", slot), again.map_icons)
        self.assertTrue(any(key[0] == "model" for key in again.map_icons))

    def test_mcp_sector_map_icons_updates_the_file_in_place(self):
        from studio_mcp import sets
        folder = self.own_sector("Icon_File")
        path = folder / "Icon_File.sector"
        sdf = sets.open_document("set3").sdf.path
        before = sdf.read_bytes()
        result = sets.run("set3", [{"op": "sector_map_icons", "source": "Data/Models/Sectors/Icon_File"}])
        self.assertEqual(result["results"][0]["sector_file"], "Data/Models/Sectors/Icon_File/Icon_File.sector")
        text = path.read_text(encoding="utf-8")
        self.assertEqual([line for line in text.splitlines() if "map_icon" not in line], SAMPLE.splitlines())
        sector = read_sector(path)
        self.assertEqual(len(sector.model("core").map_icon), 3)
        self.assertTrue(all((folder / f).is_file() for f in sector.model("core").map_icon))
        self.assertEqual(sector.model("ground").map_icon, ())      # SET model: vanilla map symbol
        files = sorted(p.name for p in (folder / "Map_Icons").iterdir())
        sets.run("set3", [{"op": "sector_map_icons", "source": "Data/Models/Sectors/Icon_File/Icon_File.sector"}])
        self.assertEqual(path.read_text(encoding="utf-8"), text)
        self.assertEqual(sorted(p.name for p in (folder / "Map_Icons").iterdir()), files)
        self.assertEqual(sdf.read_bytes(), before)

    def test_mcp_edit_flow_leaves_the_set_unchanged(self):
        from studio_mcp import sets
        self.own_sector("Mcp_Post")
        sdf = sets.open_document("set3").sdf.path
        before = sdf.read_bytes()
        steps = [{"op": "import_external_sector", "source": "Data/Models/Sectors/Mcp_Post", "save_as": "s"},
                 {"op": "shift_state", "sector": {"named": "s"}, "cells": [0], "state": 3}]
        with self.assertRaises(core.McpToolError):        # own models still used: nothing is written
            sets.run("set3", steps)
        self.assertEqual(sdf.read_bytes(), before)
        result = sets.run("set3", steps + [
            {"op": "export_external_sector", "sector": {"named": "s"}, "name": "Mcp_Post_V2", "archive": True},
            {"op": "wipe_sectors", "sectors": [{"named": "s"}]}])
        self.assertEqual(result["results"][2]["sector_file"], "Data/Models/Sectors/Mcp_Post_V2/Mcp_Post_V2.sector")
        self.assertTrue((self.data / "Models" / "Sectors" / "Mcp_Post_V2.onua").is_file())
        self.assertEqual(sdf.read_bytes(), before)
        sets.undo("set3")
        self.assertEqual(sdf.read_bytes(), before)

    def test_export_carries_the_set_transitions_of_its_ground(self):
        with tempfile.TemporaryDirectory(dir=core.work_dir(), prefix="test_slurp_") as staging:
            core.export_model(core.resolve_source("set3:S05H"), staging, "TSL05H", "T05H")
            for file in Path(staging).iterdir():
                if file.is_file():
                    shutil.copy2(file, self.data / "Sets" / "Set3" / "OBJECTS" / file.name)
        override = next((self.data / "Sets" / "Set3").rglob("override.lst"))
        kept = [line for line in override.read_text(encoding="cp1252").splitlines()
                if not line.split() or line.split()[0].casefold() != "slurp"]
        override.write_text("\n".join(kept + ["slurp 5 TSL05H.BASE"]) + "\n", encoding="cp1252")
        doc = self.doc()
        number = next(n for n, s in sorted(doc.sdf.sectors.items()) if s.ground == 0 and n)
        other = next(n for n, s in sorted(doc.sdf.sectors.items()) if s.ground in (1, 2))
        self.assertEqual(doc.external_sector(other)[0].slurps, {})
        target = self.data / "Models" / "Sectors" / "Slurp_Check"
        sector = read_sector(doc.export_external_sector(number, target))
        self.assertEqual(sector.slurps, {5: "TSL05H.BASE"})
        copies = {p.relative_to(target / "Original").as_posix().casefold()
                  for p in (target / "Original").rglob("*") if p.is_file()}
        self.assertIn("tsl05h.base", copies)
        self.assertTrue(any(name.startswith("textures/set3/") for name in copies))

    def test_texture_sets_detection_and_auto_ground_export(self):
        from sector_editor.document import AUTO, sector_texture_sets
        folder = self.data / "Models" / "Sectors" / "Tex_Set_Check"
        folder.mkdir()
        (folder / "Textures" / "Set3").mkdir(parents=True)
        (folder / "Textures" / "Set3" / "SAMPLE.ILBM").write_bytes(b"FORM")
        (folder / "Tex_Set_Check.sector").write_text(SAMPLE, encoding="utf-8")
        self.assertEqual(sector_texture_sets(folder / "Tex_Set_Check.sector"), {3})
        (folder / "Textures" / "Set4").mkdir(parents=True)
        (folder / "Textures" / "Set4" / "SAMPLE.ILBM").write_bytes(b"FORM")
        self.assertEqual(sector_texture_sets(folder), {3, 4})

        doc = self.doc()
        doc.set_sector_fields([5], ground=AUTO)
        self.assertGreaterEqual(doc.sdf.sectors[5].ground, 0)
        doc.sdf.sectors[5] = doc.sdf.sectors[5].__class__(
            5, doc.sdf.sectors[5].kind, AUTO, doc.sdf.sectors[5].symbol,
            doc.sdf.sectors[5].subsects, doc.sdf.sectors[5].comment)
        sec_file, _ = doc.external_sector(5)
        self.assertGreaterEqual(sec_file.ground, 0)


if __name__ == "__main__":
    unittest.main()
