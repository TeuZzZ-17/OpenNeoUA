"""Sector interaction on the existing Map Editor GPU/software viewport."""

import os
from dataclasses import replace

import math

from PySide6.QtCore import QEvent, QRectF, QPointF, Qt, Signal
from PySide6.QtGui import QColor, QPainter, QPalette, QPen, QPolygonF
from PySide6.QtWidgets import QApplication, QToolTip

from entity_designer.script_model import turret_limit_grid
from map_editor.render.gpu_viewport import GpuMapViewport, available
from map_editor.render.sector_mesh import SectorMesh
from map_editor.core.ldf_model import DEFAULT_HGT, LdfDocument
from studio.rendering.asset_viewport import PickShape, resolve_pick_shape
from studio.rendering.axis_handles import axis_drag_amount, axis_handle_at, axis_handles, draw_axis_handles
from studio.ui.cursor_themes import studio_cursor
from studio.ui.style import theme_accent_color
from studio.rendering.indexed import retail_source_face_front_facing


# A BASE wider than this (in either direction) spans more than one and a half
# cells: it was made for the whole sector, like ST_MACHT or GS_BIG (900 x 900).
WHOLE_SECTOR_EXTENT = 450
# Rotation arrows: clockwise quarter turns -> world direction (x, z) on the grid.
ROTATION_DIRECTIONS = {0: (0, 1), 1: (1, 0), 2: (0, -1), 3: (-1, 0)}


def covers_sector(library, model):
    """True when a model (ID or BASE name) is built for the full sector."""
    if library is None:
        return False
    if not isinstance(model, str):
        models = library.assets.sdf.models
        if model is None or not 0 <= model < len(models):
            return False
        model = models[model].base
    cache = library.__dict__.setdefault("_whole_sector_cache", {})
    key = model.casefold()
    if key not in cache:
        faces = library._base_faces(model) or ()
        xs = [v[0] for face in faces for v in face.vertices]
        zs = [v[2] for face in faces for v in face.vertices]
        cache[key] = bool(xs) and max(max(xs) - min(xs), max(zs) - min(zs)) > WHOLE_SECTOR_EXTENT
    return cache[key]


class PreviewLibrary:
    """Select a damage state without changing the shared renderer or authored data."""
    def __init__(self, library, state=0, model=None, mesh_override=None):
        self.library = library
        self.state = state
        self.model = model
        self.mesh_override = mesh_override
        self.preview_face_codes = {}
        self.preview_styles = []

    def __getattr__(self, name):
        return getattr(self.library, name)

    def mesh(self, typ, state=0):
        if self.mesh_override is not None:
            return self.mesh_override
        if self.model is None:
            return self.library.mesh(typ, self.state)
        name = self.library.assets.sdf.models[self.model].base
        faces = self.library._base_faces(name)
        return SectorMesh(typ, [(face, 0, 0) for face in faces or ()],
                          missing=[] if faces is not None else [name])


