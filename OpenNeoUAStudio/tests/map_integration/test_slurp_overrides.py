"""Terrain previews must use native slurp overrides and retain height slots."""
import os
os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
from tempfile import TemporaryDirectory
import shutil
import pytest
from PySide6.QtWidgets import QApplication
from studio_mcp import core
from map_editor.core.asset_bridge import SetAssets
from map_editor.render.sector_mesh import SectorMeshLibrary


@pytest.mark.parametrize('vertical', [False, True])
def test_override_replaces_material_and_keeps_runtime_height_indices(tmp_path, vertical):
    if not core.under_data('Sets/Set1/Objects/SET.BAS').exists():
        pytest.skip('Retail Set1 fixture is unavailable')
    app = QApplication.instance() or QApplication([])
    assets = SetAssets(1).load()
    suffix = 'V' if vertical else 'H'
    with TemporaryDirectory(dir=core.work_dir(), prefix='test_slurp_') as staging:
        exported = core.export_model(core.resolve_source('set1:S03'+suffix), staging,
                                     'TEST'+suffix, 'T03'+suffix)
        objects = tmp_path/'Objects'
        shutil.copytree(staging, objects)
        scripts = tmp_path/'Scripts'
        scripts.mkdir()
        index = 36*int(vertical)+1
        (scripts/'override.lst').write_text(
            f'slurp invalid ignored.bas\nslurp 72 ignored.bas\nslurp {index} TEST{suffix}.bas ; native override\n',
            encoding='cp1252')
        assets.set_dir = tmp_path
        library = SectorMeshLibrary(assets, set_only=True)
        heights = (-200.,)*4+(-800.,)*4+(-500.,-650.)
        mesh = library.filler_mesh(0, 1, vertical, heights)
        obj = assets.base_object('TEST'+suffix+'.bas', set_only=True)
        assert obj is not None
        assert mesh.faces
        assert {library.surface_for(face).name for face, _, _ in mesh.faces} == {'BODEN5.ILBM'}
        for face, _, _ in mesh.faces:
            for vertex, point in zip(face.vertices, obj.skeleton.polygons[face.poly_id]):
                original = obj.skeleton.points[point]
                assert vertex == (original[0], heights[point], original[2])
        # Both ascending and descending slopes must keep the same native slots.
        reverse = tuple(-h for h in heights)
        reversed_mesh = library.filler_mesh(0, 1, vertical, reverse)
        for face, _, _ in reversed_mesh.faces:
            for vertex, point in zip(face.vertices, obj.skeleton.polygons[face.poly_id]):
                assert vertex[1] == reverse[point]


def test_external_sector_brings_its_own_transition(tmp_path, monkeypatch):
    """A .sector ``slurp`` replaces the SET's transition on the seams of its cell, like the engine."""
    if not core.under_data('Sets/Set1/Objects/SET.BAS').exists():
        pytest.skip('Retail Set1 fixture is unavailable')
    from map_editor import bootstrap
    app = QApplication.instance() or QApplication([])
    library = SectorMeshLibrary(SetAssets(1).load(), set_only=True)
    folder = tmp_path/'Data'/'Models'/'Sectors'/'Own'
    original = folder/'Original'
    with TemporaryDirectory(dir=core.work_dir(), prefix='test_slurp_') as staging:
        core.export_model(core.resolve_source('set1:S03H'), staging, 'OWNH', 'OWNH')
        shutil.copytree(staging, original)
    (folder/'Own.sector').write_text(
        'begin_sector\n    cells = p\n    ground = 1\n    slurp = 1|OWNH.BASE\nend\n'
        'begin_piece p\n    states = m\nend\nbegin_model m\n    visual = ST_EMPTY.base\nend\n',
        encoding='utf-8')
    monkeypatch.setattr(bootstrap, 'game_data_dir', lambda: tmp_path/'Data')
    heights = (-200.,)*4+(-800.,)*4+(-500.,-650.)
    sector = 'Data/Models/Sectors/Own/Own.sector'
    plain = library.filler_mesh(0, 1, False, heights)
    own = library.filler_mesh(0, 1, False, heights, ('', sector))
    surfaces = lambda mesh: {library.surface_for(face).name for face, _, _ in mesh.faces}
    assert own.faces and surfaces(own) == {'BODEN5.ILBM'} != surfaces(plain)
    # The other cell's sector counts too; other ground pairs keep the SET's transition.
    assert surfaces(library.filler_mesh(0, 1, False, heights, (sector, ''))) == surfaces(own)
    assert surfaces(library.filler_mesh(0, 2, False, heights, ('', sector))) == \
        surfaces(library.filler_mesh(0, 2, False, heights))
    for face, _, _ in own.faces:
        assert {v[1] for v in face.vertices} <= set(heights)
