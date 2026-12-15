"""Original UA font glyphs, decoded once per selected installation."""
import math
from functools import lru_cache

import numpy as np
from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import QImage, QColor, QLinearGradient, QPainter, QPainterPath, QPen, QPolygonF

from .. import bootstrap
from ..core.resource_catalog import preview_image
from studio.formats.font_def import (
    glyph_key as _glyph_key, locate_font, locate_icon_file, locate_openua_sheet,
    looks_like_icon_path, normalize_icon_path, read_font,
)


MAP_BADGE_SIZE = 17.0 * 1.35


def game_icon(kind, owner=1, tight=True, grey=False, outlined=False, glyph_key=None, accent=None):
    if kind == 'player':
        return _player_symbol().copy()
    if kind == 'squad':
        return _squad_symbol(accent).copy()
    if kind == 'host':
        root = bootstrap.game_data_dir()
        if glyph_key and looks_like_icon_path(glyph_key):
            # type_icon naming an image file: the same 20x16 cell the engine draws.
            image = _file_icon(str(root), normalize_icon_path(glyph_key), tight, grey, outlined)
            if not image.isNull():
                return image
        elif glyph_key:
            try:
                code = _glyph_key(glyph_key.encode('utf-8'))
                image = _glyph(str(root), 'TYPE_NS', code, tight, grey, outlined)
                if image.isNull() and code > 255:
                    legacy = chr(code).encode('cp1252')
                    image = _glyph(str(root), 'TYPE_NS', legacy[0], tight, grey, outlined)
                if not image.isNull():
                    return image
            except (ValueError, UnicodeError):
                pass
        # Vanilla fallback when the placed vehicle has no authored type icon.
        return _glyph(str(root), 'MAPROBO', 24 + max(0,min(7,int(owner))), tight, grey, outlined)
    if kind == 'spawner':
        # OpenNeoUA spawners: the in-game spawner burst, redrawn in the vanilla map glyph style.
        return _spawner_symbol(tight, grey, outlined)
    if kind in ('power', 'gate', 'gem', 'item', 'gate_key', 'item_key', 'wave', 'wave_key'):
        font, code = 'MAPCUR64', dict(power=137, gate=147, gem=136, item=139,
                                     gate_key=138, item_key=139, wave=143, wave_key=143)[kind]
    else:
        font, code = 'TYPE_NS', {'radar': ord('U'), 'flak': ord('V')}[kind]
    root = bootstrap.game_data_dir()
    return _glyph(str(root), font, code, tight, grey, outlined)


@lru_cache(maxsize=1)
def _player_symbol():
    image = QImage(32,32,QImage.Format.Format_ARGB32_Premultiplied)
    image.fill(Qt.GlobalColor.transparent)
    painter = QPainter(image)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    painter.setPen(Qt.PenStyle.NoPen)
    painter.setBrush(Qt.GlobalColor.white)
    painter.drawEllipse(QRectF(11,3,10,10))
    painter.drawRoundedRect(QRectF(6,16,20,12),5,5)
    painter.end()
    return image


def _intense(color):
    """Same hue as the faction circle, at full saturation and brightness."""
    hue, _, _, _ = QColor(color).getHsvF()
    return (QColor.fromHsvF(hue, 1.0, 1.0) if hue >= 0 else QColor(255, 255, 255)).getRgb()[:3]


@lru_cache(maxsize=16)
def _squad_symbol(accent=None):
    # Drawn in code, not taken from the game font: a dark triangle pointing down, with a dot
    # that is light by default or an intense faction colour when ``accent`` (r, g, b) is given.
    image = QImage(32, 32, QImage.Format.Format_ARGB32_Premultiplied)
    image.fill(Qt.GlobalColor.transparent)
    painter = QPainter(image)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    painter.setPen(Qt.PenStyle.NoPen)
    painter.setBrush(QColor(28, 28, 28))
    painter.drawPolygon(QPolygonF([QPointF(2.5, 4), QPointF(29.5, 4), QPointF(16, 28)]))
    painter.setBrush(QColor(*accent) if accent else QColor(240, 240, 240))
    painter.drawEllipse(QPointF(16, 11.7), 3, 3)
    painter.end()
    return image


@lru_cache(maxsize=8)
def _spawner_symbol(tight, grey, outlined):
    """Spawner burst (core plus eight pods) drawn like the vanilla map glyphs: a white-to-grey
    metal fill with an even dark rim and no drop shadow, at the size of the power glyph."""
    size = 40
    image = QImage(size, size, QImage.Format.Format_RGBA8888)
    image.fill(Qt.GlobalColor.transparent)
    c = size/2
    shape = QPainterPath()
    shape.setFillRule(Qt.FillRule.WindingFill)
    shape.addEllipse(QPointF(c, c), 8.0, 8.0)
    for step in range(8):
        angle = step*math.pi/4
        dx, dy = math.cos(angle), math.sin(angle)
        radius = 2.8 if step % 2 else 3.4
        distance = 13.5 if step % 2 else 15.0
        shape.addEllipse(QPointF(c + dx*distance, c + dy*distance), radius, radius)
        spoke = QPainterPath()
        # Tapered spoke from the core edge to the pod: half widths 1.6 at the base, 1.2 at the tip.
        spoke.moveTo(c + dx*6 - dy*1.6, c + dy*6 + dx*1.6)
        spoke.lineTo(c + dx*distance - dy*1.2, c + dy*distance + dx*1.2)
        spoke.lineTo(c + dx*distance + dy*1.2, c + dy*distance - dx*1.2)
        spoke.lineTo(c + dx*6 + dy*1.6, c + dy*6 - dx*1.6)
        spoke.closeSubpath()
        shape.addPath(spoke)
    shape = shape.simplified()
    fill = QLinearGradient(0, c - 17, 0, c + 17)
    fill.setColorAt(0.0, QColor(255, 255, 255))
    fill.setColorAt(0.55, QColor(196, 198, 202))
    fill.setColorAt(1.0, QColor(118, 120, 126))
    painter = QPainter(image)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    rim = QColor(16, 16, 18)
    painter.strokePath(shape, QPen(rim, 2.6, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap,
                                   Qt.PenJoinStyle.RoundJoin))
    painter.fillPath(shape, fill)
    # Dark core ring, like the inner detail lines of the original glyphs.
    painter.setPen(QPen(rim, 2.2))
    painter.setBrush(Qt.BrushStyle.NoBrush)
    painter.drawEllipse(QPointF(c, c), 4.0, 4.0)
    painter.end()
    return _finish(image, tight, grey, outlined)


