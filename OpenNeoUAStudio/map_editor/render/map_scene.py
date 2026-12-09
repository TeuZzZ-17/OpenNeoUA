"""CPU scene of the map: real sectors and slurps with the same heights and layout as the game,
clipped per sector and rasterised in software.
"""

from __future__ import annotations

from dataclasses import dataclass, replace
import math

import numpy as np
from PySide6.QtGui import QImage


from studio.rendering.depth import (
    CameraPolygon,
    order_camera_polygons,
    order_camera_polygons_fast,
    clip_camera_polygon_near,
)
from studio.rendering.indexed import (
    IndexedPiece,
    IndexedRasterizer,
    retail_source_face_front_facing,
)

from ..core.ldf_model import DEFAULT_HGT, SECTOR_SIZE
from .sector_sprite import apply_colorize_rgba
from .special_scene import special_cells, actor_code, key_building_sector
from .terrain_mesh import HEIGHT_UNIT
from .squad_scene import squad_members, host_members


def _clip(vertices, uvs, axis, bound, positive):
    """Taglia un poligono e le sue UV sul confine di un settore."""
    out, attributes = [], []
    previous, prev_uv = vertices[-1], uvs[-1]
    previous_distance = (previous[axis] - bound) * (1 if positive else -1)
    for vertex, uv in zip(vertices, uvs):
        distance = (vertex[axis] - bound) * (1 if positive else -1)
        if (distance >= 0) != (previous_distance >= 0):
            t = previous_distance / (previous_distance - distance)
            out.append(tuple(a + (b - a) * t for a, b in zip(previous, vertex)))
            attributes.append(tuple(a + (b - a) * t for a, b in zip(prev_uv, uv)))
        if distance >= 0:
            out.append(vertex)
            attributes.append(uv)
        previous, prev_uv, previous_distance = vertex, uv, distance
    return out, attributes


def ground_regions(vertices, uvs, width, height):
    """Assegna i raccordi alle celle per picking e bordi, preservando geometria e UV."""
    first_col = max(0, int(math.floor(min(v[0] for v in vertices) / SECTOR_SIZE)))
    last_col = min(width - 1, int(math.floor((max(v[0] for v in vertices) - 1e-6) / SECTOR_SIZE)))
    first_row = max(0, int(math.floor(-max(v[2] for v in vertices) / SECTOR_SIZE)))
    last_row = min(height - 1, int(math.floor((-min(v[2] for v in vertices) - 1e-6) / SECTOR_SIZE)))
    for row in range(first_row, last_row + 1):
        for col in range(first_col, last_col + 1):
            points, attributes = vertices, uvs
            for axis, bound, positive in (
                    (0, col * SECTOR_SIZE, True), (0, (col + 1) * SECTOR_SIZE, False),
                    (2, -(row + 1) * SECTOR_SIZE, True), (2, -row * SECTOR_SIZE, False)):
                if not points:
                    break
                points, attributes = _clip(points, attributes, axis, bound, positive)
            if len(points) >= 3:
                yield col, row, points, attributes


@dataclass
class SceneFrame:
    rgba: np.ndarray
    cell_ids: np.ndarray

    def image(self):
        height, width = self.rgba.shape[:2]
        return QImage(self.rgba.data, width, height, width * 4,
                      QImage.Format.Format_RGBA8888).copy()

    def pick(self, x, y, width):
        x, y = int(x), int(y)
        if not (0 <= y < self.cell_ids.shape[0] and 0 <= x < self.cell_ids.shape[1]):
            return None
        code = int(self.cell_ids[y, x])
        if not code:
            return None
        cell = abs(code) - 1
        return cell % width, cell // width


