"""Collision viewport overlays and hit tests: forward arrow, grid, collision rings, fire points/area, gun points and turret limits."""

from __future__ import annotations

import math
from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import QColor, QFont, QFontMetricsF, QPainter, QPen, QPolygonF
from entity_designer import fire_area as fa
from studio.rendering.axis_handles import axis_handles, draw_axis_handles
from studio.rendering.direction_handles import direction_handles, draw_direction_handles
from studio.rendering.turret_mounts import draw_turret_mount, mount_axis_vectors
from entity_designer.widgets import (
    _point_segment_distance,
    FIRE_POINT_COLOR,
    GUN_POINT_COLOR,
    TURRET_DOWN_COLOR,
    TURRET_SIDE_COLOR,
    TURRET_UP_COLOR,
)
from entity_designer.script_model import (
    _clamp_gun_angle,
    _number,
    CollisionSphere,
    GUN_FREE_SIDE_THRESHOLD,
    turret_limit_grid,
    TurretLimits,
)


# Camera-space depth beyond which AssetViewport's projection folds points
# back (its denominator is clamped); shapes are cut here before projecting.
_NEAR_CAMERA_Z = 3.65


def _near_clip_segment(a, b):
    """Part of a camera-space segment in front of the near plane, or None."""

    a_in, b_in = a[2] < _NEAR_CAMERA_Z, b[2] < _NEAR_CAMERA_Z
    if a_in and b_in:
        return a, b
    if not a_in and not b_in:
        return None
    ratio = (_NEAR_CAMERA_Z - a[2]) / (b[2] - a[2])
    cut = tuple(a[axis] + (b[axis] - a[axis]) * ratio for axis in range(3))
    return (a, cut) if a_in else (cut, b)


def _near_clip_polygon(points):
    """Sutherland-Hodgman cut of a camera-space polygon at the near plane."""

    clipped = []
    for index, current in enumerate(points):
        previous = points[index - 1]
        current_in = current[2] < _NEAR_CAMERA_Z
        if current_in != (previous[2] < _NEAR_CAMERA_Z):
            ratio = (_NEAR_CAMERA_Z - previous[2]) / (current[2] - previous[2])
            clipped.append(tuple(previous[axis] + (current[axis] - previous[axis]) * ratio
                                 for axis in range(3)))
        if current_in:
            clipped.append(current)
    return clipped

