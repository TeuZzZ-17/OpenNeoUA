"""Pure projected geometry for the outline editor: magnetic snap and mirror moves.

All coordinates are local X/Z; the snap metric is screen pixels. Mirror matching
is geometric and independent of zoom, placement, and canvas size.
"""
from __future__ import annotations

import math

ProjectedPoint = tuple[float, float]
MirrorGuide = tuple[ProjectedPoint, ProjectedPoint, bool]


def _close(a: ProjectedPoint, b: ProjectedPoint) -> bool:
    return abs(a[0] - b[0]) <= 1e-6 and abs(a[1] - b[1]) <= 1e-6


def collapses_edge(points, edges, moved, *, baseline=None):
    """Detect only newly collapsed projected connections, not legacy overlaps."""
    before = points if baseline is None else baseline
    for a, b in edges:
        if a == b or (a not in moved and b not in moved):
            continue
        if _close(before[a], before[b]):
            continue
        if _close(moved.get(a, points[a]), moved.get(b, points[b])):
            return True
    return False


def _swap_axes(point: ProjectedPoint) -> ProjectedPoint:
    return point[1], point[0]


def _match_mirror_vertices(points, scale=1.0, edges=()):
    """Conservative mutual-nearest pairing; never classify a narrow pair as axis.

    ``scale`` is retained for existing callers but deliberately not used. Match
    exact pairs at any zoom; allow small model-relative authoring differences.
    Ambiguous duplicate projected vertices stay unpaired unless their graph
    degree disambiguates them. No topology or vertex indices are rewritten.
    """
    if not points:
        return {}, set()
    span = max(max(p[a] for p in points) - min(p[a] for p in points) for a in (0, 1))
    epsilon = max(1e-9, span * 1e-7)
    tolerance = max(epsilon, span * 0.03)
    center = {i for i, p in enumerate(points) if abs(p[0]) <= epsilon}
    left = [i for i, p in enumerate(points) if p[0] < -epsilon]
    right = [i for i, p in enumerate(points) if p[0] > epsilon]
    neighbours = [set() for _ in points]
    for a, b in edges:
        if a != b and 0 <= a < len(points) and 0 <= b < len(points):
            neighbours[a].add(b)
            neighbours[b].add(a)
    candidates = {i: [] for i in left + right}
    for a in left:
        for b in right:
            error = math.hypot(points[a][0] + points[b][0], points[a][1] - points[b][1])
            # A match cannot be more inaccurate than the width of the pair.
            limit = min(tolerance, 0.5 * (abs(points[a][0]) + abs(points[b][0])))
            if error <= limit:
                degree_error = abs(len(neighbours[a]) - len(neighbours[b]))
                candidates[a].append((error, degree_error, b))
                candidates[b].append((error, degree_error, a))
    best = {}
    for index, choices in candidates.items():
        if not choices:
            continue
        choices.sort()
        error, degree, target = choices[0]
        # Resolve geometric ties using the degree, not the order of the file.
        near = [c for c in choices if c[0] <= error + epsilon]
        degree = min(c[1] for c in near)
        near = [c for c in near if c[1] == degree]
        if len(near) == 1:
            best[index] = near[0][2]
    return {i: j for i, j in best.items() if best.get(j) == i}, center


def _choose_mirror_axis(points, scale=1.0, edges=()):
    edges = tuple(edges)
    candidates = []
    for axis, coords in enumerate((points, [_swap_axes(p) for p in points])):
        pairs, center = _match_mirror_vertices(coords, scale, edges)
        error = sum(math.hypot(coords[i][0] + coords[j][0], coords[i][1] - coords[j][1])
                    for i, j in pairs.items() if i < j)
        candidates.append((axis, pairs, center, error))
    axis, pairs, center, _ = min(candidates, key=lambda c: (-len(c[1]), c[3], c[0]))
    return axis, pairs, center


def _apply_mirror_positions(
    source_positions: dict[int, tuple[float, float]],
    pair_map: dict[int, int],
    center_indices: set[int],
    drag_start_points: dict[int, tuple[float, float]],
) -> tuple[dict[int, tuple[float, float]], list[MirrorGuide]]:
    """Return one symmetric move, including counterpart vertices and guides."""
    positions = dict(source_positions)
    guides: list[MirrorGuide] = []
    source_indices = set(source_positions)
    processed_pairs: set[tuple[int, int]] = set()

    for index in sorted(source_indices):
        point = source_positions[index]
        # A vertex on the axis stays on it: it can only slide along Z.
        if index in center_indices:
            positions[index] = (0.0, point[1])
            continue

        partner = pair_map.get(index)
        if partner is None:
            mirror_target = (-point[0], point[1])
            guides.append((positions[index], mirror_target, False))
            continue

        pair_key = (min(index, partner), max(index, partner))
        if pair_key in processed_pairs:
            continue
        processed_pairs.add(pair_key)

        if partner in source_indices:
            # Both sides are being dragged: average them so the pair stays
            # exactly mirrored. The side each vertex started on is preserved.
            partner_point = source_positions[partner]
            shared_z = (point[1] + partner_point[1]) * 0.5
            # Project the two requested positions onto the mirrored constraint.
            # Unlike averaging absolute values, this does not bounce after crossing.
            index_started_left = (
                drag_start_points.get(index, point)[0]
                <= drag_start_points.get(partner, partner_point)[0]
            )
            half_width = max(0.0, (partner_point[0] - point[0]) * 0.5
                             if index_started_left else (point[0] - partner_point[0]) * 0.5)
            if index_started_left:
                positions[index] = (-half_width, shared_z)
                positions[partner] = (half_width, shared_z)
            else:
                positions[index] = (half_width, shared_z)
                positions[partner] = (-half_width, shared_z)
            guides.append((positions[index], positions[partner], True))
            continue

        start_x = drag_start_points.get(index, point)[0]
        x = min(0.0, point[0]) if start_x < 0 else max(0.0, point[0])
        positions[index] = (x, point[1])
        mirror_target = (-x, point[1])
        positions[partner] = mirror_target
        guides.append((positions[index], mirror_target, True))

    return positions, guides