def scene_polygons(lib, doc, terrain, cam, border_walls=True):
    """Settori e slurp reali, con quote e disposizione identiche a RenderSector.

    Con ``border_walls`` falso i settori del bordo mostrano solo il terreno, senza i muri.
    """
    polygons = []
    surfaces = {}
    order = 0
    type_values, building_values = {}, {}

    def parse(values, cache, invalid):
        output = []
        for line in values:
            row = []
            for value in line:
                text = str(value)
                if text not in cache:
                    try:
                        cache[text] = int(text, 16)
                    except (TypeError, ValueError):
                        cache[text] = invalid
                row.append(cache[text])
            output.append(row)
        return output

    types = parse(doc.grids['type'], type_values, -1)
    buildings = parse(doc.grids['blg'], building_values, 0)
    from .sector_state import sector_file, sector_type
    files = {}      # cells drawing an external .sector of their building
    for row in range(doc.mh):
        for col in range(doc.mw):
            if buildings[row][col]:
                types[row][col] = sector_type(doc, lib, col, row)
                if (external := sector_file(doc, lib, col, row)):
                    files[col, row] = external
    specials = special_cells(doc, lib)
    for (col, row), (_, member) in specials.items():
        types[row][col], buildings[row][col] = member.typ, member.building
        files.pop((col, row), None)
    structure_types = {extra for _, member in specials.values()
                       if (extra := key_building_sector(member, lib)) is not None}
    meshes = {t: lib.mesh(t) for t in ({t for row in types for t in row} | structure_types)}
    meshes.update({('file', f): lib.sector_mesh(f, 0) for f in set(files.values())})
    extras = {b: lib.building_mesh(b) for row in buildings for b in row if b}
    bounds = [mesh.bounds for mesh in (*meshes.values(), *extras.values())]
    low_y = float(np.min(-(terrain.cells - DEFAULT_HGT) * HEIGHT_UNIT)) + min(b[1] for b in bounds)
    high_y = float(np.max(-(terrain.cells - DEFAULT_HGT) * HEIGHT_UNIT)) + max(b[4] for b in bounds)
    padding = max(750.0, *(abs(b[axis]) for b in bounds for axis in (0, 2, 3, 5)))
    projected = [cam.screen_to_ground(x, y, height) for height in (low_y, high_y)
                 for x in (0, cam.width) for y in (0, cam.height)]
    projected = [p for p in projected if p is not None]
    if projected and not cam.perspective:
        c0 = max(0, math.floor((min(p[0] for p in projected) - padding) / SECTOR_SIZE))
        c1 = min(doc.mw, math.ceil((max(p[0] for p in projected) + padding) / SECTOR_SIZE))
        r0 = max(0, math.floor((-max(p[2] for p in projected) - padding) / SECTOR_SIZE))
        r1 = min(doc.mh, math.ceil((-min(p[2] for p in projected) + padding) / SECTOR_SIZE))
    else:
        c0, c1, r0, r1 = 0, doc.mw, 0, doc.mh

    def append_mesh(mesh, col, row, *, filler=False, structure_only=False, ground_only=False, position=None, actor_code=None, special_code=None):
        nonlocal order
        wx, wy, wz = position if position is not None else terrain.cell_center(col, row)
        if filler:
            wy = 0.0
        for face, ox, oz in mesh.faces:
            source = order
            ground = actor_code is None and (filler or all(abs(v[1]) < 1e-6 for v in face.vertices))
            if structure_only and ground:
                continue
            if ground_only and not ground:
                continue
            vertices = [(v[0] + ox + wx, v[1] + wy, v[2] + oz + wz) for v in face.vertices]
            source_camera = tuple(cam.to_camera(v) for v in vertices)
            screen = [cam.to_screen(v) for v in source_camera]
            if not cam.perspective and (max(p[0] for p in screen) < 0 or min(p[0] for p in screen) >= cam.width
                    or max(p[1] for p in screen) < 0 or min(p[1] for p in screen) >= cam.height):
                continue
            if not retail_source_face_front_facing(source_camera, camera_distance=4 if cam.perspective else 1e9):
                continue
            uvs = lib.face_uvs(face)
            if len(uvs) != len(vertices):
                continue
            # Una camera ortografica richiede UV lineari, senza correzione prospettica.
            surface = lib.surface_for(face)
            if id(surface) not in surfaces:
                surfaces[id(surface)] = replace(surface, map_mode="depth" if cam.perspective else "linear")
            surface = surfaces[id(surface)]
            # Le tessere e i raccordi rettangolari restano un unico poligono:
            # il raster condiviso esegue già il fan, dopo il taglio fra celle.
            rectangle = (ground and len(vertices) == 4
                         and len({v[0] for v in vertices}) == 2
                         and len({v[2] for v in vertices}) == 2
                         and surface.tracy_mode == 'none'
                         and all(abs(uvs[0][axis] + uvs[2][axis]
                                     - uvs[1][axis] - uvs[3][axis]) < 1e-8
                                 for axis in (0, 1)))
            fans = ((0, 3, 2, 1),) if rectangle else (
                (0, index, index - 1) for index in range(2, len(vertices)))
            for fan in fans:
                points = [vertices[i] for i in fan]
                attrs = [tuple(uvs[i]) for i in fan]
                regions = ground_regions(points, attrs, doc.mw, doc.mh) if ground else (
                    (col, row, points, attrs),)
                for c, r, world, coordinates in regions:
                    camera = tuple(cam.to_camera(v) for v in world)
                    code = getattr(lib, "preview_face_codes", {}).get(id(face))
                    if code is None:
                        code = actor_code if actor_code is not None else special_code if special_code is not None and not ground else (r * doc.mw + c + 1) * (1 if ground else -1)
                    polygon = CameraPolygon(
                        camera, tuple(coordinates),
                        (surface, code, source, getattr(face, 'tint', None)), order)
                    if cam.perspective:
                        polygon = clip_camera_polygon_near(polygon, minimum_distance=20*cam.k)
                    if polygon is not None:
                        polygons.append(polygon)
                    order += 1

    def surface_type(col, row):
        return lib.cell_ground(types[row][col], files.get((col, row), ''))

    for row in range(r0, r1):
        for col in range(c0, c1):
            border = col in (0, doc.mw - 1) or row in (0, doc.mh - 1)
            special = specials.get((col, row))
            code = actor_code(doc, special[0]) if special else None
            building = buildings[row][col]
            bdef = lib.buildings.get(building) if building else None
            cell_mesh = meshes[('file', files[col, row]) if (col, row) in files else types[row][col]]
            sector_mesh = (lib.tinted_mesh(cell_mesh, bdef.tint)
                           if bdef is not None and bdef.tint != (255, 255, 255, 255)
                           else cell_mesh)
            append_mesh(sector_mesh, col, row, special_code=code,
                        ground_only=border and not border_walls)
            structure_typ = key_building_sector(special[1], lib) if special else None
            if structure_typ is not None and structure_typ != types[row][col]:
                append_mesh(meshes[structure_typ], col, row,
                            structure_only=True, ground_only=border, special_code=code)
            # Conserva la visualizzazione dei blg già presenti nei documenti.
            if building:
                append_mesh(extras[building], col, row, ground_only=border, special_code=code)
                dec_mesh = lib.building_decoration_mesh(building)
                if dec_mesh.faces:
                    append_mesh(dec_mesh, col, row, ground_only=border, special_code=code)
            for vertical in (False, True):
                if (vertical and col == 0) or (not vertical and row == 0):
                    continue
                c, r = (col - 1, row) if vertical else (col, row - 1)
                filler = lib.filler_mesh(surface_type(c, r), surface_type(col, row),
                                         vertical, terrain.filler_heights(col, row, vertical),
                                         (files.get((c, r), ''), files.get((col, row), '')))
                append_mesh(filler, col, row, filler=True)
    if doc.squads or doc.host_stations:
        from itertools import chain
        for member in chain(squad_members(doc, terrain, lib), host_members(doc, terrain, lib)):
            code = -(doc.mw * doc.mh + member.squad + 1)
            append_mesh(lib.actor_mesh(member.vehicle), 0, 0,
                        position=member.position, actor_code=code)
    return polygons


