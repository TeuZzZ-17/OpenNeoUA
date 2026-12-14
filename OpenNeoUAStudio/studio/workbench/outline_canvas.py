"""HUD outline drawing canvas: projection, grid, snapping, selection and mouse editing of wireframe points."""

from __future__ import annotations

import math
from PySide6.QtCore import QPoint, QPointF, QRectF, Qt, Signal
from PySide6.QtGui import QColor, QMouseEvent, QPainter, QPen, QWheelEvent
from studio.formats.sklt import OutlineGroup
from studio.rendering.asset_viewport import MODEL_EDIT_SELECTION_RED
from studio.rendering.gizmo import choose_screen_label_rect
from studio.rendering.gpu import AcceleratedWidget
from studio.ui.cursor_themes import studio_cursor
from studio.workbench.outline_model import (
    ProjectedPoint,
    ReferenceLayer,
    _axis_aligned_line_snap_candidates,
    _clamp_byte,
    _distance_sq_to_segment,
    _edge_key,
    _group_edges,
    _nice_grid_step,
    _points_center,
    _segment_intersects_rect,
)


class OutlineCanvas(AcceleratedWidget):
    pointSelected = Signal(int)
    pointMoved = Signal(int, float, float, bool)
    lineSelected = Signal(int, int)
    pointSelectionRequested = Signal(int, bool)
    newVertexClicked = Signal()
    pointsMoved = Signal(object, bool)
    lineSelectionRequested = Signal(int, int, bool)
    emptySelectionRequested = Signal()
    boxSelectionRequested = Signal(object, object, bool)
    pointContextMenuRequested = Signal(int, float, float, QPoint)
    lineContextMenuRequested = Signal(int, int, float, float, QPoint)
    emptyContextMenuRequested = Signal(float, float, QPoint)
    selectionContextMenuRequested = Signal(float, float, QPoint)
    pasteClickRequested = Signal()
    selectionDragStarted = Signal()
    selectionDragFinished = Signal()
    pointerMoved = Signal(object)
    referenceLayerActivated = Signal(int)

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        self.setCursor(studio_cursor("point"))
        self._points: list[ProjectedPoint] = []
        self._groups: list[OutlineGroup] = []
        self._selected_index = -1
        self._selected_indices: set[int] = set()
        self._selected_edge: tuple[int, int] | None = None
        self._selected_edges: set[tuple[int, int]] = set()
        self._message = ""
        self._fixed_byte_space = False
        self.transform_mode = "move"
        self.transform_feedback = ""
        self.ghost_points: list[ProjectedPoint] = []
        self.ghost_groups: tuple[tuple[int, ...], ...] = ()
        self.last_pointer: QPointF | None = None
        self._dragging_point = False
        self._transform_moved = False
        self._panning = False
        self._pending_empty_context_menu = False
        self._drag_start_index = -1
        self._drag_start_indices: list[int] = []
        self._drag_start_screen = QPointF()
        self._drag_start_points: dict[int, ProjectedPoint] = {}
        self._drag_transform: tuple[QRectF, float, float, float, float, float] | None = None
        self._last_pan_pos = QPointF()
        self._empty_context_screen = QPointF()
        self._empty_context_world: ProjectedPoint = (0.0, 0.0)
        self._empty_context_global = QPoint()
        self._zoom = 1.0
        self._pan = QPointF(0.0, 0.0)
        self._view_bounds: tuple[float, float, float, float] | None = None
        self._view_bounds_fixed: bool | None = None
        self._show_vertex_indices = False
        self._drag_snap_message = ""
        self._box_selecting = False
        self._box_select_start = QPointF()
        self._box_select_current = QPointF()
        self._box_select_additive = False
        self._box_select_moved = False
        self._auto_align_enabled = True
        self._snap_preview_pairs: list[tuple[ProjectedPoint, ProjectedPoint]] = []
        self._link_mode_active = False
        self._reference_layers: list[ReferenceLayer] = []
        self._active_label = ""
        self._placement = (1.0, 1.0, 0.0, 0.0)
        self.setMinimumSize(360, 360)
        self.setMouseTracking(True)

    def set_view(
        self,
        points: list[ProjectedPoint],
        groups: list[OutlineGroup],
        selected_index: int = -1,
        message: str = "",
        fixed_byte_space: bool = False,
        selected_edge: tuple[int, int] | None = None,
        selected_indices: set[int] | None = None,
        selected_edges: set[tuple[int, int]] | None = None,
    ) -> None:
        self._points = list(points)
        self._groups = [list(group) for group in groups]
        self._selected_index = selected_index if 0 <= selected_index < len(points) else -1
        self._selected_edge = self._validated_edge(selected_edge)
        if selected_indices is None:
            self._selected_indices = {self._selected_index} if self._selected_index >= 0 else set()
        else:
            self._selected_indices = {
                index for index in selected_indices if 0 <= index < len(self._points)
            }
        if selected_edges is None:
            self._selected_edges = {self._selected_edge} if self._selected_edge is not None else set()
        else:
            self._selected_edges = {
                edge for edge in (self._validated_edge(edge) for edge in selected_edges) if edge is not None
            }
        if self._selected_edge is None and self._selected_edges:
            self._selected_edge = sorted(self._selected_edges)[0]
        self._message = message
        self._fixed_byte_space = fixed_byte_space
        if (
            self._view_bounds is None
            or self._view_bounds_fixed != fixed_byte_space
        ):
            self._view_bounds = self._calculate_view_bounds(
                self._framing_points(), fixed_byte_space)
            self._view_bounds_fixed = fixed_byte_space
        self.update()


    def set_selection(
        self,
        selected_indices: set[int],
        selected_edges: set[tuple[int, int]],
        primary_index: int = -1,
    ) -> None:
        self._selected_indices = {
            index for index in selected_indices if 0 <= index < len(self._points)
        }
        self._selected_edges = {
            edge for edge in (self._validated_edge(edge) for edge in selected_edges) if edge is not None
        }
        self._selected_index = primary_index if primary_index in self._selected_indices else -1
        self._selected_edge = sorted(self._selected_edges)[0] if self._selected_edges else None
        self.update()

    def set_reference_layers(self, layers: list[ReferenceLayer], active_label: str = "") -> None:
        """Draw other wireframes beside the edited one; ``active_label`` names the edited one."""
        self._reference_layers = list(layers)
        self._active_label = active_label
        self.update()

    def set_placement(self, scale_x: float, scale_y: float, offset_x: float, offset_y: float) -> None:
        """Show the edited wireframe scaled and moved inside a larger picture.

        Its vertices keep their own coordinates: only the drawing and the mouse
        mapping go through the placement. Reference layers are already placed.
        """
        self._placement = (float(scale_x), float(scale_y), float(offset_x), float(offset_y))
        self.update()

    def _place(self, point: ProjectedPoint) -> ProjectedPoint:
        scale_x, scale_y, offset_x, offset_y = self._placement
        return (point[0] * scale_x + offset_x, point[1] * scale_y + offset_y)

    def pixels_per_axis(self, transform=None) -> tuple[float, float]:
        """Actual screen scale of local X and Z, including assembled placement."""
        transform = transform or self._make_transform()
        scale_x, scale_y, _, _ = self._placement
        return tuple(max(abs(transform[1] * scale), 1e-9) for scale in (scale_x, scale_y))

    def pixels_per_unit(self, transform=None) -> float:
        """Screen pixels per unit of the edited wireframe (the smaller axis)."""
        return min(self.pixels_per_axis(transform))

    def _framing_points(self) -> list[ProjectedPoint]:
        """Points that an automatic framing must keep visible (placed)."""
        points = [self._place(point) for point in self._points]
        for layer in self._reference_layers:
            points.extend(layer.points)
        return points

    def reference_layer_at(self, screen_pos: QPointF, radius: float = 12.0) -> int:
        """Index of the reference wireframe drawn closest to ``screen_pos``, or -1."""
        transform = self._make_transform()
        best_index = -1
        best_distance_sq = radius * radius
        for index, layer in enumerate(self._reference_layers):
            if not layer.selectable:
                continue
            screens = [self._view_to_screen(point, transform) for point in layer.points]
            for first, second in _group_edges(layer.groups, len(screens)):
                distance_sq = _distance_sq_to_segment(screen_pos, screens[first], screens[second])
                if distance_sq <= best_distance_sq:
                    best_index, best_distance_sq = index, distance_sq
            for screen in screens:
                delta = screen - screen_pos
                distance_sq = delta.x() * delta.x() + delta.y() * delta.y()
                if distance_sq <= best_distance_sq:
                    best_index, best_distance_sq = index, distance_sq
        return best_index

    @staticmethod
    def _screen_box(screens: list[QPointF]) -> QRectF | None:
        if not screens:
            return None
        left = min(point.x() for point in screens)
        right = max(point.x() for point in screens)
        top = min(point.y() for point in screens)
        bottom = max(point.y() for point in screens)
        return QRectF(left, top, right - left, bottom - top)

    def _draw_reference_layers(self, painter: QPainter, transform) -> None:
        painter.save()
        line_pen = QPen(QColor(100, 210, 255, 75), 1.0)
        guide_pen = QPen(QColor(170, 180, 190, 70), 1.0, Qt.PenStyle.DashLine)
        labels = []
        for layer in self._reference_layers:
            screens = [self._view_to_screen(point, transform) for point in layer.points]
            painter.setPen(line_pen if layer.selectable else guide_pen)
            for first, second in _group_edges(layer.groups, len(screens)):
                painter.drawLine(screens[first], screens[second])
            if layer.selectable:
                painter.setPen(Qt.PenStyle.NoPen)
                painter.setBrush(QColor(255, 230, 0, 60))
                for screen in screens:
                    painter.drawEllipse(screen, 1.8, 1.8)
            labels.append((layer.label, self._screen_box(screens), QColor(170, 180, 190, 170)))
        if self._active_label:
            screens = [self._to_screen(point, transform) for point in self._points]
            labels.append((self._active_label, self._screen_box(screens), QColor(255, 204, 70, 230)))
        self._draw_layer_labels(painter, labels)
        painter.restore()

    @staticmethod
    def _draw_layer_labels(painter: QPainter, labels) -> None:
        """Name every wireframe above its box; parts drawn on top of each other stack their names."""
        metrics = painter.fontMetrics()
        occupied: list[QRectF] = []
        for text, box, color in labels:
            if not text or box is None:
                continue
            width = float(metrics.horizontalAdvance(text))
            rect = QRectF(box.center().x() - width * 0.5, box.top() - 8.0 - metrics.height(),
                          width, float(metrics.height()))
            while any(rect.intersects(other) for other in occupied):
                rect.translate(0.0, -float(metrics.height()))
            occupied.append(rect)
            painter.setPen(color)
            painter.drawText(QPointF(rect.left(), rect.top() + metrics.ascent()), text)

    def set_show_vertex_indices(self, enabled: bool) -> None:
        self._show_vertex_indices = enabled
        self.update()

    def set_auto_align_enabled(self, enabled: bool) -> None:
        self._auto_align_enabled = bool(enabled)
        if not self._auto_align_enabled:
            self._snap_preview_pairs.clear()
            self.update()

    def set_link_mode_active(self, enabled: bool) -> None:
        self._link_mode_active = bool(enabled)

    def reset_view(self, fit_content: bool = True) -> None:
        self._zoom = 1.0
        self._pan = QPointF(0.0, 0.0)
        if fit_content:
            self._view_bounds = self._calculate_view_bounds(
                self._framing_points(), self._fixed_byte_space)
            self._view_bounds_fixed = self._fixed_byte_space
        else:
            self._view_bounds = None
            self._view_bounds_fixed = None
        self.update()

    def set_empty_workspace_view(self) -> None:
        """Use the neutral empty-wireframe framing without creating geometry.

        Keeping explicit bounds here is important: if the empty workspace leaves
        ``_view_bounds`` as ``None``, the first added vertex makes ``set_view``
        auto-fit around that single point.  That looks like an unexpected zoom/
        teleport even though the vertex itself was created at the clicked world
        position.  Explicit neutral bounds let the first edit reuse the exact
        same grid framing.
        """
        if self._fixed_byte_space:
            return
        self._view_bounds = (-100.0, 100.0, -100.0, 100.0)
        self._view_bounds_fixed = False
        self._zoom = 1.0
        self._pan = QPointF(0.0, 0.0)
        self.update()

    def ensure_points_visible(self, indices: object, margin: float = 28.0) -> None:
        """Keep newly-created vertices visible without reframing normal moves.

        The canvas intentionally keeps its original view bounds while existing
        vertices move, so editing does not make the whole wireframe jump around.
        Structural additions are different: a new primitive can legitimately
        fall outside those cached bounds.  Refit only when one of the supplied
        new vertices is actually outside the usable viewport.
        """
        if not self._points or not isinstance(indices, (set, list, tuple)):
            return
        valid = [
            index for index in indices
            if isinstance(index, int) and 0 <= index < len(self._points)
        ]
        if not valid:
            return

        transform = self._make_transform()
        visible = QRectF(
            margin,
            margin,
            max(1.0, float(self.width()) - margin * 2.0),
            max(1.0, float(self.height()) - margin * 2.0),
        )
        if all(visible.contains(self._to_screen(self._points[index], transform)) for index in valid):
            return
        self.reset_view(fit_content=True)

    def view_center_world(self) -> ProjectedPoint:
        if not self._points:
            return (0.0, 0.0)
        return self._from_screen(QPointF(self.width() * 0.5, self.height() * 0.5))

    def _paint_viewport(self, painter: QPainter) -> None:
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        painter.fillRect(self.rect(), QColor(24, 26, 31))

        # The grid is the editing workspace itself, so keep it visible even
        # when the current wireframe contains no vertices yet.
        transform = self._make_transform()
        self._draw_grid(painter, transform)
        self._draw_reference_layers(painter, transform)

        self._draw_transform_overlay(painter, transform)

        if not self._points:
            if self._message:
                painter.setPen(QColor(180, 185, 192))
                painter.drawText(self.rect(), Qt.AlignmentFlag.AlignCenter, self._message)
            return

        normal_pen = QPen(QColor(100, 210, 255), 1.5)
        selected_pen = QPen(QColor(245, 245, 245), 2.5)

        selected_pairs: list[tuple[int, int]] = []
        for first, second in self._iter_edges():
            edge = _edge_key(first, second)
            if edge in self._selected_edges:
                selected_pairs.append((first, second))
                continue
            painter.setPen(normal_pen)
            painter.drawLine(
                self._to_screen(self._points[first], transform),
                self._to_screen(self._points[second], transform),
            )

        for first, second in selected_pairs:
            painter.setPen(selected_pen)
            painter.drawLine(
                self._to_screen(self._points[first], transform),
                self._to_screen(self._points[second], transform),
            )

        # A selected connection is selected on its own: its endpoints keep the
        # neutral vertex look, so the highlight matches what the actions do.
        visual_selected_indices = set(self._selected_indices)

        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QColor(255, 230, 0))
        for index, point in enumerate(self._points):
            if index in visual_selected_indices:
                continue
            screen = self._to_screen(point, transform)
            painter.drawEllipse(screen, 3.0, 3.0)

        for index in sorted(visual_selected_indices):
            if 0 <= index < len(self._points):
                painter.setBrush(MODEL_EDIT_SELECTION_RED)
                screen = self._to_screen(self._points[index], transform)
                radius = 7.0 if index == self._selected_index else 5.5
                painter.drawEllipse(screen, radius, radius)

        if self._snap_preview_pairs:
            preview_pen = QPen(QColor(255, 204, 70, 170), 1.3, Qt.PenStyle.DashLine)
            painter.setPen(preview_pen)
            painter.setBrush(Qt.BrushStyle.NoBrush)
            for moving_point, target_point in self._snap_preview_pairs:
                moving_screen = self._to_screen(moving_point, transform)
                target_screen = self._to_screen(target_point, transform)
                painter.drawLine(moving_screen, target_screen)
                painter.drawEllipse(target_screen, 8.0, 8.0)

        if self._box_selecting and self._box_select_moved:
            rect = QRectF(self._box_select_start, self._box_select_current).normalized()
            painter.setBrush(Qt.BrushStyle.NoBrush)
            box_pen = QPen(QColor(255, 204, 70), 1.5, Qt.PenStyle.DashLine)
            painter.setPen(box_pen)
            painter.drawRect(rect)

        if self._show_vertex_indices:
            painter.setPen(QColor(230, 230, 210))
            metrics = painter.fontMetrics()
            label_bounds = QRectF(self.rect()).adjusted(5.0, 5.0, -5.0, -5.0)
            bounds_tuple = (
                label_bounds.left(), label_bounds.top(),
                label_bounds.right(), label_bounds.bottom(),
            )

            # Vertex numbers are editor annotations, not geometry.  Resolve
            # them entirely in screen space so zoom/pan never lets a label
            # sit on top of a vertex, a link or another number.  The grid is
            # intentionally excluded from the obstacle set.
            point_obstacles = []
            for index, point in enumerate(self._points):
                screen = self._to_screen(point, transform)
                radius = 9.0 if index in visual_selected_indices else 6.0
                point_obstacles.append((
                    screen.x() - radius, screen.y() - radius,
                    screen.x() + radius, screen.y() + radius,
                ))

            geometry_segments = []
            for first, second in self._iter_edges():
                start = self._to_screen(self._points[first], transform)
                end = self._to_screen(self._points[second], transform)
                geometry_segments.append(
                    ((start.x(), start.y()), (end.x(), end.y()))
                )
            for moving_point, target_point in self._snap_preview_pairs:
                start = self._to_screen(moving_point, transform)
                end = self._to_screen(target_point, transform)
                geometry_segments.append(
                    ((start.x(), start.y()), (end.x(), end.y()))
                )

            occupied_labels = []
            point_obstacles_tuple = tuple(point_obstacles)
            geometry_segments_tuple = tuple(geometry_segments)
            for index, point in enumerate(self._points):
                text = str(index)
                width = float(metrics.horizontalAdvance(text))
                height = float(metrics.height())
                ascent = float(metrics.ascent())
                screen = self._to_screen(point, transform)
                rect = choose_screen_label_rect(
                    (screen.x(), screen.y()),
                    (width, height),
                    bounds_tuple,
                    point_obstacles=point_obstacles_tuple,
                    segments=geometry_segments_tuple,
                    occupied_labels=tuple(occupied_labels),
                )
                if rect is None:
                    continue
                left, top, right, bottom = rect
                occupied_labels.append(rect)
                painter.drawText(QPointF(left, top + ascent), text)

    def selection_pivot(self) -> ProjectedPoint | None:
        points = list(self._drag_start_points.values()) if self._drag_start_points else [
            self._points[index] for index in self._drag_indices_for_selection()
        ]
        if not points:
            return None
        return _points_center(points)

    def _draw_transform_overlay(self, painter, transform) -> None:
        painter.save()
        painter.setPen(QPen(QColor(150, 230, 255, 130), 1.5, Qt.PenStyle.DashLine))
        painter.setBrush(QColor(150, 230, 255, 100))
        for group in self.ghost_groups:
            for first, second in zip(group, group[1:]):
                painter.drawLine(self._to_screen(self.ghost_points[first], transform),
                                 self._to_screen(self.ghost_points[second], transform))
        for point in self.ghost_points:
            painter.drawEllipse(self._to_screen(point, transform), 4.0, 4.0)
        pivot = self.selection_pivot()
        if self.transform_mode != "move" and pivot is not None:
            screen = self._to_screen(pivot, transform)
            painter.setPen(QPen(QColor(255, 204, 70), 1.5))
            painter.setBrush(Qt.BrushStyle.NoBrush)
            painter.drawEllipse(screen, 8.0, 8.0)
            painter.drawLine(screen + QPointF(-12, 0), screen + QPointF(12, 0))
            painter.drawLine(screen + QPointF(0, -12), screen + QPointF(0, 12))
        if self.transform_feedback or self.ghost_points:
            painter.setPen(QColor(255, 220, 130))
            painter.drawText(QPointF(12, 24), self.transform_feedback or "Clipboard preview — Paste to insert · Esc to hide")
        painter.restore()

    def cancel_drag(self) -> None:
        self._dragging_point = False
        self._drag_start_index = -1
        self._drag_start_indices = []
        self._drag_start_points.clear()
        self._drag_transform = None
        self._snap_preview_pairs.clear()
        self._box_selecting = False
        self._box_select_moved = False
        self.transform_feedback = ""
        self.setCursor(studio_cursor("point"))
        self.update()

    def mousePressEvent(self, event: QMouseEvent) -> None:  # noqa: N802 - Qt override
        self.setFocus(Qt.FocusReason.MouseFocusReason)
        self.last_pointer = event.position()
        self.pointerMoved.emit(event.position())
        if event.button() == Qt.MouseButton.LeftButton:
            # A visible clipboard preview swallows every left click: the click
            # drops the copied geometry at the ghost, even over existing
            # vertices or links, and only one paste per copy is performed.
            if self.ghost_points:
                self.pasteClickRequested.emit()
                event.accept()
                return
            toggle = bool(event.modifiers() & Qt.KeyboardModifier.ControlModifier)
            index = self._nearest_point(event.position(), 24.0 if self._link_mode_active else 12.0)
            if self._link_mode_active:
                if index >= 0:
                    self.pointSelectionRequested.emit(index, False)
                    event.accept()
                    return
                # While linking, do not let nearby existing lines steal the click.
                event.accept()
                return
            if index >= 0:
                if toggle:
                    self.pointSelectionRequested.emit(index, True)
                    event.accept()
                    return

                if index not in self._drag_indices_for_selection():
                    self._selected_indices = {index}
                    self._selected_edges.clear()
                    self.pointSelectionRequested.emit(index, False)
                    # Un nuovo vertice scelto con un click si sposta: torna a Move.
                    self.newVertexClicked.emit()
                self._selected_index = index
                self._selected_edge = None
                self._begin_selection_drag(event.position())
                self.update()
                event.accept()
                return

            edge = self._nearest_line(event.position())
            if edge is not None:
                edge_key = _edge_key(*edge)
                if toggle:
                    self.lineSelectionRequested.emit(edge_key[0], edge_key[1], True)
                    self.update()
                    event.accept()
                    return

                if edge_key not in self._selected_edges:
                    self._selected_index = -1
                    self._selected_indices.clear()
                    self._selected_edge = edge_key
                    self._selected_edges = {edge_key}
                    self.lineSelectionRequested.emit(edge_key[0], edge_key[1], False)
                else:
                    self._selected_index = -1
                    self._selected_edge = edge_key
                self._begin_selection_drag(event.position())
                self.update()
                event.accept()
                return

            self._box_selecting = True
            self._box_select_start = event.position()
            self._box_select_current = event.position()
            self._box_select_additive = toggle
            self._box_select_moved = False
            event.accept()
            return

        if event.button() == Qt.MouseButton.RightButton:
            index = self._nearest_point(event.position())
            edge = self._nearest_line(event.position()) if index < 0 else None

            if index >= 0:
                if index not in self._drag_indices_for_selection():
                    self._selected_indices = {index}
                    self._selected_edges.clear()
                    self._selected_index = index
                    self._selected_edge = None
                    self.pointSelectionRequested.emit(index, False)
                x_value, z_value = self._from_screen(event.position())
                self.pointContextMenuRequested.emit(index, x_value, z_value, event.globalPosition().toPoint())
                event.accept()
                return

            edge = self._nearest_line(event.position())
            if edge is not None:
                edge_key = _edge_key(*edge)
                if edge_key not in self._selected_edges:
                    self._selected_index = -1
                    self._selected_indices.clear()
                    self._selected_edge = edge_key
                    self._selected_edges = {edge_key}
                    self.lineSelectionRequested.emit(edge_key[0], edge_key[1], False)
                x_value, z_value = self._from_screen(event.position())
                self.lineContextMenuRequested.emit(
                    edge_key[0], edge_key[1], x_value, z_value, event.globalPosition().toPoint()
                )
                self.update()
                event.accept()
                return

            self._panning = True
            self._pending_empty_context_menu = True
            self._last_pan_pos = event.position()
            self._empty_context_screen = event.position()
            # Context-menu placement must use the clicked world position even
            # for a brand-new empty wireframe.  The empty canvas already has a
            # neutral transform, so forcing (0, 0) here made the first
            # "Vertex Here" appear at the origin regardless of the click.
            self._empty_context_world = self._from_screen(event.position())
            self._empty_context_global = event.globalPosition().toPoint()
            event.accept()
            return

        if event.button() == Qt.MouseButton.MiddleButton:
            self._panning = True
            self._last_pan_pos = event.position()
            event.accept()

    def mouseMoveEvent(self, event: QMouseEvent) -> None:  # noqa: N802 - Qt override
        self.last_pointer = event.position()
        self.pointerMoved.emit(event.position())
        if self._dragging_point and self._drag_start_indices:
            self._transform_moved = True
            positions = self._drag_positions_from_screen(event)
            self.pointsMoved.emit(positions, False)
            self.update()
            event.accept()
            return

        if self._box_selecting:
            self._box_select_current = event.position()
            if (self._box_select_current - self._box_select_start).manhattanLength() > 4.0:
                self._box_select_moved = True
            self.update()
            event.accept()
            return

        if self._panning:
            delta = event.position() - self._last_pan_pos
            self._last_pan_pos = event.position()
            if (
                event.position() - self._empty_context_screen
            ).manhattanLength() > 4.0:
                self._pending_empty_context_menu = False
            self._pan += delta
            self.pointerMoved.emit(event.position())
            self.update()
            event.accept()

    def mouseReleaseEvent(self, event: QMouseEvent) -> None:  # noqa: N802 - Qt override
        if event.button() == Qt.MouseButton.LeftButton and self._dragging_point:
            self._dragging_point = False
            if self._drag_start_indices and self._transform_moved:
                self.pointsMoved.emit(self._drag_positions_from_screen(event), True)
            self.selectionDragFinished.emit()
            self.transform_feedback = ""
            self._drag_start_index = -1
            self._drag_start_indices = []
            self._drag_start_points.clear()
            self._drag_transform = None
            self._snap_preview_pairs.clear()
            self.setCursor(studio_cursor("point"))
            self.update()
            event.accept()
            return

        if event.button() == Qt.MouseButton.LeftButton and self._box_selecting:
            self._box_select_current = event.position()
            if (self._box_select_current - self._box_select_start).manhattanLength() > 4.0:
                self._box_select_moved = True
            if self._box_select_moved:
                selected_indices, selected_edges = self._selection_in_box()
                self.boxSelectionRequested.emit(
                    selected_indices, selected_edges, self._box_select_additive
                )
            elif not self._box_select_additive:
                self._selected_index = -1
                self._selected_indices.clear()
                self._selected_edge = None
                self._selected_edges.clear()
                self.emptySelectionRequested.emit()
            self._box_selecting = False
            self._box_select_moved = False
            self.update()
            event.accept()
            return

        if event.button() == Qt.MouseButton.RightButton and self._panning:
            self._panning = False
            if self._pending_empty_context_menu:
                x, y = self._empty_context_world
                # When geometry is already selected, an empty-space right click
                # still belongs to that selection.  Open the selection menu so
                # Copy/Cut/Delete remain available without requiring the user
                # to hit a tiny vertex or connection exactly.
                if self._selected_indices or self._selected_edges:
                    self.selectionContextMenuRequested.emit(
                        x, y, self._empty_context_global
                    )
                else:
                    self.emptyContextMenuRequested.emit(
                        x, y, self._empty_context_global
                    )
            self._pending_empty_context_menu = False
            event.accept()
            return

        if event.button() == Qt.MouseButton.MiddleButton:
            self._panning = False
            event.accept()

    def wheelEvent(self, event: QWheelEvent) -> None:  # noqa: N802 - Qt override
        if (
            self._dragging_point
            or self._box_selecting
            or self._panning
        ):
            # Trackpads can emit wheel events while a button is held. Never
            # let that change the view while the user is manipulating geometry.
            # An empty New session is still a real editable workspace, though,
            # so wheel zoom must work before the first vertex exists.
            event.accept()
            return

        cursor = event.position()
        world_under_cursor = self._from_screen(cursor)
        zoom_factor = 1.15 if event.angleDelta().y() > 0 else 1.0 / 1.15
        new_zoom = max(0.1, min(30.0, self._zoom * zoom_factor))
        if new_zoom == self._zoom:
            event.accept()
            return

        self._zoom = new_zoom
        transform = self._make_transform()
        screen_after = self._to_screen(world_under_cursor, transform)
        self._pan += cursor - screen_after
        self.last_pointer = cursor
        self.pointerMoved.emit(cursor)
        self.update()
        event.accept()

    def mouseDoubleClickEvent(self, event: QMouseEvent) -> None:  # noqa: N802 - Qt override
        # Double click on a reference wireframe (away from the edited vertices) edits it.
        if (
            event.button() == Qt.MouseButton.LeftButton
            and not self.ghost_points
            and self._nearest_point(event.position()) < 0
        ):
            layer = self.reference_layer_at(event.position())
            if layer >= 0:
                self.referenceLayerActivated.emit(layer)
                event.accept()
                return
        super().mouseDoubleClickEvent(event)

    def _nearest_point(self, screen_pos: QPointF, radius: float = 12.0) -> int:
        if not self._points:
            return -1

        transform = self._make_transform()
        best_index = -1
        best_distance_sq = radius * radius
        for index, point in enumerate(self._points):
            screen = self._to_screen(point, transform)
            delta = screen - screen_pos
            distance_sq = delta.x() * delta.x() + delta.y() * delta.y()
            if distance_sq <= best_distance_sq:
                best_distance_sq = distance_sq
                best_index = index
        return best_index

    def _nearest_line(self, screen_pos: QPointF) -> tuple[int, int] | None:
        if not self._points:
            return None

        transform = self._make_transform()
        best_edge: tuple[int, int] | None = None
        best_distance_sq = 8.0 * 8.0
        for first, second in self._iter_edges():
            start = self._to_screen(self._points[first], transform)
            end = self._to_screen(self._points[second], transform)
            distance_sq = _distance_sq_to_segment(screen_pos, start, end)
            if distance_sq <= best_distance_sq:
                best_distance_sq = distance_sq
                best_edge = (first, second)
        return best_edge

    def _iter_edges(self) -> list[tuple[int, int]]:
        return _group_edges(self._groups, len(self._points))

    def _validated_edge(self, edge: tuple[int, int] | None) -> tuple[int, int] | None:
        if edge is None:
            return None
        first, second = edge
        if not (0 <= first < len(self._points) and 0 <= second < len(self._points)):
            return None
        edge_key = _edge_key(first, second)
        for existing_first, existing_second in self._iter_edges():
            if _edge_key(existing_first, existing_second) == edge_key:
                return edge_key
        return None

    def _begin_selection_drag(self, screen_pos: QPointF) -> None:
        drag_indices = self._drag_indices_for_selection()
        if not drag_indices:
            return
        self.selectionDragStarted.emit()
        self._transform_moved = False
        self._dragging_point = True
        self._drag_start_index = drag_indices[0]
        self._drag_start_indices = drag_indices
        self._drag_start_screen = screen_pos
        self._drag_start_points = {
            drag_index: self._points[drag_index] for drag_index in self._drag_start_indices
        }
        self._drag_transform = self._make_transform()
        self.setCursor(studio_cursor("closed"))

    def _connected_vertices(self, index: int) -> set[int]:
        connected: set[int] = set()
        for first, second in self._iter_edges():
            if first == index:
                connected.add(second)
            elif second == index:
                connected.add(first)
        return connected

    def _drag_indices_for_selection(self) -> list[int]:
        drag_indices = set(self._selected_indices)
        for first, second in self._selected_edges:
            drag_indices.add(first)
            drag_indices.add(second)
        return sorted(index for index in drag_indices if 0 <= index < len(self._points))

    def _selection_in_box(self) -> tuple[set[int], set[tuple[int, int]]]:
        rect = QRectF(self._box_select_start, self._box_select_current).normalized()
        if rect.width() < 2.0 or rect.height() < 2.0:
            return set(), set()

        transform = self._make_transform()
        selected_indices: set[int] = set()
        for index, point in enumerate(self._points):
            if rect.contains(self._to_screen(point, transform)):
                selected_indices.add(index)

        selected_edges: set[tuple[int, int]] = set()
        for first, second in self._iter_edges():
            start = self._to_screen(self._points[first], transform)
            end = self._to_screen(self._points[second], transform)
            if first in selected_indices and second in selected_indices:
                selected_edges.add(_edge_key(first, second))
            elif _segment_intersects_rect(start, end, rect):
                selected_edges.add(_edge_key(first, second))

        return selected_indices, selected_edges

    def _drag_positions_from_screen(self, event: QMouseEvent) -> dict[int, ProjectedPoint]:
        transform = self._drag_transform or self._make_transform()
        scale = max(0.000001, transform[1])
        delta = event.position() - self._drag_start_screen
        precision = 0.25 if event.modifiers() & Qt.KeyboardModifier.ShiftModifier else 1.0
        delta_x = (delta.x() / (scale * self._placement[0])) * precision
        delta_y = -(delta.y() / (scale * self._placement[1])) * precision
        pivot = self.selection_pivot()
        angle = 0.0
        factor = 1.0
        if pivot is not None and self.transform_mode != "move":
            pivot_screen = self._to_screen(pivot, transform)
            initial = self._drag_start_screen - pivot_screen
            current = event.position() - pivot_screen
            if self.transform_mode == "rotate":
                if math.hypot(initial.x(), initial.y()) >= 8.0:
                    angle = math.atan2(-current.y(), current.x()) - math.atan2(-initial.y(), initial.x())
                else:
                    angle = delta.x() * math.pi / 180.0
                angle = math.atan2(math.sin(angle), math.cos(angle))
                self.transform_feedback = f"Rotate {math.degrees(angle):+.1f}° · Esc to cancel"
            else:
                radius = math.hypot(initial.x(), initial.y())
                factor = (math.hypot(current.x(), current.y()) / radius if radius >= 8.0
                          else math.exp(max(-9.0, min(9.0, delta.x() / 100.0))))
                factor = max(0.001, min(1000.0, 1.0 + (factor - 1.0) * precision))
                self.transform_feedback = f"Scale ×{factor:.3f} · Esc to cancel"
        moved: dict[int, ProjectedPoint] = {}
        for index, start_point in self._drag_start_points.items():
            x = start_point[0] + delta_x
            y = start_point[1] + delta_y
            if pivot is not None and self.transform_mode != "move":
                dx, dy = start_point[0] - pivot[0], start_point[1] - pivot[1]
                x = pivot[0] + factor * (dx * math.cos(angle) - dy * math.sin(angle))
                y = pivot[1] + factor * (dx * math.sin(angle) + dy * math.cos(angle))
            if self._fixed_byte_space:
                if self.transform_mode != "move" and not (0 <= x <= 255 and 0 <= y <= 255):
                    self.transform_feedback = "Transform limited by OTL2 coordinates (0–255)"
                    return {}
                moved[index] = (_clamp_byte(round(x)), _clamp_byte(round(y)))
            else:
                moved[index] = (x, y)
        if self.transform_mode != "move" and len(set(moved.values())) < len(set(self._drag_start_points.values())):
            self.transform_feedback = "Transform limited: vertices would collapse"
            return {}
        return moved

    def _draw_grid(self, painter: QPainter, transform: tuple[QRectF, float, float, float, float, float]) -> None:
        rect, scale, min_x, min_y, offset_x, offset_y = transform
        viewport = QRectF(0.0, 0.0, float(self.width()), float(self.height()))
        top_left_world = self._from_screen(viewport.topLeft())
        bottom_right_world = self._from_screen(viewport.bottomRight())
        min_world_x = min(top_left_world[0], bottom_right_world[0])
        max_world_x = max(top_left_world[0], bottom_right_world[0])
        min_world_y = min(top_left_world[1], bottom_right_world[1])
        max_world_y = max(top_left_world[1], bottom_right_world[1])
        world_span = max(max_world_x - min_world_x, max_world_y - min_world_y, 1.0)
        major_step = _nice_grid_step(world_span / 10.0)
        if major_step <= 0.0:
            return

        minor_step = major_step / 5.0
        axis_pen = QPen(QColor(255, 204, 70, 95), 1.2)

        def draw_lines(step: float, pen: QPen) -> None:
            painter.setPen(pen)
            for index in range(
                math.floor(min_world_x / step),
                math.ceil(max_world_x / step) + 1,
            ):
                value = index * step
                if abs(value) <= step * 0.001:
                    continue
                painter.drawLine(
                    self._to_screen((value, min_world_y), transform),
                    self._to_screen((value, max_world_y), transform),
                )
            for index in range(
                math.floor(min_world_y / step),
                math.ceil(max_world_y / step) + 1,
            ):
                value = index * step
                if abs(value) <= step * 0.001:
                    continue
                painter.drawLine(
                    self._to_screen((min_world_x, value), transform),
                    self._to_screen((max_world_x, value), transform),
                )

        draw_lines(minor_step, QPen(QColor(255, 255, 255, 20), 1.0))
        draw_lines(major_step, QPen(QColor(255, 255, 255, 45), 1.1))

        painter.setPen(axis_pen)
        zero_x_top = self._to_screen((0.0, min_world_y), transform)
        zero_x_bottom = self._to_screen((0.0, max_world_y), transform)
        zero_y_left = self._to_screen((min_world_x, 0.0), transform)
        zero_y_right = self._to_screen((max_world_x, 0.0), transform)
        painter.drawLine(zero_x_top, zero_x_bottom)
        painter.drawLine(zero_y_left, zero_y_right)

        center = self._to_screen((0.0, 0.0), transform)
        painter.setBrush(QColor(255, 204, 70, 150))
        painter.setPen(QPen(QColor(255, 204, 70, 180), 1.0))
        painter.drawLine(center + QPointF(-7.0, 0.0), center + QPointF(7.0, 0.0))
        painter.drawLine(center + QPointF(0.0, -7.0), center + QPointF(0.0, 7.0))
        painter.drawEllipse(center, 3.0, 3.0)

    def _update_snap_preview(self, moved_positions: dict[int, ProjectedPoint], *, excluded=()) -> None:
        self._snap_preview_pairs.clear()
        if not self._auto_align_enabled or not moved_positions or not self._points:
            self.update()
            return
        moved_indices = set(moved_positions) | set(excluded)
        if len(moved_positions) > 1:
            center = _points_center(list(moved_positions.values()))
            if math.hypot(*center) < 1.0e-6:
                self._snap_preview_pairs.append((center, (0.0, 0.0)))
            self.update()
            return
        stable_indices = [index for index in range(len(self._points)) if index not in moved_indices]
        sx, sz = self.pixels_per_axis()
        pixel_points = [(x * sx, z * sz) for x, z in self._points]
        edges = self._iter_edges()
        preview_pairs: set[tuple[ProjectedPoint, ProjectedPoint]] = set()
        for index, point in moved_positions.items():
            if not (0 <= index < len(self._points)):
                continue

            targets = [(0.0, 0.0)] + [self._points[i] for i in stable_indices]
            for axis in (0, 1):
                aligned_targets = [target for target in targets if abs(point[axis] - target[axis]) < 1.0e-6]
                if aligned_targets:
                    target = min(aligned_targets, key=lambda p: math.hypot(p[0] - point[0], p[1] - point[1]))
                    preview_pairs.add((point, target))
            x_candidates, z_candidates = _axis_aligned_line_snap_candidates(
                pixel_points, edges, moved_indices, (point[0] * sx, point[1] * sz), 10.0
            )
            for axis, candidates in enumerate((x_candidates, z_candidates)):
                scale = (sx, sz)[axis]
                aligned = [item for item in candidates if abs(point[axis] - item[1] / scale) < 1.0e-6]
                if aligned:
                    target = min(aligned, key=lambda item: item[0])[2]
                    preview_pairs.add((point, (target[0] / sx, target[1] / sz)))

        self._snap_preview_pairs.extend(sorted(preview_pairs))
        self.update()

    @staticmethod
    def _calculate_view_bounds(
        points: list[ProjectedPoint], fixed_byte_space: bool
    ) -> tuple[float, float, float, float] | None:
        if not points:
            return None
        if fixed_byte_space:
            return 0.0, 255.0, 0.0, 255.0

        min_x = min(point[0] for point in points)
        max_x = max(point[0] for point in points)
        min_y = min(point[1] for point in points)
        max_y = max(point[1] for point in points)
        span = max(max_x - min_x, max_y - min_y, 1.0)
        padding = max(span * 0.12, 1.0)
        return (
            min_x - padding,
            max_x + padding,
            min_y - padding,
            max_y + padding,
        )

    def _make_transform(self) -> tuple[QRectF, float, float, float, float, float]:
        margin = 24.0
        rect = QRectF(
            margin,
            margin,
            max(1.0, self.width() - margin * 2.0),
            max(1.0, self.height() - margin * 2.0),
        )

        if (
            self._view_bounds is None
            or self._view_bounds_fixed != self._fixed_byte_space
        ):
            self._view_bounds = self._calculate_view_bounds(
                self._framing_points(), self._fixed_byte_space)
            self._view_bounds_fixed = self._fixed_byte_space
        if self._view_bounds is None:
            if self._fixed_byte_space:
                min_x, max_x, min_y, max_y = 0.0, 255.0, 0.0, 255.0
            else:
                # Neutral empty-wireframe workspace with the origin centered.
                min_x, max_x, min_y, max_y = -100.0, 100.0, -100.0, 100.0
        else:
            min_x, max_x, min_y, max_y = self._view_bounds

        scale = min(rect.width() / (max_x - min_x), rect.height() / (max_y - min_y))
        scale *= self._zoom
        content_width = (max_x - min_x) * scale
        content_height = (max_y - min_y) * scale
        offset_x = max(0.0, (rect.width() - content_width) * 0.5)
        offset_y = max(0.0, (rect.height() - content_height) * 0.5)
        return rect, scale, min_x, min_y, offset_x, offset_y

    def _to_screen(
        self, point: ProjectedPoint, transform: tuple[QRectF, float, float, float, float, float]
    ) -> QPointF:
        """Screen position of a point of the edited wireframe."""
        return self._view_to_screen(self._place(point), transform)

    def _view_to_screen(
        self, point: ProjectedPoint, transform: tuple[QRectF, float, float, float, float, float]
    ) -> QPointF:
        """Screen position of an already placed point (reference layers)."""
        rect, scale, min_x, min_y, offset_x, offset_y = transform
        x, y = point
        return QPointF(
            rect.left() + offset_x + (x - min_x) * scale + self._pan.x(),
            rect.bottom() - offset_y - (y - min_y) * scale + self._pan.y(),
        )

    def _from_screen(self, screen_pos: QPointF) -> ProjectedPoint:
        rect, scale, min_x, min_y, offset_x, offset_y = self._make_transform()
        x = min_x + (screen_pos.x() - self._pan.x() - rect.left() - offset_x) / scale
        y = min_y + (rect.bottom() - offset_y + self._pan.y() - screen_pos.y()) / scale
        place_x, place_y, place_offset_x, place_offset_y = self._placement
        x = (x - place_offset_x) / place_x
        y = (y - place_offset_y) / place_y
        if self._fixed_byte_space:
            return (_clamp_byte(round(x)), _clamp_byte(round(y)))
        return (x, y)
