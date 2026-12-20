"""AI fire area of a weapon (``ai_fire_trigger_*``): data, engine rules and 3D lines.

Qt-free on purpose. The geometry follows ``GetAIFireTriggerArea`` and the orange
New Debug overlay of the engine (``yw_debug.cpp``), so the Designer shows the
same lines the game draws. Coordinates are model space: x right, y DOWN, z forward.
A weapon activates exactly one of the two cones; with none or with several
the engine ignores the whole area and the AI keeps its vanilla fire control.
The vertical cone is the lower half for a bomb and both halves for a vertical_bomb.
"""

from __future__ import annotations

from studio.formats.script_numbers import format_number

import math
from dataclasses import dataclass, replace

CONE_VERTICAL = "cone_vertical"
CONE_FORWARD = "cone_forward"
SHAPES = (CONE_VERTICAL, CONE_FORWARD)

SHAPE_KEYS = {
    CONE_VERTICAL: "ai_fire_trigger_cone_vertical_xyz",
    CONE_FORWARD: "ai_fire_trigger_cone_forward_xyz",
}
DEAD_ZONE_KEY = "ai_fire_trigger_dead_zone"
MAX_INCLINATION_KEY = "ai_fire_trigger_forward_max_inclination"
FIRE_AREA_KEYS = frozenset(SHAPE_KEYS.values()) | {DEAD_ZONE_KEY, MAX_INCLINATION_KEY}

SHAPE_LABELS = {
    CONE_VERTICAL: "Cone vertical",
    CONE_FORWARD: "Cone forward",
}
# Values of the parameter guide: a sensible starting size for a new volume.
DEFAULT_SIZES = {
    CONE_VERTICAL: (30.0, 20.0, 1200.0),
    CONE_FORWARD: (30.0, 20.0, 1200.0),
}
# Meaning of each X_Y_Z value, as the engine reads it (index in the size tuple).
SIZE_FIELDS = {
    CONE_VERTICAL: (("Angle sideways", 0), ("Angle front/back", 1), ("Depth (vertical)", 2)),
    CONE_FORWARD: (("Angle horizontal", 0), ("Angle vertical", 1), ("Depth", 2)),
}
MAX_DEAD_ZONE = 30000.0
MAX_INCLINATION_LIMIT = 90.0
CONE_ANGLE_LIMIT = 180.0
CONE_SEGMENTS = 32

Vec3 = tuple[float, float, float]
Segment = tuple[Vec3, Vec3]


def is_vertical(shape: str) -> bool:
    return shape == CONE_VERTICAL


def usable_family(model: str) -> str | None:
    """"vertical", "both" or "forward": the volumes the engine accepts for this weapon class.

    None when the class is not known here, so no advice is shown for it
    (kamikaze, artillery_shell and orbiter never use a volume).
    """

    model = model.strip().casefold()
    if model in ("bomb", "vertical_bomb"):
        return "vertical"
    if model == "laser":
        return "both"
    if model in ("rocket", "missile", "anti_air_missile", "grenade", "arc_grenade"):
        return "forward"
    return None


AIM_LOW = "low"
AIM_HIGH = "high"


def shot_path(shape: str, size, muzzle: Vec3, ground_y: float = 0.0,
              max_inclination: float = 0.0, aim: str = AIM_LOW) -> tuple[Vec3, Vec3]:
    """(launch, target) of the preview shot.

    A dropped (vertical) weapon falls straight down. A fired one flies, by ``aim``, to the
    ground at the far end of its volume (low zone: with a tilt limit it never aims
    steeper than that) or straight ahead along the untilted volume (high zone).
    """

    launch = tuple(float(value) for value in muzzle)
    if is_vertical(shape):
        return launch, (launch[0], ground_y, launch[2])
    if aim == AIM_HIGH:
        return launch, (launch[0], launch[1], launch[2] + float(size[2]))
    reach = float(size[2])
    height = ground_y - launch[1]
    if max_inclination > 0.0 and height > 0.0:
        reach = max(reach, height / math.tan(math.radians(max_inclination)))
    return launch, (launch[0], ground_y, launch[2] + reach)


