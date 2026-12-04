"""HUD outline editor data: point and state types, undo session, reference layers and 2D geometry helpers."""

from __future__ import annotations

import math
from PySide6.QtCore import QPointF, QRectF
from dataclasses import dataclass
from studio.formats.sklt import OutlineGroup, SkltModel


ProjectedPoint = tuple[float, float]


EditablePoint = tuple[float, float, float]


StatePoint2D = tuple[int, int]


StatePoint3D = tuple[float, float, float]


HUD_PROJECTION_AXES = (0, 2)


@dataclass(frozen=True)
class EditorState:
    mode: str
    points_2d: tuple[StatePoint2D, ...]
    points_3d: tuple[StatePoint3D, ...]
    groups: tuple[tuple[int, ...], ...]
    selected_index: int
    selected_indices: tuple[int, ...]
    selected_edges: tuple[tuple[int, int], ...]


@dataclass(frozen=True)
class ClipboardPayload:
    points: tuple[EditablePoint, ...]
    groups: tuple[tuple[int, ...], ...]


@dataclass(frozen=True)
class HistoryEdit:
    before: EditorState
    after: EditorState


def _state_signature(state: EditorState) -> tuple:
    """Geometry part of a state: what decides whether a document is dirty."""
    return (state.mode, state.points_2d, state.points_3d, state.groups)


@dataclass
class OutlineSession:
    """One complete wireframe document, kept aside while another one is edited.

    The editor shows one document at a time; a session holds everything it
    needs to resume another one later (geometry, undo/redo, saved state).
    """

    model: SkltModel
    state: EditorState
    loaded_state: EditorState
    clean_signature: tuple
    undo_stack: list[HistoryEdit]
    redo_stack: list[HistoryEdit]

    @property
    def is_dirty(self) -> bool:
        return _state_signature(self.state) != self.clean_signature


@dataclass(frozen=True)
class ReferenceLayer:
    """A wireframe drawn read-only beside the edited one (points already placed).

    A layer that is not ``selectable`` is only a guide (dashed, never activated).
    """

    label: str
    points: tuple[ProjectedPoint, ...]
    groups: tuple[tuple[int, ...], ...]
    selectable: bool = True


def _group_edges(groups, point_count: int) -> list[tuple[int, int]]:
    """Connections of polygon groups: a group of 3+ vertices is closed."""
    edges: list[tuple[int, int]] = []
    for group in groups:
        valid_group = [index for index in group if 0 <= index < point_count]
        pairs = list(zip(valid_group, valid_group[1:]))
        if len(valid_group) > 2:
            pairs.append((valid_group[-1], valid_group[0]))
        edges.extend(pairs)
    return edges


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
        edge = _edge_key(first, second)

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


def _deleted_links_message(removed_links: int, removed_vertices: int) -> str:
    message = f"Deleted {removed_links} link(s)"
    if removed_vertices:
        message += f" and {removed_vertices} vertex/vertices"
    return message


def _points_center(points: list[ProjectedPoint]) -> ProjectedPoint:
    if not points:
        return (0.0, 0.0)
    return (sum(point[0] for point in points) / len(points), sum(point[1] for point in points) / len(points))


def _edge_key(first: int, second: int) -> tuple[int, int]:
    return (first, second) if first <= second else (second, first)


def _segment_intersects_rect(start: QPointF, end: QPointF, rect: QRectF) -> bool:
    if rect.contains(start) or rect.contains(end):
        return True

    top_left = rect.topLeft()
    top_right = rect.topRight()
    bottom_right = rect.bottomRight()
    bottom_left = rect.bottomLeft()
    return (
        _segments_intersect(start, end, top_left, top_right)
        or _segments_intersect(start, end, top_right, bottom_right)
        or _segments_intersect(start, end, bottom_right, bottom_left)
        or _segments_intersect(start, end, bottom_left, top_left)
    )


def _segments_intersect(a: QPointF, b: QPointF, c: QPointF, d: QPointF) -> bool:
    def orientation(p: QPointF, q: QPointF, r: QPointF) -> float:
        return (q.y() - p.y()) * (r.x() - q.x()) - (q.x() - p.x()) * (r.y() - q.y())

    def on_segment(p: QPointF, q: QPointF, r: QPointF) -> bool:
        return (
            min(p.x(), r.x()) - 0.000001 <= q.x() <= max(p.x(), r.x()) + 0.000001
            and min(p.y(), r.y()) - 0.000001 <= q.y() <= max(p.y(), r.y()) + 0.000001
        )

    o1 = orientation(a, b, c)
    o2 = orientation(a, b, d)
    o3 = orientation(c, d, a)
    o4 = orientation(c, d, b)

    if o1 * o2 < 0 and o3 * o4 < 0:
        return True
    if abs(o1) <= 0.000001 and on_segment(a, c, b):
        return True
    if abs(o2) <= 0.000001 and on_segment(a, d, b):
        return True
    if abs(o3) <= 0.000001 and on_segment(c, a, d):
        return True
    if abs(o4) <= 0.000001 and on_segment(c, b, d):
        return True
    return False


def _distance_sq_to_segment(point: QPointF, start: QPointF, end: QPointF) -> float:
    vx = end.x() - start.x()
    vy = end.y() - start.y()
    wx = point.x() - start.x()
    wy = point.y() - start.y()
    length_sq = vx * vx + vy * vy
    if length_sq <= 0.000001:
        dx = point.x() - start.x()
        dy = point.y() - start.y()
        return dx * dx + dy * dy
    t = max(0.0, min(1.0, (wx * vx + wy * vy) / length_sq))
    closest_x = start.x() + t * vx
    closest_y = start.y() + t * vy
    dx = point.x() - closest_x
    dy = point.y() - closest_y
    return dx * dx + dy * dy


def _nice_grid_step(raw_step: float) -> float:
    if raw_step <= 0.0 or not math.isfinite(raw_step):
        return 10.0
    exponent = math.floor(math.log10(raw_step))
    base = 10.0 ** exponent
    fraction = raw_step / base
    if fraction <= 1.0:
        nice = 1.0
    elif fraction <= 2.0:
        nice = 2.0
    elif fraction <= 5.0:
        nice = 5.0
    else:
        nice = 10.0
    return nice * base


def _average_y(points: list[EditablePoint]) -> float:
    if not points:
        return 0.0
    return sum(point[1] for point in points) / len(points)


def _clamp_byte(value: int) -> int:
    return max(0, min(255, int(value)))


def _outline_line_count(groups: list[OutlineGroup]) -> int:
    line_count = 0
    for group in groups:
        if len(group) == 2:
            line_count += 1
        elif len(group) > 2:
            line_count += len(group)
    return line_count
