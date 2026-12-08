"""Sector Editor context menus, cell selection, model placement, cell clipboard, rotation and sector copy/paste/clear."""

from __future__ import annotations

from copy import deepcopy
from PySide6.QtCore import Qt, QItemSelectionModel, QEvent
from PySide6.QtGui import QIcon, QKeyEvent
from PySide6.QtWidgets import QApplication, QMenu, QMessageBox
from .viewport import covers_sector
from studio.ui.cursor_themes import studio_cursor


class _SectorCellsMixin:
    def _sector_menu(self, point):
        item = self.sectors.itemAt(point)
        if item is None or self.document is None or self.sectors.carrying:
            return
        number = item.data(Qt.ItemDataRole.UserRole)
        if item.isSelected():
            self.sectors.setCurrentItem(item, QItemSelectionModel.SelectionFlag.NoUpdate)
        else:
            self.sectors.setCurrentItem(item)
        if self.current_sector != number:
            return
        self._update_sector_actions()
        menu = QMenu(self)
        if number not in self.document.sdf.sectors:
            menu.addAction("Create sector here", self.add_sector)
            menu.addSeparator()
        for key in ("import_sector", "export_sector", "overwrite_sector", None, "wipe_sector", "clear_sector", None,
                    "copy_sector", "cut_sector"):
            if key is None:
                menu.addSeparator()
            else:
                menu.addAction(self.actions[key])
        self._prepare_menu(menu)
        menu.exec(self.sectors.viewport().mapToGlobal(point))

    def _model_menu(self, point):
        item = self.models.itemAt(point)
        if item is None:
            return
        mid = item.data(Qt.ItemDataRole.UserRole)
        self.models.setCurrentItem(item)
        if self.model_combo.currentData() != mid:
            return
        menu = QMenu(self)
        menu.addAction("Apply to selected cells", self.apply_model)
        menu.addAction("Preview model", lambda: self.preview_mode.setCurrentIndex(1))
        menu.addAction("Edit definition", lambda: self.tabs.setCurrentWidget(self.definitions_page))
        menu.addAction("Find sectors using this model", self.find_model_usage)
        menu.addAction("Duplicate model", lambda: self.add_model(duplicate=True))
        self._prepare_menu(menu)
        menu.exec(self.models.viewport().mapToGlobal(point))

    def _connect_cell_view(self, view):
        view.cellsPicked.connect(self.select_cell)
        view.cellsRangePicked.connect(self.select_cell_range)
        view.cellContextRequested.connect(self._cell_menu)
        view.modelDropped.connect(self.drop_model)
        view.placementRequested.connect(self.finish_cell_placement)
        view.placementHovered.connect(self.preview_cell_placement)
        view.operationCancelled.connect(self.cancel_interaction)
        view.previewFailed.connect(lambda message: self.statusBar().showMessage(message, 6000))
        view.cellsBoxPicked.connect(self.select_cell_box)
        view.selectionCleared.connect(self.clear_cell_selection)
        view.cellDragStarted.connect(self.start_cell_drag)
        view.navigationRequested.connect(self.navigate_browser)
        view.applyRequested.connect(self.confirm_placement)
        view.cellActivated.connect(self._cell_activated)
        view.rotationChosen.connect(self.finish_rotation)

    def _cell_menu(self, index, global_point):
        if self.document is None or self.current_sector not in self.document.sdf.sectors:
            return
        if index not in self.selected_cells:
            self.select_cell(index)
        if index not in self.selected_cells:
            return
        self.cancel_preview()
        menu = QMenu(self)
        for key in ("copy", "cut", "paste", "clear", "rotate", "select_all"):
            menu.addAction(self.actions[key])
        menu.addMenu(self.state_menu)
        self._prepare_menu(menu)
        menu.exec(global_point)

    def _selected_sector_numbers(self):
        """Defined sectors among the selected slots, always including the current one."""
        numbers = {item.data(Qt.ItemDataRole.UserRole) for item in self.sectors.selectedItems()}
        numbers.add(self.current_sector)
        return sorted(n for n in numbers if n in self.document.sdf.sectors)

    def _selected_slots(self):
        numbers = {item.data(Qt.ItemDataRole.UserRole) for item in self.sectors.selectedItems()}
        return sorted(numbers | {self.current_sector})

    def _update_sector_actions(self):
        defined = bool(self.document and self._selected_sector_numbers())
        for key in ("copy_sector", "cut_sector", "clear_sector", "wipe_sector", "export_sector"):
            self.actions[key].setEnabled(defined)
        self._update_overwrite_sector_action()
        self.actions["import_sector"].setEnabled(self.document is not None)
        if self.document is not None:
            count = len(self.sectors.selectedItems())
            if count > 1 and not self._syncing:
                self.statusBar().showMessage(f"{count} sector slots selected · Sector tools and the connection family apply to all of them.", 5000)

    def _sector_has_changes(self, *, include_pending=True):
        number = self.current_sector
        if self.document is None or number not in self.document.sdf.sectors:
            return False
        baseline = self._sector_write_snapshots.get(number)
        if baseline is None:
            baseline = self.document.sector_snapshot(number, saved=True)
        comment = self.description.text() if include_pending and self._pending_sector_fields() else None
        current = self.document.sector_snapshot(number, comment=comment)
        if self._sector_origin(number) is None and baseline is not None:
            # A SET.SDF sector keeps only its table rows: map icons need an external sector.
            current, baseline = current[:3], baseline[:3]
        return (current != baseline
                or (include_pending and self._pending_model()
                    and number in self.document.sectors_using_model(self._editing_model_id)))

    def _update_overwrite_sector_action(self):
        """Overwrite Sector and Overwrite Set are available only with changes to write."""
        self.actions["overwrite_sector"].setEnabled(self._sector_has_changes())
        self.actions["save"].setEnabled(self._set_has_changes())

    def _browse_tab_changed(self, index):
        self.cancel_preview()
        if hasattr(self, "models_page") and self.tabs.widget(index) is self.models_page:
            self._browse_preview = True
            self._update_ghost()

    def cancel_interaction(self):
        self.cancel_preview()
        self.cancel_sector_copy()
        for view in (self.view, self.cell_grid):
            view.cancel_gesture()

    def cancel_preview(self):
        self._placement = None
        self._placement_hover = None
        self._browse_preview = False
        for view in (self.view, self.cell_grid):
            view.placement_active = False
            view.rotation_choices = None
            view.set_ghost()
            view.setCursor(studio_cursor("point"))
            view.update()

    def _update_ghost(self):
        if self._placement is not None:
            return
        defined = self.document is not None and self.current_sector in self.document.sdf.sectors
        model = self.model_combo.currentData() if self._browse_preview and defined else None
        for view in (self.view, self.cell_grid):
            view.set_ghost(model, self.selected_cells if model is not None else ())

    def _place_model(self, model):
        """Put a model into the selected cells; a whole-sector model takes the full sector."""
        sector = self.document.sdf.sectors[self.current_sector]
        whole = not sector.single and covers_sector(self.library, model)

        def apply():
            self.document.assign_model(self.current_sector, self.selected_cells, model,
                                       self.state.currentIndex(), whole=whole)
            if whole:
                self.selected_cells = {4}
                self.statusBar().showMessage("This model covers the whole sector: the sector is now one large cell.", 6000)
        self._run_edit(apply)

    def drop_model(self, model, cell):
        self.cancel_preview()
        if self.document is None or self.current_sector not in self.document.sdf.sectors:
            return
        if cell not in self.selected_cells:
            self.select_cell(cell)
        if cell in self.selected_cells:
            self._place_model(model)

    def _cell_activated(self, cell):
        """Double-click in a cell view places the model previewed from the Models tab."""
        if not self._browse_preview or self.tabs.currentWidget() is not self.models_page:
            return
        if cell not in self.selected_cells:
            self.select_cell(cell)
        self.apply_model()

    def _sector_activated(self, item):
        if self.document is not None and item.data(Qt.ItemDataRole.UserRole) not in self.document.sdf.sectors:
            self.add_sector()

    def select_cell_range(self, index):
        anchor = self._selection_anchor
        rows = sorted((anchor // 3, index // 3))
        cols = sorted((anchor % 3, index % 3))
        self._commit_sector_fields()
        self.selected_cells = {row * 3 + col for row in range(rows[0], rows[1] + 1)
                               for col in range(cols[0], cols[1] + 1)}
        self._load_sector_fields()

    def _prepare_menu(self, menu):
        for item in (menu, *menu.findChildren(QMenu)):
            item.installEventFilter(self)

    def eventFilter(self, watched, event):
        if isinstance(watched, QMenu) and event.type() == QEvent.Type.KeyPress:
            keys = {Qt.Key.Key_W: Qt.Key.Key_Up, Qt.Key.Key_S: Qt.Key.Key_Down,
                    Qt.Key.Key_A: Qt.Key.Key_Left, Qt.Key.Key_D: Qt.Key.Key_Right}
            if event.key() in keys:
                QApplication.sendEvent(watched, QKeyEvent(event.type(), keys[event.key()], event.modifiers()))
                return True
        return super().eventFilter(watched, event)

    def navigate_browser(self, key, modifiers):
        browser = self.models if self.tabs.currentWidget() is self.models_page else self.sectors
        browser.keyPressEvent(QKeyEvent(QEvent.Type.KeyPress, key, modifiers))

    def confirm_placement(self):
        if self._placement is not None:
            target = self._placement.get("target")
            if target is not None:
                self.finish_cell_placement(target)
        elif self.selected_cells:
            self.apply_model()

    def select_cell_box(self, cells, additive=False):
        self._commit_sector_fields()
        self.cancel_preview()
        self.selected_cells = (self.selected_cells | set(cells)) if additive else set(cells)
        self._load_sector_fields()

    def clear_cell_selection(self):
        self.select_cell_box(set())
        if not self.selected_cells:
            self.sectors.clearSelection()

    def start_cell_drag(self, origin):
        if origin not in self.selected_cells:
            self.select_cell(origin)
        if origin not in self.selected_cells:
            return
        self.start_cell_placement()
        if self._placement is not None:
            self._placement["origin"] = origin

    def start_cell_placement(self, checked=False):
        if not self.selected_cells or self.document is None or self.current_sector not in self.document.sdf.sectors:
            return
        self._commit_sector_fields()
        self.cancel_preview()
        self._placement = {"kind": "move", "number": self.current_sector,
                           "sources": tuple(sorted(self.selected_cells)), "target": None}
        for view in (self.view, self.cell_grid):
            view.placement_active = True
            view.setCursor(studio_cursor("move"))
        self.statusBar().showMessage("Move: drag or click a destination | Enter: confirm | Esc: cancel")

    def _arm_clipboard(self):
        if self._copied_cells is None or self.document is None or self.current_sector not in self.document.sdf.sectors:
            return
        self.cancel_preview()
        self._placement = {"kind": "paste", "clipboard": self._copied_cells,
                           "sources": self._copied_positions, "target": None}
        for view in (self.view, self.cell_grid):
            view.placement_active = True
            view.setCursor(studio_cursor("copy"))
        self.preview_cell_placement(min(self.selected_cells, default=4))
        self.statusBar().showMessage("Paste preview: point at a destination | Click / Enter / Ctrl+V: place | Esc: cancel")

    def _placement_cells(self, target):
        operation = self._placement
        sector = self.document.sdf.sectors[self.current_sector]
        sources = operation["sources"]
        if target is None or not sources:
            return ()
        if sector.single:
            return (4,) if len(sources) == 1 and target == 4 else ()
        if operation["kind"] == "paste" and len(sources) == 1 and target in self.selected_cells:
            return tuple(sorted(self.selected_cells))
        origin = operation.get("origin", min(sources))
        dr, dc = target // 3 - origin // 3, target % 3 - origin % 3
        cells = [(cell // 3 + dr, cell % 3 + dc) for cell in sources]
        return tuple(row * 3 + col for row, col in cells) if all(0 <= row < 3 and 0 <= col < 3 for row, col in cells) else ()

    def preview_cell_placement(self, target):
        if self._placement is None or target == self._placement_hover:
            return
        self._placement_hover = target
        operation = self._placement
        cells = self._placement_cells(target)
        operation["target"] = target if cells else None
        operation["cells"] = cells
        placements = []
        if cells:
            if operation["kind"] == "paste":
                clipboard = operation["clipboard"]
                for index, cell in enumerate(cells):
                    bid = clipboard.cells[index % len(clipboard.cells)]
                    mid = clipboard.tables.buildings[bid].state(self.state.currentIndex())
                    placements.append((clipboard.tables.models[mid].base, cell))
            else:
                sector = self.document.sdf.sectors[operation["number"]]
                for source, cell in zip(operation["sources"], cells):
                    bid = sector.subsects[0 if sector.single else source]
                    mid = self.document.sdf.buildings[bid].state(self.state.currentIndex())
                    placements.append((mid, cell))
        hidden = operation["sources"] if cells and operation["kind"] == "move" else ()
        for view in (self.view, self.cell_grid):
            view.set_ghost(cells=cells, placements=placements, hidden=hidden)
            view.setCursor(studio_cursor("forbidden") if not cells else
                           studio_cursor("move") if operation["kind"] == "move" else studio_cursor("copy"))

    def finish_cell_placement(self, target):
        if self._placement is None:
            return
        self._placement_hover = None
        self.preview_cell_placement(target)
        operation = self._placement
        cells = operation.get("cells", ())
        if not cells:
            self.statusBar().showMessage("The full selection must fit inside the sector.", 4000)
            return
        def apply():
            if operation["kind"] == "paste":
                self.document.paste_cells(self.current_sector, cells, operation["clipboard"])
            else:
                self.document.relocate_cells(operation["number"], operation["sources"], min(cells), move=True)
            self.selected_cells = set(cells)
        self._run_edit(apply)

    def cut_cells(self):
        if self.copy_cells(preview=False):
            self.clear_cells()
            self._arm_clipboard()

    def clear_cells(self):
        if self._is_buildings_tab_active():
            self.building_editor.remove_selected_flak()  # Delete removes the selected turret here
            return
        if self.selected_cells and self.document and self.current_sector in self.document.sdf.sectors:
            self._run_edit(lambda: self.document.assign_building(self.current_sector, self.selected_cells, 0))

    def change_cell_state(self, state):
        if self.selected_cells and self.document and self.current_sector in self.document.sdf.sectors:
            self._run_edit(lambda: self.document.shift_state(self.current_sector, self.selected_cells, state))

    def start_rotation(self):
        """Show an arrow for every way the selected cells can turn; Esc or a click elsewhere cancels."""
        if self.document is None or self.current_sector not in self.document.sdf.sectors:
            return
        self._commit_sector_fields()
        self.cancel_preview()
        if self.document.sdf.sectors[self.current_sector].single:
            self.statusBar().showMessage("A one large cell sector has nothing to rotate.", 5000)
            return
        choices = {0: True}
        for quarter in (1, 2, 3):
            mapping = self.document.rotated_cells(self.selected_cells, quarter)
            choices[quarter] = mapping is not None and any(a != b for a, b in mapping.items())
        if not any(choices[q] for q in (1, 2, 3)):
            self.statusBar().showMessage("Select two or more cells to rotate them.", 5000)
            return
        for view in (self.view, self.cell_grid):
            view.rotation_choices = choices
            view.update()
        self.statusBar().showMessage("Rotate: click the arrow of the new direction | Esc: cancel")

    def finish_rotation(self, quarters):
        if quarters == 0:
            self.cancel_preview()
            return
        def apply():
            self.selected_cells = self.document.rotate_cells(self.current_sector, self.selected_cells, quarters)
        self._run_edit(apply)

    def copy_sectors(self, *, cut=False):
        """Pick up the selected sectors; releasing the mouse on a slot places them."""
        if self.document is None or not self._commit_forms():
            return
        numbers = self._selected_sector_numbers()
        if not numbers:
            return
        self._copied_sectors = {"sectors": [deepcopy(self.document.sdf.sectors[n]) for n in numbers],
                                "cut": cut, "sources": numbers}
        first_item = self._item_by_id(self.sectors, numbers[0])
        self.sectors.start_carry(first_item.icon() if first_item is not None else QIcon(), len(numbers))
        verb = "Move" if cut else "Copy"
        self.statusBar().showMessage(f"{verb} {len(numbers)} sector(s): release the mouse on a slot to place | Esc: cancel")

    def cancel_sector_copy(self):
        if self.sectors.carrying:
            self.sectors.stop_carry()
            self._copied_sectors = None
            self.statusBar().clearMessage()

    def paste_sectors(self, target):
        clip = self._copied_sectors
        self.cancel_sector_copy()
        if clip is None or self.document is None:
            return
        def apply():
            placed = self.document.paste_sectors(clip["sectors"], target,
                                                 remove=clip["sources"] if clip["cut"] else ())
            self.current_sector = placed[0]
            self.selected_cells = {4}
            self.statusBar().showMessage(f"Placed {len(placed)} sector(s) from slot {placed[0]:03d}.", 5000)
        self._run_edit(apply, reset=True)

    def clear_sectors(self):
        if self.document is not None and self._selected_sector_numbers():
            self._run_edit(lambda: self.document.clear_sectors(self._selected_sector_numbers()))

    def wipe_sectors(self):
        numbers = self._selected_sector_numbers() if self.document is not None else []
        if not numbers:
            return
        choice = QMessageBox.question(self, "Wipe sector",
            f"Remove {len(numbers)} sector definition(s)? Their slots become free. "
            "Existing maps may still refer to these sector IDs.")
        if choice == QMessageBox.StandardButton.Yes:
            self._run_edit(lambda: self.document.wipe_sectors(numbers))
