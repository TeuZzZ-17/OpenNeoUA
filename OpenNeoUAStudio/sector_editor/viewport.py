"""Sector interaction on the existing Map Editor GPU/software viewport."""

import os
from dataclasses import replace

import math

from PySide6.QtCore import QEvent, QRectF, QPointF, Qt, QTimer, Signal
from PySide6.QtGui import QColor, QPainter, QPen, QPolygonF
from PySide6.QtWidgets import QApplication, QToolTip

from entity_designer.script_model import GUN_FREE_SIDE_THRESHOLD, turret_limit_grid
from entity_designer.widgets import TURRET_DOWN_COLOR, TURRET_SIDE_COLOR, TURRET_UP_COLOR
from map_editor.render.gpu_viewport import GpuMapViewport, available
from map_editor.render.sector_mesh import SectorMesh
from map_editor.core.ldf_model import DEFAULT_HGT, LdfDocument
from map_editor.ui.game_icons import MAP_BADGE_SIZE
from studio.rendering.asset_viewport import PickShape, resolve_pick_shape
from studio.rendering.axis_handles import axis_drag_amount, axis_handle_at, axis_handles, draw_axis_handles
from studio.rendering.direction_handles import (
    DIRECTION_DRAG_THRESHOLD, direction_handle_at, direction_handles, draw_direction_handles)
from studio.ui.cursor_themes import studio_cursor
from studio.ui.style import theme_accent_color
from studio.rendering.indexed import retail_source_face_front_facing
from studio.rendering.turret_mounts import (
    MOUNT_AXES, aim_mount, draw_turret_mount, gun_subtype_label, mount_axis_vectors, turn_mount)


# A BASE wider than this (in either direction) spans more than one and a half
# cells: it was made for the whole sector, like ST_MACHT or GS_BIG (900 x 900).
WHOLE_SECTOR_EXTENT = 450
# Rotation arrows: clockwise quarter turns -> world direction (x, z) on the grid.
ROTATION_DIRECTIONS = {0: (0, 1), 1: (1, 0), 2: (0, -1), 3: (-1, 0)}
# Red "!" on a turret that would lose its base once spawned.
FALL_WARNING_COLOR = QColor(235, 45, 45)
FALL_WARNING_SIZE = 18.0
FALL_WARNING_BLINK_MS = 500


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