def shot_with_spread(shot: Segment, spread: Vec3, rng, *, bomb_model: str = "",
                     start_speed: float = 0.0) -> Segment:
    """Sample launch dispersion in UA coordinates (+X right, +Y down, +Z forward)."""

    launch, target = shot
    spread_x, spread_y, spread_z = spread
    height = max(0.0, -launch[1])

    if bomb_model:
        # ApplyBombSpreadKick adds ground-plane velocity at a reference speed of
        # 20. The preview carrier is stationary and the ground is flat.
        gravity = 9.80665 if bomb_model == "vertical_bomb" else 39.2266
        downward_speed = start_speed * 0.2
        fall_distance = height / 6.0
        impact_speed = math.hypot(downward_speed, math.sqrt(2.0 * gravity * fall_distance))
        flight_time = (2.0 * fall_distance / (impact_speed + downward_speed)
                       if fall_distance > 0 else 0.0)
        kick_distance = 20.0 * 6.0 * flight_time
        return launch, (
            target[0] + kick_distance * _spread_offset(min(89.0, spread_x), rng),
            target[1],
            target[2] + kick_distance * _spread_offset(min(89.0, spread_z), rng),
        )

    # ApplyDirectionalSpread samples independent offsets on the plane
    # perpendicular to the shot. Each muzzle aims in the vehicle's Y/Z plane.
    vertical, forward = target[1] - launch[1], target[2] - launch[2]
    reach = math.hypot(vertical, forward)
    if reach == 0.0:
        return shot
    shift_x = _spread_offset(spread_x, rng)
    shift_y = _spread_offset(spread_y, rng)
    direction = (shift_x, (vertical + forward * shift_y) / reach,
                 (forward - vertical * shift_y) / reach)
    distance = reach / math.hypot(*direction)
    if height > 0.0 and direction[1] > 0.0:
        distance = min(distance, height / direction[1])
    return launch, tuple(point + component * distance
                         for point, component in zip(launch, direction))


def _spread_offset(degrees: float, rng) -> float:
    return rng.uniform(-1.0, 1.0) * math.tan(math.radians(degrees)) if degrees > 0 else 0.0


def valid_size(shape: str, size) -> bool:
    """The engine's rule: three positive finite values, cone angles below 180."""

    if size is None or len(size) != 3:
        return False
    if not all(math.isfinite(value) and value > 0.0 for value in size):
        return False
    return size[0] < CONE_ANGLE_LIMIT and size[1] < CONE_ANGLE_LIMIT


def valid_dead_zone(value: float) -> bool:
    return math.isfinite(value) and 0.0 <= value <= MAX_DEAD_ZONE


def whole_dead_zone(value: float) -> float:
    """The dead zone is a whole distance: .5 and above rounds up, below rounds down."""
    return float(math.floor(float(value) + 0.5))


def valid_max_inclination(value: float) -> bool:
    return math.isfinite(value) and 0.0 <= value < MAX_INCLINATION_LIMIT


@dataclass(frozen=True)
class FireArea:
    """The four ``ai_fire_trigger_*`` values of a weapon; ``None`` / 0 means absent."""

    cone_vertical: tuple[float, float, float] | None = None
    cone_forward: tuple[float, float, float] | None = None
    dead_zone: float = 0.0
    max_inclination: float = 0.0

    def size(self, shape: str):
        return getattr(self, shape)

    def authored_shapes(self) -> tuple[str, ...]:
        return tuple(shape for shape in SHAPES if self.size(shape) is not None)

    def active_shape(self) -> str | None:
        """The volume the engine would use, or None when none/several are set."""

        shapes = self.authored_shapes()
        return shapes[0] if len(shapes) == 1 else None

    def with_size(self, shape: str, size) -> "FireArea":
        return replace(self, **{shape: None if size is None else tuple(float(v) for v in size)})

    def with_only(self, shape: str | None) -> "FireArea":
        """Keep a single volume (its size, or the guide default) and drop the others."""

        if shape is None:
            return replace(self, cone_vertical=None, cone_forward=None)
        size = self.size(shape) or DEFAULT_SIZES[shape]
        return self.with_only(None).with_size(shape, size)

    def is_empty(self) -> bool:
        return (not self.authored_shapes() and self.dead_zone <= 0.0
                and self.max_inclination <= 0.0)


