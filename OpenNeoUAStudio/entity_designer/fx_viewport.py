"""Destruction FX drawing for the Entity Designer viewport.

The viewport keeps its normal SET family loaded with the unit owner plus the
VP owners used by the effects. Each frame, preview items from
``destruction_fx.PreviewSimulation`` become transformed copies of those VP
faces, so geometry, BSP order and palette textures stay on the existing
Retail render path.

Faded or tinted instances are drawn as separate textured layers and then
composited with the engine shader rule for tint (``rgb = tint *
max(r, g, b)``, ``a *= tint.a``) and the fade factor as opacity.
"""

from __future__ import annotations

from dataclasses import replace
import math
from pathlib import Path

from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import (
    QBrush, QColor, QFont, QFontMetricsF, QImage, QPainter, QPainterPath, QPen,
    QPolygonF, QRadialGradient, QTransform,
)

from map_editor.core.three_ds import read_3ds
from studio.exchange.portable import find_existing_path
from entity_designer import crater_preview
from studio.rendering.asset_viewport import AssetViewport, ViewFace, _apply, _rotation_matrix
from entity_designer.destruction_fx import (
    DAMAGE_AREA, DAMAGE_DIRECT, DAMAGE_RATE, EmitterSpec, _mat_mul, _rot_y,
    damage_rate_text, damage_text,
)

try:  # numpy is already required by the indexed renderer.
    import numpy as _np
except ImportError:  # pragma: no cover - optional acceleration only
    _np = None

# Opacity steps used to group faded instances into shared layers.
_ALPHA_STEPS = 20
# Damage overlay: the area sphere keeps the engine's F9 blast-ring red.
_BLAST_RING_COLOR = (255, 40, 40)
_DAMAGE_COLOR = {
    DAMAGE_AREA: (255, 96, 56), DAMAGE_DIRECT: (255, 206, 70),
    DAMAGE_RATE: (95, 200, 255),
}
_BLAST_RING_SEGMENTS = 64
_BLAST_RING_ALPHA = 105
# How far a damage label floats up while it is visible, in pixels.
_DAMAGE_LABEL_RISE = {DAMAGE_AREA: 14.0, DAMAGE_DIRECT: 10.0, DAMAGE_RATE: 10.0}
_DAMAGE_RISE_MS = 1200.0
# Click picking: more shapes than this are outlined as one hull; shapes smaller
# than _PICK_TINY pixels (particles) also answer a click this close to them.
_PICK_OUTLINE_MAX = 8
_PICK_TINY = 14.0
_PICK_MARGIN = 7.0


