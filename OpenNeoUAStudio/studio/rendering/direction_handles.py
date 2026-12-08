"""In-viewport turn arrows for a turret direction, shared by the Sector Editor and the Entity Designer.

Handles are ``{"ccw" | "cw": (center, tip)}`` in widget pixels, one on each
side of the projected direction line. A click turns the direction one step
toward the clicked side; a drag aims it at the pointer on the mount's
horizontal plane. Everything here works on screen points and plain vectors;
each viewport supplies its own projection.
"""

from __future__ import annotations

import math

from PySide6.QtCore import QPointF, Qt
from PySide6.QtGui import QBrush, QColor, QPainter, QPen, QPolygonF

DIRECTION_HANDLE_MIN_LINE = 10.0
DIRECTION_DRAG_THRESHOLD = 4.0
_HANDLE_COLOR = QColor(140, 220, 255, 235)
_HANDLE_HOVER_COLOR = QColor(255, 255, 255)
_HANDLE_OUTLINE = QColor(15, 20, 28, 220)


def direction_handles(origin: QPointF, tip: QPointF) -> dict:
    """Turn arrows flanking the screen line ``origin -> tip``; none when the line is too short."""

    vx, vy = tip.x() - origin.x(), tip.y() - origin.y()
    length = math.hypot(vx, vy)
    if length < DIRECTION_HANDLE_MIN_LINE:
        return {}
    fx, fy = vx / length, vy / length
    nx, ny = -fy, fx
    anchor = QPointF(origin.x() + vx * 0.72, origin.y() + vy * 0.72)
    c_ccw = QPointF(anchor.x() + nx * 16.0, anchor.y() + ny * 16.0)
    t_ccw = QPointF(c_ccw.x() + (nx * 0.8 - fx * 0.4) * 10.0, c_ccw.y() + (ny * 0.8 - fy * 0.4) * 10.0)
    c_cw = QPointF(anchor.x() - nx * 16.0, anchor.y() - ny * 16.0)
    t_cw = QPointF(c_cw.x() - (nx * 0.8 + fx * 0.4) * 10.0, c_cw.y() - (ny * 0.8 + fy * 0.4) * 10.0)
    return {"ccw": (c_ccw, t_ccw), "cw": (c_cw, t_cw)}


def direction_handle_at(point, handles: dict) -> str | None:
    """Side of the turn arrow under ``point``, if any."""

    point = QPointF(point)
    for side, (center, tip) in handles.items():
        mid = QPointF((center.x() + tip.x()) * 0.5, (center.y() + tip.y()) * 0.5)
        if (mid - point).manhattanLength() <= 13.0 or (tip - point).manhattanLength() <= 11.0:
            return side
    return None


def draw_direction_handles(painter: QPainter, handles: dict, active: str | None = None) -> None:
    """Draw the turn arrows; ``active`` (hovered or dragged side) is highlighted."""

    for side, (center, tip) in handles.items():
        color = _HANDLE_HOVER_COLOR if side == active else _HANDLE_COLOR
        dx, dy = tip.x() - center.x(), tip.y() - center.y()
        length = math.hypot(dx, dy) or 1.0
        ux, uy = dx / length, dy / length
        px, py = -uy, ux
        head = QPolygonF([
            tip,
            QPointF(tip.x() - ux * 6.5 + px * 4.2, tip.y() - uy * 6.5 + py * 4.2),
            QPointF(tip.x() - ux * 6.5 - px * 4.2, tip.y() - uy * 6.5 - py * 4.2),
        ])
        painter.setPen(QPen(_HANDLE_OUTLINE, 3.4))
        painter.drawLine(center, tip)
        painter.setPen(QPen(color, 2.0, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
        painter.drawLine(center, tip)
        painter.setPen(QPen(_HANDLE_OUTLINE, 1.0))
        painter.setBrush(QBrush(color))
        painter.drawPolygon(head)


def _unit(direction) -> tuple[float, float, float]:
    dx, dy, dz = (float(value) for value in direction)
    norm = math.sqrt(dx * dx + dy * dy + dz * dz)
    if not math.isfinite(norm) or norm < 1e-9:
        return 0.0, 0.0, 1.0
    return dx / norm, dy / norm, dz / norm


def _turned(direction, degrees: float) -> tuple[float, float, float]:
    ux, uy, uz = _unit(direction)
    if math.hypot(ux, uz) < 1e-6:
        ux, uz = 0.0, 1.0
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    return _unit((ux * c - uz * s, uy, ux * s + uz * c))


def step_direction(direction, side: str, x_axis, z_axis, degrees: float) -> tuple[float, float, float]:
    """``direction`` turned ``degrees`` around the vertical axis toward the clicked ``side``.

    ``x_axis``/``z_axis`` are the screen pixels of one unit along +X/+Z at the
    mount, so the turn follows the screen whatever the camera handedness.
    """

    def screen(vec):
        return (vec[0] * x_axis[0] + vec[2] * z_axis[0], vec[0] * x_axis[1] + vec[2] * z_axis[1])

    fx, fy = screen(_unit(direction))
    normal = (-fy, fx) if side == "ccw" else (fy, -fx)
    turned = _turned(direction, degrees)
    tx, ty = screen(turned)
    if (tx - fx) * normal[0] + (ty - fy) * normal[1] < 0.0:
        turned = _turned(direction, -degrees)
    return tuple(round(value, 3) for value in turned)


def screen_plane_offset(origin: QPointF, point, x_axis, z_axis) -> tuple[float, float] | None:
    """World X/Z offset from the mount to the screen ``point``, linearised at the mount.

    For viewports without a ground pick; ``None`` when the plane is seen edge-on.
    """

    det = x_axis[0] * z_axis[1] - x_axis[1] * z_axis[0]
    if abs(det) < 1e-9:
        return None
    sx, sy = point.x() - origin.x(), point.y() - origin.y()
    return (sx * z_axis[1] - sy * z_axis[0]) / det, (x_axis[0] * sy - x_axis[1] * sx) / det


def aim_direction(direction, offset_x: float, offset_z: float) -> tuple[float, float, float] | None:
    """``direction`` turned to point along the horizontal offset, keeping its elevation.

    ``None`` when the offset is too short to give a heading.
    """

    length = math.hypot(offset_x, offset_z)
    if length < 1e-4:
        return None
    _ux, uy, _uz = _unit(direction)
    uy = max(-0.98, min(0.98, uy))
    horizontal = math.sqrt(max(0.0, 1.0 - uy * uy))
    return (round(offset_x / length * horizontal, 3), round(uy, 3),
            round(offset_z / length * horizontal, 3))
