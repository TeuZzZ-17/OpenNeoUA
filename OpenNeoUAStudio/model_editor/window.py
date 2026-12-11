"""Model editing and textured model-viewing workspace."""

from __future__ import annotations

from pathlib import Path

from PySide6.QtGui import QAction, QDesktopServices
from PySide6.QtCore import Qt, QUrl
from PySide6.QtWidgets import QLabel, QMessageBox, QPushButton, QVBoxLayout


from studio.workbench.window import AssemblyWindow, _BAS_KIND_ROLE, _BAS_NAME_ROLE
from studio.ui.tabs import SetBasMixin
from studio.ui.browsers import EntityListMixin
from studio.exchange.portable import same_path


WINDOW_TITLE = "OpenNeoUA Studio - Model Editor"


def _tab_index(tabs, title: str) -> int:
    """Return the first tab whose visible title matches ``title``."""

    for index in range(tabs.count()):
        if tabs.tabText(index) == title:
            return index
    return -1


class ModelEditorWindow(EntityListMixin, SetBasMixin, AssemblyWindow):
    """Main asset workbench without the dedicated Snapshot workspace."""

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self._configure_model_editor_workspace()
        self._set_document_title(None)
        self._load_default_bas()
        self.statusBar().showMessage(
            "Model Editor: view and edit textured models. Snapshot export "
            "is available from the separate Snapshot Studio workspace."
        )

    def _configure_model_editor_workspace(self) -> None:
        resources_tabs = self._resources_tabs
        editor_tabs = self._editor_tabs
        visuals_tabs = self._visuals_tabs

        entity_panel = self._create_entity_list()
        resources_tabs.insertTab(1, entity_panel, "Entity List")

        texture_index = _tab_index(visuals_tabs, "Textures")
        if texture_index >= 0:
            textures_panel = visuals_tabs.widget(texture_index)
            visuals_tabs.removeTab(texture_index)
            resources_tabs.addTab(textures_panel, "Asset Textures")
            self._asset_textures_panel = textures_panel

        # The set drives both the Entity List and the Bas Manager and is chosen
        # from the Change Set menu; ``_set_combo`` only holds the current one.
        resources_panel = resources_tabs
        self._set_combo = self.entity_browser.set_combo

        visuals_index = self._right_tabs.indexOf(visuals_tabs)
        if visuals_index >= 0:
            self._right_tabs.removeTab(visuals_index)

        # Put the working editor first, followed by resource browsing.
        # Remove/reinsert the existing widgets; no panel is duplicated.
        for panel in (resources_panel, editor_tabs):
            index = self._right_tabs.indexOf(panel)
            if index >= 0:
                self._right_tabs.removeTab(index)
        self._right_tabs.addTab(editor_tabs, "Editor")
        self._right_tabs.addTab(resources_panel, "Resources")

        # Other editors are launched only from the startup workspace selector.
        for action in (
                self.wireframe_editor_action,
                self.entity_designer_action,
                self.map_editor_action):
            action.setVisible(False)

        self.generate_genesis_action = QAction("Generate Model Genesis", self)
        self.generate_genesis_action.triggered.connect(self._generate_genesis_action)
        self.open_model_folder_action = QAction("Open Model Folder", self)
        self.open_model_folder_action.triggered.connect(self._open_model_folder)
        self.file_menu.insertAction(
            self.close_bas_archive_action, self.open_model_folder_action)
        self.apply_states_action = QAction("Apply Changes to Other States", self)
        self.apply_states_action.triggered.connect(self._apply_to_other_states)
        self.file_menu.insertAction(self.exit_action, self.apply_states_action)
        self.apply_states_button = QPushButton(
            "Apply the changes made to this model to its other states")
        self.apply_states_button.setToolTip(
            "Copy the changes made to this model onto its other states "
            "(Normal, Fire, Dead, Genesis...). You choose which states to write.")
        self.apply_states_button.clicked.connect(self._apply_to_other_states)
        self.generate_genesis_button = QPushButton("Generate Model Genesis")
        self.generate_genesis_button.setToolTip(
            "Turn the current model into its animated Genesis (spawn-in) version. "
            "Undo restores it.")
        self.generate_genesis_button.clicked.connect(self.generate_genesis_action.trigger)
        # Quick actions box: the two buttons stacked. The polygon selector moves to the
        # animation toolbar, next to Play / Speed.
        row = self.poly_id_row_layout
        while row.count():
            row.takeAt(0)
        self.poly_id_box.setTitle("Quick Actions")
        panel_layout = self.poly_id_box.parentWidget().layout()
        panel_layout.removeWidget(self.poly_id_box)
        panel_layout.insertWidget(panel_layout.indexOf(self.transform_box) + 1,
                                  self.poly_id_box)
        stack = QVBoxLayout()
        stack.addWidget(self.apply_states_button)
        stack.addWidget(self.generate_genesis_button)
        row.addLayout(stack, 1)
        toolbar = self.animation_toolbar
        toolbar.addSeparator()
        toolbar.addWidget(QLabel(" Polygon ID: "))
        toolbar.addWidget(self.poly_id_spin)
        self.file_menu.aboutToShow.connect(self._sync_generator_actions)
        self.file_menu.aboutToShow.connect(self._sync_model_folder_action)
        self.edit_menu.aboutToShow.connect(self._refresh_model_edit_menu)
        self.addActions([
            self.edit_toggle_action, self.edit_undo_action, self.edit_redo_action,
        ])
        self._refresh_model_edit_menu()

        # Keep the detached container alive because the shared AssemblyWindow
        # still owns the Snapshot controls and their signal connections.
        self._detached_visuals_tabs = visuals_tabs
        self._right_tabs.setCurrentWidget(editor_tabs)

        # Same Wireframe page as the Entity Designer: one widget, both editors.
        from entity_designer.wireframe_panel import TAB_TITLE, WireframePanel
        self.wireframe_panel = WireframePanel(self.viewport, self)
        self._editor_tabs.addTab(self.wireframe_panel, TAB_TITLE)
        strip = getattr(self._right_tabs, "_palette_strip", None)
        if strip is not None:
            strip.refresh()

    def _apply_to_other_states(self):
        from model_editor.state_sync_dialog import StateSyncDialog
        try:
            StateSyncDialog(self).exec()
        except (ValueError, OSError) as exc:
            QMessageBox.information(self, "Apply Changes to Other States", str(exc))

    def _set_family(self, family) -> None:
        super()._set_family(family)
        self.viewport.set_static_tracer(None)
        if hasattr(self, "wireframe_panel"):
            self._sync_model_wireframe()

    def _open_entity_state(self, *args):
        opened = super()._open_entity_state(*args)
        if opened and hasattr(self, "wireframe_panel"):
            self._sync_model_wireframe()
        self._sync_entity_tracer(opened)
        return opened

    def _sync_entity_tracer(self, opened=True) -> None:
        """Show the loaded weapon's tracer trail at rest behind its model."""

        from entity_designer.tracer_overlay import static_tracer
        entity = getattr(self, "_current_entity", None)
        choice = (self.entity_state.currentData()
                  if hasattr(self, "entity_state") else None)
        shown = None
        if (opened and entity is not None and choice is not None
                and entity.values.get("tracer_3ds") and self._entity_model_is_loaded(choice)):
            shown = static_tracer(
                entity.values, entity.source,
                self._family.base_path if self._family is not None else None)
        self.viewport.set_static_tracer(shown)

    def wireframe_export_name(self) -> str:
        """Name the exported wireframe after the model it was drawn from (its VP name)."""

        obj = self._owner_to_obj.get(self._selected_owner) if self._selected_owner else None
        if obj is not None and getattr(obj, "skeleton", None) is not None:
            name = getattr(getattr(obj, "base_object", None), "name", "")
            return name or Path(obj.display_name).stem
        path = self._family.base_path if self._family is not None else None
        # A SET.BAS has no single model to name the file after.
        return path.stem if path is not None and path.name.casefold() != "set.bas" else ""

    def _sync_model_wireframe(self) -> None:
        """Give the Wireframe tab the file named by the loaded game entity."""

        entity = getattr(self, "_current_entity", None)
        choice = (self.entity_state.currentData()
                  if hasattr(self, "entity_state") else None)
        path = None
        if (entity is not None and choice is not None
                and self._entity_model_is_loaded(choice)):
            from entity_designer.wireframe_panel import resolve_wireframe_path
            path = resolve_wireframe_path(
                entity.values.get("wireframe"), entity.source,
                self._family.base_path if self._family is not None else None)
        if path != self.wireframe_panel.current_path:
            self.wireframe_panel.set_current_wireframe(path)

    def _entity_model_is_loaded(self, choice) -> bool:
        """True when the open family is the model state chosen for the entity."""

        family = self._family
        if family is None:
            return False
        if choice.base_name:
            target = self._resolve_family_base_object(family, choice.base_name)
            # A SET.BAS family holds every base; only the active one is the entity's model.
            return (target is not None
                    and self._selected_owner == target.owner_path)
        return (family.base_path is not None
                and same_path(family.base_path, choice.path))

    def _open_visual_texture(
            self, name: str, *, show_preview: bool = False,
            switch_tabs: bool = True) -> None:
        """Open textures from the new Resources > Asset Textures tab."""

        if switch_tabs and hasattr(self, "_asset_textures_panel"):
            self._right_tabs.setCurrentWidget(self._resources_tabs)
            self._resources_tabs.setCurrentWidget(
                self._asset_textures_panel)
        super()._open_visual_texture(
            name, show_preview=show_preview, switch_tabs=False)

    def reload_game_resources(self):
        from studio.assets.catalog import clear_visual_cache
        clear_visual_cache()
        self.entity_browser.reload()
        self.entity_browser.enable_state_column()
        self._entity_choices.clear()
        self._entity_visual_states.clear()
        self.entity_state.clear()
        self._current_entity = None
        self._load_bas_for_set(self.entity_browser.set_number or 1)

    def _load_default_bas(self):
        super()._load_default_bas()
        # open_setbas raises the Resources tab; the Editor stays the landing tab.
        self._right_tabs.setCurrentWidget(self._editor_tabs)




    def _sync_edit_action_states(self) -> None:
        super()._sync_edit_action_states()
        if hasattr(self, "generate_genesis_action"):
            self._sync_generator_actions()

    def _bas_manager_model_item(self):
        """The model selected in the Bas Manager while that tab is shown, else None.

        The Bas Manager works on a model that is not yet in Edit Mode; its context
        menu loads it first. Edit > Generate Model Genesis does the same for the selection.
        """

        if (self._setbas is None
                or self._right_tabs.currentWidget() is not self._resources_tabs
                or self._resources_tabs.currentWidget() is not self._bas_panel):
            return None
        item = self.setbas_tree.currentItem()
        kind = item.data(0, _BAS_KIND_ROLE) if item is not None else None
        return item if kind in ("base", "sklt.class") else None

    def _sync_generator_actions(self) -> None:
        can_apply = (self._family is not None
                     and self._owner_to_obj.get(self._selected_owner) is not None)
        self.apply_states_action.setEnabled(can_apply)
        self.apply_states_button.setEnabled(can_apply)
        if self._bas_manager_model_item() is not None:
            self.generate_genesis_action.setEnabled(True)
            self.generate_genesis_button.setEnabled(True)
            self.generate_genesis_action.setToolTip(
                "Transform the model selected in the Bas Manager into a Genesis. "
                "Undo restores it.")
            return
        reason = self._material_structure_reason()
        obj = self._workbench_obj
        if not reason and (self._family.base_asset is None
                           or self._family.base_asset.tree is None):
            reason = "load a complete BASE asset family first"
        enabled = not reason and obj is not None and bool(obj.skeleton.polygons)
        self.generate_genesis_action.setEnabled(enabled)
        self.generate_genesis_button.setEnabled(enabled)
        tip = ("Generate Genesis on the whole model. Undo restores it."
               if enabled else "Generate Model Genesis: " + (reason or "load a model first"))
        self.generate_genesis_action.setToolTip(tip)

    def _add_model_generator_context_actions(self, menu, item) -> None:
        kind = item.data(0, _BAS_KIND_ROLE) if item is not None else None
        menu.addSeparator()
        action = menu.addAction("Generate Model Genesis")
        action.setEnabled(kind in ("base", "sklt.class"))
        action.triggered.connect(
            lambda _checked=False: self._generate_from_setbas_item(item))

    def _model_folder(self) -> Path | None:
        family = self._family
        if family is None:
            return None
        source = family.base_path or family.setbas_path
        if source is None:
            return None
        folder = Path(source).absolute().parent
        return folder if folder.is_dir() else None

    def _sync_model_folder_action(self) -> None:
        self.open_model_folder_action.setEnabled(self._model_folder() is not None)

    def _open_model_folder(self) -> None:
        folder = self._model_folder()
        if folder is None:
            self._notify("No model folder is available.", 7000)
        elif not QDesktopServices.openUrl(QUrl.fromLocalFile(str(folder))):
            QMessageBox.warning(self, "Could not open folder", str(folder))

    def _refresh_model_edit_menu(self) -> None:
        self.edit_menu.clear()
        self._populate_model_edit_menu(self.edit_menu)
        self._add_model_menu_actions(self.edit_menu)

    def _create_viewport_context_menu(self, position=None):
        menu = super()._create_viewport_context_menu(position)
        self._add_model_menu_actions(menu)
        return menu

    def _add_model_menu_actions(self, menu) -> None:
        self._sync_generator_actions()
        reset_camera = menu.actions()[-1]
        menu.insertAction(reset_camera, self.generate_genesis_action)
        menu.insertSeparator(reset_camera)
        self._sync_model_folder_action()
        menu.addAction(self.open_model_folder_action)

    def _generate_from_setbas_item(self, item) -> None:
        if self._setbas is None or item is None:
            return
        kind = item.data(0, _BAS_KIND_ROLE)
        if kind not in ("base", "sklt.class"):
            return
        if kind == "base":
            name = item.data(0, _BAS_NAME_ROLE) or item.text(0)
            _family, target, _offset = self._resolve_setbas_base(str(name))
            if target is None:
                return
            if target is not self._owner_to_obj.get(self._selected_owner) \
                    and not self._confirm_discard_geometry():
                return
            if self._activate_setbas_base(str(name)) is None:
                return
        else:
            index = item.data(0, Qt.ItemDataRole.UserRole)
            if index is None:
                return
            resource = self._setbas.resources[index]
            obj = self._owner_to_obj.get(self._selected_owner)
            same_model = (obj is not None and self._family is not None
                          and self._family.setbas_archive is self._setbas
                          and obj.base_object.skeleton_name.replace("\\", "/").casefold()
                          == resource.resource_name.replace("\\", "/").casefold())
            if not same_model:
                if not self._confirm_discard_geometry():
                    return
                if not self._preview_setbas_skeleton(
                        resource, confirm_discard=False):
                    return
        self._right_tabs.setCurrentWidget(self._editor_tabs)
        self._editor_tabs.setCurrentWidget(self._model_editor_panel)
        self._sync_tab_edit_mode()
        self._generate_genesis()

    def _generate_genesis_action(self) -> None:
        """File / viewport menu: the Bas Manager selection, else the current model."""

        item = self._bas_manager_model_item()
        if item is not None:
            self._generate_from_setbas_item(item)
        else:
            self._generate_genesis()

    def _generate_genesis(self) -> None:
        if not self._require_editing("Generate Model Genesis"):
            return
        if self._family is None or self._family.base_asset is None:
            self._notify("Generate Model Genesis requires a complete BASE asset family.", 6000)
            return
        from .genesis_generator import generate_genesis
        try:
            self._apply_material_structure(
                "Generate Model Genesis",
                lambda: generate_genesis(self._family, self._workbench_obj))
        except Exception as exc:
            QMessageBox.warning(self, "Generate Model Genesis failed", str(exc))
            return
        self._notify("Genesis generated. Undo restores the original model; "
                     "Export Asset Family saves the result.", 7000)

    def _set_document_title(self, path: str | Path | None) -> None:
        if hasattr(self, "open_model_folder_action"):
            self._sync_model_folder_action()
        if path is None:
            self.setWindowTitle(WINDOW_TITLE)
            return
        full_path = Path(path).expanduser().resolve(strict=False)
        self.setWindowTitle(
            f"{WINDOW_TITLE} - {full_path.name} - {full_path}"
        )
