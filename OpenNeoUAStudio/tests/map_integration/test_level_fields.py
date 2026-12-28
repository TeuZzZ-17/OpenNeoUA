import numpy as np

from map_editor.core.fields import (AtmosphericEffectProfile, FieldSimulation, fade_envelope,
                                    load_atmospheric_effect_profiles, map_particle_count,
                                    parse_atmospheric_effect_profiles)
from map_editor.core.ldf_model import LdfDocument, atmospheric_effect_id_value, dumps_ldf, loads_ldf
from .test_special_objects import app, win  # noqa: F401 (pytest fixtures)

SCRIPT = '''
new_atmospheric_effect 2
    name = spores
    3ds = Data/Models/3ds/Spore.3ds
    count = 900
    lifetime_minmax = 9000~5000
    scale_xyz = 3.2|0|3.2
    tint = 170|255|145
end
new_atmospheric_effect 7
    name = broken
    count = 10
end
new_atmospheric_effect 1 ; first
    3ds = x.3ds
    count = 5
end
'''


def test_atmospheric_effect_id_roundtrip_and_vanilla_default():
    doc = LdfDocument(mw=9, mh=9)
    assert 'atmospheric_effect_id' not in dumps_ldf(doc)
    assert loads_ldf(dumps_ldf(doc)).lvl_info['atmospheric_effect_id'] == -1
    doc.lvl_info['atmospheric_effect_id'] = 3
    text = dumps_ldf(doc)
    assert 'atmospheric_effect_id' in text
    restored = loads_ldf(text)
    assert restored.lvl_info['atmospheric_effect_id'] == 3
    assert dumps_ldf(restored) == text
    for bad in (-4, 'abc', None, 2 ** 40):
        assert atmospheric_effect_id_value(bad) == -1


def test_profiles_follow_engine_rules():
    profiles = parse_atmospheric_effect_profiles(SCRIPT)
    assert sorted(profiles) == [1, 2]
    spores = profiles[2]
    assert spores.count == 512 and spores.lifetime == (5000, 9000)
    assert spores.scale == (3.2, 1.0, 3.2)
    assert spores.tint[:3] == (170 / 255, 1.0, 145 / 255) and spores.tint[3] == 1.0
    assert spores.label == '2 - spores'


def test_game_scripts_define_fields(tmp_path):
    scripts = tmp_path / 'Scripts'
    scripts.mkdir()
    (scripts / 'Startup.cfg').write_text('include Atmospheric_Effects.cfg\n')
    (scripts / 'Atmospheric_Effects.cfg').write_text(SCRIPT)
    assert list(load_atmospheric_effect_profiles(scripts)) == [1, 2]


def test_fade_and_simulation_stay_bounded():
    age = np.array([0.0, 150.0, 500.0, 950.0, 1000.0])
    fade = fade_envelope(age, np.full(5, 1000.0), 300, 100)
    assert np.allclose(fade, [0, .5, 1, .5, 0])
    profile = parse_atmospheric_effect_profiles(SCRIPT)[2]
    profile.count = 40
    box = (0.0, 18000.0, -18000.0, 0.0)
    sim = FieldSimulation(profile, box, 0.0, 300, seed=1)
    for _ in range(100):
        sim.step(40)
    assert (sim.age < sim.life).all() and np.isfinite(sim.pos).all()
    assert (sim.pos[:, 0] >= 0).all() and (sim.pos[:, 0] <= 18000).all()
    assert (sim.pos[:, 2] >= -18000).all() and (sim.pos[:, 2] <= 0).all()
    # Spread over the whole box, not clustered in one corner.
    assert sim.pos[:, 0].std() > 3000 and sim.pos[:, 2].std() > 3000


def test_map_count_keeps_game_density():
    profile = AtmosphericEffectProfile(1, path_3ds='x.3ds', count=100, spawn_radius=(1000.0, 500.0, 1000.0))
    assert map_particle_count(profile, 4000.0 * 4000.0) == 400
    assert map_particle_count(profile, 1000.0) == 100
    assert map_particle_count(profile, 1e12) == 4000


def test_level_info_field_selector(app, win):
    panel = win.level_panel
    assert 'OpenNeoUA only' in panel.field_marker.toolTip()
    assert '#e0524a' in panel.field_marker.styleSheet()
    assert panel.atmospheric_effect_box.itemData(0) == -1
    assert win.doc.lvl_info['atmospheric_effect_id'] == -1
    if panel.atmospheric_effect_box.count() > 1:
        panel.atmospheric_effect_box.setCurrentIndex(1)
        panel.atmospheric_effect_box.activated.emit(1)
        assert win.doc.lvl_info['atmospheric_effect_id'] == panel.atmospheric_effect_box.itemData(1)
        assert 'atmospheric_effect_id' in dumps_ldf(win.doc)
        assert win.view.field_overlay.profile() is not None


def test_weather_validation_and_continuous_precipitation():
    rain = """new_atmospheric_effect 3
    weather = rain
    3ds = Data/Models/3ds/Weather/Rain.3ds
    count = 9000
    spawn_radius_xyz = 235|160|235
    velocity_xyz = 26|175|-10
    gust = 0.65
    loop_sound = rain.wav
    loop_sound_volume = 74
end"""
    assert not parse_atmospheric_effect_profiles(rain.replace('rain', 'invalid'))
    assert not parse_atmospheric_effect_profiles(rain.replace('9000', '0'))
    assert not parse_atmospheric_effect_profiles(rain.replace('235|160', '0|160'))
    for kind in ('wind', 'spores'):
        assert parse_atmospheric_effect_profiles(rain.replace('weather = rain', 'weather = ' + kind))[3].weather == kind
    p = parse_atmospheric_effect_profiles(rain)[3]
    assert p.count == 8192 and p.volume == 74 and p.weather == 'rain'
    sim = FieldSimulation(p, (0, 1000, -1000, 0), count=60, seed=2)
    for _ in range(120):
        sim.step(100)
    assert np.all(np.abs(sim.pos[:, 1]) <= 160)
    assert np.all(sim.alpha() > 0)


def test_atmospheric_map_override_wins(tmp_path):
    (tmp_path / 'Startup.cfg').write_text('include Atmospheric_Effects.cfg')
    (tmp_path / 'Atmospheric_Effects.cfg').write_text(SCRIPT)
    profiles = load_atmospheric_effect_profiles(tmp_path, SCRIPT.replace('spores', 'local'))
    assert profiles[2].name == 'local'