def fire_area_from_values(values: dict[str, str]) -> FireArea:
    """Read the raw script values (lower-case key -> text) like the engine parser.

    ``0`` and invalid values leave a parameter absent; the engine logs a warning
    and disables it too.
    """

    area = FireArea()
    for shape, key in SHAPE_KEYS.items():
        raw = values.get(key)
        if raw is None or raw.strip() == "0":
            continue
        token = raw.strip().split(maxsplit=1)[0]
        try:
            size = tuple(float(part) for part in token.split("|"))
        except ValueError:
            continue
        if valid_size(shape, size):
            area = area.with_size(shape, size)
    for key, field, check in ((DEAD_ZONE_KEY, "dead_zone", valid_dead_zone),
                              (MAX_INCLINATION_KEY, "max_inclination", valid_max_inclination)):
        raw = values.get(key)
        if raw is None:
            continue
        try:
            number = float(raw.strip().split(maxsplit=1)[0])
        except (ValueError, IndexError):
            continue
        if check(number):
            if field == "dead_zone":
                number = whole_dead_zone(number)
            area = replace(area, **{field: number})
    return area


# -- geometry ---------------------------------------------------------------------------


def _axes(shape: str, tilt_deg: float = 0.0) -> tuple[Vec3, Vec3, Vec3]:
    """Axes (right, second cross-section, depth) of a volume in model space.

    The vertical volume stays plumb: depth goes down (+y) and the second axis is the
    heading (+z). A forward volume tilted by ``tilt_deg`` turns toward the ground.
    """

    if is_vertical(shape):
        return (1.0, 0.0, 0.0), (0.0, 0.0, 1.0), (0.0, 1.0, 0.0)
    tilt = math.radians(tilt_deg)
    c, s = math.cos(tilt), math.sin(tilt)
    return (1.0, 0.0, 0.0), (0.0, c, -s), (0.0, s, c)


def _layout(size) -> tuple[float, float, float]:
    """(tan of the half horizontal angle, tan of the half vertical angle, depth) of a cone."""

    return (math.tan(math.radians(size[0]) / 2.0), math.tan(math.radians(size[1]) / 2.0),
            size[2])


def _point(origin: Vec3, axes, along: Vec3) -> Vec3:
    return tuple(origin[i] + axes[0][i] * along[0] + axes[1][i] * along[1] + axes[2][i] * along[2]
                 for i in range(3))


def _cone_rim(origin: Vec3, axes, half_w: float, cone_y: float, x_span: tuple[float, float]):
    """Function (angle, distance) -> point of the cone surface at that distance."""

    min_x, max_x = x_span

    def rim(angle: float, distance: float) -> Vec3:
        cosine = math.cos(angle)
        return _point(origin, axes, ((min_x if cosine < 0.0 else max_x) + cosine * half_w * distance,
                                     math.sin(angle) * cone_y * distance, distance))

    return rim


def volume_faces(shape: str, size, dead_zone: float, origin: Vec3 = (0.0, 0.0, 0.0),
                 tilt_deg: float = 0.0,
                 x_span: tuple[float, float] = (0.0, 0.0)) -> list[list[Vec3]]:
    """Polygons that close one volume, for a translucent fill.

    Same geometry as ``volume_segments``: the two share the corner and rim helpers.
    """

    if not valid_size(shape, size):
        return []
    axes = _axes(shape, tilt_deg)
    half_w, cone_y, depth = _layout(size)
    near = dead_zone if 0.0 <= dead_zone < depth else 0.0
    rim = _cone_rim(origin, axes, half_w, cone_y, x_span)
    angles = [2.0 * math.pi * i / CONE_SEGMENTS for i in range(CONE_SEGMENTS + 1)]
    faces = [[rim(a, near), rim(a, depth), rim(b, depth), rim(b, near)]
             for a, b in zip(angles, angles[1:])]
    faces.append([rim(a, depth) for a in angles[:-1]])
    if near > 0.0:
        faces.append([rim(a, near) for a in angles[:-1]])
    return faces


def x_span_of(fire_x: float) -> tuple[float, float]:
    """Sideways extent of the muzzles of a unit: the engine uses +-|fire_x|."""

    side = abs(float(fire_x))
    return -side, side


