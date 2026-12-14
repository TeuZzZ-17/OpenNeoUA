"""Pure Python building/faction reader regressions."""
import unittest
import tempfile
from pathlib import Path
from studio.formats.script_numbers import parse_bounded_int
from map_editor.core.building_defs import parse_building_text, load_building_files
from map_editor.core.vehicle_defs import parse_vehicle_text
from sector_editor.building_store import parse_building_records


class BuildingParserBoundsTests(unittest.TestCase):
    def test_strict_numeric_syntax(self):
        for bad in ('-1','65536','999999999999999999999','0oops','1.5','08','1_0','0b11','１２'):
            self.assertIsNone(parse_bounded_int(bad,0,65535))
        for value, expected in [('0',0),('010',8),('0x10',16),('+7',7),('65535',65535)]:
            self.assertEqual(parse_bounded_int(value,0,65535),expected)

    def test_invalid_selector_and_id_never_overwrite_slot_zero(self):
        text='new_building 4\nmodel = building\nsbact_act = 0\nsbact_vehicle = 3\nsbact_vehicle = -1\nsbact_act = -1\nsbact_vehicle = 4\nsbact_act = 999999999999999\nsbact_vehicle = 5\nend\n'
        self.assertEqual([m.vehicle for m in parse_building_text(text)[4].guns],[3])
        records={}; parse_building_records(text,'Buildings.cfg',records)
        self.assertEqual([m.vehicle for m in records[4].guns],[3])

    def test_last_value_and_scope_reset(self):
        text='new_building 4\nmodel = building\npower = 5\npower = 9\nsbact_act = 0\nsbact_vehicle = 3\nend\nmodify_building 4\nsbact_vehicle = 7\nend\n'
        b=parse_building_text(text)[4]
        self.assertEqual(b.power,9)
        self.assertEqual([m.vehicle for m in b.guns],[3])

    def test_faction_bounds(self):
        body='\nenable = 1\nenable = 07\nenable = 8\nenable = garbage\ndisable = -1\nend\n'
        self.assertEqual(parse_building_text('new_building 4'+body)[4].enabled_factions,{1,7})
        self.assertEqual(parse_vehicle_text('new_vehicle 4'+body)[4].enabled_factions,{1,7})

    def test_only_defined_guns_in_runtime_preview(self):
        text='new_building 4\nmodel = building\nsbact_act = 0\nsbact_vehicle = 3\nsbact_act = 1\nsbact_vehicle = 4\nsbact_act = 2\nsbact_vehicle = 5\nend\n'
        with tempfile.TemporaryDirectory() as folder:
            scripts=Path(folder)
            (scripts/'Startup.cfg').write_text('include Buildings.cfg\ninclude Vehicles.cfg\n')
            (scripts/'Buildings.cfg').write_text(text)
            (scripts/'Vehicles.cfg').write_text('new_vehicle 3\nmodel = plane\nend\nnew_vehicle 4\nmodel = gun\nend\n')
            b=load_building_files(scripts)[4]
            self.assertEqual([m.vehicle for m in b.guns],[4])
            self.assertEqual(b.gun_kinds,('flak',))
