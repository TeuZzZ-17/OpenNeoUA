"""AssemblyWindow mixin: Set.BAS browser: VP table, resource tree, previews of bases, textures, skeletons and animations, exports."""

from __future__ import annotations

from PySide6.QtCore import Qt
from PySide6.QtGui import QImage
from PySide6.QtWidgets import (
    QApplication,
    QDialog,
    QFileDialog,
    QFrame,
    QLabel,
    QMessageBox,
    QPushButton,
    QScrollArea,
    QTreeWidgetItem,
    QVBoxLayout,
)
from pathlib import Path
from studio.assets.family import (
    family_object_has_animation,
    load_asset_family,
    load_manual_family,
)
from studio.assets.visproto import (
    VPEmbeddedError,
    VPTable,
    normalize_base_name,
    normalize_skeleton_name,
    reconstruct_embedded_vps,
)
from studio.exchange.portable import same_path
from studio.formats.base_format import BaseParseError
from studio.formats.setbas import SetBasArchive, SetBasError, read_setbas
from studio.ui.sorting import SortableTreeItem
from studio.ui.widgets import (
    checker_thumbnail as _checker_thumbnail,
    qimage_from_ilbm as _qimage_from_ilbm,
)
from studio.workbench.common import _BAS_CLASS_LABELS, _BAS_KIND_ROLE, _BAS_NAME_ROLE


