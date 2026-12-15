"""Status Icon rendering for the 3D preview: SVG/PNG icons and HUD stack badges."""

from __future__ import annotations

from functools import lru_cache
from pathlib import Path

from PySide6.QtCore import QRectF, Qt
from PySide6.QtGui import QColor, QImage, QPainter, QPixmap, qAlpha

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
            # Same as the game: the drawing keeps its proportions, centred in the slot.
            natural = renderer.defaultSize()
            scale = size / max(1, natural.width(), natural.height())
            w, h = natural.width() * scale, natural.height() * scale
            renderer.render(painter, QRectF((size - w) / 2, (size - h) / 2, w, h))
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


def type_icon_file_image(path: str, width: int = 20, height: int = 16) -> QImage:
    """A type_icon image file fitted into one unit icon cell, like the engine.

    The drawing keeps its proportions and is centred; yellow (255, 255, 0) is
    transparent, like on the font pages. An empty image when unreadable.
    """

    try:
        stat = Path(path).stat()
    except OSError:
        return QImage()
    return QImage(_type_icon_file_image(str(path), int(width), int(height),
                                        stat.st_mtime_ns, stat.st_size))


@lru_cache(maxsize=256)
def _type_icon_file_image(path: str, width: int, height: int, _mtime: int, _size: int) -> QImage:
    suffix = Path(path).suffix.casefold()
    try:
        if suffix == ".svg":
            from PySide6.QtSvg import QSvgRenderer
            renderer = QSvgRenderer(path)
            if not renderer.isValid():
                return QImage()
            natural = renderer.defaultSize()
            source_w = max(1, natural.width())
            source_h = max(1, natural.height())
            source = None
        elif suffix in (".ilbm", ".iff"):
            from studio.formats.images import parse_ilbm_file
            decoded = parse_ilbm_file(path)
            rgba = decoded.to_rgba_bytes(alpha_mode="opaque")
            if not rgba:
                return QImage()
            source = QImage(rgba, decoded.width, decoded.height, decoded.width * 4,
                            QImage.Format.Format_RGBA8888).copy()
        else:
            source = QImage(path)
        if source is not None:
            if source.isNull():
                return QImage()
            source = source.convertToFormat(QImage.Format.Format_ARGB32)
            key = QColor(255, 255, 0).rgb()
            for y in range(source.height()):
                for x in range(source.width()):
                    if source.pixel(x, y) | 0xff000000 == key and qAlpha(source.pixel(x, y)) >= 128:
                        source.setPixel(x, y, 0)
            source_w, source_h = source.width(), source.height()
        scale = min(width / source_w, height / source_h)
        w = max(1, round(source_w * scale))
        h = max(1, round(source_h * scale))
        target = QRectF((width - w) / 2, (height - h) / 2, w, h)
        image = QImage(width, height, QImage.Format.Format_ARGB32_Premultiplied)
        image.fill(Qt.GlobalColor.transparent)
        painter = QPainter(image)
        if source is None:
            renderer.render(painter, target)
        else:
            painter.drawImage(target, source)
        painter.end()
        return image
    except (OSError, ValueError, RuntimeError):
        return QImage()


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