class SectorViewport(GpuMapViewport):
    cellsPicked = Signal(int, bool)
    cellsRangePicked = Signal(int)
    cellContextRequested = Signal(int, object)
    modelDropped = Signal(int, int)
    placementRequested = Signal(int)
    placementHovered = Signal(object)
    previewFailed = Signal(str)
    cellsBoxPicked = Signal(object, bool)
    selectionCleared = Signal()
    cellDragStarted = Signal(int)
    navigationRequested = Signal(int, object)
    applyRequested = Signal()
    cellActivated = Signal(int)
    rotationChosen = Signal(int)
    flakPositionPicked = Signal(float, float, float)
    flakSelected = Signal(int)
    flakNudged = Signal(float, float, float)

    def __init__(self, parent=None, *, top_down=False):
        enabled = os.environ.get("NME_RENDERER", "").casefold() != "software" and available()
        super().__init__(parent, enable_gpu=enabled)
        self.selected_cells = {4}
        self.occupied_cells = set()
        self.top_down = top_down
        self.animation_time_ms = 0.0
        self.model_source = None
        self.placement_active = False
        self.cell_details = {}
        self.target_cells = set()
        self._ghost_mesh = None
        self._ghost_spec = None
        self._source_library = None
        self._number, self._state = 0, 0
        self._cell_press = None
        self._gesture = None
        self._selection_box = None
        self.hover_cell = None
        # Clockwise quarter turns offered as arrows ({turns: allowed}); None when not rotating.
        self.rotation_choices = None
        self._rotation_hover = None
        self.flak_mounts = []
        self.selected_flak = -1
        self.flak_placement_mode = False
        self.flak_limits = None
        self.flak_show_arc = True
        self.flak_kinds = []
        # Buildings tab: the mouse edits only turrets and the camera, never sector cells.
        self.building_mode = False
        self._dragging_flak = None
        self._drag_flak_start = None
        self._drag_flak_origin = None
        self._drag_flak_axis = None
        self._flak_axis_hover = None
        self.setAcceptDrops(True)
        self.setMouseTracking(True)
        self.contextRequested.connect(self._request_context)
        self.single = False
        self.model_preview = False
        self._home_camera = None
        self.set_grid(False)
        self.set_sky_visible(False)
        self.setToolTip("Left click: select cell · Ctrl+click: add cell · Right drag: orbit · Middle drag: pan · Wheel: zoom")

    def set_library(self, library):
        if isinstance(library, PreviewLibrary) and not self.top_down:
            from .playback_mesh import PlaybackMesh
            library = PlaybackMesh(library, self.camera)
            library.time_ms = self.animation_time_ms
        super().set_library(library)

    def show_sector(self, library, number, *, state=0, model=None, reset=False):
        camera = self.camera.copy()
        self._source_library, self._number, self._state = library, number, state
        self._ghost_spec = self._ghost_mesh = None
        self.target_cells.clear()
        self.model_preview = model is not None
        sector = library.assets.sdf.sectors.get(number)
        self.single = sector.single if sector else False
        preview = PreviewLibrary(library, state, model)
        if not self.top_down:
            from .playback_mesh import PlaybackMesh
            preview = PlaybackMesh(preview, self.camera)
            preview.time_ms = getattr(self, "animation_time_ms", 0.0)
        self.set_library(preview)
        if self.doc is None:
            doc = LdfDocument(mw=1, mh=1)
            doc.grids["hgt"][0][0] = DEFAULT_HGT
            doc.grids["blg"][0][0] = "00"
            doc.grids["own"][0][0] = 0
            self.set_document(doc)
        self.doc.grids["type"][0][0] = f"{number:02x}"
        self.scene_changed()
        if reset:
            super().reset_camera()
            mesh = self.lib.mesh(number)
            if mesh.faces:
                bounds = mesh.bounds
                self.camera.center = (600 + (bounds[0] + bounds[3]) / 2,
                                      (bounds[1] + bounds[4]) / 2,
                                      -600 + (bounds[2] + bounds[5]) / 2)
                extent = max(1000, bounds[3] - bounds[0], bounds[4] - bounds[1], bounds[5] - bounds[2])
                self.camera.zoom = min(self.width(), self.height()) / (extent * 1.8)
            self._home_camera = self.camera.copy()
        else:
            self.camera = camera
        if self.top_down:
            self._fit_top()
        self.update()

    def sample_animation(self, time_ms, *, force=False):
        """Refresh animated geometry only; navigation and selection stay untouched."""
        self.animation_time_ms = time_ms
        if self.lib is None or self.top_down:
            return
        if (not force and hasattr(self.lib, "has_dynamic_content")
                and not self.lib.has_dynamic_content(self._number, self._state)):
            return
        self.lib.time_ms = time_ms
        self.lib.camera = self.camera
        self.world_scene._templates.clear()
        self.world_scene._previews.clear()
        self.world_scene._cell_keys.clear()
        self.world_scene._row_keys.clear()
        self.scene_changed()

    def _fit_top(self):
        self.camera.yaw, self.camera.pitch = 180, 90
        self.camera.perspective = False
        self.camera.center, self.camera.pan = (600, 0, -600), (0, 0)
        self.camera.zoom = max(1, min(self.width(), self.height()) - 24) / 900

    def resizeEvent(self, event):
        super().resizeEvent(event)
        if self.top_down:
            self._fit_top()

    def reset_camera(self):
        if self.top_down:
            self._fit_top()
            self.update()
            return
        if self._home_camera is None:
            return super().reset_camera()
        self.camera = self._home_camera.copy()
        self.camera.width, self.camera.height = self.width(), self.height()
        self.cameraChanged.emit()
        self.update()

    def cell_index(self, ox, oz):
        return 4 if self.single else (1 - round(oz / 300)) * 3 + round(ox / 300) + 1

    def pick_subcell(self, point):
        """Use the Model Editor's depth picker before falling back to the ground grid."""
        if self.lib is None or self.doc is None or self.model_preview:
            return None
        number = int(self.doc.grids["type"][0][0], 16)
        shapes = []
        for order, (face, ox, oz) in enumerate(self.lib.mesh(number).faces):
            camera = tuple(self.camera.to_camera((x + ox + 600, y, z + oz - 600))
                           for x, y, z in face.vertices)
            if not retail_source_face_front_facing(camera):
                continue
            polygon = QPolygonF([QPointF(*self.camera.to_screen(vertex)) for vertex in camera])
            cell = self.cell_index(ox, oz)
            shapes.append(PickShape(polygon, replace(face, owner=str(cell)), camera, order))
        picked = resolve_pick_shape(shapes, point)
        if picked is not None:
            return int(picked.face.owner)
        ground = self.camera.screen_to_ground(point.x(), point.y(), 0)
        if ground is None:
            return None
        x, _, z = ground
        col, row = int((x - 150) // 300), int((-z - 150) // 300)
        return (4 if self.single else row * 3 + col) if 0 <= col < 3 and 0 <= row < 3 else None

    def frame_selection(self):
        if self.doc is None or self.lib is None:
            return
        mesh = self.lib.mesh(int(self.doc.grids["type"][0][0], 16))
        points = [(x + ox + 600, y, z + oz - 600) for face, ox, oz in mesh.faces
                  if self.model_preview or self.cell_index(ox, oz) in self.selected_cells
                  for x, y, z in face.vertices]
        if not points:
            return
        lows = tuple(min(p[axis] for p in points) for axis in range(3))
        highs = tuple(max(p[axis] for p in points) for axis in range(3))
        self.camera.center = tuple((low + high) / 2 for low, high in zip(lows, highs))
        self.camera.pan = (0, 0)
        extent = max(300, *(high - low for low, high in zip(lows, highs)))
        self.camera.zoom = min(self.width(), self.height()) / (extent * 1.8)
        self.cameraChanged.emit()
        self.update()

    def capture_preview(self, width=1024):
        current = self.lib
        if self._ghost_mesh is None:
            return self._capture_preview(width)
        self.set_library(PreviewLibrary(self._source_library, self._state))
        try:
            return self._capture_preview(width)
        finally:
            self.set_library(current)

    def _capture_preview(self, width=1024):
        """Render the current view through the shared renderer, without editor overlays."""
        if self.lib is None or self.doc is None:
            raise ValueError("Open a sector or model first.")
        camera = self.camera.copy()
        ratio = width / max(1, self.width())
        camera.width, camera.height = width, max(1, round(self.height() * ratio))
        camera.zoom *= ratio
        camera.pan = tuple(value * ratio for value in camera.pan)
        if self.renderer is not None and not self._software_fallback:
            from OpenGL import GL
            from PySide6.QtOpenGL import QOpenGLFramebufferObject
            self._canvas.makeCurrent()
            target = None
            try:
                self._paint_gpu()
                target = QOpenGLFramebufferObject(camera.width, camera.height)
                self.renderer.render(camera, camera.width, camera.height, target.handle(), owner_colors={},
                                     grid=False, sky=False, overlays=False, transparent_background=True)
                return target.toImage()
            finally:
                del target
                GL.glBindFramebuffer(GL.GL_FRAMEBUFFER, self._canvas.defaultFramebufferObject())
                self._canvas.doneCurrent()
                self._gpu_camera_key = None
                self.update()
        from map_editor.render.map_scene import render_scene, scene_polygons
        frame = render_scene(scene_polygons(self.lib, self.doc, self.terrain, camera), camera, self.lib.tables)
        frame.rgba[frame.cell_ids == 0, 3] = 0
        return frame.image()

    def set_ghost(self, model=None, cells=(), *, placements=None, hidden=()):
        """Replace target geometry in the shared scene; native tables stay untouched."""
        targets = frozenset(cells)
        placements = tuple((model, cell) for cell in sorted(targets)) if placements is None and model is not None else tuple(placements or ())
        spec = (placements, targets, frozenset(hidden))
        if spec == self._ghost_spec or self._source_library is None or self.model_preview:
            return
        self._ghost_spec = spec
        self.target_cells = set(targets)
        library = self._source_library
        preview = PreviewLibrary(library, self._state)
        self._ghost_mesh = None
        if placements:
            original = preview.mesh(self._number)
            # A whole-sector model is shown centered over the full sector,
            # the way it is placed (the sector becomes one large cell).
            whole = any(covers_sector(library, model) for model, _cell in placements)
            if whole:
                targets = frozenset({4} if self.single else range(9))
                placements = placements[:1]
                self.target_cells = set(targets)
            removed = targets | frozenset(hidden)
            faces = [(face, ox, oz) for face, ox, oz in original.faces
                     if self.cell_index(ox, oz) not in removed]
            ghosts = []
            for model, cell in placements:
                if isinstance(model, str):
                    name = model
                elif model is not None and 0 <= model < len(library.assets.sdf.models):
                    name = library.assets.sdf.models[model].base
                else:
                    continue
                source = library._base_faces(name)
                if source is None:
                    self.previewFailed.emit(f"Preview unavailable: {name}")
                    continue
                ox, oz = (0, 0) if self.single or whole else ((cell % 3 - 1) * 300, (1 - cell // 3) * 300)
                # Faces need separate identities when a BASE is also used in unchanged cells.
                for face in source:
                    ghost = replace(face)
                    ghosts.append((ghost, ox, oz))
                    preview.preview_face_codes[id(ghost)] = -2
            if ghosts:
                self._ghost_mesh = SectorMesh(self._number, ghosts)
                preview.mesh_override = SectorMesh(self._number, faces + ghosts, original.resolved, original.missing)
                preview.preview_styles = [(160, 160, 160, 3)]
        self.set_library(preview)
        self.update()

    def cell_polygon(self, index):
        col, row = index % 3, index // 3
        half = 450 if self.single else 150
        x, z = 600 + (col - 1) * 300, -600 + (1 - row) * 300
        return QPolygonF([QPointF(*self.camera.world_to_screen((px, -2, pz))[0])
                          for px, pz in ((x-half, z-half), (x+half, z-half),
                                         (x+half, z+half), (x-half, z+half))])

    def _rotation_arrows(self):
        """Screen center and tip of each rotation arrow around the selected cells."""
        cells = self.selected_cells or {4}
        xs = [600 + (c % 3 - 1) * 300 for c in cells]
        zs = [-600 + (1 - c // 3) * 300 for c in cells]
        cx, cz = (min(xs) + max(xs)) / 2, (min(zs) + max(zs)) / 2
        reach = {0: max(zs) - cz, 1: max(xs) - cx, 2: cz - min(zs), 3: cx - min(xs)}
        center = QPointF(*self.camera.world_to_screen((cx, -2, cz))[0])
        arrows = {}
        for quarter, (dx, dz) in ROTATION_DIRECTIONS.items():
            distance = reach[quarter] + 230
            tip = QPointF(*self.camera.world_to_screen((cx + dx * distance, -2, cz + dz * distance))[0])
            arrows[quarter] = (center, tip)
        return arrows

    def _rotation_at(self, point):
        for quarter, (_center, tip) in self._rotation_arrows().items():
            if self.rotation_choices.get(quarter) and (tip - point).manhattanLength() < 26:
                return quarter
        return None

    def _draw_rotation_arrows(self, painter):
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        for quarter, (center, tip) in self._rotation_arrows().items():
            if not self.rotation_choices.get(quarter):
                continue
            dx, dy = tip.x() - center.x(), tip.y() - center.y()
            length = math.hypot(dx, dy) or 1
            ux, uy = dx / length, dy / length
            base = QPointF(tip.x() - ux * 22, tip.y() - uy * 22)
            head = QPolygonF([tip, QPointF(base.x() - uy * 13, base.y() + ux * 13),
                              QPointF(base.x() + uy * 13, base.y() - ux * 13)])
            hovered = quarter == self._rotation_hover
            color = QColor(230, 215, 135, 240) if hovered else QColor(165, 170, 178, 175)
            painter.setPen(QPen(color, 6, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
            painter.drawLine(QPointF(tip.x() - ux * 48, tip.y() - uy * 48), base)
            painter.setPen(QPen(QColor(20, 24, 30, 200), 1))
            painter.setBrush(color)
            painter.drawPolygon(head)

    def _request_context(self, point, global_point):
        if self.building_mode:
            return
        cell = self.pick_subcell(point)
        if cell is not None:
            self.cellContextRequested.emit(cell, global_point)

    def _drag_model(self, event):
        if self.model_preview or event.source() is not self.model_source or self.model_source is None:
            return None
        mime = event.mimeData()
        if not mime.hasFormat("application/x-openneoua-sector-model"):
            return None
        try:
            model = int(bytes(mime.data("application/x-openneoua-sector-model")))
            if self.lib is not None and 0 <= model < len(self.lib.assets.sdf.models):
                return model
        except ValueError:
            pass
        return None

    def dragEnterEvent(self, event):
        if self._drag_model(event) is not None:
            event.acceptProposedAction()
        else:
            event.ignore()

    def dragMoveEvent(self, event):
        model = self._drag_model(event)
        cell = self.pick_subcell(event.position())
        if model is not None and cell is not None:
            cells = self.selected_cells if cell in self.selected_cells else {cell}
            if (model, frozenset(cells)) != getattr(self, '_drop_target', None):
                self._drop_target = model, frozenset(cells)
                self.set_ghost(model, cells)
            event.acceptProposedAction()
        else:
            self._drop_target = None
            self.set_ghost()
            event.ignore()

    def dragLeaveEvent(self, event):
        self._drop_target = None
        self.set_ghost()
        event.accept()

    def dropEvent(self, event):
        model = self._drag_model(event)
        cell = self.pick_subcell(event.position())
        self._drop_target = None
        self.set_ghost()
        if model is not None and cell is not None:
            self.modelDropped.emit(model, cell)
            event.acceptProposedAction()
        else:
            event.ignore()

    def event(self, event):
        if event.type() == QEvent.Type.ToolTip and not self.model_preview:
            cell = self.pick_subcell(QPointF(event.pos()))
            text = self.cell_details.get(cell, "")
            if text:
                QToolTip.showText(event.globalPos(), text, self)
            else:
                QToolTip.hideText()
            return True
        return super().event(event)

    def cancel_gesture(self):
        self._cell_press = self._gesture = self._selection_box = None
        self.update()

    def _hit_flak(self, point):
        best = None
        for idx, gun in enumerate(self.flak_mounts):
            px, py, pz = gun.pos
            sp = QPointF(*self.camera.world_to_screen((600.0 + px, py, -600.0 + pz))[0])
            dist = (sp - point).manhattanLength()
            if dist <= 22.0 and (best is None or dist < best[0]):
                best = (dist, idx)
        return best[1] if best is not None else -1

    _FLAK_AXES = {"X": (1.0, 0.0, 0.0), "Y": (0.0, 1.0, 0.0), "Z": (0.0, 0.0, 1.0)}

    def _flak_axis_vectors(self, pos):
        """Screen pixels covered by one unit along each axis at a turret position."""
        world = (600.0 + pos[0], pos[1], -600.0 + pos[2])
        center = QPointF(*self.camera.world_to_screen(world)[0])
        vectors = {}
        for axis, unit in self._FLAK_AXES.items():
            tip = QPointF(*self.camera.world_to_screen(tuple(w + u * 100.0 for w, u in zip(world, unit)))[0])
            vectors[axis] = ((tip.x() - center.x()) / 100.0, (tip.y() - center.y()) / 100.0)
        return center, vectors

    def _flak_axis_handles(self):
        """Model Editor style X/Y/Z arrows on the selected turret (Buildings tab only)."""
        if (not self.building_mode or self.flak_placement_mode
                or not 0 <= self.selected_flak < len(self.flak_mounts)):
            return {}
        center, vectors = self._flak_axis_vectors(self.flak_mounts[self.selected_flak].pos)
        return axis_handles(center, vectors)

    def _end_flak_drag(self):
        self._dragging_flak = self._drag_flak_start = self._drag_flak_origin = self._drag_flak_axis = None
        self.setCursor(studio_cursor("point"))
        self.update()

    def mousePressEvent(self, event):
        if self.building_mode and event.button() == Qt.MouseButton.LeftButton:
            axis = axis_handle_at(event.position(), self._flak_axis_handles())
            if axis is not None:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self._dragging_flak = self.selected_flak
                self._drag_flak_axis = axis
                self._drag_flak_start = event.position()
                self._drag_flak_origin = tuple(self.flak_mounts[self.selected_flak].pos)
                self.setCursor(studio_cursor("closed"))
                event.accept()
                return
        if self.flak_mounts and event.button() == Qt.MouseButton.LeftButton and not self.model_preview:
            hit_idx = self._hit_flak(event.position())
            if hit_idx >= 0 and not self.flak_placement_mode:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self.selected_flak = hit_idx
                self.flakSelected.emit(hit_idx)
                self._dragging_flak = hit_idx
                self._drag_flak_start = event.position()
                self._drag_flak_origin = tuple(self.flak_mounts[hit_idx].pos)
                self.setCursor(studio_cursor("move"))
                self.update()
                event.accept()
                return
        if self.flak_placement_mode and event.button() == Qt.MouseButton.LeftButton and not self.model_preview:
            y_plane = -80.0
            if 0 <= self.selected_flak < len(self.flak_mounts):
                y_plane = float(self.flak_mounts[self.selected_flak].pos[1])
            hit = self.camera.screen_to_ground(event.position().x(), event.position().y(), y_plane)
            if hit is not None:
                wx, wy, wz = hit
                self.flakPositionPicked.emit(round(wx - 600.0, 1), round(wy, 1), round(wz + 600.0, 1))
            event.accept()
            return
        if self.building_mode and event.button() == Qt.MouseButton.LeftButton:
            self.setFocus(Qt.FocusReason.MouseFocusReason)
            event.accept()
            return
        if self.rotation_choices is not None:
            quarter = self._rotation_at(event.position()) if event.button() == Qt.MouseButton.LeftButton else None
            if quarter is None:
                self.operationCancelled.emit()
            else:
                self.rotationChosen.emit(quarter)
            event.accept()
            return
        if event.button() == Qt.MouseButton.LeftButton and not self.model_preview:
            self.setFocus(Qt.FocusReason.MouseFocusReason)
            self._cell_press = event.position()
            self._press_cell = self.pick_subcell(event.position())
            self._cell_modifiers = event.modifiers()
            self._gesture = "confirm" if self.placement_active else "pending"
            event.accept()
            return
        super().mousePressEvent(event)

    def mouseMoveEvent(self, event):
        if self._dragging_flak is not None and 0 <= self._dragging_flak < len(self.flak_mounts):
            ox, oy, oz = self._drag_flak_origin
            if self._drag_flak_axis is not None:
                _center, vectors = self._flak_axis_vectors(self._drag_flak_origin)
                moved = axis_drag_amount(self._drag_flak_start, event.position(), vectors[self._drag_flak_axis])
                unit = self._FLAK_AXES[self._drag_flak_axis]
                self.flakPositionPicked.emit(*(round(o + u * moved, 1) for o, u in zip(self._drag_flak_origin, unit)))
            elif event.modifiers() & Qt.KeyboardModifier.ShiftModifier:
                dy = (event.position().y() - self._drag_flak_start.y()) * 2.0
                self.flakPositionPicked.emit(round(ox, 1), round(oy + dy, 1), round(oz, 1))
            else:
                hit = self.camera.screen_to_ground(event.position().x(), event.position().y(), oy)
                if hit is not None:
                    wx, wy, wz = hit
                    self.flakPositionPicked.emit(round(wx - 600.0, 1), round(oy, 1), round(wz + 600.0, 1))
            event.accept()
            return
        if self.building_mode:
            if self._drag_button is None:
                hover = axis_handle_at(event.position(), self._flak_axis_handles())
                if hover != self._flak_axis_hover:
                    self._flak_axis_hover = hover
                    self.update()
                over = hover is not None or self._hit_flak(event.position()) >= 0
                self.setCursor(studio_cursor("place" if self.flak_placement_mode else "open" if over else "point"))
            else:
                super().mouseMoveEvent(event)
            return
        if self.rotation_choices is not None:
            hover = self._rotation_at(event.position())
            if hover != self._rotation_hover:
                self._rotation_hover = hover
                self.update()
            self.setCursor(studio_cursor("point" if hover is None else "open"))
            return
        self.hover_cell = cell = self.pick_subcell(event.position())
        if self._cell_press is not None:
            distance = (event.position() - self._cell_press).manhattanLength()
            if self._gesture == "pending" and distance >= QApplication.startDragDistance():
                if self._press_cell in (self.selected_cells | self.occupied_cells) and not self._cell_modifiers:
                    self._gesture = "move"
                    self.cellDragStarted.emit(self._press_cell)
                    if not self.placement_active:
                        self._gesture = "cancelled"
                else:
                    self._gesture = "marquee"
            if self._gesture == "marquee":
                self._selection_box = QRectF(self._cell_press, event.position()).normalized()
                self.setCursor(studio_cursor("place"))
                self.update()
            elif self._gesture in ("move", "confirm"):
                self.placementHovered.emit(cell)
            event.accept()
            return
        if self.placement_active and not event.buttons():
            self.placementHovered.emit(cell)
        elif self._drag_button is None:
            self.setCursor(studio_cursor(
                "open" if cell in (self.selected_cells | self.occupied_cells) and self._ghost_mesh is None
                else "point"))
        if self._drag_button is not None and not self.top_down:
            super().mouseMoveEvent(event)

    def mouseReleaseEvent(self, event):
        if self._dragging_flak is not None and event.button() == Qt.MouseButton.LeftButton:
            self._end_flak_drag()
            event.accept()
            return
        if self.building_mode and event.button() == Qt.MouseButton.LeftButton:
            event.accept()
            return
        if event.button() == Qt.MouseButton.LeftButton and not self.model_preview:
            gesture, box = self._gesture, self._selection_box
            self._cell_press = self._gesture = self._selection_box = None
            cell = self.pick_subcell(event.position())
            if gesture == "marquee" and box is not None:
                rectangle = QPolygonF(box)
                cells = {index for index in ({4} if self.single else range(9))
                         if self.cell_polygon(index).intersects(rectangle)}
                self.cellsBoxPicked.emit(cells, bool(self._cell_modifiers & Qt.KeyboardModifier.ControlModifier))
            elif gesture in ("move", "confirm"):
                if cell is None:
                    self.operationCancelled.emit()
                else:
                    self.placementRequested.emit(cell)
            elif gesture == "pending" and cell is not None:
                if self._cell_modifiers & Qt.KeyboardModifier.ShiftModifier:
                    self.cellsRangePicked.emit(cell)
                else:
                    self.cellsPicked.emit(cell, bool(self._cell_modifiers & Qt.KeyboardModifier.ControlModifier))
            self.update()
            event.accept()
            return
        super().mouseReleaseEvent(event)
        self.setCursor(studio_cursor("point"))

    def mouseDoubleClickEvent(self, event):
        if self.rotation_choices is not None or (self.building_mode and event.button() == Qt.MouseButton.LeftButton):
            event.accept()
            return
        if event.button() == Qt.MouseButton.LeftButton and not self.model_preview:
            cell = self.pick_subcell(event.position())
            self._cell_press = self._gesture = self._selection_box = None
            if cell is None:
                self.selectionCleared.emit()
            else:
                self.cellActivated.emit(cell)
            event.accept()
            return
        super().mouseDoubleClickEvent(event)

    def leaveEvent(self, event):
        self.hover_cell = None
        if self.placement_active and self._cell_press is None:
            self.placementHovered.emit(None)
        super().leaveEvent(event)

    def wheelEvent(self, event):
        if self.top_down:
            event.ignore()
        else:
            super().wheelEvent(event)

    def keyPressEvent(self, event):
        if self.flak_mounts and 0 <= self.selected_flak < len(self.flak_mounts):
            step = 20.0 if (event.modifiers() & Qt.KeyboardModifier.ShiftModifier) else 5.0
            key = event.key()
            if key == Qt.Key.Key_Left:
                self.flakNudged.emit(-step, 0.0, 0.0)
                event.accept()
                return
            if key == Qt.Key.Key_Right:
                self.flakNudged.emit(step, 0.0, 0.0)
                event.accept()
                return
            if key == Qt.Key.Key_Up:
                self.flakNudged.emit(0.0, 0.0, step)
                event.accept()
                return
            if key == Qt.Key.Key_Down:
                self.flakNudged.emit(0.0, 0.0, -step)
                event.accept()
                return
            if key == Qt.Key.Key_PageUp:
                self.flakNudged.emit(0.0, -step, 0.0)
                event.accept()
                return
            if key == Qt.Key.Key_PageDown:
                self.flakNudged.emit(0.0, step, 0.0)
                event.accept()
                return
        if event.key() == Qt.Key.Key_Escape and self._dragging_flak is not None:
            self.flakPositionPicked.emit(*self._drag_flak_origin)  # cancel: back where the drag began
            self._end_flak_drag()
            event.accept()
        elif event.key() == Qt.Key.Key_Escape:
            self.cancel_gesture()
            self.operationCancelled.emit()
            event.accept()
        elif self.building_mode and event.key() in (Qt.Key.Key_W, Qt.Key.Key_A, Qt.Key.Key_S, Qt.Key.Key_D,
                                                    Qt.Key.Key_Return, Qt.Key.Key_Enter):
            event.accept()
        elif event.key() in (Qt.Key.Key_W, Qt.Key.Key_A, Qt.Key.Key_S, Qt.Key.Key_D):
            self.navigationRequested.emit(event.key(), event.modifiers())
            event.accept()
        elif event.key() in (Qt.Key.Key_Return, Qt.Key.Key_Enter):
            self.applyRequested.emit()
            event.accept()
        elif self.top_down and event.key() != Qt.Key.Key_Escape:
            event.ignore()
        else:
            super().keyPressEvent(event)

    def set_flak_mounts(self, mounts, selected=-1, limits=None, kinds=None, show_arc=True):
        self.flak_mounts = list(mounts or ())
        self.selected_flak = selected
        self.flak_limits = limits
        self.flak_kinds = list(kinds or ())
        self.flak_show_arc = bool(show_arc)
        self.update()

    def set_building_mode(self, active):
        self.building_mode = bool(active)
        self.cancel_gesture()

    def set_flak_placement_mode(self, active):
        self.flak_placement_mode = bool(active)
        if self.flak_placement_mode:
            self.setCursor(studio_cursor("place"))
        else:
            self.setCursor(studio_cursor("point"))
        self.update()

    def _draw_flak_attack_arc(self, painter):
        if not self.flak_show_arc or self.flak_limits is None:
            return
        origin, direction, side, up, down, radius = self.flak_limits
        curves = turret_limit_grid(origin, direction, side, up, down, radius)
        if not curves:
            return
        ox, oy, oz = 600.0, 0.0, -600.0

        def draw_groups(groups, pen):
            painter.setPen(pen)
            painter.setBrush(Qt.BrushStyle.NoBrush)
            for pts in groups:
                screen_pts = [QPointF(*self.camera.world_to_screen((ox + x, oy + y, oz + z))[0])
                              for x, y, z in pts]
                for a, b in zip(screen_pts, screen_pts[1:]):
                    painter.drawLine(a, b)

        guide = QColor(self.palette().color(QPalette.ColorRole.Mid))
        guide.setAlpha(110)
        side = theme_accent_color()
        side.setAlpha(200)
        draw_groups(curves.get("meridians", ()), QPen(guide, 1.0, Qt.PenStyle.DotLine))
        draw_groups(curves.get("side", ()), QPen(side, 1.6))
        # Up and down limits keep the axis meaning used by every Studio gizmo (Y green, below red).
        draw_groups(curves.get("up", ()), QPen(QColor(78, 205, 102, 190), 1.4))
        draw_groups(curves.get("down", ()), QPen(QColor(235, 82, 82, 190), 1.4))

    def _draw_flak_mounts(self, painter):
        self._draw_flak_attack_arc(painter)
        for idx, gun in enumerate(self.flak_mounts):
            px, py, pz = gun.pos
            dx, dy, dz = gun.direction
            norm = math.sqrt(dx * dx + dy * dy + dz * dz) or 1.0
            ux, uy, uz = dx / norm, dy / norm, dz / norm
            world_base = (600.0 + px, 0.0, -600.0 + pz)
            world_pos = (600.0 + px, py, -600.0 + pz)
            world_tip = (world_pos[0] + ux * 110.0, world_pos[1] + uy * 110.0, world_pos[2] + uz * 110.0)
            p_base = QPointF(*self.camera.world_to_screen(world_base)[0])
            p_pos = QPointF(*self.camera.world_to_screen(world_pos)[0])
            p_tip = QPointF(*self.camera.world_to_screen(world_tip)[0])
            selected = idx == self.selected_flak
            kind = self.flak_kinds[idx] if idx < len(self.flak_kinds) else "gun"
            color = theme_accent_color() if selected else QColor(self.palette().color(QPalette.ColorRole.Highlight))
            stem = QColor(color)
            stem.setAlpha(120)
            painter.setPen(QPen(stem, 1, Qt.PenStyle.DashLine))
            painter.drawLine(p_base, p_pos)
            painter.setPen(QPen(color, 2.5 if selected else 1.8))
            painter.drawLine(p_pos, p_tip)
            radius = 11 if selected else 8
            fill = QColor(self.palette().color(QPalette.ColorRole.Base))
            fill.setAlpha(215)
            painter.setBrush(fill)
            painter.drawEllipse(p_pos, radius, radius)
            # Crisp type glyph inside node: radar arc or flak crosshair
            if kind == "radar":
                painter.drawArc(QRectF(p_pos.x() - 5, p_pos.y() - 5, 10, 10), 30 * 16, 120 * 16)
            else:
                painter.drawLine(QPointF(p_pos.x() - 5, p_pos.y()), QPointF(p_pos.x() + 5, p_pos.y()))
                painter.drawLine(QPointF(p_pos.x(), p_pos.y() - 5), QPointF(p_pos.x(), p_pos.y() + 5))
            tag = f"#{idx}"
            painter.setPen(color)
            painter.drawText(QRectF(p_pos.x() + 11, p_pos.y() - 10, 48, 18),
                             Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter, tag)
        draw_axis_handles(painter, self._flak_axis_handles(), self._drag_flak_axis or self._flak_axis_hover)

    def draw_interaction_overlay(self, painter):
        window = self.window()
        if self.model_preview or self.doc is None:
            return
        painter.save()
        if self.flak_mounts:
            self._draw_flak_mounts(painter)
        if self.building_mode:
            painter.restore()
            return
        if not self.top_down and hasattr(window, "grid_action") and not window.grid_action.isChecked() and not self.target_cells and self.rotation_choices is None:
            painter.restore()
            return
        for index in range(9):
            if self.single and index != 4:
                continue
            polygon = self.cell_polygon(index)
            chosen, target = index in self.selected_cells, index in self.target_cells
            color = QColor(230, 215, 135, 245) if target else QColor(75, 195, 220, 230) if chosen else QColor(180, 185, 195, 100)
            painter.setPen(QPen(color, 3 if target else 2 if chosen else 1))
            painter.setBrush(QColor(75, 195, 220, 30) if chosen else Qt.BrushStyle.NoBrush)
            painter.drawPolygon(polygon)
            if self.top_down:
                rect = polygon.boundingRect()
                painter.fillRect(QRectF(rect.left() + 3, rect.top() + 3, 18, 18), QColor(18, 22, 28, 195))
                painter.setPen(QColor(215, 225, 235))
                painter.drawText(rect.adjusted(6, 3, -3, -3), Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignTop, str(index + 1))
        if self._selection_box is not None:
            painter.setPen(QPen(QColor(75, 195, 220), 1, Qt.PenStyle.DashLine))
            painter.setBrush(QColor(75, 195, 220, 35))
            painter.drawRect(self._selection_box)
        if self.rotation_choices is not None:
            self._draw_rotation_arrows(painter)
        painter.restore()
