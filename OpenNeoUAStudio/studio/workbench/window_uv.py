"""AssemblyWindow mixin: UV editing and model textures: UV topology edits, UV reset/revert, texture
choice and loading."""

from __future__ import annotations

import hashlib
import json
from pathlib import Path

from PySide6.QtCore import QSettings
from PySide6.QtWidgets import QMenu

from studio.assets.animated_polygons import (
    ANIMATION_NAME_LIMIT,
    convert_polygon_to_animation,
    new_animation_name,
    suggest_second_phase,
)
from studio.assets.mapping import MappingEditError, retarget_material_polygons
from studio.exchange.portable import find_existing_path
from studio.formats.animation import (
    AnmParseError,
    edit_anm_phase,
    place_new_phase,
    set_anm_frame_times,
    set_anm_loop_gap,
)
from studio.ui.uv_editor import plan_uv_vertex_deletion, plan_uv_vertex_insertion, UVLoop, UVTopologyError
from studio.workbench.window_uv_edit import _UvEditMixin
from studio.workbench.window_uv_textures import _UvTextureFilesMixin


class _UvTexturesMixin(_UvEditMixin, _UvTextureFilesMixin):
    """Part of AssemblyWindow; `self` is always the AssemblyWindow."""

    @staticmethod
    def _uv_reason_text(exc: Exception) -> str:
        text = str(exc).rstrip(".")
        return text[:1].upper() + text[1:] + "."

    def _uv_topology_reason(
            self, operation: str,
            handle: tuple[tuple[str, int, int], int] | None = None) -> str:
        if not self._editing_allowed():
            return "Enter Edit Mode before changing UV topology."
        if self.viewport.paste_preview_active:
            return "Finish or cancel the active paste preview first."
        if handle is None:
            selected = self.uv_editor.selected_handles()
            if len(selected) != 1:
                if len(self._selected_polys) > 1:
                    return "Select exactly one editable UV loop/polygon first."
                return "Select exactly one UV handle first."
            handle = next(iter(selected))
        if handle[0][0] == "@VANM":
            try:
                self._plan_animated_uv_topology(operation, handle)
            except UVTopologyError as exc:
                return self._uv_reason_text(exc)
            return ""
        if len(self._uv_contexts) != 1 or self.uv_editor.loop_count() != 1:
            return "Select exactly one editable UV loop/polygon first."
        key, context = next(iter(self._uv_contexts.items()))
        fam_obj, block, _block_index, atts_index, poly_id = context
        if handle[0] != key or not (0 <= handle[1] < len(
                block.olpl[atts_index]
                if atts_index < len(block.olpl) else [])):
            return "Select exactly one handle in the visible UV loop."
        if not self.uv_editor.loop_editable(key):
            return "The visible UV loop is read-only."
        if (block.class_id or "").lower() != "amesh.class":
            return "Topology editing is available only for amesh OLPL."
        owner = fam_obj.owner_path
        if self._mapping_index is None:
            return "The polygon mapping index is unavailable."
        refs = self._mapping_index.refs.get(poly_id, [])
        if len(refs) != 1 \
                or refs[0].block is not block \
                or refs[0].atts_index != atts_index:
            return "The polygon must have one unambiguous ATTS/OLPL mapping."
        if any(
                element.owner_path == owner and poly_id in element.poly_ids
                for element in self._fx_elements):
            return (
                "Fixed-shape ANM polygons do not support vertex topology edits.")
        model = getattr(fam_obj, "skeleton", None)
        if model is None:
            return "The selected model has no editable skeleton."
        try:
            planner = (
                plan_uv_vertex_insertion
                if operation == "add" else plan_uv_vertex_deletion)
            planner(model, block, poly_id, atts_index, handle[1])
        except UVTopologyError as exc:
            return self._uv_reason_text(exc)
        return ""

    def _uv_add_vertex_reason(self) -> str:
        return self._uv_topology_reason("add")

    def _uv_delete_vertex_reason(self) -> str:
        return self._uv_topology_reason("delete")

    def _uv_revert_reason(self) -> str:
        if not self._editing_allowed():
            return "Enter Edit Mode before changing UV coordinates."
        selected = self.uv_editor.selected_handles()
        if not selected:
            return "Select one or more edited UV handles first."
        for key, index in selected:
            if isinstance(key, tuple) and key and key[0] == "@UNIFIED":
                proxy = getattr(self, "_uv_unified_proxy", None)
                if proxy is None or proxy[0] != key:
                    continue
                for orig_key in proxy[1]:
                    tracker, tracked_key = self._uv_original_tracker(orig_key)
                    original = tracker.get(tracked_key)
                    storage = self._uv_storage(orig_key)
                    if original is not None and storage is not None \
                            and self._uv_storage_points(storage) != list(original):
                        return ""
                continue
            tracker, tracked_key = self._uv_original_tracker(key)
            original = tracker.get(tracked_key)
            storage = self._uv_storage(key)
            if original is None or storage is None:
                continue
            current = self._uv_storage_points(storage)
            if index < len(original) and index < len(current) \
                    and tuple(current[index]) != tuple(original[index]):
                return ""
        return "The selected UV handles have no pending changes to revert."

    def _select_uv_phase(self, index):
        key = self.uv_phase_combo.itemData(index)
        self.uv_editor.set_visible_loop_key(key)
        if key is None:
            if getattr(self, "_uv_timeline", None) is None:
                self.uv_editor.select_all()
            else:
                self.uv_editor.select_none()
        else:
            self.uv_editor.select_handles({
                (key, i)
                for i in range(len(self.uv_editor.loop_uvs().get(key, ())))
            })
        self._sync_uv_add_vertex_button()
        if getattr(self, "_uv_timeline", None) is not None:
            self.uv_editor.fit_selection()

    def _show_uv_timeline(self, name, animation, obj, poly_id, frame_provider,
                          *, extra_animations=()):
        self._uv_unified_proxy = None
        if hasattr(self, "viewport") and hasattr(self.viewport, "set_unified_uv_active"):
            self.viewport.set_unified_uv_active(False)
        self._uv_ctx = None
        self._uv_contexts = {}
        self._uv_phase_links = {}
        frame_keys, labels, bitmaps = [], {}, {}
        loops, by_group, by_shape = [], {}, {}
        for index, frame in enumerate(animation.frames):
            group, bitmap = frame.texcoords_id, frame.frame_id
            if not (0 <= group < len(animation.texcoord_groups)
                    and 0 <= bitmap < len(animation.bitmap_names)):
                frame_keys.append(None)
                continue
            uvs = list(animation.texcoord_groups[group])
            group_key = (group, bitmap)
            key = by_group.get(group_key)
            if key is None:
                key = ("@VANM", name, group)
                if key in bitmaps:
                    key += (bitmap,)
                editable = (self._editing_allowed()
                            and (poly_id is None
                                 or len(uvs) == len(obj.skeleton.polygons[poly_id]))
                            and self._animation_uv_writable(name, group))
                if editable:
                    self._uv_contexts[key] = (obj, None, name, group, poly_id)
                # Same picture = same name, even when the ANM lists it under two bitmap indices.
                shape = (animation.bitmap_names[bitmap].casefold(), tuple(sorted(uvs)))
                previous = by_shape.get(shape)
                if previous and previous[1] != uvs and len(set(uvs)) == len(uvs):
                    primary, primary_uvs = previous
                    self._uv_phase_links.setdefault(primary, []).append(
                        (key, tuple(primary_uvs.index(uv) for uv in uvs)))
                    key = primary
                else:
                    by_shape[shape] = key, uvs
                    loops.append(UVLoop(key, poly_id or 0, uvs, editable))
                    bitmaps[key] = bitmap
                by_group[group_key] = key
            frame_keys.append(key)
            labels.setdefault(key, []).append(str(index + 1))

        primary_bitmaps = {
            bname.casefold(): bidx
            for bidx, bname in enumerate(animation.bitmap_names)
        }
        seen_extra_keys = set()
        for other_name, other_anim, other_poly_id in extra_animations:
            for frame in other_anim.frames:
                group, bitmap = frame.texcoords_id, frame.frame_id
                if not (0 <= group < len(other_anim.texcoord_groups)
                        and 0 <= bitmap < len(other_anim.bitmap_names)):
                    continue
                other_key = ("@VANM", other_name, group)
                if other_key in seen_extra_keys:
                    continue
                seen_extra_keys.add(other_key)
                uvs = list(other_anim.texcoord_groups[group])
                editable = (self._editing_allowed()
                            and (other_poly_id is None
                                 or len(uvs) == len(obj.skeleton.polygons[other_poly_id]))
                            and self._animation_uv_writable(other_name, group))
                if editable:
                    self._uv_contexts[other_key] = (
                        obj, None, other_name, group, other_poly_id)
                bname_cf = other_anim.bitmap_names[bitmap].casefold()
                shape = (bname_cf, tuple(sorted(uvs)))
                previous = by_shape.get(shape)
                if previous and len(set(uvs)) == len(uvs) and set(previous[1]) == set(uvs):
                    primary, primary_uvs = previous
                    self._uv_phase_links.setdefault(primary, []).append(
                        (other_key, tuple(primary_uvs.index(uv) for uv in uvs)))
                elif bname_cf in primary_bitmaps:
                    by_shape[shape] = other_key, uvs
                    loops.append(UVLoop(other_key, other_poly_id or 0, uvs, editable))
                    bitmaps[other_key] = primary_bitmaps[bname_cf]

        extra_names = tuple(item[0] for item in extra_animations)
        token = (id(obj), poly_id, name, extra_names,
                 self.emitter_stage_combo.currentData()
                 if self._selected_emitter() is not None else None)
        focus = token != getattr(self, "_uv_timeline_token", None)
        self._uv_timeline_token = token
        self._uv_timeline = (name, frame_provider, frame_keys, labels, bitmaps)
        image = self.uv_editor._image if not focus else None
        if focus:
            self._uv_timeline_bitmap = None
            self.uv_phase_combo.setCurrentIndex(0)
            self.uv_editor.set_visible_loop_key(None)
        self.uv_editor.set_loops(image, loops, "UV phases shown together by default.")
        selected_emitter = self._selected_emitter()
        if selected_emitter is not None:
            _idx, emitter_block = selected_emitter
            anchor_id = getattr(emitter_block, "ade_point_id", -1)
            anchor_animated = any(
                anchor_id in el.vertex_indices
                for el in getattr(self, "_fx_elements", ())
                if el.owner_path == obj.owner_path
            )
            self.uv_editor.set_timeline_emitter(True, anchor_animated=anchor_animated)
        else:
            self.uv_editor.set_timeline_emitter(False)
        self._refresh_uv_timeline(focus=focus)
        self._sync_uv_add_vertex_button()

    def _refresh_uv_timeline(self, *, focus=False):
        timeline = getattr(self, "_uv_timeline", None)
        if timeline is None:
            return
        name, frame_provider, keys, labels, bitmaps = timeline
        entry = self._animation_for_name(name)
        if entry is None or not keys:
            return
        animation = entry[1]
        if len(animation.frames) != len(keys):
            # Undo may replace the ANM before the inspector rebuilds its loops.
            return
        index = min(max(0, frame_provider()), len(keys) - 1)
        selected = self.uv_phase_combo.currentData()
        bitmap = bitmaps.get(selected, animation.frames[index].frame_id)
        if bitmap != self._uv_timeline_bitmap:
            self._uv_timeline_bitmap = bitmap
            if 0 <= bitmap < len(animation.bitmap_names):
                image = self._texture_qimage(animation.bitmap_names[bitmap])
                self.uv_editor.set_preview_image(image)
            focus = True
        visible = {key for key, value in bitmaps.items() if value == bitmap}
        self.uv_editor.set_timeline_overlay(visible, keys[index])
        if focus:
            self.uv_editor.fit_selection()
        combo = self.uv_phase_combo
        combo.setItemText(0, f"All UV Phases · Frame {index + 1}/{len(keys)}")
        for row in range(1, combo.count()):
            numbers = labels.get(combo.itemData(row), [])
            if numbers:
                title = "Frames " + ", ".join(numbers)
                combo.setItemText(row, title + (" · Playing" if combo.itemData(row) == keys[index] else ""))

    def _uv_phase_target(self):
        """(animation name, timeline index) of the frame Add/Delete UV Phase works on, or None."""

        timeline = getattr(self, "_uv_timeline", None)
        if timeline is None:
            return None
        name, provider, keys, _labels, _bitmaps = timeline
        selected = self.uv_phase_combo.currentData()
        if selected is None:
            selected_loops = {key for key, _ in self.uv_editor.selected_handles()}
            if len(selected_loops) == 1:
                selected, = selected_loops
        index = min(max(0, provider()), len(keys) - 1)
        if selected in keys and selected is not None and selected != keys[index]:
            index = keys.index(selected)
        return name, index

    def _change_uv_phase(self, *, duplicate):
        if getattr(self, "_uv_timeline", None) is None:
            # A still polygon has no phases yet: Add UV Phase creates its animation.
            if duplicate:
                self._add_still_phase()
            return
        if self._material_structure_reason():
            return
        name, index = self._uv_phase_target()
        if not duplicate:
            self._apply_uv_phase(name, index, duplicate=False)
            return
        # Add UV Phase: grey preview on the free area; the user drops it where it belongs.
        try:
            animation = self._animation_for_name(name)[1]
            offer = place_new_phase(animation, animation.frames[index])
        except (AnmParseError, IndexError, TypeError) as exc:
            self._notify(f"Add UV Phase refused: {exc}", 8000)
            return
        self._begin_uv_placement(
            offer, lambda uvs: self._apply_uv_phase(name, index, duplicate=True, uvs=uvs),
            "Add UV Phase")

    def _apply_uv_phase(self, name, index, *, duplicate, uvs=None):
        """Add (at ``uvs``, else on a free area) or delete the timeline phase of frame ``index``."""

        if self._material_structure_reason():
            return
        try:
            animation = edit_anm_phase(self._animation_for_name(name)[1], index,
                                       duplicate=duplicate, uvs=uvs)
            self._apply_material_structure(
                "Add UV phase" if duplicate else "Delete UV phase",
                lambda: self._family.animations.__setitem__(name, animation))
        except (MappingEditError, AnmParseError, ValueError, IndexError, TypeError) as exc:
            self._notify(str(exc), 7000)
            return
        if self._selected_emitter() is not None:
            self._show_emitter_stage()
        if duplicate:
            updated = getattr(self, "_uv_timeline", None)
            if updated is not None and updated[0] == name and index + 1 < len(updated[2]):
                self._show_all_phases_selecting(updated[2][index + 1])
        self._sync_uv_add_vertex_button()

    def _begin_uv_placement(self, uvs, commit, label: str) -> None:
        """Grey transparent preview in the UV editor: LMB/Enter places it (``commit(uvs)``), RMB/Esc cancels."""

        self._uv_placement_commit = commit
        self.uv_editor.begin_placement(uvs)
        self._notify(
            f"{label}: move the grey preview over the texture. "
            "LMB/Enter places it, RMB/Esc cancels.", 12000)

    def _on_uv_placement_finished(self, uvs) -> None:
        commit, self._uv_placement_commit = getattr(self, "_uv_placement_commit", None), None
        if commit is not None:
            commit(uvs)

    def _on_uv_placement_cancelled(self) -> None:
        self._uv_placement_commit = None
        self._notify("UV placement cancelled.", 4000)

    def _add_still_phase(self) -> None:
        """Add UV Phase on a still polygon: preview of the 2nd phase, then the animation is created."""

        reason = self._uv_still_animation_reason()
        if reason:
            self._notify(f"Add UV Phase refused: {reason}", 8000)
            return
        key, context = next(iter(self._uv_contexts.items()))
        block, atts_index = context[1], context[3]
        uvs = [tuple(uv) for uv in block.olpl[atts_index]]
        try:
            offer = suggest_second_phase(uvs, block.texture.name)
        except (AnmParseError, MappingEditError) as exc:
            self._notify(f"Add UV Phase refused: {exc}", 8000)
            return
        self._begin_uv_placement(
            offer, lambda placed: self._animate_still_polygon(placed), "Add UV Phase")

    def _begin_phase_placement(self, uvs, label: str) -> bool:
        """Preview of ``uvs`` that becomes a new UV phase of the visible polygon when placed (False: no target)."""

        if getattr(self, "_uv_timeline", None) is not None:
            target = self._uv_phase_target()
            if target is None or self._material_structure_reason():
                return False
            name, index = target
            self._begin_uv_placement(
                uvs, lambda placed: self._apply_uv_phase(name, index, duplicate=True, uvs=placed), label)
            return True
        if self._uv_still_animation_reason():
            return False
        self._begin_uv_placement(uvs, lambda placed: self._animate_still_polygon(placed), label)
        return True

    def _show_all_phases_selecting(self, key) -> None:
        """Keep (or return to) "All UV Phases" and only highlight the phase ``key``, so no phase vanishes."""

        self.uv_phase_combo.setCurrentIndex(0)
        self.uv_editor.set_visible_loop_key(None)
        count = len(self.uv_editor.loop_uvs().get(key, ()))
        self.uv_editor.select_handles({(key, i) for i in range(count)})
        self._sync_uv_add_vertex_button()

    # ---- speed of the selected UV phase(s) --------------------------------------------------
    def _uv_speed_targets(self):
        """(animation name, timeline indices) the speed control edits, or None without an animation.

        The selected phase (phase selector or selected handles); with none selected, every frame."""

        timeline = getattr(self, "_uv_timeline", None)
        if timeline is None:
            return None
        name, _provider, keys, _labels, _bitmaps = timeline
        selected = self.uv_phase_combo.currentData()
        if selected is None:
            selected_loops = {key for key, _ in self.uv_editor.selected_handles()}
            if len(selected_loops) == 1:
                selected, = selected_loops
        indices = [i for i, key in enumerate(keys) if key == selected] if selected in keys \
            else list(range(len(keys)))
        return name, indices

    def _sync_uv_speed_control(self) -> None:
        spin = getattr(self, "uv_speed_spin", None)
        if spin is None:
            return
        target = self._uv_speed_targets()
        entry = self._animation_for_name(target[0]) if target else None
        frames = entry[1].frames if entry else []
        refs = self._mapping_index.refs.get(self._selected_poly, ()) if self._mapping_index else ()
        block = refs[0].block if len(refs) == 1 and self._selected_emitter() is None else None
        editable = entry is not None and not self._material_structure_reason()
        can_gap = editable and block is not None and block.tracy_mode in ("flat", "clear")
        index, _ = self._uv_gap_frame(entry[1], block) if can_gap else (None, None)
        indices = [i for i in (target[1] if target else []) if i < len(frames) and i != index]
        enabled = bool(indices) and editable
        spin.setEnabled(enabled)
        self.uv_speed_slider.setEnabled(enabled)
        if indices:
            spin.blockSignals(True)
            spin.setValue(round(frames[indices[0]].duration_ms))
            spin.blockSignals(False)
            self.uv_speed_slider.blockSignals(True)
            self.uv_speed_slider.setValue(spin.value())
            self.uv_speed_slider.blockSignals(False)
        self.uv_gap_spin.setEnabled(can_gap)
        self.uv_gap_slider.setEnabled(can_gap)
        index, _ = self._uv_gap_frame(entry[1], block) if can_gap else (None, None)
        gap = round(frames[index].duration_ms * (2 if block.texture.anim_type else 1)) if index is not None else 0
        for control in (self.uv_gap_spin, self.uv_gap_slider):
            control.blockSignals(True)
            control.setValue(gap)
            control.blockSignals(False)

    def _uv_gap_frame(self, animation, block, *, find_sample=False):
        """Find a transparent boundary frame or an unused transparent atlas sample."""
        if block.tracy_mode not in ("flat", "clear"):
            return None, None
        family = self._family
        def image_for(bitmap):
            if not 0 <= bitmap < len(animation.bitmap_names):
                return None
            name = animation.bitmap_names[bitmap]
            image = self._matching_ref(family.textures, name)
            if image is None or not image.pixels:
                return None
            palette = image.palette or family.external_palette
            if not palette or palette[0] != (255, 255, 0):
                return None
            return image

        if len(animation.frames) > 1:
            preferred = 0 if block.texture.anim_type else len(animation.frames) - 1
            for index in (preferred, len(animation.frames) - 1 - preferred):
                frame = animation.frames[index]
                image = image_for(frame.frame_id)
                if image is None or not 0 <= frame.texcoords_id < len(animation.texcoord_groups):
                    continue
                uvs = animation.texcoord_groups[frame.texcoords_id]
                if not uvs:
                    continue
                xs = [u * image.width // 256 for u, _ in uvs]
                ys = [v * image.height // 256 for _, v in uvs]
                if all(not any(image.pixels[y * image.width + min(xs):y * image.width + max(xs) + 1])
                       for y in range(min(ys), max(ys) + 1)):
                    return index, None
        if find_sample and animation.frames and 0 <= animation.frames[0].texcoords_id < len(animation.texcoord_groups):
            count = len(animation.texcoord_groups[animation.frames[0].texcoords_id])
            for bitmap in dict.fromkeys(frame.frame_id for frame in animation.frames):
                image = image_for(bitmap)
                if image is None:
                    continue
                for v in range(256):
                    y = v * image.height // 256
                    for u in range(256):
                        x = u * image.width // 256
                        if all(image.pixels[sy * image.width + sx] == 0
                               for sy in range(max(0, y - 1), min(image.height, y + 2))
                               for sx in range(max(0, x - 1), min(image.width, x + 2))):
                            return None, (bitmap, [(u, v)] * count)
        return None, None

    def _set_uv_loop_gap(self, milliseconds):
        target = self._uv_speed_targets()
        entry = self._animation_for_name(target[0]) if target else None
        if entry is None or self._material_structure_reason():
            return
        try:
            self._apply_material_structure("ANM loop gap", lambda:
                self._set_selected_face_duration(entry, (), milliseconds, gap=True))
        except (MappingEditError, AnmParseError, ValueError, IndexError) as exc:
            self._notify(f"Loop Gap refused: {exc}", 7000)
        self._sync_uv_speed_control()

    def _set_uv_phase_duration(self, milliseconds: int) -> None:
        target = self._uv_speed_targets()
        entry = self._animation_for_name(target[0]) if target else None
        if entry is None or self._material_structure_reason():
            return
        name, indices = target
        phase_row = self.uv_phase_combo.currentIndex()
        try:
            if self._selected_emitter() is not None:
                animation = set_anm_frame_times(entry[1], indices, milliseconds)
                operation = lambda: self._family.animations.__setitem__(entry[0], animation)
            else:
                operation = lambda: self._set_selected_face_duration(entry, indices, milliseconds)
            self._apply_material_structure("UV phase speed", operation)
            timeline = self._uv_timeline
            if timeline is not None and timeline[0] != name and len(indices) < len(timeline[2]):
                key = timeline[2][indices[0]]
                if phase_row > 0:
                    row = self.uv_phase_combo.findData(key)
                    if row > 0:
                        self.uv_phase_combo.setCurrentIndex(row)
                elif key is not None:
                    self._show_all_phases_selecting(key)
        except (MappingEditError, AnmParseError, ValueError, IndexError) as exc:
            self._notify(f"Speed refused: {exc}", 7000)
        self._sync_uv_speed_control()

    def _set_selected_face_duration(self, primary, indices, milliseconds, *, gap=False) -> None:
        """Change the selected bindings, giving shared animations a private copy."""

        family, obj = self._family, self._workbench_obj
        selected = self._resolved_geometry_polys()
        targets = {}
        for poly_id in sorted(selected):
            refs = self._mapping_index.refs.get(poly_id, ())
            if len(refs) != 1:
                continue
            ref, = refs
            texture = ref.block.texture
            entry = (self._animation_for_name(texture.name)
                     if texture is not None and texture.kind == "bmpanim" else None)
            if entry is not None:
                targets.setdefault(entry[0], {}).setdefault(ref.block_index, set()).add(poly_id)
        if primary[0] not in targets:
            raise MappingEditError("select a polygon using the displayed animation")

        shared = set()
        for other in family.all_objects():
            for block_index, block in enumerate(other.base_object.ades):
                pending = [block]
                while pending:
                    material = pending.pop()
                    pending.extend(material.particle_stages)
                    for slot in ("texture", "tracy_texture"):
                        texture = getattr(material, slot, None)
                        entry = self._animation_for_name(texture.name) if texture is not None else None
                        if entry is None or entry[0] not in targets:
                            continue
                        users = targets[entry[0]].get(block_index, set())
                        if (other is not obj or material is not block or slot != "texture"
                                or not block.atts or any(att.poly_id not in users for att in block.atts)):
                            shared.add(entry[0])

        all_phases = len(indices) == len(primary[1].frames)
        for name, bindings in targets.items():
            original = family.animations[name]
            block = obj.base_object.ades[next(iter(bindings))]
            frame_indices = (range(len(original.frames)) if all_phases else
                             [index for index in indices if index < len(original.frames)])
            pause, sample = self._uv_gap_frame(original, block, find_sample=gap and milliseconds > 0)
            if gap:
                animation = set_anm_loop_gap(original, pause, sample, milliseconds,
                                             ping_pong=bool(block.texture.anim_type))
            elif visible := [index for index in frame_indices if index != pause]:
                animation = set_anm_frame_times(original, visible, milliseconds)
            else:
                continue
            if animation.frames == original.frames:
                continue
            ref = self._matching_ref(family.animation_refs, name)
            if name in shared or ref is not None:
                blocks = obj.base_object.ades
                max_length = min(blocks[index].texture.name_capacity - 1 for index in bindings)
                new_name = self._new_animation_name(max_length)
                for block_index, polygon_ids in bindings.items():
                    retarget_material_polygons(blocks, blocks[block_index], polygon_ids, new_name)
                animation.source_name = new_name
                animation.new_file = True
                family.animations[new_name] = animation
            else:
                family.animations[name] = animation

    def _uv_still_polygon_reason(self, key, context) -> str:
        fam_obj, block, _block_index, _atts_index, poly_id = context
        if key[0] == "@VANM" or block is None:
            return "This polygon already uses a UV animation."
        texture = block.texture
        if (block.class_id or "").lower() != "amesh.class" or block.uses_atts_only_mapping \
                or texture is None or texture.kind != "ilbm":
            return "Only a still textured polygon can become an animation."
        if any(element.owner_path == fam_obj.owner_path and poly_id in element.poly_ids
               for element in self._fx_elements):
            return "ANM polygons keep their fixed shape: use Add ANM for animated effects."
        return ""

    def _uv_has_still_texture(self) -> bool:
        """True when the UV editor is showing non-animated ILBM polygon mapping(s)."""

        return (getattr(self, "_uv_timeline", None) is None
                and bool(self._uv_contexts)
                and all(not self._uv_still_polygon_reason(key, context)
                        for key, context in self._uv_contexts.items()))

    def _uv_still_animation_reason(self) -> str:
        """Why the visible polygon cannot become an animation (empty text = it can)."""

        if getattr(self, "_uv_timeline", None) is not None:
            return "This polygon already plays an animation."
        reason = self._material_structure_reason()
        if reason:
            return reason[:1].upper() + reason[1:] + "."
        if len(self._uv_contexts) != 1 or self.uv_editor.loop_count() != 1:
            return "Select exactly one still textured polygon first."
        key, context = next(iter(self._uv_contexts.items()))
        return self._uv_still_polygon_reason(key, context)

    def _new_animation_name(self, max_length=ANIMATION_NAME_LIMIT) -> str:
        """Find a free name in the family, the set archive and beside the BASE."""

        family = self._family
        archive = self._setbas or getattr(family, "setbas_archive", None)
        folder = Path(family.base_path).parent if family.base_path else None

        def taken(name: str) -> bool:
            return (any(key.casefold() == name.casefold() for key in family.animations)
                    or (archive is not None and bool(archive.find(name, "bmpanim.class")))
                    or (folder is not None and find_existing_path(folder, name) is not None))

        return new_animation_name(taken, max_length)

    def _animate_still_polygon(self, second_uvs=None) -> bool:
        """Still polygon -> 2-phase animation: phase 1 = its UVs, phase 2 = second_uvs (None = a free-area copy)."""

        reason = self._uv_still_animation_reason()
        if reason:
            self._notify(f"Add UV Phase refused: {reason}", 8000)
            return False
        _key, context = next(iter(self._uv_contexts.items()))
        fam_obj, _block, _block_index, _atts_index, poly_id = context
        try:
            name = self._new_animation_name()
            self._apply_material_structure(
                "Add UV phase",
                lambda: convert_polygon_to_animation(
                    self._family, fam_obj, poly_id, name, second_uvs=second_uvs))
        except (MappingEditError, AnmParseError, ValueError, IndexError) as exc:
            self._notify(f"Add UV Phase refused: {exc}", 8000)
            return False
        timeline = getattr(self, "_uv_timeline", None)
        if timeline is not None and len(timeline[2]) > 1:
            self._show_all_phases_selecting(timeline[2][1])
        self._notify(
            f"Polygon #{poly_id} now plays {name} (2 phases). The file is written beside "
            "the BASE when you save or export. Undo is available.", 9000)
        self._sync_uv_add_vertex_button()
        return True

    def _sync_uv_add_vertex_button(self, *_args) -> None:
        combo = getattr(self, "uv_phase_combo", None)
        if combo is not None:
            keys = self.uv_editor.loop_keys()
            if tuple(combo.itemData(i) for i in range(1, combo.count())) != keys:
                combo.clear()
                combo.addItem("All UV Phases", None)
                for index, key in enumerate(keys):
                    combo.addItem(f"Phase {index + 1}", key)
            combo.setEnabled(bool(keys))
            if getattr(self, "_uv_timeline", None) is not None and keys:
                self._refresh_uv_timeline()
            elif combo.count():
                combo.setItemText(0, "All UV Phases")
        self._sync_uv_speed_control()
        if hasattr(self, "uv_add_phase_button"):
            timeline = getattr(self, "_uv_timeline", None)
            count = len(timeline[2]) if timeline else 0
            enabled = count > 0 and not self._material_structure_reason()
            still = not count and not self._uv_still_animation_reason()
            still_texture = not count and self._uv_has_still_texture()
            self.uv_add_phase_button.setText(
                "Add UV Phase (Convert To ANM)" if still_texture else "Add UV Phase")
            self.uv_add_phase_button.setEnabled(enabled or still)
            blocked = "" if enabled or still else (
                self._uv_still_animation_reason() if not count
                else self._material_structure_reason())
            self.uv_add_phase_button.setToolTip(
                f"Unavailable: {blocked[:1].upper()}{blocked[1:].rstrip('.')}." if blocked else
                "Make this still polygon an animation: phase 1 keeps its UVs, phase 2 is a copy on a "
                "free area of its texture (a new UVAnnn.ANM)." if still_texture else
                "Copy the selected or playing frame to a free area on its texture.")
            self.uv_delete_phase_button.setEnabled(enabled and count > 1)
        add_button = getattr(self, "uv_add_vertex_button", None)
        if add_button is not None:
            reason = self._uv_add_vertex_reason()
            add_button.setEnabled(not reason)
            add_button.setToolTip(
                reason or
                "Insert one midpoint in POO2, POL2 and OLPL after the selected "
                "handle. The operation can be undone.")
        delete_button = getattr(self, "uv_delete_vertex_button", None)
        if delete_button is not None:
            reason = self._uv_delete_vertex_reason()
            delete_button.setEnabled(not reason)
            delete_button.setToolTip(
                reason or
                "Remove the selected POL2 winding and OLPL coordinate while "
                "retaining POO2 indices. The operation can be undone.")
        revert_button = getattr(self, "uv_revert_button", None)
        if revert_button is not None:
            reason = self._uv_revert_reason()
            revert_button.setEnabled(not reason)
            revert_button.setToolTip(
                reason or "Revert only the selected edited UV handles.")
        reset_all = getattr(self, "uv_reset_all_button", None)
        if reset_all is not None:
            owner = self._selected_owner
            changed = bool(
                self._editing_allowed() and owner is not None
                and (any(key[0] == owner for key in self._uv_original) or self._owner_vanm_uv_keys(owner)))
            reset_all.setEnabled(changed)
            reset_all.setToolTip(
                "Restore every changed editable UV loop in the active model."
                if changed else
                "No changed editable UV loop is available to reset.")
        unify_reason = self._uv_unify_reason()
        unify_label = self._uv_unify_action_label()
        unify_tip = (
            unify_reason or (
                "Separate the unified UV contour back into individual polygon loops."
                if self._is_current_uv_unified() else
                "Unify selected polygon UVs into a single editable contour."
            )
        )
        unify_button = getattr(self, "uv_unify_button", None)
        if unify_button is not None:
            unify_button.setText(unify_label)
            unify_button.setEnabled(not unify_reason)
            unify_button.setToolTip(unify_tip)
        unify_action = getattr(self, "unify_uvs_action", None)
        if unify_action is not None:
            unify_action.setText(unify_label)
            unify_action.setEnabled(not unify_reason)
            unify_action.setToolTip(unify_tip)
        if hasattr(self, "viewport") and hasattr(self.viewport, "set_unified_uv_active"):
            self.viewport.set_unified_uv_active(self._is_current_uv_unified())

    @staticmethod
    def _configure_uv_menu_action(action, reason: str,
                                  description: str) -> None:
        action.setEnabled(not reason)
        action.setToolTip(reason or description)
        action.setStatusTip(reason or description)

    def _show_uv_handle_context_menu(
            self, key, index: int, global_position) -> None:
        if key not in self.uv_editor.loop_keys():
            return
        handle = (key, index)
        menu = QMenu(self.uv_editor)
        add = menu.addAction("Add Vertex After")
        add_reason = self._uv_topology_reason("add", handle)
        self._configure_uv_menu_action(
            add, add_reason,
            "Insert a corner after the selected handle in the polygon and its UVs.")
        add.triggered.connect(
            lambda _checked=False: self._run_uv_topology_from_handle(
                "add", handle))
        delete = menu.addAction("Delete Vertex")
        delete_reason = self._uv_topology_reason("delete", handle)
        self._configure_uv_menu_action(
            delete, delete_reason,
            "Remove this corner from the polygon and its UVs.")
        delete.triggered.connect(
            lambda _checked=False: self._run_uv_topology_from_handle(
                "delete", handle))
        menu.addSeparator()
        select_this = menu.addAction("Select This Vertex")
        select_this.triggered.connect(
            lambda _checked=False: self.uv_editor.select_handle(*handle))
        self._add_uv_common_menu_actions(menu, key)
        menu.exec(global_position)

    def _add_uv_common_menu_actions(self, menu, copy_key) -> None:
        """Entries shared by the handle menu and the bare-texture menu."""

        select_all = menu.addAction("Select All UVs")
        self._configure_uv_menu_action(
            select_all,
            "" if self.uv_editor.loop_count() else "No UV loop is visible.",
            "Select every handle in every visible UV loop.")
        select_all.triggered.connect(self.uv_editor.select_all)
        clear = menu.addAction("Clear Selection")
        self._configure_uv_menu_action(
            clear,
            "" if self.uv_editor.selected_handles()
            else "No UV handle is selected.",
            "Clear the current UV handle selection.")
        clear.triggered.connect(self.uv_editor.select_none)
        menu.addSeparator()
        copy_position = menu.addAction("Copy UV Position")
        self._configure_uv_menu_action(
            copy_position,
            "" if copy_key is not None
            else "Select a UV handle or show a single UV loop first.",
            "Remember where this face's vertices sit on the texture.")
        copy_position.triggered.connect(
            lambda _checked=False: self._copy_uv_position(copy_key))
        paste_position = menu.addAction("Paste UV Position")
        self._configure_uv_menu_action(
            paste_position, self._uv_paste_reason(),
            "Move the vertices of the visible faces to the copied position, "
            "so they show the same part of the texture.")
        paste_position.triggered.connect(self._paste_uv_position)
        menu.addSeparator()
        unify_reason = self._uv_unify_reason()
        unify_action = menu.addAction(self._uv_unify_action_label())
        self._configure_uv_menu_action(
            unify_action, unify_reason,
            "Separate the unified UV contour back into individual polygon loops."
            if self._is_current_uv_unified() else
            "Unify the selected polygon UVs into a single editable contour.")
        unify_action.triggered.connect(
            lambda _checked=False: self._unify_selected_uvs())
        menu.addSeparator()
        revert = menu.addAction("Revert Selected UV")
        revert_reason = self._uv_revert_reason()
        self._configure_uv_menu_action(
            revert, revert_reason,
            "Restore the selected handles to their original UV coordinates.")
        revert.triggered.connect(self._revert_selected_uv)

    def _show_uv_background_context_menu(self, global_position, uv) -> None:
        """Right click on the bare texture: same entries, no handle needed."""

        menu = QMenu(self.uv_editor)
        add = menu.addAction("Add New Vertex Here")
        key = self._uv_add_here_key()
        add_reason = self._uv_add_here_reason(key)
        self._configure_uv_menu_action(
            add, add_reason,
            "Insert a vertex at the pointer position on the nearest edge of "
            "the visible UV loop and connect it.")
        add.triggered.connect(
            lambda _checked=False: self._add_uv_vertex_here(uv, key))
        menu.addSeparator()
        # Copy works on the selected handle's loop, else on the only loop shown.
        selected = sorted(self.uv_editor.selected_handles(), key=repr)
        keys = self.uv_editor.loop_keys()
        copy_key = (selected[0][0] if selected
                    else keys[0] if len(keys) == 1 else None)
        self._add_uv_common_menu_actions(menu, copy_key)
        menu.exec(global_position)

    def _uv_add_here_key(self):
        keys = self.uv_editor.loop_keys()
        if self._uv_timeline is not None and keys and keys[0][0] == "@VANM":
            _, frame_provider, frame_keys, _, _ = self._uv_timeline
            selected = self.uv_phase_combo.currentData()
            return selected or frame_keys[min(max(0, frame_provider()), len(frame_keys) - 1)]
        if len(keys) == 1 and len(self._uv_contexts) == 1:
            return keys[0]
        return None

    def _uv_add_here_reason(self, key) -> str:
        if key is None:
            return "Select exactly one editable UV loop/polygon first."
        return self._uv_topology_reason("add", (key, 0))

    def _add_uv_vertex_here(self, uv, key=None) -> None:
        """Insert a vertex at ``uv`` on the loop edge closest to it."""

        if key is None:
            key = self._uv_add_here_key()
        reason = self._uv_add_here_reason(key)
        if reason:
            self._notify(f"Add Vertex refused: {reason}", 8000)
            return
        points = self.uv_editor.loop_uvs()[key]

        def edge_distance(index: int) -> float:
            ax, ay = points[index]
            bx, by = points[(index + 1) % len(points)]
            dx, dy = bx - ax, by - ay
            length_sq = dx * dx + dy * dy
            t = (0.0 if not length_sq else max(0.0, min(
                1.0, ((uv[0] - ax) * dx + (uv[1] - ay) * dy) / length_sq)))
            return (uv[0] - (ax + dx * t)) ** 2 + (uv[1] - (ay + dy * t)) ** 2

        edge = min(range(len(points)), key=edge_distance)
        self.uv_editor.select_handle(key, edge)
        reason = self._uv_topology_reason("add")
        if reason:
            self._notify(f"Add Vertex refused: {reason}", 8000)
            return
        self._apply_uv_topology_edit("add", target_uv=tuple(uv))

    def _copy_uv_position(self, key) -> None:
        self._uv_position_clipboard = list(self.uv_editor.loop_uvs().get(key, ()))
        self.statusBar().showMessage("UV position copied.", 4000)
        # Like Copy Geometry: carry the grey copy around, LMB places it as a new phase.
        if self._uv_position_clipboard:
            self._begin_phase_placement(self._uv_position_clipboard, "Copy UV Position")

    def _uv_paste_targets(self) -> list:
        """Visible editable faces with as many vertices as the copied one."""

        copied = getattr(self, "_uv_position_clipboard", None)
        if not copied:
            return []
        return [key for key, uvs in self.uv_editor.loop_uvs().items()
                if len(uvs) == len(copied) and self.uv_editor.loop_editable(key)]

    def _uv_paste_reason(self) -> str:
        if not getattr(self, "_uv_position_clipboard", None):
            return "Copy a UV position first."
        if not self._editing_allowed():
            return "Edit Mode is required."
        if not self._uv_paste_targets():
            return "The copied face has a different number of vertices."
        return ""

    def _paste_uv_position(self) -> None:
        reason = self._uv_paste_reason()
        if reason:
            self._notify(f"Paste UV Position refused: {reason}", 6000)
            return
        if self._begin_phase_placement(self._uv_position_clipboard, "Paste UV Position"):
            return
        self.uv_editor.replace_loop_uvs({
            key: self._uv_position_clipboard for key in self._uv_paste_targets()})
        self.statusBar().showMessage("UV position pasted.", 4000)

    def _rotate_uv_preview_90(self) -> None:
        degrees = self.uv_editor.rotate_view_90()
        btn = getattr(self, "uv_rotate_preview_button", None)
        if btn is not None:
            btn.setToolTip(
                f"Rotate texture preview 90° (current: {degrees}°, visual only; does not modify UVs).")
        self.statusBar().showMessage(
            f"Texture preview rotated to {degrees}° (visual only).", 3000)

    def _uv_unified_groups_map(self) -> dict:
        groups = getattr(self, "_uv_unified_groups", None)
        if groups is None:
            groups = {}
            self._uv_unified_groups = groups
        return groups

    @staticmethod
    def _uv_settings() -> QSettings:
        return QSettings("OpenNeoUA", "Studio")

    def _uv_model_persistence_id(self) -> str | None:
        family = getattr(self, "_family", None)
        if family is None:
            return None
        base_path = getattr(family, "base_path", None)
        base_asset = getattr(family, "base_asset", None)
        asset_source = getattr(base_asset, "source_path", None) if base_asset is not None else None
        if base_path is None and not asset_source:
            return None
        parts: list[str] = []
        if base_path is not None:
            try:
                parts.append(Path(base_path).resolve().as_posix().casefold())
            except OSError:
                parts.append(Path(base_path).as_posix().casefold())
        if asset_source:
            parts.append(str(asset_source).replace("\\", "/").casefold())
        root_obj = getattr(family, "root_object", None)
        if root_obj is not None:
            bo = getattr(root_obj, "base_object", None)
            if bo is not None:
                parts.append(str(getattr(bo, "name", "") or "").casefold())
                parts.append(str(getattr(bo, "skeleton_name", "") or "").replace("\\", "/").casefold())
        return hashlib.sha1("|".join(parts).encode("utf-8")).hexdigest()

    def _save_persisted_unified_uv_groups(self) -> None:
        model_id = self._uv_model_persistence_id()
        if not model_id:
            return
        try:
            settings = self._uv_settings()
            groups = self._uv_unified_groups_map()
            if not groups:
                settings.remove(f"uv_unified_groups/{model_id}")
                settings.sync()
                return
            payload = []
            for _group_id, (_proxy_key, weights_by_key, proxy_uvs) in groups.items():
                sorted_keys = sorted(weights_by_key.keys(), key=repr)
                payload.append({
                    "keys": [[str(k[0]), int(k[1]), int(k[2])] for k in sorted_keys],
                    "proxy_uvs": [[int(u), int(v)] for u, v in proxy_uvs],
                    "weights": {
                        f"{k[0]}|{int(k[1])}|{int(k[2])}": [
                            [float(val) for val in row] for row in weights_by_key[k]
                        ]
                        for k in sorted_keys
                    },
                })
            settings.setValue(f"uv_unified_groups/{model_id}", json.dumps(payload))
            settings.sync()
        except Exception:
            pass



































