"""Status Icon rendering for the 3D preview: SVG/PNG icons and HUD stack badges."""

from __future__ import annotations

from functools import lru_cache

from PySide6.QtCore import QRectF, Qt
from PySide6.QtGui import QColor, QImage, QPainter, QPixmap

# Same 3x5 digits as the game HUD (bit 2 is the left pixel).
_DIGITS = (
    (7, 5, 5, 5, 7), (2, 6, 2, 2, 7), (7, 1, 7, 4, 7),
    (7, 1, 7, 1, 7), (5, 5, 7, 1, 1), (7, 4, 7, 1, 7),
    (7, 4, 7, 5, 7), (7, 1, 1, 1, 1), (7, 5, 7, 5, 7),
    (7, 5, 7, 1, 7),
)


@lru_cache(maxsize=128)
def status_icon_pixmap(path: str, size: int) -> QPixmap:
    """One Status Icon at ``size`` pixels; an empty pixmap when unreadable."""

    size = max(1, int(size))
    try:
        if path.casefold().endswith(".svg"):
            from PySide6.QtSvg import QSvgRenderer
            renderer = QSvgRenderer(path)
            if not renderer.isValid():
                return QPixmap()
            image = QImage(size, size, QImage.Format.Format_ARGB32_Premultiplied)
            image.fill(Qt.GlobalColor.transparent)
            painter = QPainter(image)
            painter.setRenderHint(QPainter.RenderHint.Antialiasing)
            renderer.render(painter, QRectF(0, 0, size, size))
            painter.end()
            return QPixmap.fromImage(image)
        pixmap = QPixmap(path)
        if pixmap.isNull():
            return pixmap
        return pixmap.scaled(
            size, size, Qt.AspectRatioMode.KeepAspectRatio,
            Qt.TransformationMode.SmoothTransformation)
    except (OSError, ValueError, RuntimeError):
        return QPixmap()


def draw_status_badge(
        painter: QPainter, rect: QRectF, value: int) -> None:
    """Stack count in the bottom-right corner, dark outline first like the game."""

    value = max(1, min(int(value), 99))
    digits = (value // 10, value % 10) if value >= 10 else (value,)
    unit = max(1, int(rect.width()) // 16)
    width = len(digits) * 3 * unit + (len(digits) - 1) * unit
    x0 = rect.right() - width - unit
    y0 = rect.bottom() - 5 * unit - unit
    painter.save()
    painter.setRenderHint(QPainter.RenderHint.Antialiasing, False)
    painter.setPen(Qt.PenStyle.NoPen)
    for pass_index, color in enumerate(
            (QColor(0, 0, 0, 210), QColor(255, 255, 153, 235))):
        painter.setBrush(color)
        for digit_index, digit in enumerate(digits):
            for row in range(5):
                for column in range(3):
                    if not (_DIGITS[digit][row] & (4 >> column)):
                        continue
                    px = x0 + (digit_index * 4 + column) * unit
                    py = y0 + row * unit
                    if pass_index == 0:
                        painter.drawRect(QRectF(
                            px - 1, py - 1, unit + 2, unit + 2))
                    else:
                        painter.drawRect(QRectF(px, py, unit, unit))
    painter.restore()
