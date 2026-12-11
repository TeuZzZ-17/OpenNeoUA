"""Genesis tab of the Entity Designer.

Shows a new Genesis (spawn-in plasma) generated from the selected model state of the vehicle and
exports it as a BASE that ``base_genesis`` points to.
"""

from __future__ import annotations

from contextlib import nullcontext
from pathlib import Path

from PySide6.QtCore import Qt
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

from .wireframe_panel import ACTION_BUTTON_HEIGHT

TAB_TITLE = "Genesis"


class GenesisCard(QFrame):
    """The new Genesis: counts and the file it is generated from."""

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
        files = QGridLayout()
        files.setHorizontalSpacing(12)
        files.setVerticalSpacing(1)
        self._keys, self._files, self._texts = [], [], []
        for column in range(2):
            key = QLabel(" ", self)
            key.setObjectName("genesisCardDetail")
            files.addWidget(key, 0, column)
            file = QLabel("", self)
            file.setObjectName("genesisCardFile")
            file.setTextFormat(Qt.TextFormat.PlainText)
            file.setMinimumWidth(1)
            files.addWidget(file, 1, column)
            files.setColumnStretch(column, 1)
            self._keys.append(key)
            self._files.append(file)
            self._texts.append("–")
        layout.addLayout(files)
        self.set_content(None, ())

    def set_content(self, counts, files) -> None:
        """``counts`` = (polygons, points) or None; ``files`` = up to two (key, file, tooltip)."""

        for value, count in zip(self._values, counts or (None, None)):
            value.setText("–" if count is None else str(count))
        files = list(files)
        for index, (key, label) in enumerate(zip(self._keys, self._files)):
            name, text, tip = files[index] if index < len(files) else (" ", "–", "")
            key.setText(name or " ")
            self._texts[index] = text or "–"
            label.setToolTip(tip or text)
        self._fit_files()

    def _fit_files(self) -> None:
        for label, text in zip(self._files, self._texts):
            label.setText(label.fontMetrics().elidedText(
                text, Qt.TextElideMode.ElideMiddle, max(1, label.width())))

    def resizeEvent(self, event) -> None:
        super().resizeEvent(event)
        self._fit_files()


class GenesisPanel(QWidget):
    """Preview and export a new Genesis generated from the loaded vehicle.

    The host (Entity Designer) answers ``genesis_source``, ``genesis_export_path`` and
    ``genesis_exported``; the panel never reads scripts.
    """

    def __init__(self, host, parent=None) -> None:
        super().__init__(parent)
        self.host = host
        self.draft = None
        self._draft_key = None
        self._shown_draft = None
        self._preview_scope = None
        self._error = ""
        # Drawn in place of the editor viewport while the tab is open.
        self.preview = AssetViewport()
        self.preview.edit_mode_available = False   # models are edited in the Model Editor
        self.preview.hide()

        self._source_name = ""

        layout = QVBoxLayout(self)
        layout.setContentsMargins(6, 6, 6, 6)
        layout.setSpacing(8)
        box = QGroupBox(TAB_TITLE, self)
        box_layout = QVBoxLayout(box)
        box_layout.setContentsMargins(8, 8, 8, 8)
        box_layout.setSpacing(8)
        self.state_combo = QComboBox(box)
        self.state_combo.setAccessibleName("Genesis source state")
        self.state_combo.setToolTip("Model state used to generate the Genesis.")
        for state in ("normal", "wait", "fire"):
            self.state_combo.addItem(state.title(), state)
        box_layout.addWidget(self.state_combo)
        self.new_card = GenesisCard(
            "New", "Genesis generated from the selected model state of the definition.", box)
        box_layout.addWidget(self.new_card)

        self.error_label = QLabel("", box)
        self.error_label.setWordWrap(True)
        self.error_label.setProperty("studioRole", "warning")
        self.error_label.setVisible(False)
        box_layout.addWidget(self.error_label)

        self.export_button = QPushButton("Export", box)
        self.export_button.setEnabled(False)
        self.export_button.setToolTip(
            "Save the new Genesis as a BASE and point base_genesis of the definition to it. "
            "Resources of the installed SET stay references: only the BASE, its own "
            "skeleton and new .ANM files are written.")
        self.export_button.setMinimumHeight(ACTION_BUTTON_HEIGHT)
        self.export_button.clicked.connect(self._export)
        box_layout.addWidget(self.export_button)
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

    def activate(self) -> None:
        """Build what the tab shows and start the plasma animation."""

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
        self._show()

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
        self._source_name = ""
        if source is None:
            self._error = "Load a vehicle definition with a BASE model first."
            return
        family, fam_obj, setbas = source
        self._source_name = fam_obj.display_name if fam_obj is not None else ""
        if family is None or fam_obj is None:
            self._error = setbas or "The normal model of this definition cannot be converted."
            return
        from model_editor.genesis_export import prepare_genesis
        try:
            self.draft = prepare_genesis(family, fam_obj, setbas)
        except Exception as exc:
            self._error = str(exc)

    def _fill_card(self) -> None:
        skeleton = self.draft.obj.skeleton if self.draft is not None else None
        counts = (len(skeleton.polygons), len(skeleton.points)) if skeleton else None
        files = [(self.source_state, self._source_name, "")]
        output = self._call("genesis_export_path") if self.draft is not None else None
        if output is not None:
            files.append(("output", Path(output).name, str(output)))
        self.new_card.set_content(counts, files)

    def _show(self) -> None:
        """Load the new Genesis into the preview and play it."""

        self.error_label.setText(self._error)
        self.error_label.setVisible(bool(self._error))
        self.export_button.setEnabled(self.draft is not None)
        if self.draft is None:
            self.preview.play_animation(False)
            self.preview.hide()
            return
        if self._shown_draft is not self.draft:
            scope = self._call("genesis_camera_scope")
            keep_camera = self._shown_draft is not None and scope == self._preview_scope
            camera = self.preview.preserved_camera() if keep_camera else nullcontext()
            with camera:
                self.preview.load_family(self.draft.family, None, primary_owner=None)
                self.preview.frame_all()
                self.preview.capture_reset_view()
            self._shown_draft = self.draft
            self._preview_scope = scope
        self.preview.show()
        self.preview.play_animation(True)

    # -- export ---------------------------------------------------------------------

    def _export(self) -> None:
        if self.draft is None:
            return
        suggested = self._call("genesis_export_path") or Path("GENESIS.BASE")
        filename, _filter = QFileDialog.getSaveFileName(
            self, "Export Genesis", str(suggested), "Urban Assault BASE (*.BASE *.base)")
        if not filename:
            return
        from model_editor.genesis_export import write_genesis
        try:
            files = write_genesis(self.draft, Path(filename))
        except Exception as exc:
            self.error_label.setText(f"Could not export the Genesis: {exc}")
            self.error_label.setVisible(True)
            return
        self.error_label.setVisible(False)
        message = self._call("genesis_exported", files[0])
        host = self.window()
        notify = getattr(host, "_notify", None)
        text = message or f"Genesis exported to {files[0]}"
        if callable(notify):
            notify(text, 9000)
        elif callable(getattr(host, "statusBar", None)):
            host.statusBar().showMessage(text, 9000)

