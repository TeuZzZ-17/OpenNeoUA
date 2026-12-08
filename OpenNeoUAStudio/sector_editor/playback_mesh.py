"""Animation samples consumed by the existing sector renderer, without moving its camera."""
from dataclasses import replace

from map_editor.render.sector_mesh import SectorMesh


class PlaybackMesh:
    def __init__(self, library, camera):
        self.library = library
        self.camera = camera
        self.time_ms = 0.0
        self.effects = []
        self.sources = {}
        self._additive_face_ids: set[int] = set()

    def __getattr__(self, name):
        return getattr(self.library, name)

    def billboard(self, face, *, center_override=None, size_scale: float = 1.0):
        center = center_override if center_override is not None else face.billboard_center
        if center is None:
            return face
        cy, sy, cp, sp = self.camera._trig()
        # IsoCamera.to_screen negates camera X, so (-cy, 0, -sy) points screen-right.
        # Clockwise screen order (-1,+1 -> +1,+1 -> +1,-1 -> -1,-1) matches upright UVs and passes CPU/GPU culling.
        right, up = (-cy, 0, -sy), (sp * sy, -cp, -sp * cy)
        orig_center = face.billboard_center
        radius = abs(face.vertices[0][0] - orig_center[0]) * float(size_scale)
        vertices = [tuple(center[i] + radius * (x * right[i] + y * up[i]) for i in range(3))
                    for x, y in ((-1, 1), (1, 1), (1, -1), (-1, -1))]
        return replace(face, vertices=vertices, billboard_center=center)

    @staticmethod
    def _owner_matches(emitter_owner: str, owners: set[str] | frozenset[str]) -> bool:
        return any(emitter_owner == o or emitter_owner.startswith(o + "/") for o in owners)

    def has_dynamic_content(self, typ, state=0):
        """True if the displayed sector has animated textures, emitters or transition effects."""
        if self.effects:
            return True
        original = self.library.mesh(typ, state)
        loader = self.library._loader
        if any(getattr(face, "animated", False)
               or (0 <= face.material < len(loader._materials)
                   and bool(loader._materials[face.material].anim_frames))
               for face, _, _ in original.faces):
            return True
        if not loader._particle_emitters:
            return False
        ep_list = getattr(original, "emitter_placements", None) or ()
        if ep_list:
            for emitter in loader._particle_emitters:
                adapters = {id(self.library._material_adapters.get(material, self.library.adapter))
                            for material, _, _ in emitter.stages}
                if any(ep.adapter_id in adapters and self._owner_matches(emitter.owner, ep.owners)
                       for ep in ep_list):
                    return True
            return False
        placements = {(face.owner, ox, oz, id(self.library._material_adapters.get(face.material,
                                                                               self.library.adapter)))
                      for face, ox, oz in original.faces}
        for emitter in loader._particle_emitters:
            adapters = {id(self.library._material_adapters.get(material, self.library.adapter))
                        for material, _, _ in emitter.stages}
            if any(adapter in adapters and (owner == emitter.owner or emitter.owner.startswith(owner + "/"))
                   for owner, _ox, _oz, adapter in placements):
                return True
        return False

    def mesh(self, typ, state=0):
        original = self.library.mesh(typ, state)
        loader = self.library._loader
        self._additive_face_ids.clear()
        emitters, faces = loader._particle_emitters, loader._faces
        ep_list = getattr(original, "emitter_placements", None) or ()
        result = list(original.faces)
        if ep_list:
            matched_by_emitter: dict[tuple[str, int], list] = {}
            for emitter in emitters:
                adapters = {id(self.library._material_adapters.get(material, self.library.adapter))
                            for material, _, _ in emitter.stages}
                hits = [ep for ep in ep_list
                        if ep.adapter_id in adapters and self._owner_matches(emitter.owner, ep.owners)]
                if hits:
                    matched_by_emitter[(emitter.owner, emitter.block_index)] = hits
            loader._particle_emitters = [emitter for emitter in emitters
                                        if (emitter.owner, emitter.block_index) in matched_by_emitter]
            try:
                loader.seek_animation(self.time_ms)
                particles = [face for face in loader._faces if face.billboard_center is not None]
            finally:
                loader._particle_emitters, loader._faces = emitters, faces
            for face in particles:
                cx, cy, cz = face.billboard_center
                for ep in matched_by_emitter.get((face.owner, face.emitter_block), ()):
                    m = ep.matrix
                    ox, oy, oz = ep.offset
                    center = (
                        m[0][0] * cx + m[0][1] * cy + m[0][2] * cz + ox,
                        m[1][0] * cx + m[1][1] * cy + m[1][2] * cz + oy,
                        m[2][0] * cx + m[2][1] * cy + m[2][2] * cz + oz,
                    )
                    quad = self.billboard(face, center_override=center, size_scale=ep.size_scale)
                    self._additive_face_ids.add(id(quad))
                    result.append((quad, 0, 0))
        else:
            # Keep the map's original faces, offsets, picking and camera. Only the
            # sampled texture frames and emitter sprites change with the clock.
            placements = {(face.owner, ox, oz, id(self.library._material_adapters.get(face.material,
                                                                                   self.library.adapter)))
                          for face, ox, oz in original.faces}
            emitter_places = {}
            for emitter in emitters:
                adapters = {id(self.library._material_adapters.get(material, self.library.adapter))
                            for material, _, _ in emitter.stages}
                positions = {(ox, oz) for owner, ox, oz, adapter in placements
                             if adapter in adapters and (owner == emitter.owner or
                                                          emitter.owner.startswith(owner + "/"))}
                if positions:
                    emitter_places[(emitter.owner, emitter.block_index)] = positions
            loader._particle_emitters = [emitter for emitter in emitters
                                        if (emitter.owner, emitter.block_index) in emitter_places]
            try:
                loader.seek_animation(self.time_ms)
                particles = [face for face in loader._faces if face.billboard_center is not None]
            finally:
                loader._particle_emitters, loader._faces = emitters, faces
            for face in particles:
                for ox, oz in emitter_places[(face.owner, face.emitter_block)]:
                    quad = self.billboard(face)
                    self._additive_face_ids.add(id(quad))
                    result.append((quad, ox, oz))
        for face in self.effects:
            quad = self.billboard(face)
            self._additive_face_ids.add(id(quad))
            if id(face) in self.sources:
                self.sources[id(quad)] = self.sources[id(face)]
            result.append((quad, 0, 0))
        return SectorMesh(typ, faces=result, resolved=original.resolved, missing=original.missing,
                          emitter_placements=getattr(original, "emitter_placements", []))

    def surface_for(self, face):
        source = self.sources.get(id(face))
        if source is not None:
            loader = source
            adapter = loader._indexed_adapter
        else:
            if face.material < 0:
                return self.library.surface_for(face)
            loader = self.library._loader
            adapter = self.library._material_adapters.get(face.material, self.library.adapter)
        frame = loader._anim_states.get(face.material, (0, 1))[0]
        surface = adapter.resolve_surface(face, loader._materials[face.material], frame)
        if surface.tracy_mode == "flat" and id(face) in self._additive_face_ids:
            return replace(surface, additive=True)
        return surface

    def face_uvs(self, face):
        loader = self.sources.get(id(face))
        return (loader._face_uvs(face, loader._materials[face.material]) if loader is not None
                else self.library.face_uvs(face))

    def sample_effects(self, sampler, simulation, time_ms):
        from entity_designer.fx_viewport import _transform
        from studio.rendering.asset_viewport_common import ViewFace
        self.effects, self.sources = [], {}
        for item in simulation.items_at(time_ms):
            helper = sampler._fx_external_for(item)
            if helper is None:
                continue
            helper.seek_animation(time_ms)
            for face, vertices in sampler._fx_helper_faces(helper, item):
                sampled = replace(face, vertices=[_transform(item, vertex) for vertex in vertices])
                self.effects.append(sampled)
                self.sources[id(sampled)] = helper
        specs = {key: sampler.fx_vp_emitter_specs(key) for key in simulation.emitter_keys()}
        for sprite in simulation.particles_at(time_ms, specs):
            helper = (sampler._fx_external_helper(sprite.vp[0]) if isinstance(sprite.vp, tuple)
                      else sampler._fx_set_vp_helper(sprite.vp))
            source = None if isinstance(sprite.vp, tuple) else sampler._fx_vp_source(sprite.vp)
            if helper is None and source is not None:
                # Emitter-only VPs have no polygon faces, but the cached loader
                # still owns their stage materials.
                helper = sampler._fx_external_cache.get(f"set:{id(source[0])}")
            if helper is None:
                continue
            emitters = [e for e in helper._particle_emitters if source is None or e.owner == source[1]]
            if sprite.emitter >= len(emitters):
                continue
            material, stage_id, stage = emitters[sprite.emitter].stages[sprite.stage]
            x, y, z = sprite.position
            radius = sprite.size * .5
            face = ViewFace([(x-radius,y-radius,z),(x-radius,y+radius,z),
                             (x+radius,y+radius,z),(x+radius,y-radius,z)],
                            list(stage.texture.outline_uvs) if stage.texture else [], material,
                            shade=stage.shade_val, primary=False, block_index=stage_id,
                            owner=emitters[sprite.emitter].owner,
                            billboard_center=sprite.position)
            # Orient now so the surface lookup retains this face's identity.
            face = self.billboard(face)
            face.billboard_center = None
            self.effects.append(face)
            self.sources[id(face)] = helper