def _axis_aligned_line_snap_candidates(
    points: list[ProjectedPoint],
    edges: list[tuple[int, int]],
    moved_indices: set[int],
    moving_point: ProjectedPoint,
    threshold: float,
) -> tuple[
    list[tuple[float, float, ProjectedPoint, tuple[int, int]]],
    list[tuple[float, float, ProjectedPoint, tuple[int, int]]],
]:
    """Return X/Z snap targets from stable near-vertical/horizontal edges."""
    x_candidates: list[tuple[float, float, ProjectedPoint, tuple[int, int]]] = []
    z_candidates: list[tuple[float, float, ProjectedPoint, tuple[int, int]]] = []
    moving_x, moving_z = moving_point
    orientation_tolerance = max(0.001, threshold * 0.25)

    for first, second in edges:
        if first in moved_indices or second in moved_indices:
            continue
        if not (0 <= first < len(points) and 0 <= second < len(points)):
            continue
        first_point = points[first]
        second_point = points[second]
        delta_x = abs(second_point[0] - first_point[0])
        delta_z = abs(second_point[1] - first_point[1])
        edge = (min(first, second), max(first, second))

        vertical_tolerance = min(orientation_tolerance, max(delta_z, 0.001) * 0.05)
        if delta_z > 0.001 and delta_x <= vertical_tolerance:
            line_x = (first_point[0] + second_point[0]) * 0.5
            min_z, max_z = sorted((first_point[1], second_point[1]))
            if min_z - threshold <= moving_z <= max_z + threshold:
                target = (line_x, min(max(moving_z, min_z), max_z))
                x_candidates.append((abs(line_x - moving_x), line_x, target, edge))

        horizontal_tolerance = min(orientation_tolerance, max(delta_x, 0.001) * 0.05)
        if delta_x > 0.001 and delta_z <= horizontal_tolerance:
            line_z = (first_point[1] + second_point[1]) * 0.5
            min_x, max_x = sorted((first_point[0], second_point[0]))
            if min_x - threshold <= moving_x <= max_x + threshold:
                target = (min(max(moving_x, min_x), max_x), line_z)
                z_candidates.append((abs(line_z - moving_z), line_z, target, edge))

    return x_candidates, z_candidates




def snap_vertex(points, edges, index, requested, scales, excluded=()):
    """Snap to stable vertices, origin and axis-aligned edges in screen space.

    Try full point targets first, then independent axes. Every candidate is
    checked against all connected endpoints before being accepted; a fallback
    cannot create a second collapse while fixing the first one.
    """
    sx, sz = (max(abs(s), 1e-9) for s in scales)
    moving = (requested[0] * sx, requested[1] * sz)
    stable = set(excluded) | {index}
    pixel_points = [(x * sx, z * sz) for x, z in points]
    connected = {b if a == index else a for a, b in edges if index in (a, b)} - {index}
    # Already overlapping edges are allowed to remain as authored.
    forbidden = [points[i] for i in connected if not _close(points[index], points[i])] if index >= 0 else []
    def valid(p):
        local = (p[0] / sx, p[1] / sz)
        return not any(_close(local, q) for q in forbidden)
    anchors = [((0.0, 0.0), 'origin')]
    anchors += [(p, f'v{i}') for i, p in enumerate(pixel_points) if i not in stable]
    full = []
    axes = [[], []]
    for p, label in anchors:
        dx, dz = abs(p[0] - moving[0]), abs(p[1] - moving[1])
        if math.hypot(dx, dz) <= 14:
            full.append((math.hypot(dx, dz), p, label))
        for axis, d in enumerate((dx, dz)):
            if d <= 12:
                axes[axis].append((d, p[axis], label))
    for _, p, label in sorted(full):
        if valid(p):
            return (p[0] / sx, p[1] / sz), f'Auto Align: X→{label}, Z→{label}'
    lines = _axis_aligned_line_snap_candidates(pixel_points, edges, stable, moving, 10.0)
    for axis in (0, 1):
        axes[axis] += [(d, v, f'line v{e[0]}-v{e[1]}') for d, v, _, e in lines[axis] if d <= 10]
        # Keep one best anchor for each coordinate, then allow an unsnapped axis.
        unique = {}
        for item in sorted(axes[axis]):
            unique.setdefault(item[1], item)
        axes[axis] = list(unique.values())
        axes[axis].append((14.0, moving[axis], ''))
    # Only combinations that improve the current best can win. Normally the
    # first combination wins; dense geometry with collisions remains bounded.
    best = None
    for dx, x, lx in axes[0]:
        if best is not None and dx + axes[1][0][0] > best[0]:
            break
        for dz, z, lz in axes[1]:
            cost = dx + dz
            if best is not None and cost >= best[0]:
                break
            if valid((x, z)):
                best = (cost, x, z, lx, lz)
                break
    if best is None:
        return (points[index] if index >= 0 else requested), ''
    _, x, z, lx, lz = best
    labels = [f'{name}→{label}' for name, label in zip(('X', 'Z'), (lx, lz)) if label]
    return (x / sx, z / sz), ('Auto Align: ' + ', '.join(labels) if labels else '')