def _blend_additive_pieces(rgba, pieces, tables, width, height, opaque_depth):
    """Blend additive (flat TRACY particle/FX) pieces in RGB onto ``rgba``."""
    if not pieces:
        return
    palette = np.asarray(tables.display_palette, dtype=np.int32)
    shader = np.frombuffer(tables.shader_pixels, dtype=np.uint8).reshape(256, 256)
    for piece in pieces:
        surface = piece.surface
        if surface.kind == "texture":
            tex = np.frombuffer(surface.indices, dtype=np.uint8).reshape(surface.height, surface.width)
        for index in range(2, len(piece.screen)):
            ids = (0, index, index - 1)
            (ax, ay), (bx, by), (cx, cy) = (piece.screen[i] for i in ids)
            denom = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
            if abs(denom) <= 1e-8:
                continue
            left = max(0, math.floor(min(ax, bx, cx)))
            right = min(width - 1, math.ceil(max(ax, bx, cx)))
            top = max(0, math.floor(min(ay, by, cy)))
            bottom = min(height - 1, math.ceil(max(ay, by, cy)))
            if left > right or top > bottom:
                continue
            px = np.arange(left, right + 1, dtype=np.float64)[None, :] + 0.5
            py = np.arange(top, bottom + 1, dtype=np.float64)[:, None] + 0.5
            w0 = ((by - cy) * (px - cx) + (cx - bx) * (py - cy)) / denom
            w1 = ((cy - ay) * (px - cx) + (ax - cx) * (py - cy)) / denom
            w2 = 1.0 - w0 - w1
            inside = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6)
            if not np.any(inside):
                continue
            z0, z1, z2 = (piece.camera_vertices[i][2] for i in ids)
            z = w0 * z0 + w1 * z1 + w2 * z2
            depth_win = opaque_depth[top:bottom + 1, left:right + 1]
            # Higher camera Z is closer to the camera in IsoCamera.to_camera.
            visible = inside & (z >= depth_win - 1e-3)
            if not np.any(visible):
                continue
            if surface.kind == "texture":
                (u0, v0), (u1, v1), (u2, v2) = (piece.uvs[i] for i in ids)
                u = w0 * u0 + w1 * u1 + w2 * u2
                v = w0 * v0 + w1 * v1 + w2 * v2
                tx = np.clip(np.floor(u / 256.0 * surface.width).astype(np.int32), 0, surface.width - 1)
                ty = np.clip(np.floor(v / 256.0 * surface.height).astype(np.int32), 0, surface.height - 1)
                src = tex[ty, tx]
            else:
                src = np.full(visible.shape, int(surface.solid_index or 0), dtype=np.uint8)
            if surface.shade_mode != "none":
                src = shader[int(surface.shade_value), src]
            rgb = palette[src].astype(np.int32)
            if piece.tint is not None and piece.tint != (255, 255, 255, 255):
                tr, tg, tb, ta = (c / 255.0 for c in piece.tint)
                if (tr, tg, tb) != (1.0, 1.0, 1.0):
                    peak = np.max(rgb, axis=2, keepdims=True)
                    rgb = np.round(peak * np.array((tr, tg, tb))[None, None, :]).astype(np.int32)
                if ta != 1.0:
                    rgb = np.round(rgb * ta).astype(np.int32)
            dst_win = rgba[top:bottom + 1, left:right + 1]
            vy, vx = np.nonzero(visible)
            added = np.minimum(255, dst_win[vy, vx, :3].astype(np.int32) + rgb[vy, vx])
            dst_win[vy, vx, :3] = added.astype(np.uint8)
            non_black = np.any(rgb[vy, vx] > 0, axis=1)
            dst_win[vy[non_black], vx[non_black], 3] = 255


