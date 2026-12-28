from entity_designer.auto_overeof import compute, unit_extent
from entity_designer.script_model import CollisionSphere


def test_hull_spheres_give_the_height():
    spheres = [CollisionSphere("vehicle", y=2.0, radius=10.0)]
    assert compute(unit_extent(None, spheres), []).value == 12.0


def test_lowest_gun_wins_over_the_hull():
    result = compute(12.0, [(20.0, 6.0), (5.0, None)])
    assert (result.value, result.hull, result.lowest_gun) == (26.0, 12.0, 26.0)


def test_without_collisions_guns_only_raise_the_default():
    assert compute(None, []).value == 25.0
    assert compute(None, [(10.0, None)]).value == 25.0
    assert compute(None, [(40.0, None)]).value == 40.0
