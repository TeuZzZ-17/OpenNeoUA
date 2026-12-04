"""Asset dependencies of the workbench window: owner selection, picking, completeness and BASE dependency editing."""

from __future__ import annotations

import hashlib
from pathlib import Path
import tempfile
from PySide6.QtCore import QSize, Qt
from PySide6.QtGui import QColor
from PySide6.QtWidgets import (
    QDialog,
    QDialogButtonBox,
    QFileDialog,
    QHeaderView,
    QInputDialog,
    QLabel,
    QLineEdit,
    QMessageBox,
    QPushButton,
    QTreeWidget,
    QVBoxLayout,
)
from studio.assets.family import AssetFamily, load_asset_family, SETBAS_OVERRIDE_PREFIX
from studio.assets.mapping import (
    export_base_object_bytes,
    MappingEditError,
    save_model_base_copy,
    TextureNameEdit,
)
from studio.exchange.portable import (
    backup_enabled,
    commit_verified_files as _commit_verified_files,
    next_backup_path as _next_backup_path,
    VerifiedCommitError as _BundleCommitError,
)
from studio.formats.base_format import parse_base_bytes
from studio.workbench.common import _BAS_NAME_ROLE
from studio.ui.sorting import SortableTreeItem, enable_tree_sort


class _DependenciesMixin:
    def _dependency_target_for_item(
            self, item) -> tuple[str, str | None] | None:
        """Return the resolver target carried by one unified tree row."""

        if item is None:
            return None
        data = item.data(0, Qt.ItemDataRole.UserRole)
        if not data:
            return None
        kind, payload = data
        if kind == "dependency_candidate":
            return payload
        if kind == "dependency_info":
            return payload[0], None
        if kind == "texture" or kind == "animation":
            return str(payload), None
        if kind == "skeleton" and payload is not None:
            name = getattr(payload.base_object, "skeleton_name", "")
            return (name, None) if name else None
        return None

    def _selected_resolve_target(self) -> tuple[str, str | None] | None:
        """Return the resolver target selected in Asset Dependencies."""

        return self._dependency_target_for_item(self.asset_tree.currentItem())

    def _dependency_candidate_paths(self, name: str, dep=None):
        dep = dep or self._dep_for_name(name)
        candidates: list[tuple[str, str]] = []
        for candidate in getattr(dep, "candidates", ()):
            candidates.append((f"Loose: {candidate}", str(candidate)))
        ref = None
        if self._family is not None:
            ref = (self._matching_ref(
                getattr(self._family, "texture_refs", {}), name)
                or self._matching_ref(
                    getattr(self._family, "animation_refs", {}), name))
            if ref is None:
                all_objects = getattr(self._family, "all_objects", lambda: [])
                for fam_obj in all_objects():
                    skeleton_ref = getattr(fam_obj, "skeleton_ref", None)
                    if skeleton_ref is not None and str(
                            skeleton_ref.logical_name).casefold() \
                            == str(name).casefold():
                        ref = skeleton_ref
                        break
        for embedded in getattr(ref, "embedded_candidates", ()):
            candidates.append((f"SET.BAS fallback: {embedded}", embedded))
        return candidates

    def _apply_dependency_candidate(self, name: str, candidate: str) -> None:
        if candidate.startswith("SET.BAS:"):
            bare = name.replace("\\", "/").split("/")[-1]
            self._apply_override(
                bare, SETBAS_OVERRIDE_PREFIX + candidate[len("SET.BAS:"):])
        else:
            self._apply_override(name, candidate)

    def _select_dependency_resource(self) -> None:
        """Choose a resolver candidate, or browse when none is available."""

        target = self._selected_resolve_target()
        if target is None:
            QMessageBox.information(
                self, "No resource selected",
                "Select the missing or ambiguous resource in Asset "
                "Dependencies first.",
            )
            return
        logical_name, _candidate = target
        candidates = self._dependency_candidate_paths(logical_name)
        browse_label = "Browse for a compatible file"
        choices = [label for label, _path in candidates]
        choices.append(browse_label)
        selected, accepted = QInputDialog.getItem(
            self, "Select Resource",
            f"Choose a source for {logical_name}:",
            choices, 0, False,
        )
        if not accepted:
            return
        if selected == browse_label:
            self._assign_manual_file()
            return
        for label, path in candidates:
            if label == selected:
                self._apply_dependency_candidate(logical_name, path)
                return

    def _apply_override(self, logical_name: str, path: str,
                        trial: bool = True) -> None:
        self._overrides[logical_name] = path
        if trial:
            self._trial_names.add(logical_name)
            self._kept_names.discard(logical_name)
        else:
            self._kept_names.add(logical_name)
            self._trial_names.discard(logical_name)
        self._skipped_names.discard(logical_name)
        self.statusBar().showMessage(
            f"{'Trial-load' if trial else 'Session'} override: "
            f"{logical_name} -> {path}"
        )
        self._reload_with_overrides()

    def _keep_for_session(self) -> None:
        target = self._selected_resolve_target()
        if target is None:
            return
        logical_name, _candidate = target
        bare = logical_name.replace("\\", "/").split("/")[-1]
        for key in (logical_name, bare):
            if key in self._trial_names:
                self._trial_names.discard(key)
                self._kept_names.add(key)
                self.statusBar().showMessage(f"Kept for session: {key}")
                self._refresh_asset_dependencies()
                return
        self.statusBar().showMessage(
            "Keep for session applies to a trial-loaded dependency."
        )

    def _apply_diagnostics_filter(self) -> None:
        if self._family is None:
            return
        filtered = [d for d in self._family.textured_diagnostics
                    if not any(name in d for name in self._skipped_names)]
        self.viewport.set_diagnostics(filtered)

    def _family_face_count(self, family: AssetFamily) -> int:
        return sum(len(g.faces) for o in family.all_objects()
                   for g in o.materials)

    def _default_owner(self, family: AssetFamily) -> str | None:
        for obj in family.all_objects():
            if obj.skeleton is not None:
                return obj.owner_path
        return None

    def _family_descendants(self, family: AssetFamily,
                            owner: str | None) -> set[str] | None:
        if owner is None:
            return None
        prefix = owner + "/"
        return {obj.owner_path for obj in family.all_objects()
                if obj.owner_path == owner
                or obj.owner_path.startswith(prefix)}

    def _select_owner(
            self, owner: str | None, from_viewport: bool = False,
            preserve_asset_selection: bool = False) -> None:
        if self.viewport.paste_preview_active \
                and owner != self.viewport.edit_owner:
            self.viewport.cancel_paste_preview()
            self._notify(
                "Paste preview cancelled because the model owner changed.",
                6000)
        edit_button = getattr(self, "edit_toggle_action", None)
        keep_global_edit = bool(edit_button and edit_button.isChecked())
        previous_owner = self._selected_owner
        if owner != previous_owner:
            self._clear_emitter_selection()
        self._selected_owner = owner
        self.viewport.set_selected_owner(owner)
        # The polygon workbench (picking / inspector / UV editor) follows the
        # selected object so children of huge families are editable too.
        if owner is not None and self._family is not None:
            obj = self._owner_to_obj.get(owner)
            if obj is not None and obj.skeleton is not None \
                    and obj is not self._workbench_obj:
                self._selected_polys.clear()
                self._rebuild_workbench(self._family, owner)
                self.viewport._primary_owner = owner
            self._apply_selected_children_scope()
        # Asset Dependencies is model-scoped.  Rebuild only when the real
        # active owner changes, never for hover/current-row activity inside the
        # dependency viewer itself.
        if owner is not None and owner != previous_owner \
                and self._family is not None:
            self._fill_asset_tree(self._family)
        if owner and not from_viewport:
            pass  # tree already reflects the click
        if owner and from_viewport:
            item = self._owner_to_item.get(owner)
            if item is not None:
                self.asset_tree.blockSignals(True)
                self.asset_tree.setCurrentItem(item)
                self.asset_tree.blockSignals(False)
        obj = self._owner_to_obj.get(owner) if owner else None
        label = obj.display_name if obj else "-"
        self.statusBar().showMessage(
            f"Selected object: {label} [{owner or '-'}]"
        )
        self._update_editor_status()
        self._refresh_fx_elements()
        if not preserve_asset_selection:
            self._focus_assets_for_owner(owner, switch_tabs=False)
        self._refresh_texture_usage_highlight()
        self._sync_geometry_save_controls()
        if hasattr(self, "_editor_tabs"):
            if keep_global_edit and not self.edit_toggle_action.isChecked():
                self.edit_toggle_action.blockSignals(True)
                self.edit_toggle_action.setChecked(True)
                self.edit_toggle_action.blockSignals(False)
            self._sync_editor_context()

    def _on_object_picked(self, owner: str) -> None:
        self._select_owner(owner, from_viewport=True)

    def _apply_selected_children_scope(self) -> None:
        if self._family is None:
            return
        owner = self._selected_owner or self._default_owner(self._family)
        visible = self._family_descendants(self._family, owner)
        self.viewport.set_visible_owners(visible)
        self._sync_animation_controls()
        self._update_editor_status()

    def _update_editor_status(self) -> None:
        """Refresh the unsaved-edit markers of the resource rows."""

        self._refresh_dirty_resource_rows()

    def _dirty_resource_names(self):
        from studio.assets.visproto import normalize_base_name
        names = set()
        owners = set(self._geom_dirty)
        owners.update(key[0] for key in self._uv_original)
        owners.update(key[0] for key in self._texture_original)
        if self._vanm_uv_original:
            owners.update(owner for owner in self._owner_to_obj if self._owner_vanm_uv_keys(owner))
        for owner in owners:
            obj = self._owner_to_obj.get(owner)
            if obj is None:
                continue
            for name in (self._base_entry_name(self._family, obj, owner),
                         getattr(obj.skeleton, 'source_name', '')):
                if name:
                    names.add(normalize_base_name(str(name).replace('\\', '/').rsplit('/', 1)[-1]))
        return names

    def _refresh_dirty_resource_rows(self):
        from studio.ui.widgets import mark_resource_modified
        from studio.assets.visproto import normalize_base_name
        if not hasattr(self, 'setbas_tree'):
            return
        browser = getattr(self, 'entity_browser', None)
        if not self.setbas_tree.topLevelItemCount() and (browser is None or not browser.tree.topLevelItemCount()):
            return
        names = self._dirty_resource_names()
        for group_index in range(self.setbas_tree.topLevelItemCount()):
            group = self.setbas_tree.topLevelItem(group_index)
            for index in range(group.childCount()):
                item = group.child(index)
                name = str(item.data(0, _BAS_NAME_ROLE) or '')
                mark_resource_modified(item, normalize_base_name(name.replace('\\', '/').rsplit('/', 1)[-1]) in names)
        if browser is None:
            return
        from studio.ui.browsers import GAME_OBJECT_ROLE
        from studio.assets.catalog import visual_choices
        for index in range(browser.tree.topLevelItemCount()):
            item = browser.tree.topLevelItem(index)
            obj = item.data(0, GAME_OBJECT_ROLE)
            modified = False
            if names and browser.set_number is not None:
                key = (browser.set_number, obj.kind, obj.object_id)
                choices = self._entity_choices.get(key)
                if choices is None:
                    try:
                        choices = visual_choices(obj, browser.set_number)
                    except (OSError, ValueError, RuntimeError):
                        choices = []
                    self._entity_choices[key] = choices
                modified = any(normalize_base_name(choice.base_name or choice.path.name) in names for choice in choices)
            mark_resource_modified(item, modified)

    def _log(self, text: str) -> None:
        self.log_list.addItem(text)
        self.log_list.scrollToBottom()

    def _dep_for_name(self, name: str):
        if self._family is None:
            return None
        for dep in getattr(self._family, "dependencies", ()):
            if dep.raw_ref == name:
                return dep
        return None

    def _saved_choice_for(self, name: str):
        if self._family is None or self._family.base_path is None:
            return None
        dep = self._dep_for_name(name)
        return self._profile.lookup(
            str(self._family.base_path), dep.owner_node if dep else "root",
            dep.kind if dep else "texture", name,
        )

    def _auto_apply_saved_choices(self, base_path: Path) -> None:
        """Pre-seed overrides from the profile (only when the user enabled
        'Apply saved dependency choices automatically')."""

        if not self._profile.auto_apply:
            return
        for saved in self._profile.choices_for(str(base_path)):
            bare = saved.raw_ref.replace("\\", "/").split("/")[-1]
            if bare in self._overrides or saved.raw_ref in self._overrides:
                continue
            if saved.stale:
                self._log(f"profile: skipping stale saved choice "
                          f"{saved.raw_ref} -> {saved.chosen_path}")
                continue
            self._overrides[bare] = saved.chosen_path
            self._kept_names.add(bare)
            self._profile.touch(saved)
            self._log(f"profile: auto-applied {saved.raw_ref} -> "
                      f"{saved.chosen_path}")
        self._profile.save()

    def _completeness(self, family: AssetFamily) -> tuple[str, list[str]]:
        deps = family.dependencies
        by_status: dict[str, int] = {}
        for dep in deps:
            status = self._effective_status(dep.raw_ref, dep.status)
            by_status[status] = by_status.get(status, 0) + 1

        objects = family.all_objects()
        skeletons = sum(1 for o in objects if o.skeleton is not None)
        skeleton_refs = sum(1 for o in objects if o.base_object.skeleton_name)
        tex_total = len(family.texture_refs)
        tex_loaded = len(family.textures)
        anm_total = len(family.animation_refs)
        anm_loaded = len(family.animations)
        kids = max(0, len(objects) - 1)
        mapping_warnings = (len(self._mapping_index.unmapped)
                            + len(self._mapping_index.duplicates)
                            + len(self._mapping_index.invalid)
                            if self._mapping_index else 0)
        ambiguous = by_status.get("ambiguous", 0)
        missing = by_status.get("missing", 0)
        unsupported = by_status.get("unsupported_loader", 0)

        details = [
            f"Skeletons loaded: {skeletons}/{skeleton_refs or 1}",
            f"Textures loaded: {tex_loaded}/{tex_total}",
            f"Animations loaded: {anm_loaded}/{anm_total}",
            f"Children: {kids}",
            f"Ambiguous: {ambiguous}  Missing: {missing}  "
            f"Unsupported: {unsupported}  Mapping warnings: {mapping_warnings}",
        ]

        if skeletons == 0:
            status = "Incomplete: missing skeleton"
        elif missing and tex_loaded == 0:
            status = "Geometry only (missing textures)"
        elif ambiguous and tex_loaded < tex_total:
            status = "Incomplete: ambiguous textures (material-group fallback)"
        elif tex_total and tex_loaded == tex_total:
            if anm_total and anm_loaded == anm_total:
                status = "Complete textured preview (with animations)"
            elif anm_total:
                status = "Textured preview with missing animations"
            else:
                status = "Complete textured preview"
        elif tex_loaded:
            status = "Partial textured preview"
        else:
            status = "Material groups only"
        return status, details

    def _reload_with_overrides(self) -> None:
        if self._family and self._family.base_path:
            if self._family_entry_is_setbas_archive():
                owner = self._selected_owner
                exact_names = dict(self._base_entry_names)
                try:
                    family = load_asset_family(
                        self._family.base_path, self._extra_roots,
                        self._overrides, self._setbas)
                except Exception as exc:
                    QMessageBox.warning(
                        self, "Dependency reload failed",
                        f"No file was modified.\n\n{exc}")
                    return
                self._set_family(family)
                self._base_entry_names.update(exact_names)
                self._fill_asset_tree(family)
                if owner in self._owner_to_obj:
                    self._select_owner(owner)
                    self._focus_assets_for_owner(owner, switch_tabs=True)
                return
            self.open_base(self._family.base_path)
        else:
            self.statusBar().showMessage(
                "Override stored; reload the family to apply it."
            )

    def _use_selected_candidate(self) -> None:
        target = self._selected_resolve_target()
        if target is None:
            QMessageBox.information(
                self, "No candidate selected",
                "Select a candidate path in Asset Dependencies first.",
            )
            return
        logical_name, candidate = target
        if candidate is None:
            QMessageBox.information(
                self, "Not a candidate",
                "Select one of the candidate paths (child rows), not the "
                "resource row.",
            )
            return
        if candidate.startswith("SET.BAS:"):
            # Force the embedded resource for this logical name.
            bare = logical_name.replace("\\", "/").split("/")[-1]
            self._apply_override(bare,
                                 SETBAS_OVERRIDE_PREFIX + candidate[8:])
            return
        self._apply_override(logical_name, candidate)

    def _assign_manual_file(self) -> None:
        target = self._selected_resolve_target()
        if target is None:
            QMessageBox.information(
                self, "No resource selected",
                "Select the resource to bind in Asset Dependencies first.",
            )
            return
        logical_name, _candidate = target
        path, _ = QFileDialog.getOpenFileName(
            self, f"Assign a file to {logical_name}",
            str(self._last_directory),
            "Dependencies (*.sklt *.skl *.ilbm *.ilb *.lbm *.iff *.vbmp "
            "*.anm *.vanm *.pal *.SKLT *.SKL *.ILBM *.ILB *.VBMP *.ANM "
            "*.VANM *.PAL);;All files (*)",
        )
        if not path:
            return
        self._apply_override(logical_name, path)

    def _clear_override(self) -> None:
        target = self._selected_resolve_target()
        if target is None:
            return
        logical_name, _candidate = target
        bare = logical_name.replace("\\", "/").split("/")[-1]
        removed = False
        for key in (logical_name, bare):
            if key in self._overrides:
                del self._overrides[key]
                removed = True
            self._trial_names.discard(key)
            self._kept_names.discard(key)
            if key in self._skipped_names:
                self._skipped_names.discard(key)
                removed = True
        if removed:
            self.statusBar().showMessage(
                f"Unloaded / reverted: {logical_name}"
            )
            self._reload_with_overrides()

    def _edit_base_dependencies_for_item(self, item) -> None:
        owner = self._tree_owner_for_item(item)
        if owner is not None:
            self._edit_base_dependencies(owner)

    def _base_dependency_edit_specs(self, fam_obj) -> list[dict]:
        """Describe native BASE references and their proven writer support."""

        specs: list[dict] = []
        base_object = fam_obj.base_object
        if base_object.skeleton_name:
            specs.append({
                "kind": "Skeleton", "name": base_object.skeleton_name,
                "editable": False,
                "reason": "read-only: no structured skeleton-name writer",
            })

        def add_texture(block, block_index: int, slot: str,
                        *, nested: bool = False) -> None:
            texture = getattr(block, slot, None)
            if texture is None or not texture.name:
                return
            supported = bool(
                not nested and texture.kind in ("ilbm", "bmpanim")
                and texture.name_payload_offset >= 0
                and texture.name_capacity > 1)
            label = "Animation" if texture.kind == "bmpanim" else "Texture"
            if slot == "tracy_texture":
                label += " (TRACY)"
            growable = texture.kind == "ilbm"
            if supported:
                reason = (
                    f"writable c-string, grows past {texture.name_capacity - 1} "
                    "bytes if needed" if growable else
                    f"writable c-string, max {texture.name_capacity - 1} bytes")
            else:
                reason = (
                    "read-only: nested/unsupported reference has no "
                    "verified writer")
            specs.append({
                "kind": label,
                "name": texture.name,
                "editable": supported,
                "growable": growable,
                "reason": reason,
                "block_index": block_index,
                "binding_slot": slot,
                "capacity": texture.name_capacity,
            })

        for block_index, block in enumerate(base_object.ades):
            add_texture(block, block_index, "texture")
            add_texture(block, block_index, "tracy_texture")
            for stage in getattr(block, "particle_stages", ()):
                add_texture(stage, block_index, "texture", nested=True)
                add_texture(stage, block_index, "tracy_texture", nested=True)

        animation_names = {
            spec["name"] for spec in specs if spec["kind"] == "Animation"}
        if self._family is not None:
            for animation_name in sorted(animation_names, key=str.casefold):
                animation = next((
                    value for key, value in self._family.animations.items()
                    if str(key).casefold() == animation_name.casefold()), None)
                for bitmap in getattr(animation, "bitmap_names", ()):
                    specs.append({
                        "kind": "VANM frame bitmap", "name": bitmap,
                        "editable": False,
                        "reason": "read-only: stored in the ANM/VANM asset",
                    })
        for index, kid in enumerate(base_object.kids):
            specs.append({
                "kind": f"KIDS #{index}",
                "name": kid.name or kid.skeleton_name or "inline BASE object",
                "editable": False,
                "reason": "read-only: ordered inline object, not a filename link",
            })
        for embedded in base_object.embedded:
            specs.append({
                "kind": f"Embedded {embedded.class_id}",
                "name": embedded.resource_name,
                "editable": False,
                "reason": "read-only: embedded payload/reference is preserved",
            })
        return specs

    def _create_editable_base_copy(
            self, owner: str, target: str | Path,
            edits: list[TextureNameEdit] | None = None) -> Path:
        """Export one archive OBJT as a verified loose BASE, never in-place."""

        family = self._family
        fam_obj = self._owner_to_obj.get(owner)
        tree = getattr(getattr(family, "base_asset", None), "tree", None)
        if family is None or fam_obj is None or tree is None:
            raise MappingEditError("selected BASE has no parsed source OBJT")
        destination = Path(target)
        if destination.suffix.casefold() != ".base":
            destination = destination.with_suffix(".BASE")
        source_path = Path(family.base_path) if family.base_path else None
        if source_path is not None \
                and destination.resolve() == source_path.resolve():
            raise MappingEditError(
                "the editable copy cannot replace its read-only source")
        source_digest = hashlib.sha256(tree.data).digest()
        standalone = export_base_object_bytes(tree.data, fam_obj.base_object)
        # export_base_object_bytes() promotes the selected OBJT to the root of
        # the standalone file.  Remap only the proven direct-reference edits
        # from its archive owner path to that new root identity.
        standalone_edits = [
            TextureNameEdit(
                "root", edit.block_index, edit.name, edit.binding_slot)
            for edit in (edits or [])]
        with tempfile.TemporaryDirectory(
                prefix="OpenNeoUAStudio_editable_base_") as temp_dir:
            staged = Path(temp_dir) / destination.name
            save_model_base_copy(standalone, [], standalone_edits, staged)
            parsed = parse_base_bytes(staged.read_bytes(), destination.name)
            if parsed.root is None:
                raise MappingEditError("editable BASE copy failed round-trip")
            _commit_verified_files([(staged, destination)])
        if hashlib.sha256(tree.data).digest() != source_digest:
            raise MappingEditError("the read-only SET.BAS bytes changed")
        return destination

    def _edit_base_dependencies(self, owner: str) -> None:
        # Editing is always staged in memory first.  SET.BAS remains read-only,
        # but the user chooses the standalone destination only when Save As is
        # pressed inside the dependency editor itself.
        self._open_base_dependency_dialog(owner)

    def _open_base_dependency_dialog(self, owner: str) -> None:
        fam_obj = self._owner_to_obj.get(owner)
        if fam_obj is None:
            return
        specs = self._base_dependency_edit_specs(fam_obj)
        archive_source = self._family_entry_is_setbas_archive()
        dialog = QDialog(self)
        dialog.setWindowTitle("Edit BASE Dependencies")
        dialog.resize(1150, 560)
        dialog.setMinimumSize(950, 420)
        layout = QVBoxLayout(dialog)
        info = QLabel(
            "Edit the native BASE references supported by the verified writer. "
            + (
                "SET.BAS stays read-only; Save As writes a standalone BASE copy."
                if archive_source else
                "Read-only reference types are shown for context."))
        info.setWordWrap(True)
        layout.addWidget(info)
        tree = QTreeWidget()
        from studio.ui.widgets import use_standard_list_style
        use_standard_list_style(tree)
        enable_tree_sort(tree)
        tree.setHeaderLabels(["Reference", "Native name", "Writer support"])
        tree.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        # Not uniform: rows holding an embedded QLineEdit need a taller row
        # than plain text rows, otherwise the editor clips its own text.
        tree.setUniformRowHeights(False)
        header = tree.header()
        header.setSectionsMovable(False)
        header.setStretchLastSection(True)
        header.setSectionResizeMode(0, QHeaderView.ResizeMode.Interactive)
        header.setSectionResizeMode(1, QHeaderView.ResizeMode.Interactive)
        header.setSectionResizeMode(2, QHeaderView.ResizeMode.Stretch)
        tree.setColumnWidth(0, 180)
        tree.setColumnWidth(1, 480)
        base_name = self._base_entry_name(self._family, fam_obj, owner)
        root = SortableTreeItem([f"BASE: {base_name}", "", "Entry point"])
        tree.addTopLevelItem(root)
        editors: list[tuple[dict, QLineEdit, str]] = []
        for spec in specs:
            if not spec["editable"]:
                visible_support = "Read-only"
            elif spec.get("growable"):
                visible_support = "Editable (grows as needed)"
            else:
                visible_support = f"Editable (max {spec['capacity'] - 1} bytes)"
            row = SortableTreeItem([
                spec["kind"], "" if spec["editable"] else spec["name"],
                visible_support])
            for column in range(3):
                row.setToolTip(column, spec["reason"])
            root.addChild(row)
            if spec["editable"]:
                edit = QLineEdit(spec["name"])
                edit.setMinimumWidth(440)
                edit.setFixedHeight(34)
                edit.setToolTip(spec["reason"])
                # An explicit, generous row height: QLineEdit.sizeHint() can
                # be measured before the theme's padding is polished in,
                # which is what was clipping the glyph tops here before.
                row.setSizeHint(1, QSize(edit.minimumWidth(), 38))
                tree.setItemWidget(row, 1, edit)
                editors.append((spec, edit, spec["name"]))
            else:
                row.setForeground(2, QColor(170, 170, 170))
        root.setExpanded(True)
        layout.addWidget(tree, 1)

        buttons = QDialogButtonBox(
            QDialogButtonBox.StandardButton.Reset
            | QDialogButtonBox.StandardButton.Close)
        revert = buttons.button(QDialogButtonBox.StandardButton.Reset)
        revert.setText("Revert")
        save = QPushButton("Save As" if archive_source else "Save")
        save.setEnabled(bool(editors))
        buttons.addButton(save, QDialogButtonBox.ButtonRole.AcceptRole)

        def revert_changes() -> None:
            for _spec, edit, initial in editors:
                edit.setText(initial)

        def changed_edits() -> list[TextureNameEdit]:
            return [
                TextureNameEdit(
                    owner, spec["block_index"], edit.text().strip(),
                    spec["binding_slot"])
                for spec, edit, initial in editors
                if edit.text().strip() != initial]

        def save_archive_copy(edits: list[TextureNameEdit]) -> bool:
            base_label = self._base_entry_name(self._family, fam_obj, owner)
            suggested = self._last_directory / Path(base_label).name
            if suggested.suffix.casefold() != ".base":
                suggested = suggested.with_suffix(".BASE")
            output, _ = QFileDialog.getSaveFileName(
                self, "Save BASE Dependencies As", str(suggested),
                "BASE model (*.BASE *.base);;All files (*)")
            if not output:
                return False
            try:
                target = self._create_editable_base_copy(owner, output, edits)
            except (MappingEditError, OSError, _BundleCommitError) as exc:
                QMessageBox.critical(
                    self, "Save As failed - SET.BAS unchanged", str(exc))
                return False
            archive_path = Path(self._setbas.path) if self._setbas else None
            if archive_path is not None:
                for search_root in (archive_path.parent, archive_path.parent.parent):
                    if search_root not in self._extra_roots:
                        self._extra_roots.append(search_root)
            self._last_directory = target.parent
            self.open_base(target, confirm_discard=False)
            self._notify(
                f"BASE dependency copy saved and verified: {target.name}.",
                9000)
            return True

        def save_changes() -> None:
            edits = changed_edits()
            if not edits:
                self._notify("No BASE dependency reference changed.", 3500)
                return
            saved = (save_archive_copy(edits) if archive_source
                     else self._save_base_dependency_edits(owner, edits))
            if saved:
                dialog.accept()

        revert.clicked.connect(revert_changes)
        save.clicked.connect(save_changes)
        buttons.rejected.connect(dialog.reject)
        layout.addWidget(buttons)
        self._base_dependency_dialog = dialog
        dialog.finished.connect(
            lambda _result: setattr(self, "_base_dependency_dialog", None))
        dialog.show()
        dialog.raise_()
        dialog.activateWindow()

    def _save_base_dependency_edits(
            self, owner: str, edits: list[TextureNameEdit]) -> bool:
        family = self._family
        source = Path(family.base_path) if family and family.base_path else None
        if source is None or not source.is_file() \
                or self._family_entry_is_setbas_archive():
            QMessageBox.critical(
                self, "Save refused",
                "Dependency edits require a standalone loose BASE. SET.BAS "
                "was not modified.")
            return False
        if (self._geom_dirty or self._uv_original or self._vanm_uv_original
                or self._texture_original):
            QMessageBox.information(
                self, "Save other edits first",
                "Finish or export the current model edits before changing "
                "BASE dependency references.")
            return False
        provider = Path(self._setbas.path) if self._setbas is not None else None
        provider_digest = (
            hashlib.sha256(provider.read_bytes()).digest()
            if provider is not None and provider.is_file()
            and provider.resolve() != source.resolve() else None)
        backup = _next_backup_path(source) if backup_enabled() else None
        try:
            original = source.read_bytes()
            with tempfile.TemporaryDirectory(
                    prefix="OpenNeoUAStudio_base_dependencies_") as temp_dir:
                staged = Path(temp_dir) / source.name
                save_model_base_copy(original, [], edits, staged)
                warnings = _commit_verified_files([(staged, source)])
            if provider_digest is not None and hashlib.sha256(
                    provider.read_bytes()).digest() != provider_digest:
                raise MappingEditError("the attached SET.BAS bytes changed")
        except (MappingEditError, OSError, _BundleCommitError) as exc:
            QMessageBox.critical(
                self, "Save failed - original BASE preserved",
                f"{exc}\n\nBackup: {backup if backup and backup.exists() else '-'}")
            return False
        self._log(
            f"BASE dependency references saved to {source}"
            + (f"; backup {backup}" if backup else "")
            + ("; " + "; ".join(warnings) if warnings else ""))
        self.open_base(source, confirm_discard=False)
        self._notify(
            "BASE dependencies saved and verified."
            + (f" Backup: {backup.name}." if backup else ""),
            9000)
        return True

    def _effective_status(self, name: str, status: str) -> str:
        bare = name.replace("\\", "/").split("/")[-1]
        for key in (name, bare):
            if key in self._skipped_names:
                return "skipped"
            if key in self._trial_names:
                return "trial_loaded"
            if key in self._kept_names:
                return "kept_for_session"
        return status

    def _refresh_asset_dependencies(self) -> None:
        if self._family is None:
            return
        owner = self._selected_owner
        self._fill_asset_tree(self._family)
        if owner in self._owner_to_item:
            self._focus_assets_for_owner(owner, switch_tabs=False)
