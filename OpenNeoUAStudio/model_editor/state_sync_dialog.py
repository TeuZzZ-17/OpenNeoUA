"""Apply the changes made on one state of a model to its other states.

The dialog finds the other states by itself, shows each one with the changes already
applied, and writes only the states the person ticks when Apply is pressed. Previews
happen in memory: nothing reaches the disk before Apply.
"""

from __future__ import annotations

import copy
import dataclasses
import os
from pathlib import Path

from PySide6.QtCore import QSignalBlocker, Qt
from PySide6.QtWidgets import (
    QAbstractItemView,
    QButtonGroup,
    QCheckBox,
    QDialog,
    QDialogButtonBox,
    QFileDialog,
    QGroupBox,
    QHBoxLayout,
    QHeaderView,
    QLabel,
    QMessageBox,
    QPushButton,
    QSplitter,
    QTreeWidget,
    QTreeWidgetItem,
    QVBoxLayout,
    QWidget,
)

from map_editor import bootstrap
from model_editor.state_discovery import (
    discover_states,
    FOLDER,
    merge_states,
    nearby_models,
    SIMILAR,
    state_word,
    StateCandidate,
)
from studio.assets.family import load_asset_family, rebuild_materials
from studio.assets.mapping import MappingEditError
from studio.exchange.portable import backup_existing_file, DirectoryIndex
from studio.rendering.asset_viewport import AssetViewport
from studio.ui.widgets import loading_resources
from studio_mcp.core import McpToolError
from studio_mcp.loose import LooseModel
from studio_mcp.state_sync import apply_plan, build_plan, SyncOptions, texture_files

# A folder neighbour counts as the same model from this share of identical faces.
SIMILAR_SHARE = 0.6
_SLOT_ROLE = Qt.ItemDataRole.UserRole + 81
_FAILURES = (OSError, ValueError, RuntimeError, MappingEditError, McpToolError)


def first_skeleton_object(family):
    return next((obj for obj in family.all_objects() if obj.skeleton is not None), None)


class StateSlot:
    """One destination state: its model in memory, and how to put it back as it was."""

    def __init__(self, candidate, family, fam_obj):
        self.candidate = candidate
        self.family = family
        self.fam_obj = fam_obj
        self.plan = None
        self.genesis_differs = False
        self.options = SyncOptions()
        self._pristine = self._capture()

    def _capture(self):
        model = self.fam_obj.skeleton
        return (copy.deepcopy((model.points, model.polygons, model.parsed_polygon_count,
                               self.fam_obj.base_object.ades)),
                dict(self.family.animations))

    def reset(self):
        """Back to the state on disk, keeping the same objects the viewport knows."""
        (points, polygons, count, blocks), animations = (
            copy.deepcopy(self._pristine[0]), self._pristine[1])
        model = self.fam_obj.skeleton
        model.points[:] = points
        model.polygons[:] = polygons
        model.parsed_polygon_count = count
        self.fam_obj.base_object.ades[:] = blocks
        # A rebuilt Genesis adds animations: the next preview or write starts from the same ones.
        self.family.animations.clear()
        self.family.animations.update(animations)
        rebuild_materials(self.fam_obj, self.family)

    @property
    def is_genesis(self):
        return self.candidate.state == "Genesis"

    def slot_options(self, options):
        """Only a Genesis state is rebuilt whole; every other state keeps the pairing rules."""
        if self.is_genesis:
            return SyncOptions(textures=False, shape=False, added_faces=False, deleted_faces=False,
                               rebuild_genesis=options.rebuild_genesis and self.genesis_differs)
        return dataclasses.replace(options, rebuild_genesis=False)

    def edited_model(self, source_family, source_obj, options, *, writable=False):
        self.reset()
        lm = LooseModel.from_family(self.family, self.fam_obj, writable=writable)
        apply_plan(lm, self.plan, source_family, source_obj, self.slot_options(options))
        return lm


