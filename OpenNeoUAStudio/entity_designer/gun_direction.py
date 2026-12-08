"""Eight-step turret direction slider shared by the Entity Designer and the Sector Editor."""

from __future__ import annotations

import math

from PySide6.QtCore import QSignalBlocker, Qt, Signal
from PySide6.QtWidgets import QHBoxLayout, QLineEdit, QSlider, QWidget

# Ordered around the XZ plane from +Z toward +X. Diagonals intentionally keep
# the vanilla script form (1/1) rather than storing normalized decimals; the
# runtime normalizes gun_dir when it builds the gun basis.
GUN_DIRECTION_SEQUENCE = (
    (0.0, 1.0),
    (1.0, 1.0),
    (1.0, 0.0),
    (1.0, -1.0),
    (0.0, -1.0),
    (-1.0, -1.0),
    (-1.0, 0.0),
    (-1.0, 1.0),
)


GUN_DIRECTION_LABELS = (
    "0 deg (+Z)",
    "45 deg (+X +Z)",
    "90 deg (+X)",
    "135 deg (+X -Z)",
    "180 deg (-Z)",
    "225 deg (-X -Z)",
    "270 deg (-X)",
    "315 deg (-X +Z)",
)


def gun_direction_index(dir_x: float, dir_z: float) -> int | None:
    """Return the nearest ordered 45-degree XZ direction."""

    x = float(dir_x)
    z = float(dir_z)
    if not (math.isfinite(x) and math.isfinite(z)) or math.hypot(x, z) <= 1e-9:
        return None
    angle = math.atan2(x, z) % (2.0 * math.pi)
    return int(math.floor(angle / (math.pi / 4.0) + 0.5)) % 8


class GunDirectionSlider(QWidget):
    """Slider through the eight X/Z directions plus a read-out of the current one.

    ``pressed``/``released`` bracket one drag (one undo step); ``changed`` carries
    the picked X/Z pair. ``set_direction`` only shows a value and never emits.
    """

    pressed = Signal()
    changed = Signal(float, float)
    released = Signal()

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self._custom = False
        layout = QHBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(6)
        self.slider = QSlider(Qt.Orientation.Horizontal)
        self.slider.setRange(0, len(GUN_DIRECTION_SEQUENCE) - 1)
        self.slider.setSingleStep(1)
        self.slider.setPageStep(1)
        self.slider.setTickInterval(1)
        self.slider.setTickPosition(QSlider.TickPosition.TicksBelow)
        self.slider.setToolTip(
            "Rotate the direction through adjacent X/Z steps: +Z, +X/+Z, +X, "
            "+X/-Z, -Z, -X/-Z, -X, -X/+Z. The 3D view updates live.")
        self.slider.sliderPressed.connect(self._on_pressed)
        self.slider.valueChanged.connect(self._on_value_changed)
        self.slider.sliderReleased.connect(self.released)
        layout.addWidget(self.slider, 1)
        # Read-only box shaped like the spin boxes beside it; empty with no direction.
        self.value_label = QLineEdit("")
        self.value_label.setReadOnly(True)
        self.value_label.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.value_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.value_label.setMinimumWidth(108)
        layout.addWidget(self.value_label)

    def value(self) -> int:
        return self.slider.value()

    def text(self) -> str:
        return self.value_label.text()

    def set_direction(self, x: float, z: float, y: float = 0.0) -> None:
        """Show ``(x, z)``; a direction between steps reads Custom, a null one Unset."""

        index = gun_direction_index(x, z)
        self._custom = index is None
        with QSignalBlocker(self.slider):
            self.slider.setValue(0 if index is None else index)
        if index is not None:
            self.value_label.setText(GUN_DIRECTION_LABELS[index])
        else:
            self.value_label.setText("Custom" if any((x, y, z)) else "Unset")

    def clear(self) -> None:
        self._custom = False
        with QSignalBlocker(self.slider):
            self.slider.setValue(0)
        self.value_label.clear()

    def _on_pressed(self) -> None:
        self.pressed.emit()
        if self._custom:
            # A custom direction has no slider step yet: grabbing the handle
            # snaps it to the step the slider shows.
            self._on_value_changed(self.slider.value())

    def _on_value_changed(self, index: int) -> None:
        index = max(0, min(len(GUN_DIRECTION_SEQUENCE) - 1, int(index)))
        self._custom = False
        self.value_label.setText(GUN_DIRECTION_LABELS[index])
        self.changed.emit(*GUN_DIRECTION_SEQUENCE[index])
