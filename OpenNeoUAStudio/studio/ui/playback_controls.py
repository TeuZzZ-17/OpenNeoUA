"""Shared transport appearance and audio controls for every Studio editor."""
from __future__ import annotations

import weakref

from PySide6.QtCore import QObject, QPointF, QRectF, QSignalBlocker, QSize, Qt, Signal
from PySide6.QtGui import QBrush, QIcon, QPainter, QPainterPath, QPalette, QPen, QPixmap
from PySide6.QtWidgets import (
    QApplication,
    QDoubleSpinBox,
    QHBoxLayout,
    QLabel,
    QLayout,
    QPushButton,
    QSizePolicy,
    QSlider,
    QStyle,
    QWidget,
)
from shiboken6 import isValid

from studio.rendering.playback import DEFAULT_ANIMATION_SPEED

DEFAULT_AUDIO_VOLUME = 50  # 0..100%, native default on startup


class StudioAudioState(QObject):
    """Process-wide audio volume (0..100%) and mute state shared across editors."""

    volumeChanged = Signal(int)
    mutedChanged = Signal(bool)
    audioChanged = Signal(float, bool)  # (effective_gain 0..1, muted)

    def __init__(self, parent: QObject | None = None) -> None:
        super().__init__(parent)
        self._volume = DEFAULT_AUDIO_VOLUME
        self._muted = False
        self._observers: list[tuple[int, weakref.ref, weakref.WeakMethod]] = []

    def bind(self, owner: QObject, callback) -> None:
        """Subscribe ``owner`` weakly to ``(volume, muted, gain)`` updates."""
        key = id(owner)
        self._unbind_key(key)
        owner_ref = weakref.ref(owner)
        cb_ref = weakref.WeakMethod(callback)
        self._observers.append((key, owner_ref, cb_ref))
        owner.destroyed.connect(lambda _obj=None, k=key: self._unbind_key(k))

    def unbind(self, owner: QObject) -> None:
        self._unbind_key(id(owner))

    def _unbind_key(self, key: int) -> None:
        self._observers = [
            entry for entry in self._observers
            if entry[0] != key and entry[1]() is not None and entry[2]() is not None
        ]

    def _notify_observers(self) -> None:
        gain = self.effective_gain()
        alive: list[tuple[int, weakref.ref, weakref.WeakMethod]] = []
        snapshot = list(self._observers)
        for key, owner_ref, cb_ref in snapshot:
            owner = owner_ref()
            cb = cb_ref()
            if owner is not None and cb is not None and isValid(owner):
                alive.append((key, owner_ref, cb_ref))
                cb(self._volume, self._muted, gain)
        self._observers = [e for e in alive if e[1]() is not None and e[2]() is not None]

    @property
    def volume(self) -> int:
        return self._volume

    @property
    def muted(self) -> bool:
        return self._muted

    def effective_gain(self) -> float:
        return 0.0 if self._muted else (self._volume / 100.0)

    def set_volume(self, percent: int) -> None:
        clamped = max(0, min(100, int(percent)))
        if clamped == self._volume:
            return
        self._volume = clamped
        self._notify_observers()
        self.volumeChanged.emit(self._volume)
        self.audioChanged.emit(self.effective_gain(), self._muted)

    def set_muted(self, muted: bool) -> None:
        flag = bool(muted)
        if flag == self._muted:
            return
        self._muted = flag
        self._notify_observers()
        self.mutedChanged.emit(self._muted)
        self.audioChanged.emit(self.effective_gain(), self._muted)


_AUDIO_STATE: StudioAudioState | None = None


def studio_audio_state() -> StudioAudioState:
    global _AUDIO_STATE
    if _AUDIO_STATE is None:
        _AUDIO_STATE = StudioAudioState(QApplication.instance())
    return _AUDIO_STATE


def themed_audio_icon(widget: QWidget, muted: bool) -> QIcon:
    """Centered vector speaker icon tinted with the active theme's button color."""
    scale = 2
    size = 18
    pixmap = QPixmap(size * scale, size * scale)
    pixmap.fill(Qt.GlobalColor.transparent)
    pixmap.setDevicePixelRatio(float(scale))

    painter = QPainter(pixmap)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
    color = widget.palette().color(
        QPalette.ColorRole.HighlightedText if muted else QPalette.ColorRole.ButtonText
    )

    speaker = QPainterPath()
    speaker.moveTo(2.4, 6.8)
    speaker.lineTo(5.1, 6.8)
    speaker.lineTo(8.8, 3.6)
    speaker.lineTo(8.8, 14.4)
    speaker.lineTo(5.1, 11.2)
    speaker.lineTo(2.4, 11.2)
    speaker.closeSubpath()
    painter.setPen(Qt.PenStyle.NoPen)
    painter.setBrush(QBrush(color))
    painter.drawPath(speaker)

    pen = QPen(color, 1.6, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin)
    painter.setPen(pen)
    painter.setBrush(Qt.BrushStyle.NoBrush)
    if muted:
        painter.drawLine(QPointF(11.3, 6.4), QPointF(15.5, 11.6))
        painter.drawLine(QPointF(15.5, 6.4), QPointF(11.3, 11.6))
    else:
        painter.drawArc(QRectF(6.2, 5.8, 5.2, 6.4), -44 * 16, 88 * 16)
        painter.drawArc(QRectF(4.1, 3.3, 9.8, 11.4), -48 * 16, 96 * 16)
    painter.end()
    return QIcon(pixmap)


