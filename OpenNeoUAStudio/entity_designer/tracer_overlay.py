"""Animated still-position preview of a weapon's tracer for the views outside the effects scene.

The head stays at ``tracer_pos_xyz``; the trail runs ``size_z`` behind it. With Play the trail shows
what the game draws: head/tail size and tint, glow, width pulse and the flowing trail noise.
"""

from __future__ import annotations

import math

from entity_designer import destruction_fx as fx
from entity_designer import tracer_noise

MAX_SLICES = 8


def _lerp(a, b, t):
    return a + (b - a) * t


def _unit(vector):
    length = math.sqrt(sum(c * c for c in vector))
    return tuple(c / length for c in vector) if length > 1e-6 else (0.0, 0.0, 1.0)


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


class TracerPreview:
    """Tracer of one weapon; ``layers(time_ms)`` gives what to draw at that moment."""

    def __init__(self, spec, mesh_triangles, speed: float):
        self.spec = spec
        self.mesh = mesh_triangles  # triangles of the unit mesh, z in -0.5..0.5
        self.speed = speed
        self.animated = spec.noise_rate > 0 or (spec.pulse_rate > 0 and spec.pulse_speed > 0)

    def _pulse(self, time_ms):
        spec = self.spec
        if spec.pulse_rate <= 0 or spec.pulse_speed <= 0:
            return 1.0
        phase = time_ms * 0.001 * spec.pulse_speed * 2.0 * math.pi
        return max(0.1, 1.0 + math.sin(phase) * min(0.9, spec.pulse_rate * 0.1))

    def layers(self, time_ms: float):
        """[(triangles, (r, g, b), alpha, additive)] drawn back to front."""

        spec = self.spec
        head_tint = spec.tint_head or spec.tint
        tail_tint = spec.tint_tail or spec.tint
        head_x = spec.size_x if spec.head_size is None else spec.head_size
        head_y = spec.size_y if spec.head_size is None else spec.head_size
        tail_x = spec.size_x if spec.tail_size is None else spec.tail_size
        tail_y = spec.size_y if spec.tail_size is None else spec.tail_size
        tapered = (abs(head_x - tail_x) > 1e-4 or abs(head_y - tail_y) > 1e-4
                   or tuple(head_tint) != tuple(tail_tint))
        count = 1
        if tapered:
            count = max(count, 12)
        if spec.noise_rate > 0:
            count = max(count, 24)
        count = min(count, MAX_SLICES)

        pulse = self._pulse(time_ms)
        travel = time_ms * 0.001 * self.speed
        glow = min(1.0, spec.glow_rate * 0.1)
        head_z = spec.pos[2]
        tail_z = head_z - spec.size_z

        def point_at(fraction):
            z = _lerp(tail_z, head_z, fraction)
            base = (spec.pos[0], spec.pos[1], z)
            # The trail is cut from a shot that moves: sample the engine noise at its world spot.
            shift = tracer_noise.noise_offset(
                (0.0, 0.0, 1.0), (base[0], base[1], z + travel), spec.noise_rate, fraction)
            return tuple(b + n for b, n in zip(base, shift))

        base, extra = [], []
        for part in range(count):
            low, high = part / count, (part + 1) / count
            start, end = point_at(low), point_at(high)
            direction = _unit(tuple(b - a for a, b in zip(start, end)))
            length = math.dist(start, end)
            if length <= 0.01:
                continue
            middle = (low + high) * 0.5
            size_x = _lerp(tail_x, head_x, middle) * pulse
            size_y = _lerp(tail_y, head_y, middle) * pulse
            if size_x <= 0.01 and size_y <= 0.01:
                continue
            reference = (0.0, -1.0, 0.0) if abs(direction[1]) < 0.95 else (1.0, 0.0, 0.0)
            axis_x = _unit(_cross(reference, direction))
            axis_y = _cross(direction, axis_x)
            center = tuple((a + b) * 0.5 for a, b in zip(start, end))

            def place(point):
                x, y, z = point
                return tuple(center[i] + axis_x[i] * x * size_x + axis_y[i] * y * size_y
                             + direction[i] * z * length for i in range(3))

            triangles = [tuple(place(vertex) for vertex in triangle) for triangle in self.mesh]
            tint = tuple(_lerp(a, b, middle) for a, b in zip(tail_tint, head_tint))
            rgb = tuple(int(c) for c in tint[:3])
            base.append((triangles, rgb, tint[3] / 255.0, False))
            if glow > 0:
                extra.append((triangles, rgb, glow * tint[3] / 255.0, True))
        return base + extra


def static_tracer(values, script_path, base_path):
    """TracerPreview of a weapon definition, or None without a usable tracer mesh."""

    from entity_designer.script_model import _load_3ds_family, _resolve_data_asset_path

    spec = fx.parse_tracer(values) if values else None
    if spec is None:
        return None
    path = _resolve_data_asset_path(spec.mesh, script_path, base_path)
    if path is None or path.suffix.casefold() != ".3ds":
        return None
    try:
        family = _load_3ds_family(path)
    except (OSError, ValueError):
        return None
    triangles = []
    for obj in family.all_objects():
        skeleton = obj.skeleton
        if skeleton is None:
            continue
        points = skeleton.points
        for polygon in skeleton.polygons:
            if len(polygon) < 3 or max(polygon) >= len(points):
                continue
            for index in range(1, len(polygon) - 1):
                triangles.append((points[polygon[0]], points[polygon[index]],
                                  points[polygon[index + 1]]))
    if not triangles:
        return None
    try:
        speed = float(str(values.get("start_speed", "")).split("~")[0].strip())
    except ValueError:
        speed = 400.0
    if not math.isfinite(speed) or speed <= 0:
        speed = 400.0
    return TracerPreview(spec, triangles, min(speed, 3000.0))
