"""Genesis tab of the Entity Designer.

Shows the vehicle's current Genesis (spawn-in plasma) or generates a new one
from a selected model state for export as ``base_genesis``.
"""

from __future__ import annotations

import re
from contextlib import nullcontext
from pathlib import Path

from PySide6.QtCore import Qt, QUrl
from PySide6.QtGui import QDesktopServices
from PySide6.QtWidgets import (
    QComboBox,
    QFileDialog,
    QFrame,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QPushButton,
    QSizePolicy,
    QVBoxLayout,
    QWidget,
)

from studio.rendering.asset_viewport import AssetViewport
from studio.workbench.common import _reveal_in_file_manager

from .wireframe_panel import ACTION_BUTTON_HEIGHT

TAB_TITLE = "Genesis"
# The file name lands in a script value, which cannot hold these.
_UNWRITABLE_NAME = re.compile(r"[\s;#=]")


class PathLabel(QLabel):
    """A file or folder shown whole: it wraps after a slash, or inside a longer name."""

    def __init__(self, name: str, parent=None) -> None:
        super().__init__(parent)
        self.setObjectName(name)
        self.setTextFormat(Qt.TextFormat.PlainText)
        self.setWordWrap(True)
        self.setMinimumWidth(1)
        self.full_text = ""

    def set_full_text(self, text: str) -> None:
        self.full_text = text
        self._fit()

    def _fit(self) -> None:
        # Zero-width spaces are the places the line may break.
        metrics = self.fontMetrics()
        room = max(1, self.width())
        parts = []
        for part in self.full_text.replace("/", "/\n").split("\n"):
            if metrics.horizontalAdvance(part) > room:
                part = "\u200b".join(part)
            parts.append(part)
        self.setText("\u200b".join(parts))
        self.setMinimumHeight(0)
        self.setMinimumHeight(self.heightForWidth(room))

    def resizeEvent(self, event) -> None:
        super().resizeEvent(event)
        if event.size().width() != event.oldSize().width():
            self._fit()


class GenesisStatusCard(QFrame):
    """What the script uses now and, below, what waits to be written."""

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.setObjectName("genesisCard")
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        grid = QGridLayout(self)
        grid.setContentsMargins(10, 8, 10, 9)
        grid.setHorizontalSpacing(12)
        grid.setVerticalSpacing(1)
        grid.setColumnStretch(1, 1)
        self.written = ""
        self.pending = None
        self._loaded = self._add_row(grid, 0, "Loaded", "genesisCardDetail")
        separator = QFrame(self)
        separator.setObjectName("genesisCardSeparator")
        separator.setFixedHeight(1)
        grid.addWidget(separator, 2, 0, 1, 2)
        self._waiting = self._add_row(grid, 3, "Pending", "genesisCardPending")
        self._separator = separator
        self._grid = grid
        self.set_status("", None, showing_loaded=True)

    def _add_row(self, grid, row: int, caption: str, style: str):
        key = QLabel(caption, self)
        key.setObjectName(style)
        grid.addWidget(key, row, 0, Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignTop)
        name = PathLabel("genesisCardFile", self)
        folder = PathLabel("genesisCardDetail", self)
        grid.addWidget(name, row, 1)
        grid.addWidget(folder, row + 1, 1)
        return key, name, folder

    @staticmethod
    def _fill_row(row, value: str) -> None:
        _key, name, folder = row
        head, _slash, tail = value.replace("\\", "/").rpartition("/")
        name.set_full_text(tail)
        folder.set_full_text(head)
        name.setToolTip(value)
        folder.setToolTip(value)
        folder.setVisible(bool(head))

    def set_status(self, written: str, pending: str | None, *, showing_loaded: bool) -> None:
        """``pending`` is None when nothing waits, "" for a removal."""

        self.written, self.pending = written, pending
        for widget in self._loaded:
            widget.setVisible(showing_loaded)
        self._fill_row(self._loaded, written or "None")
        if not showing_loaded:
            self._loaded[2].hide()
        waiting = pending is not None
        self.setVisible(showing_loaded or waiting)
        self._separator.setVisible(showing_loaded and waiting)
        self._grid.setRowMinimumHeight(2, 13 if showing_loaded and waiting else 0)
        for widget in self._waiting:
            widget.setVisible(waiting)
        if waiting:
            self._fill_row(self._waiting, pending or "Removal")
        self.setToolTip(
            "Write it with File > Export > Overwrite to Existing Script." if waiting else "")