class _ViewportOverlaysMixin:
    def _draw_forward_arrow(self, painter: QPainter) -> None:
        if self._forward_arrow_points() is None:
            return
        origin = self._camera_vertex((0.0, 0.0, 0.0))
        forward = self._camera_vertex((0.0, 0.0, 1.0))
        dx = forward[0] - origin[0]
        dy = -(forward[1] - origin[1])
        dz = forward[2] - origin[2]
        side = math.hypot(dx, dy)
        axis_length = math.hypot(side, dz)
        depth_view = axis_length > 0 and side / axis_length < 0.12
        caption = ("TOWARD VIEW" if dz > 0 else "AWAY FROM VIEW") if depth_view else ""
        title_font = QFont(painter.font())
        title_font.setBold(True)
        title_font.setPointSizeF(9.0)
        detail_font = QFont(title_font)
        detail_font.setBold(False)
        detail_font.setPointSizeF(8.0)
        title_metrics = QFontMetricsF(title_font)
        detail_metrics = QFontMetricsF(detail_font)
        text_width = max(title_metrics.horizontalAdvance("FRONT +Z"),
                         detail_metrics.horizontalAdvance(caption))
        text_height = title_metrics.height() + (detail_metrics.height() if caption else 0)
        box_height = max(32.0, text_height) + 8.0
        box = QRectF(10.0, self.height() - 10.0 - box_height,
                     8.0 + 32.0 + 7.0 + text_width + 8.0, box_height)
        painter.save()
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        painter.setPen(QPen(QColor(83, 105, 120), 1.0))
        painter.setBrush(QColor(20, 26, 34, 235))
        painter.drawRoundedRect(box, 6, 6)
        center = QPointF(box.left() + 24.0, box.center().y())
        color = QColor(FIRE_POINT_COLOR)
        painter.setPen(QPen(color, 2.5))
        painter.setBrush(color)
        if depth_view:
            painter.setBrush(Qt.BrushStyle.NoBrush)
            painter.drawEllipse(center, 12, 12)
            if dz > 0:
                painter.setBrush(color)
                painter.drawEllipse(center, 3.5, 3.5)
            else:
                painter.drawLine(center + QPointF(-5, -5), center + QPointF(5, 5))
                painter.drawLine(center + QPointF(-5, 5), center + QPointF(5, -5))
        elif side > 0:
            ux, uy = dx / side, dy / side
            def point(along, across):
                return QPointF(center.x() + (ux * along - uy * across) * 0.85,
                               center.y() + (uy * along + ux * across) * 0.85)
            painter.setPen(QPen(QColor(55, 15, 20), 1.0))
            painter.drawPolygon(QPolygonF([
                point(-17, -3), point(4, -3), point(4, -8),
                point(18, 0), point(4, 8), point(4, 3), point(-17, 3),
            ]))
        text_x = box.left() + 8.0 + 32.0 + 7.0
        title_y = box.center().y() - text_height / 2.0 + title_metrics.ascent()
        painter.setFont(title_font)
        painter.setPen(QColor(255, 215, 215))
        painter.drawText(QPointF(text_x, title_y), "FRONT +Z")
        if caption:
            painter.setFont(detail_font)
            painter.drawText(QPointF(text_x, title_y + title_metrics.height()), caption)
        painter.restore()

    def set_gun_points(
            self, points: list[tuple[float, float, float]],
            directions: list[tuple[float, float, float]] | None = None,
            selected: int = -1, kinds: list[str] | None = None) -> None:
        self._gun_kinds = list(kinds or ())
        self._gun_points = [
            tuple(float(value) for value in point) for point in points
        ]
        raw_directions = directions or []
        self._gun_directions = [
            tuple(float(value) for value in direction)
            for direction in raw_directions
        ]
        if len(self._gun_directions) < len(self._gun_points):
            self._gun_directions.extend(
                [(0.0, 0.0, 0.0)]
                * (len(self._gun_points) - len(self._gun_directions)))
        self._gun_point_selected = (
            selected if 0 <= selected < len(self._gun_points) else -1)
        self.update()

    def set_gun_points_visible(self, visible: bool) -> None:
        self._gun_points_visible = bool(visible)
        self.update()

    def set_turret_limits(
            self, origin, direction, limits: TurretLimits | None) -> None:
        if limits is None:
            self._turret_limits = None
        else:
            self._turret_limits = (
                tuple(float(value) for value in origin),
                tuple(float(value) for value in direction),
                _clamp_gun_angle("side", limits.side),
                _clamp_gun_angle("up", limits.up),
                _clamp_gun_angle("down", limits.down),
            )
        self.update()

    def set_turret_limits_visible(self, visible: bool) -> None:
        self._turret_limits_visible = bool(visible)
        self.update()

    def set_collision_spheres(
        self, spheres: list[CollisionSphere], selected: int = -1,
        selected_indices: set[int] | None = None,
    ) -> None:
        self._collision_spheres = list(spheres)
        if selected_indices is None:
            selected_indices = {selected} if selected >= 0 else set()
        self._collision_selected_indices = {
            int(index) for index in selected_indices
            if 0 <= int(index) < len(self._collision_spheres)
        }
        self._collision_selected = (
            selected if selected in self._collision_selected_indices
            else min(self._collision_selected_indices, default=-1)
        )
        self.update()

    def _sphere_selection_in_box(self, rect: QRectF) -> set[int]:
        """Return visible sphere centres inside the shared marquee rectangle."""

        hits: set[int] = set()
        normalized = rect.normalized()
        for index, sphere in enumerate(self._collision_spheres):
            if not self._is_sphere_drawn(sphere):
                continue
            center = self._project_visible_world(sphere.center)
            if center is not None and normalized.contains(center):
                hits.add(index)
        return hits

    def set_collision_category_visible(self, category: str, visible: bool):
        self._collision_show[category] = bool(visible)
        self.update()

    def set_model_visible(self, visible: bool):
        self._collision_show_model = bool(visible)
        self.update()

    def set_textures_visible(self, visible: bool):
        self.set_mode("textured" if visible else "solid")

    def _ground_grid_spec(self) -> tuple[float, float, float]:
        if self._fx_active or self._fire_area_visible:
            return 0.0, 0.0, 2000.0
        size = 1.4 / max(abs(self._scale), 1e-9)
        return self._center[0], self._center[2], size

    def _draw_grid(self, painter: QPainter, target: QRectF, camera: dict) -> None:
        """Draw a fixed Y=0 ground plane instead of a model-centered grid."""

        # Destruction FX always needs the ground, weapons included.
        if not ((self._ground_alignment_available or self._fx_active
                 or self._fire_area_visible)
                and self._ground_alignment_source_loaded
                and self._ground_simulation_visible):
            return
        center_x, center_z, size = self._ground_grid_spec()
        corners_world = (
            (center_x - size, 0.0, center_z - size),
            (center_x + size, 0.0, center_z - size),
            (center_x + size, 0.0, center_z + size),
            (center_x - size, 0.0, center_z + size),
        )
        # The plane can reach behind the camera. Every shape is cut at the
        # near plane before projecting; projecting points behind the camera
        # would fold them back and draw stray lines across the viewport.
        corners = _near_clip_polygon(
            [self._camera_vertex(point, camera) for point in corners_world])
        if len(corners) >= 3:
            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(QColor(34, 118, 132, 42))
            painter.drawPolygon(QPolygonF([
                self._project(point, target, camera) for point in corners]))

        steps = 8
        for i in range(-steps, steps + 1):
            offset = i * size / steps
            major = i == 0
            painter.setPen(QPen(
                QColor(70, 170, 180, 150 if major else 86),
                1.25 if major else 0.8,
            ))
            for start, end in (
                ((center_x + offset, 0.0, center_z - size),
                 (center_x + offset, 0.0, center_z + size)),
                ((center_x - size, 0.0, center_z + offset),
                 (center_x + size, 0.0, center_z + offset)),
            ):
                segment = _near_clip_segment(
                    self._camera_vertex(start, camera),
                    self._camera_vertex(end, camera))
                if segment is not None:
                    painter.drawLine(
                        self._project(segment[0], target, camera),
                        self._project(segment[1], target, camera))

    def _is_sphere_drawn(self, sphere: CollisionSphere) -> bool:
        return (
            sphere.visible and self._collision_show.get(sphere.category, True)
            and sphere.radius > 0 and math.isfinite(sphere.radius)
        )

    def _ring_world_points(
            self, sphere: CollisionSphere, axis: int
    ) -> list[tuple[float, float, float]]:
        points = []
        for step in range(self.RING_SEGMENTS + 1):
            angle = 2.0 * math.pi * step / self.RING_SEGMENTS
            ca = math.cos(angle) * sphere.radius
            sa = math.sin(angle) * sphere.radius
            if axis == 0:
                world = (sphere.x + ca, sphere.y + sa, sphere.z)
            elif axis == 1:
                world = (sphere.x + ca, sphere.y, sphere.z + sa)
            else:
                world = (sphere.x, sphere.y + ca, sphere.z + sa)
            points.append(world)
        return points

    def _ring_points(self, sphere: CollisionSphere, axis: int):
        # Public/test helper retains the historical projected-point contract.
        return [
            self._project(self._camera_vertex(world))
            for world in self._ring_world_points(sphere, axis)
        ]

    @staticmethod
    def _camera_point_is_projectable(camera_point) -> bool:
        # AssetViewport uses a camera distance of 4 and clamps its denominator
        # at 0.2. OpenNeoUA F10 instead drops points behind the near plane.
        # Applying the equivalent rejection here prevents large AoE spheres
        # from producing diagonal lines across the entire viewport.
        return 4.0 - float(camera_point[2]) > 0.2

    def _project_visible_world(self, world):
        camera_point = self._camera_vertex(world)
        if not self._camera_point_is_projectable(camera_point):
            return None
        screen = self._project(camera_point)
        # OpenNeoUA F10 also rejects projected points beyond a small screen
        # margin, then restarts the ring at the next valid point. Without
        # this guard, very large AoE radii can still draw long cross-screen
        # chords even though the world-space radius itself is correct.
        margin = 64.0
        if not (-margin <= screen.x() <= self.width() + margin
                and -margin <= screen.y() <= self.height() + margin):
            return None
        return screen

    def _screen_radius(self, sphere: CollisionSphere) -> float:
        center = self._project(self._camera_vertex(sphere.center))
        samples = [
            self._project(self._camera_vertex((
                sphere.x + sphere.radius, sphere.y, sphere.z))),
            self._project(self._camera_vertex((
                sphere.x, sphere.y + sphere.radius, sphere.z))),
            self._project(self._camera_vertex((
                sphere.x, sphere.y, sphere.z + sphere.radius))),
        ]
        return max(
            math.hypot(point.x() - center.x(), point.y() - center.y())
            for point in samples)

    def _sphere_hit_candidates(self, point: QPointF) -> list[int]:
        candidates: list[tuple[float, float, int]] = []
        for index, sphere in enumerate(self._collision_spheres):
            if not self._is_sphere_drawn(sphere):
                continue
            center = self._project(self._camera_vertex(sphere.center))
            center_distance = math.hypot(
                point.x() - center.x(), point.y() - center.y())
            screen_radius = self._screen_radius(sphere)
            ring_distance = math.inf
            for axis in range(3):
                points = self._ring_points(sphere, axis)
                for start, end in zip(points, points[1:]):
                    ring_distance = min(
                        ring_distance,
                        _point_segment_distance(point, start, end),
                    )
            tolerance = max(12.0, min(24.0, 10.0 + screen_radius * 0.08))
            center_tolerance = max(
                14.0, min(24.0, 11.0 + screen_radius * 0.10))
            center_hit = center_distance <= center_tolerance
            if ring_distance <= tolerance or center_hit:
                score = min(
                    ring_distance,
                    center_distance if center_hit else math.inf,
                )
                depth = self._camera_vertex(sphere.center)[2]
                candidates.append((score, -depth, index))
        candidates.sort()
        return [item[2] for item in candidates]

    def _hit_sphere(self, point: QPointF, *, cycle: bool = True) -> int:
        candidates = tuple(self._sphere_hit_candidates(point))
        if not candidates:
            self._pick_cycle_point = None
            self._pick_cycle_candidates = ()
            self._pick_cycle_offset = -1
            return -1
        if not cycle:
            return candidates[0]
        same_point = self._pick_cycle_point is not None and math.hypot(
            point.x() - self._pick_cycle_point.x(),
            point.y() - self._pick_cycle_point.y(),
        ) <= 6.0
        if same_point and candidates == self._pick_cycle_candidates:
            self._pick_cycle_offset = (
                self._pick_cycle_offset + 1) % len(candidates)
        else:
            self._pick_cycle_point = QPointF(point)
            self._pick_cycle_candidates = candidates
            self._pick_cycle_offset = 0
        return candidates[self._pick_cycle_offset]

    def keyPressEvent(self, event) -> None:  # noqa: N802
        if self._cockpit_preview_active and not (
                event.modifiers() & (
                    Qt.KeyboardModifier.ControlModifier
                    | Qt.KeyboardModifier.AltModifier
                    | Qt.KeyboardModifier.MetaModifier)):
            directions = {
                Qt.Key.Key_Left: (-1, 0, 0),
                Qt.Key.Key_Right: (1, 0, 0),
                Qt.Key.Key_Up: (0, 0, 1),
                Qt.Key.Key_Down: (0, 0, -1),
                Qt.Key.Key_PageUp: (0, -1, 0),
                Qt.Key.Key_PageDown: (0, 1, 0),
            }
            direction = directions.get(event.key())
            if direction is not None:
                self.cockpitNudgeRequested.emit(direction)
                event.accept()
                return
        if (self._collision_selected >= 0
                or self._fire_point_selected >= 0
                or self._gun_point_selected >= 0
                or (self._fire_area_visible and self._fire_area_handle)) and not (
                event.modifiers() & (
                    Qt.KeyboardModifier.ControlModifier
                    | Qt.KeyboardModifier.AltModifier
                    | Qt.KeyboardModifier.MetaModifier)):
            directions = {
                Qt.Key.Key_Left: (-1, 0, 0),
                Qt.Key.Key_Right: (1, 0, 0),
                Qt.Key.Key_Up: (0, 0, -1),
                Qt.Key.Key_Down: (0, 0, 1),
                Qt.Key.Key_PageUp: (0, -1, 0),
                Qt.Key.Key_PageDown: (0, 1, 0),
            }
            direction = directions.get(event.key())
            if direction is not None:
                self.sphereNudgeRequested.emit(direction)
                event.accept()
                return
        super().keyPressEvent(event)

    def _draw_collision_rings(
        self, painter: QPainter, sphere: CollisionSphere, pen: QPen,
    ) -> None:
        painter.setPen(pen)
        for axis in range(3):
            projected = [
                self._project_visible_world(world)
                for world in self._ring_world_points(sphere, axis)
            ]
            for start, end in zip(projected, projected[1:]):
                # Match OpenNeoUA's F10 conversion: a segment is emitted only
                # when both endpoints survive near-plane projection.
                if start is not None and end is not None:
                    painter.drawLine(start, end)

    def _draw_ground_alignment_overlay(self, painter: QPainter) -> None:
        if not (self._ground_alignment_available
                and self._ground_alignment_source_loaded):
            return
        camera = self._camera_state()
        target = QRectF(self.rect())
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        if self._ground_simulation_visible:
            _center_x, _center_z, size = self._ground_grid_spec()
            label_world = (
                self._center[0] - size, 0.0, self._center[2] - size)
            label_point = self._project(
                self._camera_vertex(label_world), target, camera)
            painter.setPen(QPen(QColor(125, 225, 230, 230), 1.2))
            painter.drawText(
                label_point + QPointF(8.0, -8.0),
                "Ground Simulation / Y = 0",
            )

        if not (self._ground_alignment_authored and self._overeof_visible):
            return
        origin_world = (0.0, self.overeof_preview_offset, 0.0)
        ground_world = (0.0, 0.0, 0.0)
        origin = self._project(
            self._camera_vertex(origin_world), target, camera)
        ground = self._project(
            self._camera_vertex(ground_world), target, camera)
        pen = QPen(QColor(255, 190, 80, 235), 2.2)
        pen.setStyle(Qt.PenStyle.DashLine)
        painter.setPen(pen)
        painter.drawLine(origin, ground)
        painter.setBrush(QColor(255, 190, 80, 235))
        painter.drawEllipse(origin, 4.0, 4.0)
        painter.drawEllipse(ground, 4.0, 4.0)
        midpoint = QPointF(
            (origin.x() + ground.x()) * 0.5,
            (origin.y() + ground.y()) * 0.5,
        )
        painter.drawText(
            midpoint + QPointF(7.0, -6.0),
            f"overeof = {_number(self._overeof)}",
        )

    def _fire_point_screen_positions(self):
        return [self._project_visible_world(point) for point in self._fire_points]

    def _hit_fire_point(self, point: QPointF) -> int:
        if not (self._ground_alignment_source_loaded
                and self._fire_points_visible):
            return -1
        candidates = []
        for index, screen in enumerate(self._fire_point_screen_positions()):
            if screen is None:
                continue
            distance = math.hypot(point.x() - screen.x(), point.y() - screen.y())
            if distance <= 16.0:
                candidates.append((distance, index))
        if getattr(self, "_fire_point_mirrored", False):
            x, y, z = self._fire_points[0]
            screen = self._project_visible_world((-x, y, z))
            if screen is not None:
                distance = math.hypot(point.x() - screen.x(), point.y() - screen.y())
                if distance <= 16.0:
                    candidates.append((distance, 0))
        return min(candidates)[1] if candidates else -1

    @staticmethod
    def _draw_fire_marker(
            painter: QPainter, screen: QPointF, pen: QPen,
            brush: QColor, extent: float) -> None:
        painter.setPen(pen)
        painter.setBrush(brush)
        painter.drawEllipse(screen, extent * 0.6, extent * 0.6)
        painter.drawLine(
            QPointF(screen.x() - extent, screen.y()),
            QPointF(screen.x() + extent, screen.y()))
        painter.drawLine(
            QPointF(screen.x(), screen.y() - extent),
            QPointF(screen.x(), screen.y() + extent))

    def _draw_fire_points_overlay(self, painter: QPainter) -> None:
        if not (self._ground_alignment_source_loaded
                and self._fire_points_visible and self._fire_points):
            return
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        fill = QColor(
            FIRE_POINT_COLOR.red(), FIRE_POINT_COLOR.green(),
            FIRE_POINT_COLOR.blue(), 225)
        rack_selected = (
            self._fire_point_selected >= 0 and len(self._fire_points) > 1)
        labels = []
        for index, screen in enumerate(self._fire_point_screen_positions()):
            if screen is None:
                continue
            is_primary = index == self._fire_point_selected
            if is_primary or rack_selected:
                self._draw_fire_marker(
                    painter, screen,
                    QPen(QColor(255, 255, 255),
                         6.0 if is_primary else 4.5),
                    QColor(255, 255, 255, 235),
                    11.0 if is_primary else 10.5)
            self._draw_fire_marker(
                painter, screen, QPen(FIRE_POINT_COLOR, 2.4), fill, 10.0)
            labels.append((screen, index + 1, is_primary or rack_selected, False))
        if getattr(self, "_fire_point_mirrored", False):
            x, y, z = self._fire_points[0]
            screen = self._project_visible_world((-x, y, z))
            if screen is not None:
                ghost = QColor(FIRE_POINT_COLOR)
                ghost.setAlpha(140)
                pen = QPen(ghost, 2.4, Qt.PenStyle.DashLine)
                self._draw_fire_marker(painter, screen, pen, ghost, 10.0)
                labels.append((screen, 1, False, True))

        groups = []
        for screen, number, selected, ghost in labels:
            group = next((group for group in groups if any(
                math.hypot(screen.x() - point.x(), screen.y() - point.y()) < 24
                for point, _number, _selected, _ghost in group)), None)
            if group is None:
                group = []
                groups.append(group)
            group.append((screen, number, selected, ghost))

        occupied = []
        metrics = self.fontMetrics()
        for group in groups:
            numbers = sorted({item[1] for item in group})
            ranges = []
            first = last = numbers[0]
            for number in numbers[1:]:
                if number == last + 1:
                    last = number
                else:
                    ranges.append(f"F{first}–F{last}" if first != last else f"F{first}")
                    first = last = number
            ranges.append(f"F{first}–F{last}" if first != last else f"F{first}")
            label = ", ".join(ranges)
            position = group[0][0] + QPointF(9.0, -9.0)
            bounds = QRectF(metrics.boundingRect(label)).translated(position)
            while any(bounds.intersects(other) for other in occupied):
                position += QPointF(0, metrics.height() + 2)
                bounds = QRectF(metrics.boundingRect(label)).translated(position)
            occupied.append(bounds)
            color = (QColor(255, 255, 255) if any(item[2] for item in group)
                     else QColor(FIRE_POINT_COLOR))
            if all(item[3] for item in group):
                color.setAlpha(140)
            painter.setPen(QPen(color, 1.5))
            painter.drawText(position, label)

    def set_fire_area(self, area: fa.FireArea, shape: str | None,
                      handle: str = "", *, origin=(0.0, 0.0, 0.0),
                      x_span=(0.0, 0.0), focus=(), tilt=True,
                      both_ways=False) -> None:
        """Volume to draw; ``origin`` is the muzzle, ``x_span`` the muzzle range
        sideways, ``focus`` extra points (unit, target) kept in frame and ``tilt``
        whether the firing unit uses the max tilt (flying units only). ``both_ways``
        also draws the vertical cone upward (vertical_bomb)."""

        self._fire_area_tilt = bool(tilt)
        self._fire_area_both_ways = bool(both_ways)
        self._fire_area = area
        self._fire_area_shape = shape
        self._fire_area_handle = handle
        self._fire_area_muzzle = tuple(origin)
        self._fire_area_x_span = tuple(x_span)
        self._fire_area_focus = [tuple(point) for point in focus]
        self.update()

    def set_fire_area_visible(self, visible: bool) -> None:
        self._fire_area_visible = bool(visible)
        if not visible:
            self._fire_area_drag = None
        self.update()

    def _fire_area_origin(self) -> tuple[float, float, float]:
        return self._fire_area_muzzle

    def _fire_area_handles(self) -> list[fa.AreaHandle]:
        shape = self._fire_area_shape
        size = self._fire_area.size(shape) if shape else None
        if size is None:
            return []
        return fa.volume_handles(
            shape, size, self._fire_area.dead_zone, self._fire_area_origin(),
            self._fire_area_x_span)

    def _fire_area_lines(self) -> list[fa.Segment]:
        """Lines of every authored volume. The tilt is not a second volume: it is only
        drawn as the translucent fill (``_draw_fire_area_tilt_fill``)."""

        area, origin = self._fire_area, self._fire_area_origin()
        lines = []
        for shape in area.authored_shapes():
            segments = fa.volume_segments(
                shape, area.size(shape), area.dead_zone, origin, self._fire_area_x_span)
            lines += segments
            if self._fire_area_both_ways and fa.is_vertical(shape):
                lines += fa.mirrored(segments, origin)
        return lines

    def _fire_area_tilt_shown(self, shape: str) -> bool:
        return (self._fire_area_tilt and not fa.is_vertical(shape)
                and self._fire_area.max_inclination > 0.0)

    def _fire_area_tilt_faces(self) -> list[list[fa.Vec3]]:
        """Polygons of the volume at every downward tilt up to the limit, for the translucent fill."""

        area, origin = self._fire_area, self._fire_area_origin()
        faces = []
        for shape in area.authored_shapes():
            if not self._fire_area_tilt_shown(shape):
                continue
            for step in range(1, self.FIRE_AREA_TILT_STEPS + 1):
                faces += fa.volume_faces(
                    shape, area.size(shape), area.dead_zone, origin,
                    area.max_inclination * step / self.FIRE_AREA_TILT_STEPS,
                    self._fire_area_x_span)
        return faces

    def _draw_fire_area_tilt_fill(self, painter: QPainter) -> None:
        """Translucent fill of the tilted volume, far faces first so overlaps stay readable."""

        drawn = []
        for face in self._fire_area_tilt_faces():
            camera = [self._camera_vertex(point) for point in face]
            if not all(self._camera_point_is_projectable(point) for point in camera):
                continue
            depth = sum(4.0 - point[2] for point in camera) / len(camera)
            drawn.append((depth, QPolygonF([self._project(point) for point in camera])))
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(self.FIRE_AREA_TILT_FILL)
        for _depth, polygon in sorted(drawn, key=lambda item: -item[0]):
            painter.drawPolygon(polygon)

    def frame_fire_area(self, unit_only: bool = False) -> None:
        """Move the camera so the whole volume, the unit and the ground are visible;
        ``unit_only`` closes in on the unit and its fire point instead."""

        segments = self._fire_area_lines()
        if not segments:
            return
        points = [(point, point) for point in self._fire_area_focus]
        # The tilted fill is part of what the volume covers.
        points += [(point, point) for face in self._fire_area_tilt_faces() for point in face]
        if unit_only:
            center, radius = fa.bounds_of(
                [(point, point) for point in (*self._fire_area_focus[:1], self._fire_area_muzzle)])
            radius = max(radius * 2.5, 120.0)
        else:
            center, radius = fa.bounds_of(segments + points)
        self._center = center
        self._scale = 1.0 / radius
        self._zoom = 1.0
        self._pan = QPointF(0.0, 0.0)
        self.update()

    def _fire_area_segment_screen(self, start, end):
        clipped = _near_clip_segment(
            self._camera_vertex(start), self._camera_vertex(end))
        if clipped is None:
            return None
        return self._project(clipped[0]), self._project(clipped[1])

    def _draw_fire_area_overlay(self, painter: QPainter) -> None:
        if not (self._fire_area_visible and self._ground_alignment_source_loaded):
            return
        painter.save()
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        self._draw_fire_area_tilt_fill(painter)
        # Crisp one-pixel style lines, like the engine's debug overlay.
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, False)
        painter.setPen(QPen(self.FIRE_AREA_COLOR, 1.5))
        for start, end in self._fire_area_lines():
            screen = self._fire_area_segment_screen(start, end)
            if screen is not None:
                painter.drawLine(*screen)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        radius = self.FIRE_AREA_HANDLE_RADIUS
        visible = []
        for handle in self._fire_area_handles():
            screen = self._project_visible_world(handle.point)
            if screen is not None:
                visible.append((handle, screen))
        labels = self._fire_area_label_positions(painter, visible)
        for handle, screen in visible:
            selected = handle.key == self._fire_area_handle
            if selected:
                painter.setPen(QPen(QColor(255, 255, 255), 3.0))
                painter.setBrush(QColor(255, 255, 255, 235))
                painter.drawRect(QRectF(
                    screen.x() - radius - 2, screen.y() - radius - 2,
                    2 * radius + 4, 2 * radius + 4))
            painter.setPen(QPen(QColor(30, 22, 12), 1.5))
            painter.setBrush(self.FIRE_AREA_COLOR)
            painter.drawRect(QRectF(
                screen.x() - radius * 0.7, screen.y() - radius * 0.7,
                radius * 1.4, radius * 1.4))
            painter.setPen(QPen(
                QColor(255, 255, 255) if selected else self.FIRE_AREA_COLOR, 1.5))
            text, baseline = labels[handle.key]
            painter.drawText(baseline, text)
        painter.restore()

    def _fire_area_handle_text(self, handle: fa.AreaHandle) -> str:
        if handle.key == "dead_zone":
            return f"{handle.key} {round(self._fire_area.dead_zone)}"
        return f"{handle.key.removesuffix('_opposite')} {handle.label}"

    def _fire_area_label_positions(self, painter: QPainter, visible) -> dict:
        """{handle key: (text, baseline point)} with labels kept apart.

        Grips can sit close together on screen (depending on the camera angle), so each
        label tries a few spots around its grip and takes the first one that touches
        no grip square, no earlier label and stays inside the view. The selected grip
        chooses first so its label stays next to it.
        """

        metrics = painter.fontMetrics()
        radius = self.FIRE_AREA_HANDLE_RADIUS
        taken = [QRectF(s.x() - radius - 2, s.y() - radius - 2, 2 * radius + 4, 2 * radius + 4)
                 for _handle, s in visible]
        view = QRectF(self.rect())
        height = metrics.height()
        placed = {}
        ordered = sorted(visible, key=lambda item: item[0].key != self._fire_area_handle)
        for handle, screen in ordered:
            text = self._fire_area_handle_text(handle)
            width = metrics.horizontalAdvance(text)
            gap = radius + 3.0
            spots = [(gap, -gap + height * .3), (gap, gap + height * .7),
                     (-gap - width, -gap + height * .3), (-gap - width, gap + height * .7),
                     (-width / 2, -gap - 2), (-width / 2, gap + height)]
            for level in range(1, 6):
                spots += [(gap, -gap + height * .3 - level * height),
                          (-gap - width, -gap + height * .3 - level * height),
                          (gap, gap + height * .7 + level * height),
                          (-gap - width, gap + height * .7 + level * height)]
            choice = None
            for dx, dy in spots:
                baseline = screen + QPointF(dx, dy)
                box = QRectF(baseline.x(), baseline.y() - metrics.ascent(), width, height)
                if view.contains(box) and not any(box.adjusted(-2, -1, 2, 1).intersects(t) for t in taken):
                    choice = baseline, box
                    break
            if choice is None:
                baseline = screen + QPointF(*spots[0])
                choice = baseline, QRectF(baseline.x(), baseline.y() - metrics.ascent(), width, height)
            taken.append(choice[1])
            placed[handle.key] = (text, choice[0])
        return placed

    def _hit_fire_area_handle(self, point: QPointF) -> str:
        if not (self._fire_area_visible and self._ground_alignment_source_loaded):
            return ""
        best = (self.FIRE_AREA_HANDLE_RADIUS + 5.0, "")
        for handle in self._fire_area_handles():
            screen = self._project_visible_world(handle.point)
            if screen is None:
                continue
            distance = math.hypot(point.x() - screen.x(), point.y() - screen.y())
            if distance <= best[0]:
                best = (distance, handle.key)
        return best[1]

    def _begin_fire_area_drag(self, key: str, position: QPointF) -> None:
        handle = next(h for h in self._fire_area_handles() if h.key == key)
        # Pixels covered on screen by one world unit along the grip's axis.
        reach = 100.0
        start = self._project(self._camera_vertex(handle.point))
        end = self._project(self._camera_vertex(tuple(
            handle.point[i] + handle.axis[i] * reach for i in range(3))))
        per_unit = (end - start) / reach
        self._fire_area_handle = key
        self._fire_area_drag = (key, QPointF(position), per_unit)
        self.fireAreaHandlePicked.emit(key)
        self.fireAreaDragStarted.emit(key)

    def _update_fire_area_drag(self, position: QPointF) -> None:
        key, press, per_unit = self._fire_area_drag
        length_sq = per_unit.x() ** 2 + per_unit.y() ** 2
        if length_sq < 1e-9:
            return
        moved = position - press
        delta = (moved.x() * per_unit.x() + moved.y() * per_unit.y()) / length_sq
        self.fireAreaDragged.emit(key, delta)

    def _gun_point_screen_positions(self):
        return [self._project_visible_world(point) for point in self._gun_points]

    def _hit_gun_point(self, point: QPointF) -> int:
        if not (self._ground_alignment_source_loaded
                and self._gun_points_visible):
            return -1
        candidates = []
        for index, screen in enumerate(self._gun_point_screen_positions()):
            if screen is None:
                continue
            distance = math.hypot(point.x() - screen.x(), point.y() - screen.y())
            if distance <= 16.0:
                candidates.append((distance, index))
        return min(candidates)[1] if candidates else -1

    def _gun_direction_tip(self, index: int):
        """Model-space end of the short direction arrow drawn on a gun point."""

        dx, dy, dz = self._gun_directions[index]
        length = math.sqrt(dx * dx + dy * dy + dz * dz)
        if not (math.isfinite(length) and length > 1e-9):
            return None
        scale = 55.0 / length
        x, y, z = self._gun_points[index]
        return x + dx * scale, y + dy * scale, z + dz * scale

    def _gun_direction_axes(self):
        """Selected gun point on screen and the pixels of one model unit along +X/+Z there."""

        x, y, z = self._gun_points[self._gun_point_selected]
        origin = self._project(self._camera_vertex((x, y, z)))
        axes = []
        for offset in ((55.0, 0.0, 0.0), (0.0, 0.0, 55.0)):
            tip = self._project(self._camera_vertex(
                (x + offset[0], y + offset[1], z + offset[2])))
            axes.append(((tip.x() - origin.x()) / 55.0,
                         (tip.y() - origin.y()) / 55.0))
        return origin, axes[0], axes[1]

    def _gun_direction_handles(self) -> dict:
        """Turn arrows beside the selected gun point's direction arrow."""

        index = self._gun_point_selected
        if not (self._ground_alignment_source_loaded and self._gun_points_visible
                and 0 <= index < len(self._gun_points)
                and index < len(self._gun_directions)):
            return {}
        tip = self._gun_direction_tip(index)
        if tip is None:
            return {}
        origin = self._project_visible_world(self._gun_points[index])
        end = self._project_visible_world(tip)
        if origin is None or end is None:
            return {}
        return direction_handles(origin, end)

    def _gun_axis_vectors(self, position):
        """Screen point of a gun point and the pixels of one model unit along X/Y/Z there."""

        return mount_axis_vectors(self._project_visible_world, position)

    def _gun_axis_handles(self) -> dict:
        """X/Y/Z move arrows on the selected gun point."""

        index = self._gun_point_selected
        if not (self._ground_alignment_source_loaded and self._gun_points_visible
                and 0 <= index < len(self._gun_points)):
            return {}
        center, vectors = self._gun_axis_vectors(self._gun_points[index])
        return {} if center is None else axis_handles(center, vectors)

    def _draw_gun_points_overlay(self, painter: QPainter) -> None:
        if not (self._ground_alignment_source_loaded
                and self._gun_points_visible and self._gun_points):
            return
        screens = self._gun_point_screen_positions()
        kinds = getattr(self, "_gun_kinds", ())
        for index, screen in enumerate(screens):
            if screen is None:
                continue
            selected = index == self._gun_point_selected
            tip = self._gun_direction_tip(index) if index < len(self._gun_directions) else None
            painter.save()
            if not selected and self._mounted_flak_visible and self._mounted_flak_faces:
                painter.setOpacity(0.65)
            draw_turret_mount(
                painter, screen, None if tip is None else self._project_visible_world(tip),
                kinds[index] if index < len(kinds) else "flak", GUN_POINT_COLOR, f"G{index + 1}",
                primary=selected, selected=selected)
            painter.restore()
        draw_direction_handles(
            painter, self._gun_direction_handles(),
            self._gun_direction_side or self._gun_direction_hover)
        draw_axis_handles(painter, self._gun_axis_handles(),
                          self._gun_move_axis or self._gun_axis_hover)

    def _draw_turret_limits_overlay(self, painter: QPainter) -> None:
        if not (self._ground_alignment_source_loaded
                and self._turret_limits_visible
                and self._turret_limits is not None):
            return
        origin, direction, side, up, down = self._turret_limits
        radius = max(1.0, 1.0 / max(abs(float(self._scale)), 1e-9))
        curves = turret_limit_grid(
            origin, direction, side, up, down, radius)
        if not curves:
            return

        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)

        def draw_curves(groups, pen):
            painter.setPen(pen)
            painter.setBrush(Qt.BrushStyle.NoBrush)
            for points in groups:
                projected = [self._project_visible_world(point)
                             for point in points]
                for start, end in zip(projected, projected[1:]):
                    if start is not None and end is not None:
                        painter.drawLine(start, end)

        guide_pen = QPen(QColor(180, 205, 215, 155), 1.1)
        guide_pen.setStyle(Qt.PenStyle.DashLine)
        draw_curves(curves["meridians"], guide_pen)
        side_curve = curves["side"][0]
        midpoint = len(side_curve) // 2
        spoke_targets = [
            side_curve[midpoint],
            curves["up"][0][midpoint],
            curves["down"][0][midpoint],
        ]
        if side <= GUN_FREE_SIDE_THRESHOLD:
            spoke_targets.extend((side_curve[0], side_curve[-1]))
        draw_curves([[origin, target] for target in spoke_targets], guide_pen)
        draw_curves(curves["side"], QPen(TURRET_SIDE_COLOR, 2.6))
        draw_curves(curves["up"], QPen(TURRET_UP_COLOR, 2.1))
        draw_curves(curves["down"], QPen(TURRET_DOWN_COLOR, 2.1))

        origin_screen = self._project_visible_world(origin)
        if origin_screen is not None:
            painter.setPen(QPen(QColor(255, 255, 255), 1.8))
            painter.setBrush(QColor(
                TURRET_SIDE_COLOR.red(), TURRET_SIDE_COLOR.green(),
                TURRET_SIDE_COLOR.blue(), 220))
            painter.drawEllipse(origin_screen, 4.5, 4.5)

        # Angle labels are a screen-space annotation, so resolve collisions in
        # screen space too. Moving them in model XYZ would only fix one camera
        # angle and they could overlap again as soon as the view rotates.
        occupied_label_rects: list[QRectF] = []
        metrics = painter.fontMetrics()
        label_bounds = QRectF(self.rect()).adjusted(5.0, 5.0, -5.0, -5.0)

        def label(point, text, color, preferred_offset):
            screen = self._project_visible_world(point)
            if screen is None:
                return

            width = float(metrics.horizontalAdvance(text))
            height = float(metrics.height())
            ascent = float(metrics.ascent())
            left_offset = -width - 7.0
            offsets = (
                preferred_offset,
                QPointF(preferred_offset.x(), preferred_offset.y() - height - 5.0),
                QPointF(preferred_offset.x(), preferred_offset.y() + height + 5.0),
                QPointF(left_offset, preferred_offset.y()),
                QPointF(left_offset, preferred_offset.y() - height - 5.0),
                QPointF(left_offset, preferred_offset.y() + height + 5.0),
            )

            chosen_rect = None
            chosen_baseline = None
            for offset in offsets:
                baseline = screen + offset
                rect = QRectF(
                    baseline.x(), baseline.y() - ascent, width, height)

                # Keep the complete label visible even near viewport edges.
                dx = 0.0
                dy = 0.0
                if rect.left() < label_bounds.left():
                    dx = label_bounds.left() - rect.left()
                elif rect.right() > label_bounds.right():
                    dx = label_bounds.right() - rect.right()
                if rect.top() < label_bounds.top():
                    dy = label_bounds.top() - rect.top()
                elif rect.bottom() > label_bounds.bottom():
                    dy = label_bounds.bottom() - rect.bottom()
                rect.translate(dx, dy)
                padded = rect.adjusted(-3.0, -2.0, 3.0, 2.0)
                if not any(padded.intersects(other)
                           for other in occupied_label_rects):
                    chosen_rect = rect
                    chosen_baseline = QPointF(
                        rect.left(), rect.top() + ascent)
                    break

            if chosen_rect is None:
                # Three labels and six candidates make this rare, but keep a
                # deterministic final fallback rather than allowing overlap.
                baseline = screen + preferred_offset
                rect = QRectF(
                    baseline.x(), baseline.y() - ascent, width, height)
                for step in range(1, 12):
                    rect.moveTop(screen.y() + step * (height + 4.0))
                    if rect.bottom() > label_bounds.bottom():
                        rect.moveTop(screen.y() - step * (height + 4.0))
                    if (rect.top() >= label_bounds.top()
                            and rect.bottom() <= label_bounds.bottom()
                            and not any(
                                rect.adjusted(-3.0, -2.0, 3.0, 2.0).intersects(
                                    other)
                                for other in occupied_label_rects)):
                        chosen_rect = rect
                        chosen_baseline = QPointF(
                            rect.left(), rect.top() + ascent)
                        break

            if chosen_rect is None or chosen_baseline is None:
                return
            occupied_label_rects.append(
                chosen_rect.adjusted(-3.0, -2.0, 3.0, 2.0))
            painter.setPen(QPen(color, 1.0))
            painter.drawText(chosen_baseline, text)

        side_text = f"Side Angle: {side}"
        side_points = curves["side"][0]
        label(
            side_points[
                -1 if side <= GUN_FREE_SIDE_THRESHOLD
                else len(side_points) // 2],
            side_text, TURRET_SIDE_COLOR, QPointF(7.0, -7.0))
        label(
            curves["up"][0][len(curves["up"][0]) // 2],
            f"Up Angle: {up}",
            TURRET_UP_COLOR, QPointF(7.0, -7.0))
        label(
            curves["down"][0][len(curves["down"][0]) // 2],
            f"Down Angle: {down}",
            TURRET_DOWN_COLOR, QPointF(7.0, 15.0))