class PlaybackButton(QPushButton):
    def __init__(self, parent=None):
        super().__init__("Play", parent)
        self.setCheckable(True)
        self.setProperty("studioRole", "play")
        self.setFixedWidth(104)
        self.setMinimumHeight(32)
        self.setToolTip("Play / pause animations")
        self.toggled.connect(self._update_label)

    def _update_label(self, playing):
        self.setIcon(QIcon())
        self.setText("Pause" if playing else "Play")


class PlaybackStepButton(QPushButton):
    def __init__(self, parent=None):
        super().__init__(">>", parent)
        self.setFixedWidth(44)
        self.setMinimumHeight(32)
        self.setToolTip("Next animation frame")


class PlaybackSpeedSpinBox(QDoubleSpinBox):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setRange(0.05, 8.0)
        self.setSingleStep(0.25)
        self.setValue(DEFAULT_ANIMATION_SPEED)
        self.setFixedWidth(112)
        self.setMinimumHeight(32)


class PlaybackAudioControl(QWidget):
    """Compact mute toggle + 0..100% volume slider (starts at 50% natively)."""

    volumeChanged = Signal(int)
    mutedChanged = Signal(bool)
    audioChanged = Signal(float, bool)

    def __init__(self, parent: QWidget | None = None, *, slider_width: int = 72) -> None:
        super().__init__(parent)
        self._state = studio_audio_state()
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)
        layout = QHBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(4)
        layout.setSizeConstraint(QLayout.SizeConstraint.SetFixedSize)

        self.mute_button = QPushButton(self)
        self.mute_button.setCheckable(True)
        self.mute_button.setFixedSize(28, 32)
        self.mute_button.setIconSize(QSize(18, 18))
        self.mute_button.setStyleSheet("QPushButton { padding: 0px; }")
        self.mute_button.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.mute_button.setAccessibleName("Mute audio")

        self.volume_slider = QSlider(Qt.Orientation.Horizontal, self)
        self.volume_slider.setRange(0, 100)
        self.volume_slider.setSingleStep(5)
        self.volume_slider.setPageStep(10)
        self.volume_slider.setFixedWidth(slider_width)
        self.volume_slider.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)
        self.volume_slider.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.volume_slider.setToolTip("Audio preview volume (0–100%)")
        self.volume_slider.setAccessibleName("Audio volume")

        self.volume_label = QLabel(self)
        self.volume_label.setFixedWidth(34)
        self.volume_label.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)
        self.volume_label.setAlignment(Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)

        layout.addWidget(self.mute_button)
        layout.addWidget(self.volume_slider)
        layout.addWidget(self.volume_label)

        self.mute_button.toggled.connect(self._state.set_muted)
        self.volume_slider.valueChanged.connect(self._state.set_volume)
        self._state.bind(self, self._on_state_changed)

        self._sync_from_state()

    def _on_state_changed(self, volume: int, muted: bool, gain: float) -> None:
        self._sync_from_state()
        self.volumeChanged.emit(volume)
        self.mutedChanged.emit(muted)
        self.audioChanged.emit(gain, muted)

    def detach(self) -> None:
        self._state.unbind(self)

    def volume(self) -> int:
        return self._state.volume

    def set_volume(self, percent: int) -> None:
        self._state.set_volume(percent)

    def is_muted(self) -> bool:
        return self._state.muted

    def set_muted(self, muted: bool) -> None:
        self._state.set_muted(muted)

    def effective_gain(self) -> float:
        return self._state.effective_gain()

    def _sync_from_state(self, *_args) -> None:
        muted = self._state.muted
        vol = self._state.volume
        with QSignalBlocker(self.mute_button):
            self.mute_button.setChecked(muted)
        with QSignalBlocker(self.volume_slider):
            self.volume_slider.setValue(vol)
        self.mute_button.setIcon(themed_audio_icon(self.mute_button, muted))
        self.mute_button.setToolTip(
            "Audio muted: click to unmute" if muted else "Mute preview audio"
        )
        self.volume_label.setText("Mute" if muted else f"{vol}%")
