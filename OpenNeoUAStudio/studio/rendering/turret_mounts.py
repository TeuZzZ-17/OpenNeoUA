"""Turret mount gizmo shared by the Sector Editor Buildings tab and the Entity Designer Gun Points.

One mount is drawn the same way in both editors: a dashed stem to the ground, the
direction line, the role badge (flak, radar, power...) and a tag. The selected mount
gets the X/Y/Z move arrows (``axis_handles``) and the turn arrows (``direction_handles``);
a turn always lands on one of the eight script directions, a click is one step.
"""

from __future__ import annotations

from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import QBrush, QColor, QPainter, QPen

from entity_designer.gun_direction import GUN_DIRECTION_SEQUENCE, gun_direction_index
from map_editor.ui.game_icons import MAP_BADGE_SIZE, draw_game_badge
from studio.rendering.direction_handles import aim_direction, step_direction

# Turret roles (engine gun_type) and their labels.
GUN_SUBTYPE_LABELS: dict[str, str] = {
    "flak": "Flak", "mg": "MG", "radar": "Radar", "power": "Power",
    "spawner": "Spawner", "dummy": "Dummy", "vehicle": "Vehicle",
}
# Original game icons of the Map Editor (TYPE_NS / MAPCUR64) and the in-game spawner status icon.
_BADGE_KIND = {"flak": "flak", "mg": "flak", "radar": "radar", "power": "power",
               "spawner": "spawner", "dummy": "flak", "vehicle": "flak"}
# Passive or non-gun mounts get the greyed badge, like unowned buildings on the map.
_GREY_KINDS = ("dummy", "vehicle")
BADGE_GREY = QColor(150, 150, 150)

MOUNT_AXES = {"X": (1.0, 0.0, 0.0), "Y": (0.0, 1.0, 0.0), "Z": (0.0, 0.0, 1.0)}
# One click on a turn arrow: one of the eight script directions.
MOUNT_TURN_STEP = 360.0 / len(GUN_DIRECTION_SEQUENCE)
SELECTED_DIRECTION_COLOR = QColor(75, 190, 255)


def normalize_gun_subtype(info, fallback_model: str = "") -> str:
    """Resolve the display/icon subtype for a gun/module/vehicle entry."""
    if info is not None:
        return info.effective_gun_type
    if fallback_model.casefold() == "radar":
        return "radar"
    return "flak"


def gun_subtype_label(kind: str) -> str:
    return GUN_SUBTYPE_LABELS.get(kind, (kind or "flak").title())


def draw_gun_badge(painter: QPainter, center: QPointF, size: float, kind: str,
                   color: QColor, selected: bool = False) -> None:
    """Map Editor badge (faction circle + original icon) for a mounted turret role."""
    kind = (kind or "flak").casefold()
    tone = BADGE_GREY if kind in _GREY_KINDS else QColor(color)
    try:
        drawn = draw_game_badge(painter, center, size, _BADGE_KIND.get(kind, "flak"), tone, 0.0)
    except RuntimeError:  # no game installation chosen yet
        drawn = False
    painter.save()
    painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
    radius = size * 0.5625
    if not drawn:
        painter.setPen(QPen(tone, 1.4))
        glow = QColor(tone)
        glow.setAlpha(90)
        painter.setBrush(glow)
        painter.drawEllipse(center, radius, radius)
        painter.setPen(QColor(255, 255, 255))
        painter.drawText(QRectF(center.x() - radius, center.y() - radius, radius * 2, radius * 2),
                         Qt.AlignmentFlag.AlignCenter, gun_subtype_label(kind)[:1])
    if selected:
        painter.setPen(QPen(QColor(255, 255, 255, 230), 2.0))
        painter.setBrush(Qt.BrushStyle.NoBrush)
        painter.drawEllipse(center, radius + 2.5, radius + 2.5)
    painter.restore()


def mount_axis_vectors(project, position, length: float = 100.0):
    """Screen point of ``position`` and the pixels of one unit along X/Y/Z there.

    ``project`` maps a point of the editor's own space to a ``QPointF`` (or ``None``).
    Returns ``(None, {})`` when the mount is off screen.
    """

    center = project(tuple(position))
    if center is None:
        return None, {}
    vectors = {}
    for axis, unit in MOUNT_AXES.items():
        tip = project(tuple(p + u * length for p, u in zip(position, unit)))
        if tip is not None:
            vectors[axis] = ((tip.x() - center.x()) / length, (tip.y() - center.y()) / length)
    return center, vectors


def turn_mount(direction, side: str, x_axis, z_axis) -> tuple[float, float, float] | None:
    """``direction`` turned one step toward ``side``, on the eight script directions."""
    return snap_mount_direction(step_direction(direction, side, x_axis, z_axis, MOUNT_TURN_STEP))


def aim_mount(direction, offset_x: float, offset_z: float) -> tuple[float, float, float] | None:
    """``direction`` aimed along the horizontal offset, on the eight script directions."""
    aimed = aim_direction(direction, offset_x, offset_z)
    return None if aimed is None else snap_mount_direction(aimed)


def snap_mount_direction(direction) -> tuple[float, float, float] | None:
    """Nearest script direction (vanilla 1/0/-1 form); the vertical part is kept."""
    dx, dy, dz = (float(value) for value in direction)
    index = gun_direction_index(dx, dz)
    if index is None:
        return None
    x, z = GUN_DIRECTION_SEQUENCE[index]
    return x, round(dy, 3), z


def draw_turret_mount(painter: QPainter, position: QPointF, tip: QPointF | None, kind: str,
                      color: QColor, tag: str, *, base: QPointF | None = None,
                      primary: bool = False, selected: bool = False) -> None:
    """One mount: dashed stem from ``base``, direction line to ``tip``, role badge and tag."""

    painter.save()
    painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
    line = QColor(SELECTED_DIRECTION_COLOR) if primary else QColor(color)
    if base is not None:
        stem = QColor(line)
        stem.setAlpha(120)
        painter.setPen(QPen(stem, 1, Qt.PenStyle.DashLine))
        painter.drawLine(base, position)
    if tip is not None:
        painter.setPen(QPen(line, 2.6 if primary else 1.8))
        painter.drawLine(position, tip)
        painter.setBrush(QBrush(line))
        radius = 3.0 if primary else 2.2
        painter.drawEllipse(tip, radius, radius)
    badge = MAP_BADGE_SIZE * (1.12 if primary else 1.0)
    draw_gun_badge(painter, position, badge, kind, color, selected=selected)
    radius = badge * 0.5625
    painter.setPen(QColor(255, 255, 255) if selected else color)
    painter.drawText(QRectF(position.x() + radius + 4, position.y() - 10, 56, 18),
                     Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter, tag)
    painter.restore()
