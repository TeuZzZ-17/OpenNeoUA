import math
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from entity_designer.script_model import (
    OPENNEOUA, find_script_blocks, import_collision_block,
)
from studio_mcp import core
from studio_mcp.server import _sphere_script_patch, studio_set_collision_spheres


class CollisionSphereMcpTests(unittest.TestCase):
    def test_replaces_only_requested_weapon_collision_and_round_trips(self):
        text = ("new_weapon 1\n    radius = 4\n    collision_shape = a.collision\n"
                "    collision_shape = b.collision\n    coll_num = 1\n"
                "    coll_act = 0\n    coll_xyz = 0|0|0\n    coll_radius = 1\n"
                "    energy = 12\nend\nnew_weapon 2\n    collision_shape = keep\nend\n")
        spheres = [{"x": 1, "y": -2, "z": 3, "radius": 4},
                   {"x": 0, "y": 0, "z": -5, "radius": 2}]
        result = _sphere_script_patch(text, "weapon", 1, spheres)
        block = find_script_blocks(result)[0]
        _, loaded, warnings = import_collision_block(result, block, OPENNEOUA)
        self.assertFalse(warnings)
        self.assertEqual([(s.x, s.y, s.z, s.radius) for s in loaded],
                         [(1, -2, 3, 4), (0, 0, -5, 2)])
        self.assertEqual(result.count("collision_shape"), 1)
        self.assertIn("collision_shape = keep", result)
        self.assertIn("energy = 12", result)
        self.assertEqual(result, _sphere_script_patch(result, "weapon", 1, spheres))

    def test_rejects_invalid_spheres(self):
        text = "new_weapon 1\nend\n"
        for radius in (0, -1, math.inf, math.nan):
            with self.subTest(radius=radius), self.assertRaises(core.McpToolError):
                _sphere_script_patch(text, "weapon", 1,
                                     [{"x": 0, "y": 0, "z": 0, "radius": radius}])
        with self.assertRaises(core.McpToolError):
            _sphere_script_patch(text, "weapon", 1, [])

    def test_preview_hash_and_write_guard(self):
        with tempfile.TemporaryDirectory() as folder:
            scripts = Path(folder) / "Scripts"
            scripts.mkdir()
            path = scripts / "Weapons.cfg"
            path.write_bytes(b"new_weapon 1\r\n    collision_shape = a\r\nend\r\n")
            spheres = [{"x": 0, "y": 1, "z": 2, "radius": 3}]
            with patch.object(core, "resolve_existing", return_value=path), \
                    patch.object(core, "under_data", return_value=scripts):
                preview = json.loads(studio_set_collision_spheres("ignored", 1, spheres))
                self.assertIn(b"collision_shape", path.read_bytes())
                denied = studio_set_collision_spheres(
                    "ignored", 1, spheres, expected_sha256="wrong", dry_run=False)
                self.assertTrue(denied.startswith("ERROR:"))
                written = json.loads(studio_set_collision_spheres(
                    "ignored", 1, spheres, expected_sha256=preview["original_sha256"],
                    dry_run=False))
                self.assertEqual(preview["updated_sha256"], written["updated_sha256"])
                self.assertIn(b"coll_xyz = 0|1|2\r\n", path.read_bytes())
                self.assertNotIn(b"collision_shape", path.read_bytes())


if __name__ == "__main__":
    unittest.main()
