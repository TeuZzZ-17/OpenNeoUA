"""Sector Editor tables and forms: refresh, filters, preview cards, sector and model fields."""

from __future__ import annotations

from dataclasses import replace
from PySide6.QtCore import Qt, QItemSelectionModel
from PySide6.QtGui import QIcon
from PySide6.QtWidgets import QMessageBox
from map_editor.core.sector_resolver import SectorResolver
from map_editor.ui.preview_cards import DETAIL_ROLE, set_card
from .document import table_issues, MODEL_LIMIT, BUILDING_LIMIT
from .previews import PREVIEW_MAX_PIXELS, visible_items
from studio.ui.sorting import SortableListItem
from .window_common import PREVIEW_ROLE, STATES


class _SectorFormsMixin:
    def _bind_tables(self):
        self.assets.sdf = self.document.sdf
        self.library.resolver = SectorResolver(self.document.sdf)
        self.library._meshes.clear()

    def _refresh(self, *, reset=False):
        if self.document is None:
            return
        self._syncing = True
        self._bind_tables()
        sdf = self.document.sdf
        selected_sectors = {item.data(Qt.ItemDataRole.UserRole) for item in self.sectors.selectedItems()}
        self.sectors.blockSignals(True)
        self.sectors.clear()
        for number in range(256):
            item = SortableListItem()
            self._set_sector_card(item, number)
            item.setData(Qt.ItemDataRole.UserRole, number)
            self.sectors.addItem(item)
        current_item = self._item_by_id(self.sectors, self.current_sector or 0)
        if current_item is not None:
            self.sectors.setCurrentItem(current_item, QItemSelectionModel.SelectionFlag.NoUpdate)
        for number in selected_sectors or {self.current_sector or 0}:
            sel_item = self._item_by_id(self.sectors, number)
            if sel_item is not None:
                sel_item.setSelected(True)
        self.sectors.blockSignals(False)
        self._filter_sectors()
        selected_model = self.model_combo.currentData()
        model_titles = tuple(f"{m.id:03d}  {m.base}" for m in sdf.models)
        model_signature = tuple((title, m.comment) for title, m in zip(model_titles, sdf.models))
        if model_signature != self._model_titles:
            self.model_combo.blockSignals(True)
            self.models.blockSignals(True)
            self.models.clear()
            self.model_combo.clear()
            for combo in self.state_models:
                combo.clear()
            for model, title in zip(sdf.models, model_titles):
                item = SortableListItem()
                set_card(item, f"{model.id:03d}  {model.base}", model.comment or "Set model",
                         (240, 153, 75), model.id)
                item.setData(Qt.ItemDataRole.UserRole, model.id)
                self.models.addItem(item)
                self.model_combo.addItem(title, model.id)
                for combo in self.state_models:
                    combo.addItem(title, model.id)
            model_index = max(0, self.model_combo.findData(selected_model))
            self.model_combo.setCurrentIndex(model_index)
            target_mid = self.model_combo.itemData(model_index)
            model_item = self._item_by_id(self.models, target_mid)
            if model_item is not None:
                self.models.setCurrentItem(model_item)
            self.models.blockSignals(False)
            self.model_combo.blockSignals(False)
            self._model_titles = model_signature
        self.counts.setText(f"{len(sdf.sectors)} defined · {256-len(sdf.sectors)} free\nModels {len(sdf.models)}/{MODEL_LIMIT} · Buildings {len(sdf.buildings)}/{BUILDING_LIMIT}")
        self._syncing = False
        self._filter_models()
        self._load_sector_fields()
        self._load_model_fields()
        self._update_model_usage()
        self._update_issues()
        self._update_sector_actions()
        self._preview(reset=reset)
        self._update_undo_actions()
        self._model_form_changed()
        self.preview_timer.start()

    def _set_sector_card(self, item, number):
        """Title, description and, for an external sector, its file path under the name."""
        sector = self.document.sdf.sectors.get(number)
        detail = (sector.comment or ("One large cell" if sector.single else "3 × 3 cells")) if sector else "Free slot · Double-click to create"
        if number >= 248:
            detail += "\nMap border"
        origin = self._sector_origin_text(number) if sector else ""
        if origin:
            detail += f"\n{origin}"
        color = (75, 195, 220) if sector else (130, 135, 145)
        set_card(item, f"Sector {number:03d} [{number:02X}]", detail, color, number)

    def _update_undo_actions(self):
        """Undo/Redo buttons follow the one history of the set and the building scripts."""
        if self.document is None:
            return
        for key, stack in (("undo", self.document._undo), ("redo", self.document._redo)):
            self.actions[key].setEnabled(bool(stack))
            self.actions[key].setToolTip(f"{key.title()}: {stack[-1][0]}" if stack else key.title())

    def _filter_sectors(self):
        query = self.filter.text().casefold()
        mode = self.slot_filter.currentIndex()
        usage = self.document.sectors_using_model(self.model_combo.currentData()) if self.document and mode == 3 else set()
        for row in range(self.sectors.count()):
            item = self.sectors.item(row)
            number = item.data(Qt.ItemDataRole.UserRole)
            defined = self.document is not None and number in self.document.sdf.sectors
            text = f"{item.text()} {item.data(DETAIL_ROLE) or ''}".casefold()
            item.setHidden(query not in text or (mode == 1 and not defined) or (mode == 2 and defined)
                           or (mode == 3 and number not in usage))
        if hasattr(self, "preview_timer"):
            self.preview_timer.start()

    def _filter_models(self):
        query = self.model_search.text().casefold()
        allowed = None
        if self.document is not None and self.current_sector in self.document.external_sector_slots:
            allowed = self.document.sector_model_ids(self.current_sector)
        if hasattr(self, "models_scope_label"):
            if allowed is not None:
                self.models_scope_label.setText(
                    f"Showing the damage-state models of imported sector {self.current_sector:03d} only."
                )
                self.models_scope_label.show()
            else:
                self.models_scope_label.hide()
        for row in range(self.models.count()):
            item = self.models.item(row)
            mid = item.data(Qt.ItemDataRole.UserRole)
            hidden = (allowed is not None and mid not in allowed) or (
                query not in f"{item.text()} {item.data(DETAIL_ROLE) or ''}".casefold()
            )
            item.setHidden(hidden)
        if hasattr(self, "preview_timer"):
            self.preview_timer.start()

    def _request_previews(self):
        if self.library is None:
            return
        sdf = self.document.sdf
        requests = []
        browsers = (("sector", self.sectors), ("model", self.models),
                    ("building", self.building_browser.list_widget))
        for kind, browser in browsers:
            # Render at the tile's real pixel size, so zoomed tiles stay sharp.
            size = min(PREVIEW_MAX_PIXELS, max(48, round(browser.image_side * browser.devicePixelRatioF())))
            for item in visible_items(browser):
                number = item.data(Qt.ItemDataRole.UserRole)
                if kind == "building":
                    definition = self.library.buildings.get(number)
                    if definition is None:
                        continue
                    # Any visual change of the definition (sector, flaks, tint) redraws the card.
                    signature = (definition.sec_type, definition.sector_file, definition.tint,
                                 tuple((g.vehicle, tuple(g.pos), tuple(g.direction)) for g in definition.guns))
                elif kind == "sector":
                    sector = sdf.sectors.get(number)
                    if sector is None:
                        continue
                    bases = []
                    for bid in sector.subsects:
                        if 0 <= bid < len(sdf.buildings):
                            mid = sdf.buildings[bid].state(self.state.currentIndex())
                            bases.append(sdf.models[mid].base if 0 <= mid < len(sdf.models) else "")
                    signature = (sector.kind, tuple(bases))
                else:
                    signature = sdf.models[number].base
                key = (self.previews.generation, kind, number, signature, size)
                if item.data(PREVIEW_ROLE) != key:
                    if item.data(PREVIEW_ROLE) is None or item.data(PREVIEW_ROLE)[:4] != key[:4]:
                        item.setIcon(QIcon())
                    item.setData(PREVIEW_ROLE, key)
                requests.append((key, kind, number, self.state.currentIndex(), size))
        self.previews.request(requests)

    def _card_ready(self, key, icon):
        browser = {"sector": self.sectors, "model": self.models,
                   "building": self.building_browser.list_widget}[key[1]]
        item = self._item_by_id(browser, key[2])
        if item is not None and item.data(PREVIEW_ROLE) == key:
            item.setIcon(icon)

    def _sector_selected(self, item, previous=None):
        if item is None or self._syncing:
            return
        number = item.data(Qt.ItemDataRole.UserRole)
        self._commit_sector_fields()
        self.cancel_preview()
        self.current_sector = number
        self.sectors.blockSignals(True)
        self.sectors.setCurrentItem(item, QItemSelectionModel.SelectionFlag.NoUpdate)
        self.sectors.blockSignals(False)
        self.selected_cells = {4}
        self._selection_anchor = 4
        self._filter_models()
        self._load_sector_fields()
        self._update_sector_actions()
        self._preview(reset=True)

    def _load_sector_fields(self):
        if self.document is None:
            return
        sector = self.document.sdf.sectors.get(self.current_sector)
        pending_description = self._pending_sector_fields()
        if sector and sector.single and self.selected_cells:
            self.selected_cells = {4}
        self._syncing = True
        layout = "One large cell" if sector and sector.single else "3 × 3 cells"
        self.sector_title.setText(f"Sector {self.current_sector:03d} [{self.current_sector:02X}] · {layout}"
                                  if sector else f"Slot {self.current_sector:03d} is free")
        for field in (self.layout_mode, self.ground, self.ground_auto_button, self.symbol, self.description):
            field.setEnabled(sector is not None)
        if sector:
            self.layout_mode.setCurrentIndex(int(sector.single))
            self.ground.setValue(sector.ground)
            self.symbol.setValue(sector.symbol)
            if not pending_description:
                self.description.setText(sector.comment)
                self._description_snapshot = sector.comment
        else:
            self.description.clear()
        if sector and self.selected_cells:
            bid = sector.subsects[0 if sector.single else min(self.selected_cells, default=4)]
            if 0 <= bid < len(self.document.sdf.buildings):
                row = self.document.sdf.buildings[bid]
                for state, combo in enumerate(self.state_models):
                    combo.setCurrentIndex(combo.findData(row.state(state)))
                self.destructible.setChecked(bool(row.destructible))
        for field in (*self.state_models, self.destructible):
            field.setEnabled(sector is not None and bool(self.selected_cells))
        self._sector_fields_number = self.current_sector
        self._syncing = False
        details = {}
        if sector:
            for cell in ({4} if sector.single else range(9)):
                bid = sector.subsects[0 if sector.single else cell]
                if 0 <= bid < len(self.document.sdf.buildings):
                    building = self.document.sdf.buildings[bid]
                    states = []
                    for state in range(4):
                        mid = building.state(state)
                        name = (self.document.sdf.models[mid].base
                                if 0 <= mid < len(self.document.sdf.models) else "Missing model")
                        states.append(f"{STATES[state]}: {mid} | {name}")
                    details[cell] = f"Cell {cell + 1} | Building {bid}\n" + "\n".join(states)
        occupied = {4 if sector.single else cell for cell, bid in enumerate(sector.subsects) if bid != 0} if sector else set()
        for view in (self.view, self.cell_grid):
            view.cell_details = details
            view.occupied_cells = occupied
            view.selected_cells = set(self.selected_cells)
            view.update()
        self._update_cell_actions()
        if self.library is not None:
            if sector:
                self.ground_preview.set_ground(self.library, sector.ground)
                self.symbol_preview.set_sector(self.document, self.current_sector, self.state.currentIndex())
            else:
                self.ground_preview.set_ground(self.library, -1)
                self._refresh_map_icons()
        self._update_ghost()

    def _update_cell_actions(self):
        sector = self.document.sdf.sectors.get(self.current_sector) if self.document else None
        defined = sector is not None
        selected = sorted(self.selected_cells)
        bids = [sector.subsects[0 if sector.single else c] for c in selected] if sector else []
        valid = defined and bool(selected) and all(0 <= bid < len(self.document.sdf.buildings) for bid in bids)
        for key in ("copy", "cut", "clear", "rotate"):
            self.actions[key].setEnabled(valid)
        self.state_menu.setEnabled(valid)
        self.actions["select_all"].setEnabled(defined)
        self.actions["paste"].setEnabled(defined and self._copied_cells is not None)
        self.apply_model_button.setEnabled(defined and bool(selected))
        if not sector:
            self.selection_info.setText("Create a sector in this free slot to edit its cells.")
            self.model_target.setText(f"Slot {self.current_sector:03d} is free. Create a sector before applying models.")
            return
        if not selected:
            self.selection_info.setText("No cells selected · Click a cell or drag a selection box")
            self.model_target.setText(f"Sector {self.current_sector:03d} · No cells selected")
            return
        if sector.single:
            summary = "The whole sector is one large cell"
        elif len(selected) == 1:
            summary = f"Cell {selected[0]+1} selected"
        else:
            summary = f"{len(selected)} cells selected" + (" · Different content" if len(set(bids)) > 1 else "")
        self.selection_info.setText(summary)
        self._refresh_map_icons()
        self._reload_play()
        self._follow_selected_model()
        self.model_target.setText(f"Sector {self.current_sector:03d} · {summary} · Double-click a cell to place the model")

    def _pending_sector_fields(self):
        sector = self.document.sdf.sectors.get(self.current_sector) if self.document else None
        return (sector is not None and self._sector_fields_number == self.current_sector
                and self._description_snapshot is not None
                and self.description.text() != self._description_snapshot)

    def _commit_sector_fields(self):
        if not self._pending_sector_fields():
            return
        number = self.current_sector
        updated = replace(self.document.sdf.sectors[number], comment=self.description.text())
        self.document.change("Sector description", lambda: self.document.sdf.sectors.__setitem__(number, updated))
        self._description_snapshot = self.description.text()

    def _commit_forms(self):
        pending = self._pending_sector_fields() or self._pending_model()
        self._commit_sector_fields()
        if not self._commit_model_form():
            return False
        if pending:
            self._refresh()
        return True

    def _sector_fields_changed(self):
        if self._syncing or self.document is None or self.current_sector not in self.document.sdf.sectors:
            return
        sector = self.document.sdf.sectors[self.current_sector]
        ground, symbol = self.ground.value(), self.symbol.value()
        if (ground, symbol) == (sector.ground, sector.symbol):
            self._commit_sector_fields()
            self._refresh()
            return
        self._commit_sector_fields()
        numbers = self._selected_sector_numbers()
        self._run_edit(lambda: self.document.set_sector_fields(
            numbers, ground=None if ground == sector.ground else ground,
            symbol=None if symbol == sector.symbol else symbol))

    def _layout_changed(self, index):
        if self.document and self.current_sector in self.document.sdf.sectors:
            self._commit_sector_fields()
            self.document.set_layout(self.current_sector, bool(index))
            self.selected_cells = {4}
            self._refresh(reset=True)

    def _state_model_changed(self, state):
        """Apply a cell content change at once; Intact also fills the later states."""
        if self._syncing or self.document is None or self.current_sector not in self.document.sdf.sectors:
            return
        if not self.selected_cells:
            return
        if state is None:
            states = tuple(combo.currentData() for combo in self.state_models)
            self._run_edit(lambda: self.document.assign_states(
                self.current_sector, self.selected_cells, states, int(self.destructible.isChecked())))
            return
        model = self.state_models[state].currentData()
        if model is None:
            return
        self._run_edit(lambda: self.document.assign_model(self.current_sector, self.selected_cells, model, state))

    def select_cell(self, index, additive=False):
        selected = self.selected_cells.symmetric_difference({index}) if additive else {index}
        self._commit_sector_fields()
        if self._placement is not None:
            self.cancel_preview()
        self._selection_anchor = index
        self.selected_cells = selected
        self._load_sector_fields()

    def _select_all(self):
        if self._is_buildings_tab_active():
            return
        sector = self.document.sdf.sectors.get(self.current_sector) if self.document else None
        self._commit_sector_fields()
        self.selected_cells = {4} if sector is None or sector.single else set(range(9))
        self._load_sector_fields()

    def _model_selected(self, item, previous=None):
        self._browse_preview = True
        if item and not self._syncing:
            self.model_combo.setCurrentIndex(self.model_combo.findData(item.data(Qt.ItemDataRole.UserRole)))
            self._update_ghost()

    def _load_model_fields(self):
        if self.document is None or self._syncing:
            return
        mid = self.model_combo.currentData()
        if mid is None:
            return
        changed = mid != self._editing_model_id
        if self._pending_model():
            if mid == self._editing_model_id:
                return
            if not self._resolve_model_form():
                self.model_combo.blockSignals(True)
                self.model_combo.setCurrentIndex(self.model_combo.findData(self._editing_model_id))
                self.model_combo.blockSignals(False)
                self.models.blockSignals(True)
                old_item = self._item_by_id(self.models, self._editing_model_id)
                if old_item is not None:
                    self.models.setCurrentItem(old_item)
                self.models.blockSignals(False)
                return
        self._syncing = True
        self._editing_model_id = mid
        model = self.document.sdf.models[mid]
        self.base.setCurrentText(model.base)
        self.sklt.setCurrentText(model.sklt)
        # Legacy field and building symbol are kept as they are; they are not edited here.
        self._model_hidden_numbers = model.numbers[:2]
        self.shield.setValue(max(0, min(100, model.numbers[2])))
        self.collision_mode.setCurrentIndex(max(0, min(2, model.numbers[3])))
        self.model_comment.setText(model.comment)
        self.effects.setPlainText("\n".join(" ".join(map(str, group)) for group in model.effects))
        if hasattr(self, "effects_model_label"):
            self.effects_model_label.setText(f"Editing model {mid:03d} · {model.base}")
        self._update_model_usage()
        self.models.blockSignals(True)
        model_item = self._item_by_id(self.models, mid)
        if model_item is not None:
            self.models.setCurrentItem(model_item)
        self.models.blockSignals(False)
        self._model_snapshot = self._model_form_values()
        self._syncing = False
        self._model_form_changed()
        if self.preview_mode.currentIndex() == 1:
            self._preview(reset=changed)

    def _model_numbers(self):
        return (*self._model_hidden_numbers, self.shield.value(), self.collision_mode.currentIndex())

    def _model_form_values(self):
        return (self.base.currentText(), self.sklt.currentText(), self._model_numbers(),
                self.effects.toPlainText(), self.model_comment.text())

    def _pending_model(self):
        return self._model_snapshot is not None and self._model_snapshot != self._model_form_values()

    def _model_form_changed(self):
        if self._syncing or self.document is None:
            return
        pending = self._pending_model()
        self.update_model_button.setEnabled(pending)
        if hasattr(self, "effects_apply_button"):
            self.effects_apply_button.setEnabled(pending)
        self._update_overwrite_sector_action()
        self.setWindowTitle(f"{'* ' if self._set_has_changes() else ''}Set {self.document.number} · {self.document.folder}"
                            " - OpenNeoUA Studio - Sector Editor")
        if self.slot_filter.currentIndex() == 3:
            self._filter_sectors()

    def find_model_usage(self):
        self.filter.clear()
        self.slot_filter.setCurrentIndex(3)
        self._filter_sectors()
        count = len(self.document.sectors_using_model(self.model_combo.currentData()))
        self.statusBar().showMessage(f"{count} sector(s) use this model in one or more damage states.", 6000)

    def _update_model_usage(self):
        mid = self.model_combo.currentData()
        if self.document is None or mid is None:
            return
        used = len(self.document.sectors_using_model(mid))
        self.model_usage.setText(f"Model {mid} is used in {used} sector(s).")

    def _resolve_model_form(self):
        if not self._pending_model():
            return True
        choice = QMessageBox.question(self, "Model changes", f"Apply changes to model {self._editing_model_id}?",
            QMessageBox.StandardButton.Save | QMessageBox.StandardButton.Discard | QMessageBox.StandardButton.Cancel)
        if choice == QMessageBox.StandardButton.Save:
            if not self._commit_model_form():
                return False
            self._refresh()
            return True
        if choice == QMessageBox.StandardButton.Discard:
            self._model_snapshot = None
            self._load_model_fields()
            return True
        return False

    def _commit_model_form(self):
        if not self._pending_model():
            return True
        try:
            effects = []
            for line in self.effects.toPlainText().splitlines():
                if not line.strip():
                    continue
                values = tuple(map(int, line.split()))
                if len(values) != 4:
                    raise ValueError("Each destruction effect needs exactly four integers.")
                effects.append(values)
            mid = self._editing_model_id
            model = replace(self.document.sdf.models[mid], base=self.base.currentText().strip(),
                            sklt=self.sklt.currentText().strip(), numbers=self._model_numbers(),
                            effects=tuple(effects), comment=self.model_comment.text())
            def apply():
                self.document.sdf.models[mid] = model
                problems = table_issues(self.document.sdf)
                if problems:
                    raise ValueError("\n".join(problems[:20]))
            self.document.change("Model definition", apply)
            self._model_snapshot = self._model_form_values()
            self._bind_tables()
            self._model_form_changed()
            self.preview_timer.start()
            self._preview()
            return True
        except (ValueError, IndexError) as exc:
            self._bind_tables()
            QMessageBox.warning(self, "Cannot update model", str(exc))
            return False
