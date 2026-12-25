"""The Entity Designer 3D viewport (CollisionViewport) with its move gizmo.
"""

from __future__ import annotations

from dataclasses import replace
import math

from PySide6.QtCore import QPoint, QPointF, QRectF, Qt, Signal
from PySide6.QtGui import QColor, QCursor, QMouseEvent, QPainter, QPen, QPolygonF

from entity_designer import fire_area as fa
from entity_designer.widgets import TYPE_COLORS
from entity_designer.fx_viewport import FxPreviewViewportMixin, turned_faces
from entity_designer.script_model import CollisionSphere, LEGACY, VEHICLE, WEAPON
from entity_designer.shape import (
    CollisionShape,
    visual_transform_point,
)
from studio.rendering.asset_viewport import (
    _pick_shape_depth,
    AssetViewport,
    PickShape,
)
from studio.rendering.indexed import IndexedSurface, MissingIndexedTextureError
from studio.ui.cursor_themes import studio_cursor
from studio.rendering.axis_handles import axis_drag_amount, axis_handle_at
from studio.rendering.direction_handles import (
    DIRECTION_DRAG_THRESHOLD, direction_handle_at, screen_plane_offset)
from studio.rendering.turret_mounts import MOUNT_AXES, aim_mount, turn_mount
from entity_designer.viewport_overlays import _ViewportOverlaysMixin


