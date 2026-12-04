"""Map Editor MainWindow mixin: tools and map mouse input: painting, terrain, stamps with ghost preview, drag and drop."""

from __future__ import annotations

import copy
import time
from ..core.ldf_model import DEFAULT_HGT, FACTIONS, HGT_MAX, HGT_MIN
from ..core.special_objects import special_slots
from ..render.terrain_mesh import HEIGHT_UNIT
from ..tools.brush import BrushMode
from ..tools.paint import paint_cells
from PySide6.QtCore import Qt
from PySide6.QtWidgets import QApplication


class _MapInputMixin:
    def set_tool(self, key: str):
        if self._draft_host is not None and self.palette_tabs.currentIndex() != self.host_tab_index:
            self._cancel_operation(clear=False)
        if self._stroke_active:
            self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.tool = key
        if key != 'squad':
            self._cancel_operation(clear=False)
        self.view.active_tool = 'host' if self.palette_tabs.currentIndex() == self.host_tab_index else key
        self.tool_actions[key].setChecked(True)
        if key != "select":
            self.palette_tabs.setCurrentIndex({"sector": 0, "building": 1, "owner": 2, "terrain": 3,
                                               "squad": self.squad_tab_index}[key])
        self.view.brush_cells = set()
        self._update_cursor()
        self.view.update()

    def _select_first_tab_item(self, index):
        if index == self.squad_tab_index:
            widget = self.squad_panel.list
            if any(not widget.item(i).isHidden() for i in self.squad_panel.selected_indices()):
                return
        elif index == self.host_tab_index:
            widget = self.host_panel.list
        elif index == self.tech_tab_index:
            widget = self.tech_panel.list
        else:
            # Sector, building and special tabs start with nothing selected: a click on the map
            # only starts a placement once the user has picked an entry.
            return
        current = widget.currentItem()
        if current is not None and current.isSelected() and not current.isHidden():
            return
        first = next((widget.item(i) for i in range(widget.count())
                      if not widget.item(i).isHidden()), None)
        if first is not None:
            if index == self.squad_tab_index:
                self.squad_panel.set_selection({widget.row(first)})
            else:
                widget.setCurrentItem(first)

    def _palette_changed(self, index):
        if index != self.location_tab_index:
            self.location_tools.cancel()
        self._finish_script()
        if index != 1 and self._building_drag is None:
            self.view.selected_building = None
        self.set_tool({0: "sector", 1: "building", 2: "owner", 3: "terrain",
                       self.squad_tab_index: "squad"}.get(index, "select"))
        if index in self.special_tab_indices.values():
            self.view.active_tool = 'special'
        if index == self.location_tab_index:
            self.view.active_tool = 'location'
        if index in (0, 1):
            self._queue_visible_previews()
            self._icons.start()
        if index in (self.squad_tab_index, self.host_tab_index, self.tech_tab_index, *self.special_tab_indices.values()):
            self._icons.start()
        self._select_first_tab_item(index)
        self._sync_special_selection()

    def _sector_selected(self, item, _prev=None):
        if item:
            self.sel_typ = item.data(Qt.ItemDataRole.UserRole)
            self.tool_actions["sector"].trigger()

    def _owner_selected(self, item, _prev=None):
        if item:
            self.sel_owner = item.data(Qt.ItemDataRole.UserRole)
            self.tool_actions["owner"].trigger()

    def _hovered(self, col, row):
        menu = getattr(self, '_context_menu', None)
        # Opening the right-click menu makes the pointer leave the map: the preview stays meanwhile.
        menu_open = col < 0 and menu is not None and menu.isVisible()
        if self._stamp is not None and not self._stroke_active and not menu_open:
            self._set_ghost(self._stamp, self._stamp_value(self._stamp), (col, row) if col >= 0 else None)
        if self._special_draft is not None and col >= 0:
            self._move_special_draft((col, row))
        elif self._special_placement is not None:
            self.view.preview_cells = {(col, row)} if self.doc and 1 <= col < self.doc.mw - 1 and 1 <= row < self.doc.mh - 1 else set()
            if self._special_placement[2] == 'key' and self._key_preview_cell != (col, row):
                self._key_preview_cell = (col, row)
                self._refresh_squads(fields=False)
        if col < 0 or not self.doc:
            self.info.setText("")
            self.hover_height.setText("Sector under mouse: —")
            self.view.brush_cells = set()
            self.view.update()
            return
        g = self.doc.grids
        self._update_cursor(QApplication.keyboardModifiers())
        if self._draft_squads:
            self._move_draft((col, row))
        if self._draft_host is not None and 1 <= col < self.doc.mw - 1 and 1 <= row < self.doc.mh - 1:
            self._draft_host.update(x=col, y=row)
            self._draft_host.pop('pos_x', None)
            self._draft_host.pop('pos_z', None)
            self._refresh_squads(fields=False)
        if self._draft_grid is not None:
            self._draft_grid_cell = (col,row)
            self._refresh_squads(fields=False)
        hgt = g['hgt'][row][col]
        self.hover_height.setText(f'Sector ({col}, {row}) · Height {hgt-HGT_MIN}/60 · {(hgt-DEFAULT_HGT)*HEIGHT_UNIT:+.0f} units')
        limit = " · maximum height" if hgt >= HGT_MAX else " · minimum height" if hgt <= HGT_MIN else ""
        try:
            blg_id = int(str(g['blg'][row][col]), 16)
        except (ValueError, TypeError):
            blg_id = 0
        building = self.buildings.get(blg_id) if blg_id else None
        extra = f" · Building {blg_id:02d} {building.name}" if building else ""
        self.info.setText(
            f"({col},{row}) · Sector {g['type'][row][col]} · {FACTIONS.get(g['own'][row][col], '?')} · "
            f"Height {hgt - HGT_MIN}/60 · {(hgt - DEFAULT_HGT) * HEIGHT_UNIT:+.0f} units{limit}{extra}")
        if self.tool == "terrain":
            self.view.brush_cells = {(c, r) for c, r, _w in self.brush.footprint(self.doc, col, row)}
        self.view.update()

    def _terrain_mode(self, modifiers, button=Qt.MouseButton.LeftButton) -> BrushMode:
        """Use the selected sculpting tool; Shift and Alt keep their shortcuts."""
        if modifiers & Qt.KeyboardModifier.AltModifier:
            return BrushMode.SMOOTH
        if modifiers & Qt.KeyboardModifier.ShiftModifier:
            return BrushMode.LOWER
        return self.mode_combo.currentData()

    def _pressed(self, col, row, button, modifiers):
        self._finish_script()
        if self.tool == 'terrain' and self._sampling_height:
            self._sample_map_height(col, row)
            return
        if self.tool == 'squad':
            return
        if (self.tool in ('sector', 'building', 'owner') and len(self.view.selection) > 1
                and (col, row) in self.view.selection):
            # Several sectors are selected and one of them is clicked: all of them get the brush.
            self._apply_selection()
            return
        if self.tool == 'sector':
            self.view.selected_building = None
        if self._ghost is not None:
            # The stroke edits the real document, so the grey copy must not stay under it.
            self._ghost = None
            self._refresh_squads(fields=False)
        self.view.selection = {(col, row)}
        if self.tool == "select":
            self.view.update()
            return
        self.history.begin(self.doc)
        self._stroke_active, self._stroke_changed = True, False
        self.view.set_editing(self.tool in ("sector", "building", "terrain"))
        self._last_cell = (col, row)
        if self.tool == "terrain":
            self._stroke_button = button
            self._stroke_mode = self._terrain_mode(modifiers, button)
            self.brush.begin_stroke(self.doc, col, row)
            # Un click produce un passo; la pressione continua usa la velocità al secondo.
            self._terrain_tick = time.monotonic() - 1.0 / self.brush.strength
            self._repeat.start()
        self._apply(col, row)

    def _dragged(self, col, row, _button, modifiers):
        if not self._stroke_active:
            return
        self._last_cell = (col, row)
        self.view.selection = {(col, row)}
        if self.tool == "terrain":
            self._stroke_mode = self._terrain_mode(modifiers, self._stroke_button)
        self._apply(col, row)

    def _repeat_terrain(self):
        if self._stroke_active and self._last_cell and self.tool == "terrain":
            self._stroke_mode = self._terrain_mode(QApplication.keyboardModifiers(), self._stroke_button)
            self._apply(*self._last_cell)

    def _released(self, _col, _row, _modifiers):
        self._finish_script()
        self._finish_live()
        if self._drag_original or self._special_drag is not None or self._building_drag is not None:
            self._finish_actor_drag()
        self._repeat.stop()
        self.view.set_editing(False)
        if self._stroke_active:
            self._stroke_active = False
            if self.history.commit(self.doc, self._stroke_changed):
                self.dirty = True
                self._refresh_map_issues()
            self._refresh_title()
            if self._stamp is not None:
                # Stamp mode: only the pointer outline stays, no leftover selection on the last cell.
                self.view.selection.clear()
                # The grey copy comes back under the pointer.
                hover = self.view.hover
                self._set_ghost(self._stamp, self._stamp_value(self._stamp), hover)

    def _double_clicked(self, col, row, _modifiers):
        if self.tool != "terrain":
            return
        self.history.begin(self.doc)
        self.brush.begin_stroke(self.doc, col, row)
        changed = False
        for _ in range(3):
            changed |= bool(self._apply_terrain(col, row, BrushMode.SMOOTH))
        if self.history.commit(self.doc, changed):
            self.dirty = True
        self._refresh_title()

    def _apply_terrain(self, col, row, mode):
        now = time.monotonic()
        dt = max(0.0, now - self._terrain_tick) if self._stroke_active else 0.06
        self._terrain_tick = now
        touched = self.brush.apply(self.doc, col, row, mode, dt=dt)
        if touched:
            self._stroke_changed = True
            self.view.terrain_changed(touched)
        self._hovered(col, row)
        return touched

    def _apply(self, col, row):
        changed = False
        if self.tool == "terrain":
            self._apply_terrain(col, row, self._stroke_mode)
            return
        if self.tool == "sector":
            item = self.sector_list.currentItem()
            if item is None or not item.isSelected() or item.isHidden():
                return
            changed = self._paint_sector(col, row, self.sel_typ)
        elif self.tool == "building":
            item = self.building_list.currentItem()
            if item is None or not item.isSelected() or item.isHidden():
                return
            definition = self.buildings.get(self.sel_building)
            if definition is not None:
                changed = self._paint_building(col, row, definition)
        elif self.tool == "owner":
            changed = paint_cells(self.doc, [(col, row)], 'own', self.sel_owner)
        if changed:
            self._stroke_changed = True
            if self.tool in ("sector", "building"):
                self.view.scene_changed([(col, row)])
            else:
                self.view.owners_changed()
            self.building_overlay.update()
            self._hovered(col, row)

    def _paint_sector(self, col, row, typ):
        changed = paint_cells(self.doc, [(col, row)], 'type', f"{typ:02x}")
        return paint_cells(self.doc, [(col, row)], 'blg', '00') or changed

    def _paint_building(self, col, row, definition):
        if not self._interior(col, row):
            return False
        changed = self.doc.remember_building_ground(col, row, definition.id)
        changed = paint_cells(self.doc, [(col, row)], 'type', f"{definition.sec_type:02x}") or changed
        return paint_cells(self.doc, [(col, row)], 'blg', f"{definition.id:02x}") or changed

    def _interior(self, col, row):
        return 1 <= col < self.doc.mw - 1 and 1 <= row < self.doc.mh - 1

    def _stamp_armed(self):
        """True when a plain click on the map should start a placement preview."""
        if self._stamp is not None or self.doc is None or self.view.draft_active:
            return False
        return self._stamp_value(self.tool) is not None

    def _stamp_value(self, tool):
        """Selected sector type / building id of ``tool``, or None when its list has no usable selection."""
        widget, value = ((self.sector_list, self.sel_typ) if tool == 'sector' else
                         (self.building_list, self.sel_building) if tool == 'building' else (None, None))
        if widget is None or value is None:
            return None
        item = widget.currentItem()
        if item is None or not item.isSelected() or item.isHidden():
            return None
        return value if tool == 'sector' or value in self.buildings else None

    def _ghost_cell_ok(self, cell):
        """Sectors and buildings only go on free interior cells; a placed building is grabbed instead."""
        col, row = cell
        return (self.doc is not None and self._interior(col, row)
                and int(str(self.doc.grids['blg'][row][col]), 16) == 0)

    def _begin_stamp(self, cell):
        tool = self.tool
        value = self._stamp_value(tool)
        if value is None or self._stamp is not None:
            return
        self._stamp = tool
        self._ghost = self._ghost_for(tool, value, cell)
        self.statusBar().showMessage('Placement preview · Click: place · Right click: menu · Esc: cancel', 6000)
        self._refresh_squads(fields=False)

    def _ghost_for(self, tool, value, cell):
        ok = cell is not None and value is not None and self._ghost_cell_ok(cell)
        return (tool, value, cell) if ok else None

    def _set_ghost(self, tool, value, cell):
        ghost = self._ghost_for(tool, value, cell)
        if ghost != self._ghost:
            self._ghost = ghost
            self._refresh_squads(fields=False)

    def _ghost_doc(self, render_doc):
        """Copy of the document with the previewed sector or building painted on its cell."""
        if self._ghost is None:
            return None
        tool, value, (col, row) = self._ghost
        if tool == 'sector':
            sector, building = f"{value:02x}", '00'
        else:
            definition = self.buildings.get(value)
            if definition is None:
                return None
            sector, building = f"{definition.sec_type:02x}", f"{definition.id:02x}"
        ghost_doc = copy.copy(render_doc)
        grids = dict(render_doc.grids)
        # Only the previewed row is copied, so a hover move stays cheap.
        for layer, text in (('type', sector), ('blg', building)):
            rows = list(grids[layer])
            rows[row] = list(rows[row])
            rows[row][col] = text
            grids[layer] = rows
        ghost_doc.grids = grids
        return ghost_doc, (col, row)

    def _cancel_stamp(self):
        """Back to 'entry selected, no preview'. Returns True when a preview was open."""
        had = self._stamp is not None or self._ghost is not None
        self._stamp = self._ghost = None
        if had:
            self._refresh_squads(fields=False)
        return had

    def _drop_allowed(self, payload, cell):
        if payload['kind'] in ('sector', 'building'):
            return self._ghost_cell_ok(cell)
        return self._interior(*cell) if self.doc is not None else False

    def _drag_value(self, payload):
        """Sector type / building id carried by a list drag, or None when it is unknown to this map."""
        value = payload.get('value')
        if not isinstance(value, int):
            return None
        if payload['kind'] == 'sector':
            return value if value in self._icon_items else None
        return value if value in self.buildings else None

    def _map_drag_moved(self, payload, cell):
        kind = payload['kind']
        if kind == 'special':
            panel = self.special_panels.get(payload.get('object'))
            if cell is None or panel is None:
                return self._map_drag_left()
            if self._special_draft is None:
                # The press on the list item already selected it, so the panel holds its values.
                if payload.get('slot') != panel.slot or panel.slot not in special_slots(self.doc, payload['object']):
                    return
                self._start_special_draft(payload['object'], panel.placement_values(), panel.slot)
            self._move_special_draft(cell)
            return
        self._stamp = None
        self._set_ghost(kind, self._drag_value(payload), cell)

    def _map_drag_left(self):
        """The dragged entry left the map or is over a cell where it cannot go: no preview."""
        if self._special_draft is not None:
            self._cancel_operation(clear=False)
        else:
            self._cancel_stamp()

    def _map_dropped(self, payload, cell):
        kind = payload['kind']
        if kind == 'special':
            if self._special_draft is not None:
                self._confirm_special(cell)
            return
        value = self._drag_value(payload)
        self._cancel_stamp()
        if value is None:
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.history.begin(self.doc)
        col, row = cell
        changed = (self._paint_sector(col, row, value) if kind == 'sector' else
                   self._paint_building(col, row, self.buildings[value]))
        self.view.selection.clear()
        if self.history.commit(self.doc, changed):
            self.dirty = True
            self._refresh_map_issues()
        if changed:
            self.view.scene_changed([cell])
            self.building_overlay.update()
        self._refresh_title()
        self.view.update()
