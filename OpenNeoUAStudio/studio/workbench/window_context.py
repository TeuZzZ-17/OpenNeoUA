"""AssemblyWindow mixin: context menus and copy actions for asset, texture and generic tree items."""

from __future__ import annotations

from PySide6.QtCore import Qt
from PySide6.QtGui import QAction
from PySide6.QtWidgets import QApplication, QMenu, QTreeWidget
from pathlib import Path
from studio.workbench.common import _BAS_KIND_ROLE, _BAS_NAME_ROLE, _reveal_in_file_manager


class _ContextMenusMixin:
    def _checkable(self, text: str, slot, checked: bool = False) -> QAction:
        action = QAction(text, self)
        action.setCheckable(True)
        action.toggled.connect(slot)
        action.setChecked(checked)
        return action

    @staticmethod
    def _prepare_context_item(widget, position):
        item = widget.itemAt(position)
        if item is not None and not item.isSelected() \
                and item.flags() & Qt.ItemFlag.ItemIsSelectable:
            widget.clearSelection()
            item.setSelected(True)
            widget.setCurrentItem(item)
        return item

    @staticmethod
    def _widget_item_text(widget, item) -> str:
        if isinstance(widget, QTreeWidget):
            return "\t".join(item.text(column)
                             for column in range(widget.columnCount()))
        return item.text()

    def _copy_widget_items(self, widget, selected_only: bool = True) -> None:
        items = widget.selectedItems() if selected_only else []
        if not selected_only:
            if isinstance(widget, QTreeWidget):
                def collect(parent):
                    rows = [parent]
                    for index in range(parent.childCount()):
                        rows.extend(collect(parent.child(index)))
                    return rows
                for index in range(widget.topLevelItemCount()):
                    items.extend(collect(widget.topLevelItem(index)))
            else:
                items = [widget.item(index) for index in range(widget.count())]
        text = "\n".join(self._widget_item_text(widget, item)
                         for item in items)
        if text:
            QApplication.clipboard().setText(text)
            self._notify(
                f"Copied {len(items)} item(s) to the clipboard.", 5000)

    def _copy_text(self, text: str, success_message: str) -> None:
        if not text:
            self._notify("Nothing was copied.")
            return
        QApplication.clipboard().setText(text)
        self._notify(success_message, 5000)

    def _copy_texture_names(self, names: list[str]) -> None:
        count = len(names)
        message = ("Texture name copied successfully."
                   if count == 1 else
                   f"{count} texture names copied successfully.")
        self._copy_text("\n".join(names), message)

    def _show_generic_item_context_menu(self, widget, position) -> None:
        self._prepare_context_item(widget, position)
        menu = QMenu(widget)
        selected = widget.selectedItems()
        copy_selected = menu.addAction(
            f"Copy selected ({len(selected)})" if len(selected) > 1
            else "Copy selected")
        copy_selected.setEnabled(bool(selected))
        copy_selected.triggered.connect(
            lambda: self._copy_widget_items(widget, True))
        copy_all = menu.addAction("Copy all")
        copy_all.triggered.connect(
            lambda: self._copy_widget_items(widget, False))
        menu.addSeparator()
        select_all = menu.addAction("Select all")
        select_all.triggered.connect(widget.selectAll)
        menu.exec(widget.viewport().mapToGlobal(position))

    def _show_setbas_context_menu(self, position) -> None:
        item = self.setbas_tree.itemAt(position)
        menu = QMenu(self.setbas_tree)
        self._setbas_context_item = item
        resources = self._setbas_selected_resources()
        base_names = self._selected_setbas_base_names()
        extract_total = len(resources) + len(base_names)
        kind = item.data(0, _BAS_KIND_ROLE) if item is not None else None
        preview = menu.addAction(
            "Preview", lambda: self._preview_setbas_resource(item))
        preview.setEnabled(kind in (
            "base", "sklt.class", "ilbm.class", "bmpanim.class"))
        playing = (item is self.setbas_tree.currentItem()
                   and self.viewport._anim_playing)
        playback = menu.addAction(
            "Pause" if playing else "Play",
            lambda: self._play_setbas_item(item))
        playback.setEnabled(self._setbas_item_has_animation(item))
        menu.addSeparator()
        extract = menu.addAction(
            f"Extract File ({extract_total})" if extract_total > 1
            else "Extract File")
        extract.setEnabled(extract_total > 0)
        extract.triggered.connect(self._extract_setbas_selected)
        menu.addAction(
            "Extract Loose Set",
            self._export_runtime_loose_set).setEnabled(
                self._setbas is not None)
        if len(base_names) > 1:
            export_family = menu.addAction(f"Export Model ({len(base_names)})")
            export_family.triggered.connect(
                lambda: self._export_setbas_base_names_model(base_names))
            export_onua = menu.addAction(
                f"Export Model as Archive (.ONUA) ({len(base_names)})")
            export_onua.triggered.connect(
                lambda: self._export_setbas_base_names_onua(base_names))
        else:
            export_family = menu.addAction(
                "Export Model",
                lambda: self._export_setbas_resource_family(item))
            export_family.setEnabled(kind in (
                "base", "sklt.class", "ilbm.class", "bmpanim.class"))
            export_onua = menu.addAction(
                "Export Model as Archive (.ONUA)",
                lambda: self._export_setbas_base_onua(item))
            export_onua.setEnabled(kind == "base" and item is not None)
        self._add_model_generator_context_actions(menu, item)
        if kind == "base" and item is not None:
            base_name = (
                item.data(0, _BAS_NAME_ROLE) or item.text(0)).strip()
            menu.addSeparator()
            menu.addAction(
                "Show Dependencies",
                lambda: self._show_setbas_base_dependencies(base_name))
            menu.addAction(
                "Edit BASE Dependencies",
                lambda: self._edit_setbas_base_dependencies(base_name))
        if resources:
            menu.addSeparator()
            copy_names = menu.addAction("Copy resource name(s)")
            copy_names.triggered.connect(lambda: self._copy_text(
                "\n".join(resource.resource_name for resource in resources),
                f"Copied {len(resources)} BAS resource name(s)."))
        elif kind == "base" and item is not None:
            base_name = (
                item.data(0, _BAS_NAME_ROLE) or item.text(0)).strip()
            menu.addSeparator()
            copy_name = menu.addAction("Copy BASE Name")
            copy_name.triggered.connect(lambda: self._copy_text(
                base_name, "BASE name copied successfully."))
        menu.addSeparator()
        menu.addAction("Select All Resources", self.setbas_tree.selectAll)
        if self._last_output_directory is not None:
            menu.addAction("Open File Location",
                           self._open_last_output_folder)
        try:
            menu.exec(self.setbas_tree.viewport().mapToGlobal(position))
        finally:
            self._setbas_context_item = None

    def _add_model_generator_context_actions(self, menu, item) -> None:
        """Allow the Model Editor to extend the shared resource menu."""

    def _asset_item_path(self, item) -> Path | None:
        if item is None or self._family is None:
            return None
        data = item.data(0, Qt.ItemDataRole.UserRole)
        if not data:
            return None
        kind, payload = data
        if kind == "base":
            return self._family.base_path
        if kind in ("skeleton", "child") and payload is not None:
            ref = getattr(payload, "skeleton_ref", None)
            return Path(ref.path) if ref and ref.path else None
        if kind == "texture":
            ref = self._family.texture_refs.get(payload)
            return Path(ref.path) if ref and ref.path else None
        if kind == "animation":
            ref = self._family.animation_refs.get(payload)
            return Path(ref.path) if ref and ref.path else None
        if kind == "dependency_candidate":
            _name, candidate = payload
            if candidate and not str(candidate).startswith("SET.BAS:"):
                return Path(candidate)
        return None

    def _remember_component_selection(self, item) -> None:
        data = item.data(0, Qt.ItemDataRole.UserRole) if item is not None else None
        if data and data[0] in ("skeleton", "texture", "animation"):
            kind, payload = data
            name = (payload.base_object.skeleton_name
                    if kind == "skeleton" else str(payload))
            self._last_component_selection = (kind, name)
        else:
            self._last_component_selection = None

    def _remember_texture_selection(self, item) -> None:
        name = item.data(Qt.ItemDataRole.UserRole) if item is not None else None
        self._last_component_selection = (
            ("texture", str(name)) if name else None)

    def _reveal_asset_item(self, item) -> None:
        path = self._asset_item_path(item)
        if path is None:
            self.statusBar().showMessage("No on-disk file to reveal.")
            return
        _reveal_in_file_manager(path)

    def _play_asset_animation(self, item) -> None:
        if self._family is None or item is None:
            return
        data = item.data(0, Qt.ItemDataRole.UserRole)
        if not data or data[0] != "animation":
            return
        name = data[1]
        owner = self._tree_owner_for_item(item)
        if owner and owner != self._selected_owner:
            self.statusBar().showMessage(
                "Asset Dependencies is a viewer: select that model first "
                "before playing its animation.", 6000)
            return
        self._sync_animation_controls()
        if name not in self._family.animations or not self.viewport.has_animation:
            self.statusBar().showMessage(
                f"Animation {name} is not available in the current preview.")
            return
        self.play_button.setChecked(True)
        self.statusBar().showMessage(f"Playing animation: {name}")

    def _pause_asset_animation(self) -> None:
        self.play_button.setChecked(False)
        self.statusBar().showMessage("Animation paused.")

    def _show_asset_context_menu(self, position) -> None:
        item = self._prepare_context_item(self.asset_tree, position)
        if item is None:
            return
        data = item.data(0, Qt.ItemDataRole.UserRole)
        menu = QMenu(self.asset_tree)
        if data:
            kind, payload = data
            if kind == "texture":
                preview = menu.addAction("Preview Texture")
                preview.setEnabled(self._family is not None
                                   and self._visual_texture_available(payload))
                preview.triggered.connect(
                    lambda: self._open_visual_texture(
                        payload, show_preview=True, switch_tabs=False))
                export = menu.addAction("Export Texture as PNG")
                export.setEnabled(self._visual_texture_available(payload))
                export.triggered.connect(
                    lambda: self._export_family_textures_png([payload]))
                export_ilbm = menu.addAction("Export Texture as ILBM")
                export_ilbm.setEnabled(
                    self._visual_texture_available(payload))
                export_ilbm.triggered.connect(
                    lambda: self._export_family_textures_ilbm([payload]))
            elif kind == "animation":
                if self.play_button.isChecked():
                    pause = menu.addAction("Pause")
                    pause.triggered.connect(self._pause_asset_animation)
                else:
                    play = menu.addAction("Play")
                    play.setEnabled(self._family is not None
                                    and payload in self._family.animations)
                    play.triggered.connect(
                        lambda: self._play_asset_animation(item))
            if kind in ("base", "child"):
                menu.addAction(
                    "Edit BASE Dependencies",
                    lambda: self._edit_base_dependencies_for_item(item))
        dependency_target = self._dependency_target_for_item(item)
        if dependency_target is not None:
            logical_name, candidate = dependency_target
            menu.addSeparator()
            select_resource = menu.addAction(
                "Select Resource", self._select_dependency_resource)
            select_resource.setEnabled(bool(logical_name))
            use = menu.addAction(
                "Use Selected Source", self._use_selected_candidate)
            use.setEnabled(bool(candidate))
            keep = menu.addAction("Keep for Session", self._keep_for_session)
            keep.setEnabled(bool(logical_name))
            revert = menu.addAction("Revert Source", self._clear_override)
            revert.setEnabled(bool(logical_name))
            dep = self._dep_for_name(logical_name)
            candidates = self._dependency_candidate_paths(logical_name, dep)
            if candidates:
                candidates_menu = menu.addMenu("Available Sources")
                for label, path in candidates:
                    candidates_menu.addAction(
                        label, lambda checked=False, name=logical_name,
                        selected=path: self._apply_dependency_candidate(
                            name, selected))
        data = item.data(0, Qt.ItemDataRole.UserRole)
        owner = self._tree_owner_for_item(item)
        export_family = menu.addAction("Export Model")
        export_family.setEnabled(bool(owner or (data and data[0] in (
            "skeleton", "texture", "animation"))))

        def export_current_family() -> None:
            if data and data[0] in ("skeleton", "texture", "animation"):
                self._remember_component_selection(item)
            else:
                self._last_component_selection = None
                if owner:
                    self._selected_owner = owner
            self._save_model_as()

        export_family.triggered.connect(export_current_family)
        export_onua = menu.addAction("Export Model as Archive (.ONUA)")
        export_onua.setEnabled(bool(data and data[0] == "base"))

        def export_current_onua() -> None:
            if not data or data[0] != "base":
                return
            fam_obj = data[1]
            if fam_obj is not None:
                self._selected_owner = fam_obj.owner_path
            self._export_onua_archive()

        export_onua.triggered.connect(export_current_onua)
        path = self._asset_item_path(item)
        if path is not None:
            menu.addAction("Browse Source File",
                           lambda: self._reveal_asset_item(item))
        menu.addSeparator()
        menu.addAction("Copy Info", lambda: self._copy_text(
            self._widget_item_text(self.asset_tree, item),
            "Asset information copied successfully."))
        menu.exec(self.asset_tree.viewport().mapToGlobal(position))

    def _selected_texture_names(self) -> list[str]:
        names = []
        for item in self.texture_list.selectedItems():
            name = item.data(Qt.ItemDataRole.UserRole)
            if name and name not in names:
                names.append(name)
        return names

    def _show_texture_context_menu(self, position) -> None:
        self._prepare_context_item(self.texture_list, position)
        names = self._selected_texture_names()
        menu = QMenu(self.texture_list)
        preview = menu.addAction("Preview")
        preview.setEnabled(
            len(names) == 1 and self._visual_texture_available(names[0]))
        preview.triggered.connect(
            lambda: self._preview_family_texture(names[0]) if names else None)
        export = menu.addAction(
            f"Export selected as PNG ({len(names)})" if len(names) > 1
            else "Export Selected as PNG")
        export.setEnabled(bool(names))
        export.triggered.connect(
            lambda: self._export_family_textures_png(names))
        export_ilbm = menu.addAction(
            f"Export selected as ILBM ({len(names)})" if len(names) > 1
            else "Export Selected as ILBM")
        export_ilbm.setEnabled(bool(names))
        export_ilbm.triggered.connect(
            lambda: self._export_family_textures_ilbm(names))
        if len(names) == 1 and self._family is not None:
            ref = self._family.texture_refs.get(names[0])
            if ref and ref.path:
                menu.addAction(
                    "Browse Source File",
                    lambda: _reveal_in_file_manager(ref.path))
        if names:
            menu.addSeparator()
            menu.addAction("Copy texture name(s)",
                           lambda: self._copy_texture_names(names))
        menu.addSeparator()
        menu.addAction("Select All Textures", self.texture_list.selectAll)
        menu.exec(self.texture_list.viewport().mapToGlobal(position))
