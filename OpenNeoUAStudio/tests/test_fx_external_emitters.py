"""A BASE that replaces a VP brings its own emitters, and asking for them never blocks its loading."""

import os
os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
os.environ.setdefault('NME_RENDERER', 'software')

import pytest
from PySide6.QtWidgets import QApplication

from entity_designer import destruction_fx as fx
from entity_designer.viewport import CollisionViewport


@pytest.fixture
def viewport():
    QApplication.instance() or QApplication([])
    widget = CollisionViewport()
    yield widget
    widget.close()


def test_asking_for_emitters_before_the_loader_exists_does_not_cache_a_failure(viewport):
    # First frame: the editor asks for the emitters before it hands the loader over.
    assert viewport.fx_vp_emitter_specs(("Data/Models/x.BASE", 120)) == []
    assert "Data/Models/x.BASE" not in viewport._fx_external_cache
    loaded = []
    viewport.set_fx_preview(active=True, external_loader=lambda path: loaded.append(path))
    item = fx.PreviewItem(-1, "unit", 120, (0.0, 0.0, 0.0), fx.IDENTITY, (1.0, 1.0, 1.0),
                          external=("Data/Models/x.BASE",))
    viewport._fx_external_for(item)
    assert loaded == ["Data/Models/x.BASE"], "the model is still loaded afterwards"


def test_unit_phase_with_a_base_keys_its_emitters_by_that_file():
    unit = fx.UnitPhases(normal=fx.VisualRef(116), dead=fx.VisualRef(120, base_path="Data/a.BASE"))
    simulation = fx.PreviewSimulation(fx.FxDocument(), fx.CONTEXT_VEHICLE,
                                      fx.SEQUENCE_TRIGGER, unit=unit)
    keys = simulation.emitter_keys()
    assert ("Data/a.BASE", 120) in keys and 116 in keys


class _BillboardModel:
    """Stand-in renderer: one surface and one model-viewer particle billboard."""

    def load_family(self, family, owners):
        from studio.rendering.asset_viewport import ViewFace
        self._family_ref = family
        self._faces = [ViewFace([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [], 0, owner="vp"),
                       ViewFace([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [], 0, owner="vp",
                                billboard_center=(0.0, 0.0, 0.0))]

    def close(self):
        pass


def test_set_vp_models_leave_their_particles_to_the_simulation(viewport, monkeypatch):
    from entity_designer import fx_viewport
    monkeypatch.setattr(fx_viewport, "AssetViewport", _BillboardModel)
    family = object()
    viewport.set_fx_preview(active=True, vp_source=lambda vp: (family, "vp"),
                            required_vps={192})
    helper = viewport._fx_set_vp_helper(192)
    faces = helper._fx_owner_faces["vp"]
    assert [face.billboard_center for face, _vertices in faces] == [None]


def test_external_base_models_leave_their_particles_to_the_simulation(viewport, monkeypatch):
    from types import SimpleNamespace
    from entity_designer import fx_viewport
    monkeypatch.setattr(fx_viewport, "AssetViewport", _BillboardModel)
    viewport.set_fx_preview(active=True, external_loader=lambda path: SimpleNamespace(
        base_path="Data/x.BASE"))
    helper = viewport._fx_external_helper("Data/x.BASE")
    assert [face.billboard_center for face, _vertices in helper._fx_base_faces] == [None]


def test_a_particle_born_while_its_visual_has_no_size_is_full_size():
    from types import SimpleNamespace
    from studio.rendering.particles import EmitterSpec, _emit_particles
    spec = EmitterSpec((0.0, 0.0, 0.0), (0.0, 0.0, 0.0), (0.0, 0.0, 0.0),
                       (0.0, 0.0, 0.0), (0.0, 0.0, 0.0), 40.0, 1000, 0, 200,
                       10, 800, 250.0, 250.0, 0.0, 1)
    # start_size 0 -> 1 over 600 ms, like a growing begin_fx visual.
    instance = SimpleNamespace(
        start=0.0, end=600.0, position=lambda _t: (0.0, 0.0, 0.0),
        scale=lambda t: (t / 600.0,) * 3, rotation=fx.IDENTITY, source=0, vp=192,
        trail=(1.0, 1.0, 1.0), tint=None, alpha=lambda _t: 1.0)
    sprites = []
    _emit_particles(sprites, instance, 0, 0, spec, 300.0, 0, 100)
    # Births every 102 ms. The one at 0 ms has no size, which the engine
    # (ParticleSystem::Frak) turns into scale 1; the next one is scaled.
    assert [round(sprite.size, 1) for sprite in sprites] == [250.0, 42.5]


def test_a_weapon_given_only_by_a_base_runs_that_base_emitters():
    # base_normal without vp_normal: VP 0, but the BASE still draws and emits.
    ref = fx.VisualRef(vp=0, base_path="Data/a.BASE")
    unit = fx.UnitPhases(normal=ref, main_visuals=(ref,), weapon=True)
    simulation = fx.PreviewSimulation(fx.FxDocument(), fx.CONTEXT_WEAPON,
                                      fx.WEAPON_HIT_GROUND, unit=unit)
    assert ("Data/a.BASE", 0) in simulation.emitter_keys()


def test_a_visual_with_neither_vp_nor_base_has_no_emitters(viewport):
    ref = fx.VisualRef(vp=0)
    unit = fx.UnitPhases(normal=ref, main_visuals=(ref,), weapon=True)
    simulation = fx.PreviewSimulation(fx.FxDocument(), fx.CONTEXT_WEAPON,
                                      fx.WEAPON_HIT_GROUND, unit=unit)
    assert simulation.emitter_keys() == set()
    assert viewport.fx_vp_emitter_specs(("Data/a.BASE", 0)) == []
