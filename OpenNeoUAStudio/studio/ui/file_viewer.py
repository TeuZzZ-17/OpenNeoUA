"""Read-only Studio tabs for images, palettes, VANM, audio and scripts."""

from __future__ import annotations

from PySide6.QtCore import Qt, QUrl
from PySide6.QtGui import QColor, QImage, QPainter, QPixmap
from PySide6.QtWidgets import (
    QLabel, QPlainTextEdit, QPushButton, QScrollArea, QSlider, QVBoxLayout, QWidget,
)

from studio.ui.workspace import AUDIO_SUFFIXES, IMAGE_SUFFIXES


class FileViewer(QWidget):
    def __init__(self, path, host):
        super().__init__(host)
        self.content = QVBoxLayout(self)
        suffix = path.suffix.casefold()
        if suffix in IMAGE_SUFFIXES:
            self._show_image(path)
        elif suffix in AUDIO_SUFFIXES:
            self._show_audio(path)
        elif suffix == ".anm":
            self._show_animation(path)
        else:
            self._show_text(path, host)

    def _show_image(self, path):
        from map_editor.core.resource_catalog import palette_for_set
        from studio.formats.images import parse_ilbm_file, parse_pal_file
        from studio.ui.shell import selected_set
        from studio.ui.widgets import qimage_from_ilbm

        suffix = path.suffix.casefold()
        if suffix == ".pal":
            image = self._palette_image(parse_pal_file(path))
        elif suffix in {".ilbm", ".ilb", ".vbmp"}:
            decoded = parse_ilbm_file(path)
            if decoded.is_palette_only:
                image = self._palette_image(decoded.palette)
            else:
                palette = None if decoded.palette else palette_for_set(selected_set())
                image = qimage_from_ilbm(decoded, palette)
        else:
            image = QImage(str(path))
        if image is None or image.isNull():
            raise ValueError(f"Cannot decode {path.name}.")
        label = QLabel()
        label.setPixmap(QPixmap.fromImage(image))
        scroll = QScrollArea()
        scroll.setAlignment(Qt.AlignmentFlag.AlignCenter)
        scroll.setWidget(label)
        self.content.addWidget(scroll)
        self.content.addWidget(QLabel(f"{image.width()} × {image.height()} px"))

    @staticmethod
    def _palette_image(colors):
        if not colors:
            raise ValueError("No colors found in this palette.")
        side = 20
        image = QImage(16 * side, ((len(colors) + 15) // 16) * side, QImage.Format.Format_ARGB32)
        image.fill(Qt.GlobalColor.transparent)
        painter = QPainter(image)
        for index, rgb in enumerate(colors):
            painter.fillRect(index % 16 * side, index // 16 * side, side, side, QColor(*rgb))
        painter.end()
        return image

    def _show_audio(self, path):
        from PySide6.QtMultimedia import QAudioOutput, QMediaPlayer

        self.content.addWidget(QLabel(path.name))
        player = QMediaPlayer(self)
        output = QAudioOutput(player)
        player.setAudioOutput(output)
        button = QPushButton("Play")
        button.clicked.connect(lambda: player.pause() if player.isPlaying() else player.play())
        player.playbackStateChanged.connect(lambda _: button.setText("Pause" if player.isPlaying() else "Play"))
        self.content.addWidget(button)
        position = QSlider(Qt.Orientation.Horizontal)
        position.setRange(0, 0)
        position.sliderMoved.connect(player.setPosition)
        player.positionChanged.connect(position.setValue)
        player.durationChanged.connect(position.setMaximum)
        self.content.addWidget(position)
        status = QLabel()
        player.errorOccurred.connect(lambda _error, message: status.setText(message))
        self.content.addWidget(status)
        self.content.addStretch()
        player.setSource(QUrl.fromLocalFile(str(path)))

    def _show_animation(self, path):
        from map_editor import bootstrap
        from studio.assets.family import load_animation_preview
        from studio.rendering.asset_viewport import AssetViewport
        from studio.ui.shell import selected_set

        number = selected_set()
        setbas = bootstrap.find_ci(bootstrap.set_dir(number), "Objects/SET.BAS")
        family = load_animation_preview(path, setbas, active_set=number)
        viewport = AssetViewport(self)
        viewport.load_family(family)
        viewport.apply_view_preset("Front", viewport.size())
        self.play_button = QPushButton("Play Animation")
        self.play_button.setCheckable(True)
        self.play_button.toggled.connect(viewport.play_animation)
        self.content.addWidget(viewport, 1)
        self.content.addWidget(self.play_button)
        if family.warnings:
            warning = QLabel("\n".join(family.warnings))
            warning.setWordWrap(True)
            self.content.addWidget(warning)

    def _show_text(self, path, host):
        from entity_designer.script_model import read_script_file, script_model_references

        text, _, _ = read_script_file(path)
        if script_model_references(text):
            button = QPushButton("Open in Entity Designer")
            button.clicked.connect(lambda: host.open_editor("entity_designer", path, script=True))
            self.content.addWidget(button, 0, Qt.AlignmentFlag.AlignLeft)
        editor = QPlainTextEdit()
        editor.setReadOnly(True)
        editor.setLineWrapMode(QPlainTextEdit.LineWrapMode.NoWrap)
        editor.setPlainText(text)
        self.content.addWidget(editor)