def _opaque_depth_map(pieces, width, height):
    depth = np.full((height, width), -1e30, dtype=np.float64)
    for piece in pieces:
        if piece.surface.tracy_mode == "flat":
            continue
        for index in range(2, len(piece.screen)):
            ids = (0, index, index - 1)
            (ax, ay), (bx, by), (cx, cy) = (piece.screen[i] for i in ids)
            denom = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
            if abs(denom) <= 1e-8:
                continue
            left = max(0, math.floor(min(ax, bx, cx)))
            right = min(width - 1, math.ceil(max(ax, bx, cx)))
            top = max(0, math.floor(min(ay, by, cy)))
            bottom = min(height - 1, math.ceil(max(ay, by, cy)))
            if left > right or top > bottom:
                continue
            px = np.arange(left, right + 1, dtype=np.float64)[None, :] + 0.5
            py = np.arange(top, bottom + 1, dtype=np.float64)[:, None] + 0.5
            w0 = ((by - cy) * (px - cx) + (cx - bx) * (py - cy)) / denom
            w1 = ((cy - ay) * (px - cx) + (ax - cx) * (py - cy)) / denom
            w2 = 1.0 - w0 - w1
            inside = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6)
            if not np.any(inside):
                continue
            z0, z1, z2 = (piece.camera_vertices[i][2] for i in ids)
            z = w0 * z0 + w1 * z1 + w2 * z2
            win = depth[top:bottom + 1, left:right + 1]
            mask = inside & (z > win)
            win[mask] = z[mask]
    return depth


