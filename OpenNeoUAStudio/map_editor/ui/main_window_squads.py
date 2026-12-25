"""Map Editor MainWindow mixin: squads, gun POV, tech upgrades and resource icon jobs."""

from __future__ import annotations

import copy
from ..core.actor_placement import actors_fit
from ..core.ldf_model import world_to_grid
from ..core.special_objects import SPECIAL_KINDS, special_cell, special_store
from ..render.squad_scene import MAX_PREVIEW_MEMBERS, centered_squad_position, squad_xz
from .preview_cards import RESOURCE_ROLE
from PySide6.QtCore import Qt
from PySide6.QtGui import QIcon, QPixmap


class _SquadsMixin:
    def _tech_changed(self, faction, kind, key, enabled):
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.history.push(self.doc)
        if not self.doc.tech_is_explicit(faction):
            lib = self._lib()
            for category, definitions in (('veh', lib.vehicles if lib else {}), ('blg', self.buildings)):
                self.doc.tech[faction][category] = sorted(key for key, definition in definitions.items()
                                                        if faction in definition.enabled_factions)
            self.doc.tech_abilities[faction] = sorted(key for key, definition in (lib.abilities if lib else {}).items()
                                                      if faction in definition.enabled_factions)
        active = (self.doc.tech_abilities.setdefault(faction, []) if kind == 'ability'
                  else self.doc.tech[faction][kind])
        if enabled and key not in active:
            active.append(key)
            active.sort()
        elif not enabled and key in active:
            active.remove(key)
        if any(self.doc.tech[faction].values()) or self.doc.tech_abilities.get(faction):
            self.doc.tech_explicit.discard(faction)
        else:
            self.doc.tech_explicit.add(faction)
        self.dirty = True
        self.tech_panel.update_permissions()
        self._refresh_title()

    def _resource_lists(self):
        return (self.squad_panel.list, self.host_panel.list, self.tech_panel.list,
                *(panel.list for panel in self.special_panels.values()))

    def _resource_result(self, cache, result):
        self._icon_job = None
        if cache[:2] == (id(self._lib()), self._asset_epoch):
            sprite = result[-1]
            self._resource_finished(cache, sprite.image if sprite is not None else None)
        self._icons.start()

    def _resource_finished(self, cache, image):
        icon = QIcon(QPixmap.fromImage(image)) if image is not None and not image.isNull() else QIcon()
        self._resource_icons[cache] = icon
        for view in self._resource_lists():
            blocked = view.blockSignals(True)
            for row in range(view.count()):
                item = view.item(row)
                if item.data(RESOURCE_ROLE) == cache[2:]:
                    item.setIcon(icon)
            view.blockSignals(blocked)
        self._icons.start()
        self.view.update()

    def _center_squad(self, index):
        members = [m for m in self.squad_overlay._members(self.view.terrain) if m.squad == index]
        if not members:
            return
        if self.view.camera.perspective:
            self.view.reset_camera()
        self.view.camera.center = tuple(sum(m.position[axis] for m in members)/len(members) for axis in range(3))
        self.view.camera.pan = (0,0)
        self.view.cameraChanged.emit()
        self.view.update()

    def _update_squad_status(self, indices):
        if self.doc is not None:
            squads = [self.squad_panel.doc.squads[i] for i in indices]
            messages = [f'{len(indices)} selected · Changes apply immediately'] if indices else []
            if any(not any(h['owner'] == s['owner'] for h in self.doc.host_stations) for s in squads):
                messages.append('A selected faction has no matching host station; the game needs it to spawn the squad.')
            if any(s['num'] > MAX_PREVIEW_MEMBERS for s in squads):
                messages.append(f'Preview: first {MAX_PREVIEW_MEMBERS} members per squad. The complete count is saved.')
            if self._draft_squads:
                messages.append('Preview only · Left/right click to insert · Esc to cancel')
            self.squad_panel.status.setText('\n'.join(messages))

    def _select_squad(self, index, modifiers=Qt.KeyboardModifier.NoModifier):
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.set_tool('squad')
        selected = self.squad_panel.selected_indices()
        if modifiers & Qt.KeyboardModifier.ControlModifier:
            selected ^= {index}
        elif index not in selected:
            selected = {index}
        self.squad_panel.set_selection(selected)

    def _refresh_squads(self, selected=None, fields=True):
        render_doc = self.doc
        if self._draft_squads:
            render_doc = copy.copy(self.doc)
            render_doc.squads = self.doc.squads + self._draft_squads
        self.view.preview_cells = set()
        if self._draft_grid is not None:
            from ..tools.map_clipboard import grid_paste_targets
            targets = grid_paste_targets(self.doc, self._draft_grid, self._draft_grid_cell, interior=True)
            if targets is not None:
                render_doc = copy.copy(render_doc)
                render_doc.grids = {key:[row[:] for row in grid] for key,grid in render_doc.grids.items()}
                for c,r,values in targets:
                    for layer,value in zip(self._draft_grid.layers,values):
                        render_doc.grids[layer][r][c] = value
                    self.view.preview_cells.add((c,r))
        if self._building_drag is not None:
            source, target, payload = self._building_drag
            render_doc = copy.copy(render_doc)
            render_doc.grids = {key: [row[:] for row in grid] for key, grid in render_doc.grids.items()}
            render_doc.building_underlays = dict(render_doc.building_underlays)
            sx, sy = source; tx, ty = target
            from ..tools.map_clipboard import move_grid_cell
            if self._building_drop_valid:
                move_grid_cell(render_doc, source, target, payload)
                self.view.preview_cells = {target}
        self.view.doc = render_doc
        if self._draft_host is not None:
            render_doc = copy.copy(render_doc)
            render_doc.host_stations = list(self.doc.host_stations)
            render_doc.host_stations.append(self._draft_host)
            self.view.doc = render_doc
        if self._special_draft is not None:
            kind, value = self._special_draft
            render_doc = copy.copy(render_doc)
            name, count_name = SPECIAL_KINDS[kind][:2]
            store = dict(getattr(render_doc, name))
            if self._special_vacated is not None:
                render_doc.grids, store = self._special_vacated[0], dict(self._special_vacated[1])
            slot = self._special_target_slot or getattr(render_doc, count_name) + 1
            store[slot] = dict(copy.deepcopy(value), _preview=True)
            setattr(render_doc, name, store)
            setattr(render_doc, count_name, max(slot, getattr(render_doc, count_name)))
            self.view.doc = render_doc
            cells = [special_cell(value), *value.get('keys', [])]
            self.view.preview_cells = {cell for cell in cells if cell is not None and 1 <= cell[0] < self.doc.mw-1 and 1 <= cell[1] < self.doc.mh-1}
        placement = self._special_placement
        if placement is not None and placement[2] == 'key' and self._special_draft is None:
            preview = self._key_preview_doc(render_doc, placement)
            if preview is not None:
                render_doc, cell = preview
                self.view.doc = render_doc
                self.view.preview_cells = {cell}
        ghost = self._ghost_doc(render_doc)
        if ghost is not None:
            render_doc, cell = ghost
            self.view.doc = render_doc
            self.view.preview_cells = {cell}
        self.view.placing = self._stamp is not None or self._special_draft is not None
        self.view.draft_active = bool(self._draft_squads) or self._draft_grid is not None or self._draft_host is not None or self._special_draft is not None
        self.view.scene_changed()
        self.squad_overlay.invalidate()
        if fields:
            self.squad_panel.refresh(render_doc, self._lib().vehicles if self._lib() else {}, selected,
                                     self.view.owner_colors)
        else:
            self.squad_panel.doc = render_doc
            self.squad_panel.update_rows()
            self._update_squad_status(self.squad_panel.selected_indices())
        self._refresh_title()

    def _key_preview_doc(self, render_doc, placement):
        """Copy of the document with the key being placed or moved shown grey under the cursor."""
        kind, slot, _mode, index = placement
        cell = self._key_preview_cell
        value = special_store(self.doc, kind).get(slot)
        if value is None or cell is None or not (1 <= cell[0] < self.doc.mw - 1 and 1 <= cell[1] < self.doc.mh - 1):
            return None
        keys = [tuple(key) for key in value['keys']]
        if 0 <= index < len(keys):
            keys[index] = cell
        else:
            index = len(keys)
            keys.append(cell)
        preview = copy.deepcopy(value)
        preview['keys'] = keys
        preview['_preview_keys'] = {index}
        if kind == 'item':
            # Roads follow the original key cells; a key that is being added has none yet.
            preview['_key_roads'] = {i: 0 <= x < self.doc.mw and 0 <= y < self.doc.mh
                                     and str(self.doc.grids['type'][y][x]).lower() == 'f4'
                                     for i, (x, y) in enumerate(value['keys'])}
            preview['_key_roads'].setdefault(index, False)
        render_doc = copy.copy(render_doc)
        name = SPECIAL_KINDS[kind][0]
        store = dict(getattr(render_doc, name))
        store[slot] = preview
        setattr(render_doc, name, store)
        return render_doc, cell

    def _add_squad(self):
        if self.squad_panel.selected_indices():
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self._cancel_operation(clear=False)
        selected = self.squad_panel.selected_indices()
        self._draft_previous_selection = selected.copy()
        col, row = self.view.hover or (self.doc.mw // 2, self.doc.mh // 2)
        try:
            values = self.squad_panel.placement_values()
        except ValueError as error:
            self.statusBar().showMessage(str(error), 4000)
            return
        self._draft_squads = ([dict(self.doc.squads[i], _preview=True) for i in sorted(selected)] if selected else
            [dict(values, x=col, y=row, _preview=True)])
        first = self._draft_squads[0]
        dx, dz = centered_squad_position(first, col, row)
        old_x, old_z = squad_xz(first)
        for squad in self._draft_squads:
            x, z = squad_xz(squad)
            squad['pos_x'], squad['pos_z'] = x + dx - old_x, z + dz - old_z
            squad['x'], squad['y'] = world_to_grid(squad['pos_x'], squad['pos_z'])
        self._draft_origin = copy.deepcopy(self._draft_squads)
        self.set_tool('squad')
        self._refresh_squads(set(range(len(self.doc.squads), len(self.doc.squads) + len(self._draft_squads))))
        self.view.setFocus(Qt.FocusReason.OtherFocusReason)

    def _move_draft(self, cell):
        if not self._draft_squads or cell is None:
            return
        col, row = cell
        first = self._draft_origin[0]
        x, z = centered_squad_position(first, col, row)
        ox, oz = squad_xz(first)
        for i, original in enumerate(self._draft_origin):
            px, pz = squad_xz(original)
            squad = self._draft_squads[i]
            squad['pos_x'], squad['pos_z'] = px + x - ox, pz + z - oz
            squad['x'], squad['y'] = world_to_grid(squad['pos_x'], squad['pos_z'])
        self._refresh_squads(fields=False)

    def _confirm_add(self, cell):
        if not self._draft_squads or cell is None:
            return
        self._move_draft(cell)
        if any(not (1 <= s['x'] < self.doc.mw - 1 and 1 <= s['y'] < self.doc.mh - 1)
               for s in self._draft_squads):
            self.squad_panel.status.setText('Place the complete selection inside the map border.')
            return
        if not actors_fit(self.doc, self._draft_squads, kind='squad'):
            self.squad_panel.status.setText('This sector already contains another squad.')
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.history.push(self.doc)
        start = len(self.doc.squads)
        for squad in self._draft_squads:
            squad.pop('_preview', None)
            self.doc.squads.append(squad)
        self._draft_squads = []
        self.dirty = True
        self._refresh_squads(set(range(start, len(self.doc.squads))))

    def _delete_squads(self, indices):
        if self._draft_squads:
            self._cancel_operation()
            return
        indices = set(indices)
        if not indices:
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.history.push(self.doc)
        self.doc.squads = [s for i, s in enumerate(self.doc.squads) if i not in indices]
        self.dirty = True
        self._refresh_squads(set())

    def _live_squad_changed(self, indices, field, value):
        render_doc = self.squad_panel.doc
        updates = {}
        for index in indices:
            squad = dict(render_doc.squads[index])
            if squad.get(field) == value:
                continue
            squad[field] = value
            if field in ('pos_x', 'pos_z'):
                x, z = squad_xz(squad)
                col, row = world_to_grid(x, z)
                if x <= 0 or z >= 0 or not (1 <= col < self.doc.mw - 1 and 1 <= row < self.doc.mh - 1):
                    self.squad_panel.status.setText('World coordinates must be inside the map border; Z is negative.')
                    return
                squad['x'], squad['y'] = col, row
            updates[index] = squad
        if not updates:
            return
        if field in ('pos_x', 'pos_z') and not self._draft_squads:
            candidates = [updates.get(i, self.doc.squads[i]) for i in indices]
            if not actors_fit(self.doc, candidates, kind='squad', exclude_squads=indices):
                self.squad_panel.status.setText('This sector already contains another squad.')
                return
        if self._draft_squads:
            for index, squad in updates.items():
                if index >= len(self.doc.squads):
                    self._draft_squads[index - len(self.doc.squads)] = squad
            self._draft_origin = copy.deepcopy(self._draft_squads)
            self._refresh_squads(fields=False)
            return
        if not self._live_pending:
            self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
            self.history.begin(self.doc)
            self._live_pending = True
        for index, squad in updates.items():
            from ..core.ldf_source import replace_record
            self.doc.squads[index] = replace_record(self.doc.squads[index], squad)
        self.dirty = True
        self._refresh_squads(fields=False)
        self._live_timer.start()

    def _finish_live(self):
        if self._live_pending:
            self._live_timer.stop()
            self._live_pending = False
            self.history.commit(self.doc)
            self._refresh_title()

    def _squad_pov(self, index, position=None):
        self._host_pov_index = None
        self._cancel_operation(clear=False)
        members = [m for m in self.squad_overlay._members(self.view.terrain) if m.squad == index]
        member = min(members,key=lambda m: sum((a-b)**2 for a,b in zip(
            self.view.camera.world_to_screen(m.position)[0],(position.x(),position.y())))) if members and position is not None else next(iter(members),None)
        if member is not None:
            self.view.enter_pov(member)

    def _gun_pov(self, cell, index):
        self._host_pov_index = None
        col,row = cell
        definition = self.buildings.get(int(self.doc.grids['blg'][row][col],16))
        if definition is None or not 0 <= index < len(definition.guns):
            return
        from ..render.sector_mesh import gun_rotation
        mount = definition.guns[index]
        actor = self.view.lib.vehicle_mesh(mount.vehicle)
        rotation = gun_rotation(mount.direction)
        offset = rotation @ (0,actor.bounds[1]-30,0)
        origin = self.view.terrain.cell_center(col,row)
        eye = tuple(origin[axis]+mount.pos[axis]+offset[axis] for axis in range(3))
        self._cancel_operation(clear=False)
        self.view.enter_pov_at(eye,tuple(rotation[:,2]))
