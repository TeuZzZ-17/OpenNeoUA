"""2D outline editor for OTL2/OLPL or projected POO2/POL2 data.
"""

from __future__ import annotations

import math

from PySide6.QtCore import QPoint, Qt, Signal
from PySide6.QtGui import QAction, QActionGroup, QKeyEvent
from PySide6.QtWidgets import (
    QAbstractSpinBox,
    QApplication,
    QCheckBox,
    QDoubleSpinBox,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QMenu,
    QPlainTextEdit,
    QPushButton,
    QTextEdit,
    QWidget,
)

from studio.formats.sklt import OutlineGroup, Point2D, Point3D, Polygon, SkltModel
from studio.workbench.outline_model import (
    ClipboardPayload as ClipboardPayload,
    EditablePoint as EditablePoint,
    EditorState as EditorState,
    HUD_PROJECTION_AXES as HUD_PROJECTION_AXES,
    HistoryEdit as HistoryEdit,
    OutlineSession as OutlineSession,
    ProjectedPoint as ProjectedPoint,
    ReferenceLayer as ReferenceLayer,
    _average_y as _average_y,
    _axis_aligned_line_snap_candidates as _axis_aligned_line_snap_candidates,
    _clamp_byte as _clamp_byte,
    _deleted_links_message as _deleted_links_message,
    _distance_sq_to_segment as _distance_sq_to_segment,
    _edge_key as _edge_key,
    _group_edges as _group_edges,
    _nice_grid_step as _nice_grid_step,
    _outline_line_count as _outline_line_count,
    _points_center as _points_center,
    _segment_intersects_rect as _segment_intersects_rect,
    _state_signature as _state_signature,
)
from studio.workbench.outline_canvas import (
    OutlineCanvas as OutlineCanvas,
)