def _screen_hull(points) -> list[QPointF]:
    """Convex hull of screen points (monotone chain); fewer than 3 points stay as they are."""

    unique = sorted({(round(p.x(), 1), round(p.y(), 1)) for p in points})
    if len(unique) < 3:
        return [QPointF(x, y) for x, y in unique]

    def turn(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

    halves = []
    for sequence in (unique, unique[::-1]):
        half: list = []
        for point in sequence:
            while len(half) >= 2 and turn(half[-2], half[-1], point) <= 0:
                half.pop()
            half.append(point)
        halves.append(half[:-1])
    return [QPointF(x, y) for x, y in halves[0] + halves[1]]


def anim_state_at(frames, anim_type: int, time_ms: float) -> tuple[int, int]:
    """Frame/direction of a VANM material ``time_ms`` after it started.

    Uses the same stepping as AssetViewport._next_frame (loop or ping-pong,
    durations in 1024 Hz ticks), so FX textures follow the preview clock,
    including slow motion and scrubbing.
    """

    if not frames:
        return 0, 1
    frame, direction = 0, 1
    left = max(0.0, time_ms)
    for _guard in range(100000):
        duration = frames[frame][0] * 1000.0 / 1024.0
        if duration <= 0 or left < duration:
            break
        left -= duration
        frame += direction
        if frame >= len(frames):
            if anim_type:
                frame, direction = len(frames) - 1, -1
            else:
                frame = 0
        elif frame < 0:
            frame, direction = 0, 1
    return frame, direction


def turned_faces(faces, angle: float) -> list:
    """``faces`` turned around the vertical axis, like a radar or spawner gun."""

    matrix = _rot_y(angle)
    return [replace(face, vertices=[
        tuple(sum(matrix[row][col] * vertex[col] for col in range(3))
              for row in range(3)) for vertex in face.vertices])
        for face in faces]


def _turned_unit_items(items, angle: float):
    """The living unit turned in place; wrecks and effects keep their pose."""

    matrix = _rot_y(angle)
    return [replace(item, rotation=_mat_mul(matrix, item.rotation))
            if item.kind == "unit"
            and item.label.split(" · ", 1)[0] in ("normal", "attached") else item
            for item in items]


def _transform(item, vertex):
    sx, sy, sz = item.scale
    local = (vertex[0] * sx, vertex[1] * sy, vertex[2] * sz)
    rot = item.rotation
    return (
        item.position[0] + rot[0][0] * local[0] + rot[0][1] * local[1] + rot[0][2] * local[2],
        item.position[1] + rot[1][0] * local[0] + rot[1][1] * local[1] + rot[1][2] * local[2],
        item.position[2] + rot[2][0] * local[0] + rot[2][1] * local[1] + rot[2][2] * local[2],
    )


def _convex(points) -> bool:
    """A screen quad that does not fold over itself (all turns the same way)."""

    signs = set()
    for index in range(4):
        a, b, c = points[index], points[(index + 1) % 4], points[(index + 2) % 4]
        cross = (b.x() - a.x()) * (c.y() - b.y()) - (b.y() - a.y()) * (c.x() - b.x())
        if abs(cross) < 1e-6:
            return False
        signs.add(cross > 0)
    return len(signs) == 1


def _grown(points, pixels):
    """A screen quad pushed ``pixels`` outward from its centre."""

    cx = sum(p.x() for p in points) / 4.0
    cy = sum(p.y() for p in points) / 4.0
    out = []
    for p in points:
        dx, dy = p.x() - cx, p.y() - cy
        length = math.hypot(dx, dy)
        grow = (length + pixels) / length if length > 1e-6 else 1.0
        out.append(QPointF(cx + dx * grow, cy + dy * grow))
    return out


def _affine(source, target):
    """QTransform mapping three source points onto three target points (None if flat)."""

    (x0, y0), (x1, y1), (x2, y2) = ((p.x(), p.y()) for p in source)
    (u0, v0), (u1, v1), (u2, v2) = ((p.x(), p.y()) for p in target)
    det = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
    if abs(det) < 1e-9:
        return None
    # Columns of the linear part from the two edges, then the translation.
    a = ((u1 - u0) * (y2 - y0) - (u2 - u0) * (y1 - y0)) / det
    b = ((u2 - u0) * (x1 - x0) - (u1 - u0) * (x2 - x0)) / det
    c = ((v1 - v0) * (y2 - y0) - (v2 - v0) * (y1 - y0)) / det
    d = ((v2 - v0) * (x1 - x0) - (v1 - v0) * (x2 - x0)) / det
    return QTransform(a, c, b, d, u0 - a * x0 - b * y0, v0 - c * x0 - d * y0)


def colorize_image(image: QImage, tint) -> QImage:
    """Apply the engine Colorize shader rule to an RGBA layer."""

    if tint is None:
        return image
    r, g, b, _a = (value / 255.0 for value in tint)
    if (r, g, b) == (1.0, 1.0, 1.0):
        return image
    image = image.convertToFormat(QImage.Format.Format_RGBA8888)
    if _np is None:
        return image
    width, height = image.width(), image.height()
    buffer = image.bits()
    pixels = _np.frombuffer(buffer, dtype=_np.uint8).reshape(
        height, image.bytesPerLine() // 4, 4)[:, :width]
    intensity = pixels[..., :3].max(axis=2).astype(_np.float32)
    colored = _np.empty((height, width, 4), dtype=_np.uint8)
    colored[..., 0] = _np.clip(intensity * r, 0, 255)
    colored[..., 1] = _np.clip(intensity * g, 0, 255)
    colored[..., 2] = _np.clip(intensity * b, 0, 255)
    colored[..., 3] = pixels[..., 3]
    result = QImage(colored.tobytes(), width, height, width * 4,
                    QImage.Format.Format_RGBA8888)
    return result.copy()


def _bake_edge_fade(image: QImage, edge_fade: float) -> QImage:
    """GroundDecalBakedEdgeFadeTexture: multiply the alpha by a radial falloff."""

    if edge_fade <= 0 or _np is None:
        return image
    image = image.convertToFormat(QImage.Format.Format_RGBA8888)
    width, height = image.width(), image.height()
    pixels = _np.frombuffer(image.bits(), dtype=_np.uint8).reshape(
        height, image.bytesPerLine() // 4, 4)[:, :width].copy()
    axis_x = (_np.arange(width, dtype=_np.float32) + 0.5) / width - 0.5
    axis_y = (_np.arange(height, dtype=_np.float32) + 0.5) / height - 0.5
    radius = _np.clip(_np.sqrt(axis_x[None, :] ** 2 + axis_y[:, None] ** 2) * 2.0, 0.0, 1.0)
    fade = max(0.0, min(edge_fade / 10.0, 1.0))
    t = _np.clip((radius - (1.0 - fade)) / max(fade, 1e-4), 0.0, 1.0)
    pixels[..., 3] = (pixels[..., 3] * (1.0 - t * t * (3.0 - 2.0 * t)) + 0.5).astype(_np.uint8)
    return QImage(pixels.tobytes(), width, height, width * 4,
                  QImage.Format.Format_RGBA8888).copy()


def apply_palette(image: QImage, norm, inv) -> QImage:
    """The engine's palette shader: ``scene * norm + (1 - scene) * inv``."""

    if _np is None:
        return image
    image = image.convertToFormat(QImage.Format.Format_RGBA8888)
    width, height = image.width(), image.height()
    pixels = _np.frombuffer(image.bits(), dtype=_np.uint8).reshape(
        height, image.bytesPerLine() // 4, 4)[:, :width].copy()
    scene = pixels[..., :3].astype(_np.float32) / 255.0
    result = scene * _np.array(norm, dtype=_np.float32) \
        + (1.0 - scene) * _np.array(inv, dtype=_np.float32)
    pixels[..., :3] = (_np.clip(result, 0.0, 1.0) * 255.0 + 0.5).astype(_np.uint8)
    return QImage(pixels.tobytes(), width, height, width * 4,
                  QImage.Format.Format_RGBA8888).copy()


def _procedural_decal(size: int = 128) -> QImage:
    """Texture-less decal: the engine's dark disc, darker toward the center."""

    image = QImage(size, size, QImage.Format.Format_RGBA8888)
    image.fill(Qt.GlobalColor.transparent)
    if _np is None:
        return image
    axis = (_np.arange(size, dtype=_np.float32) + 0.5) / size - 0.5
    radius = _np.sqrt(axis[None, :] ** 2 + axis[:, None] ** 2)
    normalized = _np.clip(radius / 0.5, 0.0, 1.0)
    radial = normalized * normalized * (3.0 - 2.0 * normalized)
    pixels = _np.zeros((size, size, 4), dtype=_np.uint8)
    pixels[..., :3] = ((0.10 + radial * 0.12) * 255.0).astype(_np.uint8)[..., None]
    pixels[..., 3] = _np.where(radius <= 0.5, 255, 0)
    return QImage(pixels.tobytes(), size, size, size * 4,
                  QImage.Format.Format_RGBA8888).copy()


class FxPreviewViewportMixin:
    """Adds the Destruction FX preview pass to a CollisionViewport."""

    def _fx_init(self) -> None:
        self._fx_active = False
        self._fx_weapon_context = False
        self._fx_home_camera = None
        self._fx_follow_enabled = False
        self._fx_tracking_item = None
        self._fx_tracking_owner = None
        self._fx_items = []
        self._fx_owner_by_vp: dict[int, str] = {}
        self._fx_unit_owners: set[str] = set()
        self._fx_time_ms = 0.0
        self._fx_show_unit = True
        self._fx_unit_death_ms = None
        self._fx_buff_visible = True
        self._fx_playing = False
        self._fx_revision = 0
        self._fx_data_root: Path | None = None
        self._fx_decal_cache: dict[tuple, QImage | None] = {}
        self._fx_highlight: int | None = None
        self._fx_particles = []
        # (family id, owner) -> [(EmitterSpec, [stage look])]; rebuilt with the family.
        self._fx_emitter_cache: dict[str, list] = {}
        self._fx_emitter_family = None
        self._fx_tinted_stage_cache: dict[tuple, QImage] = {}
        # Dug ground of the weapon craters: (key, texture, grid) of the last frame.
        self._fx_crater_cache: tuple | None = None
        # The same dug ground as drawn on screen: (view key, layer) of the last
        # frame, reused while neither the camera nor the craters change.
        self._fx_crater_layer: tuple | None = None
        # External 3DS/BASE models: path -> hidden renderer (None = failed).
        self._fx_external_loader = None
        self._fx_external_cache: dict[str, AssetViewport | None] = {}
        # vp -> (family, owner) of a SET VP the unit's own family does not hold
        # (a loose BASE unit); None when every VP lives in the unit's family.
        self._fx_set_vp_source = None
        # Every VP the preview may show, so one set renderer can hold them all.
        self._fx_required_vps: set[int] = set()
        # Palette flash (normclr, invclr) of the whole view.
        self._fx_palette = None
        # Turn of the view caused by shk_* (radians around X, Y, Z).
        self._fx_shake = (0.0, 0.0, 0.0)
        # Weapon damage overlay (DamageSample list): blast sphere and numbers.
        self._fx_damage = []
        # Clickable screen shapes of the last frame: effect index -> [(polygon, depth)].
        self._fx_pick_shapes: dict[int, list] = {}
        # Screen -> scene map of the shk_* turn of the last frame (identity when still).
        self._fx_pick_inverse = QTransform()

    def set_fx_preview(self, *, active: bool, items=(), owner_by_vp=None,
                       unit_owners=None, time_ms: float = 0.0,
                       show_unit: bool = True, data_root=None,
                       highlight: int | None = None, particles=(),
                       external_loader=None,
                       weapon_context: bool = False, palette=None,
                       shake=(0.0, 0.0, 0.0), damage=(), vp_source=None,
                       required_vps=(), unit_death_ms=None,
                       buff_visible: bool = True, playing: bool = False) -> None:
        self._fx_active = bool(active)
        if vp_source is not None:
            self._fx_set_vp_source = vp_source
            self._fx_required_vps = set(required_vps)
        self._fx_damage = list(damage) if active else []
        self._fx_palette = palette if active else None
        self._fx_shake = tuple(shake) if active else (0.0, 0.0, 0.0)
        self._fx_weapon_context = bool(active and weapon_context)
        if external_loader is not None:
            self._fx_external_loader = external_loader
        self._fx_items = list(items)
        self._fx_particles = list(particles)
        self._fx_owner_by_vp = dict(owner_by_vp or {})
        self._fx_unit_owners = set(unit_owners or ())
        self._fx_time_ms = float(time_ms)
        self._fx_show_unit = bool(show_unit)
        self._fx_unit_death_ms = (float(unit_death_ms)
                                  if active and unit_death_ms is not None
                                  else None)
        self._fx_buff_visible = bool(active and buff_visible)
        self._fx_playing = bool(active and playing)
        self._fx_highlight = highlight
        if data_root is not None and Path(data_root) != self._fx_data_root:
            self._fx_data_root = Path(data_root)
            self._fx_decal_cache.clear()
            self._fx_tinted_stage_cache.clear()
        self._fx_revision += 1
        self.update()

    def set_fx_follow_unit(self, enabled, item, fallback_owner=None):
        """Follow the unit's transformed model center without changing zoom or time."""
        self._fx_follow_enabled = enabled
        self._fx_tracking_item = item
        self._fx_tracking_owner = fallback_owner
        if not enabled or item is None:
            return
        owner = self._fx_owner_by_vp.get(int(item.vp), fallback_owner)
        bounds = self._model_preview_base_owner_bounds.get(owner)
        center = tuple((bounds[axis] + bounds[axis + 3]) * .5 for axis in range(3)) if bounds else (0., 0., 0.)
        self._center = _transform(item, center)
        self.update()

    def reset_view(self) -> None:
        """Restore the FX scene camera while keeping its models and clock unchanged."""
        if self._fx_active and self._fx_home_camera is not None:
            previous_center = self._center
            self._set_camera_state(self._fx_home_camera)
            if self._fx_follow_enabled and self._fx_tracking_item is None:
                self._center = previous_center
            self.set_fx_follow_unit(self._fx_follow_enabled, self._fx_tracking_item,
                                    self._fx_tracking_owner)
            self.update()
        else:
            super().reset_view()

    @property
    def fx_preview_active(self) -> bool:
        return self._fx_active

    def _fx_cache_signature(self) -> tuple:
        return ("fx", self._fx_revision) if self._fx_active else ()

    # -- geometry -------------------------------------------------------------

    def _fx_templates(self) -> dict[str, list]:
        templates: dict[str, list] = {}
        fx_owners = set(self._fx_owner_by_vp.values())
        base_faces = self._model_preview_base_faces
        if len(base_faces) != len(self._faces):
            return templates
        for face, vertices in zip(self._faces, base_faces):
            if face.owner in fx_owners and face.billboard_center is None:
                templates.setdefault(face.owner, []).append((face, vertices))
        return templates

    def _fx_item_faces(self, item, templates) -> list[ViewFace]:
        owner = (self._fx_owner_by_vp.get(int(item.vp))
                 if item.vp or item.vp_zero_valid else None)
        template = templates.get(owner) if owner else None
        if not template:
            return []
        faces = []
        for face, vertices in template:
            faces.append(ViewFace(
                vertices=[_transform(item, vertex) for vertex in vertices],
                uvs=face.uvs, material=face.material, shade=face.shade,
                poly_id=face.poly_id, animated=face.animated,
                # The source owner is kept: the indexed renderer resolves
                # each material block by (owner, block index).
                mapped=face.mapped, primary=False, owner=face.owner,
                block_index=face.block_index))
        return faces

    # -- particle emitters -------------------------------------------------------

    def _fx_vp_source(self, vp: int):
        """(family, owner) a VP is drawn from, or None when it cannot be found.

        Normally the unit's own family; a loose BASE unit takes the VPs of its
        effects from the active set instead.
        """

        owner = self._fx_owner_by_vp.get(int(vp))
        if owner is not None and self._family_ref is not None:
            return self._family_ref, owner
        if self._fx_set_vp_source is not None:
            return self._fx_set_vp_source(int(vp))
        return None

    def fx_vp_emitter_specs(self, key) -> list[EmitterSpec]:
        """particle.class emitters of a VP (or of its replacing BASE), in model space."""

        return [spec for spec, _stages in self._fx_emitter_entries(key)]

    def _fx_emitter_entries(self, key) -> list:
        """(spec, stage looks) of an emitter key: a VP, or (BASE path, VP).

        A BASE the engine loads instead of the VP runs its own emitters; the
        VP's emitters are the fallback when that file cannot be loaded.
        """

        vp = key
        if isinstance(key, tuple):
            path, vp = key
            helper = self._fx_external_helper(path)
            if helper is not None:
                family = helper._family_ref
                return [entry for obj in family.all_objects()
                        for entry in self._fx_emitters(
                            getattr(obj, "owner_path", None), family)]
        if int(vp) <= 0:
            # A BASE-only model has no VP to fall back on.
            return []
        source = self._fx_vp_source(vp)
        return self._fx_emitters(source[1], source[0]) if source else []

    def _fx_emitters(self, owner: str | None, family=None) -> list:
        family = family if family is not None else self._family_ref
        if owner is None or family is None:
            return []
        key = (id(family), owner)
        if family is self._family_ref and family is not self._fx_emitter_family:
            self._fx_emitter_family = family
            self._fx_emitter_cache.clear()
            self._fx_tinted_stage_cache.clear()
        cached = self._fx_emitter_cache.get(key)
        if cached is not None:
            return cached
        emitters = []
        obj = next((candidate for candidate in family.all_objects()
                    if getattr(candidate, "owner_path", None) == owner), None)
        skeleton = getattr(obj, "skeleton", None)
        if obj is not None and skeleton is not None:
            transform = obj.base_object.transform
            if transform is not None:
                matrix = _rotation_matrix(transform.euler, transform.scale)
                origin = transform.position
            else:
                matrix = _rotation_matrix((0, 0, 0), (1.0, 1.0, 1.0))
                origin = (0.0, 0.0, 0.0)
            for block in obj.base_object.ades or ():
                attributes = getattr(block, "particle_attributes", None)
                if (block.class_id or "").casefold() != "particle.class" \
                        or attributes is None:
                    continue
                point_id = block.ade_point_id
                local = (skeleton.points[point_id]
                         if 0 <= point_id < len(skeleton.points) else (0, 0, 0))
                point = _apply(matrix, local, origin)
                stages = [self._particle_stage_look(family, stage)
                          for stage in block.particle_stages]
                emitters.append((EmitterSpec.from_attributes(
                    point, attributes, max(1, len(stages))), stages))
        self._fx_emitter_cache[key] = emitters
        return emitters

    def _particle_stage_look(self, family, stage) -> dict | None:
        """Texture, source rectangle(s) and blending of one life stage."""

        texture = getattr(stage, "texture", None)
        if texture is None:
            return None
        additive = getattr(stage, "tracy_mode", "none") == "flat"

        def image_for(name: str) -> QImage:
            override = (family.effect_override_paths.get(name.lower())
                        if additive else None)
            return self._cached_texture_image(
                family, name, family.textures.get(name), override)

        def rect_for(image: QImage, uvs) -> QRectF:
            if not uvs or image.isNull():
                return QRectF(0, 0, max(1, image.width()), max(1, image.height()))
            us = [uv[0] for uv in uvs]
            vs = [uv[1] for uv in uvs]
            sx, sy = image.width() / 256.0, image.height() / 256.0
            return QRectF(min(us) * sx, min(vs) * sy,
                          max(1.0, (max(us) - min(us)) * sx),
                          max(1.0, (max(vs) - min(vs)) * sy))

        if texture.kind == "bmpanim":
            animation = family.animations.get(texture.name)
            if animation is None:
                return None
            images = [image_for(name) for name in animation.bitmap_names]
            frames = [(frame.frame_time, frame.frame_id, frame.texcoords_id)
                      for frame in animation.frames]
            groups = list(animation.texcoord_groups)
            return {"additive": additive, "frames": frames, "images": images,
                    "groups": groups, "anim_type": texture.anim_type or 0}
        image = image_for(texture.name)
        if image.isNull():
            return None
        return {"additive": additive, "image": image,
                "rect": rect_for(image, texture.outline_uvs)}

    def _particle_frame(self, look: dict) -> tuple[QImage, QRectF] | None:
        if "image" in look:
            return look["image"], look["rect"]
        frames = look["frames"]
        if not frames:
            return None
        frame, _direction = anim_state_at(frames, look["anim_type"],
                                          self._fx_time_ms)
        _duration, image_id, group_id = frames[frame]
        if not (0 <= image_id < len(look["images"])):
            return None
        image = look["images"][image_id]
        if image.isNull():
            return None
        uvs = look["groups"][group_id] if 0 <= group_id < len(look["groups"]) else ()
        if not uvs:
            return image, QRectF(0, 0, image.width(), image.height())
        us = [uv[0] for uv in uvs]
        vs = [uv[1] for uv in uvs]
        sx, sy = image.width() / 256.0, image.height() / 256.0
        return image, QRectF(min(us) * sx, min(vs) * sy,
                             max(1.0, (max(us) - min(us)) * sx),
                             max(1.0, (max(vs) - min(vs)) * sy))

    def _draw_fx_particles(self, painter, target, camera) -> None:
        """Camera-facing particle quads, far to near (ParticleSystem::Render)."""

        if not self._fx_particles:
            return
        scale = float(camera["scale"])
        drawn = []
        for sprite in self._fx_particles:
            emitters = self._fx_emitter_entries(sprite.vp)
            if not 0 <= sprite.emitter < len(emitters):
                continue
            stages = emitters[sprite.emitter][1]
            look = stages[min(sprite.stage, len(stages) - 1)] if stages else None
            if look is None:
                continue
            center = self._camera_vertex(sprite.position, camera)
            if not self._camera_point_is_projectable(center):
                continue
            drawn.append((center[2], sprite, look, center))
        drawn.sort(key=lambda entry: entry[0])
        painter.save()
        painter.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform, True)
        for _depth, sprite, look, center in drawn:
            frame = self._particle_frame(look)
            if frame is None:
                continue
            image, source = frame
            middle = self._project(center, target, camera)
            edge_point = (center[0] + sprite.size * 0.5 * scale,
                          center[1], center[2])
            edge = self._project(edge_point, target, camera)
            half = math.hypot(edge.x() - middle.x(), edge.y() - middle.y())
            if half < 0.3 or half > target.width() * 4:
                continue
            self._fx_pick_add(sprite.source, [
                QPointF(middle.x() + dx * half, middle.y() + dy * half)
                for dx, dy in ((-1, -1), (1, -1), (1, 1), (-1, 1))],
                _depth, hull=False)
            tint = sprite.tint
            if tint is not None and tuple(tint[:3]) != (255, 255, 255):
                key = (id(image), tuple(tint[:3]))
                tinted = self._fx_tinted_stage_cache.get(key)
                if tinted is None:
                    tinted = colorize_image(image, (*tint[:3], 255))
                    self._fx_tinted_stage_cache[key] = tinted
                image = tinted
            # Additive particles add full light (One/One): the engine drops the
            # tint alpha and the fade unless the trail controls ask for them.
            opacity = 1.0 if look["additive"] and not sprite.fade_additive else (
                sprite.alpha * ((tint[3] / 255.0) if tint else 1.0))
            painter.setOpacity(max(0.0, min(1.0, opacity)))
            painter.setCompositionMode(
                QPainter.CompositionMode.CompositionMode_Plus
                if look["additive"] else
                QPainter.CompositionMode.CompositionMode_SourceOver)
            painter.drawImage(
                QRectF(middle.x() - half, middle.y() - half, half * 2, half * 2),
                image, source)
        painter.restore()

    # -- external 3DS/BASE models ---------------------------------------------

    def _fx_external_for(self, item) -> AssetViewport | None:
        """Hidden renderer of the first loadable external model of an item.

        Like the engine, 3DS is tried before BASE and a model that cannot be
        loaded falls back to the item's VP.
        """

        for path in item.external:
            helper = self._fx_external_helper(path)
            if helper is not None:
                return helper
        if (item.vp or item.vp_zero_valid) and int(item.vp) not in self._fx_owner_by_vp:
            return self._fx_set_vp_helper(int(item.vp))
        return None

    def _fx_external_helper(self, path: str) -> AssetViewport | None:
        """Hidden renderer of one external 3DS/BASE model (cached, None = cannot load)."""

        if path not in self._fx_external_cache:
            helper = None
            loader = self._fx_external_loader
            if loader is None:
                # Not set yet (first frame): do not remember a failure that is not one.
                return None
            family = loader(path)
            if family is not None:
                helper = AssetViewport()
                helper.load_family(family, None)
                helper._fx_base_faces = [
                    (face, [tuple(vertex) for vertex in face.vertices])
                    for face in helper._faces if face.billboard_center is None]
                helper._fx_flat = str(family.base_path).casefold().endswith(".3ds")
                helper._fx_source_path = family.base_path
            self._fx_external_cache[path] = helper
        return self._fx_external_cache[path]

    def _fx_set_vp_helper(self, vp: int) -> AssetViewport | None:
        """Hidden renderer shared by the SET VP models the unit's family lacks.

        One renderer per set means one layer per tint/fade group instead of
        one per VP, which keeps the preview fast. None for a VP without mesh
        (emitter-only): its particles are drawn elsewhere.
        """

        source = self._fx_vp_source(vp)
        if source is None:
            return None
        family, owner = source
        key = f"set:{id(family)}"
        shared = self._fx_external_cache.get(key)
        if shared is None or owner not in shared._fx_owners:
            if shared is not None:
                shared.close()
            owners = {owner}
            for other in self._fx_required_vps:
                other_source = self._fx_vp_source(other)
                if other_source is not None and other_source[0] is family:
                    owners.add(other_source[1])
            shared = AssetViewport()
            shared.load_family(family, owners)
            shared._fx_owners = owners
            shared._fx_flat = False
            shared._fx_base_faces = []
            shared._fx_owner_faces = {}
            # Billboards are the model viewer's own particle burst: the
            # preview simulates the emitters itself (_draw_fx_particles).
            for face in shared._faces:
                if face.billboard_center is not None:
                    continue
                shared._fx_owner_faces.setdefault(face.owner, []).append(
                    (face, [tuple(vertex) for vertex in face.vertices]))
            self._fx_external_cache[key] = shared
        return shared if owner in shared._fx_owner_faces else None

    def _fx_helper_faces(self, helper, item) -> list:
        """(face, vertices) of the model an item draws from a hidden renderer."""

        by_owner = getattr(helper, "_fx_owner_faces", None)
        if by_owner is None:
            return helper._fx_base_faces
        source = (self._fx_vp_source(int(item.vp))
                  if item.vp or item.vp_zero_valid else None)
        return by_owner.get(source[1], ()) if source is not None else ()

    def _draw_fx_external(self, painter, target, camera, helper, items, *,
                          opacity: float = 1.0, rgb=None,
                          additive: bool = False, glow=None) -> None:
        """Render external-model instances with their own family palette.

        ``rgb`` colorizes the layer and ``opacity`` fades it; ``additive``
        adds it to the scene instead of covering it (tracer glow).
        """

        helper._faces = [
            ViewFace(vertices=[_transform(item, vertex) for vertex in vertices],
                     uvs=face.uvs, material=face.material, shade=face.shade,
                     poly_id=face.poly_id, animated=face.animated,
                     mapped=face.mapped, primary=False, owner=face.owner,
                     block_index=face.block_index)
            for item in items
            for face, vertices in self._fx_helper_faces(helper, item)]
        # The hidden renderer has no animation timer. The unit's own BASE
        # follows the toolbar (Play / Speed) like a SET unit; every other model
        # follows the preview clock like the effects.
        family, own = helper._family_ref, self._family_ref
        follows_toolbar = (
            any(item.kind == "unit" for item in items)
            and family is not None and own is not None
            and family.base_path == own.base_path
            and len(helper._materials) == len(self._materials))
        # A unit taken from another family (the firing unit of a loose-BASE weapon in
        # Fire Area) cannot copy the toolbar states: its materials are numbered
        # differently. It samples its own frames at the toolbar clock instead.
        toolbar_clock_materials = {
            face.material for item in items if item.kind == "unit"
            for face, _vertices in self._fx_helper_faces(helper, item)}
        for material_id, material in enumerate(helper._materials):
            if not material.anim_frames:
                continue
            if follows_toolbar and material_id in self._anim_states:
                helper._anim_states[material_id] = self._anim_states[material_id]
            elif material_id in toolbar_clock_materials:
                helper._anim_states[material_id] = anim_state_at(
                    material.anim_frames, material.anim_type, self._anim_clock_ms)
            else:
                helper._anim_states[material_id] = anim_state_at(
                    material.anim_frames, material.anim_type, self._fx_time_ms)
        if (getattr(helper, "_fx_flat", False) and self._gpu_canvas is not None
                and painter.device() is self._gpu_canvas):
            painter.save()
            painter.setOpacity(max(0.0, min(1.0, opacity)))
            if additive:
                painter.setCompositionMode(QPainter.CompositionMode.CompositionMode_Plus)
            self._paint_flat_faces(painter, target, camera, helper._faces,
                                   shaded=items[0].kind != "tracer", rgb=rgb,
                                   glow=glow)
            painter.restore()
            return
        if not getattr(helper, "_fx_flat", False) and self._draw_fx_gpu_layer(
                painter, target, camera, helper, opacity, rgb, additive, glow):
            return
        width = max(1, int(round(target.width())))
        height = max(1, int(round(target.height())))
        layer = QImage(width, height, QImage.Format.Format_RGBA8888)
        layer.fill(Qt.GlobalColor.transparent)
        layer_painter = QPainter(layer)
        glow_items = []
        try:
            if getattr(helper, "_fx_flat", False):
                # 3DS meshes carry no texture: the textured pass would draw
                # nothing, so they are filled with plain white and tinted.
                self._paint_flat_faces(
                    layer_painter, QRectF(0, 0, width, height), camera,
                    helper._faces, shaded=items[0].kind != "tracer",
                    glow=glow)
            else:
                helper._render_scene(
                    layer_painter, QRectF(0, 0, width, height), None,
                    clean=True, camera=camera,
                    allow_transparent_background=True,
                    additive_capture=glow_items, allow_buff_glow=False)
        finally:
            layer_painter.end()
        if not getattr(helper, "_fx_flat", False):
            self._last_effective_renderer = helper._last_effective_renderer
        if rgb is not None:
            layer = colorize_image(layer, (*rgb, 255))
        if glow is not None:
            from studio.rendering.asset_viewport_paint import _glow_image
            layer = _glow_image(layer, glow)
        painter.save()
        painter.setOpacity(max(0.0, min(1.0, opacity)))
        if additive:
            painter.setCompositionMode(QPainter.CompositionMode.CompositionMode_Plus)
        painter.drawImage(target, layer)
        painter.restore()
        self._draw_fx_glow(painter, glow_items, opacity, rgb, target.topLeft())

    def _draw_fx_glow(self, painter, glow, opacity, rgb, offset=None) -> None:
        """Composite a layer's flat-TRACY pieces straight onto the scene.

        A transparent layer cannot carry additive light: drawn into it and
        then composited, the dark texels would cover the scene.
        """
        if rgb is not None:
            def tinted(image):
                key = (id(image), tuple(rgb))
                colored = self._fx_tinted_stage_cache.get(key)
                if colored is None:
                    colored = colorize_image(image, (*rgb, 255))
                    self._fx_tinted_stage_cache[key] = colored
                return colored
            glow = [(cover, [(tinted(image), transform, polygon)
                             for image, transform, polygon in pieces])
                    for cover, pieces in glow]
        self._draw_additive_pieces(painter, glow, opacity=opacity, offset=offset)

    def _paint_flat_faces(self, painter, target, camera, faces, *,
                          shaded: bool, rgb=None, glow=None) -> None:
        """Fill untextured faces far to near; ``shaded`` darkens grazing faces.

        Both sides are drawn, like the engine does for its beam meshes.
        """

        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        painter.setPen(Qt.PenStyle.NoPen)
        drawn = []
        for face in faces:
            points = [self._camera_vertex(vertex, camera)
                      for vertex in face.vertices]
            if len(points) < 3 or not all(
                    self._camera_point_is_projectable(point) for point in points):
                continue
            depth = sum(point[2] for point in points) / len(points)
            level = 255
            if shaded:
                ax, ay = points[1][0] - points[0][0], points[1][1] - points[0][1]
                bx, by = points[2][0] - points[0][0], points[2][1] - points[0][1]
                az, bz = points[1][2] - points[0][2], points[2][2] - points[0][2]
                normal = (ay * bz - az * by, az * bx - ax * bz, ax * by - ay * bx)
                length = math.sqrt(sum(value * value for value in normal)) or 1.0
                level = int(255 * (0.55 + 0.45 * abs(normal[2]) / length))
            drawn.append((depth, level, points))
        for _depth, level, points in sorted(drawn, key=lambda entry: entry[0]):
            color = (level, level, level) if rgb is None else tuple(
                int(level * component / 255) for component in rgb)
            if glow is not None:
                color = tuple(
                    int(min(255, round(value * factor)))
                    for value, factor in zip(color, glow))
            painter.setBrush(QColor(*color))
            painter.drawPolygon(QPolygonF(
                [self._project(point, target, camera) for point in points]))

    @staticmethod
    def _fx_item_look(item):
        """(tint rgb or None, opacity, shared opacity step) of one item."""

        tinted = item.tint is not None and tuple(item.tint) != (255, 255, 255, 255)
        opacity = item.alpha * ((item.tint[3] / 255.0) if item.tint else 1.0)
        rgb = tuple(item.tint[:3]) if tinted else None
        step = max(0, min(_ALPHA_STEPS, round(opacity * _ALPHA_STEPS)))
        return tinted, rgb, opacity, step

    def _fx_material_ids(self, templates) -> set[int]:
        return {face.material for faces in templates.values()
                for face, _vertices in faces}

    # -- painting -------------------------------------------------------------

    def _paint_fx_viewport(self, painter: QPainter) -> None:
        """The FX scene with the palette flash on top."""

        if self._fx_palette is None:
            self._paint_shaken_scene(painter)
            return
        canvas = getattr(self, "_gpu_canvas", None)
        if canvas is not None and painter.device() is canvas:
            self._paint_shaken_scene(painter)
            self._fx_apply_gpu_palette(painter, canvas)
            return
        image = QImage(self.size(), QImage.Format.Format_RGBA8888)
        image.fill(QColor(24, 26, 32))
        layer = QPainter(image)
        try:
            self._paint_shaken_scene(layer)
        finally:
            layer.end()
        painter.drawImage(0, 0, apply_palette(image, *self._fx_palette))

    def _fx_apply_gpu_palette(self, painter: QPainter, canvas) -> None:
        """Apply PAL colors on the GPU without downloading the frame."""
        from OpenGL import GL as gl
        from OpenGL.GL.shaders import compileProgram, compileShader

        painter.beginNativePainting()
        try:
            resources = getattr(self, "_fx_palette_gpu", None)
            if resources is None:
                vertex = """#version 330 core
                out vec2 uv;
                void main() {
                    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
                    uv = p;
                    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
                }"""
                fragment = """#version 330 core
                in vec2 uv;
                uniform sampler2D scene;
                uniform vec3 normColor;
                uniform vec3 invColor;
                out vec4 color;
                void main() {
                    vec3 c = texture(scene, uv).rgb;
                    color = vec4(clamp(c * normColor + (1.0 - c) * invColor,
                                       0.0, 1.0), 1.0);
                }"""
                program = compileProgram(compileShader(vertex, gl.GL_VERTEX_SHADER),
                                         compileShader(fragment, gl.GL_FRAGMENT_SHADER))
                resources = (program, int(gl.glGenTextures(1)), int(gl.glGenVertexArrays(1)))
                self._fx_palette_gpu = resources
            program, texture, vao = resources
            ratio = canvas.devicePixelRatioF()
            width, height = round(canvas.width() * ratio), round(canvas.height() * ratio)
            gl.glBindFramebuffer(gl.GL_FRAMEBUFFER, canvas.defaultFramebufferObject())
            gl.glActiveTexture(gl.GL_TEXTURE0)
            gl.glBindTexture(gl.GL_TEXTURE_2D, texture)
            gl.glTexParameteri(gl.GL_TEXTURE_2D, gl.GL_TEXTURE_MIN_FILTER, gl.GL_NEAREST)
            gl.glTexParameteri(gl.GL_TEXTURE_2D, gl.GL_TEXTURE_MAG_FILTER, gl.GL_NEAREST)
            if getattr(self, "_fx_palette_gpu_size", None) != (width, height):
                gl.glCopyTexImage2D(gl.GL_TEXTURE_2D, 0, gl.GL_RGBA8, 0, 0, width, height, 0)
                self._fx_palette_gpu_size = (width, height)
            else:
                gl.glCopyTexSubImage2D(gl.GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height)
            gl.glViewport(0, 0, width, height)
            for capability in (gl.GL_BLEND, gl.GL_DEPTH_TEST, gl.GL_STENCIL_TEST, gl.GL_SCISSOR_TEST):
                gl.glDisable(capability)
            gl.glColorMask(True, True, True, True)
            gl.glUseProgram(program)
            gl.glUniform1i(gl.glGetUniformLocation(program, "scene"), 0)
            norm, inv = self._fx_palette
            gl.glUniform3f(gl.glGetUniformLocation(program, "normColor"), *norm)
            gl.glUniform3f(gl.glGetUniformLocation(program, "invColor"), *inv)
            gl.glBindVertexArray(vao)
            gl.glDrawArrays(gl.GL_TRIANGLES, 0, 3)
            gl.glBindVertexArray(0)
            gl.glUseProgram(0)
            gl.glBindTexture(gl.GL_TEXTURE_2D, 0)
        finally:
            painter.endNativePainting()

    def _cleanup_gpu(self):
        resources = getattr(self, "_fx_palette_gpu", None)
        if resources is not None:
            from OpenGL import GL as gl
            program, texture, vao = resources
            gl.glDeleteProgram(program)
            gl.glDeleteTextures([texture])
            gl.glDeleteVertexArrays(1, [vao])
            self._fx_palette_gpu = None
            self._fx_palette_gpu_size = None
        super()._cleanup_gpu()

    def _paint_shaken_scene(self, painter: QPainter) -> None:
        """The FX scene turned like the engine turns the camera for shk_* effects.

        A small camera turn moves the picture sideways (Y), up and down (X) or
        rolls it (Z), so the whole view shakes: terrain, models and decals.
        """

        turn_x, turn_y, turn_z = self._fx_shake
        self._fx_pick_inverse = QTransform()
        if not (turn_x or turn_y or turn_z):
            self._paint_fx_scene(painter)
            return
        rect = QRectF(self.rect())
        focal = min(rect.width(), rect.height()) * 1.5 * self._zoom
        # Same turn as the painter below, so clicks land on the shaken picture.
        shake = QTransform()
        shake.translate(rect.center().x(), rect.center().y())
        shake.rotate(math.degrees(turn_z))
        shake.translate(turn_y * focal, turn_x * focal)
        shake.translate(-rect.center().x(), -rect.center().y())
        self._fx_pick_inverse = shake.inverted()[0]
        painter.fillRect(rect, QColor(24, 26, 32))
        painter.save()
        painter.translate(rect.center())
        painter.rotate(math.degrees(turn_z))
        painter.translate(turn_y * focal, turn_x * focal)
        painter.translate(-rect.center())
        try:
            self._paint_fx_scene(painter)
        finally:
            painter.restore()

    def _paint_fx_scene(self, painter: QPainter) -> None:
        target = QRectF(self.rect())
        camera = self._camera_state()
        saved_faces = self._faces
        saved_anim = dict(self._anim_states)
        templates = self._fx_templates()
        self._fx_pick_shapes = {}
        pick_boxes: dict[int, tuple] = {}
        fx_owners = set(templates)
        # The unit can also be an effect template (vp_normal phase items), so
        # it is chosen by owner; effect-only owners are never drawn in place.
        unit_owners = self._fx_unit_owners
        unit_faces = [
            face for face in saved_faces
            if face.billboard_center is None
            and (face.owner in unit_owners if unit_owners
                else face.owner not in fx_owners)
        ] if self._fx_show_unit and self._collision_show_model else []
        items = self._fx_items
        angle = self.turn_angle()
        if angle:
            unit_faces = turned_faces(unit_faces, angle)
            items = _turned_unit_items(items, angle)

        main_faces: list[ViewFace] = []
        layers: dict[tuple, list[ViewFace]] = {}
        unit_layer_keys: set[tuple] = set()
        unit_external_keys: set[tuple] = set()
        markers = []
        decals = []
        craters = []
        smokes = []
        # External models are grouped by tint, fade and blending so each group
        # is one layer: (helper id, rgb, opacity step, additive) -> items.
        externals: dict[tuple, tuple[AssetViewport, list]] = {}
        tracer_marked = False
        for item in items:
            if item.kind == "ground_decal":
                decals.append(item)
                from entity_designer.destruction_fx import PROFILE_DECAL_SOURCE
                from entity_designer.fx_visuals import DECAL_INDEX
                source = DECAL_INDEX if item.source == PROFILE_DECAL_SOURCE else item.source
                self._fx_pick_add(
                    source, [self._fx_project(corner, target, camera)
                             for corner in self._decal_corners(item)],
                    self._fx_depth(item.position, camera), list_source=(source == DECAL_INDEX))
                continue
            if item.kind == "crater":
                craters.append(item)
                reach = crater_preview.reach(crater_preview.Shape(*item.position, *item.scale))
                x, y, z = item.position
                self._fx_pick_add(
                    item.source, [self._fx_project(corner, target, camera) for corner in (
                        (x - reach, y, z - reach), (x + reach, y, z - reach),
                        (x + reach, y, z + reach), (x - reach, y, z + reach))],
                    self._fx_depth(item.position, camera))
                continue
            if item.kind == "decal_smoke":
                smokes.append(item)
                continue
            helper = self._fx_external_for(item)
            if helper is not None:
                _tinted, rgb, _opacity, step = self._fx_item_look(item)
                if step:
                    self._fx_pick_box(item, self._fx_helper_faces(helper, item),
                                      pick_boxes, target, camera)
                    key = (id(helper), rgb, step, item.additive)
                    externals.setdefault(key, (helper, []))[1].append(item)
                    if item.kind == "unit":
                        unit_external_keys.add(key)
                continue
            if item.kind == "tracer":
                # One marker is enough when the tracer mesh cannot be loaded.
                if not tracer_marked and not item.additive:
                    markers.append(item)
                    tracer_marked = True
                continue
            faces = self._fx_item_faces(item, templates)
            if not faces:
                # A VP found in the SET but without faces is either drawn by
                # its particle emitters or is an intentionally empty model
                # (DUMMY). Only VPs missing from the SET get a marker.
                if ((not item.vp and not item.vp_zero_valid)
                        or self._fx_vp_source(int(item.vp)) is None):
                    markers.append(item)
                continue
            tinted, rgb, opacity, step = self._fx_item_look(item)
            if step or (not tinted and opacity >= 0.999):
                owner = self._fx_owner_by_vp.get(int(item.vp))
                self._fx_pick_box(item, templates.get(owner, ()), pick_boxes, target, camera)
            if not tinted and opacity >= 0.999:
                main_faces.extend(faces)
                continue
            if step == 0:
                continue
            key = (step, rgb)
            layers.setdefault(key, []).extend(faces)
            if unit_owners and any(face.owner in unit_owners for face in faces):
                unit_layer_keys.add(key)

        # The toolbar controls unit VANM textures independently of the FX clock.
        # Effect textures still follow scene playback and timeline scrubbing.
        animated_unit_owners = set(unit_owners)
        animated_unit_owners.update(
            self._fx_owner_by_vp.get(int(item.vp))
            for item in self._fx_items
            if item.kind == "unit" and (item.vp or item.vp_zero_valid))
        unit_materials = {face.material for face in saved_faces
                          if face.owner in animated_unit_owners}
        for material_id in self._fx_material_ids(templates) - unit_materials:
            material = self._materials[material_id]
            if material.anim_frames:
                self._anim_states[material_id] = anim_state_at(
                    material.anim_frames, material.anim_type, self._fx_time_ms)

        buff_glow = self._buff_glow_multiplier()
        textured = self._mode == "textured"
        try:
            self._faces = unit_faces + main_faces
            if not textured:
                for faces in layers.values():
                    self._faces.extend(faces)
            # Empty FX phases still need the ground; the shared renderer
            # returns before drawing guides when no faces remain.
            if not self._faces:
                self._last_effective_renderer = "not_rendered"
                painter.fillRect(target, QColor(24, 26, 32))
                if self._show_grid:
                    self._draw_grid(painter, target, camera)
            else:
                AssetViewport._paint_viewport(self, painter)
            # Decals on a crater are painted on the dug ground itself, like the
            # engine's decal shader does; the others stay flat on the plane.
            on_craters = self._draw_fx_craters(painter, target, camera, craters, decals)
            self._draw_fx_decals(painter, target, camera,
                                 [item for item in decals if id(item) not in on_craters])
            for external_key, (helper, helper_items) in sorted(
                    externals.items(), key=lambda entry: (entry[0][3], entry[0][2])):
                _helper_id, rgb, step, additive = external_key
                _tinted, rgb, _opacity, step = self._fx_item_look(helper_items[0])
                self._draw_fx_external(
                    painter, target, camera, helper, helper_items,
                    opacity=step / _ALPHA_STEPS, rgb=rgb, additive=additive,
                    glow=(buff_glow if external_key in unit_external_keys
                          else None))
            if textured:
                for (step, rgb), faces in sorted(
                        layers.items(), key=lambda entry: entry[0][0]):
                    self._faces = faces
                    self._draw_fx_layer(
                        painter, target, camera, step / _ALPHA_STEPS, rgb,
                        glow=(buff_glow if (step, rgb) in unit_layer_keys
                              else None))
        finally:
            self._faces = saved_faces
            self._anim_states = saved_anim
        self._draw_fx_smoke(painter, target, camera, smokes)
        self._draw_fx_particles(painter, target, camera)
        self._draw_fx_markers(painter, target, camera, markers)
        self._draw_fx_damage(painter, target, camera)
        self._draw_fx_pick_outline(painter)
        # Fire Area tab: its volume is drawn over the unit and the shot.
        self._draw_fire_area_overlay(painter)
        unit_points = [vertex for face in unit_faces for vertex in face.vertices]
        self._draw_buff_status(painter, target, unit_points)

    def _draw_fx_layer(self, painter, target, camera, opacity, rgb,
                       glow=None) -> None:
        if self._draw_fx_gpu_layer(
                painter, target, camera, self, opacity, rgb, False, glow):
            return
        width = max(1, int(round(target.width())))
        height = max(1, int(round(target.height())))
        layer = QImage(width, height, QImage.Format.Format_RGBA8888)
        layer.fill(Qt.GlobalColor.transparent)
        layer_painter = QPainter(layer)
        glow_items = []
        try:
            self._render_scene(
                layer_painter, QRectF(0, 0, width, height), None, clean=True,
                camera=camera, allow_transparent_background=True,
                additive_capture=glow_items, allow_buff_glow=False)
        finally:
            layer_painter.end()
        if rgb is not None:
            layer = colorize_image(layer, (*rgb, 255))
        if glow is not None:
            from studio.rendering.asset_viewport_paint import _glow_image
            layer = _glow_image(layer, glow)
        painter.save()
        painter.setOpacity(max(0.0, min(1.0, opacity)))
        painter.drawImage(target, layer)
        painter.restore()
        self._draw_fx_glow(painter, glow_items, opacity, rgb, target.topLeft())

    def _draw_fx_gpu_layer(self, painter, target, camera, renderer, opacity,
                           rgb, additive, glow=None):
        """Draw an FX layer on the active GPU canvas, or use the software path."""
        canvas = getattr(self, "_gpu_canvas", None)
        if canvas is None or painter.device() is not canvas:
            return False
        pieces = []
        glow_items = []
        renderer._render_scene(painter, target, None, clean=True, camera=camera,
                               allow_transparent_background=True, geometry_capture=pieces,
                               additive_capture=glow_items, allow_buff_glow=False)
        if not renderer._draw_gpu_indexed(
                painter, target, pieces, camera, canvas=canvas, renderer_owner=self,
                tint=rgb, opacity=opacity, additive=additive, glow=glow):
            return False
        renderer._last_effective_renderer = "retail_indexed_gpu"
        self._draw_fx_glow(painter, glow_items, opacity, rgb)
        return True

    def _fx_project(self, point, target, camera) -> QPointF | None:
        camera_point = self._camera_vertex(point, camera)
        if not self._camera_point_is_projectable(camera_point):
            return None
        return self._project(camera_point, target, camera)

    # -- click picking of effects -------------------------------------------------------

    def _fx_pick_add(self, source, points, depth: float = 0.0, *, hull: bool = True,
                     list_source: bool = False) -> None:
        """Remember the screen shape of effect ``source`` for clicks and the white outline.

        The unit (source -1) and shapes with no visible point are not pickable.
        """

        if source is None or (int(source) < 0 and not list_source):
            return
        points = [point for point in points if point is not None]
        if not points:
            return
        polygon = QPolygonF(_screen_hull(points) if hull else points)
        self._fx_pick_shapes.setdefault(int(source), []).append((polygon, depth))

    def _fx_pick_box(self, item, pairs, cache, target, camera) -> None:
        """Pickable hull of a model item: its local bounding box, placed like the model."""

        if int(item.source) < 0:
            return
        for _face, vertices in pairs:
            world = [_transform(item, vertex) for vertex in vertices]
            self._fx_pick_add(
                item.source,
                [self._fx_project(vertex, target, camera) for vertex in world],
                self._fx_depth(item.position, camera))

    def _fx_depth(self, position, camera) -> float:
        return float(self._camera_vertex(position, camera)[2])

    def fx_pick_at(self, position) -> int | None:
        """Effect under a click: the smallest shape wins, so particles beat the model behind."""

        point = self._fx_pick_inverse.map(QPointF(position))
        best = None
        for source, shapes in self._fx_pick_shapes.items():
            for polygon, depth in shapes:
                rect = polygon.boundingRect()
                inside = polygon.containsPoint(point, Qt.FillRule.OddEvenFill)
                if not inside:
                    # A tiny sprite is hard to hit: it gets a small click margin.
                    center = rect.center()
                    if (max(rect.width(), rect.height()) > _PICK_TINY
                            or math.hypot(point.x() - center.x(),
                                          point.y() - center.y()) > _PICK_MARGIN):
                        continue
                key = (not inside, max(rect.width() * rect.height(), 1.0), -depth)
                if best is None or key < best[0]:
                    best = (key, source)
        return best[1] if best else None

    def _draw_fx_pick_outline(self, painter) -> None:
        """White border around the selected effect (a dark rim keeps it visible on light FX)."""

        shapes = (self._fx_pick_shapes.get(self._fx_highlight)
                  if self._fx_highlight is not None else None)
        if not shapes:
            return
        polygons = [polygon for polygon, _depth in shapes]
        if len(polygons) > _PICK_OUTLINE_MAX:
            polygons = [QPolygonF(_screen_hull(
                [point for polygon in polygons for point in polygon]))]
        painter.save()
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        painter.setBrush(Qt.BrushStyle.NoBrush)
        for width, color in ((4.0, QColor(0, 0, 0, 150)), (2.0, QColor(255, 255, 255))):
            painter.setPen(QPen(color, width, Qt.PenStyle.SolidLine,
                                Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
            for polygon in polygons:
                painter.drawPolygon(polygon)
        painter.restore()

    def _decal_image(self, texture: str, edge_fade: float = 0.0) -> QImage | None:
        """Decal texture with its radial edge fade baked in (None = not loadable).

        An empty ``texture`` is the engine's procedural dark disc.
        """

        key = (texture, round(max(0.0, min(10.0, edge_fade)), 3))
        if key in self._fx_decal_cache:
            return self._fx_decal_cache[key]
        image = None
        root = self._fx_data_root
        if not texture:
            image = _procedural_decal()
        elif root is not None:
            relative = texture.replace("\\", "/")
            if relative.casefold().startswith("data/"):
                relative = relative[5:]
            candidate = find_existing_path(root, relative) or root / relative
            if candidate.is_file():
                loaded = QImage(str(candidate))
                image = None if loaded.isNull() else loaded.convertToFormat(
                    QImage.Format.Format_RGBA8888)
        if image is not None:
            image = _bake_edge_fade(image, key[1]).convertToFormat(
                QImage.Format.Format_ARGB32_Premultiplied)
        self._fx_decal_cache[key] = image
        return image

    def _decal_look(self, item):
        """(image with tint applied or None, opacity) of a decal item."""

        tint = item.tint or (255, 255, 255, 255)
        opacity = item.alpha * tint[3] / 255.0
        image = self._decal_image(item.texture, item.decal_edge_fade)
        if image is not None and tuple(tint[:3]) != (255, 255, 255):
            key = (id(image), tuple(tint[:3]))
            tinted = self._fx_tinted_stage_cache.get(key)
            if tinted is None:
                tinted = colorize_image(image, (*tint[:3], 255))
                self._fx_tinted_stage_cache[key] = tinted
            image = tinted
        return image, opacity

    @staticmethod
    def _decal_corners(item):
        """World corners of a decal on its ground plane."""

        half_x = item.decal_size[0] * 0.5
        half_z = item.decal_size[1] * 0.5
        return [_transform(item, corner) for corner in
                ((-half_x, 0.0, -half_z), (half_x, 0.0, -half_z),
                 (half_x, 0.0, half_z), (-half_x, 0.0, half_z))]

    # Dug ground: cells per side of the drawn grid and pixels of its texture.
    CRATER_CELLS = 40
    CRATER_TEXTURE = 512
    # Depth below the ground where the lip of the opening ends (world units).
    CRATER_LIP = 2.0
    # A sunny slope lights the terrain by (light - 1) of its colour; drawn as white over
    # the preview, that is this share of it for a typical terrain colour (55 of 255).
    CRATER_SUN = 55.0 / 200.0

    def _draw_fx_craters(self, painter, target, camera, craters, decals) -> set[int]:
        """Weapon craters: the ground dug with the engine's shape and shading.

        The dug square is one texture seen from above (engine shading, decals
        on it) drawn on a grid lowered by the crater: each cell maps its part of
        the texture, so a decal follows the dug ground exactly like the
        engine's projected decal. Returns the ids of the decals it painted.
        """

        if not craters or _np is None:
            return set()
        shapes = [crater_preview.Shape(*item.position, *item.scale) for item in craters]
        low_x = min(shape.x - crater_preview.reach(shape) for shape in shapes)
        high_x = max(shape.x + crater_preview.reach(shape) for shape in shapes)
        low_z = min(shape.z - crater_preview.reach(shape) for shape in shapes)
        high_z = max(shape.z + crater_preview.reach(shape) for shape in shapes)
        side = max(high_x - low_x, high_z - low_z, 1.0)
        centre_x, centre_z = (low_x + high_x) * 0.5, (low_z + high_z) * 0.5
        low_x, low_z = centre_x - side * 0.5, centre_z - side * 0.5
        high_x, high_z = low_x + side, low_z + side
        ground_y = shapes[0].y

        def inside(item):
            x, _y, z = item.position
            return low_x <= x <= low_x + side and low_z <= z <= low_z + side

        covered = [item for item in decals if inside(item)]
        # A decal wider than the crater goes on over the flat ground around it, like
        # the engine's projected decal: the dug square grows to hold the whole decal.
        for item in covered:
            half = 0.5 * math.hypot(*item.decal_size)
            low_x, high_x = min(low_x, item.position[0] - half), max(high_x, item.position[0] + half)
            low_z, high_z = min(low_z, item.position[2] - half), max(high_z, item.position[2] + half)
        side = max(high_x - low_x, high_z - low_z, 1.0)
        centre_x, centre_z = (low_x + high_x) * 0.5, (low_z + high_z) * 0.5
        low_x, low_z = centre_x - side * 0.5, centre_z - side * 0.5
        key = (tuple(shapes), tuple(
            (item.texture, item.position, item.decal_size, tuple(map(tuple, item.rotation)),
             round(item.alpha, 2), item.tint, item.decal_edge_fade) for item in covered))
        if self._fx_crater_cache is None or self._fx_crater_cache[0] != key:
            self._fx_crater_cache = (key, *self._crater_patch(
                shapes, low_x, low_z, side, ground_y, covered))
        _key, texture, heights, empty, opening, raised = self._fx_crater_cache

        # Drawing the cells is the slow part (one transform each): a frame with
        # the same craters, decals and camera shows the layer of the last one.
        pan = camera.get("pan")
        view_key = (key, camera.get("yaw"), camera.get("pitch"), camera.get("zoom"),
                    (pan.x(), pan.y()) if pan is not None else None,
                    tuple(camera.get("center") or ()), camera.get("scale"),
                    target.left(), target.top(), target.width(), target.height())
        if self._fx_crater_layer is not None and self._fx_crater_layer[0] == view_key:
            painter.drawImage(QPointF(target.left(), target.top()), self._fx_crater_layer[1])
            return {id(item) for item in covered}

        cells = self.CRATER_CELLS
        step = side / cells
        pixels = self.CRATER_TEXTURE / cells
        width = max(1, int(math.ceil(target.width())))
        height = max(1, int(math.ceil(target.height())))
        base = QTransform.fromTranslate(-target.left(), -target.top())

        def draw(image, grid, chosen):
            """A layer with the chosen cells of `image`, on a grid of heights.

            Each cell replaces what it covers: overlapping edges then never
            add up their transparency.
            """

            quads = []
            for i in range(cells):
                for k in range(cells):
                    if not chosen[k, i]:
                        continue
                    world = [(low_x + (i + a) * step, grid[k + b, i + a], low_z + (k + b) * step)
                             for a, b in ((0, 0), (1, 0), (1, 1), (0, 1))]
                    camera_points = [self._camera_vertex(point, camera) for point in world]
                    if not all(self._camera_point_is_projectable(point) for point in camera_points):
                        continue
                    screen = [self._project(point, target, camera) for point in camera_points]
                    # Order of a height field seen from above: by the cell's place on
                    # the flat ground, far to near (its dug depth would mix the walls).
                    flat = self._camera_vertex(
                        (low_x + (i + 0.5) * step, ground_y, low_z + (k + 0.5) * step), camera)
                    quads.append((flat[2], i, k, screen))
            quads.sort(key=lambda entry: entry[0])     # Far cells first.
            layer_image = QImage(width, height, QImage.Format.Format_ARGB32_Premultiplied)
            layer_image.fill(Qt.GlobalColor.transparent)
            layer = QPainter(layer_image)
            layer.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform, True)
            layer.setCompositionMode(QPainter.CompositionMode.CompositionMode_Source)
            for _depth, i, k, screen in quads:
                source = QRectF(i * pixels, k * pixels, pixels, pixels)
                corners = [source.topLeft(), source.topRight(), source.bottomRight(), source.bottomLeft()]
                transform = QTransform()
                # Half a pixel wider on screen, so neighbours leave no seam; the
                # texture side stays exact, so the mapping never runs to infinity.
                wide = _grown(screen, 0.5)
                if _convex(wide) and QTransform.quadToQuad(QPolygonF(corners), QPolygonF(wide), transform):
                    layer.setTransform(transform * base)
                    layer.drawImage(source, image, source)
                    continue
                # A cell seen edge-on folds over itself on screen: two triangles,
                # each mapped exactly and cut to its own shape.
                for a, b, c in ((0, 1, 2), (0, 2, 3)):
                    affine = _affine((corners[a], corners[b], corners[c]), (screen[a], screen[b], screen[c]))
                    if affine is None:
                        continue
                    layer.setTransform(affine * base)
                    path = QPainterPath()
                    path.addPolygon(QPolygonF([corners[a], corners[b], corners[c]]))
                    path.closeSubpath()
                    layer.save()
                    layer.setClipPath(path)
                    layer.drawImage(source, image, source)
                    layer.restore()
            layer.end()
            return layer_image

        drop = heights - ground_y           # World Y points down: positive = dug.
        corners_low = _np.maximum.reduce([drop[:-1, :-1], drop[1:, :-1], drop[:-1, 1:], drop[1:, 1:]])
        corners_high = _np.minimum.reduce([drop[:-1, :-1], drop[1:, :-1], drop[:-1, 1:], drop[1:, 1:]])
        if not self._crater_seen_from_above(camera, ground_y):
            # From under the ground (the game never shows this): the whole bowl.
            layer_image = draw(texture, heights, ~empty)
        else:
            # The preview ground plane is see-through, the game's ground is not:
            # what is dug below the ground shows only through the crater's
            # opening. So the dug part is cut with the outline of the opening as
            # it lies on the ground (a smooth line, whatever the cells are),
            # and what stands at ground level or above goes over it, uncut.
            flat = _np.full_like(heights, ground_y)
            dug = corners_low > 0.0
            layer_image = draw(texture, heights, dug & ~empty)
            through = draw(opening, flat, dug)
            over = draw(raised, heights, (corners_high < self.CRATER_LIP) & ~empty)
            layer = QPainter(layer_image)
            layer.setCompositionMode(QPainter.CompositionMode.CompositionMode_DestinationIn)
            layer.drawImage(0, 0, through)
            # Plus: the dug share and the raised share are complementary, they sum to one copy.
            layer.setCompositionMode(QPainter.CompositionMode.CompositionMode_Plus)
            layer.drawImage(0, 0, over)
            layer.end()
        self._fx_crater_layer = (view_key, layer_image)
        painter.drawImage(QPointF(target.left(), target.top()), layer_image)
        return {id(item) for item in covered}

    @staticmethod
    def _crater_seen_from_above(camera, ground_y) -> bool:
        """Whether the eye is above the ground the craters were dug in."""

        if not all(key in camera for key in ("center", "scale", "yaw", "pitch")) or not camera["scale"]:
            return True
        # The eye in world space: camera space (0, 0, 4) taken back through _camera_vertex.
        pitch = math.radians(camera["pitch"])
        eye_y = -(4.0 * math.sin(pitch)) / camera["scale"] + camera["center"][1]
        return eye_y < ground_y

    def _crater_ground(self, light):
        """Premultiplied RGBA of the dug ground for the engine's light (1 = unchanged).

        The engine's crater only changes the light of the terrain under it, and
        Studio has no terrain: only that change is drawn (darker = black, sunnier
        = white), so untouched ground stays clear instead of showing a disc.
        """

        darker = _np.clip(1.0 - light, 0.0, 1.0)
        sunnier = _np.clip(light - 1.0, 0.0, 1.0) * self.CRATER_SUN
        rgba = _np.empty((*light.shape, 4), _np.uint8)
        rgba[..., :3] = (sunnier * 255.0).astype(_np.uint8)[..., None]
        rgba[..., 3] = (_np.maximum(darker, sunnier) * 255.0).astype(_np.uint8)
        return rgba

    def _crater_patch(self, shapes, low_x, low_z, side, ground_y, decals):
        """What the dug square is drawn with.

        (texture seen from above, heights of the grid points, cells with nothing
        to draw, the opening of the craters as a mask, the texture without what
        lies inside the opening).
        """

        size = self.CRATER_TEXTURE
        cells = self.CRATER_CELLS
        centres = (_np.arange(size) + 0.5) / size * side
        xs, zs = _np.meshgrid(low_x + centres, low_z + centres)   # rows = z
        # The engine's smooth shape: a rounded bowl, whatever the size of the crater.
        drop, slope_x, slope_z, deepest = crater_preview.sample(shapes, xs, zs)
        rgba = self._crater_ground(crater_preview.shade(drop, slope_x, slope_z, deepest))
        texture = QImage(rgba.tobytes(), size, size, size * 4,
                         QImage.Format.Format_RGBA8888_Premultiplied).copy()
        if decals:
            layer = QPainter(texture)
            layer.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform, True)
            layer.setCompositionMode(QPainter.CompositionMode.CompositionMode_SourceOver)
            for item in decals:
                image, opacity = self._decal_look(item)
                if image is None:
                    continue
                corners = [QPointF((x - low_x) / side * size, (z - low_z) / side * size)
                           for x, _y, z in self._decal_corners(item)]
                transform = QTransform()
                if not QTransform.quadToQuad(
                        QPolygonF([QPointF(0, 0), QPointF(image.width(), 0),
                                   QPointF(image.width(), image.height()), QPointF(0, image.height())]),
                        QPolygonF(corners), transform):
                    continue
                layer.save()
                layer.setOpacity(max(0.0, min(1.0, opacity)))
                layer.setTransform(transform)
                layer.drawImage(0, 0, image)
                layer.restore()
            layer.end()
        points = _np.arange(cells + 1) / cells * side
        gx, gz = _np.meshgrid(low_x + points, low_z + points)
        heights = ground_y + crater_preview.sample(shapes, gx, gz)[0]
        # Cells past every crater's reach are clear in the texture: not drawn.
        step = side / cells
        cx, cz = _np.meshgrid(low_x + (_np.arange(cells) + 0.5) * step,
                              low_z + (_np.arange(cells) + 0.5) * step)
        empty = _np.ones((cells, cells), bool)
        for shape in shapes:
            empty &= _np.hypot(cx - shape.x, cz - shape.z) > crater_preview.reach(shape) + step * 0.75
        for item in decals:
            half = 0.5 * math.hypot(*item.decal_size)
            empty &= _np.hypot(cx - item.position[0], cz - item.position[2]) > half + step * 0.75
        # Where the ground is dug below its level (the opening one looks into),
        # and the same texture with exactly that share taken out: along the lip the
        # two add up to the texture once (see _draw_fx_craters), so a see-through
        # decal is never drawn twice there.
        lip = self.CRATER_LIP
        # The opening follows the drawn cells (heights blended inside each cell), not the
        # exact shape: its edge then falls where the drawn ground crosses its level, no seam.
        u = (_np.arange(size) + 0.5) / size * cells
        cell = _np.minimum(u.astype(int), cells - 1)
        t = u - cell
        grid = heights - ground_y
        rows = grid[:, cell] * (1.0 - t) + grid[:, cell + 1] * t           # along x
        drop = rows[cell, :] * (1.0 - t)[:, None] + rows[cell + 1, :] * t[:, None]
        mask = _np.zeros((size, size, 4), _np.uint8)
        mask[..., :3] = 255
        mask[..., 3] = (_np.clip(drop / (lip * 0.25), 0.0, 1.0) * 255.0).astype(_np.uint8)
        opening = QImage(mask.tobytes(), size, size, size * 4, QImage.Format.Format_RGBA8888).copy()
        raised = texture.copy()
        cutter = QPainter(raised)
        cutter.setCompositionMode(QPainter.CompositionMode.CompositionMode_DestinationOut)
        cutter.drawImage(0, 0, opening)
        cutter.end()
        return texture, heights, empty, opening, raised

    def _draw_fx_decals(self, painter, target, camera, decals) -> None:
        for item in decals:
            corners = [self._fx_project(corner, target, camera)
                       for corner in self._decal_corners(item)]
            if any(point is None for point in corners):
                continue
            polygon = QPolygonF(corners)
            tint = item.tint or (255, 255, 255, 255)
            image, opacity = self._decal_look(item)
            painter.save()
            painter.setOpacity(max(0.0, min(1.0, opacity)))
            if image is not None:
                source = QPolygonF([
                    QPointF(0, 0), QPointF(image.width(), 0),
                    QPointF(image.width(), image.height()),
                    QPointF(0, image.height())])
                transform = QTransform()
                if QTransform.quadToQuad(source, polygon, transform):
                    painter.setRenderHint(
                        QPainter.RenderHint.SmoothPixmapTransform, True)
                    painter.setTransform(transform, True)
                    painter.drawImage(0, 0, image)
            else:
                # The texture cannot be loaded: the engine drops the decal,
                # the preview keeps a dashed outline so the cause is visible.
                painter.setPen(QPen(QColor(230, 180, 90), 1.2, Qt.PenStyle.DashLine))
                painter.setBrush(QColor(tint[0], tint[1], tint[2], 70))
                painter.drawPolygon(polygon)
            painter.restore()

    def _fx_puff_sprite(self, path: str, rgb) -> tuple[QImage, float, float] | None:
        """Texture of a puff's 3ds quad, tinted, and the quad's width and height as fractions
        of its larger side.

        The engine scales the quad so its larger side is the puff size and multiplies its
        texture by the tint, so a speck filling a third of the picture is a third of the size
        on screen too. The 3DS family of the preview is geometry only, so the file is read here.
        """

        helper = self._fx_external_helper(path) if path else None
        source = getattr(helper, "_fx_source_path", None)
        if source is None:
            return None
        key = (str(source), tuple(rgb))
        cache = self.__dict__.setdefault("_fx_puff_cache", {})
        if key not in cache:
            cache[key] = None
            try:
                meshes, materials = read_3ds(Path(source))
                mesh = meshes[0]
                label = mesh.materials.get(0) or next(iter(materials), "")
                texture = find_existing_path(Path(source).parent, materials[label].texture)
                image = QImage(str(texture)) if texture else QImage()
                xs = [vertex[0] for vertex in mesh.vertices]
                ys = [vertex[1] for vertex in mesh.vertices]
                width, height = max(xs) - min(xs), max(ys) - min(ys)
                unit = max(width, height)
                if not image.isNull() and unit > 1e-9:
                    cache[key] = (colorize_image(image, (*rgb, 255)),
                                  width / unit, height / unit)
            except (OSError, ValueError, IndexError, KeyError):
                pass
        return cache[key]

    def _draw_fx_smoke(self, painter, target, camera, puffs) -> None:
        """Ground decal smoke: camera-facing quads of the effect's 3ds, far to near.

        ``item.scale[0]`` is the quad width and ``item.alpha`` its opacity. Without a loadable
        3ds texture a soft disc of the same width stands in.
        """

        if not puffs:
            return
        scale = float(camera["scale"])
        drawn = []
        for item in puffs:
            center = self._camera_vertex(item.position, camera)
            if self._camera_point_is_projectable(center):
                drawn.append((center[2], item, center))
        drawn.sort(key=lambda entry: entry[0])
        painter.save()
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        painter.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform, True)
        painter.setPen(Qt.PenStyle.NoPen)
        for _depth, item, center in drawn:
            middle = self._project(center, target, camera)
            edge = self._project((center[0] + item.scale[0] * 0.5 * scale,
                                  center[1], center[2]), target, camera)
            half = math.hypot(edge.x() - middle.x(), edge.y() - middle.y())
            if half < 0.3 or half > target.width() * 4:
                continue
            self._fx_pick_add(item.source, [
                QPointF(middle.x() + math.cos(angle) * half,
                        middle.y() + math.sin(angle) * half)
                for angle in (index * math.pi / 6 for index in range(12))],
                _depth, hull=False)
            red, green, blue = item.tint[:3]
            opacity = max(0.0, min(1.0, item.alpha))
            sprite = self._fx_puff_sprite(item.external[0] if item.external else "",
                                          (red, green, blue))
            if sprite is not None:
                image, wide, high = sprite
                painter.setOpacity(opacity)
                painter.drawImage(QRectF(middle.x() - half * wide, middle.y() - half * high,
                                         half * 2.0 * wide, half * 2.0 * high), image)
                painter.setOpacity(1.0)
                continue
            gradient = QRadialGradient(middle, half)
            for position, weight in ((0.0, 1.0), (0.4, 0.85), (0.7, 0.45), (1.0, 0.0)):
                gradient.setColorAt(position, QColor(red, green, blue, int(round(255 * opacity * weight))))
            painter.setBrush(QBrush(gradient))
            painter.drawEllipse(middle, half, half)
        painter.restore()

    def _draw_fx_markers(self, painter, target, camera, markers) -> None:
        if not markers:
            return
        painter.save()
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        for item in markers:
            point = self._fx_project(item.position, target, camera)
            if point is None:
                continue
            size = 7.0
            diamond = QPolygonF([
                point + QPointF(0, -size), point + QPointF(size, 0),
                point + QPointF(0, size), point + QPointF(-size, 0)])
            self._fx_pick_add(item.source, list(diamond), 0.0, hull=False)
            painter.setPen(QPen(QColor(255, 120, 90), 1.4))
            painter.setBrush(QColor(255, 120, 90, 60))
            painter.drawPolygon(diamond)
            painter.setPen(QColor(255, 190, 170))
            painter.drawText(point + QPointF(size + 3, 4),
                             item.label or "model unavailable")
        painter.restore()

    def _draw_fx_damage(self, painter, target, camera) -> None:
        """Blast spheres first, then the damage labels on top of everything."""

        if not self._fx_damage:
            return
        painter.save()
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        painter.setRenderHint(QPainter.RenderHint.TextAntialiasing, True)
        try:
            for sample in self._fx_damage:
                if sample.mark.kind == DAMAGE_AREA:
                    self._draw_blast_sphere(painter, target, camera, sample)
            for sample in self._fx_damage:
                self._draw_damage_label(painter, target, camera, sample)
        finally:
            painter.restore()

    def _draw_blast_sphere(self, painter, target, camera, sample) -> None:
        """Blast radius like the engine's F9 ring: three thin, faint axis rings.

        No filled shell: the sphere must not hide the explosion being judged.
        """

        mark = sample.mark
        radius = mark.radius
        painter.setOpacity(max(0.0, min(1.0, sample.alpha)))
        painter.setBrush(Qt.BrushStyle.NoBrush)
        painter.setPen(QPen(QColor(*_BLAST_RING_COLOR, _BLAST_RING_ALPHA), 1.0))
        x, y, z = mark.position
        # A big sphere surrounds the camera: more segments keep it round, and every
        # segment is cut exactly on the near plane instead of dropping its far point.
        segments = _BLAST_RING_SEGMENTS * (4 if radius > 450.0 else 1)
        for axis in range(3):
            ring = []
            for index in range(segments + 1):
                angle = 2.0 * math.pi * index / segments
                a, b = math.cos(angle) * radius, math.sin(angle) * radius
                # Same planes as the engine: XY, XZ and YZ.
                world = ((x + a, y + b, z), (x + a, y, z + b), (x, y + a, z + b))[axis]
                ring.append(self._camera_vertex(world, camera))
            for start, end in zip(ring, ring[1:]):
                start_depth = 4.0 - float(start[2])
                end_depth = 4.0 - float(end[2])
                if start_depth <= 0.2 and end_depth <= 0.2:
                    continue
                if start_depth <= 0.2 or end_depth <= 0.2:
                    t = (0.2 - start_depth) / (end_depth - start_depth)
                    cut = tuple(start[i] + (end[i] - start[i]) * t for i in range(3))
                    if start_depth <= 0.2:
                        start = cut
                    else:
                        end = cut
                painter.drawLine(self._project(start, target, camera),
                                 self._project(end, target, camera))

    def _draw_damage_label(self, painter, target, camera, sample) -> None:
        """Icon + damage number, floating next to the impact point or sphere center."""

        mark = sample.mark
        anchor = self._fx_project(mark.position, target, camera)
        if anchor is None:
            return
        kind = mark.kind
        rise = _DAMAGE_LABEL_RISE[kind] * min(1.0, sample.age / _DAMAGE_RISE_MS)
        font = QFont(painter.font())
        font.setPixelSize(15)
        font.setBold(True)
        text = damage_rate_text(mark.amount) if kind == DAMAGE_RATE else damage_text(mark.amount)
        text_width = QFontMetricsF(font).horizontalAdvance(text)
        icon = 18.0
        pad = 6.0
        width = pad + icon + 4.0 + text_width + pad
        height = 26.0
        if kind == DAMAGE_AREA:
            # Above the sphere center, so it stays inside the sphere.
            left = anchor.x() - width * 0.5
            top = anchor.y() - 42.0 - rise
        else:
            # Below and to the right of the impact point: never over the area label.
            left = anchor.x() + 14.0
            top = anchor.y() + 6.0 - rise
        red, green, blue = _DAMAGE_COLOR[kind]
        painter.save()
        painter.setOpacity(max(0.0, min(1.0, sample.alpha)))
        painter.setPen(QPen(QColor(red, green, blue, 170), 1.2))
        painter.setBrush(QColor(12, 16, 22, 200))
        painter.drawRoundedRect(QRectF(left, top, width, height), 7.0, 7.0)
        _paint_damage_icon(painter, kind, QPointF(left + pad + icon * 0.5, top + height * 0.5))
        text_left = left + pad + icon + 4.0
        painter.setPen(QColor(255, 244, 226))
        painter.setFont(font)
        painter.drawText(QRectF(text_left, top, text_width + 2.0, height),
                         Qt.AlignmentFlag.AlignVCenter | Qt.AlignmentFlag.AlignLeft, text)
        painter.restore()


def _paint_damage_icon(painter: QPainter, kind: str, center: QPointF) -> None:
    """Small colored icon: a burst for area damage, a crosshair for a direct hit."""

    painter.save()
    painter.translate(center)
    red, green, blue = _DAMAGE_COLOR[kind]
    if kind == DAMAGE_AREA:
        burst = QPainterPath()
        for index in range(16):
            angle = math.pi * index / 8.0 - math.pi / 2.0
            reach = 8.5 if index % 2 == 0 else 4.2
            point = QPointF(math.cos(angle) * reach, math.sin(angle) * reach)
            if index == 0:
                burst.moveTo(point)
            else:
                burst.lineTo(point)
        burst.closeSubpath()
        painter.setPen(QPen(QColor(255, 150, 70), 0.8))
        painter.setBrush(QColor(red, green, blue))
        painter.drawPath(burst)
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QColor(255, 226, 140))
        painter.drawEllipse(QPointF(0, 0), 2.6, 2.6)
    else:
        painter.setPen(QPen(QColor(red, green, blue), 1.6))
        painter.setBrush(Qt.BrushStyle.NoBrush)
        painter.drawEllipse(QPointF(0, 0), 5.6, 5.6)
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            painter.drawLine(QPointF(dx * 4.0, dy * 4.0), QPointF(dx * 8.5, dy * 8.5))
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QColor(255, 244, 200))
        painter.drawEllipse(QPointF(0, 0), 1.9, 1.9)
    painter.restore()
