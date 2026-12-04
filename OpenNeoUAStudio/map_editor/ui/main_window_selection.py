"""Map Editor MainWindow mixin: selection, drags of buildings and actors, copy/paste, context menus and cancel."""

from __future__ import annotations

import copy
from ..core.actor_placement import actors_fit, host_copy_preview
from ..core.ldf_model import SECTOR_SIZE, ensure_host_defaults
from ..render.squad_scene import squad_xz
from ..tools.paint import paint_cells
from PySide6.QtCore import Qt
from PySide6.QtWidgets import (
    QAbstractSpinBox,
    QApplication,
    QComboBox,
    QLineEdit,
    QMenu,
    QPlainTextEdit,
)
from studio.ui.cursor_themes import studio_cursor


class _SelectionMixin:
    def _begin_building_drag(self, cell):
        from ..tools.map_clipboard import copy_grid_cells
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self._cancel_operation(clear=False)
        if cell is None or not (1 <= cell[0] < self.doc.mw-1 and 1 <= cell[1] < self.doc.mh-1):
            return
        if not int(str(self.doc.grids['blg'][cell[1]][cell[0]]), 16):
            return
        self._building_click_values = (self.tool, self.sel_typ, self.sel_building)
        payload = copy_grid_cells(self.doc, {cell}, 'building', ('type', 'blg'))
        self._building_drag = (cell, cell, payload)
        self._building_drop_valid = True
        self.view.selected_building = cell
        self.view.selection = {cell}
        self._refresh_squads(fields=False)

    def _move_building_drag(self, cell):
        source, target, payload = self._building_drag
        valid = (cell is not None and
                 1 <= cell[0] < self.doc.mw-1 and 1 <= cell[1] < self.doc.mh-1)
        if valid and cell != source:
            # Building dragging does not move ordinary sectors.
            valid = (self.special_overlay.pick(cell) is None
                     and not int(str(self.doc.grids['blg'][cell[1]][cell[0]]), 16))
        self._building_drop_valid = valid
        if not valid:
            self.statusBar().showMessage('Choose a valid sector without a conflicting object', 2000)
        else:
            self._building_drag = (source, cell, payload)
        self._refresh_squads(fields=False)

    def _finish_building_drag(self):
        from ..tools.map_clipboard import move_grid_cell
        source, target, payload = self._building_drag
        _original_tool, typ, _building = self._building_click_values
        valid_drop = self._building_drop_valid
        self._building_drag = None
        # Dragging an existing object must not change the sector brush.
        self.sel_typ = typ
        if source != target and valid_drop:
            self.history.push(self.doc)
            if move_grid_cell(self.doc, source, target, payload):
                self.dirty = True
        # Clicking a building selects it without replacing it with the active brush.
        if self.palette_tabs.currentIndex() != 1:
            self.palette_tabs.setCurrentIndex(1)
        self.view.selection = {target if valid_drop else source}
        self.view.selected_building = target if valid_drop else source
        self._highlight_building(self.view.selected_building)
        self._refresh_squads(fields=False)
        self.view.unsetCursor()
        self._refresh_title()

    def _highlight_building(self, cell):
        """A building picked on the map is also selected in the Buildings list (and becomes the brush)."""
        self.view.selected_special = None
        try:
            bid = int(str(self.doc.grids['blg'][cell[1]][cell[0]]), 16)
        except (TypeError, ValueError, IndexError):
            return
        if not bid:
            return
        item = self._bicon_items.get(bid)
        if item is None and bid in self.buildings and not self.show_special_buildings.isChecked():
            # Plain buildings are hidden by default; show them so the pick is visible.
            self.show_special_buildings.setChecked(True)
            item = self._bicon_items.get(bid)
        if item is None:
            return
        blocked = self.building_list.blockSignals(True)
        self.building_list.setCurrentItem(item)
        self.building_list.blockSignals(blocked)
        self.building_list.scrollToItem(item)
        self.sel_building = bid

    def _actor_records(self):
        return self.doc.host_stations if self._drag_kind == 'host' else self.doc.squads

    def _begin_actor_drag(self, kind, cell):
        if kind != 'building':
            self.view.selected_building = None
        if kind == 'building':
            self._begin_building_drag(cell)
            return
        if kind == 'special':
            self._begin_special_drag(cell)
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self._drag_kind = kind
        self._drag_cell = cell
        records = self._actor_records()
        selected = {self.host_panel.list.currentRow()} if kind == 'host' else self.squad_panel.selected_indices()
        self._drag_original = {i: copy.deepcopy(records[i]) for i in selected if 0 <= i < len(records)}
        self._drag_changed = False
        self._drag_drop_valid = True
        if self._drag_original and cell is not None:
            self.history.begin(self.doc)
            offset = len(self.doc.squads) if kind == 'host' else 0
            self.view.dragged_codes = {-(self.doc.mw*self.doc.mh + offset + index + 1) for index in self._drag_original}
            self._refresh_squads(fields=False)

    def _move_actor_drag(self, cell):
        if self._building_drag is not None:
            self._move_building_drag(cell)
            return
        if self._special_drag is not None:
            self._move_special_drag(cell)
            return
        if cell is None or self._drag_cell is None or not self._drag_original:
            return
        dc, dr = cell[0] - self._drag_cell[0], cell[1] - self._drag_cell[1]
        proposed = {}
        for index, original in self._drag_original.items():
            x, z = squad_xz(original)
            proposed[index] = dict(original, x=original['x'] + dc, y=original['y'] + dr,
                                   pos_x=x + dc * SECTOR_SIZE, pos_z=z - dr * SECTOR_SIZE)
        excludes = set(self._drag_original)
        valid = actors_fit(self.doc, proposed.values(), kind=self._drag_kind,
                           exclude_hosts=excludes if self._drag_kind == 'host' else (),
                           exclude_squads=excludes if self._drag_kind == 'squad' else ())
        self._drag_drop_valid = valid
        records = self._actor_records()
        for index, original in self._drag_original.items():
            records[index] = proposed[index] if valid else copy.deepcopy(original)
        self._drag_changed = valid and any(records[i] != s for i, s in self._drag_original.items())
        if not valid:
            self.statusBar().showMessage('This sector already contains another object of the same kind, or is outside the map.', 3000)
        self._refresh_squads(fields=False)
        if self._drag_kind == 'host':
            self.host_panel.doc = self.view.doc
            self.host_panel.update_rows()

    def _finish_actor_drag(self):
        if self._building_drag is not None:
            self._finish_building_drag()
            return
        self.view.dragged_codes.clear()
        if self._special_drag is not None:
            self._finish_special_drag()
            return
        self.view.unsetCursor()
        if self._drag_original:
            self.history.commit(self.doc, self._drag_changed and self._drag_drop_valid)
            self.dirty |= self._drag_changed
            self._drag_original = {}
            self._drag_cell = None
            self._refresh_squads()
            self._refresh_hosts()

    def _cancel_operation(self, clear=True):
        # Esc closes the placement preview first; a second Esc clears the sector selection.
        if self._cancel_stamp() and clear:
            self.view.unsetCursor()
            return
        if hasattr(self, "location_tools"):
            self.location_tools.cancel()
        if self._building_drag is not None:
            self._building_drag = None
            self._refresh_squads(fields=False)
            self.view.unsetCursor()
        if self._special_drag is not None:
            self.doc.restore(self._special_drag[3])
            self._special_drag = None
            self.history.commit(self.doc, False)
            self.view.scene_changed()
            self._refresh_specials()
            self.view.unsetCursor()
        had_special = self._special_draft is not None
        self.view.clear_placement_error()
        self._special_draft = None
        self._special_target_slot = 0
        if had_special:
            self._refresh_squads(fields=False)
            self._refresh_specials()
        self.view.dragged_codes.clear()
        if self._special_placement is not None:
            kind = self._special_placement[0]
            self._special_placement = None
            self._key_preview_cell = None
            self.special_panels[kind].status.setText('Placement cancelled. The object stays in the list.')
            self._refresh_squads(fields=False)
            self.view.update()
        if self._draft_host is not None:
            self._draft_host = None
            self._refresh_squads()
            self._refresh_hosts()
            self.view.unsetCursor()
            return
        if self._draft_grid is not None:
            self._draft_grid = None
            self._draft_grid_cell = None
            self._refresh_squads()
            self.view.unsetCursor()
            return
        if self._drag_original:
            self.view.unsetCursor()
            for index, original in self._drag_original.items():
                self._actor_records()[index] = original
            self.history.commit(self.doc, False)
            self._drag_original = {}
            self._drag_cell = None
            self._refresh_squads()
            self._refresh_hosts()
        elif self._draft_squads:
            self._draft_squads = []
            self._refresh_squads(self._draft_previous_selection)
        elif clear:
            self._clear_selection()

    def _clear_selection(self):
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.view.selection.clear()
        self.squad_panel.set_selection(set())
        self.host_panel.deselect()
        self.view.update()

    def _marquee_cells(self, cells, _modifiers):
        """Ctrl+drag rectangle: add every sector inside it to the selection."""
        if not cells:
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.view.selection |= set(cells)
        self.view.update()

    def _sweep_cell(self, cell):
        if cell is not None and not self.view.draft_active:
            self.view.selection.add(cell)
            self.view.update()

    def _copy_elements(self):
        index = self.palette_tabs.currentIndex()
        for kind, tab in self.special_tab_indices.items():
            if index == tab:
                panel = self.special_panels[kind]
                if panel.slot:
                    self._clipboard = ('special', (kind, copy.deepcopy(panel.record())))
                    self._paste_elements()
                return
        if index == self.script_tab_index:
            text = self.script_edit.textCursor().selectedText().replace('\u2029','\n') or self.script_edit.toPlainText()
            QApplication.clipboard().setText(text)
            return
        if index == self.level_tab_index:
            self._clipboard = ('info',copy.deepcopy(self.doc.lvl_info))
        elif index == self.squad_tab_index:
            squads = [copy.deepcopy(self.squad_panel.doc.squads[i]) for i in sorted(self.squad_panel.selected_indices())]
            if not squads:
                return
            self._clipboard = ('squad',squads)
        elif index == self.host_tab_index:
            selected = self.host_panel.list.currentRow()
            if not 0 <= selected < len(self.doc.host_stations):
                return
            self._clipboard = ('host', copy.deepcopy(self.doc.host_stations[selected]))
        else:
            from ..tools.map_clipboard import copy_grid_cells
            tool = {0:'sector',1:'building',2:'owner',3:'terrain'}.get(index)
            if tool is None:
                return
            layers = {'sector':('type','blg'),'building':('type','blg'),'owner':('own',),'terrain':('hgt',)}[tool]
            cells = self.view.selection or ({self.view.hover} if self.view.hover is not None else set())
            clipboard = copy_grid_cells(self.doc,cells,tool,layers)
            if clipboard is None:
                return
            self._clipboard = ('grid',clipboard)
        if self._clipboard[0] in ('grid', 'squad', 'host'):
            self._paste_elements()
        else:
            self.statusBar().showMessage('Copied level settings · Paste applies them',4000)

    def _paste_elements(self):
        if self.palette_tabs.currentIndex() == self.script_tab_index:
            self.script_edit.paste()
            return
        if self._clipboard is None:
            return
        if self.view.camera.perspective:
            self.view.reset_camera()
        kind,payload = self._clipboard
        self._released(-1,-1,Qt.KeyboardModifier.NoModifier)
        self._cancel_operation(clear=False)
        if kind == 'special':
            special_kind, value = payload
            self.palette_tabs.setCurrentIndex(self.special_tab_indices[special_kind])
            self._start_special_draft(special_kind, value)
            return
        if kind == 'info':
            self._level_changed(copy.deepcopy(payload))
            self._rebuild_level_panel()
            self.palette_tabs.setCurrentIndex(self.level_tab_index)
            return
        if kind == 'host':
            # Use the same placement preview as Add, preserving the copied host settings.
            self.palette_tabs.setCurrentIndex(self.host_tab_index)
            position = self.view.hover or (self.doc.mw // 2, self.doc.mh // 2)
            self._draft_host = host_copy_preview(payload, position)
            ensure_host_defaults(self._draft_host)
            self._refresh_squads(fields=False)
            self._refresh_hosts(len(self.doc.host_stations))
        elif kind == 'squad':
            self.set_tool('squad')
            self._draft_previous_selection = self.squad_panel.selected_indices().copy()
            self._draft_squads = [dict(s,_preview=True) for s in copy.deepcopy(payload)]
            self._draft_origin = copy.deepcopy(self._draft_squads)
            self._refresh_squads(set(range(len(self.doc.squads),len(self.doc.squads)+len(self._draft_squads))))
            self._move_draft(self.view.hover or (self.doc.mw//2,self.doc.mh//2))
            self._refresh_squads(set(range(len(self.doc.squads),len(self.doc.squads)+len(self._draft_squads))))
        else:
            self.set_tool(payload.tool)
            self._draft_grid = payload
            self._draft_grid_cell = self.view.hover or (self.doc.mw//2,self.doc.mh//2)
            self._refresh_squads(fields=False)
        self.view.setCursor(studio_cursor("place"))
        self.statusBar().showMessage('Paste preview · Left/right click: place · Esc: cancel',6000)

    def _confirm_placement(self, cell):
        if self._special_draft is not None:
            return self._confirm_special(cell)
        if self._draft_host is not None:
            return self._confirm_host(cell)
        if self._draft_grid is None:
            return self._confirm_add(cell)
        from ..tools.map_clipboard import grid_paste_targets
        targets = grid_paste_targets(self.doc,self._draft_grid,cell,interior=True)
        if targets is None:
            self.statusBar().showMessage('Place the entire selection inside the map border',4000)
            return
        self.history.begin(self.doc)
        changed = False
        for c,r,values in targets:
            pasted = dict(zip(self._draft_grid.layers, values))
            if self._draft_grid.tool == 'building' and int(str(pasted.get('blg', '00')), 16):
                self.doc.remember_building_ground(c, r, int(str(pasted['blg']), 16))
            for layer,value in zip(self._draft_grid.layers,values):
                changed |= paint_cells(self.doc,[(c,r)],layer,value)
        if 'hgt' in self._draft_grid.layers:
            changed |= bool(self.doc.normalize_border_heights())
        self.history.commit(self.doc,changed)
        self.dirty |= changed
        self._draft_grid = None
        self._draft_grid_cell = None
        self.view.selection = {(c,r) for c,r,_ in targets}
        self._after_history()

    def _delete_active_selection(self):
        focus = QApplication.focusWidget()
        if isinstance(focus, (QLineEdit, QPlainTextEdit, QAbstractSpinBox)):
            return
        if isinstance(focus, QComboBox) and focus.isEditable():
            return

        kind = next((key for key, tab in self.special_tab_indices.items()
                     if self.palette_tabs.currentIndex() == tab), None)
        if kind is not None:
            panel = self.special_panels[kind]
            selected = self.view.selected_special
            key = panel.keys.currentRow() if kind != 'gem' else -1
            if (key >= 0 and ((focus is panel.keys) or
                              selected == (kind, panel.slot, key))):
                panel._remove_key()
            else:
                self._delete_special(kind, panel.slot)
            return
        if self.palette_tabs.currentIndex() == self.host_tab_index:
            self._delete_host(self.host_panel.list.currentRow())
        elif self.palette_tabs.currentIndex() == self.squad_tab_index:
            self._delete_squads(self.squad_panel.selected_indices())

    def _panel_context_menu(self, widget, position):
        menu = QMenu(self)
        menu.addAction(self.undo_action)
        menu.addAction(self.redo_action)
        menu.addSeparator()
        menu.addAction(self.copy_action)
        menu.addAction(self.paste_action)
        for kind, panel in self.special_panels.items():
            if widget is panel.list:
                item = widget.itemAt(position)
                if item is not None:
                    widget.setCurrentItem(item)
                self._special_context_actions(menu, kind)
                break
        if widget is self.script_edit:
            menu.addAction('Select all',self.script_edit.selectAll)
        if widget is self.squad_panel.list:
            item = widget.itemAt(position)
            if item is not None and not item.isSelected():
                self.squad_panel.set_selection({widget.row(item)})
            action = menu.addAction('Add Squad', self.squad_panel._new)
            action.setEnabled(self.squad_panel.add_button.isEnabled())
            menu.addAction('Delete Selected Squads',lambda: self._delete_squads(self.squad_panel.selected_indices()))
            index = widget.currentRow()
            action = menu.addAction('Deselect Squad', lambda: self.squad_panel.set_selection(set()))
            action.setEnabled(bool(self.squad_panel.selected_indices()))
            action = menu.addAction('Find Squad', lambda: self._center_squad(index))
            action.setEnabled(0 <= index < len(self.doc.squads))
        if widget is self.host_panel.list:
            item = widget.itemAt(position)
            if item is not None:
                widget.setCurrentItem(item)
            action = menu.addAction('Add Host Station', self.host_panel._new)
            action.setEnabled(self.host_panel.add_button.isEnabled())
            index = widget.currentRow()
            action = menu.addAction('Deselect Host Station', self.host_panel.deselect)
            action.setEnabled(self.host_panel.list.currentRow() >= 0)
            for text, slot in (('Find Host Station', self._center_host),):
                action = menu.addAction(text, lambda checked=False, fn=slot: fn(index))
                action.setEnabled(0 <= index < len(self.doc.host_stations))
            action = menu.addAction('Delete selected Host Station',
                                    lambda checked=False, i=index: self._delete_host(i))
            action.setEnabled(0 <= index < len(self.doc.host_stations))
        menu.popup(widget.mapToGlobal(position))
        self._context_menu = menu

    def _delete_building_at(self, cell):
        if cell is None or not self.doc.cell_is_valid({'x': cell[0], 'y': cell[1]}):
            return
        col, row = cell
        if int(str(self.doc.grids['blg'][row][col]), 16) == 0:
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.history.begin(self.doc)
        self.doc.remove_building(col, row)
        if self.history.commit(self.doc, True):
            self._after_history()

    def _select_cell(self, cell, modifiers):
        if not modifiers & Qt.KeyboardModifier.ControlModifier and self._special_click(cell):
            self.view.selected_building = None
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        additive = bool(modifiers & Qt.KeyboardModifier.ControlModifier)
        if not additive:
            self.view.selection.clear()
            self.view.selected_building = None
            self.squad_panel.set_selection(set())
            self.host_panel.deselect()
        if cell is not None:
            if additive:
                self.view.selection ^= {cell}
            else:
                self.view.selection.add(cell)
                if self.tool == 'building' and int(str(self.doc.grids['blg'][cell[1]][cell[0]]), 16):
                    self.view.selected_building = cell
                    self._highlight_building(cell)
                if self.tool in ('sector', 'building', 'owner'):
                    self._apply_selection()
        self.view.update()

    def _apply_selection(self, field=None, value=None):
        cells = set(self.view.selection)
        if not cells:
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.history.begin(self.doc)
        if field is not None:
            changed = bool(paint_cells(self.doc, cells, field, value))
            if field == 'hgt':
                changed |= bool(self.doc.normalize_border_heights())
        else:
            changed = False
            previous_tool = self.tool
            if self.tool == 'select':
                self.tool = {0: 'sector', 1: 'building', 2: 'owner', 3: 'terrain'}.get(
                    self.palette_tabs.currentIndex(), 'select')
            for col, row in cells:
                self._stroke_changed = False
                self._apply(col, row)
                changed |= self._stroke_changed
            self.tool = previous_tool
        if self.history.commit(self.doc, changed):
            self._after_history()

    def _map_context_menu(self, position, global_position):
        if self.view.camera.perspective:
            menu = QMenu(self)
            menu.addAction('Exit POV',self.view.reset_camera)
            menu.popup(global_position)
            self._context_menu = menu
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        if self._special_draft is not None:
            # A special object is waiting for its confirming click: right click just cancels it.
            self._cancel_operation(clear=False)
            return
        painting = self.tool in ('owner', 'terrain')
        squad = None if painting else self.view.pick_squad(position.x(), position.y())
        host = None if painting else self.view.pick_host(position.x(), position.y())
        if host is not None:
            self._select_host(host)
        if squad is not None:
            if squad not in self.squad_panel.selected_indices():
                self._select_squad(squad)
            else:
                self.set_tool('squad')
        cell = self.view.ground_cell(position.x(), position.y())
        if cell is not None and cell not in self.view.selection and self.tool != 'squad' and self._stamp is None:
            self.view.selection = {cell}
        menu = QMenu(self)
        if self._stamp is not None:
            menu.addAction('Cancel Placement', self._cancel_stamp)
            menu.addSeparator()
        menu.addAction(self.undo_action)
        menu.addAction(self.redo_action)
        menu.addAction(self.copy_action)
        menu.addAction(self.paste_action)
        menu.addSeparator()
        if self.location_tools.active():
            draft = self.location_tools.draft
            points = len(draft['points']) if draft is not None else 0
            action = menu.addAction('Close Area', lambda: self.location_tools.close())
            action.setEnabled(points >= 3 and not self.location_panel.lock.isChecked())
        hit = None if painting else self.view.pick_scene_object(position.x(), position.y())
        if hit is not None and hit[0] == 'special':
            kind, slot, key = hit[1]
            self.palette_tabs.setCurrentIndex(self.special_tab_indices[kind])
            self.special_panels[kind].refresh(self.doc, slot)
            if key >= 0:
                self.special_panels[kind].keys.setCurrentRow(key)
        special_kind = next((kind for kind, tab in self.special_tab_indices.items()
                             if self.palette_tabs.currentIndex() == tab), None)
        context_tool = ({0: 'sector', 1: 'building', 2: 'owner', 3: 'terrain'}.get(
            self.palette_tabs.currentIndex(), self.tool) if self.tool == 'select' else self.tool)
        if special_kind is not None:
            self._special_context_actions(menu, special_kind, allow_delete=False)
        elif self.palette_tabs.currentIndex() == self.host_tab_index:
            action = menu.addAction('Add Host Station', self.host_panel._new)
            action.setEnabled(self.host_panel.add_button.isEnabled())
            index = host if host is not None else self.host_panel.list.currentRow()
            action = menu.addAction('Enter POV', lambda: self._host_pov(index))
            action.setEnabled(0 <= index < len(self.doc.host_stations) and not self.view.draft_active)
            action = menu.addAction('Deselect Host Station', self.host_panel.deselect)
            action.setEnabled(self.host_panel.list.currentRow() >= 0)
            for text, slot in (('Find Host Station', self._center_host),):
                action = menu.addAction(text, lambda checked=False, fn=slot: fn(index))
                action.setEnabled(0 <= index < len(self.doc.host_stations))
        elif context_tool == 'squad':
            action = menu.addAction('Add Squad', self.squad_panel._new)
            action.setEnabled(self.squad_panel.add_button.isEnabled())
            index = squad if squad is not None else min(self.squad_panel.selected_indices(),default=-1)
            action = menu.addAction('Enter POV', lambda: self._squad_pov(index, position))
            action.setEnabled(0 <= index < len(self.doc.squads) and not self.view.draft_active)
            action = menu.addAction('Deselect Squad', lambda: self.squad_panel.set_selection(set()))
            action.setEnabled(bool(self.squad_panel.selected_indices()))
            action = menu.addAction('Find Squad', lambda: self._center_squad(index))
            action.setEnabled(0 <= index < len(self.doc.squads))
            menu.addAction('Select All Squads', lambda: self.squad_panel.set_selection(set(range(len(self.doc.squads)))))
        elif self.palette_tabs.currentIndex() == self.script_tab_index:
            menu.addAction('Load Script', self._load_script)
            menu.addAction('Save Script', self._save_script)
            menu.addAction('Select Script Text', self.script_edit.selectAll)
        elif context_tool in ('sector', 'building', 'owner'):
            action = menu.addAction('Apply', lambda: self._apply_selection())
            action.setEnabled(bool(self.view.selection))
            if context_tool == 'sector':
                selected_fill = menu.addAction('Fill Selected Sectors', self.fill_selected)
                selected_fill.setEnabled(bool(self.view.selection))
                if cell is not None:
                    menu.addAction('Pick This Sector', lambda: self.sector_list.setCurrentItem(
                        self._icon_items.get(int(self.doc.grids['type'][cell[1]][cell[0]], 16))))
            menu.addAction('Fill map', self.map_fill)
        # One delete command for the object under the cursor, regardless of the active tab.
        delete_action = None
        hit_special = hit[1] if hit is not None and hit[0] == 'special' else None
        if hit_special is None and cell is not None:
            hit_special = self.special_overlay.pick(cell)
        if hit_special is not None:
            kind, slot, key = hit_special
            if key >= 0:
                delete_action = lambda checked=False, k=kind, i=slot, n=key: self._delete_special_key(k, i, n)
            else:
                delete_action = lambda checked=False, k=kind, i=slot: self._delete_special(k, i)
        elif host is not None:
            delete_action = lambda checked=False, i=host: self._delete_host(i)
        elif squad is not None:
            delete_action = lambda checked=False, i=squad: self._delete_squads({i})
        elif cell is not None:
            col, row = cell
            building_id = int(str(self.doc.grids['blg'][row][col]), 16)
            if building_id:
                delete_action = lambda checked=False, target=cell: self._delete_building_at(target)
        if delete_action is not None:
            menu.addAction('Delete', delete_action)
        if cell is not None:
            col, row = cell
            building_id = int(str(self.doc.grids['blg'][row][col]), 16)
            definition = self.buildings.get(building_id)
            if definition is not None and definition.guns:
                menu.addSeparator()
                if len(definition.guns)==1:
                    menu.addAction('Gun POV',lambda: self._gun_pov(cell,0))
                else:
                    guns = menu.addMenu('Gun POV')
                    for index,mount in enumerate(definition.guns):
                        name = self.view.lib.vehicles.get(mount.vehicle)
                        label = f'Gun {index+1} · {name.name if name and name.name else mount.vehicle}'
                        guns.addAction(label,lambda checked=False,i=index: self._gun_pov(cell,i))
        menu.addSeparator()
        menu.addAction('Clear Selection', self._clear_selection)
        menu.addAction(self.reset_action)
        menu.addAction(self.reset_level_action)
        menu.addAction(self.reset_camera_action)
        menu.popup(global_position)
        self._context_menu = menu
