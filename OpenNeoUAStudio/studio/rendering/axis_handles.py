"""In-viewport X/Y/Z move arrows shared by the Model Editor and the Sector Editor.

Handles are ``{axis: (center, tip)}`` in widget pixels. A handle is grabbed
along its shaft; the part next to the pivot is a dead zone, so the pivot
itself stays free for the viewport's own picking.
"""

from __future__ import annotations

import math

from PySide6.QtCore import QPointF, Qt
from PySide6.QtGui import QColor, QPainter, QPen

AXIS_HANDLE_LENGTH = 64.0
AXIS_HANDLE_DEAD_ZONE = 14.0
AXIS_HANDLE_GRAB_RADIUS = 7.0
AXIS_HANDLE_COLORS = {
    "X": QColor(240, 100, 100),
    "Y": QColor(110, 230, 110),
    "Z": QColor(110, 160, 250),
}


def axis_handles(center: QPointF, screen_vectors: dict, length: float = AXIS_HANDLE_LENGTH) -> dict:
    """Arrows of fixed pixel ``length`` along each projected axis direction.

    An axis pointing straight at the camera has no usable direction and gets no handle.
    """

    handles = {}
    for axis, (dx, dy) in screen_vectors.items():
        size = math.hypot(dx, dy)
        if size < 1e-6:
            continue
        handles[axis] = (center, QPointF(center.x() + dx / size * length, center.y() + dy / size * length))
    return handles


def distance_along_segment(point, start, end) -> tuple[float, float]:
    """Distance of ``point`` to the segment and how far along it (pixels)."""

    sx, sy = end.x() - start.x(), end.y() - start.y()
    length = math.hypot(sx, sy)
    if length < 1e-9:
        return math.inf, 0.0
    along = ((point.x() - start.x()) * sx + (point.y() - start.y()) * sy) / length
    along_clamped = max(0.0, min(length, along))
    px = start.x() + sx / length * along_clamped
    py = start.y() + sy / length * along_clamped
    return math.hypot(point.x() - px, point.y() - py), along


def axis_handle_at(point, handles: dict, dead_zone: float = AXIS_HANDLE_DEAD_ZONE,
                   grab_radius: float = AXIS_HANDLE_GRAB_RADIUS) -> str | None:
    """Axis handle under ``point``; the part near the pivot is skipped."""

    best = None
    point = QPointF(point)
    for axis, (center, tip) in handles.items():
        distance, along = distance_along_segment(point, center, tip)
        if along < dead_zone or distance > grab_radius:
            continue
        if best is None or distance < best[0]:
            best = (distance, axis)
    return best[1] if best is not None else None


def axis_drag_amount(start, current, screen_vector) -> float:
    """Units moved along an axis whose one unit spans ``screen_vector`` pixels."""

    dx, dy = screen_vector
    pixels_per_unit = dx * dx + dy * dy
    if pixels_per_unit < 1e-12:
        return 0.0
    return ((current.x() - start.x()) * dx + (current.y() - start.y()) * dy) / pixels_per_unit


def draw_axis_handles(painter: QPainter, handles: dict, hover: str | None = None,
                      to_target=None, colors: dict | None = None) -> None:
    """Draw each handle as a shaft with a filled arrow head; ``hover`` is lighter and thicker.

    A thin dark halo under the shaft and arrow head keeps them readable over a
    busy background, such as a turret-limit ring's guide lines.
    """

    colors = colors or AXIS_HANDLE_COLORS
    to_target = to_target or (lambda point: point)
    halo = QColor(0, 0, 0, 150)
    for axis, (center, tip) in handles.items():
        color = colors[axis]
        hovered = axis == hover
        start, end = to_target(center), to_target(tip)
        shaft_width = 3.4 if hovered else 2.2
        painter.setPen(QPen(halo, shaft_width + 1.8))
        painter.drawLine(start, end)
        painter.setPen(QPen(color.lighter(130) if hovered else color, shaft_width))
        painter.drawLine(start, end)
        direction = end - start
        length = math.hypot(direction.x(), direction.y())
        if length < 1e-9:
            continue
        ux, uy = direction.x() / length, direction.y() / length
        head = 11.0 if hovered else 9.0
        base = QPointF(end.x() - ux * head, end.y() - uy * head)
        arrow_points = [
            end,
            QPointF(base.x() - uy * head * 0.45, base.y() + ux * head * 0.45),
            QPointF(base.x() + uy * head * 0.45, base.y() - ux * head * 0.45),
        ]
        painter.setPen(QPen(halo, 1.6))
        painter.setBrush(Qt.BrushStyle.NoBrush)
        painter.drawPolygon(arrow_points)
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(color.lighter(130) if hovered else color)
        painter.drawPolygon(arrow_points)