class GenesisCard(QFrame):
    """The new Genesis: counts and the file Export writes."""

    def __init__(self, title: str, tooltip: str, parent=None) -> None:
        super().__init__(parent)
        self.setObjectName("genesisCard")
        self.setToolTip(tooltip)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        layout = QVBoxLayout(self)
        layout.setContentsMargins(10, 8, 10, 9)
        layout.setSpacing(3)
        title_label = QLabel(title, self)
        title_label.setObjectName("genesisCardTitle")
        layout.addWidget(title_label)
        metrics = QHBoxLayout()
        metrics.setSpacing(5)
        self._values = []
        for index, unit in enumerate(("polygons", "points")):
            if index:
                metrics.addSpacing(8)
            value = QLabel("", self)
            value.setObjectName("genesisCardMetric")
            metrics.addWidget(value, 0, Qt.AlignmentFlag.AlignBaseline)
            caption = QLabel(unit, self)
            caption.setObjectName("genesisCardDetail")
            metrics.addWidget(caption, 0, Qt.AlignmentFlag.AlignBaseline)
            self._values.append(value)
        metrics.addStretch(1)
        layout.addLayout(metrics)
        key = QLabel("output", self)
        key.setObjectName("genesisCardDetail")
        layout.addWidget(key)
        self.output_label = PathLabel("genesisCardFile", self)
        layout.addWidget(self.output_label)
        self._output = "–"
        self.set_content(None, None)

    def set_content(self, counts, output: Path | None) -> None:
        """``counts`` = (polygons, points) or None."""

        for value, count in zip(self._values, counts or (None, None)):
            value.setText("–" if count is None else str(count))
        self._output = output.name if output is not None else "–"
        self.output_label.setToolTip(str(output) if output is not None else "")
        self.output_label.set_full_text(self._output)


