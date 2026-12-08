"""Shared "overwrite a script definition" dialog shell (Entity Designer and Sector Editor).

It owns the common layout (script path, block search and picker, block type, numeric ID,
detected name, option line, editable preview, error line, Apply / Cancel) and the block
picker logic. Subclasses build the preview text and write the script.
"""

from __future__ import annotations

from pathlib import Path

from PySide6.QtCore import QSignalBlocker
from PySide6.QtWidgets import (
    QCheckBox,
    QComboBox,
    QDialog,
    QDialogButtonBox,
    QFileDialog,
    QGridLayout,
    QLabel,
    QLineEdit,
    QPlainTextEdit,
    QPushButton,
    QSpinBox,
    QVBoxLayout,
)

from entity_designer.script_model import (
    OPENNEOUA_SCRIPT_FILE_FILTER,
    find_script_blocks,
    read_script_file,
)


class ScriptTargetDialog(QDialog):
    """Common body of every script overwrite dialog; see the module docstring."""

    def __init__(self, parent, kinds, default_kind: str) -> None:
        super().__init__(parent)
        self._script_blocks = []
        self._setting_preview = False
        layout = QVBoxLayout(self)
        form = QGridLayout()
        self.path_edit = QLineEdit()
        self.browse_button = QPushButton("Browse")
        self.browse_button.clicked.connect(self._browse)
        self.search_edit = QLineEdit()
        self.search_edit.setPlaceholderText("Search by name or numeric ID")
        self.block_combo = QComboBox()
        self.kind_combo = QComboBox()
        self.kind_combo.addItems(list(kinds))
        self.kind_combo.setCurrentText(default_kind)
        self.id_spin = QSpinBox()
        self.id_spin.setRange(0, 65535)
        self.detected_name = QLabel("—")
        self.option = QCheckBox()
        form.addWidget(QLabel("Script"), 0, 0)
        form.addWidget(self.path_edit, 0, 1)
        form.addWidget(self.browse_button, 0, 2)
        form.addWidget(QLabel("Search"), 1, 0)
        form.addWidget(self.search_edit, 1, 1, 1, 2)
        form.addWidget(QLabel("Definition"), 2, 0)
        form.addWidget(self.block_combo, 2, 1, 1, 2)
        form.addWidget(QLabel("Block type"), 3, 0)
        form.addWidget(self.kind_combo, 3, 1, 1, 2)
        form.addWidget(QLabel("Numeric ID"), 4, 0)
        form.addWidget(self.id_spin, 4, 1, 1, 2)
        form.addWidget(QLabel("Detected name"), 5, 0)
        form.addWidget(self.detected_name, 5, 1, 1, 2)
        form.addWidget(self.option, 6, 0, 1, 3)
        layout.addLayout(form)
        self.preview_label = QLabel()
        self.preview_label.setWordWrap(True)
        layout.addWidget(self.preview_label)
        self.preview = QPlainTextEdit()
        layout.addWidget(self.preview, 1)
        self.error_label = QLabel()
        self.error_label.setStyleSheet("color: #e06060")
        self.error_label.setWordWrap(True)
        layout.addWidget(self.error_label)
        self.buttons = QDialogButtonBox(
            QDialogButtonBox.StandardButton.Apply
            | QDialogButtonBox.StandardButton.Cancel)
        self.apply_button = self.buttons.button(
            QDialogButtonBox.StandardButton.Apply)
        self.apply_button.setEnabled(False)
        # Apply has ApplyRole, so QDialogButtonBox.accepted is not emitted
        # for it.  Connect the actual button or the dialog only previews and
        # never writes the selected script.
        self.apply_button.clicked.connect(self._apply)
        self.buttons.rejected.connect(self.reject)
        layout.addWidget(self.buttons)
        self.search_edit.textChanged.connect(self._filter_script_blocks)
        self.block_combo.currentIndexChanged.connect(
            self._sync_selected_script_block)

    # Subclass hooks -------------------------------------------------------

    def _accepts_block(self, block) -> bool:
        """Which script blocks the Definition picker lists."""
        return True

    def refresh_preview(self, *_args) -> None:
        raise NotImplementedError

    def _apply(self) -> None:
        raise NotImplementedError

    # Shared behaviour -----------------------------------------------------

    def _browse(self):
        path, _ = QFileDialog.getOpenFileName(
            self, "Select OpenNeoUA script", "",
            OPENNEOUA_SCRIPT_FILE_FILTER)
        if path:
            self.path_edit.setText(path)

    def _load_script_blocks(self, *_args) -> None:
        path = Path(self.path_edit.text())
        self._script_blocks = []
        if path.is_file():
            try:
                source_text, _encoding, _bom = read_script_file(path)
                self._script_blocks = [
                    block for block in find_script_blocks(source_text)
                    if self._accepts_block(block)
                ]
            except (OSError, UnicodeError):
                pass
        self._filter_script_blocks(refresh=False)

    def _filter_script_blocks(self, *_args, refresh: bool = True) -> None:
        query = self.search_edit.text().strip().casefold()
        terms = [part for part in query.split() if part]
        current = self.block_combo.currentData()
        preferred = (
            self.kind_combo.currentText().casefold(), self.id_spin.value())
        matches = []
        for block in self._script_blocks:
            haystack = (
                f"{block.kind} {block.object_id} {block.name}"
            ).casefold()
            if query.isdigit():
                if block.object_id != int(query):
                    continue
            elif terms and not all(term in haystack for term in terms):
                continue
            matches.append(block)
        with QSignalBlocker(self.block_combo):
            self.block_combo.clear()
            for block in matches:
                self.block_combo.addItem(block.label, block)
            selected = None
            for index, block in enumerate(matches):
                if (block.kind.casefold(), block.object_id) == preferred:
                    selected = index
                    break
            if selected is None and current in matches:
                selected = matches.index(current)
            if selected is None and matches:
                selected = 0
            if selected is not None:
                self.block_combo.setCurrentIndex(selected)
        block = self.block_combo.currentData()
        if block is not None and (
                self.kind_combo.currentText().casefold() != block.kind.casefold()
                or self.id_spin.value() != block.object_id):
            with QSignalBlocker(self.kind_combo), QSignalBlocker(self.id_spin):
                self.kind_combo.setCurrentText(block.kind)
                self.id_spin.setValue(block.object_id)
        if refresh:
            self.refresh_preview()

    def _sync_selected_script_block(self, *_args) -> None:
        block = self.block_combo.currentData()
        if block is None:
            self.refresh_preview()
            return
        with QSignalBlocker(self.kind_combo), QSignalBlocker(self.id_spin):
            self.kind_combo.setCurrentText(block.kind)
            self.id_spin.setValue(block.object_id)
        self.refresh_preview()
