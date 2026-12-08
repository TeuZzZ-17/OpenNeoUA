"""Spawn support check of building turrets (same ray as the engine's CheckPedestal)."""

from types import SimpleNamespace

from sector_editor.turret_support import (
    check_turret,
    fall_warning_text,
    parse_fall_tolerance,
    support_distance,
)


def _plate(y, half=140.0):
    """Horizontal square at height ``y`` (UA: y grows downward), wound like SET skeletons."""
    points = [(-half, y, -half), (-half, y, half), (half, y, half), (half, y, -half)]
    return points, [0, 1, 2, 3]


def _skeleton(*plates):
    points, polygons = [], []
    for plate_points, polygon in plates:
        base = len(points)
        points.extend(plate_points)
        polygons.append([base + i for i in polygon])
    return SimpleNamespace(points=points, polygons=polygons)


def _single(*plates):
    return True, [((0, 0), _skeleton(*plates))]


def test_plate_faces_the_ray():
    # The engine only counts faces whose normal follows the downward ray.
    collision = _single(_plate(0.0))
    assert support_distance(collision, (0.0, -80.0, 0.0), 150.0) == 80.0
    reversed_plate = ([(-140, 0, -140), (140, 0, -140), (140, 0, 140), (-140, 0, 140)], [0, 1, 2, 3])
    assert support_distance(_single(reversed_plate), (0.0, -80.0, 0.0), 150.0) is None


def test_vanilla_reach_is_height_only():
    collision = _single(_plate(0.0))
    falls = check_turret(collision, (0.0, -200.0, 0.0), 150.0, 0.0)
    assert falls.falls and falls.reach == 150.0 and falls.support == 200.0
    assert not check_turret(collision, (0.0, -140.0, 0.0), 150.0, 0.0).falls


def test_tolerance_extends_reach():
    collision = _single(_plate(0.0))
    assert not check_turret(collision, (0.0, -200.0, 0.0), 150.0, 120.0).falls


def test_levitating_gun_never_falls():
    assert not check_turret(_single(), (0.0, -900.0, 0.0), 150.0, 0.0, levitate=True).falls


def test_outside_the_plate_finds_nothing():
    check = check_turret(_single(_plate(0.0, half=50.0)), (100.0, -40.0, 100.0), 150.0, 0.0)
    assert check.falls and check.support is None


def test_three_by_three_uses_the_cell_under_the_turret():
    cells = [((ox, oz), _skeleton(_plate(-300.0 if (ox, oz) == (300, 300) else 0.0)))
             for oz in (300, 0, -300) for ox in (-300, 0, 300)]
    collision = (False, cells)
    assert support_distance(collision, (300.0, -350.0, 300.0), 150.0) == 50.0
    assert support_distance(collision, (0.0, -350.0, 0.0), 150.0) is None


def test_transition_ring_is_flat_ground():
    assert support_distance(_single(), (500.0, -100.0, 0.0), 150.0) == 100.0


def test_parse_fall_tolerance_like_engine():
    assert parse_fall_tolerance("") == 0.0
    assert parse_fall_tolerance("game.gun_fall_tolerance = 5") == 0.0
    assert parse_fall_tolerance("game.gun_fall_tolerance = 7 ; comment") == 120.0
    assert parse_fall_tolerance("GAME.GUN_FALL_TOLERANCE = 5.5") == 30.0
    assert parse_fall_tolerance("game.gun_fall_tolerance = 3") == -120.0
    assert parse_fall_tolerance("game.gun_fall_tolerance = 0") == -300.0
    assert parse_fall_tolerance("game.gun_fall_tolerance = 50") == 300.0
    assert parse_fall_tolerance("game.gun_fall_tolerance = -1") == -300.0
    assert parse_fall_tolerance("game.gun_fall_tolerance = two") == 0.0
    assert parse_fall_tolerance("game.gun_fall_tolerance =") == 0.0


def test_lower_tolerance_shortens_reach():
    collision = _single(_plate(0.0))
    assert not check_turret(collision, (0.0, -140.0, 0.0), 150.0, 0.0).falls
    assert check_turret(collision, (0.0, -140.0, 0.0), 150.0, -60.0).falls
    no_reach = check_turret(collision, (0.0, -10.0, 0.0), 150.0, -300.0)
    assert no_reach.falls and no_reach.reach == 0.0


def test_warning_text_names_the_rule():
    collision = _single(_plate(0.0))
    vanilla = fall_warning_text(2, check_turret(collision, (0.0, -200.0, 0.0), 150.0, 0.0))
    assert "Flak #2" in vanilla and "vanilla" in vanilla and "200" in vanilla
    tolerant = fall_warning_text(0, check_turret(collision, (0.0, -400.0, 0.0), 150.0, 120.0))
    assert "game.gun_fall_tolerance 7" in tolerant and "+120" in tolerant
    strict = fall_warning_text(0, check_turret(collision, (0.0, -140.0, 0.0), 150.0, -60.0))
    assert "game.gun_fall_tolerance 4" in strict and "-60" in strict