class CollisionViewport(_ViewportOverlaysMixin, FxPreviewViewportMixin, AssetViewport):
    """Existing AssetViewport plus the exact F10 three-ring overlay.

    Right-drag pans the camera exactly like the Model Viewer.  The contextual
    menu is therefore deferred to release and only opens when the pointer
    stayed still, so a real drag never pops the menu.
    """

    spherePicked = Signal(int)
    # Emits the picked hull index and whether Ctrl extends the selection.
    shapeComponentPicked = Signal(object, bool)
    shapeDeselectRequested = Signal()
    sphereToggleRequested = Signal(int)
    sphereBoxSelectionRequested = Signal(object, bool)
    firePointPicked = Signal(int)
    gunPointPicked = Signal(int)
    # Turn arrows on the selected gun point: one press/release brackets
    # every direction the click or drag produces (one undo step).
    gunDirectionPressed = Signal()
    gunDirectionChanged = Signal(float, float, float)
    gunDirectionReleased = Signal()
    # Move arrows / drag of the selected gun point: offset from where the drag began
    # (display space), then one release; Shift on the marker moves it along Y.
    gunPointMoved = Signal(float, float, float)
    gunPointMoveReleased = Signal()
    # Visuals & FX preview: index of the effect clicked in the 3D view.
    fxEffectPicked = Signal(int)
    # Double click on no effect: deselect every effect.
    fxDeselectRequested = Signal()
    sphereContextMenuRequested = Signal(int, QPoint)
    sphereNudgeRequested = Signal(object)
    cockpitNudgeRequested = Signal(object)
    # Fire Area grips: picked key, drag start, and the total drag (key, world delta).
    fireAreaHandlePicked = Signal(str)
    fireAreaDragStarted = Signal(str)
    fireAreaDragged = Signal(str, float)
    # Double middle click in Fire Area: switch between Focus Unit and Focus Volume.
    fireAreaFocusToggled = Signal()
    RING_SEGMENTS = 12
    # Same orange as the engine's New Debug fire volume (yw_debug.cpp).
    FIRE_AREA_COLOR = QColor(255, 150, 30)
    # The engine picks any tilt from 0 up to the limit. Each of these layers is one tilt
    # in that range, drawn faint: together they fill the whole range the volume can sweep.
    FIRE_AREA_TILT_FILL = QColor(255, 220, 130, 22)
    FIRE_AREA_TILT_STEPS = 6
    FIRE_AREA_HANDLE_RADIUS = 7.0
    SELECTED_HALO_WIDTH = 6.0
    SELECTED_COLOR_WIDTH = 3.4

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.edit_mode_available = False   # models are edited in the Model Editor
        self._collision_spheres: list[CollisionSphere] = []
        self._collision_selected = -1
        self._collision_selected_indices: set[int] = set()
        self._sphere_marquee_candidate = False
        self._sphere_press_pos: QPointF | None = None
        self._sphere_box_start: QPointF | None = None
        self._sphere_box_rect: QRectF | None = None
        # Screen position of the last right-button press, kept so release can
        # tell a plain context-click from a camera pan.
        self._context_press_pos: QPointF | None = None
        self._collision_show = {
            LEGACY: True, VEHICLE: True, WEAPON: True,
        }
        self._collision_show_model = True
        self._pick_cycle_point: QPointF | None = None
        self._pick_cycle_candidates: tuple[int, ...] = ()
        self._pick_cycle_offset = -1
        self._model_preview_scale = (1.0, 1.0, 1.0)
        self._model_preview_rotation = (0.0, 0.0, 0.0)
        self._model_preview_tint = None
        self._collision_shape: CollisionShape | None = None
        self._collision_shape_overlay_visible = False
        self._shape_cursor_mouse_tracking_previous = None
        self._shape_selected_indices = set()
        self._shape_press_pos = None
        self._fx_press_pos: QPointF | None = None
        self._geometry_component_preview: tuple | None = None
        self._geometry_component_highlight: tuple | None = None
        self._geometry_component_excluded: tuple | None = None
        self._geometry_component_picks = {}
        self._ground_alignment_available = True
        self._ground_alignment_authored = False
        self._ground_alignment_source_loaded = False
        self._overeof = 0.0
        self._ground_simulation_visible = True
        self._overeof_visible = True
        self._fire_points: list[tuple[float, float, float]] = []
        self._fire_point_selected = -1
        self._fire_points_visible = True
        self._gun_points: list[tuple[float, float, float]] = []
        self._gun_directions: list[tuple[float, float, float]] = []
        self._gun_point_selected = -1
        self._gun_points_visible = True
        self._gun_direction_side = None
        self._gun_direction_hover = None
        self._gun_direction_press = None
        self._gun_direction_dragged = False
        self._gun_kinds: list[str] = []
        self._gun_axis_hover = None
        self._gun_move_axis = None
        self._gun_move_press = None
        self._gun_move_origin = None
        self._gun_move_dragged = False
        self._building_structure = (None, ())
        self._building_missing_surface = None
        self._building_missing_textures = set()
        self._mounted_flak_visible = False
        self._turn_speed = 0.0
        self._mounted_flak_key = (None, ())
        self._mounted_flak_faces = []
        self._mounted_render_sources = {}
        self._turret_limits: tuple[
            tuple[float, float, float], tuple[float, float, float],
            int, int, int,
        ] | None = None
        self._turret_limits_visible = True
        self._fire_area_visible = False
        self._fire_area = fa.FireArea()
        # Volume whose grips can be dragged, and the grip currently selected.
        self._fire_area_shape: str | None = None
        self._fire_area_handle = ""
        self._fire_area_muzzle = (0.0, 0.0, 0.0)
        self._fire_area_x_span = (0.0, 0.0)
        self._fire_area_tilt = True
        self._fire_area_both_ways = False
        self._fire_area_focus: list[tuple[float, float, float]] = []
        # (key, press position, screen pixels per world unit) while dragging a grip.
        self._fire_area_drag: tuple[str, QPointF, QPointF] | None = None
        self._cockpit_preview_active = False
        self._cockpit_unit_hidden = False
        self._cockpit_offset = (0.0, 0.0, 0.0)
        # Cockpit preview always fills the editor viewport. The only aspect
        # control left is OpenNeoUA's logical runtime aspect, which drives the
        # legacy matrixAspectCorrection() emulation. 4:3 is vanilla-safe.
        self._cockpit_runtime_aspect: float = 4.0 / 3.0
        self._model_preview_base_faces: list[
            tuple[tuple[float, float, float], ...]] = []
        self._model_preview_base_owner_bounds: dict[str, tuple] = {}
        self._fx_init()

    @property
    def model_preview_scale(self) -> tuple[float, float, float]:
        return self._model_preview_scale

    @property
    def model_preview_rotation(self) -> tuple[float, float, float]:
        return self._model_preview_rotation

    @property
    def model_preview_tint(self):
        return self._model_preview_tint

    def set_model_preview_tint(self, tint) -> None:
        tint = tuple(tint) if tint is not None else None
        if self._model_preview_tint != tint:
            self._model_preview_tint = tint
            self.update()

    @property
    def overeof_preview_offset(self) -> float:
        """World-Y translation matching ``ground_y - overeof``."""

        if not (self._ground_alignment_available
                and self._ground_alignment_authored):
            return 0.0
        return -self._overeof

    @property
    def cockpit_preview_active(self) -> bool:
        return self._cockpit_preview_active

    def set_cockpit_preview_active(self, active: bool) -> None:
        """Switch only the Entity Designer preview into OpenNeoUA cockpit view.

        The regular orbit camera state is never overwritten, so leaving this
        mode restores the exact previous editor view.
        """

        active = bool(active)
        if self._cockpit_preview_active == active:
            return
        self._cockpit_preview_active = active
        self.update()

    def set_cockpit_unit_hidden(self, hidden: bool) -> None:
        """Cockpit View with the camera offset disabled shows the view without the unit."""

        hidden = bool(hidden)
        if self._cockpit_unit_hidden != hidden:
            self._cockpit_unit_hidden = hidden
            self.update()

    def set_cockpit_camera_offset(
            self, x: float, y: float, z: float) -> None:
        values = tuple(float(value) for value in (x, y, z))
        if not all(math.isfinite(value) for value in values):
            return
        self._cockpit_offset = values
        self.update()

    def set_cockpit_runtime_aspect(self, aspect: float) -> None:
        """Set OpenNeoUA's logical aspect used for matrix aspect correction."""

        value = float(aspect)
        if not math.isfinite(value) or value <= 0.0:
            return
        if value == self._cockpit_runtime_aspect:
            return
        self._cockpit_runtime_aspect = value
        self.update()

    def _cockpit_render_rect(self) -> QRectF:
        """Use the complete editor viewport for Cockpit View."""

        return QRectF(self.rect())

    def _camera_state(self) -> dict:
        state = super()._camera_state()
        if getattr(self, "_cockpit_preview_active", False):
            # Cockpit View has no authorable FOV, orbit or pan in OpenNeoUA.
            # Keep a stable editor-only preview instead of leaking the prior
            # inspection camera into the generated result.
            state["yaw"] = 180.0
            state["pitch"] = 0.0
            state["zoom"] = 1.0
            state["pan"] = QPointF(0.0, 0.0)
            # assembly_viewer clips against ``near_distance``. OpenNeoUA starts
            # gameplay with _setFrustumClip(1.0, WORLD_FAR_CLIP).
            state["near_distance"] = 1.0
        return state

    def _camera_vertex(self, point, camera: dict | None = None):
        if not getattr(self, "_cockpit_preview_active", False):
            return super()._camera_vertex(point, camera)

        # OpenNeoUA uses actor + rotation.Transpose() * cockpit_camera_offset,
        # while the camera orientation stays the vehicle orientation. With an
        # identity actor rotation the forward axis is +Z and UA -Y is up.
        # AssetViewport's perspective expects the camera near plane at z=4,
        # so +Z world distance becomes a decreasing camera-space Z value.
        ox, oy, oz = self._cockpit_offset
        oy += self.overeof_preview_offset
        # Cockpit offsets and rendered VP vertices are already in the same
        # vehicle-local units. Do not apply AssetViewport's editor-only
        # auto-fit scale here: the runtime near plane is expressed in real UA
        # units and applying that scale made clipping model-dependent.
        dx = float(point[0]) - ox
        dy = float(point[1]) - oy
        dz = float(point[2]) - oz
        return (dx, -dy, 4.0 - dz)

    def _front_facing_from_screen_area(self, area: float) -> bool:
        """Match OpenNeoUA CCW back-face culling in the cockpit-only Qt view.

        OpenNeoUA renders the vehicle body with counter-clockwise front
        faces (in normalized device coordinates). Cockpit projection is converted to Qt's
        top-left screen coordinates, which invert window Y; therefore a
        runtime front-facing triangle has a negative signed area here.
        The regular editor keeps its historical winding unchanged.
        """

        if self._cockpit_preview_active:
            return float(area) <= 0.0
        return super()._front_facing_from_screen_area(area)

    def _uses_retail_source_face_culling(self) -> bool:
        # The normal Collision/Model Editor view remains on the shared Retail
        # whole-source-face rule. OpenNeoUA cockpit rendering culls per triangle:
        # culling is determined from each clipped fan triangle after projection.
        return not self._cockpit_preview_active

    def _render_piece_front_facing(
            self, camera_vertices, target: QRectF, camera: dict,
            source_front_facing: bool) -> bool:
        if not self._cockpit_preview_active:
            return super()._render_piece_front_facing(
                camera_vertices, target, camera, source_front_facing)
        if len(camera_vertices) < 3:
            return False
        screen = [
            self._project(point, target, camera)
            for point in camera_vertices
        ]
        area = sum(
            screen[index].x() * screen[(index + 1) % len(screen)].y()
            - screen[(index + 1) % len(screen)].x() * screen[index].y()
            for index in range(len(screen))
        )
        return self._front_facing_from_screen_area(area)

    def _project(self, camera_point, target: QRectF | None = None,
                 camera: dict | None = None) -> QPointF:
        if not getattr(self, "_cockpit_preview_active", False):
            return super()._project(camera_point, target, camera)

        # Exact OpenNeoUA projection used by GFXEngine:
        # UAFrustum gives clip x=x, y=-y, w=z and the engine applies legacy
        # matrixAspectCorrection() to camera X/Y. ``camera_point`` retains the
        # shared AssetViewport z=4 depth convention so BSP/near clipping can
        # be reused without introducing a parallel renderer.
        target = target or QRectF(self.rect())
        x, y, z = camera_point
        depth = 4.0 - z
        if depth <= 1e-9:
            depth = 1e-9
        width = max(1.0, float(target.width()))
        height = max(1.0, float(target.height()))
        # OpenNeoUA computes corrW/corrH from its logical graphics mode, while
        # glViewport() uses the physical drawable. Do not derive the runtime
        # correction from this editor rectangle: that was the source of the
        # remaining Y/Z mismatch on 4:3 logical modes shown on widescreen.
        runtime_aspect = max(1e-9, float(self._cockpit_runtime_aspect))
        corr_w = 1.0
        corr_h = 1.0
        if runtime_aspect >= 1.4:
            logical_width = runtime_aspect
            logical_height = 1.0
            half = (logical_width + logical_height) * 0.5
            corr_w = half * 1.1429 / logical_width
            corr_h = half * 0.85715 / logical_height
        focal_x = width * 0.5 * corr_w
        focal_y = height * 0.5 * corr_h
        return QPointF(
            target.center().x() + x * focal_x / depth,
            target.center().y() - y * focal_y / depth,
        )

    def _indexed_view_cache_signature(
            self, width: int, height: int, camera: dict) -> tuple:
        signature = super()._indexed_view_cache_signature(
            width, height, camera)
        if not self._cockpit_preview_active:
            return (signature + ("collision-editor", self.turn_angle())
                    + self._fx_cache_signature())
        return signature + (
            "cockpit",
            tuple(float(value) for value in self._cockpit_offset),
            float(self._cockpit_runtime_aspect),
        )

    def _resolve_indexed_surface(
            self, adapter, face, material, frame_index: int):
        source = self._mounted_render_sources.get(id(face))
        if source is None:
            surface = super()._resolve_indexed_surface(
                adapter, face, material, frame_index)
        else:
            library, original = source
            try:
                surface = library.surface_for(original)
            except MissingIndexedTextureError as exc:
                if self._building_missing_surface is None:
                    raise
                self._building_missing_textures.add(exc.name)
                surface = replace(self._building_missing_surface,
                                  shade_value=min(180, original.shade))
        if (self._cockpit_preview_active
                and surface.kind == "texture"
                and surface.map_mode != "depth"):
            # OpenNeoUA maps both legacy LINEARMAPPED and DEPTHMAPPED faces to
            # the same GPU textured path. GLSL then perspective-corrects UVs,
            # which is essential for polygons viewed from inside the vehicle.
            return replace(surface, map_mode="depth")
        return surface

    def clear(self) -> None:
        super().clear()
        self._ground_alignment_source_loaded = False
        self._fire_points = []
        self._fire_point_selected = -1
        self._gun_points = []
        self._gun_directions = []
        self._gun_point_selected = -1
        self._turret_limits = None
        self._collision_selected = -1
        self._collision_selected_indices.clear()
        self._sphere_marquee_candidate = False
        self._sphere_press_pos = None
        self._sphere_box_start = None
        self._sphere_box_rect = None
        self._context_press_pos = None
        self._model_preview_base_faces = []
        self._model_preview_base_owner_bounds = {}
        self._collision_shape = None

    def load_family(self, family, visible_owners=None, keep_camera=False,
                    primary_owner=None) -> None:
        """Load through AssetViewport, then apply a non-destructive scale.

        The base viewport already resolves BASE/SKLT transforms, children and
        textures.  Entity Designer only adds one final global axis scale,
        matching the visual effect of scale_xyz while leaving collision
        sphere coordinates untouched.
        """

        super().load_family(
            family, visible_owners, keep_camera=keep_camera,
            primary_owner=primary_owner)
        self._ground_alignment_source_loaded = True
        self._capture_unscaled_model_geometry()
        self._apply_model_preview_scale()

    def _refresh_particle_faces(self) -> None:
        """Keep the unscaled-geometry list aligned while particles animate.

        The base viewport swaps the billboard faces on every animation tick.
        Without this, ``_faces`` and ``_model_preview_base_faces`` differ in
        length and every consumer that pairs them (FX templates, preview
        scale) silently loses the model.
        """

        aligned = len(self._model_preview_base_faces) == len(self._faces)
        known = ({id(face): vertices for face, vertices in zip(
            self._faces, self._model_preview_base_faces)} if aligned else {})
        super()._refresh_particle_faces()
        if not aligned:
            return
        base = []
        for face in self._faces:
            vertices = known.get(id(face))
            if vertices is None:
                vertices = tuple(tuple(vertex) for vertex in face.vertices)
                face.vertices = [self._preview_point(v) for v in vertices]
            base.append(vertices)
        self._model_preview_base_faces = base

    def _capture_unscaled_model_geometry(self) -> None:
        self._model_preview_base_faces = [
            tuple(tuple(vertex) for vertex in face.vertices)
            for face in self._faces
        ]
        self._model_preview_base_owner_bounds = dict(self._owner_bounds)

    def local_owner_triangles(self, owner: str | set[str] | None, *, animated_indices=None,
                              include_particles=True):
        """Return selected-owner triangles before preview scale and overeof."""

        triangles = []
        owners = ({owner} if isinstance(owner, str) else owner)
        for face, vertices in zip(
                self._faces, self._model_preview_base_faces):
            if owners is not None and face.owner not in owners:
                continue
            if not include_particles and face.emitter_block >= 0:
                continue
            if len(vertices) < 3:
                continue
            first = vertices[0]
            if animated_indices is not None and face.animated:
                animated_indices.extend(range(
                    len(triangles), len(triangles) + len(vertices) - 2))
            triangles.extend(
                (first, vertices[index], vertices[index + 1])
                for index in range(1, len(vertices) - 1)
            )
        return triangles

    def local_owner_emission_sources(self, owner):
        """Return drawable VP particle anchors and sizes at birth, in model space."""
        return [(emitter.origin, emitter.attributes.start_size)
                for emitter in self._particle_emitters
                if emitter.owner == owner and emitter.duration_ticks
                and emitter.stages and emitter.stages[0][0] >= 0]

    def _preview_point(self, point):
        transformed = visual_transform_point(
            point, self._model_preview_scale, self._model_preview_rotation)
        return (
            transformed[0],
            transformed[1] + self.overeof_preview_offset,
            transformed[2],
        )

    def local_scaled_owner_bounds(self, owner: str | None):
        """Return scaled model-space bounds without the visual ground offset.

        Collision coordinates are authored relative to the actor origin.
        Generated spheres and validation must therefore ignore the temporary
        world placement produced by ``overeof``.
        """

        bounds = self._model_preview_base_owner_bounds.get(owner)
        if bounds is None:
            return None
        x0, y0, z0, x1, y1, z1 = bounds
        corners = [
            visual_transform_point((x, y, z), self._model_preview_scale,
                                   self._model_preview_rotation)
            for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)
        ]
        return (
            min(point[0] for point in corners),
            min(point[1] for point in corners),
            min(point[2] for point in corners),
            max(point[0] for point in corners),
            max(point[1] for point in corners),
            max(point[2] for point in corners),
        )

    def ground_contact_bounds(self, owner: str | None):
        """Measure rendered model surfaces without additive effects or particles.

        If the model contains only additive surfaces, use those as an
        explicitly approximate fallback. Returned bounds are relative to the
        actor origin, before the temporary Overeof translation.
        """

        faces = [face for face in self._faces
                 if (owner is None or face.owner == owner)
                 and face.billboard_center is None and face.vertices]
        body = [face for face in faces
                if not self._materials[face.material].additive]
        additive_only = bool(faces) and not body
        points = [point for face in (body or faces) for point in face.vertices
                  if all(math.isfinite(value) for value in point)]
        if not points:
            return None, False
        offset_y = self.overeof_preview_offset
        return (
            min(point[0] for point in points),
            min(point[1] for point in points) - offset_y,
            min(point[2] for point in points),
            max(point[0] for point in points),
            max(point[1] for point in points) - offset_y,
            max(point[2] for point in points),
        ), additive_only

    def _apply_model_preview_scale(self) -> None:
        if len(self._model_preview_base_faces) == len(self._faces):
            for face, vertices in zip(
                    self._faces, self._model_preview_base_faces):
                face.vertices = [
                    self._preview_point(vertex) for vertex in vertices
                ]
        preview_bounds = {}
        offset_y = self.overeof_preview_offset
        for owner in self._model_preview_base_owner_bounds:
            bounds = self.local_scaled_owner_bounds(owner)
            if bounds is None:
                continue
            x0, y0, z0, x1, y1, z1 = bounds
            preview_bounds[owner] = (
                x0, y0 + offset_y, z0,
                x1, y1 + offset_y, z1,
            )
        self._owner_bounds = preview_bounds
        self.update()

    def set_model_preview_scale(
            self, x: float, y: float, z: float) -> None:
        values = tuple(float(value) for value in (x, y, z))
        if not all(math.isfinite(value) and value >= 0.0 for value in values):
            return
        self._model_preview_scale = values
        self._apply_model_preview_scale()

    def set_model_preview_rotation(
            self, x: float, y: float, z: float) -> None:
        values = tuple(float(value) for value in (x, y, z))
        if not all(math.isfinite(value) for value in values):
            return
        self._model_preview_rotation = values
        self._apply_model_preview_scale()

    def set_collision_shape(self, shape: CollisionShape | None) -> None:
        self._collision_shape = shape
        if shape is None:
            self.unsetCursor()
        self.set_empty_hint_suppressed(shape is not None)
        self.update()

    def _update_shape_component_cursor(self, position: QPointF) -> None:
        if not self._collision_shape_overlay_visible:
            self.unsetCursor()
        elif self._hit_shape_component(position) is not None:
            self.setCursor(studio_cursor("open"))
        else:
            self.setCursor(studio_cursor("place"))

    def set_collision_shape_overlay_visible(self, visible: bool) -> None:
        visible = bool(visible)
        was_visible = self._collision_shape_overlay_visible
        if visible and not was_visible:
            self._shape_cursor_mouse_tracking_previous = self.hasMouseTracking()
            self.setMouseTracking(True)
        elif not visible and was_visible:
            if self._shape_cursor_mouse_tracking_previous is not None:
                self.setMouseTracking(
                    self._shape_cursor_mouse_tracking_previous)
                self._shape_cursor_mouse_tracking_previous = None
            self.unsetCursor()
        self._collision_shape_overlay_visible = visible
        if visible and not was_visible:
            self._update_shape_component_cursor(
                QPointF(self.mapFromGlobal(QCursor.pos())))
        self.update()

    def set_shape_selected_indices(self, indices) -> None:
        self._shape_selected_indices = set(indices)
        self.update()

    def _hit_shape_component(self, position):
        if self._collision_shape is None:
            return self._hit_geometry_component(position)
        index = self._hit_shape_hull(position)
        if index is None:
            return None
        return self._collision_shape.hulls[index].source_component or f"@hull:{index}"

    def _hit_collision_component(self, position):
        """Pick a generated hull, or a source component before generation."""
        return (self._hit_shape_hull(position) if self._collision_shape is not None
                else self._hit_geometry_component(position))

    def _hit_geometry_component(self, position):
        """Pick the nearest visible source triangle in the current preview."""
        hits = []
        for key, triangles in self._geometry_component_picks.items():
            for triangle in triangles:
                worlds = tuple(self._preview_point(point) for point in triangle)
                projected = [self._project_visible_world(point) for point in worlds]
                if any(point is None for point in projected):
                    continue
                depth = _pick_shape_depth(PickShape(
                    QPolygonF(projected), None,
                    tuple(self._camera_vertex(point) for point in worlds), 0), position)
                if depth is not None:
                    hits.append((depth, key))
        return min(hits)[1] if hits else None

    def _hit_shape_hull(self, position):
        if self._collision_shape is None:
            return None
        hits = []
        for index, hull in enumerate(self._collision_shape.hulls):
            for face in hull.faces:
                worlds = tuple((hull.vertices[i][0],
                                hull.vertices[i][1] + self.overeof_preview_offset,
                                hull.vertices[i][2]) for i in face)
                projected = [self._project_visible_world(p) for p in worlds]
                if any(p is None for p in projected):
                    continue
                depth = _pick_shape_depth(PickShape(
                    QPolygonF(projected), None,
                    tuple(self._camera_vertex(p) for p in worlds), index), position)
                if depth is not None:
                    hits.append((depth, index))
        if not hits:
            return None
        return min(hits)[1]

    def set_geometry_component_preview(
            self, triangles, highlighted=None, excluded=None, components=None) -> None:
        """Show the geometry the next generation uses.

        ``triangles`` are the ticked components, ``highlighted`` the ticked
        rows picked in the list and ``excluded`` the picked unticked rows.
        ``components`` maps visible component keys to their source triangles.
        """

        def frozen(values):
            return (tuple(tuple(tuple(point) for point in triangle)
                          for triangle in values) if values else None)

        self._geometry_component_preview = frozen(triangles)
        self._geometry_component_highlight = frozen(highlighted)
        self._geometry_component_excluded = frozen(excluded)
        self._geometry_component_picks = dict(components or {})
        self.update()

    def set_ground_alignment(
            self, available: bool, authored: bool, overeof: float) -> None:
        value = float(overeof)
        if not math.isfinite(value):
            return
        available = bool(available)
        authored = bool(authored)
        if (self._ground_alignment_available == available
                and self._ground_alignment_authored == authored
                and abs(self._overeof - value) < 1e-9):
            return
        self._ground_alignment_available = available
        self._ground_alignment_authored = authored
        self._overeof = value
        # Textured previews cache the indexed model frame. Overeof changes the
        # actual preview vertices, so invalidate that frame before repainting;
        # otherwise overlays move live while the textured model stays at the
        # previous height until another event happens to refresh the cache.
        self._invalidate_indexed_view_cache()
        self._apply_model_preview_scale()

    def set_ground_simulation_visible(self, visible: bool) -> None:
        self._ground_simulation_visible = bool(visible)
        self.update()

    def set_overeof_visible(self, visible: bool) -> None:
        self._overeof_visible = bool(visible)
        self.update()

    def set_fire_points(
            self, points: list[tuple[float, float, float]],
            selected: int = -1, *, mirrored: bool = False) -> None:
        self._fire_points = [
            tuple(float(value) for value in point) for point in points
        ]
        self._fire_point_selected = (
            selected if 0 <= selected < len(self._fire_points) else -1)
        self._fire_point_mirrored = bool(
            mirrored and len(self._fire_points) == 1 and self._fire_points[0][0])
        self.update()

    def set_fire_points_visible(self, visible: bool) -> None:
        self._fire_points_visible = bool(visible)
        self.update()

    def set_forward_arrow(self, origin, length: float, visible: bool) -> None:
        self._forward_arrow_origin = tuple(float(value) for value in origin)
        self._forward_arrow_length = max(1.0, float(length))
        self._forward_arrow_visible = bool(visible)
        self.update()

    def _forward_arrow_points(self):
        if not getattr(self, "_forward_arrow_visible", False):
            return None
        x, y, z = self._forward_arrow_origin
        return ((x, y, z), (x, y, z + self._forward_arrow_length))

    # -- Fire Area (ai_fire_trigger_*) ----------------------------------------------------

    def _draw_collision_shape_overlay(self, painter: QPainter) -> None:
        if self._collision_shape is None:
            return
        painter.save()
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, False)
        # Draw the selected components last, so other hulls cannot cover their highlight.
        hulls = sorted(enumerate(self._collision_shape.hulls),
                       key=lambda pair: pair[0] in self._shape_selected_indices)
        for index, hull in hulls:
            selected = index in self._shape_selected_indices
            # A switched-off part is not drawn at all, even while picked.
            if not hull.enabled:
                continue
            edges = set()
            for a, b, c in hull.faces:
                edges.update((
                    (min(a, b), max(a, b)),
                    (min(b, c), max(b, c)),
                    (min(c, a), max(c, a)),
                ))
            lines = []
            for start, end in sorted(edges):
                first_local = hull.vertices[start]
                second_local = hull.vertices[end]
                first = self._project_visible_world((
                    first_local[0],
                    first_local[1] + self.overeof_preview_offset,
                    first_local[2]))
                second = self._project_visible_world((
                    second_local[0],
                    second_local[1] + self.overeof_preview_offset,
                    second_local[2]))
                if first is not None and second is not None:
                    lines.append((first, second))
            pen = QPen(QColor(245, 55, 65) if selected
                       else QColor(70, 230, 225), 1.8)
            painter.setPen(pen)
            for first, second in lines:
                painter.drawLine(first, second)
        painter.restore()

    def _draw_geometry_component_preview(self, painter: QPainter) -> None:
        # Switched-off components (_geometry_component_excluded) are not drawn.
        layers = (
            (self._geometry_component_preview, QPen(QColor(255, 255, 255), 1.6)),
            (self._geometry_component_highlight, QPen(QColor(245, 55, 65), 3.0)),
        )
        if not any(triangles for triangles, _pen in layers):
            return
        painter.save()
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, False)
        for triangles, pen in layers:
            painter.setPen(pen)
            for triangle in triangles or ():
                projected = [
                    self._project_visible_world(self._preview_point(point))
                    for point in triangle
                ]
                for index in range(3):
                    first = projected[index]
                    second = projected[(index + 1) % 3]
                    if first is not None and second is not None:
                        painter.drawLine(first, second)
        painter.restore()

    def _framing_points(self):
        _library, structure = self._building_structure
        points = ([(vx + x, vy, vz + z) for face, x, z in structure
                   for vx, vy, vz in face.vertices]
                  if structure else list(super()._framing_points()))
        if self._mounted_flak_visible:
            points.extend(vertex for face, _, _ in self._mounted_flak_faces
                          for vertex in face.vertices)
        return points

    def set_building_structure(self, library, faces) -> None:
        if self._building_structure[0] is library and self._building_structure[1] is faces:
            return
        self._building_structure = (library, faces)
        self._building_missing_textures.clear()
        if library is not None:
            palette = library.tables.palette
            gray = min(range(1, len(palette)), key=lambda i: sum(
                (component - 128) ** 2 for component in palette[i]))
            self._building_missing_surface = IndexedSurface(
                "Missing texture", "solid", None, 0, 0, gray, "gradient", 0, "none", "depth")
        else:
            self._building_missing_surface = None
        self._invalidate_indexed_view_cache()
        self.update()

    @property
    def has_model(self) -> bool:
        return (super().has_model or bool(self._building_structure[1])
                or bool(self._mounted_flak_visible and self._mounted_flak_faces))

    @property
    def building_texture_warning(self) -> str:
        if not self._building_missing_textures:
            return ""
        return "Missing textures: " + ", ".join(sorted(self._building_missing_textures))

    def _preview_diagnostics(self):
        diagnostics = list(super()._preview_diagnostics())
        diagnostics.extend(
            f"{name}: texture unavailable; showing the untextured surface."
            for name in sorted(self._building_missing_textures)
            if not any(issue.startswith(f"{name}:") for issue in diagnostics))
        return diagnostics

    # -- turning guns (radar, spawner) ----------------------------------------

    def set_turn_speed(self, speed: float) -> None:
        """Radians per second the open unit turns by itself, 0 for the others."""

        if speed != self._turn_speed:
            self._turn_speed = speed
            self._invalidate_indexed_view_cache()
            self.update()

    @property
    def has_frame_animation(self) -> bool:
        return AssetViewport.has_animation.fget(self)

    @property
    def has_animation(self) -> bool:
        return self.has_frame_animation or self._turn_speed > 0.0

    def turn_angle(self) -> float:
        """Current turn, only while playing: a paused unit is edited as authored."""

        if (not self._turn_speed or not self._anim_playing
                or self._cockpit_preview_active):
            # Cockpit View turns together with the unit: nothing moves on screen.
            return 0.0
        return self._turn_speed * self._anim_clock_ms * 0.001

    def set_mounted_flak_visible(self, visible: bool) -> None:
        if self._mounted_flak_visible != visible:
            self._mounted_flak_visible = visible
            self._invalidate_indexed_view_cache()
            self.update()

    def set_mounted_flak(self, library, mounts) -> None:
        if self._mounted_flak_key == (library, mounts):
            return
        from dataclasses import replace
        from map_editor.render.sector_mesh import gun_rotation
        import numpy as np

        self._mounted_flak_key = (library, mounts)
        self._mounted_flak_faces = []
        self._building_missing_textures.clear()
        for vehicle, position, direction in mounts:
            if vehicle <= 0:
                continue
            if not np.isfinite(direction).all() or np.linalg.norm(direction) < .001:
                direction = (0., 0., 1.)
            rotation = gun_rotation(direction)
            try:
                mesh = library.vehicle_mesh(vehicle)
            except (OSError, ValueError, RuntimeError):
                continue
            visual = library.vehicles.get(vehicle)
            for face, x, z in mesh.faces:
                model_vertices = face.vertices
                if visual is not None:
                    model_vertices = [
                        visual_transform_point(vertex, visual.scale, visual.rotation)
                        for vertex in model_vertices
                    ]
                vertices = (np.asarray(model_vertices) + (x, 0, z)) @ rotation.T + position
                self._mounted_flak_faces.append(
                    (replace(face, vertices=[tuple(vertex) for vertex in vertices]), 0, 0))
        self._invalidate_indexed_view_cache()
        self.update()

    def _render_scene(self, painter, target, *args, **kwargs):
        from studio.rendering.asset_viewport import ViewMaterial

        structure_library, structure = self._building_structure
        gun_library, _mounts = self._mounted_flak_key
        guns = self._mounted_flak_faces if self._mounted_flak_visible else ()
        # The FX scene turns its own unit items (see _paint_fx_scene).
        angle = 0.0 if self._fx_active else self.turn_angle()
        if angle and not structure and not guns:
            body = self._faces
            self._faces = turned_faces(body, angle)
            try:
                return super()._render_scene(painter, target, *args, **kwargs)
            finally:
                self._faces = body
        if not structure and not guns:
            return super()._render_scene(painter, target, *args, **kwargs)
        body, materials = self._faces, self._materials
        adapter = self._indexed_adapter
        self._faces = [] if structure else list(body)
        self._materials = [*materials, ViewMaterial("Mounted model")]
        if structure_library is not None or adapter is None:
            self._indexed_adapter = (structure_library or gun_library).adapter
        try:
            for library, faces in ((structure_library, structure), (gun_library, guns)):
                for original, x, z in faces:
                    face = replace(
                        original, material=len(materials), primary=False, owner="",
                        uvs=library.face_uvs(original),
                        vertices=[(vx + x, vy, vz + z) for vx, vy, vz in original.vertices],
                    )
                    self._mounted_render_sources[id(face)] = (library, original)
                    self._faces.append(face)
            return super()._render_scene(painter, target, *args, **kwargs)
        finally:
            self._faces, self._materials = body, materials
            self._indexed_adapter = adapter
            self._mounted_render_sources.clear()

    def _paint_viewport(self, painter: QPainter) -> None:
        if self._cockpit_preview_active:
            painter.fillRect(self.rect(), QColor(24, 26, 32))
            target = self._cockpit_render_rect()
            painter.save()
            painter.setClipRect(target)
            if self._cockpit_unit_hidden:
                # Cockpit disabled: the game has no cockpit view, so no unit is drawn.
                painter.fillRect(target, QColor(24, 26, 32))
                painter.setPen(QColor(130, 135, 145))
                painter.drawText(
                    target, Qt.AlignmentFlag.AlignCenter, "Cockpit disabled")
            elif self._collision_show_model:
                self._render_scene(
                    painter, target, QColor(24, 26, 32), clean=True,
                    camera=self._camera_state())
            else:
                painter.fillRect(target, QColor(24, 26, 32))
                painter.setPen(QColor(130, 135, 145))
                painter.drawText(
                    target, Qt.AlignmentFlag.AlignCenter, "Model hidden")
            painter.restore()
            return

        if self._fx_active:
            # Destruction FX owns the whole view: unit, effects and their
            # guides. Collision and weapon overlays belong to other tabs.
            painter.save()
            suppressed = self._empty_hint_suppressed
            self._empty_hint_suppressed = True
            try:
                self._paint_fx_viewport(painter)
                if self._faces:
                    self._draw_forward_orientation(
                        painter, QRectF(self.rect()), self._camera_state())
            finally:
                self._empty_hint_suppressed = suppressed
                painter.restore()
            return

        if self._collision_show_model:
            painter.save()
            tint = self._model_preview_tint
            if (tint is not None and tint != (255, 255, 255, 255)
                    and self._mode == "textured" and self._faces
                    and not self._snapshot_active):
                target = QRectF(self.rect())
                camera = self._camera_state()
                painter.fillRect(target, QColor(24, 26, 32))
                if self._show_grid:
                    self._draw_grid(painter, target, camera)
                if self._show_axes:
                    self._draw_axes(painter, target, camera)
                self._draw_fx_layer(painter, target, camera,
                                    tint[3] / 255.0, tint[:3],
                                    glow=self._buff_glow_multiplier())
                self._paint_static_tracer(painter)
            else:
                super()._paint_viewport(painter)
            painter.restore()
        else:
            painter.fillRect(self.rect(), QColor(24, 26, 32))
            if self._show_grid:
                self._draw_grid(
                    painter, QRectF(self.rect()), self._camera_state())
            painter.setPen(QColor(130, 135, 145))
            painter.drawText(
                QRectF(self.rect()), Qt.AlignmentFlag.AlignCenter,
                "Model hidden",
            )

        self._draw_ground_alignment_overlay(painter)
        if self._collision_shape_overlay_visible:
            self._draw_collision_shape_overlay(painter)
            self._draw_geometry_component_preview(painter)
        # OpenNeoUA F10 uses unfilled, aliased one-pixel lines and 12 segments.
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, False)
        selected_pairs = []
        for index, sphere in enumerate(self._collision_spheres):
            if not self._is_sphere_drawn(sphere):
                continue
            if index in self._collision_selected_indices:
                selected_pairs.append((index, sphere))
                continue
            color = TYPE_COLORS[sphere.category]
            self._draw_collision_rings(
                painter, sphere, QPen(color, 1.0))
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, False)
        for index, sphere in selected_pairs:
            color = TYPE_COLORS[sphere.category]
            primary = index == self._collision_selected
            self._draw_collision_rings(
                painter, sphere, QPen(
                    QColor(255, 255, 255),
                    self.SELECTED_HALO_WIDTH if primary else 4.6))
            self._draw_collision_rings(
                painter, sphere, QPen(
                    color,
                    self.SELECTED_COLOR_WIDTH if primary else 2.6))
            center = self._project(self._camera_vertex(sphere.center))
            painter.setPen(QPen(QColor(255, 255, 255), 2.0))
            painter.setBrush(QColor(
                color.red(), color.green(), color.blue(), 235))
            extent = 6.0 if primary else 4.0
            painter.drawEllipse(center, extent, extent)
        self._draw_fire_points_overlay(painter)
        self._draw_turret_limits_overlay(painter)
        self._draw_gun_points_overlay(painter)
        self._draw_turret_limit_labels(painter)
        self._draw_fire_area_overlay(painter)
        if self._sphere_box_rect is not None:
            painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
            painter.setPen(QPen(
                QColor(90, 230, 255), 1.0, Qt.PenStyle.DashLine))
            painter.setBrush(QColor(90, 230, 255, 40))
            painter.drawRect(self._sphere_box_rect.normalized())

    def mouseMoveEvent(self, event: QMouseEvent) -> None:  # noqa: N802
        if self._cockpit_preview_active:
            event.accept()
            return
        if self._gun_direction_side is not None:
            if (self._gun_direction_dragged
                    or (event.position() - self._gun_direction_press).manhattanLength()
                    >= DIRECTION_DRAG_THRESHOLD):
                self._gun_direction_dragged = True
                self._aim_gun_direction(event.position())
            event.accept()
            return
        if self._gun_move_press is not None:
            self._drag_gun_point(event)
            event.accept()
            return
        if not event.buttons():
            hover = direction_handle_at(event.position(), self._gun_direction_handles())
            axis_hover = (axis_handle_at(event.position(), self._gun_axis_handles())
                          if hover is None else None)
            if hover != self._gun_direction_hover or axis_hover != self._gun_axis_hover:
                self._gun_direction_hover = hover
                self._gun_axis_hover = axis_hover
                self.update()
            if axis_hover is not None or hover is not None:
                self.setCursor(studio_cursor("open"))
        if self._fire_area_drag is not None:
            if event.buttons() & Qt.MouseButton.LeftButton:
                self._update_fire_area_drag(event.position())
            event.accept()
            return
        if (self._fire_area_visible and not event.buttons()):
            over = self._hit_fire_area_handle(event.position())
            self.setCursor(studio_cursor("move" if over else "point"))
        if self._collision_shape_overlay_visible:
            if not event.buttons():
                self._update_shape_component_cursor(event.position())
            elif (self._shape_press_pos is not None
                  and event.buttons() & Qt.MouseButton.LeftButton):
                delta = event.position() - self._shape_press_pos
                if abs(delta.x()) > 4.0 or abs(delta.y()) > 4.0:
                    # A held drag orbits the view; it does not move the shape.
                    self.setCursor(studio_cursor("closed"))
        if self._sphere_press_pos is not None \
                and event.buttons() & Qt.MouseButton.LeftButton:
            current = event.position()
            if self._sphere_box_start is not None:
                self._sphere_box_rect = QRectF(
                    self._sphere_box_start, current).normalized()
                self.update()
                event.accept()
                return
            if self._sphere_marquee_candidate:
                delta = current - self._sphere_press_pos
                if abs(delta.x()) > 4.0 or abs(delta.y()) > 4.0:
                    self._sphere_box_start = QPointF(self._sphere_press_pos)
                    self._sphere_box_rect = QRectF(
                        self._sphere_box_start, current).normalized()
                    self._sphere_marquee_candidate = False
                    self.update()
                event.accept()
                return
        super().mouseMoveEvent(event)

    def mouseReleaseEvent(self, event: QMouseEvent) -> None:  # noqa: N802
        # A left click (no drag) in the Visuals & FX preview picks the effect under it;
        # a drag keeps orbiting the camera as before.
        click = None
        if event.button() == Qt.MouseButton.LeftButton and self._fx_press_pos is not None:
            delta = event.position() - self._fx_press_pos
            self._fx_press_pos = None
            if abs(delta.x()) <= 4.0 and abs(delta.y()) <= 4.0:
                click = QPointF(event.position())
        self._release_without_fx_pick(event)
        if click is not None:
            index = self.fx_pick_at(click)
            if index is not None:
                self.fxEffectPicked.emit(index)

    def _gun_direction_vector(self):
        index = self._gun_point_selected
        if 0 <= index < len(self._gun_directions):
            return self._gun_directions[index]
        return None

    def _aim_gun_direction(self, point: QPointF) -> None:
        direction = self._gun_direction_vector()
        if direction is None:
            return
        origin, x_axis, z_axis = self._gun_direction_axes()
        offset = screen_plane_offset(origin, point, x_axis, z_axis)
        aimed = None if offset is None else aim_mount(direction, *offset)
        if aimed is not None:
            self.gunDirectionChanged.emit(*aimed)

    def _step_gun_direction(self, side: str) -> None:
        direction = self._gun_direction_vector()
        if direction is None:
            return
        _origin, x_axis, z_axis = self._gun_direction_axes()
        turned = turn_mount(direction, side, x_axis, z_axis)
        if turned is not None:
            self.gunDirectionChanged.emit(*turned)

    def _begin_gun_point_move(self, axis, position: QPointF) -> None:
        self._gun_move_axis = axis
        self._gun_move_press = QPointF(position)
        self._gun_move_origin = self._gun_points[self._gun_point_selected]
        self._gun_move_dragged = False
        self.setCursor(studio_cursor("closed" if axis else "move"))

    def _drag_gun_point(self, event: QMouseEvent) -> None:
        """Move the selected gun point: along the grabbed arrow, or on X/Z (Shift: Y) from the marker."""

        point = event.position()
        if not self._gun_move_dragged:
            if (point - self._gun_move_press).manhattanLength() < DIRECTION_DRAG_THRESHOLD:
                return
            self._gun_move_dragged = True
        center, vectors = self._gun_axis_vectors(self._gun_move_origin)
        if center is None:
            return
        axis = self._gun_move_axis
        if axis is None and event.modifiers() & Qt.KeyboardModifier.ShiftModifier:
            axis = "Y"
        if axis is not None:
            if axis not in vectors:
                return
            amount = axis_drag_amount(self._gun_move_press, point, vectors[axis])
            offset = tuple(unit * amount for unit in MOUNT_AXES[axis])
        else:
            if "X" not in vectors or "Z" not in vectors:
                return
            moved = screen_plane_offset(self._gun_move_press, point, vectors["X"], vectors["Z"])
            if moved is None:
                return
            offset = (moved[0], 0.0, moved[1])
        self.gunPointMoved.emit(*(round(value, 1) for value in offset))

    def _end_gun_point_move(self) -> None:
        dragged = self._gun_move_dragged
        self._gun_move_axis = self._gun_move_press = self._gun_move_origin = None
        self._gun_move_dragged = False
        self.setCursor(studio_cursor("point"))
        if dragged:
            self.gunPointMoveReleased.emit()
        self.update()

    def _release_without_fx_pick(self, event: QMouseEvent) -> None:
        if event.button() == Qt.MouseButton.LeftButton and self._gun_move_press is not None:
            self._end_gun_point_move()
            event.accept()
            return
        if (event.button() == Qt.MouseButton.LeftButton
                and self._gun_direction_side is not None):
            if not self._gun_direction_dragged:
                self._step_gun_direction(self._gun_direction_side)
            self._gun_direction_side = None
            self._gun_direction_press = None
            self._gun_direction_dragged = False
            self.gunDirectionReleased.emit()
            self.update()
            event.accept()
            return
        if (event.button() == Qt.MouseButton.LeftButton
                and self._fire_area_drag is not None):
            self._fire_area_drag = None
            event.accept()
            return
        if event.button() == Qt.MouseButton.LeftButton and self._shape_press_pos is not None:
            delta = event.position() - self._shape_press_pos
            self._shape_press_pos = None
            super().mouseReleaseEvent(event)
            if abs(delta.x()) <= 4.0 and abs(delta.y()) <= 4.0:
                key = self._hit_collision_component(event.position())
                if key is not None:
                    self.shapeComponentPicked.emit(
                        key, bool(event.modifiers() & Qt.KeyboardModifier.ControlModifier))
            self._update_shape_component_cursor(event.position())
            return
        if event.button() == Qt.MouseButton.RightButton:
            press_pos = self._context_press_pos
            self._context_press_pos = None
            # Let the base viewport finish the camera gesture first, then ask
            # for the contextual menu only when the pointer barely moved.  The
            # 4 px tolerance matches the click/drag split used by the rest of
            # the viewport.
            super().mouseReleaseEvent(event)
            if press_pos is not None:
                delta = event.position() - press_pos
                if abs(delta.x()) <= 4.0 and abs(delta.y()) <= 4.0:
                    self._request_context_menu(
                        event.position(), event.globalPosition().toPoint())
            return
        if event.button() == Qt.MouseButton.LeftButton \
                and self._sphere_press_pos is not None:
            if self._sphere_box_start is not None \
                    and self._sphere_box_rect is not None:
                hits = self._sphere_selection_in_box(self._sphere_box_rect)
                self.sphereBoxSelectionRequested.emit(hits, True)
            else:
                index = self._hit_sphere(event.position())
                if index >= 0:
                    self.sphereToggleRequested.emit(index)
            self._sphere_marquee_candidate = False
            self._sphere_press_pos = None
            self._sphere_box_start = None
            self._sphere_box_rect = None
            self.update()
            event.accept()
            return
        super().mouseReleaseEvent(event)

    def wheelEvent(self, event) -> None:  # noqa: N802
        if self._cockpit_preview_active:
            event.accept()
            return
        super().wheelEvent(event)

    def mousePressEvent(self, event: QMouseEvent) -> None:  # noqa: N802
        if self._cockpit_preview_active:
            self.setFocus(Qt.FocusReason.MouseFocusReason)
            event.accept()
            return
        if event.button() == Qt.MouseButton.MiddleButton and self._fire_area_visible:
            # The base viewport sends the camera to its Reset View here, which in
            # Fire Area is far from the volume. The camera stays where it is.
            self.setFocus(Qt.FocusReason.MouseFocusReason)
            event.accept()
            return
        if event.button() == Qt.MouseButton.LeftButton:
            if self._fx_active and not self._fire_area_visible:
                self._fx_press_pos = QPointF(event.position())
            if self._collision_shape_overlay_visible and (
                    self._collision_shape is not None or self._geometry_component_picks):
                self._shape_press_pos = QPointF(event.position())
                super().mousePressEvent(event)
                return
            area_handle = self._hit_fire_area_handle(event.position())
            if area_handle:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self._camera_interacting = False
                self._press_pos = None
                self._last_mouse = event.position().toPoint()
                self._begin_fire_area_drag(area_handle, event.position())
                self.update()
                event.accept()
                return
            # Turn arrows first: they are small and may sit on a move arrow.
            side = direction_handle_at(
                event.position(), self._gun_direction_handles())
            axis = (axis_handle_at(event.position(), self._gun_axis_handles())
                    if side is None else None)
            if axis is not None:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self._camera_interacting = False
                self._press_pos = None
                self._last_mouse = event.position().toPoint()
                self._begin_gun_point_move(axis, event.position())
                self.update()
                event.accept()
                return
            if side is not None:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self._camera_interacting = False
                self._press_pos = None
                self._last_mouse = event.position().toPoint()
                self._gun_direction_side = side
                self._gun_direction_press = QPointF(event.position())
                self._gun_direction_dragged = False
                self.gunDirectionPressed.emit()
                self.update()
                event.accept()
                return
            gun_index = self._hit_gun_point(event.position())
            if gun_index >= 0:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self._gun_point_selected = gun_index
                self._fire_point_selected = -1
                self._collision_selected = -1
                self._camera_interacting = False
                self._press_pos = None
                self._last_mouse = event.position().toPoint()
                self._begin_gun_point_move(None, event.position())
                self.gunPointPicked.emit(gun_index)
                self.update()
                event.accept()
                return
            fire_index = self._hit_fire_point(event.position())
            if fire_index >= 0:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self._fire_point_selected = fire_index
                self._gun_point_selected = -1
                self._collision_selected = -1
                self._camera_interacting = False
                self._press_pos = None
                self._last_mouse = event.position().toPoint()
                self.firePointPicked.emit(fire_index)
                self.update()
                event.accept()
                return
            if event.modifiers() & Qt.KeyboardModifier.ControlModifier:
                # Match the existing Model/Wireframe editor convention:
                # Ctrl+click toggles one item, while Ctrl+drag grows a marquee
                # and adds every sphere whose projected centre falls inside.
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self._sphere_marquee_candidate = True
                self._sphere_press_pos = QPointF(event.position())
                self._sphere_box_start = None
                self._sphere_box_rect = None
                self._camera_interacting = False
                self._press_pos = None
                self._last_mouse = event.position().toPoint()
                event.accept()
                return
            index = self._hit_sphere(event.position())
            if index >= 0:
                self.setFocus(Qt.FocusReason.MouseFocusReason)
                self._collision_selected = index
                self._fire_point_selected = -1
                self._gun_point_selected = -1
                self._camera_interacting = False
                self._press_pos = None
                self._last_mouse = event.position().toPoint()
                self.spherePicked.emit(index)
                self.update()
                event.accept()
                return
        if event.button() == Qt.MouseButton.RightButton:
            # Right-drag pans the camera exactly like the Model Viewer.  The
            # press only records where the gesture started; the base viewport
            # keeps the pan bookkeeping and the contextual menu is decided on
            # release.
            self._context_press_pos = QPointF(event.position())
            super().mousePressEvent(event)
            return
        super().mousePressEvent(event)

    def mouseDoubleClickEvent(self, event: QMouseEvent) -> None:  # noqa: N802
        if event.button() == Qt.MouseButton.MiddleButton and self._fire_area_visible:
            self.fireAreaFocusToggled.emit()
            event.accept()
            return
        if event.button() == Qt.MouseButton.LeftButton:
            if self._fire_area_visible:
                self._fire_area_drag = None
                if not self._hit_fire_area_handle(event.position()):
                    self._fire_area_handle = ""
                    self.fireAreaHandlePicked.emit("")
                    self.update()
                event.accept()
                return
            if self._fx_active:
                if self.fx_pick_at(event.position()) is None:
                    self.fxDeselectRequested.emit()
                event.accept()
                return
            if self._collision_shape_overlay_visible:
                self._shape_press_pos = None
                key = self._hit_collision_component(event.position())
                if key is None:
                    self.shapeDeselectRequested.emit()
                else:
                    self.shapeComponentPicked.emit(
                        key, bool(event.modifiers() & Qt.KeyboardModifier.ControlModifier))
                event.accept()
                return
            if (direction_handle_at(event.position(), self._gun_direction_handles()) is not None
                    or axis_handle_at(event.position(), self._gun_axis_handles()) is not None):
                # The selected gun point's own move and turn arrows keep it selected.
                event.accept()
                return
            gun_index = self._hit_gun_point(event.position())
            if gun_index >= 0:
                self._gun_point_selected = gun_index
                self._fire_point_selected = -1
                self._collision_selected = -1
                self.gunPointPicked.emit(gun_index)
            else:
                fire_index = self._hit_fire_point(event.position())
                if fire_index >= 0:
                    self._fire_point_selected = fire_index
                    self._gun_point_selected = -1
                    self._collision_selected = -1
                    self.firePointPicked.emit(fire_index)
                else:
                    index = self._hit_sphere(event.position(), cycle=False)
                    self._collision_selected = index
                    self._fire_point_selected = -1
                    self._gun_point_selected = -1
                    self.spherePicked.emit(index)
                    if index < 0:
                        self.firePointPicked.emit(-1)
                        self.gunPointPicked.emit(-1)
            self.update()
            event.accept()
            return
        super().mouseDoubleClickEvent(event)

    def _request_context_menu(
            self, position: QPointF, global_pos: QPoint) -> None:
        """Select the element under a still right-click, then open its menu.

        The order matters: the selection signals below run first so the menu
        actions already see the clicked element.
        """

        gun_index = self._hit_gun_point(position)
        if gun_index >= 0:
            self._gun_point_selected = gun_index
            self._fire_point_selected = -1
            self._collision_selected = -1
            self.gunPointPicked.emit(gun_index)
            self.update()
            self.sphereContextMenuRequested.emit(-1, global_pos)
            return
        fire_index = self._hit_fire_point(position)
        if fire_index >= 0:
            self._fire_point_selected = fire_index
            self._gun_point_selected = -1
            self._collision_selected = -1
            self.firePointPicked.emit(fire_index)
            self.update()
            self.sphereContextMenuRequested.emit(-1, global_pos)
            return
        index = self._hit_sphere(position, cycle=False)
        if index >= 0:
            self._fire_point_selected = -1
            self._gun_point_selected = -1
            if index not in self._collision_selected_indices:
                # Standard editor behavior: context-clicking an unselected
                # sphere makes it the sole selection. Context-clicking any
                # member of an existing multiselection must preserve the
                # whole group so Delete/Duplicate/Mirror act on it.
                self._collision_selected = index
                self.spherePicked.emit(index)
            self.update()
        self.sphereContextMenuRequested.emit(index, global_pos)