class _SetBasBrowserMixin:

    def open_setbas(self, path: str | Path) -> None:
        try:
            archive = read_setbas(path)
        except SetBasError as exc:
            QMessageBox.warning(
                self, "SET.BAS parse failed",
                f"No file was modified.\n\n{exc}",
            )
            self.statusBar().showMessage("SET.BAS parse failed")
            return
        if not self._confirm_discard_geometry():
            return
        self._clear_entity_sound_context()
        previous_archive = self._setbas
        self._texture_preview_cache.clear()
        self._setbas = archive
        self._setbas_preview_cache = None
        self._sync_close_archive_action()
        self._set_document_title(archive.path)
        self._load_vp_table(archive)
        self._fill_setbas(archive)
        # Keep archive-only ILBMs visible even when no SKLT resource can be
        # previewed into an AssetFamily.
        self._fill_textures(None)
        self._raise_setbas_tab()
        census = archive.census()
        summary = ", ".join(f"{count} {cls}" for cls, count in census.items())
        self.statusBar().showMessage(
            f"SET.BAS provider active: {archive.path} "
            f"({len(archive.resources)} resources: {summary})"
        )
        self._log(
            f"SET.BAS provider loaded: {archive.path} "
            f"({len(archive.resources)} resources)"
        )
        # A loose model stays open when the set changes. A model that is a resource of the
        # previous SET.BAS belongs to that set, so the new set shows its own first model.
        keeps_model = bool(self._family and self._family.base_path)
        if keeps_model and previous_archive is not None:
            keeps_model = not same_path(Path(self._family.base_path), Path(previous_archive.path))
        if keeps_model:
            # Re-resolve the current family with the archive as fallback.
            self.open_base(self._family.base_path, confirm_discard=False)
            # The archive is the file the user just opened, so keep its path
            # visible after the internal family refresh.
            self._set_document_title(archive.path)
        else:
            # Changing set must not replace the model being edited.
            self._preview_first_setbas_base()
        synchronize = getattr(self, '_sync_imported_set', None)
        if synchronize is not None:
            synchronize(archive.path)

    def _set_vp_table(
            self, table: VPTable | None, source: str) -> None:
        self._vp_table = table
        self._vp_source = source
        label = getattr(self, "vp_source_label", None)
        if label is not None:
            count = len(table) if table is not None else 0
            label.setText(
                f"VP source: {source}"
                + (f" ({count} slots)" if table is not None else ""))
            issues = self._vp_validation_issues()
            label.setToolTip("\n".join(issues) if issues else
                             "Read-only VP IDs reconstructed from the "
                             "embedded visproto.base; IDs are zero-based.")
        self._sync_vp_controls()

    def _load_vp_table(self, archive: SetBasArchive) -> None:
        """Reconstruct the read-only VP table embedded in SET.BAS."""

        self._vp_embedded = None
        self._vp_source_path = Path(archive.path)
        try:
            self._vp_embedded = reconstruct_embedded_vps(archive.path)
        except (VPEmbeddedError, BaseParseError, OSError, ValueError) as exc:
            self._log(f"VP table: embedded reconstruction unavailable: {exc}")

        table = None
        source = "unavailable"
        if self._vp_embedded is not None:
            table = self._vp_embedded.as_table()
            source = "embedded visproto.base"
        self._set_vp_table(table, source)
        self._log(f"VP table: {source}")

    def _vp_base_skeletons(self) -> dict[str, set[str]]:
        values: dict[str, set[str]] = {}
        embedded = self._vp_embedded
        if embedded is None:
            return values
        for entry in embedded.entries:
            base_key = normalize_base_name(entry.base_name)
            skeleton_key = normalize_skeleton_name(entry.skeleton_name)
            if skeleton_key:
                values.setdefault(base_key, set()).add(skeleton_key)
        return values

    def _vp_text_for_base(self, base_name: str) -> str:
        table = self._vp_table
        if table is None:
            return "?"
        indices = table.vps_for_base(base_name)
        return ", ".join(str(index) for index in indices)

    def _vp_text_for_skeleton(self, skeleton_name: str) -> str:
        table = self._vp_table
        if table is None or self._vp_embedded is None:
            return "?"
        target = normalize_skeleton_name(skeleton_name)
        by_base = self._vp_base_skeletons()
        indices = []
        ambiguous = False
        for entry in table:
            candidates = by_base.get(normalize_base_name(entry.base_name), set())
            if target not in candidates:
                continue
            if len(candidates) != 1:
                ambiguous = True
            else:
                indices.append(entry.index)
        if ambiguous:
            return "?"
        return ", ".join(str(index) for index in indices)

    def _vp_validation_issues(self) -> list[str]:
        table = self._vp_table
        if table is None:
            return ["VP table unavailable."]
        issues = []
        seen: dict[str, list[int]] = {}
        for entry in table:
            seen.setdefault(
                normalize_base_name(entry.base_name), []).append(entry.index)
        duplicates = {
            name: slots for name, slots in seen.items()
            if len(slots) > 1 and name != "dummy.base"
        }
        if duplicates:
            sample = ", ".join(
                f"{name} ({','.join(map(str, slots))})"
                for name, slots in list(duplicates.items())[:5])
            issues.append(f"Duplicate non-dummy BASE assignments: {sample}.")
        if self._vp_embedded is None:
            issues.append(
                "Embedded BASE availability cannot be validated.")
        else:
            available = {
                normalize_base_name(entry.base_name)
                for entry in self._vp_embedded.entries
            }
            missing = [
                entry for entry in table
                if normalize_base_name(entry.base_name) not in available
            ]
            if missing:
                sample = ", ".join(
                    f"VP {entry.index}: {entry.base_name}"
                    for entry in missing[:8])
                issues.append(f"Missing BASE entries: {sample}.")
        return issues

    def _current_vp_base_candidates(self) -> list[str]:
        item = self.setbas_tree.currentItem()
        table = self._vp_table
        if item is None or table is None:
            return []
        kind = item.data(0, _BAS_KIND_ROLE)
        name = item.data(0, _BAS_NAME_ROLE) or item.text(0)
        if kind == "base":
            return [str(name)]
        if kind != "sklt.class" or self._vp_embedded is None:
            return []
        target = normalize_skeleton_name(str(name))
        by_base = self._vp_base_skeletons()
        candidates = []
        for entry in table:
            base_name = entry.base_name
            skeletons = by_base.get(normalize_base_name(base_name), set())
            if target in skeletons and base_name not in candidates:
                candidates.append(base_name)
        return candidates

    def _sync_vp_controls(self) -> None:
        table = self._vp_table
        table_available = table is not None and bool(len(table))
        item = self.setbas_tree.currentItem() \
            if hasattr(self, "setbas_tree") else None
        kind = item.data(0, _BAS_KIND_ROLE) if item is not None else None
        selected_name = "-"
        if item is not None and kind != "group":
            selected_name = str(
                item.data(0, _BAS_NAME_ROLE) or item.text(0) or "-")
        candidates = self._current_vp_base_candidates() \
            if table_available and item is not None else []
        if hasattr(self, "vp_selected_base_label"):
            self.vp_selected_base_label.setText(selected_name)
            if not candidates:
                self.vp_current_label.setText("-")
            elif len(candidates) == 1:
                base_name = candidates[0]
                indices = table.vps_for_base(base_name)
                self.vp_current_label.setText(
                    ", ".join(map(str, indices)) or "not assigned")
            else:
                self.vp_current_label.setText(
                    "multiple embedded VP parents")
        base_selected = self._setbas is not None and kind == "base"
        extract_total = (len(self._setbas_selected_resources())
                         + len(self._selected_setbas_base_names())
                         if self._setbas is not None else 0)
        base_names = (self._selected_setbas_base_names()
                      if self._setbas is not None else [])
        self.setbas_extract_button.setText(
            f"Extract File ({extract_total})" if extract_total > 1
            else "Extract File")
        self.setbas_extract_button.setEnabled(extract_total > 0)
        onua_button = getattr(self, "setbas_onua_button", None)
        if onua_button is not None:
            onua_button.setText(
                f"Export Model as Archive (.ONUA) ({len(base_names)})"
                if len(base_names) > 1
                else "Export Model as Archive (.ONUA)")
            onua_button.setEnabled(bool(base_names))
        export_model_button = getattr(
            self, "setbas_export_model_button", None)
        if export_model_button is not None:
            export_model_button.setText(
                f"Export Model ({len(base_names)})"
                if len(base_names) > 1 else "Export Model")
            export_model_button.setEnabled(bool(base_names))
        edit_dependencies = getattr(
            self, "setbas_edit_dependencies_button", None)
        if edit_dependencies is not None:
            edit_dependencies.setEnabled(base_selected)

    def _raise_setbas_tab(self) -> None:
        """Bring the primary BAS panel to the front after loading it."""

        # La selezione dall'Entity List carica il SET.BAS senza cambiare tab.
        if getattr(self, "_entity_loading", False):
            return
        right_tabs = getattr(self, "_right_tabs", None)
        panel = getattr(self, "_setbas_panel", None)
        if right_tabs is not None and panel is not None:
            right_tabs.setCurrentWidget(panel)
            panel.setCurrentWidget(self._bas_panel)

    def _filter_setbas_tree(self, text: str) -> None:
        text = text.strip().lower()
        for i in range(self.setbas_tree.topLevelItemCount()):
            group = self.setbas_tree.topLevelItem(i)
            group_hit = any(
                text in group.text(column).lower()
                for column in range(self.setbas_tree.columnCount()))
            any_child = False
            for j in range(group.childCount()):
                child = group.child(j)
                hit = (not text) or group_hit \
                    or any(
                        text in child.text(column).lower()
                        for column in range(
                            self.setbas_tree.columnCount()))
                child.setHidden(not hit)
                any_child = any_child or hit
            group.setHidden(bool(text) and not any_child and not group_hit)
            if text and any_child:
                group.setExpanded(True)

    def _fill_setbas(self, archive: SetBasArchive) -> None:
        self.setbas_tree.clear()
        census = archive.census()
        groups: dict[str, QTreeWidgetItem] = {}
        class_ids = ["base.class"] + [
            class_id for class_id in census
            if class_id.casefold() != "base.class"
        ] + ["other/unknown"]
        for class_id in class_ids:
            item = SortableTreeItem([_BAS_CLASS_LABELS.get(
                class_id.casefold(), class_id), "", ""])
            # Category rows are expand/collapse controls, not resources.  Keep
            # them out of the selection model so Qt does not draw the accent
            # focus stripe over the branch arrow.
            item.setFlags(item.flags() & ~Qt.ItemFlag.ItemIsSelectable)
            item.setData(0, _BAS_KIND_ROLE, "group")
            item.setData(0, _BAS_NAME_ROLE, class_id)
            groups[class_id] = item
            self.setbas_tree.addTopLevelItem(item)

        base_names = []
        if self._vp_table is not None:
            base_names.extend(
                entry.base_name for entry in self._vp_table)
        if self._vp_embedded is not None:
            base_names.extend(
                entry.base_name for entry in self._vp_embedded.entries)
        unique_bases = []
        seen_bases = set()
        for base_name in base_names:
            key = normalize_base_name(base_name)
            if key in seen_bases:
                continue
            seen_bases.add(key)
            unique_bases.append(base_name)
        embedded_names = (
            {
                normalize_base_name(entry.base_name)
                for entry in self._vp_embedded.entries
            }
            if self._vp_embedded is not None else set())
        for base_name in unique_bases:
            normalized = normalize_base_name(base_name)
            payload = "BASE object"
            if self._vp_embedded is not None \
                    and normalized not in embedded_names:
                payload += " (missing)"
            row = SortableTreeItem([
                base_name, payload, self._vp_text_for_base(base_name)])
            for column in range(3):
                row.setTextAlignment(
                    column,
                    Qt.AlignmentFlag.AlignLeft
                    | Qt.AlignmentFlag.AlignVCenter)
            row.setData(0, _BAS_KIND_ROLE, "base")
            row.setData(0, _BAS_NAME_ROLE, base_name)
            groups["base.class"].addChild(row)

        for resource in archive.resources:
            group = groups.get(resource.class_id,
                               groups.get("other/unknown"))
            row = SortableTreeItem([
                resource.resource_name,
                resource.display_payload + (" (unsupported class)"
                                            if not resource.decodable
                                            and not resource.error else ""),
                (self._vp_text_for_skeleton(resource.resource_name)
                 if resource.class_id.casefold() == "sklt.class" else ""),
            ])
            if resource.error:
                row.setText(1, f"ERROR: {resource.error}")
            for column in range(3):
                row.setTextAlignment(
                    column,
                    Qt.AlignmentFlag.AlignLeft
                    | Qt.AlignmentFlag.AlignVCenter,
                )
            row.setData(0, Qt.ItemDataRole.UserRole, resource.index)
            row.setData(
                0, _BAS_KIND_ROLE, resource.class_id.casefold())
            row.setData(0, _BAS_NAME_ROLE, resource.resource_name)
            group.addChild(row)
        for class_id, item in groups.items():
            noun = "BASE objects" if class_id == "base.class" \
                else "resources"
            item.setText(1, f"{item.childCount()} {noun}")
            for column in range(3):
                item.setTextAlignment(
                    column,
                    Qt.AlignmentFlag.AlignLeft
                    | Qt.AlignmentFlag.AlignVCenter,
                )
            if item.childCount() == 0:
                index = self.setbas_tree.indexOfTopLevelItem(item)
                self.setbas_tree.takeTopLevelItem(index)
        self.setbas_tree.collapseAll()
        self.setbas_runtime_loose_button.setEnabled(True)
        self.export_runtime_loose_action.setEnabled(True)
        self._sync_vp_controls()

    @staticmethod
    def _resource_names_match(left: str, right: str) -> bool:
        """Compare archive/dependency names without assuming one path style."""

        def variants(value: str) -> set[str]:
            normalized = str(value or "").strip().replace("\\", "/").casefold()
            if not normalized:
                return set()
            return {normalized, normalized.rsplit("/", 1)[-1]}

        return bool(variants(left).intersection(variants(right)))

    def _setbas_preview_family(self):
        """Return the archive family used by BASE/SKLT/VANM previews."""

        if self._setbas is None:
            return None
        archive_path = Path(self._setbas.path)
        if self._family is not None \
                and self._family.base_path == archive_path:
            return self._family
        cached = getattr(self, "_setbas_preview_cache", None)
        if cached is not None and cached[0] is self._setbas:
            return cached[1]
        return load_asset_family(
            archive_path, self._extra_roots, {}, self._setbas)

    def _animation_owners(self, family, animation_name: str) -> list[str]:
        owners: list[str] = []
        for fam_obj in family.all_objects():
            base_object = getattr(fam_obj, "base_object", None)
            for block in (visual for ade in getattr(base_object, "ades", ())
                          for visual in ade.iter_visual_blocks()):
                for texture in (getattr(block, "texture", None),
                                getattr(block, "tracy_texture", None)):
                    if texture is None \
                            or str(getattr(texture, "kind", "")).casefold() \
                            != "bmpanim":
                        continue
                    if self._resource_names_match(
                            getattr(texture, "name", ""), animation_name):
                        if fam_obj.owner_path not in owners:
                            owners.append(fam_obj.owner_path)
                        break
        return owners

    def _preview_setbas_animation(self, resource) -> None:
        """Preview a VANM on its model, including nested particle stages."""

        if self._setbas is None or resource is None:
            return
        try:
            family = self._setbas_preview_family()
        except Exception as exc:
            QMessageBox.warning(
                self, "Animation preview failed",
                f"{resource.resource_name} could not be loaded.\n\n{exc}")
            return
        if family is None:
            return

        animation_name = next((
            name for name in family.animations
            if self._resource_names_match(name, resource.resource_name)
        ), None)
        owners = self._animation_owners(family, resource.resource_name)
        if animation_name is None:
            QMessageBox.information(
                self, "Animation preview unavailable",
                f"{resource.resource_name} is embedded in SET.BAS, but no "
                "valid animation could be decoded from it.")
            self._raise_setbas_tab()
            return

        if not owners:
            from studio.assets.family import animation_preview_family
            try:
                preview = animation_preview_family(family, animation_name)
            except ValueError as exc:
                self.statusBar().showMessage(str(exc), 8000)
                return
            self._setbas_preview_cache = self._setbas, family
            self._set_family(preview)
            self._raise_setbas_tab()
            return

        owner = (self._selected_owner if self._selected_owner in owners
                 else owners[0])
        if family is not self._family:
            self._set_family(family)
        self._select_owner(owner, preserve_asset_selection=True)
        self._apply_selected_children_scope()
        self._sync_animation_controls()
        if not self.viewport.has_animation:
            self.statusBar().showMessage(
                f"Animation {animation_name} is not available in the "
                "selected model preview.", 8000)
            self._raise_setbas_tab()
            return
        self._raise_setbas_tab()
        self.statusBar().showMessage(
            f"Previewing {animation_name} on {owner}", 8000)

    def _preview_setbas_item_on_activation(self, current) -> None:
        """Preview a supported BAS row."""

        if current is None or self._setbas is None \
                or self._setbas_preview_active:
            return
        kind = current.data(0, _BAS_KIND_ROLE)
        if kind not in ("base", "sklt.class", "ilbm.class",
                        "bmpanim.class"):
            return
        self._setbas_preview_active = True
        try:
            self.play_button.setChecked(False)
            self._preview_setbas_resource(current)
        finally:
            self._setbas_preview_active = False

    def _on_setbas_item_clicked(self, item, _column: int) -> None:
        if item.data(0, _BAS_KIND_ROLE) == "base" and len(self.setbas_tree.selectedItems()) == 1:
            self._preview_setbas_item_on_activation(item)

    def _on_setbas_item_double_clicked(self, item, _column: int) -> None:
        if item is None:
            return
        kind = item.data(0, _BAS_KIND_ROLE)
        index = item.data(0, Qt.ItemDataRole.UserRole)
        if kind == "base":
            return
        if index is not None:
            self.setbas_tree.setCurrentItem(item)
            self._preview_setbas_item_on_activation(item)
            return
        # Class/group rows keep QTreeWidget's normal expand/collapse.
        self._sync_vp_controls()

    def _preview_first_setbas_base(self) -> None:
        """Open the BASE group and preview its first complete model."""
        for group_index in range(self.setbas_tree.topLevelItemCount()):
            group = self.setbas_tree.topLevelItem(group_index)
            group_class = group.data(0, _BAS_NAME_ROLE) or group.text(0)
            if str(group_class).casefold() == "base.class" and group.childCount():
                group.setExpanded(True)
                item = group.child(0)
                self.setbas_tree.setCurrentItem(item)
                self.setbas_tree.scrollToItem(item)
                # Selecting a row no longer previews it (a click only selects): open it here.
                self._preview_setbas_item_on_activation(item)
                return

    def _toggle_list_animation(self) -> None:
        """Use the same Play/Pause command from both resource lists."""
        if self.play_button.isEnabled():
            self.play_button.setChecked(not self.play_button.isChecked())

    def _play_setbas_item(self, item) -> None:
        if item is None:
            return
        self.setbas_tree.setCurrentItem(item)
        self._toggle_list_animation()

    def _setbas_item_has_animation(self, item) -> bool:
        if item is None or self._setbas is None:
            return False
        kind = item.data(0, _BAS_KIND_ROLE)
        if kind not in ("base", "sklt.class", "bmpanim.class"):
            return False
        family = self._setbas_preview_family()
        if family is None:
            return False
        name = item.data(0, _BAS_NAME_ROLE) or item.text(0)
        if kind == "bmpanim.class":
            return any(self._resource_names_match(key, name) and value.frames
                       for key, value in family.animations.items())
        if kind == "base":
            _family, target, _offset = self._resolve_setbas_base(name)
            objects = [target] if target is not None else []
        else:
            objects = [obj for obj in family.all_objects()
                       if obj.skeleton is not None and self._resource_names_match(
                           obj.base_object.skeleton_name, name)]
        return any(family_object_has_animation(family, obj) for obj in objects)

    def _setbas_palette(self):
        """Palette for embedded VBMP previews and conversions."""

        if self._setbas is None:
            return None, ""
        from studio.formats.images import parse_pal_file
        from studio.assets.setbas_export import find_external_palette
        from studio.formats.images import (
            BUILTIN_FALLBACK_CMAP,
            BUILTIN_PALETTE_SOURCE,
            cmap_to_palette,
        )

        palette_path = find_external_palette(Path(self._setbas.path))
        if palette_path is not None:
            palette = parse_pal_file(palette_path)
            if palette is not None:
                return palette, str(palette_path)
        return cmap_to_palette(BUILTIN_FALLBACK_CMAP), BUILTIN_PALETTE_SOURCE

    def _preview_setbas_resource(self, item=None) -> None:
        """Preview the selected BASE, embedded SKLT or ILBM resource."""

        if self._setbas is None:
            return
        item = item or self.setbas_tree.currentItem()
        if item is None:
            QMessageBox.information(
                self, "No resource selected",
                "Select a BASE, SKLT skeleton or ILBM/VBMP texture first.")
            return
        kind = item.data(0, _BAS_KIND_ROLE)
        if kind == "base":
            base_name = item.data(0, _BAS_NAME_ROLE) or item.text(0)
            self._preview_setbas_base(str(base_name))
            return
        index = item.data(0, Qt.ItemDataRole.UserRole)
        if index is None:
            QMessageBox.information(
                self, "No resource selected",
                "Select a BASE, SKLT skeleton or ILBM/VBMP texture first.")
            return
        resource = self._setbas.resources[index]
        class_id = resource.class_id.lower()
        if class_id == "sklt.class":
            self._preview_setbas_skeleton(resource=resource)
            return
        if class_id == "ilbm.class":
            self._preview_setbas_texture(resource)
            return
        if class_id == "bmpanim.class":
            self._preview_setbas_animation(resource)
            return
        QMessageBox.information(
            self,
            "Preview unavailable",
            f"{resource.resource_name} is {resource.class_id}.\n\n"
            "Preview supports BASE objects, SKLT skeletons, VANM "
            "animations and ILBM/VBMP textures.",
        )

    def _resolve_setbas_base(self, base_name: str):
        """Return the family/object proven by the VP-to-OBJT mapping."""

        if self._setbas is None:
            return None, None, None
        archive_path = Path(self._setbas.path)
        try:
            if self._family is not None \
                    and self._family.base_path == archive_path:
                family = self._family
            else:
                family = load_asset_family(
                    archive_path, self._extra_roots, {}, self._setbas)
        except Exception as exc:
            QMessageBox.warning(
                self, "BASE preview failed",
                f"{base_name} could not be loaded.\n\n{exc}")
            return None, None, None

        source_offset = None
        if self._vp_embedded is not None:
            entry = next((candidate for candidate in self._vp_embedded.entries
                          if candidate.normalized_base
                          == normalize_base_name(base_name)), None)
            if entry is not None and entry.source_objt_offset >= 0:
                source_offset = entry.source_objt_offset
        target = self._resolve_family_base_object(
            family, base_name, source_offset)
        return family, target, source_offset

    @staticmethod
    def _resolve_family_base_object(
            family, base_name: str, source_offset: int | None = None):
        """Resolve one BASE object by embedded offset first, then by name."""

        normalized = normalize_base_name(base_name)
        for candidate in family.all_objects():
            base_object = getattr(candidate, "base_object", None)
            if base_object is None:
                continue
            if source_offset is not None and source_offset >= 0 \
                    and getattr(base_object, "source_objt_offset", -1) \
                    == source_offset:
                return candidate
            name = str(getattr(base_object, "name", "") or "").strip()
            if not name:
                continue
            if not name.casefold().endswith(".base"):
                name += ".base"
            if normalize_base_name(name) == normalized:
                return candidate
        return None

    def _activate_setbas_base(self, base_name: str):
        self._clear_entity_sound_context()
        family, target, source_offset = self._resolve_setbas_base(base_name)
        if target is None:
            QMessageBox.information(
                self, "BASE preview unavailable",
                f"{base_name} is listed in the VP table, but its embedded "
                "BASE object could not be resolved. No file was modified.")
            self._raise_setbas_tab()
            return None
        if family is not self._family:
            self._set_family(family)
        # The Asset Dependencies root represents one active VP BASE at a
        # time.  Do not retain older archive selections: on a later reload
        # their insertion order could otherwise focus the wrong BASE.
        self._base_entry_names.clear()
        self._base_entry_names[target.owner_path] = str(base_name)
        self._selected_owner = target.owner_path
        self._fill_asset_tree(family)
        self._select_owner(target.owner_path)
        self._apply_selected_children_scope()
        return target

    def _preview_setbas_base(self, base_name: str) -> None:
        """Preview one VP BASE object without leaving the Bas Manager tab."""

        target = self._activate_setbas_base(base_name)
        if target is None:
            return
        self._raise_setbas_tab()
        self.statusBar().showMessage(
            f"Previewing BASE {base_name} [{target.owner_path}]", 8000)

    def _show_setbas_base_dependencies(self, base_name: str) -> None:
        target = self._activate_setbas_base(base_name)
        if target is None:
            return
        self._focus_assets_for_owner(target.owner_path, switch_tabs=True)
        self.statusBar().showMessage(
            f"Asset dependencies for {base_name} [{target.owner_path}]", 8000)

    def _edit_setbas_base_dependencies(self, base_name: str) -> None:
        target = self._activate_setbas_base(base_name)
        if target is not None:
            self._edit_base_dependencies(target.owner_path)

    def _export_setbas_base_onua(self, item) -> None:
        """Export exactly the BASE selected in the BAS Manager as a .ONUA archive."""

        if self._setbas is None or item is None \
                or item.data(0, _BAS_KIND_ROLE) != "base":
            return
        base_name = str(
            item.data(0, _BAS_NAME_ROLE) or item.text(0) or "").strip()
        if not base_name:
            self._notify("The selected BASE has no usable name.", 6000)
            return
        self._export_setbas_base_names_onua([base_name])

    def _export_setbas_base_names_onua(self, base_names: list[str]) -> None:
        """Pack one or more selected BASE names, each with its resources,
        into its own .ONUA archive."""

        if len(base_names) == 1:
            target = self._activate_setbas_base(base_names[0])
            if target is None:
                return
            self._selected_owner = target.owner_path
            self._export_onua_archive()
            return

        import re
        import tempfile
        from studio.exchange.onua_archive import ONUA_SUFFIX, write_onua
        from studio.exchange.portable import AssetFamilyPackageError

        output = QFileDialog.getExistingDirectory(
            self, f"Choose destination folder for {len(base_names)} "
            "archive(s)", str(self._last_directory))
        if not output:
            self._notify("Archive export cancelled.", 3000)
            return
        output_root = Path(output)
        reserved: set[str] = set()
        exported = 0
        errors: list[str] = []
        for base_name in base_names:
            target = self._activate_setbas_base(base_name)
            if target is None:
                errors.append(f"{base_name}: could not be resolved")
                continue
            family = self._family
            stem = re.sub(
                r'[^A-Za-z0-9_.-]', "_", target.base_object.name or "MODEL")
            stem = Path(stem).stem or "MODEL"
            archive_target = self._available_output_path(
                output_root / f"{stem}{ONUA_SUFFIX}", reserved)
            reserved.add(str(archive_target).casefold())
            try:
                relative = self._bundle_skeleton_relative_path(target)
                with tempfile.TemporaryDirectory(
                        prefix="OpenNeoUAStudio_onua_") as temp:
                    root = Path(temp)
                    ok = self._write_model_files(
                        target.owner_path, family, target, root / relative,
                        root / f"{stem}.BASE", ask_replace=False,
                        staged_consumer=lambda staged, validation,
                        dest=archive_target: write_onua(
                            staged, dest, validation=validation))
            except (AssetFamilyPackageError, OSError, ValueError) as exc:
                errors.append(f"{base_name}: {exc}")
                continue
            if ok:
                exported += 1
            else:
                errors.append(f"{base_name}: export failed")
        self._last_directory = output_root
        self._remember_output_folder(output_root)
        message = f"{exported}/{len(base_names)} archive(s) exported"
        if errors:
            message += f", {len(errors)} error(s)"
            QMessageBox.warning(
                self, "Archive export completed with errors",
                message + "\n\n" + "\n".join(errors[:12]))
        else:
            self.statusBar().showMessage(message, 10000)

    def _export_selected_setbas_base_onua(self) -> None:
        """Button/menu entry point: export every selected BASE as a .ONUA archive."""

        base_names = self._selected_setbas_base_names()
        if not base_names:
            self._notify(
                "Select one or more BASE entries before exporting an "
                "archive.", 6000)
            return
        self._export_setbas_base_names_onua(base_names)

    def _export_selected_setbas_model(self) -> None:
        """Button/menu entry point: export every selected BASE as a loose model."""

        base_names = self._selected_setbas_base_names()
        if not base_names:
            self._notify(
                "Select one or more BASE entries before exporting a model.",
                6000)
            return
        self._export_setbas_base_names_model(base_names)

    def _edit_selected_setbas_base_dependencies(self) -> None:
        """Open the same BASE dependency editor used by the context menu."""

        item = self.setbas_tree.currentItem()
        if item is None or item.data(0, _BAS_KIND_ROLE) != "base":
            self._notify(
                "Select a BASE entry before editing its dependencies.", 6000)
            return
        base_name = str(
            item.data(0, _BAS_NAME_ROLE) or item.text(0) or "").strip()
        if not base_name:
            self._notify("The selected BASE has no usable name.", 6000)
            return
        self._edit_setbas_base_dependencies(base_name)

    def _export_setbas_base_family(self, base_name: str) -> None:
        """Export exactly the BASE family selected in the archive browser."""

        target = self._activate_setbas_base(base_name)
        if target is None:
            return
        self._last_component_selection = None
        self._selected_owner = target.owner_path
        self._save_model_as()

    def _export_setbas_base_names_model(self, base_names: list[str]) -> None:
        """Export one or more selected BASE names, each as its own loose,
        unpacked model (BASE, skeleton, textures, animations)."""

        if len(base_names) == 1:
            self._export_setbas_base_family(base_names[0])
            return

        import re

        use_installed_set = self._choose_model_export_mode()
        if use_installed_set is None:
            return
        output = QFileDialog.getExistingDirectory(
            self, f"Choose destination folder for {len(base_names)} "
            "model(s)", str(self._last_directory))
        if not output:
            self._notify("Asset-family export cancelled.", 3000)
            return
        output_root = Path(output)
        reserved: set[str] = set()
        exported = 0
        errors: list[str] = []
        for base_name in base_names:
            target = self._activate_setbas_base(base_name)
            if target is None:
                errors.append(f"{base_name}: could not be resolved")
                continue
            owner = target.owner_path
            context = self._model_save_context(owner)
            if context is None:
                errors.append(f"{base_name}: no model/BASE data to export")
                continue
            owner, family, fam_obj, _model, _tree = context
            skeleton_relative = self._bundle_skeleton_relative_path(fam_obj)
            base_label = fam_obj.base_object.name or skeleton_relative.stem
            base_stem = re.sub(
                r'[^A-Za-z0-9_.-]', "_", base_label) or "MODEL"
            if Path(base_stem).suffix.casefold() == ".base":
                base_stem = Path(base_stem).stem or "MODEL"
            base_target = self._available_output_path(
                output_root / f"{base_stem}.BASE", reserved)
            reserved.add(str(base_target).casefold())
            skeleton_target = output_root / skeleton_relative
            if self._write_model_files(
                    owner, family, fam_obj, skeleton_target, base_target,
                    ask_replace=False, use_installed_set=use_installed_set):
                self._bundle_targets.pop(owner, None)
                exported += 1
            else:
                errors.append(f"{base_name}: export failed")
        self._last_directory = output_root
        self._remember_output_folder(output_root)
        message = f"{exported}/{len(base_names)} model(s) exported"
        if errors:
            message += f", {len(errors)} error(s)"
            QMessageBox.warning(
                self, "Export completed with errors",
                message + "\n\n" + "\n".join(errors[:12]))
        else:
            self.statusBar().showMessage(message, 10000)

    def _export_setbas_resource_family(self, item) -> None:
        """Export the proven BASE owner of one BAS resource."""

        if self._setbas is None or item is None:
            return
        kind = item.data(0, _BAS_KIND_ROLE)
        if kind == "base":
            base_name = item.data(0, _BAS_NAME_ROLE) or item.text(0)
            self._export_setbas_base_family(str(base_name).strip())
            return
        component_kind = {
            "sklt.class": "skeleton",
            "ilbm.class": "texture",
            "bmpanim.class": "animation",
        }.get(kind)
        index = item.data(0, Qt.ItemDataRole.UserRole)
        if component_kind is None or index is None:
            return
        resource = self._setbas.resources[index]
        archive_path = Path(self._setbas.path)
        try:
            if self._family is None or self._family.base_path != archive_path:
                family = load_asset_family(
                    archive_path, self._extra_roots, {}, self._setbas)
                self._set_family(family)
        except Exception as exc:
            QMessageBox.warning(
                self, "Asset Family unavailable",
                f"{resource.resource_name} could not be mapped to its BASE "
                f"family.\n\n{exc}")
            return
        self._last_component_selection = (
            component_kind, str(resource.resource_name))
        self._save_model_as()

    def _show_image_preview(self, title: str, info_text: str,
                            image: QImage, tooltip: str = "") -> None:
        """Open the shared non-modal texture preview window."""

        dialog = QDialog(None)
        dialog.setWindowTitle(title)
        dialog.setWindowModality(Qt.WindowModality.NonModal)
        layout = QVBoxLayout(dialog)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.setSpacing(6)
        info = QLabel(info_text)
        if tooltip:
            info.setToolTip(tooltip)
        layout.addWidget(info)
        preview = QLabel()
        preview.setAlignment(Qt.AlignmentFlag.AlignCenter)
        screen = self.screen() or QApplication.primaryScreen()
        available = screen.availableGeometry() if screen else None
        preview_limit = 720
        if available is not None:
            preview_limit = max(
                240, min(720, available.width() - 180,
                         available.height() - 220))
        preview.setPixmap(_checker_thumbnail(image, preview_limit))
        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setFrameShape(QFrame.Shape.NoFrame)
        scroll.setWidget(preview)
        layout.addWidget(scroll, 1)
        close_button = QPushButton("Close")
        close_button.clicked.connect(dialog.close)
        layout.addWidget(close_button)
        width = max(360, preview.pixmap().width() + 48)
        height = max(300, preview.pixmap().height() + 116)
        if available is not None:
            width = min(width, max(360, int(available.width() * 0.82)))
            height = min(height, max(300, int(available.height() * 0.82)))
        dialog.resize(width, height)
        dialog.setModal(False)
        dialog.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose, True)
        self._preview_windows.append(dialog)

        def forget_preview(*_args) -> None:
            if dialog in self._preview_windows:
                self._preview_windows.remove(dialog)

        dialog.destroyed.connect(forget_preview)
        dialog.show()
        if available is not None:
            frame = dialog.frameGeometry()
            frame.moveCenter(available.center())
            dialog.move(frame.topLeft())
        dialog.raise_()
        dialog.activateWindow()

    def _preview_setbas_texture(self, resource) -> None:
        try:
            from studio.formats.setbas import decode_texture

            decoded = decode_texture(self._setbas, resource)

            palette = decoded.palette
            palette_source = "embedded CMAP" if palette is not None else ""
            if palette is None:
                palette, palette_source = self._setbas_palette()

            image = _qimage_from_ilbm(decoded, palette)
            if image is None or image.isNull():
                raise ValueError("the texture decoded to an empty image")
        except Exception as exc:
            QMessageBox.warning(
                self,
                "Texture preview failed",
                f"No file was modified.\n\n{exc}",
            )
            return

        self._show_image_preview(
            f"Texture preview - {resource.resource_name}",
            f"{resource.resource_name}  |  {decoded.width} x "
            f"{decoded.height}  |  {resource.display_payload}",
            image, f"Palette: {palette_source}")

    def _preview_setbas_skeleton(
            self, resource=None, *, confirm_discard: bool = True) -> bool:
        if self._setbas is None:
            return False
        if resource is None:
            item = self.setbas_tree.currentItem()
            index = item.data(0, Qt.ItemDataRole.UserRole) if item else None
            if index is None:
                QMessageBox.information(
                    self, "No resource selected",
                    "Select a sklt.class resource in the SET.BAS tree first.",
                )
                return False
            resource = self._setbas.resources[index]
        if resource.class_id.lower() != "sklt.class":
            QMessageBox.information(
                self, "Not a skeleton",
                f"{resource.resource_name} is {resource.class_id}.\n\n"
                "Preview supports only SKLT skeletons and ILBM/VBMP "
                "textures.",
            )
            return False
        if confirm_discard and not self._confirm_discard_geometry():
            return False
        if self._preview_setbas_textured(resource):
            self._raise_setbas_tab()
            return True
        try:
            family = load_manual_family(None, [], [], setbas=self._setbas)
            from studio.assets.family import FamilyObject
            from studio.formats.base_format import BaseObject
            from studio.formats.setbas import decode_skeleton

            fake = BaseObject()
            fake.skeleton_name = resource.resource_name
            fam_obj = FamilyObject(base_object=fake)
            fam_obj.skeleton = decode_skeleton(self._setbas, resource)
            family.root_object = fam_obj
            family.warnings.append(
                f"Geometry-only preview of embedded {resource.resource_name}: "
                "no base.class object inside this SET.BAS maps this skeleton, "
                "so the archive holds no texture/UV data for it."
            )
        except Exception as exc:
            QMessageBox.warning(
                self, "Preview failed",
                f"No file was modified.\n\n{exc}",
            )
            return False
        self._set_family(family)
        self._raise_setbas_tab()
        self.statusBar().showMessage(
            f"{resource.resource_name}: geometry-only (this archive has no "
            "base.class mapping for it, textures live only in loose .base "
            "files)", 10000)
        return True

    def _preview_setbas_textured(self, resource) -> bool:
        """Textured preview of an embedded skeleton via the archive's own
        base.class mapping.

        SET.BAS embeds full base.class objects (the same ones shown when the
        archive is opened as a family): when one of them references the
        selected skeleton, preview that object with its materials and
        textures instead of the bare geometry.  Returns False when nothing
        in the archive maps the skeleton."""

        archive_path = Path(self._setbas.path)

        def norm(name: str) -> str:
            return name.replace("\\", "/").lower()

        target = norm(resource.resource_name)
        if self._family is not None \
                and self._family.base_path == archive_path:
            family = self._family      # already browsing this archive
        else:
            try:
                family = load_asset_family(archive_path, self._extra_roots,
                                           {}, self._setbas)
            except Exception as exc:
                self._log(f"SET.BAS textured preview unavailable: {exc}")
                return False

        owner = next(
            (o.owner_path for o in family.all_objects()
             if o.base_object.skeleton_name
             and norm(o.base_object.skeleton_name) == target
             and o.skeleton is not None),
            None,
        )
        if owner is None:
            return False

        self._selected_owner = owner
        if family is not self._family:
            self._set_family(family)
        self._select_owner(owner)
        self._apply_selected_children_scope()
        self.statusBar().showMessage(
            f"Textured preview from the archive's own base.class mapping: "
            f"{resource.resource_name} [{owner}]", 8000)
        return True
