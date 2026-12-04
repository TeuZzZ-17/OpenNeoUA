"""Model textures of the workbench window: available textures, external import, structural replacement and loading."""

from __future__ import annotations

import copy
from pathlib import Path
from PySide6.QtCore import Qt
from PySide6.QtGui import QImage
from PySide6.QtWidgets import QDialog, QInputDialog, QMessageBox
from studio.assets.catalog import build_texture_catalog, classify_texture_assignment
from studio.assets.mapping import (
    build_material_block_clipboard,
    create_textured_area,
    MappingEditError,
    rewrite_block_texture_template,
)
from studio.formats.base_format import BaseObject
from studio.formats.sklt import SkltModel
from studio.rendering.geometry import GeometryClipboard, GeometryClipboardPolygon
from studio.formats.setbas import decode_texture
from studio.formats.images import load_png_matching_palette, parse_ilbm_file, TextureConvertError
from studio.ui.widgets import checker_thumbnail as _checker_thumbnail, crop_uv_region, TexturePickerDialog


class _UvTextureFilesMixin:
    def _available_model_textures(self) -> list[str]:
        family = self._family
        if family is None:
            return []
        archive = family.setbas_archive or self._setbas
        loaded = {str(name).casefold() for name in family.textures}
        return [
            entry.name for entry in build_texture_catalog(family, archive)
            if (
                entry.archive_resource is not None and entry.decodable
            ) or entry.name.casefold() in loaded
        ]

    def _available_model_animations(self) -> list[str]:
        family = self._family
        if family is None:
            return []
        return sorted(
            family.animations,
            key=lambda value: value.casefold())

    def _visual_texture_available(self, name: str) -> bool:
        family = self._family
        if family is None:
            return False
        if any(key.casefold() == str(name).casefold()
               for key in family.textures):
            return True
        archive = family.setbas_archive or self._setbas
        return bool(
            archive is not None
            and any(resource.decodable
                    for resource in archive.find(name, "ilbm.class")))

    def _ensure_model_texture_loaded(
            self, name: str, *, show_error: bool = True) -> str | None:
        family = self._family
        if family is None:
            return None
        existing = next((key for key in family.textures
                         if key.lower() == name.lower()), None)
        if existing is not None:
            return existing
        archive = family.setbas_archive or self._setbas
        if archive is None:
            return None
        cache_key = (id(archive), str(name).casefold())
        if cache_key in self._texture_preview_cache:
            cached = self._texture_preview_cache[cache_key]
            if cached is None or cached in family.textures:
                return cached
        resources = archive.find(name, "ilbm.class")
        resource = next((item for item in resources if item.decodable), None)
        if resource is None:
            self._texture_preview_cache[cache_key] = None
            return None
        try:
            image = decode_texture(archive, resource)
        except Exception as exc:
            self._texture_preview_cache[cache_key] = None
            if show_error:
                QMessageBox.warning(self, "Texture load failed", str(exc))
            return None
        family.textures[resource.resource_name] = image
        self._texture_preview_cache[cache_key] = resource.resource_name
        return resource.resource_name

    def _load_visual_texture_item(self, item) -> None:
        if item is None or self._family is None:
            return
        name = item.data(Qt.ItemDataRole.UserRole)
        if not name:
            return
        loaded_name = self._ensure_model_texture_loaded(
            name, show_error=False)
        if loaded_name is None:
            return
        qimage = self._texture_qimage(loaded_name)
        if qimage is not None and not qimage.isNull():
            item.setIcon(_checker_thumbnail(qimage))
            item.setToolTip(
                f"{name}\nDecoded lazily from the active texture sources.")

    def _texture_thumbnail_for_picker(self, name: str) -> QImage | None:
        image = self._texture_qimage(name)
        if image is not None:
            return image
        family = self._family
        if family is None:
            return None
        archive = family.setbas_archive or self._setbas
        if archive is None:
            return None
        resource = next(
            (item for item in archive.find(name, "ilbm.class")
             if item.decodable), None)
        if resource is None:
            return None
        try:
            decoded = decode_texture(archive, resource)
        except Exception:
            return None
        family.textures[resource.resource_name] = decoded
        return self._texture_qimage(resource.resource_name)

    def _binding_preview_frames(self, name: str, binding_kind: str):
        if binding_kind == "bmpanim":
            entry = self._animation_for_name(name)
            if entry is None:
                return []
            animation = entry[1]
            frames = []
            for frame in animation.frames:
                if not (0 <= frame.frame_id < len(animation.bitmap_names) and
                        0 <= frame.texcoords_id < len(animation.texcoord_groups)):
                    continue
                image = self._texture_thumbnail_for_picker(animation.bitmap_names[frame.frame_id])
                cropped = crop_uv_region(image, [animation.texcoord_groups[frame.texcoords_id]])
                if not cropped.isNull():
                    frames.append((cropped, frame.duration_ms))
            return frames
        image = self._texture_thumbnail_for_picker(name)
        groups = list(self.uv_editor.loop_uvs().values())
        cropped = crop_uv_region(image, groups)
        return [(cropped, 180)] if not cropped.isNull() else []

    def _choose_model_texture(self, names: list[str], current: str,
                              binding_kind: str = "ilbm") -> str | None:
        cache = {}
        def frames(name):
            if name not in cache:
                cache[name] = self._binding_preview_frames(name, binding_kind)
            return cache[name]
        external_loader = (
            lambda path: self._import_external_texture_file(
                path, current, binding_kind))
        dialog = TexturePickerDialog(
            names, current, lambda name: frames(name)[0][0] if frames(name) else None,
            self, frame_loader=frames, playback_speed=self.viewport.animation_speed,
            external_loader=external_loader)
        if dialog.exec() != QDialog.DialogCode.Accepted:
            self._notify("Texture selection cancelled.", 3000)
            return None
        return dialog.selected_name()

    def _unique_texture_name(self, base: str) -> str:
        """A family.textures key not already used, case-insensitively."""

        family = self._family
        used = {key.lower() for key in family.textures} if family else set()
        if base.lower() not in used:
            return base
        stem, _, suffix = base.rpartition(".")
        stem, suffix = (stem, suffix) if stem else (base, "")
        index = 2
        while True:
            candidate = f"{stem}_{index}.{suffix}" if suffix else f"{stem}_{index}"
            if candidate.lower() not in used:
                return candidate
            index += 1

    def _unique_animation_name(self, base: str) -> str:
        """A family.animations key not already used, case-insensitively."""

        family = self._family
        used = {key.lower() for key in family.animations} if family else set()
        if base.lower() not in used:
            return base
        stem, _, suffix = base.rpartition(".")
        stem, suffix = (stem, suffix) if stem else (base, "")
        index = 2
        while True:
            candidate = f"{stem}_{index}.{suffix}" if suffix else f"{stem}_{index}"
            if candidate.lower() not in used:
                return candidate
            index += 1

    def _import_external_texture_file(
            self, path: str, current: str, binding_kind: str = "ilbm") -> str:
        """Load a PNG or ILBM from outside the set for Replace Texture.

        An ILBM keeps its own embedded palette. A PNG must use only colors
        already in the replaced texture's palette (or the family's shared
        external palette) - the shared SET palette is never altered. For a
        bmpanim binding the picture replaces the single-frame animation's
        bitmap; a multi-bitmap animation cannot be targeted this way.
        """

        family = self._family
        if family is None:
            raise TextureConvertError("no model family is loaded")
        source = Path(path)

        reference_palette = None
        if binding_kind == "bmpanim":
            found = self._animation_for_name(current)
            if found is None:
                raise TextureConvertError(
                    f"animation {current} is not loaded")
            anim_name, anim = found
            distinct = {name.casefold() for name in anim.bitmap_names}
            if len(distinct) != 1:
                raise TextureConvertError(
                    f"{anim_name} has {len(distinct)} different frame "
                    "images; only a single-image animation can be "
                    "replaced with an external texture")
            loaded_bitmap = self._ensure_model_texture_loaded(
                anim.bitmap_names[0], show_error=False)
            reference_palette = (
                (family.textures[loaded_bitmap].palette if loaded_bitmap
                 else None) or family.external_palette)
        else:
            loaded_current = self._ensure_model_texture_loaded(
                current, show_error=False)
            current_image = (family.textures.get(loaded_current)
                             if loaded_current else None)
            reference_palette = (
                (current_image.palette if current_image else None)
                or family.external_palette)

        if source.suffix.lower() in (".ilbm",):
            image = parse_ilbm_file(source)
            if image.palette is None:
                raise TextureConvertError(
                    f"{source.name} has no CMAP palette")
        elif source.suffix.lower() == ".png":
            if not reference_palette:
                raise TextureConvertError(
                    "no palette available to match the PNG against "
                    "(replace a decoded texture, or load a SET with a "
                    "palette, first)")
            image = load_png_matching_palette(source, reference_palette)
        else:
            raise TextureConvertError(
                f"unsupported file type: {source.suffix or source.name}")

        texture_name = self._unique_texture_name(source.stem.upper() + ".ILBM")
        family.textures[texture_name] = image

        if binding_kind != "bmpanim":
            return texture_name

        new_anim = copy.deepcopy(anim)
        new_anim.bitmap_names = [texture_name] * len(anim.bitmap_names)
        new_anim.source_name = str(source)
        new_anim.new_file = True
        new_anim_name = self._unique_animation_name(
            source.stem.upper() + ".ANM")
        family.animations[new_anim_name] = new_anim
        return new_anim_name

    def _choose_texture_binding_group(self, groups):
        if len(groups) == 1:
            return groups[0]
        labels = [
            f"{len(group.bindings)} block(s) {group.binding_slot}: "
            f"{group.binding_name} "
            f"({group.binding_kind}, {len(group.affected_polys)} polygons)"
            for group in groups
        ]
        selected, accepted = QInputDialog.getItem(
            self, "Choose texture binding",
            "Replace which logical material binding?",
            labels, 0, False)
        if not accepted:
            return None
        return groups[labels.index(selected)]

    def _replace_selected_texture_structurally(
            self, owner: str, group, bindings,
            loaded_name: str) -> bool:
        """Split shared AMESH mappings so only selected POL2s are retargeted."""

        fam_obj = self._owner_to_obj.get(owner)
        if fam_obj is None:
            return False
        reason = self._geometry_writer_reason(owner, fam_obj)
        if reason:
            self._notify(f"Load Texture refused: {reason}.", 8000)
            return False
        before = self._capture_topology_state(owner)
        if before is None:
            return False
        had_topology_original = owner in self._topology_original
        had_geom_original = owner in self._geom_original
        previous_geom_original = copy.deepcopy(
            self._geom_original.get(owner))
        had_dirty = owner in self._geom_dirty
        previous_dirty = self._geom_dirty.get(owner)
        previous_undo = list(self._edit_undo_stack)
        previous_redo = list(self._edit_redo_stack)
        try:
            self._topology_original.setdefault(
                owner, copy.deepcopy(before))
            blocks = fam_obj.base_object.ades
            split_count = 0
            for binding in bindings:
                if not (0 <= binding.block_index < len(blocks)):
                    raise MappingEditError(
                        "the selected material block no longer exists")
                block = blocks[binding.block_index]
                selected = set(binding.selected_polys)
                selected_positions = [
                    index for index, entry in enumerate(block.atts)
                    if entry.poly_id in selected
                ]
                if not selected_positions:
                    raise MappingEditError(
                        "the selected segment is no longer in its material")
                new_template = rewrite_block_texture_template(
                    block, loaded_name, binding.binding_slot)
                if len(selected_positions) == len(block.atts):
                    getattr(block, binding.binding_slot).name = loaded_name
                    block.source_objt_bytes = new_template
                    continue
                if (block.class_id or "").casefold() != "amesh.class":
                    raise MappingEditError(
                        "only AMESH material blocks can be split by segment")
                atts_only = bool(
                    block.texture is not None
                    and block.texture.kind == "bmpanim"
                    and not block.olpl)
                if not atts_only and len(block.atts) != len(block.olpl):
                    raise MappingEditError(
                        "the shared material has ambiguous ATTS/OLPL counts")
                selected_set = set(selected_positions)
                clone = copy.deepcopy(block)
                clone.atts = [
                    copy.deepcopy(block.atts[index])
                    for index in selected_positions]
                clone.olpl = (
                    [] if atts_only else [
                        copy.deepcopy(block.olpl[index])
                        for index in selected_positions])
                block.atts = [
                    entry for index, entry in enumerate(block.atts)
                    if index not in selected_set]
                if not atts_only:
                    block.olpl = [
                        uvs for index, uvs in enumerate(block.olpl)
                        if index not in selected_set]
                getattr(clone, binding.binding_slot).name = loaded_name
                clone.source_objt_bytes = new_template
                blocks.append(clone)
                split_count += 1

            self._refresh_object_material_faces(fam_obj)
            self._selected_owner = owner
            self._selected_polys = set(group.selected_polys)
            self._selected_poly = min(
                self._selected_polys,
                default=self._selected_poly)
            self.viewport.refresh_family_materials()
            self._rebuild_workbench(self._family, owner)
            self._refresh_fx_elements()
            self.viewport.set_selected_owner(owner)
            self.viewport.set_selected_polygon(self._selected_poly)
            self.viewport.set_highlight_polys(self._selected_polys)
            self._on_geometry_edited(owner)
            after = self._capture_topology_state(owner)
            if after is None:
                raise MappingEditError(
                    "the segment-scoped texture edit could not be verified")
            self._record_edit_command({
                "kind": "topology",
                "owner": owner,
                "before": before,
                "after": after,
                "label": "segment texture assignment",
            })
            self._fill_polygon_inspector(self._selected_poly)
            self._sync_geometry_save_controls()
            self._update_editor_status()
            self._sync_editor_context()
            message = (
                f"{len(group.selected_polys)} selected polygon(s) changed"
                + (f"; {split_count} shared material block(s) isolated."
                   if split_count else "."))
            self.statusBar().showMessage(message, 9000)
            self._log(f"Load Texture: {message}")
            return True
        except Exception as exc:
            self._restore_topology_state(owner, before)
            if not had_topology_original:
                self._topology_original.pop(owner, None)
            if had_geom_original:
                self._geom_original[owner] = previous_geom_original
            else:
                self._geom_original.pop(owner, None)
            if had_dirty:
                self._geom_dirty[owner] = previous_dirty
            else:
                self._geom_dirty.pop(owner, None)
            self._edit_undo_stack[:] = previous_undo
            self._edit_redo_stack[:] = previous_redo
            self._notify(
                f"Load Texture failed and was rolled back: {exc}.", 9000)
            return False

    def _add_textured_face(self, position=None) -> None:
        """Place a textured quad using the existing geometry preview and undo."""
        session, owner, obj = self._geometry_context()
        if (not self._editing_allowed() or session is None or obj is None
                or session.selection or self._selected_polys
                or self.viewport.paste_preview_active or session.modal_active):
            return
        reason = self._geometry_writer_reason(owner, obj)
        if reason:
            self._notify(f"Add Texture refused: {reason}.", 7000)
            return
        family = self._family
        model = session.model
        resources = self._capture_family_resource_state(family)
        try:
            chosen = self._choose_model_texture(self._available_model_textures(), "")
            if not chosen:
                return
            name = self._ensure_model_texture_loaded(chosen)
            if name is None:
                raise MappingEditError(f"{chosen} could not be decoded")
            image = family.textures[name]
            extent = max((max(axis) - min(axis) for axis in zip(*model.points)),
                         default=0.0)
            half = 0.05 * max(10.0, extent)
            scale = max(image.width, image.height, 1)
            x = half * image.width / scale
            y = half * image.height / scale
            points = ((-x, -y, 0.0), (-x, y, 0.0),
                      (x, y, 0.0), (x, -y, 0.0))
            uvs = ((0, 0), (0, 255), (255, 255), (255, 0))
            indices = (0, 1, 2, 3)
            block = create_textured_area(name, uvs)
            source = copy.copy(obj)
            source.base_object = BaseObject(ades=[block])
            source.skeleton = SkltModel(points=list(points), polygons=[list(indices)])
            material = build_material_block_clipboard(family, source, 0)
            polygon = GeometryClipboardPolygon(
                -1, indices, 0, block.color_val, block.shade_val,
                block.tracy_val, 0, uvs, False, "area.class", block)
            clipboard = GeometryClipboard(
                owner, id(model), model.source_name, points, points,
                (0.0, 0.0, 0.0), (), (polygon,), (material,))
        except (MappingEditError, ValueError) as exc:
            self._notify(f"Add Texture refused: {exc}.", 7000)
            return
        finally:
            self._restore_family_resource_state(family, resources)
        self._start_geometry_placement(
            "copy", clipboard, name, position=position, store_copy=True)

    def _load_model_texture(self) -> None:
        if not self._require_editing("Load Texture"):
            return
        if self._mapping_index is None or self._workbench_obj is None:
            return
        requested = self._resolved_geometry_polys()
        if not requested:
            requested = {
                poly_id for poly_id in self._selected_polys
                if 0 <= poly_id < self._mapping_index.poly_count
            }
        if not requested and self._selected_poly is not None:
            requested = {self._selected_poly}
        selected_classification = classify_texture_assignment(
            self._mapping_index, requested)
        if selected_classification.skipped:
            reason_labels = {
                "unmapped": (
                    "has no ATTS material mapping in the BASE file"),
                "duplicate-mapped": (
                    "has more than one material mapping"),
                "invalid": "is not a valid polygon",
                "material has no texture": (
                    "uses a color-only material with no texture binding"),
                "material has no valid polygons": (
                    "belongs to an invalid material block"),
                "material overlaps duplicate mapping": (
                    "belongs to an ambiguous shared material"),
            }
            details = [
                f"Polygon #{poly_id}: "
                f"{reason_labels.get(reason, reason)}."
                for poly_id, reason in selected_classification.skipped[:12]
            ]
            remaining = len(selected_classification.skipped) - len(details)
            if remaining:
                details.append(f"...and {remaining} more polygon(s).")
            if selected_classification.groups:
                summary = (
                    "Some selected segments cannot have their texture "
                    "replaced and will be left unchanged.")
            else:
                summary = (
                    "The selected segment(s) cannot have their texture "
                    "replaced. The engine data contains no compatible texture "
                    "binding to change.")
            QMessageBox.warning(
                self, "Texture cannot be replaced",
                summary + "\n\n" + "\n".join(details)
                + "\n\nNo unsupported material data was modified.")
        if not selected_classification.groups:
            return
        group = self._choose_texture_binding_group(
            list(selected_classification.groups))
        if group is None:
            self._notify("Texture binding selection cancelled.", 3000)
            return
        names = (
            self._available_model_animations()
            if group.binding_kind == "bmpanim"
            else self._available_model_textures())
        if not names:
            QMessageBox.information(
                self, "No textures available",
                "No compatible decoded texture or animation binding is "
                "available in this family or SET.BAS.")
            return
        owner = self._workbench_obj.owner_path
        current = group.binding_name
        chosen = self._choose_model_texture(
            names, current, group.binding_kind)
        if not chosen:
            return
        if group.binding_kind == "bmpanim":
            loaded_name = next((
                name for name in self._family.animations
                if name.casefold() == chosen.casefold()
            ), None)
        else:
            loaded_name = self._ensure_model_texture_loaded(chosen)
        if loaded_name is None:
            QMessageBox.warning(
                self, "Texture load failed",
                f"{chosen} could not be decoded from the loaded sources.")
            return
        bindings = {
            (binding.block_index, binding.binding_slot): binding
            for binding in group.bindings
        }
        affected_polys = set(group.affected_polys)
        before = {
            (owner, binding.block_index, binding.binding_slot):
            getattr(binding.block, binding.binding_slot).name
            for binding in bindings.values()
        }
        changes = {
            key: loaded_name for key, old_name in before.items()
            if old_name.casefold() != loaded_name.casefold()
        }
        if not changes:
            self._notify(
                "Every selected compatible section already uses that resource.",
                         3500)
            return
        changed_bindings = [
            binding for binding in bindings.values()
            if (owner, binding.block_index, binding.binding_slot) in changes
        ]
        structural_needed = any(
            len(binding.selected_polys)
            < len(getattr(binding.block, "atts", ()))
            for binding in changed_bindings)
        if structural_needed:
            self._replace_selected_texture_structurally(
                owner, group, changed_bindings, loaded_name)
            return
        if not self._apply_texture_history(changes):
            self._notify(
                "Texture replacement failed; the binding was left unchanged.",
                7000)
            return
        after = {
            key: getattr(
                self._owner_to_obj[key[0]].base_object.ades[key[1]],
                key[2]).name
            for key in before
        }
        self._selected_polys = set(group.selected_polys)
        self.viewport.set_highlight_polys(self._selected_polys)
        self._record_edit_command({
            "kind": "texture",
            "before": before,
            "after": after,
            "label": "texture binding assignment",
        })
        self._fill_polygon_inspector(self._selected_poly)
        self._sync_geometry_save_controls()
        self._update_editor_status()
        self._sync_editor_context()
        changed_blocks = len(changes)
        changed_polygons = len(affected_polys)
        skipped = len(selected_classification.skipped)
        message = (
            f"{changed_blocks} material block(s) changed, "
            f"{changed_polygons} polygon(s) affected, "
            f"{skipped} incompatible polygon(s) skipped.")
        self.statusBar().showMessage(message, 9000)
        self._log(f"Load Texture: {message}")