def volume_segments(shape: str, size, dead_zone: float, origin: Vec3 = (0.0, 0.0, 0.0),
                    x_span: tuple[float, float] = (0.0, 0.0)) -> list[Segment]:
    """Lines of one volume, the same set the engine's New Debug draws.

    ``x_span`` is the sideways range of the unit's muzzles (fire_x): the volume is
    swept over it, so a wide rack gets a wider volume.
    """

    if not valid_size(shape, size):
        return []
    axes = _axes(shape)
    half_w, cone_y, depth = _layout(size)
    near = dead_zone if 0.0 <= dead_zone < depth else 0.0
    min_x, max_x = x_span
    segments: list[Segment] = []
    rim = _cone_rim(origin, axes, half_w, cone_y, x_span)
    for i in range(CONE_SEGMENTS):
        angle = 2.0 * math.pi * i / CONE_SEGMENTS
        following = 2.0 * math.pi * (i + 1) / CONE_SEGMENTS
        segments.append((rim(angle, depth), rim(following, depth)))
        if near > 0.0:
            segments.append((rim(angle, near), rim(following, near)))
        if i % (CONE_SEGMENTS // 4) == 0:
            segments.append((rim(angle, near), rim(angle, depth)))
    if max_x > min_x:
        segments.append((_point(origin, axes, (min_x, 0.0, near)),
                         _point(origin, axes, (max_x, 0.0, near))))
    return segments


def mirrored(segments, origin: Vec3) -> list[Segment]:
    """Lines turned upside down around the muzzle height: the upper half of a vertical_bomb cone."""

    return [tuple((point[0], 2.0 * origin[1] - point[1], point[2]) for point in segment)
            for segment in segments]


@dataclass(frozen=True)
class AreaHandle:
    """A grip on the volume: dragging it along ``axis`` changes one value."""

    key: str
    label: str
    point: Vec3
    axis: Vec3


def volume_handles(shape: str, size, dead_zone: float,
                   origin: Vec3 = (0.0, 0.0, 0.0),
                   x_span: tuple[float, float] = (0.0, 0.0)) -> list[AreaHandle]:
    if not valid_size(shape, size):
        return []
    axes = _axes(shape)
    half_w, cone_y, depth = _layout(size)
    near = dead_zone if 0.0 <= dead_zone < depth else 0.0
    max_x = x_span[1]
    grips = [
        ("angle_x", f"{format_number(size[0])}°", (max_x + half_w * depth, 0.0, depth), axes[0]),
        ("angle_y", f"{format_number(size[1])}°", (0.0, cone_y * depth, depth), axes[1]),
    ]
    for key, label, along, axis in tuple(grips):
        opposite = (x_span[0] - half_w * depth, 0.0, depth) if key == "angle_x" else (
            0.0, -along[1], depth)
        grips.append((key + "_opposite", label, opposite,
                      tuple(-component for component in axis)))
    grips.append(("depth", format_number(size[2]), (0.0, 0.0, depth), axes[2]))
    grips.append(("dead_zone", format_number(near, 0), (0.0, 0.0, near), axes[2]))
    return [AreaHandle(key, label, _point(origin, axes, along), axis)
            for key, label, along, axis in grips]


def _size_index(key: str) -> int:
    if key == "angle_x":
        return 0
    if key == "angle_y":
        return 1
    return 2  # depth


def dragged(shape: str, size, dead_zone: float, key: str, delta: float):
    """(size, dead_zone) after moving handle ``key`` by ``delta`` along its axis."""

    key = key.removesuffix("_opposite")
    values = list(size)
    if key == "dead_zone":
        depth = values[2]
        return tuple(values), whole_dead_zone(max(0.0, min(dead_zone + delta, depth - 1.0)))
    index = _size_index(key)
    if key == "depth":
        values[index] = max(1.0, round(values[index] + delta))
    else:
        depth = values[2]
        half = math.tan(math.radians(values[index]) / 2.0) * depth + delta
        values[index] = max(1.0, min(round(math.degrees(2.0 * math.atan2(half, depth))),
                                     CONE_ANGLE_LIMIT - 1.0))
    return tuple(values), dead_zone


def bounds_of(segments) -> tuple[Vec3, float]:
    """(centre, radius) of a set of lines, for framing the camera."""

    points = [point for segment in segments for point in segment]
    if not points:
        return (0.0, 0.0, 0.0), 1.0
    low = [min(point[i] for point in points) for i in range(3)]
    high = [max(point[i] for point in points) for i in range(3)]
    center = tuple((low[i] + high[i]) / 2.0 for i in range(3))
    radius = max(math.dist(low, high) / 2.0, 1.0)
    return center, radius