class StateSyncDialog(QDialog):
    def __init__(self, window):
        super().__init__(window)
        self.window = window
        self.source_family = window._family
        self.source_obj = (window._owner_to_obj.get(window._selected_owner)
                           or window._workbench_obj)
        if self.source_family is None or self.source_obj is None \
                or self.source_obj.skeleton is None:
            raise ValueError("Open a model first.")
        # Origin changes are saved separately with the model. Compare other
        # edits in the original reference frame while the origin is pending.
        offset = getattr(window, "_pending_origin_deltas", {}).get(self.source_obj.owner_path)
        if offset is not None:
            self.source_obj = copy.copy(self.source_obj)
            self.source_obj.skeleton = copy.copy(self.source_obj.skeleton)
            self.source_obj.skeleton.points = [
                tuple(a - b for a, b in zip(point, offset))
                for point in self.source_obj.skeleton.points]
        self.setWindowTitle("Apply Changes to Other States")
        self.resize(1120, 700)
        self.slots = []
        self._saved_source = None
        self._archives = {}
        self._preview_slot = None
        self._build_ui()
        with loading_resources(self, "Looking for the other states. Please wait…"):
            self._saved_source = self._saved_source_object()
            self._add_states(self._discover())
        self._refresh_rows()
        if self.states.topLevelItemCount():
            first = self.states.topLevelItem(0)
            for index in range(self.states.topLevelItemCount()):
                item = self.states.topLevelItem(index)
                if item.flags() & Qt.ItemFlag.ItemIsUserCheckable:
                    first = item
                    break
            self.states.setCurrentItem(first)
        else:
            self.preview_status.setText("No other state found. Use Add BASE File to choose one.")
            self._show_current()
        self._sync_apply()

    # -- layout --------------------------------------------------------------------

    def _build_ui(self):
        root = QVBoxLayout(self)
        self.source_label = QLabel(f"Source model: {self._source_title()}")
        self.source_label.setObjectName("stateSyncSource")
        root.addWidget(self.source_label)

        splitter = QSplitter()
        splitter.setChildrenCollapsible(False)
        controls = QWidget()
        column = QVBoxLayout(controls)
        column.setContentsMargins(0, 0, 6, 0)
        self.states = QTreeWidget()
        self.states.setColumnCount(2)
        self.states.setHeaderLabels(["Destination", "Changes to apply"])
        self.states.setRootIsDecorated(False)
        self.states.setSelectionMode(QAbstractItemView.SelectionMode.SingleSelection)
        self.states.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        self.states.setAlternatingRowColors(True)
        self.states.setUniformRowHeights(True)
        self.states.setMinimumHeight(116)
        self.states.setMaximumHeight(231)
        header = self.states.header()
        header.setSectionResizeMode(0, QHeaderView.ResizeMode.ResizeToContents)
        header.setMaximumSectionSize(220)
        header.setSectionResizeMode(1, QHeaderView.ResizeMode.Stretch)
        self.states.currentItemChanged.connect(lambda *_: self._show_current())
        self.states.itemChanged.connect(lambda *_: self._sync_apply())
        column.addWidget(self.states)

        self.add_button = QPushButton("Add BASE File…")
        self.add_button.setToolTip("Choose a BASE file Studio did not find by itself.")
        self.add_button.clicked.connect(self._choose_state)
        column.addWidget(self.add_button, 0, Qt.AlignmentFlag.AlignLeft)

        box = QGroupBox("Copy to selected destination")
        options = QVBoxLayout(box)
        self.textures_check = QCheckBox()
        self.state_textures_check = QCheckBox()
        self.shape_check = QCheckBox()
        self.added_check = QCheckBox()
        self.state_faces_check = QCheckBox()
        self.deleted_check = QCheckBox()
        self.genesis_check = QCheckBox()
        self.textures_check.setToolTip("Texture, UV and shading of the faces both states have.")
        self.state_textures_check.setToolTip(
            "Faces whose look already differed from this state before the current edits.")
        self.shape_check.setToolTip("Points moved on the faces both states have.")
        self.added_check.setToolTip("Faces added to the open model since it was last saved.")
        self.state_faces_check.setToolTip(
            "Faces saved in the open model that this state never had. They are often "
            "what makes the state different, so check the preview.")
        self.deleted_check.setToolTip("Faces deleted from the open model since it was last saved.")
        self.genesis_check.setToolTip(
            "Genesis states only. Their faces are all animated, so they cannot be paired with "
            "this model. Instead the whole shape of this model is copied and every face gets "
            "the Genesis material again. Emitters keep their place.")
        self._option_widgets = (
            (self.shape_check, "shape", "moved_points", "Moved vertices"),
            (self.textures_check, "textures", "material_changes", "Textures, UVs and shading"),
            (self.added_check, "added_faces", "added_faces", "Added faces"),
            (self.deleted_check, "deleted_faces", "deleted_faces", "Deleted faces"),
            (self.genesis_check, "rebuild_genesis", None, "Rebuild shape with Genesis materials"),
            (self.state_textures_check, "state_textures", "state_materials", "State-specific materials"),
            (self.state_faces_check, "state_faces", "state_faces", "State-specific faces"),
        )
        self.advanced_button = QPushButton("State-specific differences")
        self.advanced_button.setCheckable(True)
        self.advanced_button.setToolTip("Show differences that already existed between the states.")
        self.advanced_button.toggled.connect(self._refresh_option_labels)
        for check, field, _, _ in self._option_widgets:
            if field == "state_textures":
                options.addWidget(self.advanced_button)
            check.toggled.connect(lambda *_: self._options_changed())
            options.addWidget(check)
        self.copy_box = box
        column.addWidget(box)
        column.addStretch()
        splitter.addWidget(controls)

        preview_side = QWidget()
        preview_column = QVBoxLayout(preview_side)
        preview_column.setContentsMargins(6, 0, 0, 0)
        bar = QHBoxLayout()
        self.preview_status = QLabel()
        self.preview_status.setWordWrap(True)
        bar.addWidget(self.preview_status, 1)
        self.original_button = QPushButton("Before")
        self.original_button.setCheckable(True)
        self.original_button.setToolTip("Compare with the state as it is on disk.")
        self.result_button = QPushButton("After")
        self.result_button.setCheckable(True)
        self.result_button.setChecked(True)
        self.preview_buttons = QButtonGroup(self)
        self.preview_buttons.addButton(self.original_button)
        self.preview_buttons.addButton(self.result_button)
        self.preview_buttons.buttonClicked.connect(lambda *_: self._show_current())
        bar.addWidget(self.original_button)
        bar.addWidget(self.result_button)
        fit_button = QPushButton("Fit View")
        fit_button.clicked.connect(self._fit_preview)
        bar.addWidget(fit_button)
        preview_column.addLayout(bar)
        self.preview = AssetViewport()
        self.preview.edit_mode_available = False
        self.preview.setMinimumSize(380, 330)
        preview_column.addWidget(self.preview, 1)
        splitter.addWidget(preview_side)
        splitter.setStretchFactor(0, 0)
        splitter.setStretchFactor(1, 1)
        splitter.setSizes([365, 755])
        root.addWidget(splitter, 1)

        self.buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Apply
                                        | QDialogButtonBox.StandardButton.Close)
        self.apply_button = self.buttons.button(QDialogButtonBox.StandardButton.Apply)
        self.apply_button.setDefault(True)
        self.apply_button.clicked.connect(self._apply)
        self.buttons.rejected.connect(self.reject)
        self.apply_status = QLabel()
        footer = QHBoxLayout()
        footer.addWidget(self.apply_status, 1)
        footer.addWidget(self.buttons)
        root.addLayout(footer)

    def showEvent(self, event):
        super().showEvent(event)
        self._fit_preview()

    def _fit_preview(self):
        self.preview.apply_view_preset("Isometric Front Right", self.preview.size(), 90)

    def _source_title(self):
        path = self.source_family.base_path
        name = getattr(self.source_obj.base_object, "name", "") or ""
        if path is None or Path(path).name.casefold() == "set.bas":
            return name or self.source_obj.display_name
        return Path(path).stem

    # -- finding and loading states ------------------------------------------------

    def _load_object(self, candidate):
        """A fresh copy from disk: the destination is never the open model's memory."""
        window = self.window
        if not candidate.base_name:
            family = load_asset_family(candidate.path, window._extra_roots, setbas=window._setbas)
            return family, first_skeleton_object(family)
        key = str(candidate.path).casefold()
        if key not in self._archives:
            self._archives[key] = load_asset_family(
                candidate.path, window._extra_roots, {},
                window._setbas if window._setbas is not None else candidate.path)
        family = self._archives[key]
        return family, window._resolve_family_base_object(family, candidate.base_name)

    def _saved_source_object(self):
        path = self.source_family.base_path
        if path is None:
            return None
        name = getattr(self.source_obj.base_object, "name", "") or ""
        archive = Path(path).name.casefold() == "set.bas"
        try:
            family, selected = self._load_object(
                StateCandidate("", Path(path), name if archive else ""))
            return next((obj for obj in family.all_objects()
                         if obj.owner_path == self.source_obj.owner_path), selected if archive else None)
        except _FAILURES:
            return None

    def _discover(self):
        window = self.window
        browser = getattr(window, "entity_browser", None)
        return discover_states(self.source_family, self.source_obj, bootstrap.installation(),
                               getattr(browser, "set_number", None) or 1)

    def _add_states(self, candidates):
        known = {slot.candidate.key for slot in self.slots}
        for candidate in candidates:
            if candidate.key not in known:
                known.add(candidate.key)
                self._add_slot(candidate)
        path = self.source_family.base_path
        if path is None or Path(path).name.casefold() == "set.bas":
            return
        for neighbour in nearby_models(Path(path), known):
            candidate = StateCandidate(state_word(neighbour.stem) or neighbour.stem, neighbour,
                                       found_by=[SIMILAR])
            self._add_slot(candidate, least_share=SIMILAR_SHARE)

    def _add_slot(self, candidate, least_share=0.0):
        try:
            family, fam_obj = self._load_object(candidate)
            if fam_obj is None or fam_obj.skeleton is None:
                return None
            slot = StateSlot(candidate, family, fam_obj)
            slot.plan = build_plan(self.source_obj, fam_obj, self._saved_source)
            if slot.is_genesis:
                source_shape, target_shape = self.source_obj.skeleton, fam_obj.skeleton
                slot.genesis_differs = (source_shape.points != target_shape.points
                                        or source_shape.polygons != target_shape.polygons)
                slot.options = slot.slot_options(SyncOptions(rebuild_genesis=True))
        except _FAILURES:
            return None
        if slot.plan.match_share < least_share:
            return None
        self.slots.append(slot)
        item = QTreeWidgetItem([candidate.state or candidate.label, ""])
        item.setData(0, _SLOT_ROLE, slot)
        detail = f"{candidate.label}\n{candidate.path}"
        if candidate.base_name:
            detail += f" · {candidate.base_name}"
        if candidate.found_by:
            detail += "\n" + ", ".join(candidate.found_by)
        item.setToolTip(0, detail)
        self.states.blockSignals(True)
        item.setFlags(item.flags() | Qt.ItemFlag.ItemIsUserCheckable)
        item.setCheckState(0, Qt.CheckState.Unchecked)
        self.states.addTopLevelItem(item)
        self.states.blockSignals(False)
        self._refresh_row(item)
        return item

    def _choose_state(self):
        window = self.window
        path, _ = QFileDialog.getOpenFileName(
            self, "Choose a state of this model", str(window._game_folder()),
            "Urban Assault BASE (*.base *.bas *.BASE *.BAS);;All files (*)")
        if not path:
            return
        candidate = merge_states([StateCandidate(
            state_word(Path(path).stem) or Path(path).stem, Path(path), found_by=[FOLDER])])[0]
        source = self.source_family.base_path
        if source is not None and candidate.key == StateCandidate("", Path(source)).key:
            QMessageBox.information(self, "Add BASE File", "The source model is already open.")
            return
        if any(slot.candidate.key == candidate.key for slot in self.slots):
            return
        item = self._add_slot(candidate)
        if item is None:
            QMessageBox.information(self, "Add State", "This file has no model to compare.")
        else:
            self.states.setCurrentItem(item)
            self._refresh_rows()
            self._sync_apply()

    # -- options and preview -------------------------------------------------------

    def _current_slot(self):
        item = self.states.currentItem()
        return item.data(0, _SLOT_ROLE) if item is not None else None

    def _refresh_rows(self):
        for index in range(self.states.topLevelItemCount()):
            self._refresh_row(self.states.topLevelItem(index))

    def _refresh_row(self, item):
        slot = item.data(0, _SLOT_ROLE)
        options = slot.options
        counts = slot.plan.counts(options)
        problem = self._destination_limit(slot)
        if problem:
            summary = problem
        elif slot.is_genesis:
            summary = ("Rebuild Genesis shape" if options.rebuild_genesis else
                       "No changes selected" if slot.genesis_differs else "Shape already matches")
        else:
            parts = []
            if counts["points"]:
                parts.append(f"{counts['points']} vertices")
            if counts["textures"]:
                parts.append(f"{counts['textures']} material edits")
            if counts["added"] or counts["removed"]:
                parts.append(f"+{counts['added']} / −{counts['removed']} faces")
            summary = ", ".join(parts) or (
                "No changes selected" if slot.plan.has_work(
                    SyncOptions(state_faces=True, state_textures=True)) else "Already up to date")
        with QSignalBlocker(self.states):
            item.setText(1, summary)
            item.setToolTip(1, summary)
            if problem or not slot.plan.has_work(options):
                item.setData(0, Qt.ItemDataRole.CheckStateRole, None)
                item.setFlags(item.flags() & ~Qt.ItemFlag.ItemIsUserCheckable)
            else:
                item.setFlags(item.flags() | Qt.ItemFlag.ItemIsUserCheckable)
                if item.data(0, Qt.ItemDataRole.CheckStateRole) is None:
                    item.setCheckState(0, Qt.CheckState.Unchecked)

    def _destination_limit(self, slot):
        ref = slot.fam_obj.skeleton_ref
        if not slot.candidate.writable or ref is None or ref.path is None or ref.source != "loose":
            return "Preview only"
        if not slot.is_genesis and not slot.plan.links:
            return "No matching faces"
        counts = slot.plan.counts(slot.options)
        edits_geometry = slot.options.rebuild_genesis or any(
            counts[key] for key in ("points", "added", "removed"))
        if edits_geometry and self._shares_skeleton(slot):
            return "Shared skeleton"
        paths = (slot.candidate.path, ref.path) if edits_geometry else (slot.candidate.path,)
        if any(not os.access(path, os.W_OK) or not os.access(Path(path).parent, os.W_OK)
               for path in paths):
            return "Files are read-only"
        return ""

    def _shares_skeleton(self, slot):
        target = Path(slot.fam_obj.skeleton_ref.path).resolve()
        others = [self.source_obj] + [other.fam_obj for other in self.slots if other is not slot]
        for obj in others:
            ref = obj.skeleton_ref
            if ref is not None and ref.path is not None and Path(ref.path).resolve() == target:
                return True
        return False

    def _refresh_option_labels(self):
        slot = self._current_slot()
        self.copy_box.setTitle(f"Copy to {slot.candidate.state or slot.candidate.label}" if slot
                               else "Changes to copy")
        show_options = slot is not None and (slot.is_genesis or bool(slot.plan.links))
        advanced = bool(show_options and not slot.is_genesis
                        and (slot.plan.state_faces or slot.plan.state_materials))
        self.advanced_button.setVisible(advanced)
        any_options = False
        for check, field, plan_field, label in self._option_widgets:
            count = len(getattr(slot.plan, plan_field)) if slot and plan_field else 0
            relevant = (slot.genesis_differs and plan_field is None
                        if show_options and slot.is_genesis
                        else bool(show_options and count))
            visible = relevant and (not field.startswith("state_")
                                    or self.advanced_button.isChecked())
            with QSignalBlocker(check):
                check.setChecked(bool(slot and getattr(slot.options, field)))
            check.setText(f"{label} ({count})" if plan_field else label)
            check.setVisible(visible)
            any_options |= visible
        self.copy_box.setVisible(any_options or advanced)

    def _options_changed(self):
        slot = self._current_slot()
        if slot is None:
            return
        slot.options = slot.slot_options(SyncOptions(**{
            field: check.isChecked() for check, field, _, _ in self._option_widgets
        }))
        self._refresh_row(self.states.currentItem())
        self._show_current()
        self._sync_apply()

    def _show_current(self):
        slot = self._current_slot()
        self._refresh_option_labels()
        if slot is None:
            self.preview.clear()
            self.original_button.setEnabled(False)
            self.result_button.setEnabled(False)
            return
        self.original_button.setEnabled(True)
        self.result_button.setEnabled(True)
        try:
            if self.original_button.isChecked():
                slot.reset()
                note = "Before"
            elif not slot.plan.has_work(slot.options) or (
                    not slot.is_genesis and not slot.plan.links):
                slot.reset()
                note = "No changes to preview"
            else:
                lm = slot.edited_model(self.source_family, self.source_obj, slot.options)
                note = "After"
                if lm.warnings:
                    note += f" · {lm.warnings[0]}"
            scope = ({slot.fam_obj.owner_path} if slot.candidate.base_name else None)
            same_slot = self._preview_slot is slot
            self.preview.load_family(slot.family, visible_owners=scope, keep_camera=same_slot,
                                     primary_owner=slot.fam_obj.owner_path)
            if not same_slot:
                self._fit_preview()
            self._preview_slot = slot
            self.preview_status.setText(f"{slot.candidate.label} · {note}")
        except _FAILURES as exc:
            self.preview.clear()
            self._preview_slot = None
            self.preview_status.setText(f"Preview unavailable: {exc}")

    # -- apply ---------------------------------------------------------------------

    def _chosen_slots(self):
        items = (self.states.topLevelItem(i) for i in range(self.states.topLevelItemCount()))
        return [item.data(0, _SLOT_ROLE) for item in items
                if item.checkState(0) == Qt.CheckState.Checked]

    def _sync_apply(self):
        chosen = self._chosen_slots()
        self.apply_button.setEnabled(bool(chosen))
        self.apply_button.setText(f"Apply to {len(chosen)} State{'s' if len(chosen) != 1 else ''}"
                                  if chosen else "Apply")
        self.apply_status.setText(
            "Selected: " + ", ".join(slot.candidate.state or slot.candidate.label for slot in chosen)
            if chosen else "Tick the destinations you want to update.")

    def _apply(self):
        chosen = self._chosen_slots()
        written = []
        try:
            # Every state is prepared and checked first: one bad state stops them all
            # before anything has been written.
            models = []
            for slot in chosen:
                problem = self._destination_limit(slot)
                if problem:
                    raise ValueError(f"{slot.candidate.label}: {problem}.")
                lm = slot.edited_model(self.source_family, self.source_obj, slot.options, writable=True)
                lm.extra_files.update(texture_files(lm, slot.plan, self.source_family,
                                                    self.source_obj, slot.options))
                lm._final_checks()
                models.append((slot, lm))
            for slot, lm in models:
                backup_existing_file(lm.base_path)
                backup_existing_file(lm.sklt_path)
                if lm.commit("Apply changes from another state")["written"]:
                    written.append(slot.candidate.label)
        except _FAILURES as exc:
            done = f"\n\nAlready written: {', '.join(written)}" if written else ""
            QMessageBox.critical(self, "Apply failed", f"{exc}{done}")
            return
        finally:
            DirectoryIndex.clear_cache()
        self.window.statusBar().showMessage(
            f"Changes applied to {', '.join(written)}." if written else "No files changed.", 10000)
        self.accept()
