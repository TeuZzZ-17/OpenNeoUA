"""Headless regressions: no Qt, no game installation, no asset fixtures."""
import random
import struct
import tempfile
import unittest
from pathlib import Path

from studio.workbench.outline_geometry import (
    _match_mirror_vertices, _choose_mirror_axis, _apply_mirror_positions,
    snap_vertex, collapses_edge,
)
from studio.formats.sklt import parse_sklt_bytes, parse_sklt_file, save_sklt_with_poo2_points


class OutlineGeometryTests(unittest.TestCase):
    def test_zoom_independent_and_narrow(self):
        pts = [(-0.02, 10), (0.02, 10), (-200, 30), (200, 30), (0, 0)]
        expected = ({0: 1, 1: 0, 2: 3, 3: 2}, {4})
        for zoom in (.001, .1, 1, 10, 1000):
            self.assertEqual(_match_mirror_vertices(pts, zoom), expected)

    def test_duplicate_projection_stays_unpaired(self):
        pts = [(-100, 30), (-100, 30), (100, 30)]
        self.assertEqual(_match_mirror_vertices(pts)[0], {})
        pts.append((0, 0))
        self.assertEqual(_match_mirror_vertices(pts, edges=[(0, 3), (2, 3)])[0], {0: 2, 2: 0})

    def test_sideways_axis(self):
        pts = [(-300, 80), (-300, -80), (400, 40), (400, -40), (500, 0)]
        self.assertEqual(_choose_mirror_axis(pts), (1, {0:1, 1:0, 2:3, 3:2}, {4}))

    def test_crossing_never_bounces(self):
        pts = {0: (-100, 50), 1: (100, 50)}
        moved, _ = _apply_mirror_positions({0: (20, 70), 1: (-20, 90)}, {0:1, 1:0}, set(), pts)
        self.assertEqual(moved, {0: (0, 80), 1: (0, 80)})
        self.assertTrue(collapses_edge(pts, [(0,1)], moved))

    def test_mirror_no_partner_does_not_create_new_vertex(self):
        moved, guides = _apply_mirror_positions({0:(8,6)}, {}, set(), {0:(4,3)})
        self.assertEqual(moved, {0:(8,6)})
        self.assertFalse(guides[0][2])

    def test_random_mirror_invariants(self):
        rnd = random.Random(812)
        for _ in range(500):
            x, z = rnd.uniform(1,1000), rnd.uniform(-1000,1000)
            pts = [(-x,z),(x,z),(0,0)]
            pairs, center = _match_mirror_vertices(pts)
            moved, _ = _apply_mirror_positions({1:(rnd.uniform(-1000,1000),rnd.uniform(-1000,1000)),2:(2,4)}, pairs,center,dict(enumerate(pts)))
            self.assertEqual(moved[0], (-moved[1][0], moved[1][1]))
            self.assertGreaterEqual(moved[1][0],0)
            self.assertEqual(moved[2], (0,4))

    def test_snap_origin(self):
        self.assertEqual(snap_vertex([(100,100)],[],0,(2,3),(1,1))[0],(0,0))

    def test_anisotropic_screen_metric(self):
        result, _ = snap_vertex([(500,500),(100,100)], [], 0,(103,104),(10,1))
        self.assertEqual(result,(103,100))

    def test_excluded_partner_not_magnet(self):
        result, _ = snap_vertex([(100,100),(102,104)],[],0,(103,105),(1,1),excluded={1})
        self.assertEqual(result,(103,105))

    def test_all_connected_endpoints_protected(self):
        points=[(200,200),(100,100),(100,104),(104,100)]
        edges=[(0,1),(0,2),(0,3)]
        result, _=snap_vertex(points,edges,0,(104,104),(1,1))
        self.assertFalse(collapses_edge(points,edges,{0:result}))

    def test_axis_aligned_edge_snap(self):
        pts=[(300,300),(100,100),(100,200)]
        self.assertEqual(snap_vertex(pts,[(1,2)],0,(104,150),(1,1))[0],(100,150))

    def test_opposite_side_collapse_and_legacy_overlap(self):
        pts=[(-100,50),(100,50),(-140,70),(-140,70)]
        self.assertTrue(collapses_edge(pts,[(0,2)],{0:(-140,70),1:(140,70)}))
        self.assertFalse(collapses_edge(pts,[(2,3)],{2:pts[3]}))

    def test_synthetic_sklt_roundtrip(self):
        pts=[(-100,7,50),(100,9,50)]
        def chunk(name,payload):
            return name+struct.pack('>I',len(payload))+payload+(b'\0' if len(payload)%2 else b'')
        payload=b'SKLT'+chunk(b'POO2',b''.join(struct.pack('>fff',*p) for p in pts))+chunk(b'POL2',struct.pack('>HHH',2,0,1))
        model=parse_sklt_bytes(chunk(b'FORM',payload))
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory)/'synthetic.skl'
            new=[(-140,7,70),(140,9,70)]
            save_sklt_with_poo2_points(model,new,path,update_sensors=False)
            saved=parse_sklt_file(path)
            self.assertEqual(saved.points,new)
            self.assertEqual(saved.polygons,model.polygons)
            self.assertEqual(len(saved.original_data),len(model.original_data))
            off=model.poo2_payload_offset; end=off+model.poo2_payload_size
            self.assertEqual(saved.original_data[:off],model.original_data[:off])
            self.assertEqual(saved.original_data[end:],model.original_data[end:])
