"""Map Editor MainWindow mixin: document and level: new/open/save, undo, map set and size, music, sky, level script, reset, fill, map issues."""

from __future__ import annotations

import os

from studio.ui.shell import set_active_set_text
from .. import bootstrap
from ..core.asset_bridge import SetAssets
from ..core.game_installation import GameInstallation
from ..core.ldf_model import LdfDocument, decode_ldf_bytes, load_ldf, save_ldf
from ..core.map_diagnostics import map_issues
from ..core.special_objects import SPECIAL_KINDS, special_cell, special_slots, special_store
from ..render.sector_mesh import SectorMeshLibrary
from ..tools.paint import paint_cells
from .dialogs import LevelInfoPanel, NewMapDialog, ResizeDialog
from PySide6.QtCore import Qt
from PySide6.QtGui import QColor
from PySide6.QtWidgets import (
    QApplication,
    QDialog,
    QDialogButtonBox,
    QFileDialog,
    QInputDialog,
    QLabel,
    QListWidgetItem,
    QMessageBox,
    QVBoxLayout,
)
from studio.exchange.portable import backup_existing_file
from studio.ui.cursor_themes import studio_cursor
from studio.ui.widgets import loading_set


class _DocumentMixin:
    def _rebuild_level_panel(self):
        if self.level_panel is not None:
            self.level_panel.dispose()
            self.level_scroll.takeWidget().deleteLater()
        self.level_panel = LevelInfoPanel(self.doc)
        self._level_values = dict(self.doc.lvl_info)
        self.level_panel.valuesChanged.connect(self._level_changed)
        self.level_panel.generateArtRequested.connect(self._generate_briefing_art)
        self.level_panel.musicChanged.connect(self._play_music)
        self.level_panel.previewReady.connect(self._sky_ready)
        self.level_scroll.setWidget(self.level_panel)

    def _generate_briefing_art(self):
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        lib = self._lib()
        if lib is None:
            return
        from .briefing_dialog import BriefingArtDialog
        directory = self.level_panel.catalog.installation.folder('briefings')
        preferred = os.path.splitext(os.path.basename(self.path))[0] if self.path else 'Untitled'
        dialog = BriefingArtDialog(self.doc, lib, directory, preferred, self._briefing_pool, self)
        if dialog.exec() and dialog.paths:
            mb, db = dialog.paths
            self._level_changed({'mbmap': mb.name, 'dbmap': db.name})
            self._rebuild_level_panel()
            self.statusBar().showMessage(f'Created {mb.name} and {db.name}', 6000)
        if dialog.finished_rendering:
            dialog.deleteLater()

    def _level_changed(self, values):
        if all(self.doc.lvl_info.get(key) == value for key, value in values.items()):
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.history.push(self.doc)
        self.doc.lvl_info.update(values)
        self._level_values = dict(self.doc.lvl_info)
        self.dirty = True
        self._refresh_sky()
        self._refresh_music()
        self._refresh_title()

    def _sky_ready(self, path, image):
        if self.doc is not None and path.casefold() == str(self.doc.lvl_info.get('sky', '')).casefold():
            self.view.set_sky_image(image)

    def _sync_side_panels(self):
        self.location_panel.refresh()
        self._refresh_script_catalog()
        self._refresh_specials()
        self.script_edit.blockSignals(True)
        self.script_edit.setPlainText(self.doc.script_content)
        self.script_edit.blockSignals(False)
        self._refresh_squads()
        self._refresh_hosts()
        if self._level_values != self.doc.lvl_info:
            self._rebuild_level_panel()
            self._sky_state = None
            self._refresh_sky()

    def _script_changed(self):
        if self.doc is None:
            return
        text = self.script_edit.toPlainText()
        if text == self.doc.script_content:
            return
        if not self._script_pending:
            self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
            self.history.begin(self.doc)
            self._script_before = self.doc.script_content
            self._script_pending = True
        self.doc.script_content = text
        self.dirty = True
        self._script_timer.start()
        self._refresh_title()

    def _finish_script(self):
        if not self._script_pending:
            return
        self._script_timer.stop()
        self._script_pending = False
        changed = self._script_before != self.doc.script_content
        self.history.commit(self.doc, changed)
        if changed:
            self._refresh_script_catalog()
            self._refresh_squads()
            self._refresh_hosts()
        self._refresh_title()

    def _load_script(self):
        path, _ = QFileDialog.getOpenFileName(self, 'Load custom script', '', 'Scripts (*.scr *.ldf *.cfg *.txt);;All files (*)')
        if path:
            try:
                with open(path, 'rb') as stream:
                    text, _encoding = decode_ldf_bytes(stream.read())
            except (OSError, UnicodeError) as exc:
                QMessageBox.warning(self, 'Script', str(exc))
                return
            self._finish_script()
            self.script_edit.setPlainText(text)
            self._finish_script()

    def _save_script(self):
        self._finish_script()
        path, _ = QFileDialog.getSaveFileName(self, 'Save custom script', '', 'Scripts (*.scr);;Text (*.txt)')
        if path:
            try:
                backup_existing_file(path)
                with open(path, 'w', encoding='utf-8', newline='') as stream:
                    stream.write(self.doc.script_content)
            except OSError as exc:
                QMessageBox.warning(self, 'Script', str(exc))

    def map_reset(self):
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        answer = QMessageBox.question(self, 'Clear Map',
            'Create an empty map with the current size and set?\n'
            'This removes buildings, factions, terrain edits, squads, hosts, special objects and custom script.\n'
            'You can undo this operation.', QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
            QMessageBox.StandardButton.No)
        if answer != QMessageBox.StandardButton.Yes:
            return
        self.history.push(self.doc)
        self.doc.reset_map()
        self._cancel_operation(clear=False)
        self._after_history()

    def level_reset(self):
        """Restore the complete level as it was when opened."""
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        answer = QMessageBox.question(self, 'Restore Level',
            'Restore the level to its state when opened? All edits will be reverted.\n'
            'You can undo this operation.',
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
            QMessageBox.StandardButton.No)
        if answer != QMessageBox.StandardButton.Yes:
            return
        self._cancel_operation(clear=False)
        self.history.push(self.doc)
        self.doc.restore(self._original_level)
        self._clear_selection()
        self._after_history()
        self._rebuild_level_panel()

    def _clear_actors(self, kind):
        """Delete all squads or hosts as one undoable edit."""
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self._cancel_operation(clear=False)
        records = self.doc.squads if kind == 'squad' else self.doc.host_stations
        if not records:
            return
        answer = QMessageBox.question(self, 'Delete all',
            f'Delete all {len(records)} {"squads" if kind == "squad" else "host stations"}?\nYou can undo this.',
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
            QMessageBox.StandardButton.No)
        if answer != QMessageBox.StandardButton.Yes:
            return
        self.history.push(self.doc)
        records.clear()
        self._clear_selection()
        self._after_history()

    def map_fill(self):
        self._show_fill_dialog()

    def fill_selected(self):
        cells = set(self.view.selection)
        if cells:
            self._show_fill_dialog(cells)

    def _show_fill_dialog(self, cells=None):
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        if self._lib() is None:
            return
        # The sector to fill with is the one selected in the Sectors list; no extra choice.
        item = self._icon_items.get(self.sel_typ)
        if self.sel_typ is None or item is None:
            return
        dialog = QDialog(self)
        selected = cells is not None
        dialog.setWindowTitle('Fill Selected Sectors' if selected else 'Fill map with sector')
        layout = QVBoxLayout(dialog)
        if selected:
            count = sum(1 for c, r in cells
                        if 1 <= c < self.doc.mw - 1 and 1 <= r < self.doc.mh - 1)
            text = f'Fills the {count} selected interior sector(s). Buildings in those cells are removed.'
        else:
            text = 'Fills all interior sectors. The outer border is preserved.'
        layout.addWidget(QLabel(f'Sector: {item.text()}'))
        layout.addWidget(QLabel(text))
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Ok | QDialogButtonBox.StandardButton.Cancel)
        buttons.accepted.connect(dialog.accept)
        buttons.rejected.connect(dialog.reject)
        layout.addWidget(buttons)
        if dialog.exec():
            self._fill_sectors(self.sel_typ, cells)

    def map_close_roads(self):
        """Preview road-sector replacements from the active set, then apply one undoable edit."""
        from ..core.road_network import RoadMasks, plan_road_fixes
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        lib = self._lib()
        if lib is None:
            return
        QApplication.setOverrideCursor(studio_cursor("busy"))
        try:
            plan = plan_road_fixes(self.doc, lib, RoadMasks(lib), self.view.selection or None)
        finally:
            QApplication.restoreOverrideCursor()
        report = (f'{len(plan.changes)} sector replacement(s).\n'
                  f'{len(plan.unresolved)} connection(s) have no matching piece in this set and will stay unchanged.\n\n'
                  'Experimental: roads are detected from this set’s ground textures. '
                  'Buildings and special objects are preserved. Check the result; Undo restores the map.')
        if not plan.changes:
            QMessageBox.information(self, 'Close Roads', report)
            return
        if QMessageBox.question(self, 'Close Roads', report + '\n\nApply these replacements?',
                                QMessageBox.StandardButton.Apply | QMessageBox.StandardButton.Cancel,
                                QMessageBox.StandardButton.Cancel) != QMessageBox.StandardButton.Apply:
            return
        self.history.begin(self.doc)
        for col, row, _before, typ in plan.changes:
            paint_cells(self.doc, [(col, row)], 'type', f'{typ:02x}')
        if self.history.commit(self.doc, True):
            self._after_history()

    def _fill_sectors(self, typ, cells=None):
        self.history.begin(self.doc)
        if cells is None:
            target_cells = [(c, r) for r in range(1, self.doc.mh - 1)
                            for c in range(1, self.doc.mw - 1)]
        else:
            target_cells = [(c, r) for c, r in cells
                            if 1 <= c < self.doc.mw - 1 and 1 <= r < self.doc.mh - 1]
        changed = paint_cells(self.doc, target_cells, 'type', f'{typ:02x}')
        changed = paint_cells(self.doc, target_cells, 'blg', '00') or changed
        if self.history.commit(self.doc, changed):
            self._after_history()

    def map_show_issues(self):
        self.map_issues_dialog.show()
        self.map_issues_dialog.raise_()
        self.map_issues_dialog.activateWindow()

    def _refresh_map_issues(self):
        issues = map_issues(self.doc, self._lib())
        self.map_issues_list.clear()
        for issue in issues:
            col, row = issue.cell
            item = QListWidgetItem(f'{issue.severity.upper()} · ({col}, {row}) · {issue.message}')
            item.setToolTip(item.text())
            item.setData(Qt.ItemDataRole.UserRole, issue.cell)
            item.setForeground(QColor({'error': '#ff8787', 'warning': '#f0c36b', 'info': '#aab8c8'}[issue.severity]))
            self.map_issues_list.addItem(item)
        errors = sum(issue.severity == 'error' for issue in issues)
        summary = f'{len(issues)} ({errors} {"error" if errors == 1 else "errors"})'
        self.map_issues_action.setText(f'Map Issues: {summary}' if issues else 'Map Issues')
        self.map_issues_action.setEnabled(bool(issues))
        self.map_issues_dialog.setWindowTitle(f'Map Issues: {summary}')
        if not issues:
            self.map_issues_dialog.hide()

    def _find_map_issue(self, item):
        cell = item.data(Qt.ItemDataRole.UserRole)
        self.view.selection = {tuple(cell)}
        self._focus_special(cell)

    def _refresh_script_catalog(self):
        lib = self._lib()
        state = (id(lib), self.doc.script_content)
        if lib is None or state == getattr(self, '_script_catalog_state', None):
            return
        self._script_catalog_state = state
        lib.reload_definitions(self.doc.script_content)
        self.buildings = lib.buildings
        self._asset_epoch += 1
        self._resource_icons.clear()
        self._bicon_cache.clear()
        self._palette_set = None
        self._sec_index = {}
        for key, definition in self.buildings.items():
            self._sec_index.setdefault(definition.sec_type, []).append(key)
        self.view.set_library(None)
        self.view.set_library(lib)
        if hasattr(self.view, '_preview_scene'):
            from ..render.gpu_scene import WorldScene
            self.view._preview_scene = WorldScene()
        self._fill_palettes(lib)

    def _new_doc(self, doc: LdfDocument, path: str | None):
        if self.doc is not None:
            self._cancel_operation(clear=False)
        self._draft_grid = None
        self._draft_grid_cell = None
        self._finish_script()
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.doc, self.path, self.dirty = doc, path, False
        self.location_tools.selected = -1
        self._original_level = doc.snapshot()
        self.history.clear()
        self._draft_squads = []
        self._draft_host = None
        self.sel_typ = None
        self.sel_building = None
        self.sel_owner = 0
        for panel in self.special_panels.values():
            panel.slot = 0
        for widget in (self.squad_panel.list, self.host_panel.list, self.tech_panel.list,
                       *(panel.list for panel in self.special_panels.values())):
            blocked = widget.blockSignals(True)
            widget.clearSelection()
            widget.setCurrentRow(-1)
            widget.blockSignals(blocked)
        self._ensure_lib()
        self._rebuild_level_panel()
        self._sync_side_panels()
        self._stamp = self._ghost = None
        # Sectors and buildings start unselected; only the faction list keeps a default entry.
        for widget in (self.sector_list, self.building_list):
            blocked = widget.blockSignals(True)
            widget.clearSelection()
            widget.setCurrentRow(-1)
            widget.blockSignals(blocked)
        first = next((self.owner_list.item(i) for i in range(self.owner_list.count())
                      if not self.owner_list.item(i).isHidden()), None)
        blocked = self.owner_list.blockSignals(True)
        self.owner_list.setCurrentItem(first)
        self.owner_list.blockSignals(blocked)
        self.sel_owner = first.data(Qt.ItemDataRole.UserRole) if first else None
        if first is not None:
            self.owner_list.scrollToItem(first)
        self._refresh_sky()
        self._refresh_music()
        self.view.set_document(doc)
        self._select_first_tab_item(self.palette_tabs.currentIndex())
        self.building_overlay.update()
        self._refresh_title()

    def _refresh_title(self):
        name = os.path.abspath(self.path) if self.path else "Untitled.LDF"
        set_number = self.doc.set_number if self.doc else "—"
        self.setWindowTitle(f"{'*' if self.dirty else ''}{name} · Set {set_number} - OpenNeoUA Studio · Map Editor")
        action = getattr(self, "change_set_action", None)
        badge = getattr(self, "change_set_badge", None)
        if action is not None and badge is not None:      # always show the loaded set next to Change Set
            set_active_set_text(badge.parentWidget(), action, set_number if self.doc else None)
        self.undo_action.setEnabled(self.history.can_undo or self._script_pending or self._live_pending)
        self.redo_action.setEnabled(self.history.can_redo)
        self._sync_save_action()

    def _sync_save_action(self):
        """Overwrite needs a file to replace and changes to write."""
        action = getattr(self, "save_action", None)
        if action is not None:
            action.setEnabled(bool(self.path) and self.dirty)

    def workspace_dirty(self) -> bool:
        return self.dirty or self._script_pending or self._live_pending

    def _confirm_discard(self, *, save=False) -> bool:
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        if not self.dirty:
            return True
        if save:
            buttons = QMessageBox.StandardButton
            choice = QMessageBox.question(
                self, "Unsaved map", "Save the map before closing this tab?",
                buttons.Save | buttons.Discard | buttons.Cancel, buttons.Cancel)
            if choice == buttons.Save:
                self.file_save()
                return not self.dirty
            return choice == buttons.Discard
        answer = QMessageBox.question(
            self, "Unsaved changes", "Discard changes?")
        return answer == QMessageBox.StandardButton.Yes

    def file_new(self):
        if not self._confirm_discard():
            return
        install = bootstrap.installation()
        dialog = NewMapDialog(self, sets=install.available_sets() if install else ())
        if dialog.exec():
            w, h, set_number = dialog.values()
            doc = LdfDocument(mw=w, mh=h, set_number=set_number)
            self._new_doc(doc, None)

    def _level_dir(self) -> str:
        install = bootstrap.installation()
        if install is not None:
            levels = install.folder("levels")
            single = bootstrap.find_ci(levels, "Single")
            if single is not None and single.is_dir():
                return str(single)
            if levels.is_dir():
                return str(levels)
        return ""

    def file_open(self):
        if not self._confirm_discard():
            return
        path, _ = QFileDialog.getOpenFileName(self, "Open map", self._level_dir(),
                                             "Levels (*.ldf *.LDF);;Text maps (*.txt);;All files (*)",
                                             options=QFileDialog.Option.DontUseNativeDialog)
        if not path:
            return
        try:
            doc = load_ldf(path)
        except Exception as exc:
            QMessageBox.critical(self, "Error", f"Unable to open: {exc}")
            return
        self._new_doc(doc, path)

    def file_save(self):
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        if not self.path:
            return self.file_save_as()
        self._save_to(self.path)

    def _save_to(self, path):
        unplaced = [f'{SPECIAL_KINDS[kind][3]} {slot}' for kind in SPECIAL_KINDS
                    for slot in special_slots(self.doc, kind)
                    if special_cell(special_store(self.doc, kind)[slot]) is None]
        if unplaced:
            QMessageBox.warning(self, 'Unplaced objects',
                                'Place or delete these objects before saving:\n' + '\n'.join(unplaced))
            return
        try:
            save_ldf(self.doc, path)
        except Exception as exc:
            QMessageBox.critical(self, "Error", f"Save failed: {exc}")
            return
        self.path = path
        self.dirty = False
        self._refresh_title()
        self.statusBar().showMessage(f"Saved {self.path}", 4000)

    def file_save_as(self):
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        path, selected_filter = QFileDialog.getSaveFileName(self, "Save map", self.path or self._level_dir(),
                                             "Levels (*.LDF);;Text maps (*.txt)",
                                             options=QFileDialog.Option.DontUseNativeDialog)
        if path:
            if not os.path.splitext(path)[1]:
                path += '.txt' if selected_filter == 'Text maps (*.txt)' else '.LDF'
            self._save_to(path)

    def undo(self):
        self._cancel_operation(clear=False)
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        if self.history.undo(self.doc):
            self._after_history()

    def redo(self):
        self._cancel_operation(clear=False)
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        if self.history.redo(self.doc):
            self._after_history()

    def _after_history(self):
        self.dirty = True
        self._draft_squads = []
        view_lib = getattr(self.view, "lib", None)
        view_assets = getattr(view_lib, "assets", None)
        set_changed = (
            getattr(view_assets, "set_number", None) != self.doc.set_number)
        if set_changed:
            self._refresh_map_set_assets()
        if (self.doc.mw, self.doc.mh) != (self.view.terrain.width, self.view.terrain.height):
            self.view.set_document(self.doc)
        else:
            self.view.terrain_changed()
            self.view.scene_changed()
            self.view.owners_changed()
        self.building_overlay.update()
        cell = self.view.hover or next(iter(self.view.selection), None)
        if cell is not None:
            self._hovered(*cell)
        self._refresh_sky()
        self._refresh_music()
        self._refresh_title()
        self._sync_side_panels()

    def _refresh_map_set_assets(self):
        """Reload every UI resource whose content depends on the map SET."""

        self._palette_set = None
        self._asset_epoch += 1
        self._resource_icons.clear()
        self._sky_state = None
        self._ensure_lib()
        self._rebuild_level_panel()
        self._refresh_sky()
        self._refresh_music()

    def map_set(self):
        if not self.doc:
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        install = bootstrap.installation()
        numbers = install.available_sets() if install is not None else []
        if not numbers:
            QMessageBox.information(self, "Change Set", "No complete sets were found. Check Resources.")
            return
        labels = [f"Set {number}" for number in numbers]
        current = numbers.index(self.doc.set_number) if self.doc.set_number in numbers else 0
        label, accepted = QInputDialog.getItem(
            self, "Change Set", "Installed set:", labels, current, False)
        if not accepted:
            return
        self._change_map_set(numbers[labels.index(label)])

    @loading_set
    def _change_map_set(self, number):
        install = bootstrap.installation()
        if install is not None and number not in install.available_sets():
            QMessageBox.warning(self, "Set unavailable", f"Set {number} is not installed.")
            return
        if number == self.doc.set_number:
            return
        if number not in self.libs:
            try:
                self.libs[number] = SectorMeshLibrary(SetAssets(number).load())
            except Exception as exc:
                QMessageBox.warning(
                    self, "Set unavailable",
                    f"Set {number}: {exc}\nThe current map SET was not changed.")
                return
        self.history.push(self.doc)
        self.doc.set_number = number
        from studio.ui.shell import remember_set
        remember_set(number)
        self.dirty = True
        self._refresh_map_set_assets()
        self._sync_side_panels()
        self.building_overlay.update()
        self.view.scene_changed()
        self._refresh_title()
        self.statusBar().showMessage(f"Map changed to Set {number}.", 4000)

    def map_resize(self):
        if not self.doc:
            return
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        result = ResizeDialog.ask(self.doc, self)
        if result is None:
            return
        w, h, remove, sector_height = result
        self.history.push(self.doc)
        try:
            self.doc.resize(w, h, remove_out_of_bounds=remove, height=sector_height)
        except ValueError as exc:
            self.history.undo(self.doc)
            QMessageBox.warning(self, "Resize", str(exc))
            return
        self.dirty = True
        self.view.set_document(self.doc)
        self._draft_squads = []
        self._sync_side_panels()
        self._refresh_title()

    def map_level_info(self):
        self._released(-1, -1, Qt.KeyboardModifier.NoModifier)
        self.palette_tabs.setCurrentIndex(self.level_tab_index)

    def _play_music(self, value: str):
        install = bootstrap.installation() or GameInstallation.suggest(bootstrap.game_data_dir())
        self.music_preview.set_track(install, value)

    def _refresh_music(self):
        if self.doc is not None:
            self._play_music(str(self.doc.lvl_info.get("music", "None")))

    def _refresh_sky(self):
        if self.doc is None:
            return
        install = bootstrap.installation()
        if install is None:
            install = GameInstallation.suggest(bootstrap.game_data_dir())
        state = (install.data, tuple(install.folders.items()), self.doc.set_number,
                 str(self.doc.lvl_info.get("sky", "")))
        if state == self._sky_state:
            return
        self._sky_state = state
        self.view.set_sky_image(None)
        if self.level_panel is not None:
            self.level_panel.request_selected_sky()