class OutlineEditor(QWidget):
    componentAddRequested = Signal(str)
    componentChangeRequested = Signal()
    dirtyChanged = Signal(bool)
    selectionChanged = Signal(int)
    geometryChanged = Signal()
    undoRedoChanged = Signal()
    resetApplied = Signal()

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self._model: SkltModel | None = None
        self._mode = "none"
        self._points_2d: list[Point2D] = []
        self._points_3d: list[EditablePoint] = []
        self._groups: list[OutlineGroup] = []
        self._selected_index = -1
        self._selected_indices: set[int] = set()
        self._selected_link: tuple[int, int] | None = None
        self._selected_edges: set[tuple[int, int]] = set()
        self._clipboard: ClipboardPayload | None = None
        self._dirty = False
        self._clean_signature: tuple = ()
        self._loaded_state: EditorState | None = None
        self._undo_stack: list[HistoryEdit] = []
        self._redo_stack: list[HistoryEdit] = []
        self._drag_start_state: EditorState | None = None
        self._link_start_index = -1
        self._last_auto_align_message = ""
        self._syncing_controls = False

        self._ghost_target: ProjectedPoint | None = None
        self.canvas = OutlineCanvas()
        self.canvas.pointerMoved.connect(self._update_clipboard_preview)
        self.transform_actions = {}
        self.transform_action_group = QActionGroup(self)
        self.transform_action_group.setExclusive(True)
        for mode, key in (("move", "G"), ("rotate", "R"), ("scale", "S")):
            action = QAction(mode.title(), self)
            action.setCheckable(True)
            action.setShortcut(key)
            action.triggered.connect(lambda checked=False, mode=mode: self.set_transform_mode(mode))
            self.transform_action_group.addAction(action)
            self.transform_actions[mode] = action
        self.transform_actions["move"].setChecked(True)
        self.canvas.pointSelectionRequested.connect(self.select_point)
        self.canvas.newVertexClicked.connect(lambda: self.set_transform_mode("move"))
        self.canvas.pointsMoved.connect(self.move_projected_points)
        self.canvas.lineSelectionRequested.connect(self.select_link)
        self.canvas.emptySelectionRequested.connect(self.clear_selection)
        self.canvas.boxSelectionRequested.connect(self.select_box)
        self.canvas.pointContextMenuRequested.connect(self._show_point_context_menu)
        self.canvas.lineContextMenuRequested.connect(self._show_link_context_menu)
        self.canvas.emptyContextMenuRequested.connect(self._show_empty_context_menu)
        self.canvas.selectionContextMenuRequested.connect(self._show_selection_context_menu)
        self.canvas.pasteClickRequested.connect(self._paste_from_left_click)
        self.canvas.selectionDragStarted.connect(self.prepare_selection_drag)
        self.canvas.selectionDragFinished.connect(self.finish_selection_drag)

        self.selected_label = QLabel("None")
        self.x_spin = self._make_float_spinbox()
        self.y_spin = self._make_float_spinbox()
        self.z_spin = self._make_float_spinbox()
        self.undo_button = QPushButton("< Undo")
        self.undo_button.clicked.connect(self.undo)
        self.redo_button = QPushButton("Redo >")
        self.redo_button.clicked.connect(self.redo)
        for button in (self.undo_button, self.redo_button):
            button.setStyleSheet("QPushButton { text-align: center; }")
        self.link_button = QPushButton("Link")
        self.link_button.clicked.connect(self.start_link)
        self.add_point_button = QPushButton("Add Vertex")
        self.add_point_button.clicked.connect(self.add_point)
        self.delete_point_button = QPushButton("Delete Vertex")
        self.delete_point_button.clicked.connect(self.delete_selected_point)
        self.show_indices_check = QCheckBox("Vertex IDs")
        self.show_indices_check.toggled.connect(self.canvas.set_show_vertex_indices)
        self.auto_align_check = QCheckBox("Auto Align")
        self.auto_align_check.setChecked(True)
        self.auto_align_check.toggled.connect(self.canvas.set_auto_align_enabled)
        self.auto_align_check.toggled.connect(lambda: self._update_clipboard_preview(self.canvas.last_pointer))
        self.auto_align_check.setToolTip(
            "Move: snap a vertex to nearby vertices, axes or aligned connections; "
            "snap a selection's center to the origin. Also snaps the clipboard anchor."
        )
        self.status_label = QLabel("")
        self.reset_button = QPushButton("Reset")
        self.reset_button.clicked.connect(self.reset_to_loaded)

        self._build_ui()
        self._update_controls()

    def keyPressEvent(self, event: QKeyEvent) -> None:
        focus = QApplication.focusWidget()
        while focus is not None and focus is not self:
            if isinstance(focus, (QLineEdit, QTextEdit, QPlainTextEdit, QAbstractSpinBox)):
                super().keyPressEvent(event)
                return
            focus = focus.parentWidget()
        if event.key() == Qt.Key.Key_Escape:
            self.cancel_operation()
            event.accept()
            return
        super().keyPressEvent(event)

    def cancel_operation(self) -> None:
        active = self.canvas._dragging_point or self.canvas._box_selecting or self._ghost_target is not None
        before = self._drag_start_state
        self._drag_start_state = None
        self.canvas.cancel_drag()
        self._close_clipboard_preview()
        if before is not None:
            self._restore_state(before)
            self._after_edit()
        if self._link_start_index >= 0:
            self.cancel_link()
        elif not active:
            self.clear_selection()

    def set_transform_mode(self, mode: str) -> None:
        if mode not in self.transform_actions:
            return
        # A lone vertex cannot be rotated or scaled, so it can only be moved.
        if mode != "move" and self.selected_vertex_count == 1 and not self.selected_edge_count:
            mode = "move"
        if self.canvas._dragging_point:
            self.cancel_operation()
        self.canvas.transform_mode = mode
        self.canvas._snap_preview_pairs.clear()
        self.transform_actions[mode].setChecked(True)
        self.canvas.update()

    def select_all(self) -> None:
        self.select_box(set(range(self._point_count())), set(self._iter_edges()), False)

    def select_shape(self) -> None:
        """Grow the selection to every vertex and link of the shapes it touches."""
        shape = set(self._selected_vertices_for_clipboard())
        pending = list(shape)
        while pending:
            for neighbour in self._connected_vertices(pending.pop()):
                if neighbour not in shape:
                    shape.add(neighbour)
                    pending.append(neighbour)
        if shape:
            edges = {edge for edge in self._iter_edges() if edge[0] in shape}
            self.select_box(shape, edges, False)

    @property
    def save_mode(self) -> str:
        if self._mode in ("otl2", "poo2"):
            return self._mode
        return "none"

    @property
    def outline_points(self) -> list[Point2D]:
        return list(self._points_2d)

    @property
    def projected_points(self) -> list[Point3D]:
        return [(point[0], point[1], point[2]) for point in self._points_3d]

    @property
    def polygons(self) -> list[Polygon]:
        return [list(group) for group in self._groups]

    @property
    def is_dirty(self) -> bool:
        return self._dirty

    @property
    def can_save(self) -> bool:
        return bool(
            (self._mode == "otl2" and self._model and self._model.otl2_payload_offset is not None)
            or (
                self._mode == "poo2"
                and self._model
                and self._model.poo2_payload_offset is not None
                and self._model.pol2_payload_offset is not None
            )
        )

    @property
    def can_undo(self) -> bool:
        return bool(self._undo_stack)

    @property
    def can_redo(self) -> bool:
        return bool(self._redo_stack)

    @property
    def can_reset(self) -> bool:
        if self._loaded_state is None:
            return False
        return self._current_signature() != _state_signature(self._loaded_state)

    @property
    def selected_index(self) -> int:
        return self._selected_index

    @property
    def has_selected_link(self) -> bool:
        return bool(self._selected_edges)

    @property
    def has_vertex_selection(self) -> bool:
        return bool(self._selected_indices)

    @property
    def selected_vertex_count(self) -> int:
        return len(self._selected_indices)

    @property
    def selected_edge_count(self) -> int:
        return len(self._selected_edges)

    @property
    def selected_vertex_indices(self) -> tuple[int, ...]:
        """Selected vertex IDs in stable display order."""
        return tuple(sorted(self._selected_indices))

    @property
    def selected_edges(self) -> tuple[tuple[int, int], ...]:
        """Selected connection endpoint IDs in stable display order."""
        return tuple(sorted(self._selected_edges))

    @property
    def has_clipboard(self) -> bool:
        return self._clipboard is not None and bool(self._clipboard.points)

    @property
    def has_any_selection(self) -> bool:
        return bool(self._selected_indices or self._selected_edges)


    @property
    def editable_point_count(self) -> int:
        return self._point_count()

    @property
    def editable_polygon_count(self) -> int:
        return len(self._groups)

    @property
    def editable_line_count(self) -> int:
        return _outline_line_count(self._groups)

    def set_model(self, model: SkltModel) -> None:
        self.restore_session(self.new_session(model))
        self.canvas.reset_view(fit_content=False)
        self._refresh_canvas()
        if self._mode == "poo2" and not self._points_3d:
            self.canvas.set_empty_workspace_view()
        self._update_controls()

    @staticmethod
    def new_session(model: SkltModel) -> OutlineSession:
        """A freshly loaded, clean document for ``model``."""
        points_2d = tuple((int(x), int(y)) for x, y in model.outline_points)
        points_3d = tuple((point[0], point[1], point[2]) for point in model.points)
        if model.has_outline_data:
            mode, groups, count = "otl2", model.outline_groups, len(points_2d)
        elif model.poo2_payload_offset is not None and model.pol2_payload_offset is not None:
            # Empty POO2/POL2 is a valid editable New document.  Do not require
            # a synthetic origin vertex just to enter wireframe edit mode.
            mode, groups, count = "poo2", model.polygons, len(points_3d)
        else:
            mode, groups, count = "none", [], 0
        selected = 0 if count else -1
        state = EditorState(
            mode=mode,
            points_2d=points_2d,
            points_3d=points_3d,
            groups=tuple(tuple(group) for group in groups),
            selected_index=selected,
            selected_indices=(selected,) if selected >= 0 else (),
            selected_edges=(),
        )
        return OutlineSession(model, state, state, _state_signature(state), [], [])

    def capture_session(self) -> OutlineSession:
        """The document being edited, to be resumed later with ``restore_session``."""
        return OutlineSession(
            model=self._model,
            state=self._snapshot(),
            loaded_state=self._loaded_state,
            clean_signature=self._clean_signature,
            undo_stack=list(self._undo_stack),
            redo_stack=list(self._redo_stack),
        )

    def restore_session(self, session: OutlineSession) -> None:
        """Edit ``session``'s document; the canvas framing is left to the caller."""
        self.cancel_operation()
        self._model = session.model
        self._restore_state(session.state)
        self._loaded_state = session.loaded_state
        self._undo_stack = list(session.undo_stack)
        self._redo_stack = list(session.redo_stack)
        self._clean_signature = session.clean_signature
        self._drag_start_state = None
        self._link_start_index = -1
        self._last_auto_align_message = ""
        self._update_dirty_from_signature()
        self._refresh_canvas()
        self._update_controls()
        self.undoRedoChanged.emit()

    def prepare_selection_drag(self) -> None:
        self._close_clipboard_preview()
        self._drag_start_state = self._snapshot()

    def finish_selection_drag(self) -> None:
        # Also handles a click without movement, or an invalid final sample.
        if self._drag_start_state is not None:
            self._push_history(self._drag_start_state, self._snapshot())
            self._drag_start_state = None

    def select_point(self, index: int, toggle: bool = False) -> None:
        point_count = self._point_count()
        if not (0 <= index < point_count):
            self.clear_selection()
            return
        if self._link_start_index >= 0 and index >= 0:
            self._finish_link(index)
            return

        if toggle:
            if index in self._selected_indices:
                self._selected_indices.remove(index)
            else:
                self._selected_indices.add(index)
            self._selected_index = index if index in self._selected_indices else -1
        else:
            self._selected_indices = {index}
            self._selected_edges.clear()
            self._selected_index = index

        self._selected_link = sorted(self._selected_edges)[0] if self._selected_edges else None
        self._sync_canvas_selection()
        self._update_controls()
        self.selectionChanged.emit(self._selected_index)

    def select_link(self, first: int, second: int, toggle: bool = False) -> None:
        if self._mode not in ("poo2", "otl2") or not self._has_edge(first, second):
            return
        self._link_start_index = -1
        edge = _edge_key(first, second)
        if toggle:
            if edge in self._selected_edges:
                self._selected_edges.remove(edge)
            else:
                self._selected_edges.add(edge)
        else:
            self._selected_indices.clear()
            self._selected_index = -1
            self._selected_edges = {edge}

        self._selected_link = sorted(self._selected_edges)[0] if self._selected_edges else None
        if self._selected_indices and self._selected_index not in self._selected_indices:
            self._selected_index = sorted(self._selected_indices)[0]
        if not self._selected_indices:
            self._selected_index = -1
        self._sync_canvas_selection()
        self._update_controls()
        self.selectionChanged.emit(self._selected_index)
        self.undoRedoChanged.emit()

    def select_box(self, indices_object: object, edges_object: object, additive: bool = False) -> None:
        point_count = self._point_count()
        indices = {
            index
            for index in indices_object
            if isinstance(index, int) and 0 <= index < point_count
        } if isinstance(indices_object, (set, list, tuple)) else set()
        edges = {
            _edge_key(first, second)
            for first, second in edges_object
            if isinstance(first, int)
            and isinstance(second, int)
            and 0 <= first < point_count
            and 0 <= second < point_count
            and self._has_edge(first, second)
        } if isinstance(edges_object, (set, list, tuple)) else set()

        self._link_start_index = -1
        if additive:
            self._selected_indices |= indices
            self._selected_edges |= edges
        else:
            self._selected_indices = indices
            self._selected_edges = edges
        self._selected_index = sorted(self._selected_indices)[0] if self._selected_indices else -1
        self._selected_link = sorted(self._selected_edges)[0] if self._selected_edges else None
        self._last_auto_align_message = (
            f"Box selected {len(indices)} vertex/vertices"
            + (f" and {len(edges)} link(s)" if edges else "")
        ) if (indices or edges) else "Box selection empty"
        self._sync_canvas_selection()
        self._update_controls()
        self.selectionChanged.emit(self._selected_index)
        self.undoRedoChanged.emit()

    def clear_selection(self) -> None:
        self._link_start_index = -1
        self._selected_index = -1
        self._selected_indices.clear()
        self._selected_link = None
        self._selected_edges.clear()
        self._last_auto_align_message = ""
        self._sync_canvas_selection()
        self._update_controls()
        self.selectionChanged.emit(-1)

    def _sync_canvas_selection(self) -> None:
        self.canvas.set_selection(
            set(self._selected_indices), set(self._selected_edges), self._selected_index
        )
        self.canvas.set_link_mode_active(self._link_start_index >= 0)

    def _iter_edges(self) -> list[tuple[int, int]]:
        point_count = len(self._points_3d) if self._mode == "poo2" else len(self._points_2d)
        return [
            _edge_key(left, right)
            for left, right in _group_edges(self._groups, point_count)
            if left != right
        ]


    def move_projected_points(
        self, point_positions: object, commit_undo: bool = True
    ) -> None:
        if self._mode not in ("otl2", "poo2") or not isinstance(point_positions, dict):
            return

        valid_positions: dict[int, ProjectedPoint] = {}
        for index, value in point_positions.items():
            if not isinstance(index, int):
                continue
            if not isinstance(value, tuple) and not isinstance(value, list):
                continue
            if len(value) != 2:
                continue
            if 0 <= index < self._point_count():
                coordinates = (float(value[0]), float(value[1]))
                if not all(math.isfinite(v) and abs(v) <= 1.0e30 for v in coordinates):
                    return
                valid_positions[index] = coordinates
        if not valid_positions:
            return

        before = self._snapshot() if commit_undo and self._drag_start_state is None else None
        if not commit_undo and self._drag_start_state is None:
            self._drag_start_state = self._snapshot()

        self._selected_link = sorted(self._selected_edges)[0] if self._selected_edges else None
        if self._mode == "poo2" and self.canvas.transform_mode == "move":
            valid_positions = self._snap_moved_group_center_to_origin(valid_positions)

        use_single_vertex_snap = len(valid_positions) == 1 and self._mode == "poo2" and self.canvas.transform_mode == "move"
        for index, (first_axis_value, second_axis_value) in valid_positions.items():
            if self._mode == "otl2":
                new_point = (_clamp_byte(round(first_axis_value)), _clamp_byte(round(second_axis_value)))
                if self._points_2d[index] != new_point:
                    self._points_2d[index] = new_point
            elif self._mode == "poo2":
                if use_single_vertex_snap:
                    first_axis_value, second_axis_value = self._auto_align_projected_vertex(
                        index, first_axis_value, second_axis_value
                    )
                else:
                    self._last_auto_align_message = ""
                coords = list(self._points_3d[index])
                coords[HUD_PROJECTION_AXES[0]] = float(first_axis_value)
                coords[HUD_PROJECTION_AXES[1]] = float(second_axis_value)
                new_point = (coords[0], coords[1], coords[2])
                if self._points_3d[index] != new_point:
                    self._points_3d[index] = new_point

        if self._selected_indices:
            self._selected_index = sorted(self._selected_indices)[0]
        elif len(valid_positions) == 1:
            self._selected_index = next(iter(valid_positions))
            self._selected_indices = {self._selected_index}
        self._after_edit()

        if self._mode == "poo2" and self.canvas.transform_mode == "move" and self.canvas._dragging_point:
            projected = self._projected_points()
            self.canvas._update_snap_preview({i: projected[i] for i in valid_positions})
        if commit_undo:
            before = self._drag_start_state or before or self._snapshot()
            self._drag_start_state = None
            self._push_history(before, self._snapshot())

    def _snap_moved_group_center_to_origin(
        self, positions: dict[int, ProjectedPoint]
    ) -> dict[int, ProjectedPoint]:
        if (
            self._mode != "poo2"
            or not self.auto_align_check.isChecked()
            or len(positions) < 2
        ):
            return positions
        center_x = sum(point[0] for point in positions.values()) / len(positions)
        center_z = sum(point[1] for point in positions.values()) / len(positions)
        scale = self.canvas.pixels_per_unit()
        threshold = 12.0 / scale
        if math.hypot(center_x, center_z) > threshold:
            return positions
        self._last_auto_align_message = "Auto Align: centered selection on origin"
        return {
            index: (point[0] - center_x, point[1] - center_z)
            for index, point in positions.items()
        }


    def undo(self) -> None:
        if self.canvas._dragging_point:
            self.cancel_operation()
        if not self._undo_stack:
            return

        edit = self._undo_stack.pop()
        self._restore_state(edit.before)
        self._redo_stack.append(edit)
        self._after_edit()

    def redo(self) -> None:
        if self.canvas._dragging_point:
            self.cancel_operation()
        if not self._redo_stack:
            return

        edit = self._redo_stack.pop()
        self._restore_state(edit.after)
        self._undo_stack.append(edit)
        self._after_edit()

    def add_point(self) -> None:
        if self._mode != "poo2":
            return

        self._link_start_index = -1
        self._selected_link = None
        if 0 <= self._selected_index < len(self._points_3d):
            self.add_point_near_index(self._selected_index)
        else:
            x, z = self.canvas.view_center_world()
            self.add_point_at_projected(x, z)

    def add_point_near_index(self, index: int) -> None:
        if self._mode != "poo2" or not (0 <= index < len(self._points_3d)):
            return
        x, y, z = self._points_3d[index]
        self._add_poo2_point((x + 10.0, y, z + 10.0))

    def add_point_at_projected(self, x_value: float, z_value: float) -> None:
        if self._mode != "poo2":
            return
        self._add_poo2_point((float(x_value), _average_y(self._points_3d), float(z_value)))

    def add_shape(self, shape: str) -> None:
        if self._mode != "poo2":
            return
        # Top-bar Add creates clean construction primitives at the editor origin.
        # Context-menu Add creates them exactly where the user opened the menu.
        self.add_shape_at_projected(shape, 0.0, 0.0)

    def add_shape_at_projected(self, shape: str, center_x: float, center_z: float) -> None:
        if self._mode != "poo2":
            return
        center_x, center_z = float(center_x), float(center_z)
        shape = shape.lower()
        radius = 80.0
        if shape == "triangle":
            count = 3
        elif shape == "square":
            count = 4
        elif shape == "pentagon":
            count = 5
        elif shape in {"circle", "round"}:
            count = 16
        else:
            return

        before = self._snapshot()
        y_value = _average_y(self._points_3d)
        first_index = len(self._points_3d)
        new_indices: list[int] = []
        start_angle = -math.pi / 2.0
        for step in range(count):
            angle = start_angle + (math.tau * step / count)
            x_value = center_x + math.cos(angle) * radius
            z_value = center_z + math.sin(angle) * radius
            self._points_3d.append((float(x_value), y_value, float(z_value)))
            new_indices.append(first_index + step)
        self._groups.append(new_indices)
        self._selected_indices = set(new_indices)
        self._selected_index = new_indices[0] if new_indices else -1
        self._selected_edges = {
            _edge_key(new_indices[i], new_indices[(i + 1) % len(new_indices)])
            for i in range(len(new_indices))
        } if len(new_indices) > 2 else set()
        self._selected_link = sorted(self._selected_edges)[0] if self._selected_edges else None
        self._link_start_index = -1
        self._last_auto_align_message = f"Added {shape}"
        self._push_history(before, self._snapshot())
        self._after_edit()
        self.canvas.ensure_points_visible(new_indices)
        self.selectionChanged.emit(self._selected_index)

    def _add_poo2_point(self, point: EditablePoint) -> None:
        before = self._snapshot()
        self._link_start_index = -1
        self._selected_link = None
        self._selected_edges.clear()
        self._points_3d.append(point)
        self._selected_index = len(self._points_3d) - 1
        self._selected_indices = {self._selected_index}
        self._push_history(before, self._snapshot())
        self._after_edit()
        # Adding a single vertex is a local edit, never a camera command.
        # In particular, the first "Vertex Here" in a New document must keep
        # the empty grid framing exactly as the user saw it before the click.

    def delete_selected_point(self) -> None:
        self.delete_selection(confirm=False)

    def delete_selection(self, confirm: bool = False) -> None:
        if self.canvas._dragging_point:
            self.cancel_operation()
        if self._mode != "poo2":
            return
        edges = set(self._selected_edges)
        vertices = set(self._selected_indices)
        if not vertices and not edges:
            return
        if not vertices:
            # Canc on a link-only selection behaves exactly like Unlink:
            # connections are unlinked, never deleted as geometry.
            self.delete_selected_link()
            return

        # No safety dialog here: Undo is available and faster for editing workflows.
        before = self._snapshot()
        self._link_start_index = -1
        self._delete_edges(edges)
        # Vertices picked explicitly are deleted with every incident link.  The
        # endpoints of a deleted connection survive unless no remaining
        # connection needs them, so unrelated geometry is never destroyed.
        used_vertices = {
            index for group in self._groups for index in group}
        for first, second in edges:
            for index in (first, second):
                if index not in used_vertices:
                    vertices.add(index)
        self._delete_vertices(vertices)
        self._last_auto_align_message = "Deleted selection"
        self._selected_indices.clear()
        self._selected_index = -1
        self._selected_edges.clear()
        self._selected_link = None
        self._push_history(before, self._snapshot())
        self._after_edit()
        self.selectionChanged.emit(-1)

    def _delete_vertices(self, deleted_indices: set[int]) -> None:
        deleted = {index for index in deleted_indices if 0 <= index < len(self._points_3d)}
        if not deleted:
            return
        index_map: dict[int, int] = {}
        new_points: list[EditablePoint] = []
        for old_index, point in enumerate(self._points_3d):
            if old_index in deleted:
                continue
            index_map[old_index] = len(new_points)
            new_points.append(point)

        remapped_groups: list[OutlineGroup] = []
        for group in self._groups:
            if any(index in deleted for index in group):
                continue
            remapped = [index_map[index] for index in group if index in index_map]
            if len(remapped) >= 2:
                remapped_groups.append(remapped)
        self._points_3d = new_points
        self._groups = remapped_groups

    def _delete_edges(self, edges: set[tuple[int, int]]) -> tuple[int, int]:
        removed_count = 0
        for first, second in sorted(edges):
            if self._has_edge(first, second):
                self._remove_edge_from_groups(first, second)
                removed_count += 1

        # Deleting a connection must never delete its vertices implicitly.
        # Standalone vertices are valid editable data and may be linked again
        # later; removing them here made link editing look destructive/random.
        return removed_count, 0

    def start_link(self) -> None:
        if self.canvas._dragging_point:
            self.cancel_operation()
        if (
            self._mode != "poo2"
            or len(self._selected_indices) != 1
            or not (0 <= self._selected_index < len(self._points_3d))
        ):
            return

        self._selected_link = None
        self._selected_edges.clear()
        self._sync_canvas_selection()
        self._link_start_index = self._selected_index
        self.canvas.set_link_mode_active(True)
        self._update_controls()

    def cancel_link(self) -> None:
        if self._link_start_index < 0:
            return
        self._link_start_index = -1
        self.canvas.set_link_mode_active(False)
        self._update_controls()

    def _finish_link(self, target_index: int) -> None:
        start_index = self._link_start_index
        self._link_start_index = -1
        self.canvas.set_link_mode_active(False)
        if start_index == target_index:
            self.select_point(target_index)
            return
        if not (
            0 <= start_index < len(self._points_3d)
            and 0 <= target_index < len(self._points_3d)
        ):
            self.select_point(target_index)
            return
        if self._has_edge(start_index, target_index):
            self.select_point(target_index)
            return

        before = self._snapshot()
        self._selected_link = None
        self._groups.append([start_index, target_index])
        self._selected_index = target_index
        self._selected_indices = {target_index}
        self._selected_edges.clear()
        self._push_history(before, self._snapshot())
        self._after_edit()
        self.selectionChanged.emit(target_index)

    def align_selected_horizontal(self) -> None:
        """Align the selected vertex horizontally by copying Z from the nearest linked vertex."""
        self._align_selected_projected_axis(axis=1)

    def align_selected_vertical(self) -> None:
        """Align the selected vertex vertically by copying X from the nearest linked vertex."""
        self._align_selected_projected_axis(axis=0)

    def _align_selected_projected_axis(self, axis: int) -> None:
        if self._mode != "poo2" or not (0 <= self._selected_index < len(self._points_3d)):
            return

        target = self._nearest_alignment_vertex(self._selected_index, axis)
        if target is None:
            return

        before = self._snapshot()
        self._selected_link = None
        coords = list(self._points_3d[self._selected_index])
        projected = self._projected_points()[target]
        coords[HUD_PROJECTION_AXES[axis]] = projected[axis]
        self._points_3d[self._selected_index] = (coords[0], coords[1], coords[2])
        self._link_start_index = -1
        self._push_history(before, self._snapshot())
        self._last_auto_align_message = (
            f"Aligned vertex {self._selected_index} to vertex {target}"
        )
        self._after_edit()
        self.selectionChanged.emit(self._selected_index)

    def _nearest_alignment_vertex(self, index: int, axis: int) -> int | None:
        projected = self._projected_points()
        if not (0 <= index < len(projected)):
            return None

        candidates = self._connected_vertices(index)
        if not candidates:
            candidates = [candidate for candidate in range(len(projected)) if candidate != index]
        if not candidates:
            return None

        moving = projected[index]
        other_axis = 1 - axis
        return min(
            candidates,
            key=lambda candidate: (
                abs(projected[candidate][axis] - moving[axis]),
                abs(projected[candidate][other_axis] - moving[other_axis]),
            ),
        )

    def _connected_vertices(self, index: int) -> list[int]:
        connected: set[int] = set()
        for group in self._groups:
            pairs = list(zip(group, group[1:]))
            if len(group) > 2:
                pairs.append((group[-1], group[0]))
            for left, right in pairs:
                if left == index:
                    connected.add(right)
                elif right == index:
                    connected.add(left)
        return sorted(connected)

    def _auto_align_projected_vertex(
        self, index: int, first_axis_value: float, second_axis_value: float
    ) -> tuple[float, float]:
        """Magnetically snap a vertex without ever rewriting topology.

        Point targets are strongest: when the cursor enters the screen-space
        magnet radius of another vertex (or the grid origin), Auto Align tries
        to snap both projected axes together.  Outside that radius each axis
        may still snap independently to any stable vertex or aligned edge.

        A connected endpoint is the one safety exception: Auto Align may align
        both axes toward it, but the final zero-length guard releases one axis
        if the result would collapse a live connection.  IDs and links are
        never merged, deleted or remapped by snapping.
        """
        if (
            self._mode != "poo2"
            or not self.auto_align_check.isChecked()
            or not (-1 <= index < len(self._points_3d))
        ):
            self._last_auto_align_message = ""
            return first_axis_value, second_axis_value

        projected = self._projected_points()
        scale = self.canvas.pixels_per_unit()

        # Keep the magnetic feel stable in screen space, independent of model
        # dimensions or current zoom.  Point snapping is intentionally a touch
        # stronger than line snapping.
        point_snap_threshold = 14.0 / scale
        axis_snap_threshold = 12.0 / scale
        line_snap_threshold = 10.0 / scale

        connected_vertices = set(self._connected_vertices(index))
        point_candidates: list[tuple[float, float, float, str]] = []
        x_candidates: list[tuple[float, float, str]] = []
        z_candidates: list[tuple[float, float, str]] = []

        # The visible grid origin is a real magnetic point, not a fake vertex.
        origin_distance = math.hypot(first_axis_value, second_axis_value)
        if origin_distance <= point_snap_threshold:
            point_candidates.append((origin_distance, 0.0, 0.0, "origin"))
        else:
            if abs(first_axis_value) <= axis_snap_threshold:
                x_candidates.append((abs(first_axis_value), 0.0, "origin"))
            if abs(second_axis_value) <= axis_snap_threshold:
                z_candidates.append((abs(second_axis_value), 0.0, "origin"))

        # Every stable vertex can act as a magnet, not only already-connected
        # endpoints.  Close 2D targets pull on both X and Z together; otherwise
        # either axis can align independently.
        for candidate, (x_value, z_value) in enumerate(projected):
            if candidate == index:
                continue
            x_distance = abs(x_value - first_axis_value)
            z_distance = abs(z_value - second_axis_value)
            point_distance = math.hypot(x_distance, z_distance)
            if point_distance <= point_snap_threshold:
                point_candidates.append(
                    (point_distance, x_value, z_value, f"v{candidate}")
                )
            else:
                if x_distance <= axis_snap_threshold:
                    x_candidates.append((x_distance, x_value, f"v{candidate}"))
                if z_distance <= axis_snap_threshold:
                    z_candidates.append((z_distance, z_value, f"v{candidate}"))

        line_x_candidates, line_z_candidates = _axis_aligned_line_snap_candidates(
            projected,
            self._iter_edges(),
            {index},
            (first_axis_value, second_axis_value),
            line_snap_threshold,
        )
        x_candidates.extend(
            (distance, value, f"line v{edge[0]}-v{edge[1]}")
            for distance, value, _target, edge in line_x_candidates
            if distance <= line_snap_threshold
        )
        z_candidates.extend(
            (distance, value, f"line v{edge[0]}-v{edge[1]}")
            for distance, value, _target, edge in line_z_candidates
            if distance <= line_snap_threshold
        )

        snapped_x = first_axis_value
        snapped_z = second_axis_value
        message_parts: list[str] = []

        if point_candidates:
            _distance, target_x, target_z, label = min(
                point_candidates, key=lambda item: item[0]
            )
            snapped_x = target_x
            snapped_z = target_z
            message_parts.extend((f"X→{label}", f"Z→{label}"))
        else:
            if x_candidates:
                _distance, value, label = min(x_candidates, key=lambda item: item[0])
                snapped_x = value
                message_parts.append(f"X→{label}")
            if z_candidates:
                _distance, value, label = min(z_candidates, key=lambda item: item[0])
                snapped_z = value
                message_parts.append(f"Z→{label}")

        # Auto Align must never collapse a live connection to zero length.
        # Preserve the strongest axis and release the other one when a magnetic
        # two-axis snap lands exactly on a connected endpoint.
        for candidate in connected_vertices:
            target_x, target_z = projected[candidate]
            if abs(snapped_x - target_x) > 1.0e-6 or abs(snapped_z - target_z) > 1.0e-6:
                continue
            x_was_snapped = abs(snapped_x - first_axis_value) > 1.0e-6
            z_was_snapped = abs(snapped_z - second_axis_value) > 1.0e-6
            if x_was_snapped and z_was_snapped:
                # Keep the axis requiring the smaller correction: it feels like
                # the stronger magnetic alignment while keeping the link visible.
                x_delta = abs(target_x - first_axis_value)
                z_delta = abs(target_z - second_axis_value)
                if x_delta <= z_delta:
                    snapped_z = second_axis_value
                    message_parts = [
                        part for part in message_parts if not part.startswith("Z→")
                    ]
                else:
                    snapped_x = first_axis_value
                    message_parts = [
                        part for part in message_parts if not part.startswith("X→")
                    ]
            elif x_was_snapped:
                snapped_x = first_axis_value
                message_parts = [part for part in message_parts if not part.startswith("X→")]
            elif z_was_snapped:
                snapped_z = second_axis_value
                message_parts = [part for part in message_parts if not part.startswith("Z→")]
            break

        self._last_auto_align_message = (
            "Auto Align: " + ", ".join(message_parts) if message_parts else ""
        )
        return snapped_x, snapped_z

    def delete_selected_link(self) -> None:
        if self._mode != "poo2" or not self._selected_edges:
            return
        before = self._snapshot()
        self._link_start_index = -1
        removed_count, removed_vertices = self._delete_edges(set(self._selected_edges))
        self._last_auto_align_message = _deleted_links_message(
            removed_count, removed_vertices
        )
        self._selected_link = None
        self._selected_edges.clear()
        self._push_history(before, self._snapshot())
        self._after_edit()
        self.selectionChanged.emit(-1)

    def _remove_edge_from_groups(self, first: int, second: int) -> None:
        target = _edge_key(first, second)
        new_groups: list[OutlineGroup] = []
        for group in self._groups:
            pairs = list(zip(group, group[1:]))
            if len(group) > 2:
                pairs.append((group[-1], group[0]))

            if not any(_edge_key(left, right) == target for left, right in pairs):
                new_groups.append(list(group))
                continue

            for left, right in pairs:
                if _edge_key(left, right) != target and left != right:
                    new_groups.append([left, right])
        self._groups = new_groups

    def copy_selection(self) -> None:
        if self.canvas._dragging_point:
            self.cancel_operation()
        if self._mode != "poo2":
            return
        vertex_indices = self._selected_vertices_for_clipboard()
        if not vertex_indices:
            return

        index_map = {old_index: new_index for new_index, old_index in enumerate(vertex_indices)}
        points = tuple(self._points_3d[index] for index in vertex_indices)
        copied_groups: list[tuple[int, ...]] = []
        for first, second in sorted(self._selected_edges):
            if first in index_map and second in index_map:
                copied_groups.append((index_map[first], index_map[second]))

        self._clipboard = ClipboardPayload(points=points, groups=tuple(copied_groups))
        self._ghost_target = self.canvas.view_center_world()
        self._update_clipboard_preview(self.canvas.last_pointer)
        self._last_auto_align_message = (
            f"Copied {len(points)} vertex/vertices"
            + (f" and {len(copied_groups)} link(s)" if copied_groups else "")
        )
        self._update_controls()
        self.undoRedoChanged.emit()

    def cut_selection(self) -> None:
        if self._mode != "poo2":
            return
        if not self._selected_indices and not self._selected_edges:
            return
        self.copy_selection()
        self.delete_selection(confirm=False)
        self._update_clipboard_preview(self.canvas.last_pointer)

    def _close_clipboard_preview(self) -> None:
        self._ghost_target = None
        self.canvas.ghost_points = []
        self.canvas.ghost_groups = ()
        self.canvas._snap_preview_pairs.clear()
        self.canvas.update()

    def _clipboard_placement(self, target: ProjectedPoint) -> list[EditablePoint]:
        if not self.has_clipboard:
            return []
        points = self._clipboard.points
        cx = sum(p[0] for p in points) / len(points)
        cz = sum(p[2] for p in points) / len(points)
        return [(p[0] + target[0] - cx, p[1], p[2] + target[1] - cz) for p in points]

    def _update_clipboard_preview(self, screen_pos=None) -> None:
        if self._ghost_target is None or not self.has_clipboard:
            return
        target = self.canvas._from_screen(screen_pos) if screen_pos is not None else self._ghost_target
        # Reuse the point magnet for the clipboard anchor; -1 has no incident edges.
        target = self._auto_align_projected_vertex(-1, *target)
        self._ghost_target = target
        self.canvas.ghost_points = [(p[0], p[2]) for p in self._clipboard_placement(target)]
        self.canvas.ghost_groups = self._clipboard.groups
        self.canvas.update()

    def _paste_from_context(self, x_value: float, z_value: float) -> None:
        if self._ghost_target is not None:
            self.paste_clipboard()
        else:
            self.paste_clipboard_at_projected(x_value, z_value)

    def _paste_from_left_click(self) -> None:
        # Left click is the fast paste while a clipboard preview is visible.
        if self._ghost_target is not None:
            self.paste_clipboard()

    def paste_clipboard(self) -> None:
        target_x, target_z = self._ghost_target or self.canvas.view_center_world()
        self.paste_clipboard_at_projected(target_x, target_z)

    def paste_clipboard_at_projected(self, target_x: float, target_z: float) -> None:
        if self.canvas._dragging_point:
            self.cancel_operation()
        if self._mode != "poo2" or self._clipboard is None or not self._clipboard.points:
            return

        before = self._snapshot()
        points = self._clipboard_placement((target_x, target_z))
        first_new_index = len(self._points_3d)
        self._points_3d.extend(points)
        new_indices = list(range(first_new_index, len(self._points_3d)))
        self._close_clipboard_preview()

        new_edges: set[tuple[int, int]] = set()
        for group in self._clipboard.groups:
            remapped = [first_new_index + index for index in group if 0 <= index < len(points)]
            if len(remapped) >= 2:
                self._groups.append(remapped)
                if len(remapped) == 2:
                    new_edges.add(_edge_key(remapped[0], remapped[1]))

        self._selected_indices = set(new_indices)
        self._selected_index = new_indices[0] if new_indices else -1
        self._selected_edges = new_edges
        self._selected_link = sorted(new_edges)[0] if new_edges else None
        self._link_start_index = -1
        self._last_auto_align_message = f"Pasted {len(new_indices)} vertex/vertices"
        self._push_history(before, self._snapshot())
        self._after_edit()
        self.canvas.ensure_points_visible(new_indices)
        self.selectionChanged.emit(self._selected_index)

    def _selected_vertices_explicit_only(self) -> set[int]:
        return {index for index in self._selected_indices if 0 <= index < len(self._points_3d)}

    def _selected_vertices_for_clipboard(self) -> list[int]:
        vertices = self._selected_vertices_explicit_only()
        for first, second in self._selected_edges:
            if 0 <= first < len(self._points_3d):
                vertices.add(first)
            if 0 <= second < len(self._points_3d):
                vertices.add(second)
        return sorted(vertices)

    def _add_unlink_action_to_menu(self, menu: QMenu):
        """Offer Unlink only while a connection is actually selected."""

        return menu.addAction("Unlink") if self._selected_edges else None

    def _add_select_shape_action_to_menu(self, menu: QMenu) -> None:
        # Select All works from any click: it takes the whole edited wireframe.
        select_all = menu.addAction("Select All")
        select_all.setShortcut("Ctrl+A")
        select_all.triggered.connect(lambda checked=False: self.select_all())
        action = menu.addAction("Select Shape")
        action.setShortcut("Ctrl+L")
        action.setEnabled(self.has_any_selection)
        action.triggered.connect(lambda checked=False: self.select_shape())
        menu.addSeparator()

    def _add_change_wireframe_action_to_menu(self, menu: QMenu) -> None:
        """Entity editor hook: swap the edited part for another wireframe file."""

        available = getattr(self, "component_change_available", None)
        if available is None or not available():
            return
        action = menu.addAction("Change Wireframe…")
        action.triggered.connect(lambda checked=False: self.componentChangeRequested.emit())
        menu.addSeparator()

    def _add_delete_action_to_menu(self, menu: QMenu):
        """Offer Delete only for vertex picks: links are removed by Unlink."""

        return menu.addAction("Delete") if self._selected_indices else None

    def _add_add_actions_to_menu(self, menu: QMenu) -> tuple[object, object, object, object, object]:
        add_menu = menu.addMenu("Add")
        vertex_action = add_menu.addAction("Vertex Here")
        triangle_action = add_menu.addAction("Triangle")
        square_action = add_menu.addAction("Square")
        pentagon_action = add_menu.addAction("Pentagon")
        circle_action = add_menu.addAction("Circle")
        if getattr(self, "component_add_enabled", False):
            add_menu.addSeparator()
            for key, label in (("hud_wireframe", "HUD"), ("mg_wireframe", "MG"),
                               ("wpn_wireframe_1", "Weapon 1"), ("wpn_wireframe_2", "Weapon 2"),
                               ("wireframe", "Unit / Weapon")):
                action = add_menu.addAction(f"Add {label} wireframe…")
                action.setEnabled(self.component_add_available(key))
                action.triggered.connect(lambda checked=False, key=key: self.componentAddRequested.emit(key))
        return vertex_action, triangle_action, square_action, pentagon_action, circle_action

    def _handle_add_menu_action(
        self,
        chosen: object,
        actions: tuple[object, object, object, object, object],
        x_value: float,
        z_value: float,
    ) -> bool:
        vertex_action, triangle_action, square_action, pentagon_action, circle_action = actions
        if chosen == vertex_action:
            self.add_point_at_projected(x_value, z_value)
            return True
        if chosen == triangle_action:
            self.add_shape_at_projected("triangle", x_value, z_value)
            return True
        if chosen == square_action:
            self.add_shape_at_projected("square", x_value, z_value)
            return True
        if chosen == pentagon_action:
            self.add_shape_at_projected("pentagon", x_value, z_value)
            return True
        if chosen == circle_action:
            self.add_shape_at_projected("circle", x_value, z_value)
            return True
        return False

    def _show_selection_context_menu(self, x_value: float, z_value: float, global_pos: QPoint) -> None:
        if self._mode == "otl2":
            self._show_outline_transform_menu(global_pos)
            return
        if self._mode != "poo2":
            return

        menu = QMenu(self)
        menu.addActions(list(self.transform_actions.values()))
        menu.addSeparator()
        undo_action = menu.addAction("< Undo")
        undo_action.setEnabled(self.can_undo)
        redo_action = menu.addAction("Redo >")
        redo_action.setEnabled(self.can_redo)
        menu.addSeparator()
        self._add_select_shape_action_to_menu(menu)
        copy_action = menu.addAction("Copy")
        copy_action.setEnabled(self.has_any_selection)
        cut_action = menu.addAction("Cut")
        cut_action.setEnabled(self.has_any_selection)
        paste_action = menu.addAction("Paste")
        paste_action.setEnabled(self.has_clipboard)
        menu.addSeparator()
        link_action = menu.addAction("Link")
        link_action.setEnabled(len(self._selected_indices) == 1)
        unlink_action = self._add_unlink_action_to_menu(menu)
        menu.addSeparator()
        delete_action = self._add_delete_action_to_menu(menu)
        add_actions = self._add_add_actions_to_menu(menu)
        menu.addSeparator()
        self._add_change_wireframe_action_to_menu(menu)
        cancel_action = menu.addAction("Cancel")

        chosen = menu.exec(global_pos)
        if chosen == undo_action:
            self.undo()
        elif chosen == redo_action:
            self.redo()
        elif chosen == copy_action:
            self.copy_selection()
        elif chosen == cut_action:
            self.cut_selection()
        elif chosen == paste_action:
            self._paste_from_context(x_value, z_value)
        elif chosen == link_action:
            self.start_link()
        elif unlink_action is not None and chosen == unlink_action:
            self.delete_selected_link()
        elif delete_action is not None and chosen == delete_action:
            self.delete_selection()
        elif self._handle_add_menu_action(chosen, add_actions, x_value, z_value):
            return
        elif chosen == cancel_action:
            self.cancel_operation()

    def _show_link_context_menu(self, first: int, second: int, x_value: float, z_value: float, global_pos: QPoint) -> None:
        if self._mode == "otl2":
            self._show_outline_transform_menu(global_pos)
            return
        if self._mode != "poo2" or not self._has_edge(first, second):
            return

        edge = _edge_key(first, second)
        if edge not in self._selected_edges:
            self.select_link(first, second, False)

        menu = QMenu(self)
        menu.addActions(list(self.transform_actions.values()))
        menu.addSeparator()
        undo_action = menu.addAction("< Undo")
        undo_action.setEnabled(self.can_undo)
        redo_action = menu.addAction("Redo >")
        redo_action.setEnabled(self.can_redo)
        menu.addSeparator()
        self._add_select_shape_action_to_menu(menu)
        copy_action = menu.addAction("Copy")
        cut_action = menu.addAction("Cut")
        paste_action = menu.addAction("Paste")
        paste_action.setEnabled(self.has_clipboard)
        menu.addSeparator()
        unlink_action = self._add_unlink_action_to_menu(menu)
        delete_link_action = self._add_delete_action_to_menu(menu)
        menu.addSeparator()
        self._add_change_wireframe_action_to_menu(menu)
        cancel_action = menu.addAction("Cancel")

        chosen = menu.exec(global_pos)
        if chosen == undo_action:
            self.undo()
        elif chosen == redo_action:
            self.redo()
        elif chosen == copy_action:
            self.copy_selection()
        elif chosen == cut_action:
            self.cut_selection()
        elif chosen == paste_action:
            self._paste_from_context(x_value, z_value)
        elif unlink_action is not None and chosen == unlink_action:
            self.delete_selected_link()
        elif delete_link_action is not None and chosen == delete_link_action:
            self.delete_selection()
        elif chosen == cancel_action:
            self.cancel_operation()

    def _show_point_context_menu(self, index: int, x_value: float, z_value: float, global_pos: QPoint) -> None:
        if self._mode == "otl2":
            self._show_outline_transform_menu(global_pos)
            return
        if self._mode != "poo2" or not (0 <= index < len(self._points_3d)):
            return

        self._link_start_index = -1
        if index not in self._selected_vertices_for_clipboard():
            self.select_point(index, False)

        menu = QMenu(self)
        menu.addActions(list(self.transform_actions.values()))
        menu.addSeparator()
        undo_action = menu.addAction("< Undo")
        undo_action.setEnabled(self.can_undo)
        redo_action = menu.addAction("Redo >")
        redo_action.setEnabled(self.can_redo)
        menu.addSeparator()
        self._add_select_shape_action_to_menu(menu)
        copy_action = menu.addAction("Copy")
        cut_action = menu.addAction("Cut")
        paste_action = menu.addAction("Paste")
        paste_action.setEnabled(self.has_clipboard)
        menu.addSeparator()
        link_action = menu.addAction("Link")
        link_action.setEnabled(len(self._selected_indices) == 1)
        unlink_action = self._add_unlink_action_to_menu(menu)
        delete_action = self._add_delete_action_to_menu(menu)
        add_actions = self._add_add_actions_to_menu(menu)
        menu.addSeparator()
        align_h_action = menu.addAction("Align Horizontally")
        align_v_action = menu.addAction("Align Vertically")
        align_h_action.setEnabled(len(self._selected_indices) == 1)
        align_v_action.setEnabled(len(self._selected_indices) == 1)
        menu.addSeparator()
        self._add_change_wireframe_action_to_menu(menu)
        cancel_action = menu.addAction("Cancel")

        chosen = menu.exec(global_pos)
        if chosen == undo_action:
            self.undo()
        elif chosen == redo_action:
            self.redo()
        elif chosen == copy_action:
            self.copy_selection()
        elif chosen == cut_action:
            self.cut_selection()
        elif chosen == paste_action:
            self._paste_from_context(x_value, z_value)
        elif chosen == link_action:
            self.start_link()
        elif unlink_action is not None and chosen == unlink_action:
            self.delete_selected_link()
        elif delete_action is not None and chosen == delete_action:
            self.delete_selected_point()
        elif self._handle_add_menu_action(chosen, add_actions, x_value, z_value):
            return
        elif chosen == align_h_action:
            self.align_selected_horizontal()
        elif chosen == align_v_action:
            self.align_selected_vertical()
        elif chosen == cancel_action:
            self.cancel_operation()

    def _show_empty_context_menu(self, x_value: float, z_value: float, global_pos: QPoint) -> None:
        if self._mode == "otl2":
            self._show_outline_transform_menu(global_pos)
            return
        if self._mode != "poo2":
            return

        menu = QMenu(self)
        menu.addActions(list(self.transform_actions.values()))
        menu.addSeparator()
        undo_action = menu.addAction("< Undo")
        undo_action.setEnabled(self.can_undo)
        redo_action = menu.addAction("Redo >")
        redo_action.setEnabled(self.can_redo)
        menu.addSeparator()
        self._add_select_shape_action_to_menu(menu)
        paste_action = menu.addAction("Paste")
        paste_action.setEnabled(self.has_clipboard)
        menu.addSeparator()
        add_actions = self._add_add_actions_to_menu(menu)
        reset_action = menu.addAction("Reset")
        reset_action.setEnabled(self.can_reset)
        menu.addSeparator()
        self._add_change_wireframe_action_to_menu(menu)
        cancel_action = menu.addAction("Cancel")

        chosen = menu.exec(global_pos)
        if chosen == undo_action:
            self.undo()
        elif chosen == redo_action:
            self.redo()
        elif chosen == paste_action:
            self._paste_from_context(x_value, z_value)
        elif self._handle_add_menu_action(chosen, add_actions, x_value, z_value):
            return
        elif chosen == reset_action:
            self.reset_to_loaded()
        elif chosen == cancel_action:
            self.cancel_operation()

    def _show_outline_transform_menu(self, global_pos: QPoint) -> None:
        menu = QMenu(self)
        menu.addActions(list(self.transform_actions.values()))
        menu.exec(global_pos)

    def reset_to_loaded(self) -> None:
        if self.canvas._dragging_point:
            self.cancel_operation()
        if self._loaded_state is None:
            self.canvas.reset_view()
            self.resetApplied.emit()
            return

        before = self._snapshot()
        if before != self._loaded_state:
            self._link_start_index = -1
            self._selected_link = None
            self._selected_edges.clear()
            self._selected_indices.clear()
            self._selected_index = -1
            self._last_auto_align_message = ""
            self._push_history(before, self._loaded_state)
            self._restore_state(self._loaded_state)
            self._after_edit()
        self.canvas.reset_view()
        if self._mode == "poo2" and not self._points_3d:
            self.canvas.set_empty_workspace_view()
        self.resetApplied.emit()

    def mark_clean(self) -> None:
        self._clean_signature = self._current_signature()
        self._update_dirty_from_signature()
        self._update_controls()
        self.undoRedoChanged.emit()

    def mark_dirty(self) -> None:
        # Used for File -> New: the generated model is valid but unsaved.
        self._clean_signature = ()
        self._update_dirty_from_signature()
        self._update_controls()
        self.undoRedoChanged.emit()

    def _move_otl2_point(self, index: int, x_value: float, y_value: float) -> None:
        if not (0 <= index < len(self._points_2d)):
            return
        new_point = (_clamp_byte(round(x_value)), _clamp_byte(round(y_value)))
        if self._points_2d[index] == new_point:
            return
        self._points_2d[index] = new_point
        self._selected_index = index
        self._after_edit()


    def _build_ui(self) -> None:
        layout = QHBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.addWidget(self.canvas)

    def _make_float_spinbox(self) -> QDoubleSpinBox:
        spin = QDoubleSpinBox()
        spin.setRange(-1000000.0, 1000000.0)
        spin.setDecimals(3)
        spin.setSingleStep(1.0)
        spin.setKeyboardTracking(False)
        spin.valueChanged.connect(self._spinbox_changed)
        return spin

    def _spinbox_changed(self) -> None:
        if self._syncing_controls or self._selected_index < 0:
            return

        before = self._snapshot()
        if self._mode == "otl2":
            self._move_otl2_point(
                self._selected_index, self.x_spin.value(), self.y_spin.value()
            )
        elif self._mode == "poo2":
            self._move_poo2_manual_vertex(
                self._selected_index,
                (self.x_spin.value(), self.y_spin.value(), self.z_spin.value()),
            )
        self._push_history(before, self._snapshot())

    def _move_poo2_manual_vertex(self, index: int, new_point: EditablePoint) -> None:
        if not (0 <= index < len(self._points_3d)):
            return
        if self._points_3d[index] == new_point:
            return
        self._points_3d[index] = new_point
        self._selected_index = index
        self._after_edit()

    def _refresh_canvas(self) -> None:
        if self._mode == "otl2":
            self.canvas.set_view(
                [(float(x), float(y)) for x, y in self._points_2d],
                self._groups,
                self._selected_index,
                "OTL2/OLPL vertex mode - 0..255 byte coordinate space",
                True,
                None,
                set(self._selected_indices),
                set(self._selected_edges),
            )
        elif self._mode == "poo2":
            self.canvas.set_view(
                self._projected_points(),
                self._groups,
                self._selected_index,
                "",
                False,
                self._selected_link,
                set(self._selected_indices),
                set(self._selected_edges),
            )
        else:
            self.canvas.set_view(
                [],
                [],
                -1,
                "",
                False,
                None,
                set(),
                set(),
            )

    def _update_controls(self) -> None:
        self._syncing_controls = True
        point_count = self._point_count()
        has_single_vertex_selection = (
            len(self._selected_indices) == 1 and 0 <= self._selected_index < point_count
        )
        has_any_selection = bool(self._selected_indices or self._selected_edges)

        if self._mode == "otl2":
            self.x_spin.setDecimals(0)
            self.y_spin.setDecimals(0)
            self.z_spin.setDecimals(0)
            self.x_spin.setRange(0, 255)
            self.y_spin.setRange(0, 255)
            self.z_spin.setRange(0, 0)
        elif self._mode == "poo2":
            for spin in (self.x_spin, self.y_spin, self.z_spin):
                spin.setDecimals(3)
                spin.setRange(-1000000.0, 1000000.0)

        self.x_spin.setEnabled(has_single_vertex_selection)
        self.y_spin.setEnabled(has_single_vertex_selection)
        self.z_spin.setEnabled(has_single_vertex_selection and self._mode == "poo2")
        # set_transform_mode turns Rotate/Scale of a lone vertex into Move:
        # grey them out so the choice is visibly unavailable, not silently ignored.
        lone_vertex = self.selected_vertex_count == 1 and not self.selected_edge_count
        for mode in ("rotate", "scale"):
            action = self.transform_actions[mode]
            action.setEnabled(not lone_vertex)
            action.setToolTip(
                f"{mode.title()} needs two or more vertices or a line."
                if lone_vertex else f"{mode.title()} ({action.shortcut().toString()})")
        if (lone_vertex and self.canvas.transform_mode != "move"
                and not self.canvas._dragging_point):
            self.set_transform_mode("move")

        if has_single_vertex_selection:
            self.selected_label.setText(str(self._selected_index))
            if self._mode == "otl2":
                x, y = self._points_2d[self._selected_index]
                self.x_spin.setValue(x)
                self.y_spin.setValue(y)
                self.z_spin.setValue(0)
            else:
                x, y, z = self._points_3d[self._selected_index]
                self.x_spin.setValue(x)
                self.y_spin.setValue(y)
                self.z_spin.setValue(z)
        else:
            if self._selected_indices or self._selected_edges:
                parts: list[str] = []
                if self._selected_indices:
                    parts.append(f"{len(self._selected_indices)} vertices")
                if self._selected_edges:
                    parts.append(f"{len(self._selected_edges)} links")
                self.selected_label.setText(" + ".join(parts))
            else:
                self.selected_label.setText("none")
            self.x_spin.setValue(0)
            self.y_spin.setValue(0)
            self.z_spin.setValue(0)

        can_edit_structure = self._mode == "poo2"
        self.link_button.setEnabled(can_edit_structure and has_single_vertex_selection)
        self.link_button.setText(
            "Link: pick target vertex" if self._link_start_index >= 0 else "Link"
        )
        if self._link_start_index >= 0:
            self.status_label.setText("Link mode: click another vertex")
        elif self._selected_edges:
            if len(self._selected_edges) == 1 and self._selected_link is not None:
                self.status_label.setText(
                    f"Selected link v{self._selected_link[0]}-v{self._selected_link[1]}"
                )
            else:
                self.status_label.setText(f"Selected {len(self._selected_edges)} links")
        elif self._selected_indices:
            self.status_label.setText(
                self._last_auto_align_message or f"Selected {len(self._selected_indices)} vertices"
            )
        else:
            self.status_label.setText(self._last_auto_align_message)
        self.add_point_button.setEnabled(can_edit_structure)
        self.delete_point_button.setEnabled(can_edit_structure and has_any_selection)
        self.undo_button.setEnabled(self.can_undo)
        self.redo_button.setEnabled(self.can_redo)
        self.reset_button.setEnabled(self.can_reset)
        self._syncing_controls = False

    def _has_edge(self, first: int, second: int) -> bool:
        edge_key = {first, second}
        for group in self._groups:
            pairs = list(zip(group, group[1:]))
            if len(group) > 2:
                pairs.append((group[-1], group[0]))
            for left, right in pairs:
                if {left, right} == edge_key:
                    return True
        return False

    def _projected_points(self) -> list[ProjectedPoint]:
        return [
            (point[HUD_PROJECTION_AXES[0]], point[HUD_PROJECTION_AXES[1]])
            for point in self._points_3d
        ]

    def _point_count(self) -> int:
        if self._mode == "otl2":
            return len(self._points_2d)
        if self._mode == "poo2":
            return len(self._points_3d)
        return 0

    def _push_history(self, before: EditorState, after: EditorState) -> None:
        if before == after:
            return
        self._undo_stack.append(HistoryEdit(before, after))
        self._redo_stack.clear()
        self.undoRedoChanged.emit()

    def _restore_state(self, state: EditorState) -> None:
        self._mode = state.mode
        self._points_2d = [tuple(point) for point in state.points_2d]
        self._points_3d = [tuple(point) for point in state.points_3d]
        self._groups = [list(group) for group in state.groups]
        self._selected_indices = {
            index for index in state.selected_indices if 0 <= index < self._point_count()
        }
        self._selected_index = (
            state.selected_index if state.selected_index in self._selected_indices else -1
        )
        if self._selected_indices and self._selected_index < 0:
            self._selected_index = sorted(self._selected_indices)[0]
        self._selected_edges = {
            edge for edge in (_edge_key(*edge) for edge in state.selected_edges) if self._has_edge(*edge)
        }
        self._selected_link = sorted(self._selected_edges)[0] if self._selected_edges else None

    def _snapshot(self) -> EditorState:
        return EditorState(
            mode=self._mode,
            points_2d=tuple((int(x), int(y)) for x, y in self._points_2d),
            points_3d=tuple((x, y, z) for x, y, z in self._points_3d),
            groups=tuple(tuple(group) for group in self._groups),
            selected_index=self._selected_index,
            selected_indices=tuple(sorted(self._selected_indices)),
            selected_edges=tuple(sorted(self._selected_edges)),
        )

    def _after_edit(self) -> None:
        self._update_dirty_from_signature()
        self._refresh_canvas()
        self._update_controls()
        self.geometryChanged.emit()
        self.undoRedoChanged.emit()

    def _current_signature(self) -> tuple:
        return _state_signature(self._snapshot())

    def _update_dirty_from_signature(self) -> None:
        dirty = self._current_signature() != self._clean_signature
        if self._dirty == dirty:
            return
        self._dirty = dirty
        self.dirtyChanged.emit(dirty)