def render_scene(polygons, cam, tables, fast=False, preview_codes=()):
    ordered = (order_camera_polygons_fast(polygons) if fast else
               order_camera_polygons(polygons, eye=(0.0, 0.0, 4 if cam.perspective else 1e9)))
    pieces = []
    additive_pieces = []
    for poly in ordered:
        surface, code, source, tint = poly.payload
        piece = IndexedPiece(
            source_face_id=source, polygon_id=code,
            screen=tuple(cam.to_screen(v) for v in poly.vertices),
            uvs=poly.attributes, camera_vertices=poly.vertices,
            surface=surface, source_order=poly.source_order,
            sort_depth=-poly.mean_z(), tint=tint)
        if getattr(surface, 'additive', False):
            additive_pieces.append(piece)
        else:
            pieces.append(piece)
    has_tint = any(p.tint is not None and p.tint != (255, 255, 255, 255) for p in pieces)
    if has_tint:
        tints: list[tuple[int, int, int, int]] = [(255, 255, 255, 255)]
        tint_keys = {(255, 255, 255, 255): 0}
        code_lut = np.array([p.polygon_id for p in pieces], dtype=np.int32)
        tint_idx_lut = np.zeros(len(pieces), dtype=np.int32)
        remapped = []
        for idx, piece in enumerate(pieces):
            t = piece.tint if piece.tint is not None else (255, 255, 255, 255)
            t_idx = tint_keys.get(t)
            if t_idx is None:
                t_idx = len(tints)
                tint_keys[t] = t_idx
                tints.append(t)
            tint_idx_lut[idx] = t_idx
            remapped.append(replace(piece, polygon_id=idx))
        result = IndexedRasterizer.render(cam.width, cam.height, remapped, tables,
                                          collect_diagnostics=False, track_polygon_owner=True,
                                          track_flat_owner=True)
        rgba = np.frombuffer(result.to_rgba(tables), dtype=np.uint8).reshape(
            cam.height, cam.width, 4).copy()
        rgba[~result.coverage, 3] = 0
        valid = result.coverage & (result.polygon_owner >= 0)
        cells = np.zeros_like(result.polygon_owner)
        cells[valid] = code_lut[result.polygon_owner[valid]]
        tint_owner = np.zeros_like(result.polygon_owner)
        tint_owner[valid] = tint_idx_lut[result.polygon_owner[valid]]
        apply_colorize_rgba(rgba, tint_owner, result.coverage, tints)
    else:
        result = IndexedRasterizer.render(cam.width, cam.height, pieces, tables,
                                          collect_diagnostics=False, track_polygon_owner=True)
        rgba = np.frombuffer(result.to_rgba(tables), dtype=np.uint8).reshape(
            cam.height, cam.width, 4).copy()
        rgba[~result.coverage, 3] = 0
        # Il raster condiviso usa -1 per lo sfondo; qui zero significa nessuna cella.
        cells = result.polygon_owner.copy()
        cells[~result.coverage] = 0
    if additive_pieces:
        opaque_depth = _opaque_depth_map(pieces, cam.width, cam.height)
        _blend_additive_pieces(rgba, additive_pieces, tables, cam.width, cam.height, opaque_depth)
    if preview_codes:
        mask = np.isin(cells, preview_codes)
        grey = rgba[mask, :3] @ np.array((.299, .587, .114))
        rgba[mask, :3] = np.round(grey[:, None] * .72 + 255 * .62 * .28).astype(np.uint8)
    return SceneFrame(rgba, cells)
