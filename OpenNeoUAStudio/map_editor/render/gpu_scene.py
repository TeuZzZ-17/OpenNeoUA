"""Camera-independent geometry. Only changed cells rebuild their GPU chunks."""
from __future__ import annotations

from dataclasses import dataclass, field
import numpy as np
from .sector_state import sector_file, sector_type
from .squad_scene import squad_members, host_members
from .special_scene import special_cells, actor_code, key_building_sector

CHUNK_SIZE = 8
STRIDE = 16
# Draw order of the instanced template kinds created by WorldScene._cell.
INSTANCE_RANKS = {'sector': 0, 'sector-file': 1, 'key-building-sector': 2, 'building': 3,
                  'building-dec': 4, 'filler': 5}


@dataclass
class Geometry:
    opaque: np.ndarray
    flat: np.ndarray
    # One vertex range per original flat-TRACY face, keeping its fan together.
    flat_faces: list
    instances: dict = field(default_factory=dict)
    template_key: tuple = ()
    additive: np.ndarray = field(default_factory=lambda: EMPTY)


EMPTY = np.empty((0, STRIDE), dtype=np.float32)


class WorldScene:
    def __init__(self):
        self.lib = None
        self.materials = []
        self._material_keys = {}
        self.tints = [(1.0, 1.0, 1.0, 1.0)]
        self._tint_keys = {(255, 255, 255, 255): 0}
        self._templates = {}
        self._previews = {}
        self.cells = {}
        self._cell_keys = {}
        self._row_keys = {}
        self.chunks = {}
        self.instances = {}
        self.changed_templates = set()
        self.rebuilt_cells = 0
        self._size = None
        self._squad_key = None
        self._specials = {}
        self._special_actor_count = None
        # False hides the tall wall faces of the border ring, keeping only its ground.
        self.border_walls = True

    def set_library(self, lib):
        if lib is self.lib:
            return
        self.lib = lib
        self.materials.clear()
        self._material_keys.clear()
        self.tints = [(1.0, 1.0, 1.0, 1.0)]
        self._tint_keys = {(255, 255, 255, 255): 0}
        self._templates.clear()
        self._previews.clear()
        self.clear()

    def clear(self):
        self.cells.clear()
        self._cell_keys.clear()
        self._row_keys.clear()
        self.chunks.clear()
        self.instances.clear()
        self._size = None
        self._squad_key = None
        self._specials.clear()
        self._special_actor_count = None

    def preview(self, typ, building_id=None, vehicle_id=None):
        key = (typ, building_id, vehicle_id)
        if key not in self._previews:
            mesh = (self.lib.actor_mesh(vehicle_id) if vehicle_id is not None else
                    self.lib.building_preview(building_id) if building_id is not None
                    else self.lib.mesh(typ))
            t = self._template(('preview', *key), mesh)
            opaque, flat, additive = t.opaque.copy(), t.flat.copy(), t.additive.copy()
            for array in (opaque, flat, additive):
                array[:, :3] += (600, 0, -600)
            self._previews[key] = Geometry(opaque, flat, t.flat_faces, additive=additive)
        self.chunks = {(0, 0): self._previews[key]}
        return {(0, 0)}

    def _material(self, face):
        s = self.lib.surface_for(face)
        key = (s.kind, s.indices, s.width, s.height, getattr(s, 'additive', False))
        index = self._material_keys.get(key)
        if index is None:
            index = len(self.materials)
            self._material_keys[key] = index
            self.materials.append(s)
        return index, s

    def _tint_index(self, tint) -> int:
        if tint is None or tint == (255, 255, 255, 255):
            return 0
        key = tuple(int(c) for c in tint)
        index = self._tint_keys.get(key)
        if index is None:
            index = len(self.tints)
            self._tint_keys[key] = index
            self.tints.append(tuple(c / 255.0 for c in key))
        return index

    def _template(self, key, mesh, ground_only=False, filler=False, structure_only=False):
        if key in self._templates:
            return self._templates[key]
        opaque, transparent, additive, ranges = [], [], [], []
        flat_count = 0
        for face, ox, oz in mesh.faces:
            ground = filler or all(abs(v[1]) < 1e-6 for v in face.vertices)
            if (ground_only and not ground) or (structure_only and ground):
                continue
            uv = self.lib.face_uvs(face)
            if len(uv) != len(face.vertices):
                continue
            index, surface = self._material(face)
            mode = {'none': 0, 'clear': 1, 'flat': 2}[surface.tracy_mode]
            tint_idx = self._tint_index(getattr(face, 'tint', None))
            shade = surface.shade_value if surface.shade_mode != 'none' else -1
            # Optional preview codes style temporary faces without changing shared materials.
            attrs = (index if surface.kind == 'texture' else -1,
                     surface.width, surface.height, shade, mode + tint_idx * 4,
                     surface.solid_index or 0,
                     getattr(self.lib, "preview_face_codes", {}).get(id(face), 1 if ground else -1))
            vertices = [(v[0] + ox, v[1], v[2] + oz, *u, *attrs, 0, 0, 0, 0)
                        for v, u in zip(face.vertices, uv)]
            triangles = [vertices[j] for i in range(2, len(vertices))
                         for j in (0, i - 1, i)]
            if getattr(surface, 'additive', False):
                additive.extend(triangles)
            elif mode == 2:
                count = len(triangles)
                ranges.append((flat_count, count))
                flat_count += count
                transparent.extend(triangles)
            else:
                opaque.extend(triangles)
        result = Geometry(np.asarray(opaque, dtype=np.float32).reshape(-1, STRIDE),
                          np.asarray(transparent, dtype=np.float32).reshape(-1, STRIDE), ranges,
                          additive=np.asarray(additive, dtype=np.float32).reshape(-1, STRIDE))
        result.template_key = key
        self._templates[key] = result
        return result

    @staticmethod
    def _number(value, fallback=0):
        try:
            return int(str(value), 16)
        except (ValueError, TypeError):
            return fallback

    def _cell(self, doc, terrain, col, row):
        special = self._specials.get((col, row))
        typ = special[1].typ if special else sector_type(doc, self.lib, col, row)
        external = '' if special else sector_file(doc, self.lib, col, row)
        border = col in (0, doc.mw - 1) or row in (0, doc.mh - 1)
        # Third key item: 0 interior, 1 border with walls, 2 border ground only.
        # Plain 1 equals True, so the existing ('sector', typ, True) key keeps working.
        building = special[1].building if special else self._number(doc.grids['blg'][row][col])
        bdef = self.lib.buildings.get(building) if building else None
        btint = bdef.tint if bdef is not None else (255, 255, 255, 255)
        ground_border = border and not self.border_walls
        key = (('sector', typ, 2 if ground_border else int(border))
               if btint == (255, 255, 255, 255)
               else ('sector', typ, 2 if ground_border else int(border), btint))
        if external:
            key = ('sector-file', external.casefold(), *key[1:])
        template = self._templates.get(key)
        if template is None:
            sector_mesh = self.lib.tinted_mesh(
                self.lib.sector_mesh(external, typ) if external else self.lib.mesh(typ), btint)
            template = self._template(key, sector_mesh, ground_only=ground_border)
        x, _, z = terrain.cell_center(col, row)
        cell_ref = (row * doc.mw + col,) * 4
        parts = [(template, (x, 0, z), cell_ref, False)]
        # Key terrain and building structure are independent. Keep the key
        # ground graphic while drawing the building's elevated sector geometry.
        structure_typ = key_building_sector(special[1], self.lib) if special else None
        if structure_typ is not None and structure_typ != typ:
            key = ('key-building-sector', structure_typ, border)
            structure = self._templates.get(key)
            if structure is None:
                structure = self._template(key, self.lib.mesh(structure_typ),
                                           ground_only=border, structure_only=True)
            parts.append((structure, (x, 0, z), cell_ref, False))
        if building:
            key = ('building', building, border)
            template = self._templates.get(key)
            if template is None:
                template = self._template(key, self.lib.building_mesh(building), ground_only=border)
            parts.append((template, (x, 0, z), cell_ref, False))
            dec_mesh = self.lib.building_decoration_mesh(building)
            if dec_mesh.faces:
                dec_key = ('building-dec', building, border)
                dec_template = self._templates.get(dec_key)
                if dec_template is None:
                    dec_template = self._template(dec_key, dec_mesh, ground_only=border)
                parts.append((dec_template, (x, 0, z), cell_ref, False))
        current_ground = self.lib.cell_ground(typ, external)
        for vertical in (False, True):
            if (vertical and col == 0) or (not vertical and row == 0):
                continue
            c, r = (col - 1, row) if vertical else (col, row - 1)
            other_special = self._specials.get((c, r))
            other_file = '' if other_special else sector_file(doc, self.lib, c, r)
            other_ground = (self.lib.cell_ground(other_special[1].typ) if other_special else
                            self.lib.cell_ground(sector_type(doc, self.lib, c, r), other_file))
            # An external sector may bring its own transition: its file is part of the key.
            files = (other_file or '', external or '')
            key = ('filler', other_ground, current_ground, vertical, files)
            template = self._templates.get(key)
            if template is None:
                # Encode POO2 height indices once, then deform arrays directly.
                template = self._template(key, self.lib.filler_mesh(
                    other_ground, current_ground, vertical, tuple(range(10)), files), filler=True)
            def corner(cx, rz):
                return tuple(min(doc.mh-1, max(0, rr))*doc.mw + min(doc.mw-1, max(0, cc))
                             for rr in (rz-1, rz) for cc in (cx-1, cx))
            refs = None
            if len(template.flat):
                end = corner(col, row+1) if vertical else corner(col+1, row)
                start = corner(col, row)
                refs = ((r*doc.mw+c,) * 4,) * 4 + (cell_ref,) * 4 + (end, start)
            parts.append((template, (x, 0, z), refs, 3 if vertical else 2))
        flat, additive_parts, faces, instances = [], [], [], {}
        flat_offset = 0
        for template, offset, refs, filler in parts:
            if len(template.opaque):
                # A template is uploaded once. A sector only contributes its origin,
                # height-cell ID and filler orientation to the instance stream.
                kind = filler or (actor_code(doc, special[0]) if special else 1)
                instances[template.template_key] = (template, np.asarray(
                    [(offset[0], offset[2], row*doc.mw+col, kind)], np.float32))
            if len(template.additive):
                add = template.additive.copy()
                add[:, :3] += offset
                add[:, 12:16] = refs if refs is not None else -1
                additive_parts.append(add)
            if not len(template.flat):
                continue
            a = template.flat.copy()
            if filler:
                a[:, 12:16] = np.asarray(refs)[a[:, 1].astype(np.int32)]
                a[:, 1] = 0
            else:
                a[:, 12:16] = refs
            a[:, :3] += offset
            a[a[:, 11] == -1, 11] = actor_code(doc, special[0]) if special and not filler else -(row * doc.mw + col + 1)
            flat.append(a)
            for start, count in template.flat_faces:
                faces.append((flat_offset + start, count))
            flat_offset += len(a)
        return Geometry(EMPTY, np.concatenate(flat) if flat else EMPTY, faces, instances,
                        additive=np.concatenate(additive_parts) if additive_parts else EMPTY)

    def update(self, doc, terrain, dirty=None):
        """Return changed chunks; height/filler neighbours are included locally."""
        if not self.cells or self._size != (doc.mw, doc.mh):
            affected = {(c, r) for r in range(doc.mh) for c in range(doc.mw)}
            self.clear()
            self._size = (doc.mw, doc.mh)
        else:
            if dirty is None:
                rows = [r for r in range(doc.mh) if self._row_keys.get(r) !=
                        (doc.grids['type'][r], doc.grids['blg'][r], [sector_type(doc, self.lib, c, r) for c in range(doc.mw)], doc.mw, doc.mh)]
                dirty = {(c, r) for r in rows for c in range(doc.mw)
                         if self._cell_keys.get((c, r)) !=
                         (doc.grids['type'][r][c], doc.grids['blg'][r][c], sector_type(doc, self.lib, c, r), doc.mw, doc.mh)}
            affected = {(c + dx, r + dz) for c, r in dirty
                        for dx in (-1, 0, 1) for dz in (-1, 0, 1)
                        if 0 <= c + dx < doc.mw and 0 <= r + dz < doc.mh}
        specials = special_cells(doc, self.lib)
        affected |= {cell for cell in self._specials.keys() | specials.keys()
                     if self._specials.get(cell) != specials.get(cell)}
        actor_count = len(doc.squads) + len(doc.host_stations)
        if actor_count != self._special_actor_count:
            affected |= self._specials.keys() | specials.keys()
        self._special_actor_count = actor_count
        self._specials = specials
        chunks = set()
        for c, r in affected:
            self.cells[c, r] = self._cell(doc, terrain, c, r)
            self._cell_keys[c, r] = (doc.grids['type'][r][c], doc.grids['blg'][r][c], sector_type(doc, self.lib, c, r), doc.mw, doc.mh)
            chunks.add((c // CHUNK_SIZE, r // CHUNK_SIZE))
        self.rebuilt_cells += len(affected)
        for r in {r for _, r in affected}:
            self._row_keys[r] = (doc.grids['type'][r][:], doc.grids['blg'][r][:], [sector_type(doc, self.lib, c, r) for c in range(doc.mw)], doc.mw, doc.mh)
        changed_templates = set()
        for cx, cz in chunks:
            old = self.chunks.get((cx, cz))
            if old:
                changed_templates.update(old.instances)
            flat, additive_parts, ranges, offset = [], [], [], 0
            instances = {}
            for r in range(cz * CHUNK_SIZE, min(doc.mh, (cz + 1) * CHUNK_SIZE)):
                for c in range(cx * CHUNK_SIZE, min(doc.mw, (cx + 1) * CHUNK_SIZE)):
                    cell = self.cells[c, r]
                    if len(cell.flat):
                        flat.append(cell.flat)
                    if len(cell.additive):
                        additive_parts.append(cell.additive)
                    ranges.extend((start + offset, count) for start, count in cell.flat_faces)
                    offset += len(cell.flat)
                    for key, (template, data) in cell.instances.items():
                        instances.setdefault(key, (template, []))[1].append(data)
            groups = {key: (t, np.concatenate(arrays)) for key, (t, arrays) in instances.items()}
            changed_templates.update(groups)
            self.chunks[cx, cz] = Geometry(
                EMPTY,
                np.concatenate(flat) if flat else EMPTY,
                ranges,
                groups,
                additive=np.concatenate(additive_parts) if additive_parts else EMPTY,
            )
        for key in changed_templates:
            groups = [chunk.instances[key] for chunk in self.chunks.values() if key in chunk.instances]
            if groups:
                self.instances[key] = (groups[0][0], np.concatenate([g[1] for g in groups]))
            else:
                self.instances.pop(key, None)
        self.changed_templates = changed_templates
        # Squad geometry uses exact world positions rather than cell instances.
        squad_key = (repr(doc.squads), repr(doc.host_stations), terrain.cells.tobytes(),
                     repr(doc.grids['type']), repr(doc.grids['blg']), repr(doc.grids['own'])) if doc.squads or doc.host_stations else ()
        if squad_key != self._squad_key:
            key = (-1, -1)
            if doc.squads or doc.host_stations or key in self.chunks:
                self.chunks[key] = self._squads(doc, terrain)
                chunks.add(key)
            self._squad_key = squad_key
        return chunks

    def _squads(self, doc, terrain):
        opaque, flat, additive, ranges = [], [], [], []
        flat_offset = 0
        from itertools import chain
        for member in chain(squad_members(doc, terrain, self.lib), host_members(doc, terrain, self.lib)):
            template = self._template(('vehicle', member.vehicle), self.lib.actor_mesh(member.vehicle))
            for source, arrays in ((template.opaque, opaque), (template.flat, flat), (template.additive, additive)):
                if not len(source):
                    continue
                data = source.copy()
                data[:, :3] += member.position
                data[:, 11] = -(doc.mw * doc.mh + member.squad + 1)
                data[:, 12:16] = -1
                arrays.append(data)
            ranges.extend((start + flat_offset, count) for start, count in template.flat_faces)
            flat_offset += len(template.flat)
        return Geometry(np.concatenate(opaque) if opaque else EMPTY,
                        np.concatenate(flat) if flat else EMPTY, ranges,
                        additive=np.concatenate(additive) if additive else EMPTY)