# Grey see-through look shared by every placement ghost (models, sectors, turrets).
GHOST_STYLE = (160, 160, 160, 3)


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

    def mark_ghost(self, faces):
        """Draw ``faces`` (unique face objects of the override mesh) as a grey placement ghost."""
        self.preview_face_codes = {id(face): -2 for face in faces}
        self.preview_styles = [GHOST_STYLE] if self.preview_face_codes else []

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
    flakPlaced = Signal()
    flakSelected = Signal(int)
    flaksSelected = Signal(list)
    flakNudged = Signal(float, float, float)
    flakDirectionChanged = Signal(float, float, float)
    flakContextRequested = Signal(int, object)
    pfxPositionPicked = Signal(float, float, float)
    pfxPlaced = Signal()
    pfxSelected = Signal(bool)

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
        self.selected_flaks: set[int] = set()
        self.flak_placement_mode = False
        self.flak_limits = None
        self.flak_show_arc = True
        self.flak_kinds = []
        # {turret index: tooltip} of turrets that fall once spawned, and where each mark was drawn.
        self.flak_warnings: dict[int, str] = {}
        self._flak_warning_rects: dict[int, QRectF] = {}
        self._flak_warning_lit = True
        self._flak_warning_timer = QTimer(self)
        self._flak_warning_timer.setInterval(FALL_WARNING_BLINK_MS)
        self._flak_warning_timer.timeout.connect(self._blink_flak_warnings)
        # Buildings tab: the mouse edits only turrets and the camera, never sector cells.
        self.building_mode = False
        self._dragging_flak = None
        self._drag_flak_start = None
        self._drag_flak_origin = None
        self._drag_flak_axis = None
        self._flak_axis_hover = None
        self._dragging_flak_dir = False
        self._flak_dir_drag_moved = False
        self._flak_dir_press = None
        self._flak_dir_hover = None
        self._flak_dir_side = None
        self._flak_marquee_start = None
        self._flak_marquee_box = None
        self._flak_marquee_mods = Qt.KeyboardModifier.NoModifier
        self.pfx_enabled = False
        self.pfx_pos = (0.0, 0.0, 0.0)
        self.pfx_config: dict[str, str] = {}
        self.pfx_selected = False
        self.pfx_placement_mode = False
        self._pfx_playing = False
        self._dragging_pfx = False
        self._drag_pfx_start = None
        self._drag_pfx_origin = None
        self._drag_pfx_axis = None
        self._pfx_axis_hover = None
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

    def update_mesh_override(self, mesh, state: int = 0, ghost_faces=()) -> bool:
        """Update the preview mesh in-place without clearing the previous frame or GPU scene."""
        lib = self.lib
        preview = getattr(lib, "library", lib)
        if not isinstance(preview, PreviewLibrary):
            return False
        preview.state = state
        preview.mesh_override = mesh
        preview.mark_ghost(ghost_faces)
        self.world_scene._templates.clear()
        self.world_scene._previews.clear()
        self.world_scene._cell_keys.clear()
        self.world_scene._row_keys.clear()
        self.scene_changed()
        return True

    def show_sector(self, library, number, *, state=0, model=None, reset=False, mesh_override=None):
        """Show SET sector ``number`` (or ``mesh_override``, e.g. an external .sector) on one cell."""
        camera = self.camera.copy()
        self._source_library, self._number, self._state = library, number, state
        self._ghost_spec = self._ghost_mesh = None
        self.target_cells.clear()
        self.model_preview = model is not None
        sector = library.assets.sdf.sectors.get(number)
        self.single = sector.single if sector else False
        preview = PreviewLibrary(library, state, model, mesh_override)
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
        pfx_live = self.building_mode and self.pfx_enabled and self._pfx_playing
        if (not force and not pfx_live and hasattr(self.lib, "has_dynamic_content")
                and not self.lib.has_dynamic_content(self._number, self._state)):
            return
        if pfx_live and not force and hasattr(self.lib, "has_dynamic_content") and not self.lib.has_dynamic_content(self._number, self._state):
            self.update()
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
            ghost_faces = []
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
                    ghost_faces.append(ghost)
            if ghosts:
                self._ghost_mesh = SectorMesh(self._number, ghosts)
                preview.mesh_override = SectorMesh(self._number, faces + ghosts, original.resolved, original.missing)
                preview.mark_ghost(ghost_faces)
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
            hit = self._hit_flak(point)
            self.flakContextRequested.emit(hit, global_point)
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
            if self.building_mode:
                warning = self._flak_warning_at(QPointF(event.pos()))
                if warning >= 0:
                    QToolTip.showText(event.globalPos(), self.flak_warnings[warning], self)
                    return True
                hit = self._hit_flak(QPointF(event.pos()))
                if 0 <= hit < len(self.flak_mounts):
                    gun = self.flak_mounts[hit]
                    kind = self.flak_kinds[hit] if hit < len(self.flak_kinds) else "flak"
                    label = gun_subtype_label(kind)
                    QToolTip.showText(
                        event.globalPos(),
                        f"Flak #{hit} · Vehicle {gun.vehicle} ({label})\n"
                        f"Pos: ({gun.pos[0]:g}, {gun.pos[1]:g}, {gun.pos[2]:g})",
                        self,
                    )
                else:
                    QToolTip.hideText()
                return True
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

    def _flak_screen(self, pos):
        """Screen point of a turret position (building space, sector centred at 600/-600)."""
        return QPointF(*self.camera.world_to_screen((600.0 + pos[0], pos[1], -600.0 + pos[2]))[0])

    def _flak_axis_vectors(self, pos):
        """Screen pixels covered by one unit along each axis at a turret position."""
        return mount_axis_vectors(self._flak_screen, pos)

    def _flak_axis_handles(self):
        """Model Editor style X/Y/Z arrows on the selected turret (Buildings tab only)."""
        if (not self.building_mode or self.flak_placement_mode
                or not 0 <= self.selected_flak < len(self.flak_mounts)):
            return {}
        center, vectors = self._flak_axis_vectors(self.flak_mounts[self.selected_flak].pos)
        return axis_handles(center, vectors)

    def _hit_pfx(self, point) -> bool:
        if not self.pfx_enabled:
            return False
        sp = self._flak_screen(self.pfx_pos)
        return (sp - point).manhattanLength() <= 22.0

    def _pfx_axis_handles(self):
        if not self.building_mode or self.pfx_placement_mode or not self.pfx_enabled or not self.pfx_selected:
            return {}
        center, vectors = self._flak_axis_vectors(self.pfx_pos)
        return axis_handles(center, vectors)

    def _flak_dir_handles(self) -> dict[str, tuple[QPointF, QPointF]]:
        """Screen-space CCW/CW arrow handles flanking the selected flak's blue direction line."""
        if (not self.building_mode or self.flak_placement_mode
                or not 0 <= self.selected_flak < len(self.flak_mounts)):
            return {}
        gun = self.flak_mounts[self.selected_flak]
        px, py, pz = gun.pos
        dx, dy, dz = gun.direction
        norm = math.sqrt(dx * dx + dy * dy + dz * dz) or 1.0
        ux, uy, uz = dx / norm, dy / norm, dz / norm
        world_pos = (600.0 + px, py, -600.0 + pz)
        world_tip = (world_pos[0] + ux * 110.0, world_pos[1] + uy * 110.0, world_pos[2] + uz * 110.0)
        p_pos = QPointF(*self.camera.world_to_screen(world_pos)[0])
        p_tip = QPointF(*self.camera.world_to_screen(world_tip)[0])
        return direction_handles(p_pos, p_tip)

    def _flak_dir_at(self, point: QPointF) -> str | None:
        return direction_handle_at(point, self._flak_dir_handles())

    def _rotate_selected_flak_step(self, side: str) -> None:
        if not 0 <= self.selected_flak < len(self.flak_mounts):
            return
        gun = self.flak_mounts[self.selected_flak]
        _center, vectors = self._flak_axis_vectors(gun.pos)
        turned = turn_mount(gun.direction, side, vectors["X"], vectors["Z"])
        if turned is not None:
            self.flakDirectionChanged.emit(*turned)

    def _rotate_selected_flak_toward(self, point: QPointF) -> None:
        if not 0 <= self.selected_flak < len(self.flak_mounts):
            return
        gun = self.flak_mounts[self.selected_flak]
        px, py, pz = gun.pos
        hit = self.camera.screen_to_ground(point.x(), point.y(), py)
        if hit is None:
            return
        wx, _wy, wz = hit
        aimed = aim_mount(gun.direction, wx - (600.0 + px), wz - (-600.0 + pz))
        if aimed is not None:
            self.flakDirectionChanged.emit(*aimed)

    def _end_flak_drag(self):
        self._dragging_flak = self._drag_flak_start = self._drag_flak_origin = self._drag_flak_axis = None
        self._dragging_flak_dir = False
        self._flak_dir_drag_moved = False
        self._flak_dir_press = None
        self._flak_dir_side = None
        self._flak_marquee_start = self._flak_marquee_box = None
        self.setCursor(studio_cursor("point"))
        self.update()

    def mousePressEvent(self, event):
        if self.building_mode and event.button() == Qt.MouseButton.LeftButton:
            if self.pfx_placement_mode and not self.model_preview:
                if self._pick_pfx_placement(event.position()):
                    self.pfxPlaced.emit()
                event.accept()
                return
            pfx_axis = axis_handle_at(event.position(), self._pfx_axis_handles())
            if pfx_axis is not None:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self._dragging_pfx = True
                self._drag_pfx_axis = pfx_axis
                self._drag_pfx_start = event.position()
                self._drag_pfx_origin = tuple(self.pfx_pos)
                self.setCursor(studio_cursor("closed"))
                event.accept()
                return
            if self._hit_pfx(event.position()) and not self.flak_placement_mode:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                if not self.pfx_selected:
                    self.pfx_selected = True
                    self.pfxSelected.emit(True)
                self._dragging_pfx = True
                self._drag_pfx_axis = None
                self._drag_pfx_start = event.position()
                self._drag_pfx_origin = tuple(self.pfx_pos)
                self.setCursor(studio_cursor("move"))
                self.update()
                event.accept()
                return
            # Turn arrows first: they are small and may sit on a move arrow.
            dir_side = self._flak_dir_at(event.position())
            axis = axis_handle_at(event.position(), self._flak_axis_handles()) if dir_side is None else None
            if axis is not None:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self._dragging_flak = self.selected_flak
                self._drag_flak_axis = axis
                self._drag_flak_start = event.position()
                self._drag_flak_origin = tuple(self.flak_mounts[self.selected_flak].pos)
                self.setCursor(studio_cursor("closed"))
                event.accept()
                return
            if dir_side is not None:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self._dragging_flak_dir = True
                self._flak_dir_drag_moved = False
                self._flak_dir_press = event.position()
                self._flak_dir_side = dir_side
                self.setCursor(studio_cursor("closed"))
                event.accept()
                return
        if self.flak_mounts and event.button() == Qt.MouseButton.LeftButton and not self.model_preview:
            hit_idx = self._hit_flak(event.position())
            if hit_idx >= 0 and not self.flak_placement_mode:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                ctrl = bool(event.modifiers() & Qt.KeyboardModifier.ControlModifier)
                if ctrl and self.building_mode:
                    if hit_idx in self.selected_flaks and len(self.selected_flaks) > 1:
                        self.selected_flaks.discard(hit_idx)
                        primary = hit_idx if hit_idx != self.selected_flak else max(self.selected_flaks)
                    else:
                        self.selected_flaks.add(hit_idx)
                        primary = hit_idx
                    self.selected_flak = primary
                    self.flaksSelected.emit(sorted(self.selected_flaks))
                else:
                    if hit_idx not in self.selected_flaks or not self.building_mode:
                        self.selected_flaks = {hit_idx}
                    self.selected_flak = hit_idx
                    self.flakSelected.emit(hit_idx)
                    if self.building_mode:
                        self.flaksSelected.emit(sorted(self.selected_flaks))
                self._dragging_flak = hit_idx
                self._drag_flak_start = event.position()
                self._drag_flak_origin = tuple(self.flak_mounts[hit_idx].pos)
                self.setCursor(studio_cursor("move"))
                self.update()
                event.accept()
                return
        if self.flak_placement_mode and event.button() == Qt.MouseButton.LeftButton and not self.model_preview:
            if self._pick_flak_placement(event.position()):
                self.flakPlaced.emit()
            event.accept()
            return
        if self.building_mode and event.button() == Qt.MouseButton.LeftButton:
            self.setFocus(Qt.FocusReason.MouseFocusReason)
            self._flak_marquee_start = event.position()
            self._flak_marquee_box = None
            self._flak_marquee_mods = event.modifiers()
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
        if self._dragging_pfx and self._drag_pfx_origin is not None:
            ox, oy, oz = self._drag_pfx_origin
            if self._drag_pfx_axis is not None:
                _center, vectors = self._flak_axis_vectors(self._drag_pfx_origin)
                moved = axis_drag_amount(self._drag_pfx_start, event.position(), vectors[self._drag_pfx_axis])
                unit = MOUNT_AXES[self._drag_pfx_axis]
                self.pfxPositionPicked.emit(*(round(o + u * moved, 1) for o, u in zip(self._drag_pfx_origin, unit)))
            elif event.modifiers() & Qt.KeyboardModifier.ShiftModifier:
                dy = (event.position().y() - self._drag_pfx_start.y()) * 2.0
                self.pfxPositionPicked.emit(round(ox, 1), round(oy + dy, 1), round(oz, 1))
            else:
                hit = self.camera.screen_to_ground(event.position().x(), event.position().y(), oy)
                if hit is not None:
                    wx, wy, wz = hit
                    self.pfxPositionPicked.emit(round(wx - 600.0, 1), round(oy, 1), round(wz + 600.0, 1))
            event.accept()
            return
        if self._dragging_flak_dir:
            if (self._flak_dir_press is None
                    or (event.position() - self._flak_dir_press).manhattanLength() >= DIRECTION_DRAG_THRESHOLD):
                self._flak_dir_drag_moved = True
                self._rotate_selected_flak_toward(event.position())
            event.accept()
            return
        if self._dragging_flak is not None and 0 <= self._dragging_flak < len(self.flak_mounts):
            ox, oy, oz = self._drag_flak_origin
            if self._drag_flak_axis is not None:
                _center, vectors = self._flak_axis_vectors(self._drag_flak_origin)
                moved = axis_drag_amount(self._drag_flak_start, event.position(), vectors[self._drag_flak_axis])
                unit = MOUNT_AXES[self._drag_flak_axis]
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
        if self._flak_marquee_start is not None and self.building_mode:
            if (event.position() - self._flak_marquee_start).manhattanLength() >= QApplication.startDragDistance():
                self._flak_marquee_box = QRectF(self._flak_marquee_start, event.position()).normalized()
                self.setCursor(studio_cursor("place"))
                self.update()
            event.accept()
            return
        if self.building_mode:
            if self._drag_button is None:
                dir_hover = self._flak_dir_at(event.position())
                hover = axis_handle_at(event.position(), self._flak_axis_handles()) if dir_hover is None else None
                pfx_hover = axis_handle_at(event.position(), self._pfx_axis_handles())
                if hover != self._flak_axis_hover or dir_hover != self._flak_dir_hover or pfx_hover != self._pfx_axis_hover:
                    self._flak_axis_hover = hover
                    self._flak_dir_hover = dir_hover
                    self._pfx_axis_hover = pfx_hover
                    self.update()
                over = (hover is not None or dir_hover is not None or pfx_hover is not None
                        or self._hit_flak(event.position()) >= 0 or self._hit_pfx(event.position()))
                self.setCursor(studio_cursor(
                    "place" if (self.flak_placement_mode or self.pfx_placement_mode) else "open" if over else "point"))
                if self.flak_placement_mode and not self.model_preview:
                    # The turret being placed follows the pointer until the click fixes it.
                    self._pick_flak_placement(event.position())
                elif self.pfx_placement_mode and not self.model_preview:
                    self._pick_pfx_placement(event.position())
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
        if event.button() == Qt.MouseButton.MiddleButton and not self.top_down:
            # A middle click (no drag) resets the view, as in the Model Editor; a drag pans.
            clicked = self._press_pos is not None and not self._moved
            super().mouseReleaseEvent(event)
            if clicked:
                self.reset_camera()
            return
        if self._dragging_pfx and event.button() == Qt.MouseButton.LeftButton:
            self._dragging_pfx = False
            self._drag_pfx_start = self._drag_pfx_origin = self._drag_pfx_axis = None
            self.setCursor(studio_cursor("point"))
            event.accept()
            return
        if self._dragging_flak_dir and event.button() == Qt.MouseButton.LeftButton:
            if not self._flak_dir_drag_moved and self._flak_dir_side in ("ccw", "cw"):
                self._rotate_selected_flak_step(self._flak_dir_side)
            self._end_flak_drag()
            event.accept()
            return
        if self._dragging_flak is not None and event.button() == Qt.MouseButton.LeftButton:
            self._end_flak_drag()
            event.accept()
            return
        if self.building_mode and event.button() == Qt.MouseButton.LeftButton:
            box = self._flak_marquee_box
            mods = self._flak_marquee_mods
            self._flak_marquee_start = self._flak_marquee_box = None
            if box is not None:
                picked = set()
                for idx, gun in enumerate(self.flak_mounts):
                    px, py, pz = gun.pos
                    sp = QPointF(*self.camera.world_to_screen((600.0 + px, py, -600.0 + pz))[0])
                    if box.contains(sp):
                        picked.add(idx)
                if mods & Qt.KeyboardModifier.ControlModifier:
                    self.selected_flaks |= picked
                else:
                    self.selected_flaks = picked
                if self.selected_flaks:
                    self.selected_flak = min(self.selected_flaks) if self.selected_flak not in self.selected_flaks else self.selected_flak
                self.flaksSelected.emit(sorted(self.selected_flaks))
                self.update()
            self.setCursor(studio_cursor("point"))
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
        if self.rotation_choices is not None:
            event.accept()
            return
        if self.building_mode and event.button() == Qt.MouseButton.LeftButton:
            # A double click away from every turret and its handles deselects them all.
            pos = event.position()
            if (not self.flak_placement_mode and self.selected_flaks
                    and self._hit_flak(pos) < 0 and self._flak_dir_at(pos) is None
                    and axis_handle_at(pos, self._flak_axis_handles()) is None):
                self.selected_flak = -1
                self.selected_flaks = set()
                self.flaksSelected.emit([])
                self.update()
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
        if self.pfx_placement_mode and event.key() == Qt.Key.Key_Escape:
            self.pfxPlaced.emit()
            event.accept()
            return
        if self.flak_placement_mode and event.key() == Qt.Key.Key_Escape:
            self.flakPlaced.emit()
            event.accept()
            return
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

    def set_flak_mounts(self, mounts, selected=-1, limits=None, kinds=None, show_arc=True, selected_set=None):
        self.flak_mounts = list(mounts or ())
        self.selected_flak = selected
        if selected_set is not None:
            self.selected_flaks = {int(i) for i in selected_set if 0 <= int(i) < len(self.flak_mounts)}
        elif 0 <= selected < len(self.flak_mounts):
            self.selected_flaks = {selected}
        else:
            self.selected_flaks = set()
        self.flak_limits = limits
        self.flak_kinds = list(kinds or ())
        self.flak_show_arc = bool(show_arc)
        if not self.flak_mounts:
            self.set_flak_warnings({})
        self.update()

    def set_building_mode(self, active):
        self.building_mode = bool(active)
        self._update_flak_warning_timer()
        self.cancel_gesture()

    def set_flak_warnings(self, warnings) -> None:
        """Turrets that fall once spawned: ``{index: tooltip}`` (empty = none)."""
        warnings = {int(k): str(v) for k, v in (warnings or {}).items()}
        if warnings != self.flak_warnings:
            self.flak_warnings = warnings
            self._flak_warning_rects = {}
            self.update()
        self._update_flak_warning_timer()

    def _update_flak_warning_timer(self) -> None:
        if self.flak_warnings and self.building_mode:
            if not self._flak_warning_timer.isActive():
                self._flak_warning_lit = True
                self._flak_warning_timer.start()
        elif self._flak_warning_timer.isActive():
            self._flak_warning_timer.stop()

    def _blink_flak_warnings(self) -> None:
        self._flak_warning_lit = not self._flak_warning_lit
        if self._flak_warning_rects:
            self.update()

    def _flak_warning_at(self, point) -> int:
        for index, rect in self._flak_warning_rects.items():
            if rect.adjusted(-3.0, -3.0, 3.0, 3.0).contains(point):
                return index
        return -1

    def _draw_flak_warnings(self, painter) -> None:
        """Blinking red "!" beside each falling turret, in a free spot of the screen."""
        self._flak_warning_rects = {}
        if not self.flak_warnings:
            return
        size = FALL_WARNING_SIZE
        radius = MAP_BADGE_SIZE * 0.63
        occupied = []
        for gun in self.flak_mounts:
            centre = self._flak_screen(gun.pos)
            occupied.append(QRectF(centre.x() - radius, centre.y() - radius, 2 * radius, 2 * radius))
            occupied.append(QRectF(centre.x() + radius + 4.0, centre.y() - 10.0, 34.0, 18.0))  # "#n" tag
        bounds = QRectF(self.rect()).adjusted(4.0, 4.0, -4.0, -4.0)
        gap = radius + 4.0
        offsets = ((-gap - size, -gap - size), (gap, -gap - size), (-gap - size, -size / 2),
                   (-gap - size, gap), (-size / 2, -gap - size - 6.0), (-size / 2, gap + 6.0),
                   (gap, gap), (-2 * gap - size, -2 * gap - size))
        for index in sorted(self.flak_warnings):
            if not 0 <= index < len(self.flak_mounts):
                continue
            centre = self._flak_screen(self.flak_mounts[index].pos)
            chosen = None
            for dx, dy in offsets:
                rect = QRectF(centre.x() + dx, centre.y() + dy, size, size)
                if bounds.contains(rect) and not any(rect.intersects(o) for o in occupied):
                    chosen = rect
                    break
            if chosen is None:
                chosen = QRectF(centre.x() + offsets[0][0], centre.y() + offsets[0][1], size, size)
            occupied.append(chosen)
            self._flak_warning_rects[index] = chosen
            if not self._flak_warning_lit:
                continue
            painter.save()
            painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
            painter.setPen(QPen(QColor(255, 255, 255), 1.4))
            painter.setBrush(FALL_WARNING_COLOR)
            painter.drawEllipse(chosen)
            # The "!" is drawn as shapes: crisp at any size and with no font needed.
            cx, top = chosen.center().x(), chosen.top()
            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(QColor(255, 255, 255))
            painter.drawRoundedRect(QRectF(cx - size * 0.08, top + size * 0.2, size * 0.16, size * 0.42), 1.2, 1.2)
            painter.drawEllipse(QPointF(cx, top + size * 0.76), size * 0.09, size * 0.09)
            painter.restore()

    def _pick_flak_placement(self, position) -> bool:
        """Move the selected turret under ``position`` at its current height."""
        y_plane = -80.0
        if 0 <= self.selected_flak < len(self.flak_mounts):
            y_plane = float(self.flak_mounts[self.selected_flak].pos[1])
        hit = self.camera.screen_to_ground(position.x(), position.y(), y_plane)
        if hit is None:
            return False
        wx, wy, wz = hit
        self.flakPositionPicked.emit(round(wx - 600.0, 1), round(wy, 1), round(wz + 600.0, 1))
        return True

    def set_particle_fx(self, pos, enabled: bool, *, selected: bool = False, config: dict | None = None) -> None:
        self.pfx_pos = tuple(float(v) for v in pos) if pos else (0.0, 0.0, 0.0)
        self.pfx_enabled = bool(enabled)
        self.pfx_selected = bool(selected) and self.pfx_enabled
        self.pfx_config = dict(config or {}) if self.pfx_enabled else {}
        self.update()

    def set_particle_fx_placement_mode(self, active: bool) -> None:
        self.pfx_placement_mode = bool(active)
        if self.pfx_placement_mode:
            self.setCursor(studio_cursor("place"))
        else:
            self.setCursor(studio_cursor("point"))
        self.update()

    def set_particle_fx_playing(self, playing: bool) -> None:
        self._pfx_playing = bool(playing)
        self.update()

    def _pick_pfx_placement(self, position) -> bool:
        y_plane = float(self.pfx_pos[1]) if self.pfx_enabled else -80.0
        hit = self.camera.screen_to_ground(position.x(), position.y(), y_plane)
        if hit is None:
            return False
        wx, wy, wz = hit
        self.pfxPositionPicked.emit(round(wx - 600.0, 1), round(wy, 1), round(wz + 600.0, 1))
        return True

    def _draw_particle_fx(self, painter) -> None:
        if not self.pfx_enabled:
            return
        from .building_dialogs import _parse_pfx_range, _parse_pfx_tint

        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        sp = self._flak_screen(self.pfx_pos)
        base = self._flak_screen((self.pfx_pos[0], 0.0, self.pfx_pos[2]))
        tint = _parse_pfx_tint(self.pfx_config.get("particle_fx_tint", ""))

        # Vertical guide stem + marker
        painter.setPen(QPen(QColor(tint.red(), tint.green(), tint.blue(), 130), 1.2, Qt.PenStyle.DashLine))
        painter.drawLine(base, sp)

        ring_col = QColor(255, 225, 110) if self.pfx_selected else QColor(tint.red(), tint.green(), tint.blue(), 220)
        painter.setPen(QPen(ring_col, 2.0 if self.pfx_selected else 1.4))
        painter.setBrush(QColor(tint.red(), tint.green(), tint.blue(), 80))
        painter.drawEllipse(sp, 11.0, 11.0)
        painter.setPen(QColor(245, 248, 255))
        painter.drawText(QRectF(sp.x() - 10, sp.y() - 10, 20, 20), Qt.AlignmentFlag.AlignCenter, "✦")

        if self.pfx_selected:
            draw_axis_handles(painter, self._pfx_axis_handles(), self._drag_pfx_axis or self._pfx_axis_hover)

        # Real-time Play simulation in 3D space
        if self._pfx_playing and self.pfx_config:
            mode = (self.pfx_config.get("particle_fx_mode") or "persistent").casefold()
            size_lo, size_hi = _parse_pfx_range(self.pfx_config.get("particle_fx_size", ""), (30.0, 45.0))
            avg_size = max(8.0, min(90.0, (size_lo + size_hi) * 0.5))
            dur_lo, dur_hi = _parse_pfx_range(self.pfx_config.get("particle_fx_duration", ""), (1400.0, 2200.0))
            dur = max(300.0, (dur_lo + dur_hi) * 0.5)
            cnt_lo, cnt_hi = _parse_pfx_range(self.pfx_config.get("particle_fx_count", ""), (2.0, 4.0))
            count = max(1, min(14, int(round((cnt_lo + cnt_hi) * 0.5))))
            t_ms = float(getattr(self, "animation_time_ms", 0.0) or 0.0)
            px0, py0, pz0 = self.pfx_pos
            painter.setPen(Qt.PenStyle.NoPen)
            if mode == "rise":
                rise_speed = _parse_pfx_range(self.pfx_config.get("particle_fx_rise_speed", ""), (28.0, 28.0))[0]
                growth = max(1.0, _parse_pfx_range(self.pfx_config.get("particle_fx_growth", ""), (2.0, 2.0))[0])
                drift = _parse_pfx_range(self.pfx_config.get("particle_fx_drift", ""), (18.0, 18.0))[0]
                total = max(4, count * 3)
                for i in range(total):
                    phase = ((t_ms / dur) + (i / total)) % 1.0
                    alpha = int(tint.alpha() * math.sin(math.pi * phase))
                    sway_x = math.sin(phase * 4.5 + i * 1.7) * drift * phase
                    sway_z = math.cos(phase * 3.8 + i * 2.1) * drift * phase
                    world_pt = (px0 + sway_x, py0 - phase * max(60.0, rise_speed * 5.0), pz0 + sway_z)
                    pt_2d = self._flak_screen(world_pt)
                    rad = (avg_size * 0.35) * (1.0 + (growth - 1.0) * phase)
                    painter.setBrush(QColor(tint.red(), tint.green(), tint.blue(), max(0, min(255, alpha))))
                    painter.drawEllipse(pt_2d, rad, rad)
            elif mode == "periodic":
                iv_lo, iv_hi = _parse_pfx_range(self.pfx_config.get("particle_fx_interval", ""), (500.0, 800.0))
                interval = max(250.0, (iv_lo + iv_hi) * 0.5)
                cycle = t_ms % (interval + dur)
                if cycle <= dur:
                    phase = cycle / dur
                    alpha = int(tint.alpha() * (1.0 - phase))
                    for i in range(count):
                        ang = (i / max(1, count)) * math.tau + 0.4
                        dist = phase * 55.0 * (0.7 + 0.3 * ((i % 2) + 1))
                        world_pt = (px0 + math.cos(ang) * dist, py0 - phase * 25.0, pz0 + math.sin(ang) * dist)
                        pt_2d = self._flak_screen(world_pt)
                        rad = max(3.0, (avg_size * 0.25) * (1.0 - phase * 0.5))
                        painter.setBrush(QColor(tint.red(), tint.green(), tint.blue(), max(0, min(255, alpha))))
                        painter.drawEllipse(pt_2d, rad, rad)
            else:
                pulse = 0.85 + 0.15 * math.sin((t_ms / 1000.0) * 3.2)
                rad = avg_size * 0.55 * pulse
                for scale, alpha_mul in ((1.45, 0.28), (1.0, 0.55), (0.55, 0.95)):
                    painter.setBrush(QColor(tint.red(), tint.green(), tint.blue(), max(0, min(255, int(tint.alpha() * alpha_mul)))))
                    painter.drawEllipse(sp, rad * scale, rad * scale)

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
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)

        def proj(pt):
            return QPointF(*self.camera.world_to_screen((ox + pt[0], oy + pt[1], oz + pt[2]))[0])

        def draw_groups(groups, pen):
            painter.setPen(pen)
            painter.setBrush(Qt.BrushStyle.NoBrush)
            for pts in groups:
                screen_pts = [proj(pt) for pt in pts]
                for a, b in zip(screen_pts, screen_pts[1:]):
                    painter.drawLine(a, b)

        guide_pen = QPen(QColor(180, 205, 215, 155), 1.1, Qt.PenStyle.DashLine)
        draw_groups(curves.get("meridians", ()), guide_pen)
        side_curve = curves["side"][0]
        midpoint = len(side_curve) // 2
        spoke_targets = [
            side_curve[midpoint],
            curves["up"][0][midpoint],
            curves["down"][0][midpoint],
        ]
        if side <= GUN_FREE_SIDE_THRESHOLD:
            spoke_targets.extend((side_curve[0], side_curve[-1]))
        draw_groups([[origin, target] for target in spoke_targets], guide_pen)
        draw_groups(curves.get("side", ()), QPen(TURRET_SIDE_COLOR, 2.5))
        draw_groups(curves.get("up", ()), QPen(TURRET_UP_COLOR, 2.0))
        draw_groups(curves.get("down", ()), QPen(TURRET_DOWN_COLOR, 2.0))

        origin_screen = proj(origin)
        painter.setPen(QPen(QColor(255, 255, 255), 1.6))
        painter.setBrush(QColor(
            TURRET_SIDE_COLOR.red(), TURRET_SIDE_COLOR.green(), TURRET_SIDE_COLOR.blue(), 220
        ))
        painter.drawEllipse(origin_screen, 4.2, 4.2)

        # Screen-space collision-avoiding angle labels matching Entity Designer's Gun Points tab.
        occupied_rects: list[QRectF] = []
        metrics = painter.fontMetrics()
        bounds = QRectF(self.rect()).adjusted(5.0, 5.0, -5.0, -5.0)

        def draw_label(point, text, color, preferred_offset):
            screen = proj(point)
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
            chosen_rect = chosen_base = None
            for offset in offsets:
                base = screen + offset
                rect = QRectF(base.x(), base.y() - ascent, width, height)
                dx = max(0.0, bounds.left() - rect.left()) - max(0.0, rect.right() - bounds.right())
                dy = max(0.0, bounds.top() - rect.top()) - max(0.0, rect.bottom() - bounds.bottom())
                rect.translate(dx, dy)
                padded = rect.adjusted(-3.0, -2.0, 3.0, 2.0)
                if not any(padded.intersects(other) for other in occupied_rects):
                    chosen_rect = rect
                    chosen_base = QPointF(rect.left(), rect.top() + ascent)
                    break
            if chosen_rect is None or chosen_base is None:
                return
            occupied_rects.append(chosen_rect.adjusted(-3.0, -2.0, 3.0, 2.0))
            painter.setPen(QPen(QColor(0, 0, 0, 190), 1.0))
            painter.drawText(chosen_base + QPointF(1.0, 1.0), text)
            painter.setPen(QPen(color, 1.0))
            painter.drawText(chosen_base, text)

        side_pts = curves["side"][0]
        draw_label(side_pts[len(side_pts) // 2], f"Side Angle: {int(round(side))}", TURRET_SIDE_COLOR, QPointF(7.0, 4.0))
        up_pts = curves["up"][0]
        draw_label(up_pts[len(up_pts) // 2], f"Up Angle: {int(round(up))}", TURRET_UP_COLOR, QPointF(7.0, -5.0))
        down_pts = curves["down"][0]
        draw_label(down_pts[len(down_pts) // 2], f"Down Angle: {int(round(down))}", TURRET_DOWN_COLOR, QPointF(7.0, 12.0))

    def _draw_flak_mounts(self, painter):
        self._draw_flak_attack_arc(painter)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        accent = theme_accent_color()
        for idx, gun in enumerate(self.flak_mounts):
            px, py, pz = gun.pos
            dx, dy, dz = gun.direction
            norm = math.sqrt(dx * dx + dy * dy + dz * dz) or 1.0
            tip = tuple(p + d / norm * 110.0 for p, d in zip(gun.pos, gun.direction))
            primary = idx == self.selected_flak
            kind = self.flak_kinds[idx] if idx < len(self.flak_kinds) else "flak"
            draw_turret_mount(
                painter, self._flak_screen(gun.pos), self._flak_screen(tip), kind, accent, f"#{idx}",
                base=self._flak_screen((px, 0.0, pz)), primary=primary,
                selected=primary or idx in self.selected_flaks)

        # Clickable/draggable rotation arrows near the selected flak's blue direction line.
        draw_direction_handles(
            painter, self._flak_dir_handles(),
            self._flak_dir_side if self._dragging_flak_dir else self._flak_dir_hover)

        draw_axis_handles(painter, self._flak_axis_handles(), self._drag_flak_axis or self._flak_axis_hover)
        self._draw_flak_warnings(painter)

    def draw_interaction_overlay(self, painter):
        window = self.window()
        if self.model_preview or self.doc is None:
            return
        painter.save()
        if self.flak_mounts:
            self._draw_flak_mounts(painter)
        if self.building_mode and self.pfx_enabled:
            self._draw_particle_fx(painter)
        if self.building_mode:
            if self._flak_marquee_box is not None:
                painter.setPen(QPen(QColor(75, 195, 220), 1.2, Qt.PenStyle.DashLine))
                painter.setBrush(QColor(75, 195, 220, 38))
                painter.drawRect(self._flak_marquee_box)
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
