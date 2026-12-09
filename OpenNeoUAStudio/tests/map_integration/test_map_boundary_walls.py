"""Real map boundary meshes must survive CPU and GPU scene construction."""

import numpy as np
import pytest

from .test_special_objects import app, win  # noqa: F401 - shared Qt fixtures
from map_editor.core.asset_bridge import SetAssets
from map_editor.core.ldf_model import LdfDocument
from map_editor.render.camera import IsoCamera
from map_editor.render.gpu_scene import INSTANCE_RANKS, WorldScene
from map_editor.render.map_scene import scene_polygons
from map_editor.render.sector_mesh import SectorMeshLibrary
from map_editor.render.terrain_mesh import TerrainMesh


def test_status_boxes_share_one_row(win):
    layout = win.hover_height.parentWidget().layout()
    # Both widgets are in a nested horizontal layout.
    row = next(layout.itemAt(i).layout() for i in range(layout.count())
               if layout.itemAt(i).layout() is not None
               and layout.itemAt(i).layout().indexOf(win.hover_height) >= 0)
    assert row.indexOf(win.hover_height) == 0
    assert row.indexOf(win.audio_control) == 1


@pytest.mark.parametrize('resized', [False, True])
def test_set3_boundary_walls_in_both_scenes(app, resized):
    lib = SectorMeshLibrary(SetAssets(3).load())
    doc = LdfDocument(mw=5, mh=5)
    if resized:
        doc.resize(7, 7)
        assert doc.grids['type'][2][6] == 'fd'
        assert doc.grids['type'][6][2] == 'fe'
        # The old border ring is now plain interior, not a wall sector.
        assert doc.grids['type'][2][4] == '00'
        assert doc.grids['type'][4][2] == '00'
    before = doc.snapshot()
    terrain = TerrainMesh()
    terrain.rebuild(doc.grids['hgt'])
    scene = WorldScene()
    scene.set_library(lib)
    scene.update(doc, terrain)
    cells = ((2, 0, 0xfc), (doc.mw - 1, 2, 0xfd),
             (2, doc.mh - 1, 0xfe), (0, 2, 0xff))
    for col, row, typ in cells:
        geometry, instances = scene.instances['sector', typ, True]
        vertices = np.concatenate((geometry.opaque, geometry.flat))
        assert vertices[:, 1].min() == -2700
        assert row * doc.mw + col in instances[:, 2]
    visible_walls = set()
    for yaw in (-135, -45, 45, 135):
        camera = IsoCamera(yaw=yaw, zoom=.04, width=800, height=800,
                           center=(doc.mw * 600, -1000, -doc.mh * 600))
        visible_walls.update(-p.payload[1] - 1
                             for p in scene_polygons(lib, doc, terrain, camera)
                             if p.payload[1] < 0)
    assert {r * doc.mw + c for c, r, _ in cells} <= visible_walls
    assert doc.snapshot() == before


def test_neutral_building_draws_its_external_sector(app):
    lib = SectorMeshLibrary(SetAssets(3).load())
    bid, definition = next((bid, d) for bid, d in sorted(lib.buildings.items()) if d.sector_file)
    doc = LdfDocument(mw=5, mh=5)
    doc.grids['blg'][2][2] = f'{bid:02x}'          # no owner: typ_map alone cannot name the sector
    terrain = TerrainMesh()
    terrain.rebuild(doc.grids['hgt'])
    scene = WorldScene()
    scene.set_library(lib)
    scene.update(doc, terrain)
    keys = [key for key in scene.instances if key[0] == 'sector-file']
    assert keys and keys[0][1] == definition.sector_file.casefold()
    geometry, instances = scene.instances[keys[0]]
    assert len(geometry.opaque) and 2 * doc.mw + 2 in instances[:, 2]
    assert lib.cell_ground(0, definition.sector_file) == lib.external_mesh(definition.sector_file).ground
    # The GPU renderer orders every instanced kind; an unknown kind used to drop the map to software.
    sorted(scene.instances, key=lambda k: (INSTANCE_RANKS[k[0]], k[1:]))


def test_sector_editor_preview_mesh_reaches_the_3d_scene(app):
    """The Sector Editor shows an edited building through PreviewLibrary.mesh: the scene must use it."""
    from sector_editor.viewport import PreviewLibrary
    lib = SectorMeshLibrary(SetAssets(3).load())
    definition = next(d for _bid, d in sorted(lib.buildings.items()) if d.sector_file)
    external = lib.external_mesh(definition.sector_file)
    doc = LdfDocument(mw=1, mh=1)
    doc.grids['type'][0][0] = '00'
    terrain = TerrainMesh()
    terrain.rebuild(doc.grids['hgt'])
    faces = {}
    for name, library in (('plain', lib), ('preview', PreviewLibrary(lib, 0, None, external))):
        scene = WorldScene()
        scene.set_library(library)
        scene.update(doc, terrain)
        faces[name] = sum(len(geometry.opaque) for geometry, _data in scene.instances.values())
    assert faces['preview'] > faces['plain']   # the external sector, not sector 0
