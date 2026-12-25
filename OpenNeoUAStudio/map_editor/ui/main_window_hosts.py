"""Map Editor MainWindow mixin: host stations and special buildings: list, select, add, edit, drag, POV."""

from __future__ import annotations

import copy
import math
import re
from ..core.actor_placement import actors_fit
from ..core.ldf_model import ensure_host_defaults, make_host_ai, world_to_grid
from ..core.script_catalog import script_texts
from ..core.special_objects import (
    SPECIAL_KINDS,
    add_special,
    remove_special,
    set_item_key_road,
    special_cell,
    special_slots,
    special_store,
    update_special,
)
from ..render.squad_scene import host_position, squad_xz
from PySide6.QtCore import Qt
from PySide6.QtWidgets import QMessageBox


class _HostsSpecialsMixin:
    def _refresh_hosts(self, selected=None):
        lib = self._lib()
        self.host_panel.refresh(self.view.doc or self.doc, lib.vehicles if lib else {},
                                self.view.owner_colors, selected)
        self.tech_panel.refresh(self.doc, lib.vehicles if lib else {}, self.buildings,
                                self.view.owner_colors, lib.abilities if lib else {})
        self._refresh_map_issues()

    def _host_selected(self, index):
        if index >= 0:
            self._deselect_other_objects('host')
        self._finish_live()
        self.view.selected_host = index
        self.view.update()

    def _select_host(self, index):
        self.palette_tabs.setCurrentIndex(self.host_tab_index)
        self.host_panel.list.setCurrentRow(index)

    def _center_host(self, index):
        hosts = self.host_panel.doc.host_stations
        if not 0 <= index < len(hosts) or not self.doc.cell_is_valid(hosts[index]):
            return
        host = hosts[index]
        if self.view.camera.perspective:
            self.view.reset_camera()
        self.view.camera.center = host_position(host, self.doc, self.view.terrain, self._lib())
        self.view.camera.pan = (0, 0)
        self.view.cameraChanged.emit()
        self.view.update()

    def _sync_pov_buttons(self, *_args):
        active = self.view.camera.perspective
        for kind, panel in (('squad', self.squad_panel), ('host', self.host_panel)):
            values = [] if self.doc is None else (self.doc.squads if kind == 'squad' else self.doc.host_stations)
            valid = 0 <= panel.list.currentRow() < len(values) and not self.view.draft_active
            panel.pov_button.setText('Exit POV' if active else 'Enter POV')
            panel.pov_button.setEnabled(active or valid)

    def _toggle_actor_pov(self, kind):
        if self.view.camera.perspective:
            self.view.reset_camera()
            return
        panel = self.squad_panel if kind == 'squad' else self.host_panel
        values = self.doc.squads if kind == 'squad' else self.doc.host_stations
        index = panel.list.currentRow()
        if not self.view.draft_active and 0 <= index < len(values):
            (self._squad_pov if kind == 'squad' else self._host_pov)(index)

    def _host_pov(self, index):
        self._host_pov_index = index
        if not 0 <= index < len(self.doc.host_stations):
            return
        self._cancel_operation(clear=False)
        host = self.doc.host_stations[index]
        lib = self._lib()
        position = host_position(host, self.doc, self.view.terrain, lib)
        visual = lib.vehicles.get(host['veh'])
        offset = visual.viewer if visual is not None else (0, 0, 0)
        eye = tuple(value + delta for value, delta in zip(position, offset))
        angle = math.radians(host['viewangle'])
        self.view.enter_pov_at(eye, (-math.sin(angle), 0, math.cos(angle)))

    def _add_host(self):
        if self.host_panel.list.currentRow() >= 0:
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self._cancel_operation(clear=False)
        try:
            values = self.host_panel.placement_values()
        except ValueError as error:
            self.statusBar().showMessage(str(error), 4000)
            return
        self._draft_host = dict(values, x=self.doc.mw // 2, y=self.doc.mh // 2, _preview=True)
        ensure_host_defaults(self._draft_host)
        self._refresh_squads()
        self._refresh_hosts(len(self.doc.host_stations))
        self.view.setFocus(Qt.FocusReason.OtherFocusReason)

    def _confirm_host(self, cell):
        if cell is None or not (1 <= cell[0] < self.doc.mw - 1 and 1 <= cell[1] < self.doc.mh - 1):
            self.host_panel.status.setText('Place the host inside the map border.')
            self.host_panel.status.show()
            return
        host = dict(self._draft_host, x=cell[0], y=cell[1])
        if not actors_fit(self.doc, [host], kind='host'):
            self.host_panel.status.setText('This sector already contains another Host Station.')
            self.host_panel.status.show()
            return
        self.history.push(self.doc)
        host.pop('pos_x', None)
        host.pop('pos_z', None)
        host.pop('_preview', None)
        index = len(self.doc.host_stations)
        self.doc.host_stations.append(host)
        self._draft_host = None
        self.dirty = True
        self._refresh_squads()
        self._refresh_hosts(index)

    def _delete_host(self, index):
        if self._draft_host is not None:
            self._cancel_operation()
            return
        if not 0 <= index < len(self.doc.host_stations):
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.history.push(self.doc)
        del self.doc.host_stations[index]
        if self.doc.host_stations and not any(h['owner'] == self.doc.player_owner for h in self.doc.host_stations):
            self.doc.player_owner = self.doc.host_stations[0]['owner']
        self.dirty = True
        self._refresh_squads()
        self._refresh_hosts(min(index, len(self.doc.host_stations) - 1))

    def _host_player(self, index):
        if not 0 <= index < len(self.doc.host_stations):
            return
        owner = self.doc.host_stations[index]['owner']
        if owner == self.doc.player_owner:
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.history.push(self.doc)
        self.doc.player_owner = owner
        self.dirty = True
        self._refresh_hosts(index)
        self._refresh_title()

    def _host_changed(self, index, field, value):
        hosts = self.host_panel.doc.host_stations
        if not 0 <= index < len(hosts):
            return
        if self._draft_host is not None and not hosts[index].get('_preview'):
            return
        host = copy.deepcopy(hosts[index])
        if field == 'ai_values':
            host['ai'] = dict(value)
        elif field == 'ai_preset':
            if value == 'Custom':
                host['ai']['preset'] = 'Custom'
            else:
                host['ai'] = make_host_ai(value)
        elif field.startswith('ai.'):
            host['ai'][field[3:]] = value
            host['ai']['preset'] = 'Custom'
        else:
            host[field] = value
            if field in ('pos_x', 'pos_z'):
                host['x'], host['y'] = world_to_grid(*squad_xz(host))
            if field in ('x', 'y'):
                host.pop('pos_x' if field == 'x' else 'pos_z', None)
        if host == hosts[index]:
            return
        if not (1 <= host['x'] < self.doc.mw - 1 and 1 <= host['y'] < self.doc.mh - 1):
            self.host_panel.status.setText('The host must stay inside the map border.')
            self.host_panel.status.show()
            return
        if self._draft_host is not None:
            self._draft_host = host
        else:
            if field in ('x', 'y', 'pos_x', 'pos_z') and not actors_fit(self.doc, [host], kind='host', exclude_hosts={index}):
                self.host_panel.status.setText('This sector already contains another Host Station.')
                self.host_panel.status.show()
                return
            if not self._live_pending:
                self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
                self.history.begin(self.doc)
                self._live_pending = True
            from ..core.ldf_source import replace_record
            self.doc.host_stations[index] = replace_record(self.doc.host_stations[index], host)
            self.dirty = True
            self._live_timer.start()
        self._refresh_squads(fields=False)
        self.host_panel.doc = self.view.doc
        if field in ('owner', 'veh', 'ai_preset', 'ai_values'):
            self._refresh_hosts(index)
        else:
            self.host_panel.update_rows()
        if field in ('viewangle', 'pos_y', 'x', 'y', 'pos_x', 'pos_z') and self.view.camera.perspective and self._host_pov_index == index:
            self._host_pov(index)

    def _deselect_other_objects(self, kind):
        if getattr(self, '_syncing_selection', False):
            return
        self._syncing_selection = True
        try:
            if kind != 'squad':
                self.squad_panel.set_selection(set())
            if kind != 'host':
                self.host_panel.deselect()
            for other_kind, panel in self.special_panels.items():
                if other_kind != kind:
                    panel.list.setCurrentRow(-1)
            if kind in ('squad', 'host', 'grid'):
                self.view.selected_special = None
        finally:
            self._syncing_selection = False

    def _refresh_specials(self):
        lib = self._lib()
        state = (id(lib), self._asset_epoch)
        if state != getattr(self, '_special_catalog_state', None):
            self._special_catalog_state = state
            weapons = {}
            if lib is not None:
                for text in script_texts(lib.scripts, self.doc.script_content):
                    current = None
                    for line in text.splitlines():
                        code = line.split(';', 1)[0].strip()
                        match = re.fullmatch(r'(?:new|modify)_weapon\s+(\d+)', code, re.I)
                        if match:
                            current = int(match[1])
                            weapons.setdefault(current, 'Weapon')
                        elif code.casefold() == 'end':
                            current = None
                        elif current is not None:
                            name = re.fullmatch(r'name\s*=\s*(.+)', code, re.I)
                            if name:
                                weapons[current] = name[1].strip('"')
            self.special_panels['gem'].set_catalogs({
                'modify_vehicle': {k: v.name or 'Vehicle' for k, v in (lib.vehicles if lib else {}).items()},
                'modify_building': {k: v.name or 'Building' for k, v in self.buildings.items()},
                'modify_weapon': weapons,
                'modify_ability': {k: v.name or 'Ability' for k, v in (lib.abilities if lib else {}).items()},
            })
        for kind, panel in self.special_panels.items():
            selected = (self._special_target_slot or getattr(self.doc, SPECIAL_KINDS[kind][1]) + 1) if self._special_draft is not None and self._special_draft[0] == kind else panel.slot
            panel.refresh(self.view.doc if self._special_draft is not None else self.doc, selected)
        self.view.update()

    def _add_special(self, kind):
        values = self.special_panels[kind].placement_values()
        self._start_special_draft(kind, values)

    def _start_special_draft(self, kind, values, target=0):
        if not target and getattr(self.doc, SPECIAL_KINDS[kind][1]) >= 10:
            self.special_panels[kind].status.setText('Only 10 objects per category can be placed.')
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self._cancel_operation(clear=False)
        values = copy.deepcopy(values)
        if kind == 'item':
            values['_key_roads'] = {i: self.doc.grids['type'][y][x] == 'f4'
                                    for i, (x, y) in enumerate(values['keys'])
                                    if 0 <= x < self.doc.mw and 0 <= y < self.doc.mh}
        self._special_target_slot = target
        self._special_draft = (kind, values)
        self._special_vacated = self._vacated_special(kind, target) if target else None
        slot = target or getattr(self.doc, SPECIAL_KINDS[kind][1]) + 1
        self._special_placement = (kind, slot, 'object', -1)
        self._move_special_draft(self.view.hover or (self.doc.mw // 2, self.doc.mh // 2))
        self._refresh_specials()
        self.special_panels[kind].refresh(self.view.doc, slot)

    def _vacated_special(self, kind, slot):
        """(grids, store) of the map with the object at ``slot`` taken off it.

        The preview of a move shows this instead of the real map, so the original
        disappears while its grey copy follows the pointer. The real document is restored untouched.
        """
        snapshot = self.doc.snapshot()
        try:
            values = {'x': -1, 'y': -1}
            if kind == 'item':
                values['keys'] = []
            update_special(self.doc, kind, slot, values, self.buildings)
            grids = {key: [row[:] for row in grid] for key, grid in self.doc.grids.items()}
            store = dict(special_store(self.doc, kind))
        except ValueError:
            return None
        finally:
            self.doc.restore(snapshot)
        return grids, store

    def _move_special_draft(self, cell):
        if self._special_draft is None or cell is None:
            return
        kind, value = self._special_draft
        if special_cell(value) != cell:
            self.view.clear_placement_error()
        source = special_cell(value) or cell
        if 'keys' in value:
            value['keys'] = [(x + cell[0] - source[0], y + cell[1] - source[1]) for x, y in value['keys']]
        value.update(x=cell[0], y=cell[1])
        self._refresh_squads(fields=False)
        slot = self._special_target_slot or getattr(self.doc, SPECIAL_KINDS[kind][1]) + 1
        self.special_panels[kind].update_preview_position(self.view.doc, slot)

    def _confirm_special(self, cell):
        if cell is None:
            return
        self._move_special_draft(cell)
        kind, payload = self._special_draft
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        before = self.doc.snapshot()
        self.history.begin(self.doc)
        try:
            slot = self._special_target_slot or add_special(self.doc, kind)
            values = {k: copy.deepcopy(v) for k, v in payload.items() if not k.startswith('_')}
            changed = update_special(self.doc, kind, slot, values, self.buildings)
            if kind == 'item':
                for index, road in payload.get('_key_roads', {}).items():
                    if index < len(values['keys']):
                        changed = set_item_key_road(self.doc, slot, index, road) or changed
        except ValueError as error:
            self.doc.restore(before)
            self.history.commit(self.doc, False)
            self._refresh_squads(fields=False)
            self.special_panels[kind].status.setText(str(error))
            if kind == 'gem':
                self.view.show_placement_error(str(error))
            return
        self.history.commit(self.doc, changed)
        self.view.clear_placement_error()
        self._special_draft = self._special_placement = None
        self._special_target_slot = 0
        self.dirty |= changed
        self._refresh_squads(fields=False)
        self._refresh_specials()
        self.special_panels[kind].refresh(self.doc, slot)
        self._refresh_title()

    def _delete_special_key(self, kind, slot, key):
        """Remove only the clicked key; the parent special object stays intact."""
        value = special_store(self.doc, kind).get(slot)
        if value is None or not 0 <= key < len(value.get('keys', [])):
            return
        keys = list(value['keys'])
        del keys[key]
        self._special_changed(kind, slot, {'keys': keys})

    def _delete_special(self, kind, slot):
        if self._special_draft is not None and self._special_draft[0] == kind:
            self._cancel_operation(clear=False)
            return
        if slot not in special_slots(self.doc, kind):
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self._special_placement = None
        self.history.push(self.doc)
        remove_special(self.doc, kind, slot, self.buildings)
        self._after_history()
        self.special_panels[kind].refresh(self.doc, min(slot, getattr(self.doc, SPECIAL_KINDS[kind][1])))

    def _special_changed(self, kind, slot, values):
        if self._special_draft is not None and self._special_draft[0] == kind:
            payload = self._special_draft[1]
            self.view.clear_placement_error()
            if '_key_road' in values:
                index, road = values['_key_road']
                payload.setdefault('_key_roads', {})[index] = road
            else:
                payload.update(copy.deepcopy(values))
            self._refresh_squads(fields=False)
            panel = self.special_panels[kind]
            if any(k in values for k in ('keys', 'actions', '_key_road')) or len(values) > 2:
                panel.refresh(self.view.doc, slot)
            else:
                panel.update_preview_position(self.view.doc, slot)
            return True
        if slot not in special_slots(self.doc, kind):
            return False
        if not self._live_pending:
            self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
            self.history.begin(self.doc)
            self._live_pending = True
        try:
            if '_key_road' in values:
                index, road = values['_key_road']
                keys = special_store(self.doc, kind)[slot]['keys']
                if not 0 <= index < len(keys):
                    return False
                changed = set_item_key_road(self.doc, slot, index, road)
            else:
                changed = update_special(self.doc, kind, slot, values, self.buildings)
        except ValueError as error:
            self.special_panels[kind].status.setText(str(error))
            self._live_timer.start()
            return False
        self._live_timer.start()
        if changed:
            self.dirty = True
            self.view.scene_changed()
            panel = self.special_panels[kind]
            if any(k in values for k in ('keys', 'actions', '_key_road')) or len(values) > 2:
                panel.refresh(self.doc, slot)
            else:
                panel.update_preview_position(self.doc, slot)
                panel.list.previewsRequested.emit()
            self.view.update()
            self._refresh_title()
        return changed

    def _sync_special_selection(self):
        """Mirror the active special tab (object and key row) into the view's highlight.

        Called on every selection or tab change, so the white outlines never depend on
        which signal happened to fire last.
        """
        index = self.palette_tabs.currentIndex()
        kind = next((k for k, tab in self.special_tab_indices.items() if tab == index), None)
        selected = None
        if kind is not None:
            panel = self.special_panels[kind]
            if panel.slot:
                selected = (kind, panel.slot, panel.keys.currentRow() if kind != 'gem' else -1)
        if selected != self.view.selected_special:
            self.view.selected_special = selected
            self.view.update()

    def _special_selected(self, kind, slot):
        if self.view.selected_special is None or self.view.selected_special[:2] != (kind, slot):
            self._finish_live()
        if self.palette_tabs.currentIndex() == self.special_tab_indices[kind]:
            if slot:
                self._deselect_other_objects(kind)
                self.view.selected_building = None
            self._sync_special_selection()
        if self._special_draft is not None:
            if self._special_draft[0] == kind and not slot:
                self._cancel_operation(clear=False)
            return
        if self._special_placement and self._special_placement[:2] != (kind, slot):
            self._special_placement = None
            self.view.preview_cells = set()
        self.view.update()

    def _place_special(self, kind, mode, index):
        panel = self.special_panels[kind]
        if not panel.slot:
            return
        if mode == 'key' and self._special_draft is not None:
            return
        if mode == 'object':
            if self._special_draft is not None:
                return
            self._start_special_draft(kind, panel.placement_values(), panel.slot)
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self._cancel_operation(clear=False)
        self._special_placement = (kind, panel.slot, mode, index)
        self._key_preview_cell = self.view.hover
        self.view.active_tool = 'special'
        panel.status.setText('Click a sector to place or move the object. Esc cancels.' if mode == 'object' else
                             'Click a sector to place a key. Esc cancels.')
        self.view.preview_cells = {self.view.hover} if self.view.hover else set()
        if mode == 'key':
            self._refresh_squads(fields=False)
        self.view.update()

    def _special_click(self, cell):
        if self.palette_tabs.currentIndex() in (2, 3):
            return False
        if self._special_draft is not None:
            self._confirm_special(cell)
            return True
        if self._special_placement:
            if cell is None:
                return True
            kind, slot, mode, index = self._special_placement
            if mode == 'object':
                values = dict(x=cell[0], y=cell[1])
            else:
                keys = list(special_store(self.doc, kind)[slot]['keys'])
                if index >= 0:
                    keys[index] = cell
                elif cell not in keys:
                    keys.append(cell)
                values = {'keys': keys}
            if self._special_changed(kind, slot, values):
                self._special_placement = None
                self._key_preview_cell = None
                self._refresh_squads(fields=False)
                self.view.update()
            return True
        hit = self.special_overlay.pick(cell)
        if hit is not None:
            kind, slot, key = hit
            self.palette_tabs.setCurrentIndex(self.special_tab_indices[kind])
            panel = self.special_panels[kind]
            panel.refresh(self.doc, slot)
            if key >= 0:
                panel.keys.setCurrentRow(key)
            return True
        # Empty cell with an object selected in the list: first click of its two-click placement.
        kind = next((k for k, tab in self.special_tab_indices.items()
                     if self.palette_tabs.currentIndex() == tab), None)
        if kind is not None and cell is not None and self.special_panels[kind].slot:
            self._place_special(kind, 'object', -1)
            return True
        return False

    def _clear_specials(self, kind):
        if QMessageBox.question(self, 'Delete all objects',
                f'Delete all {SPECIAL_KINDS[kind][0]} and their keys? You can undo this.',
                QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
                QMessageBox.StandardButton.No) != QMessageBox.StandardButton.Yes:
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self._cancel_operation(clear=False)
        self.history.push(self.doc)
        for slot in reversed(list(special_slots(self.doc, kind))):
            remove_special(self.doc, kind, slot, self.buildings)
        self._after_history()

    def _begin_special_drag(self, cell):
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        hit = cell['hit'] if isinstance(cell, dict) else self.special_overlay.pick(cell)
        cell = cell['cell'] if isinstance(cell, dict) else cell
        if hit is None:
            return
        kind, slot, key = hit
        self.palette_tabs.setCurrentIndex(self.special_tab_indices[kind])
        self.special_panels[kind].refresh(self.doc, slot)
        if key >= 0:
            self.special_panels[kind].keys.setCurrentRow(key)
        self._special_drag = (kind, slot, key, self.doc.snapshot())
        self.history.begin(self.doc)
        from ..render.special_scene import special_members, actor_code
        self.view.dragged_codes = {actor_code(self.doc, i) for i, member in enumerate(special_members(self.doc, self._lib()))
                                   if (member.kind, member.slot, member.key) == hit}
        self.view.scene_changed()

    def _move_special_drag(self, cell):
        if cell is None:
            return
        kind, slot, key, before = self._special_drag
        values = dict(x=cell[0], y=cell[1])
        if key >= 0:
            keys = list(special_store(self.doc, kind)[slot]['keys'])
            keys[key] = cell
            values = {'keys': keys}
        # Rebuild previews from the original state. Crossing multiple sectors
        # must not flatten every sector the cursor passes over.
        self.doc.restore(before)
        try:
            changed = update_special(self.doc, kind, slot, values, self.buildings)
        except ValueError as error:
            self.special_panels[kind].status.setText(str(error))
            self.view.scene_changed()
            return
        # Restoring the starting state changes geometry even when the new position
        # is that same starting cell and update_special has nothing further to do.
        self.view.scene_changed()
        if changed:
            panel = self.special_panels[kind]
            if any(k in values for k in ('keys', 'actions', '_key_road')) or len(values) > 2:
                panel.refresh(self.doc, slot)
            else:
                panel.update_preview_position(self.doc, slot)
                panel.list.previewsRequested.emit()
            self.view.update()

    def _finish_special_drag(self):
        kind, slot, key, before = self._special_drag
        self._special_drag = None
        self.view.dragged_codes.clear()
        self.view.scene_changed()
        changed = self.doc.snapshot() != before
        self.history.commit(self.doc, changed)
        self.dirty |= changed
        self.view.unsetCursor()
        self.special_panels[kind].refresh(self.doc, slot)
        self._refresh_title()

    def _focus_special(self, cell):
        if cell is not None:
            self.view.camera.perspective = False
            self.view.camera.center = self.view.terrain.cell_center(*cell)
            self.view.cameraChanged.emit()
            self.view.update()

    def _special_context_actions(self, menu, kind, allow_delete=True):
        panel = self.special_panels[kind]
        slot = panel.slot
        action = menu.addAction('Add ' + SPECIAL_KINDS[kind][3], panel._new)
        action.setEnabled(panel.add_button.isEnabled())
        action = menu.addAction('Move Selected Object', lambda: self._place_special(kind, 'object', -1))
        action.setEnabled(bool(slot))
        action = menu.addAction('Find', lambda: self._focus_special(special_cell(panel.record())))
        action.setEnabled(bool(slot) and special_cell(panel.record()) is not None)
        if allow_delete:
            action = menu.addAction('Delete', lambda: self._delete_special(kind, slot))
            action.setEnabled(bool(slot))
        menu.addAction('Deselect', lambda: panel.list.setCurrentRow(-1))
        if kind != 'gem':
            action = menu.addAction('Add Key Preview', lambda: self._place_special(kind, 'key', -1))
            action.setEnabled(bool(slot) and self._special_draft is None)
            key = panel.keys.currentRow()
            action = menu.addAction('Move Selected Key', lambda: self._place_special(kind, 'key', key))
            action.setEnabled(key >= 0 and self._special_draft is None)
            if allow_delete:
                action = menu.addAction('Delete key', panel._remove_key)
                action.setEnabled(key >= 0 and self._special_draft is None)
