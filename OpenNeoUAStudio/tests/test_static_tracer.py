"""The animated tracer preview shown behind weapon models outside the effects scene."""

import os
import unittest
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from entity_designer.tracer_overlay import static_tracer

DATA = Path(__file__).resolve().parents[2] / "Data"
SCRIPT = DATA / "Scripts" / "Weapons.cfg"


def _values(**extra):
    values = {"tracer_3ds": "Data/Models/3ds/Tracer.3ds", "tracer_tint": "30|120|255|210",
              "tracer_size_xyz": "10|10|260", "tracer_pos_xyz": "0|0|-24", "start_speed": "500"}
    values.update(extra)
    return values


class StaticTracerTest(unittest.TestCase):
    def test_trail_runs_behind_the_head(self):
        preview = static_tracer(_values(), SCRIPT, None)
        self.assertIsNotNone(preview)
        layers = preview.layers(0.0)
        zs = [p[2] for triangles, *_ in layers for t in triangles for p in t]
        self.assertAlmostEqual(max(zs), -24.0, places=3)
        self.assertAlmostEqual(min(zs), -284.0, places=3)
        self.assertFalse(preview.animated)

    def test_tint_gradient_and_glow_layers(self):
        preview = static_tracer(_values(tracer_head_tint="90|190|255|230", tracer_tail_tint="10|50|255|0",
                                        tracer_glow_rate="5"), SCRIPT, None)
        layers = preview.layers(0.0)
        base = [layer for layer in layers if not layer[3]]
        glow = [layer for layer in layers if layer[3]]
        self.assertGreater(len(base), 1)
        self.assertEqual(len(base), len(glow))
        self.assertLess(base[0][2], base[-1][2])  # tail fades, head is solid

    def test_pulse_and_noise_animate(self):
        preview = static_tracer(_values(tracer_pulse_rate="5", tracer_pulse_speed="2",
                                        tracer_noise_rate="6"), SCRIPT, None)
        self.assertTrue(preview.animated)
        self.assertNotEqual(preview.layers(0.0), preview.layers(130.0))

    def test_pulse_needs_speed(self):
        preview = static_tracer(_values(tracer_pulse_rate="5"), SCRIPT, None)
        self.assertFalse(preview.animated)

    def test_missing_or_invalid_tracer_gives_nothing(self):
        self.assertIsNone(static_tracer({}, SCRIPT, None))
        self.assertIsNone(static_tracer({"tracer_3ds": "Data/Models/3ds/NoSuch.3ds"}, SCRIPT, None))
        self.assertIsNone(static_tracer(_values(tracer_size_xyz="0|0|0"), SCRIPT, None))


if __name__ == "__main__":
    unittest.main()
