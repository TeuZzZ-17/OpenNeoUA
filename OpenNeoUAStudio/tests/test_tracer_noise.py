"""The tracer trail noise matches the engine (values printed by the compiled weapontracer maths)."""

import unittest

from entity_designer import tracer_noise as noise

CASES = [
    ((0, 0, 1), (10.5, -3.2, -40.1), 0.25, (-1.57924, 3.18583, 0.0)),
    ((0.3, 0.2, -0.9), (-250.7, 12, 900.25), 0.5, (-1.52044, -2.82964, -1.13562)),
    ((1, 0, 0), (0, 0, 0), 0.8, (0.0, -2.24637, -1.62639)),
    ((0, -1, 0), (33.3, -99.9, -5), 0.1, (-0.19351, 0.0, 1.41744)),
]


class TracerNoiseTest(unittest.TestCase):
    def test_matches_the_engine(self):
        for direction, position, factor, expected in CASES:
            got = noise.noise_offset(direction, position, 7.0, factor, 0x5EED1234)
            for a, b in zip(got, expected):
                self.assertAlmostEqual(a, b, places=4)

    def test_zero_rate_and_trail_ends_are_still(self):
        self.assertEqual(noise.noise_offset((0, 0, 1), (1, 2, 3), 0.0, 0.5), (0.0, 0.0, 0.0))
        for end in (0.0, 1.0):
            self.assertLess(max(abs(c) for c in noise.noise_offset((0, 0, 1), (1, 2, 3), 7.0, end)), 1e-5)


if __name__ == "__main__":
    unittest.main()