class GenesisPanel(QWidget):
    """Preview and export a new Genesis generated from the loaded vehicle.

    The host (Entity Designer) answers ``genesis_source``, ``genesis_export_path``,
    ``genesis_exported``, ``genesis_deleted``, ``genesis_status``, ``genesis_file``
    and ``genesis_can_delete``; the panel never reads or writes scripts.
    """

    def __init__(self, host, parent=None) -> None:
        super().__init__(parent)
        self.host = host
        self.draft = None
        self._draft_key = None
        # The output name of each definition and source state: what the card shows
        # is what Export writes, and it stays until another name is chosen.
        self._outputs: dict[tuple, Path] = {}
        self._shown_model = None
        self._preview_scope = None
        self._error = ""
        # Drawn in place of the editor viewport while the tab is open.
        self.preview = AssetViewport()
        self.preview.edit_mode_available = False   # models are edited in the Model Editor
        self.preview.hide()

        layout = QVBoxLayout(self)
        # Same edges as the other tabs of the column.
        layout.setContentsMargins(2, 3, 2, 3)
        layout.setSpacing(3)
        box = QGroupBox(TAB_TITLE, self)
        box_layout = QVBoxLayout(box)
        box_layout.setContentsMargins(8, 8, 8, 8)
        box_layout.setSpacing(8)
        self.state_combo = QComboBox(box)
        self.state_combo.setAccessibleName("Genesis source state")
        self.state_combo.setToolTip("View the current Genesis or generate one from a model state.")
        self.state_combo.addItem("Current Genesis", "current")
        for state in ("normal", "wait", "fire"):
            self.state_combo.addItem(state.title(), state)
        box_layout.addWidget(self.state_combo)
        self.new_card = GenesisCard(
            "New", "Genesis generated from the selected model state of the definition.", box)
        box_layout.addWidget(self.new_card)

        self.status_card = GenesisStatusCard(box)
        box_layout.addWidget(self.status_card)

        self.error_label = QLabel("", box)
        self.error_label.setWordWrap(True)
        self.error_label.setProperty("studioRole", "warning")
        self.error_label.setVisible(False)
        box_layout.addWidget(self.error_label)

        self.export_button = QPushButton("Export", box)
        self.export_button.setEnabled(False)
        self.export_button.setToolTip(
            "Save the new Genesis as a BASE and set it as base_genesis of the definition. "
            "Overwrite to Existing Script writes it. Resources of the installed SET stay "
            "references: only the BASE, its own skeleton and new .ANM files are saved.")
        self.export_button.setMinimumHeight(ACTION_BUTTON_HEIGHT)
        self.export_button.clicked.connect(self._export)
        buttons = QHBoxLayout()
        buttons.addWidget(self.export_button, 1)
        self.folder_button = QPushButton("Open Folder", box)
        self.folder_button.setEnabled(False)
        self.folder_button.setToolTip("Show the external Genesis file in its folder.")
        self.folder_button.setMinimumHeight(ACTION_BUTTON_HEIGHT)
        self.folder_button.clicked.connect(self._open_folder)
        buttons.addWidget(self.folder_button)
        self.delete_button = QPushButton("Delete", box)
        self.delete_button.setEnabled(False)
        self.delete_button.setToolTip(
            "Remove base_genesis from the definition. Overwrite to Existing Script writes "
            "it; vp_genesis and the exported files stay.")
        self.delete_button.setMinimumHeight(ACTION_BUTTON_HEIGHT)
        self.delete_button.clicked.connect(self._delete)
        buttons.addWidget(self.delete_button)
        box_layout.addLayout(buttons)
        layout.addWidget(box)
        layout.addStretch(1)
        self.state_combo.currentIndexChanged.connect(self.activate)

    @property
    def source_state(self) -> str:
        return self.state_combo.currentData()

    # -- lifecycle ------------------------------------------------------------------

    def refresh(self) -> None:
        """The definition or its model may have changed: rebuild what the open tab shows."""

        active = getattr(self.host, "_genesis_tab_active", self.isVisible)
        if active():
            self.activate()

    def sync(self) -> None:
        """The project changed (undo, overwrite, reset): update what the status says."""

        previous = self.status_card.written
        self._fill_status()
        if self.source_state == "current" and self.status_card.written != previous:
            self.refresh()

    def activate(self) -> None:
        """Build what the tab shows and start the plasma animation."""

        if self.source_state == "current":
            self._release_draft()
            self.new_card.hide()
            self._fill_status()
            family, owner, self._error = self._call("genesis_loaded_preview") or (
                None, None, "The current Genesis model could not be loaded.")
            self._show(family, owner)
            return
        self.new_card.show()
        source = self._call("genesis_source")
        key = None if source is None else (
            self.source_state,
            id(source[0]), str(getattr(source[0], "base_path", "")),
            getattr(source[1], "owner_path", None), str(source[2]))
        if key != self._draft_key or self.draft is None:
            self._release_draft()
            self._draft_key = key
            self._build_draft(source)
        self._fill_card()
        self._fill_status()
        self._show(self.draft.family if self.draft is not None else None)

    def deactivate(self) -> None:
        self.preview.play_animation(False)
        self.preview.hide()

    def _release_draft(self) -> None:
        if self.draft is not None:
            self.draft.close()
        self.draft = None

    def _call(self, name: str, *args):
        method = getattr(self.host, name, None)
        return method(*args) if callable(method) else None

    def _build_draft(self, source) -> None:
        self._error = ""
        if source is None:
            self._error = "Load a vehicle definition with a BASE model first."
            return
        family, fam_obj, setbas = source
        if family is None or fam_obj is None:
            self._error = setbas or "The normal model of this definition cannot be converted."
            return
        from model_editor.genesis_export import prepare_genesis
        try:
            self.draft = prepare_genesis(family, fam_obj, setbas)
        except Exception as exc:
            self._error = str(exc)

    def _output_key(self) -> tuple:
        family = getattr(self.host, "family", None)
        return (self._call("genesis_camera_scope"), self.source_state,
                str(getattr(family, "base_path", "")))

    def _output(self) -> Path | None:
        if self.draft is None:
            return None
        key = self._output_key()
        if key not in self._outputs:
            suggested = self._call("genesis_export_path")
            if suggested is None:
                return None
            self._outputs[key] = Path(suggested)
        return self._outputs[key]

    def _fill_card(self) -> None:
        skeleton = self.draft.obj.skeleton if self.draft is not None else None
        counts = (len(skeleton.polygons), len(skeleton.points)) if skeleton else None
        self.new_card.set_content(counts, self._output())

    def _fill_status(self) -> None:
        """Show the written reference and what waits for Overwrite."""

        written, pending = self._call("genesis_status") or ("", None)
        self.status_card.set_status(written, pending, showing_loaded=self.source_state == "current")
        self.delete_button.setEnabled(bool(self._call("genesis_can_delete")))
        self.folder_button.setEnabled(self._call("genesis_file") is not None)

    def _show(self, family, owner=None) -> None:
        """Load the selected Genesis into the preview and play it."""

        self.error_label.setText(self._error)
        self.error_label.setVisible(bool(self._error))
        self.export_button.setEnabled(self.draft is not None)
        if family is None:
            self.preview.play_animation(False)
            self.preview.hide()
            return
        model = (id(family), owner, self.source_state)
        if model != self._shown_model:
            scope = self._call("genesis_camera_scope")
            keep_camera = (
                self._shown_model is not None and scope == self._preview_scope
                and (self._shown_model[2] == "current") == (self.source_state == "current")
            )
            camera = self.preview.preserved_camera() if keep_camera else nullcontext()
            with camera:
                owners = {owner} if owner is not None else None
                self.preview.load_family(family, owners, primary_owner=owner)
                if owner is None:
                    self.preview.frame_all()
                else:
                    self.preview.frame_owner(owner)
                self.preview.capture_reset_view()
            self._shown_model = model
            self._preview_scope = scope
        self.preview.show()
        self.preview.play_animation(True)

    # -- export ---------------------------------------------------------------------

    def _ask_target(self, suggested: Path) -> Path | None:
        """The save dialog opens in the suggested folder, even one that does not exist yet."""

        created = []
        folder = suggested.parent
        while not folder.exists() and folder != folder.parent:
            created.append(folder)
            folder = folder.parent
        suggested.parent.mkdir(parents=True, exist_ok=True)
        filename, _filter = QFileDialog.getSaveFileName(
            self, "Export Genesis", str(suggested), "Urban Assault BASE (*.BASE *.base)")
        target = Path(filename) if filename else None
        for folder in created:
            keep = target is not None and folder == target.parent
            if not keep and folder.is_dir() and not any(folder.iterdir()):
                folder.rmdir()
        return target

    def _export(self) -> None:
        suggested = self._output()
        if suggested is None:
            return
        key = self._output_key()
        target = self._ask_target(suggested)
        if target is None:
            return
        if _UNWRITABLE_NAME.search(target.name):
            self._report("A Genesis name cannot contain spaces or ; # =", failed=True)
            return
        from model_editor.genesis_export import write_genesis
        try:
            files = write_genesis(self.draft, target)
        except Exception as exc:
            self._report(f"Could not export the Genesis: {exc}", failed=True)
            return
        self._outputs[key] = files[0]
        referenced, message = self._call("genesis_exported", files[0]) or (
            True, f"Genesis exported: {files[0]}")
        self._fill_card()
        self._fill_status()
        self._report(message, failed=not referenced)

    def _open_folder(self) -> None:
        path = self._call("genesis_file")
        if path is None:
            return
        if path.is_file():
            _reveal_in_file_manager(path)
        else:
            QDesktopServices.openUrl(QUrl.fromLocalFile(str(path.parent)))

    def _delete(self) -> None:
        self._call("genesis_deleted")
        self._fill_status()
        self._report("Genesis removed from the definition.")

    def _report(self, message: str, *, failed: bool = False) -> None:
        self.error_label.setText(message if failed else "")
        self.error_label.setVisible(failed)
        host = self.window()
        notify = getattr(host, "_notify", None)
        if callable(notify):
            notify(message, 9000)
        elif callable(getattr(host, "statusBar", None)):
            host.statusBar().showMessage(message, 9000)