@lru_cache(maxsize=64)
def _file_icon(root, path, tight, grey, outlined):
    from studio.rendering.status_icons import type_icon_file_image
    found = locate_icon_file(root, path)
    if found is None:
        return QImage()
    image = type_icon_file_image(str(found))
    if image.isNull():
        return image
    return _finish(image.convertToFormat(QImage.Format.Format_RGBA8888), tight, grey, outlined)


@lru_cache(maxsize=48)
def _glyph(root, font, code, tight, grey, outlined):
    definition = entry = image_path = None
    if font == 'TYPE_NS':
        # OpenNeoUA icons (Graphics/UnitIcons) replace the same keys of TYPE_NS.
        extra_path, extra_image = locate_openua_sheet(root)
        if extra_path is not None and extra_image is not None:
            extra = read_font(extra_path)
            if extra.glyph(code) is not None:
                definition, entry, image_path = extra, extra.glyph(code), extra_image
    if entry is None:
        path, image_path = locate_font(root, font)
        if path is None or image_path is None:
            return QImage()
        definition = read_font(path)
        entry = definition.glyph(code)
        if entry is None:
            return QImage()
    image = preview_image(image_path).convertToFormat(QImage.Format.Format_RGBA8888)
    glyph = image.copy(entry.x, entry.y, entry.width, definition.height)
    rgba = np.frombuffer(glyph.bits(), np.uint8).reshape(glyph.height(), glyph.bytesPerLine())[:, :glyph.width()*4].reshape(glyph.height(), glyph.width(), 4)
    rgba[(rgba[:, :, :3] == (255,255,0)).all(axis=2), 3] = 0
    if font == 'MAPCUR64':
        # Every MAPCUR64 tile carries the atlas's blue separator on its right edge. Drawn on
        # the map it showed up as a stray blue line beside key sectors, so exclude it
        # before finding the visible bounds of the real symbol.
        separator = (rgba[:, -1, :3] == (0, 52, 255)).all(axis=1)
        rgba[separator, -1, 3] = 0
    return _finish(glyph, tight, grey, outlined)


def _finish(glyph, tight, grey, outlined):
    """Shared grey / outline / tight-crop pass for every original-style icon."""
    rgba = np.frombuffer(glyph.bits(), np.uint8).reshape(glyph.height(), glyph.bytesPerLine())[:, :glyph.width()*4].reshape(glyph.height(), glyph.width(), 4)
    if grey:
        luma = np.rint(rgba[:, :, :3] @ np.array((.299, .587, .114))).astype(np.uint8)
        rgba[:, :, :3] = luma[:, :, None]
    if outlined:
        # Outline only visible glyph pixels, leaving the icon and its transparent gaps intact.
        mask = rgba[:, :, 3] > 0
        padded = np.pad(mask, 1)
        expanded = np.zeros_like(mask)
        for dy in range(3):
            for dx in range(3):
                expanded |= padded[dy:dy + mask.shape[0], dx:dx + mask.shape[1]]
        rgba[expanded & ~mask] = (255, 255, 255, 255)
    if tight:
        yy, xx = np.where(rgba[:, :, 3] > 0)
        if len(xx):
            glyph = glyph.copy(int(xx.min()), int(yy.min()), int(xx.max()-xx.min()+1), int(yy.max()-yy.min()+1))
    return glyph


def draw_game_badge(painter, center, size, kind, color, moment, owner=1, glyph_key=None):
    grey = kind not in ('host', 'squad') and color.red() == color.green() == color.blue()
    image = game_icon(kind, owner, grey=grey, glyph_key=glyph_key,
                      accent=_intense(color) if kind == 'squad' else None)
    if image.isNull():
        return False
    size *= .75
    painter.save()
    pulse = .85 + .15*math.sin(moment*3.2)
    glow = QColor(color); glow.setAlpha(int(65 + 35*pulse))
    painter.setPen(QColor(color)); painter.setBrush(glow)
    painter.drawEllipse(center, size*.75, size*.75)
    # Faction colour belongs to the circle; original icon pixels stay opaque.
    painter.setOpacity(1.0)
    factor = size/max(image.width(), image.height())
    w, h = image.width()*factor, image.height()*factor
    painter.drawImage(QRectF(center.x()-w/2, center.y()-h/2, w, h), image)
    painter.restore()
    return True
