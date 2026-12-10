"""Reusable ground decal profiles (new_decal) and their preview in Destruction FX."""


import pytest

from entity_designer import destruction_fx as fx

PROFILE = (
    "new_decal 1\n"
    "    name = destroyed\n"
    "    texture = Graphics/GroundDecals/impact_01.png\n"
    "    stretch_xz = 0.8~1.2|0.9\n"
    "    tint = 255|255|255|180\n"
    "    random_rotation = 1\n"
    "    edge_fade = 5~10\n"
    "    duration = permanent\n"
    "    fade_inout = 100|1000\n"
    "    effect_count = 30~10\n"
    "end\n"
)


def _profiles(text: str = PROFILE):
    return fx.decal_profiles_from_text(text)


def _profile(body: str) -> fx.DecalProfile | None:
    return _profiles(f"new_decal 1\n{body}end\n").get(1)


# -- size rule ----------------------------------------------------------------------------


# -- parser -------------------------------------------------------------------------------


def test_invalid_profiles_are_dropped():
    assert _profile("    texture = x.png\n") is None                      # no duration
    assert _profile("    duration = permanent\n    tint = 1|2|3|0\n") is None  # clear tint
    assert _profile("    duration = 0\n") is None
    assert _profile("    duration = 12ms\n") is None
    assert _profiles("new_decal\n    duration = permanent\nend\n") == {}


def test_timed_decal_fades_never_exceed_the_duration():
    spec = _profile("    duration = 5000\n    fade_inout = 9000|9000\n").spec
    assert not spec.permanent and spec.duration == 5000
    assert (spec.fade_in, spec.fade_out) == (0, 5000)


def test_begin_fx_ground_decal_mode_is_gone():
    text = ("new_vehicle 1\nbegin_fx\n    trigger = destroyed\n    mode = ground_decal\n"
            "    size = 50\n    duration = 1000\nend\nend\n")
    document = fx.extract_fx_document(text, 0, text.count("\n") - 1)
    spec = fx.interpret_block(document.items[0], fx.CONTEXT_VEHICLE)
    assert not spec.active
    assert any("Unknown mode" in issue.message for issue in spec.issues)


# -- link from the unit -------------------------------------------------------------------

def test_unit_look_reads_the_decal_link():
    for weapon, text in ((False, "new_vehicle 1\n ground_decal_id = 4\nend\n"),
                         (True, "new_weapon 1\n ground_decal_id = 4\nend\n")):
        assert fx.unit_look(fx.top_level_values(text, 0, 2), weapon=weapon)["ground_decal_id"] == 4
    assert fx.unit_look({}, weapon=False)["ground_decal_id"] == -1
    assert fx.unit_look({"ground_decal_id": "-3"}, weapon=True)["ground_decal_id"] == -1


# -- preview ------------------------------------------------------------------------------

def _decal_items(simulation, when):
    return [item for item in simulation.items_at(when) if item.kind == fx.MODE_DECAL]


# -- model sphere measured on the loaded model -----------------------------------------------

@pytest.fixture(scope="module")
def app():
    from PySide6.QtWidgets import QApplication
    return QApplication.instance() or QApplication([])


def test_cluster_children_leave_the_ground_and_keep_their_decals():
    parent_text = (
        "new_weapon 73\n    model = missile\n    vp_normal = 1\n"
        "    start_speed = 500\n    ground_decal_id = 1\n"
        "    ground_decal_size = 90~110\n"
        "    cluster_weapon_id = 74\n    cluster_count = 2\n"
        "    cluster_horizontal_angle = 0\n    cluster_vertical_angle = -90\nend\n")
    child_text = (
        "new_weapon 74\n    model = missile\n    vp_normal = 2\n"
        "    start_speed = 500\n    ground_decal_id = 1\n"
        "    ground_decal_size = 25~40\nend\n")
    parent = fx.weapon_def_from_text(73, parent_text)
    child = fx.weapon_def_from_text(74, child_text)
    simulation = fx.PreviewSimulation(
        parent.document, fx.CONTEXT_WEAPON, fx.WEAPON_HIT_GROUND,
        unit=parent.unit, weapons={74: child}, decals=_profiles(),
        shot=((-300.0, 0.0, 0.0), (0.0, 0.0, 0.0)))

    impacts = [event[2] for event in simulation._events
               if event[1] == fx.MODE_DECAL]
    assert len(impacts) == 3, "the relay and both landed bolts leave a decal"
    assert impacts[1] > impacts[0] and impacts[2] > impacts[0]
    shown = _decal_items(simulation, max(impacts) + 1)
    assert len(shown) == 3
    assert all(item.position[1] == 0.0 for item in shown)
