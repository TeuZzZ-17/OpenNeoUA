"""Visible resource cards rendered by the shared map preview pipeline."""

from collections import OrderedDict

from PySide6.QtCore import QObject, QRunnable, QThreadPool, QTimer, Signal
from PySide6.QtGui import QIcon, QPixmap
from PySide6.QtWidgets import QListWidget

from map_editor.render.sector_sprite import rasterize_sprite, sprite_input
from .viewport import PreviewLibrary

# Largest card image side in device pixels: big zoomed cards render at their real size.
PREVIEW_MAX_PIXELS = 1024
# Cached card images are bounded by memory as well as by count (RGBA bytes).
CACHE_BYTES = 256 * 1024 * 1024


class _Result(QObject):
    ready = Signal(object, object)


class _RasterTask(QRunnable):
    def __init__(self, key, data, tables, scale, result):
        super().__init__()
        self.key, self.data, self.tables = key, data, tables
        self.scale, self.result = scale, result

    def run(self):
        try:
            sprite = rasterize_sprite(self.data, self.tables, self.scale)
            image = sprite.image if sprite else None
        except Exception:
            image = None
        self.result.ready.emit(self.key, image)


class CardPreviews(QObject):
    """Bound work to visible cards and retain a small image cache while browsing."""
    ready = Signal(object, object)

    def __init__(self, viewport, parent=None):
        super().__init__(parent)
        self.viewport = viewport
        self.library = None
        self.cache = OrderedDict()
        self.pending = OrderedDict()
        self.generation = 0
        self.busy = False
        self.active = None
        self.rendered = 0
        self.pool = QThreadPool(self)
        self.pool.setMaxThreadCount(1)
        self.result = _Result(self)
        self.result.ready.connect(self._complete)
        self.timer = QTimer(self)
        self.timer.setInterval(20)
        self.timer.timeout.connect(self._next)

    def reset(self, library):
        self.library = library
        self.generation += 1
        self.pending.clear()
        self.cache.clear()

    def request(self, requests):
        # Scrolling replaces queued work; it never renders the whole model table.
        self.pending.clear()
        for key, kind, number, state, size in requests:
            if key in self.cache:
                icon = self.cache.pop(key)
                self.cache[key] = icon
                self.ready.emit(key, icon)
            elif key != self.active:
                self.pending[key] = (kind, number, state, size)
        if self.pending:
            self.timer.start()

    def _next(self):
        if self.busy:
            return
        if not self.pending or self.library is None:
            self.timer.stop()
            return
        key, (kind, number, state, size) = self.pending.popitem(last=False)
        library = PreviewLibrary(self.library, state, number if kind == "model" else None)
        self.busy = True
        self.active = key
        self.rendered += 1
        building = number if kind == "building" else None
        typ = 0 if kind in ("model", "building") else number
        try:
            sprite = self.viewport.render_icon(library, typ, 1, building_id=building, max_dimension=size)
            if sprite is not None:
                self._complete(key, sprite.image)
                return
            mesh = library.building_preview(building) if building is not None else library.mesh(typ)
            if not mesh.faces:
                self._complete(key, None)
                return
            extent = max(1, *(mesh.bounds[i + 3] - mesh.bounds[i] for i in range(3)))
            scale = min(.13 * size / 112, .8 * size / extent)
            data = sprite_input(library, mesh, -45, 35.264, scale, fit=True)
            self.pool.start(_RasterTask(key, data, library.tables, scale, self.result))
        except (OSError, ValueError, IndexError, RuntimeError):
            self._complete(key, None)

    def _complete(self, key, image):
        self.busy = False
        self.active = None
        if key[0] != self.generation:
            return
        icon = QIcon(QPixmap.fromImage(image)) if image is not None else QIcon()
        self.cache[key] = icon
        size = key[-1] if isinstance(key[-1], int) else 256
        # Keys carry the requested side; trim oldest cards past the count or memory budget.
        limit = max(16, min(256, CACHE_BYTES // max(1, size * size * 4)))
        while len(self.cache) > limit:
            self.cache.popitem(last=False)
        self.ready.emit(key, icon)

    def stop(self):
        self.timer.stop()
        self.pending.clear()
        self.pool.waitForDone()


def visible_items(view):
    """Find only items intersecting the visible list viewport (list or tile grid)."""
    if not view.isVisible():
        return []
    rect = view.viewport().rect()
    items = []
    # Walk visual (possibly sorted) rows so the bottom early-exit never cuts off sorted lists.
    for row in range(view.count()):
        item = QListWidget.item(view, row)
        if item is None or item.isHidden():
            continue
        item_rect = view.visualItemRect(item)
        if item_rect.top() > rect.bottom():
            break
        if item_rect.intersects(rect):
            items.append(item)
    return items
