"""Briefing framing with installed backgrounds and the shared UA renderer."""

import math
import re
import time
from contextlib import ExitStack
from pathlib import Path
from functools import lru_cache

from .script_model import briefing_xyz_data_lines
from studio.rendering.playback import DEFAULT_ANIMATION_SPEED

from PySide6.QtCore import QPointF, QRectF, QSize, Qt, QSignalBlocker, QTimer
from PySide6.QtGui import QColor, QFontMetrics, QImage, QPainter, QPixmap
from PySide6.QtWidgets import (
    QCheckBox, QComboBox, QFileDialog, QGridLayout, QGroupBox, QLabel, QPushButton,
    QSizePolicy, QSlider, QSpinBox, QDoubleSpinBox, QHBoxLayout, QVBoxLayout, QWidget,
)

from map_editor import bootstrap
from map_editor.core.game_installation import IMAGE_SUFFIXES, save_remembered
from map_editor.core.resource_catalog import preview_image
from studio.ui.browsers import game_files


# The engine frames the briefing model at a camera distance of 7 * radius, so the
# on-screen size follows 1 / radius. briefing_size = REFERENCE / radius makes a
# larger number mean a larger model (keep equal to TVhclProto::BRIEFING_SIZE_REFERENCE).
BRIEFING_SIZE_REFERENCE = 4000.0
BRIEFING_SIZE_MIN = 1
BRIEFING_SIZE_MAX = 10000
_SIZE_SLIDER_STEPS = 10000
_STEP_SLIDER_MAX = 600
_STEP_SLIDER_DEFAULT = 200  # 1.0 model unit per arrow press


class _OneLineLabel(QLabel):
    """Label that always stays on a single line.

    A long text first shrinks the font (down to a readable minimum) and only then is
    cut in the middle, so the panel keeps the same height for every path.
    """

    _MAX_POINTS = 8.0
    _MIN_POINTS = 6.0

    def __init__(self):
        super().__init__()
        self._full_text = ""
        self.setWordWrap(False)
        self.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Preferred)

    def setText(self, text):
        self._full_text = text
        self.setToolTip(text)
        self._fit()

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self._fit()

    def _fit(self):
        font = self.font()
        points = self._MAX_POINTS
        while True:
            font.setPointSizeF(points)
            metrics = QFontMetrics(font)
            if metrics.horizontalAdvance(self._full_text) <= self.width() or points <= self._MIN_POINTS:
                break
            points -= 0.5
        self.setFont(font)
        super().setText(metrics.elidedText(self._full_text, Qt.TextElideMode.ElideMiddle, max(1, self.width())))


def radius_to_briefing_size(radius):
    """Closest valid integer size for a framing radius."""
    return max(BRIEFING_SIZE_MIN, min(BRIEFING_SIZE_MAX, round(BRIEFING_SIZE_REFERENCE / max(radius, 1e-6))))


def briefing_size_to_slider(size):
    ratio = math.log10(max(BRIEFING_SIZE_MIN, size)) / math.log10(BRIEFING_SIZE_MAX)
    return round(max(0.0, min(1.0, ratio)) * _SIZE_SLIDER_STEPS)


def slider_to_briefing_size(value):
    ratio = max(0.0, min(1.0, value / _SIZE_SLIDER_STEPS))
    return max(BRIEFING_SIZE_MIN, min(BRIEFING_SIZE_MAX, round(10 ** (ratio * math.log10(BRIEFING_SIZE_MAX)))))


def briefing_layout(install):
    """Read the engine's rectangle when its source accompanies the game."""
    rectangle = (-0.98750001, 0.34999999, -0.003125, 0.85416669)
    path = bootstrap.find_ci(install.data, "src/game/yw_funcs.cpp", "src/yw_funcs.cpp")
    if path is not None and path.is_file():
        return _source_layout(path, path.stat().st_mtime_ns)
    return rectangle


@lru_cache(maxsize=4)
def _source_layout(path, mtime):
    rectangle = (-0.98750001, 0.34999999, -0.003125, 0.85416669)
    text = path.read_text(encoding="utf-8", errors="replace")
    match = re.search(r"ViewingObjectRect\s*=\s*Common::FRect\(([^)]+)\)", text)
    if match:
        values = tuple(float(value.strip()) for value in match[1].split(","))
        if len(values) == 4 and all(math.isfinite(value) for value in values):
            rectangle = values
    return rectangle

def find_background(install, mode):
    manual = install.preview_backgrounds.get(mode)
    if manual is not None and manual.is_file():
        return manual
    stem = "brief" if mode == "brief" else "debrief"
    preferred = bootstrap.find_ci(install.folder("levels"), "Bg")
    if preferred is not None and preferred.is_dir():
        found = next((path for path in preferred.iterdir() if path.is_file() and
                      path.stem.casefold() == stem and path.suffix.casefold() in IMAGE_SUFFIXES), None)
        if found is not None:
            return found
    return _search_background(str(install.data), tuple(sorted((k, str(v)) for k, v in install.folders.items())), stem)


@lru_cache(maxsize=16)
def _search_background(data, folders, stem):
    from map_editor.core.game_installation import GameInstallation
    install = GameInstallation(Path(data), {key: Path(value) for key, value in folders})
    candidates = [path for path in game_files(install, IMAGE_SUFFIXES) if path.stem.casefold() == stem]
    return candidates[0] if candidates else None


from studio.rendering.gpu import AcceleratedWidget


class BriefingPreview(AcceleratedWidget):
    def __init__(self, editor):
        super().__init__(editor)
        self.editor = editor
        from .editor import CollisionViewport

        class PreviewRenderer(CollisionViewport):
            def _camera_vertex(renderer, point, camera=None):
                angle = math.radians(self.angle)
                pitch = math.radians(10.0)
                x, y, z = point
                rx = x * math.cos(angle) + z * math.sin(angle)
                rz = -x * math.sin(angle) + z * math.cos(angle)
                ry = y * math.cos(pitch) - rz * math.sin(pitch)
                rz = y * math.sin(pitch) + rz * math.cos(pitch)
                distance = self.radius * 7.0
                left, top, right, bottom = self.rectangle
                offset = self.editor.project
                ox = offset.briefing_x if offset.briefing_xyz_enabled else 0.0
                oy = offset.briefing_y if offset.briefing_xyz_enabled else 0.0
                oz = offset.briefing_z if offset.briefing_xyz_enabled else 0.0
                # Keep the projected position independent of the size camera distance.
                base_radius = self.base_radius
                position_scale = self.radius / max(.001, base_radius)
                return (rx + (left + right) * .5 * distance + ox * position_scale,
                        -ry - (top + bottom) * .5 * distance - oy * position_scale,
                        4.0 - (rz + distance + oz * position_scale))

            def _project(renderer, camera_point, target=None, camera=None):
                point = super()._project(camera_point, target, camera)
                rect = target or QRectF(renderer.rect())
                u = (point.x() - rect.left()) / max(1e-9, rect.width())
                v = (point.y() - rect.top()) / max(1e-9, rect.height())
                crop = self._active_crop_uv
                if crop is not None:
                    u0, v0, u1, v1 = crop
                    u = (u - u0) / max(1e-9, u1 - u0)
                    v = (v - v0) / max(1e-9, v1 - v0)
                dest = self._active_dest_rect if self._active_dest_rect is not None else rect
                return QPointF(
                    dest.left() + u * dest.width(),
                    dest.top() + v * dest.height(),
                )

            def _indexed_view_cache_signature(renderer, width, height, camera):
                return super()._indexed_view_cache_signature(width, height, camera) + (
                    self.angle, self.radius, self.rectangle, self._active_crop_uv,
                    (self._active_dest_rect.x(), self._active_dest_rect.y(),
                     self._active_dest_rect.width(), self._active_dest_rect.height())
                    if self._active_dest_rect is not None else None,
                    self.editor.project.briefing_xyz_enabled,
                    self.editor.project.briefing_x, self.editor.project.briefing_y, self.editor.project.briefing_z,
                )

        self.renderer = PreviewRenderer(self)
        self.renderer.hide()
        self.renderer.set_cockpit_preview_active(True)
        self.renderer.set_ground_alignment(False, False, 0)
        self.angle = 0.0
        self.radius = self.base_radius = 25.0
        self.rectangle = (-0.98750001, 0.34999999, -0.003125, 0.85416669)
        self._active_crop_uv: tuple[float, float, float, float] | None = None
        self._active_dest_rect: QRectF | None = None
        self._paused = False
        self.background = QImage()
        self._family_key = None
        self._background_key = None
        self._last_frame = time.monotonic()
        self.error = ""
        self._asked_modes = set()
        self.timer = QTimer(self)
        self.timer.setInterval(40)
        self.timer.timeout.connect(self._tick)

    def set_paused(self, paused: bool) -> None:
        self._paused = bool(paused)
        if self._paused:
            self.timer.stop()
        else:
            self._last_frame = time.monotonic()
            if self.isVisible():
                self.timer.start()
        self.update()

    def showEvent(self, event):
        super().showEvent(event)
        self._last_frame = time.monotonic()
        if not self._paused:
            self.timer.start()
        self.refresh()
        QTimer.singleShot(0, self._request_missing_background)

    def _request_missing_background(self):
        install = bootstrap.installation()
        mode = self.editor.briefing_tab.mode.currentData()
        if install is not None and mode not in self._asked_modes and find_background(install, mode) is None:
            self._asked_modes.add(mode)
            self.editor.briefing_tab.choose_background()

    def hideEvent(self, event):
        self.timer.stop()
        super().hideEvent(event)

    def _tick(self):
        now = time.monotonic()
        elapsed = now - self._last_frame
        self.angle = (self.angle + elapsed * 200.0) % 360.0
        self._last_frame = now
        if self.renderer.has_animation:
            self.renderer.seek_animation(self.renderer._anim_clock_ms + elapsed * 1000.0 * DEFAULT_ANIMATION_SPEED)
        self.update()

    def refresh(self):
        install = bootstrap.installation()
        project = self.editor.project
        building = project.target_category == "building"
        self.base_radius = (3600.0 / 7.0 if building else
                            project.legacy.radius if project.legacy is not None else 25.0)
        reference = self.base_radius * 100.0 if building else BRIEFING_SIZE_REFERENCE
        self.radius = reference / project.briefing_size if (
            project.briefing_size_enabled and project.briefing_size > 0) else self.base_radius
        self.radius = max(.001, self.radius)
        family_key = id(self.editor.family), self.editor._current_owner
        if family_key != self._family_key:
            self._family_key = family_key
            if self.editor.family is None:
                self.renderer.clear()
            else:
                self.renderer.load_family(self.editor.family,
                    {self.editor._current_owner} if self.editor._current_owner else None,
                    primary_owner=self.editor._current_owner)
        structure = self.editor.viewport._building_structure if building else (None, ())
        self.renderer.set_building_structure(*structure)
        # The briefing uses script-local positions without the ground preview offset.
        mounts = ()
        if (building or self.editor.family is not None) and project.gun_points_enabled:
            mounts = tuple((point.gun_type, point.position, point.direction)
                           for point in project.gun_points)
        self.editor._set_mounted_flak_preview(self.renderer, mounts)
        self.renderer.set_mounted_flak_visible(bool(mounts))
        self.renderer.set_model_preview_scale(project.model_scale_x, project.model_scale_y, project.model_scale_z)
        if install is not None:
            self.rectangle = briefing_layout(install)
            mode = self.editor.briefing_tab.mode.currentData()
            path = find_background(install, mode)
            key = path, path.stat().st_mtime_ns if path is not None else None
            if key != self._background_key:
                self._background_key = key
                self.background = preview_image(path) if path is not None else QImage()
            self.editor.briefing_tab.background_label.setText(str(path) if path else "Background missing — choose its file below.")
        self.update()

    def _briefing_box_uv(self, *, pad_frac: float = 0.08) -> tuple[float, float, float, float]:
        """Normalized ``(u0, v0, u1, v1)`` crop of the briefing model box inside ``[0, 1]``."""
        left, top, right, bottom = self.rectangle
        u0 = (min(left, right) + 1.0) * 0.5
        u1 = (max(left, right) + 1.0) * 0.5
        v0 = (min(top, bottom) + 1.0) * 0.5
        v1 = (max(top, bottom) + 1.0) * 0.5
        pu = max(0.01, (u1 - u0) * pad_frac)
        pv = max(0.01, (v1 - v0) * pad_frac)
        return (
            max(0.0, u0 - pu),
            max(0.0, v0 - pv),
            min(1.0, u1 + pu),
            min(1.0, v1 + pv),
        )

    def render_briefing_snapshot(self, width: int = 960, *, crop_box: bool = True) -> QPixmap:
        """Capture a sharp, accurate snapshot of the briefing (optionally cropped to the model box)."""
        aspect = self.editor.briefing_tab.aspect.currentData() or (4.0 / 3.0)
        crop = self._briefing_box_uv(pad_frac=0.10) if crop_box else None
        if crop is not None:
            u0, v0, u1, v1 = crop
            out_aspect = ((u1 - u0) / max(1e-6, v1 - v0)) * aspect
        else:
            out_aspect = aspect
        snap_w = max(16, int(width))
        snap_h = max(16, int(round(snap_w / max(1e-6, out_aspect))))
        canvas = QImage(snap_w, snap_h, QImage.Format.Format_ARGB32_Premultiplied)
        canvas.fill(QColor("#171c20"))
        painter = QPainter(canvas)
        target = QRectF(0.0, 0.0, float(snap_w), float(snap_h))
        if not self.background.isNull():
            if crop is not None:
                bw, bh = self.background.width(), self.background.height()
                bg_src = QRectF(u0 * bw, v0 * bh, (u1 - u0) * bw, (v1 - v0) * bh)
                painter.drawImage(target, self.background, bg_src)
            else:
                painter.drawImage(target, self.background)
        if self.renderer.has_model and self.editor.project.target_category != "weapon":
            prev_crop = self._active_crop_uv
            prev_dest = self._active_dest_rect
            prev_fast = getattr(self.renderer, "_fast_depth_sort", False)
            self._active_crop_uv = crop
            self._active_dest_rect = None
            self.renderer._fast_depth_sort = False
            try:
                self.renderer.set_cockpit_runtime_aspect(aspect)
                image = self.renderer.render_snapshot(QSize(snap_w, snap_h), None)
                if not image.isNull():
                    painter.drawImage(target, image)
                self.error = self.renderer.building_texture_warning
            finally:
                self._active_crop_uv = prev_crop
                self._active_dest_rect = prev_dest
                self.renderer._fast_depth_sort = prev_fast
        painter.end()
        return QPixmap.fromImage(canvas)

    def _paint_viewport(self, painter):
        self.error = ""
        painter.fillRect(self.rect(), QColor("#171c20"))
        aspect = self.editor.briefing_tab.aspect.currentData() or (4.0 / 3.0)
        zoom_box = bool(getattr(self.editor.briefing_tab, "zoom_box", None)
                        and self.editor.briefing_tab.zoom_box.isChecked())
        crop = self._briefing_box_uv(pad_frac=0.08) if zoom_box else None
        if crop is not None:
            u0, v0, u1, v1 = crop
            view_aspect = ((u1 - u0) / max(1e-6, v1 - v0)) * aspect
        else:
            view_aspect = aspect
        width = min(self.width(), self.height() * view_aspect)
        height = width / max(1e-6, view_aspect)
        target = QRectF((self.width() - width) / 2, (self.height() - height) / 2, width, height)
        if not self.background.isNull():
            if crop is not None:
                bw, bh = self.background.width(), self.background.height()
                bg_src = QRectF(u0 * bw, v0 * bh, (u1 - u0) * bw, (v1 - v0) * bh)
                painter.drawImage(target, self.background, bg_src)
            else:
                painter.drawImage(target, self.background)
        if self.renderer.has_model and self.editor.project.target_category != "weapon":
            prev_crop = self._active_crop_uv
            prev_dest = self._active_dest_rect
            prev_fast = getattr(self.renderer, "_fast_depth_sort", False)
            prev_gpu_canvas = getattr(self.renderer, "_gpu_canvas", None)
            self._active_crop_uv = crop
            self.renderer._fast_depth_sort = not self._paused
            try:
                self.renderer.set_cockpit_runtime_aspect(aspect)
                canvas = getattr(self, "_gpu_canvas", None)
                if (canvas is not None and painter.device() is canvas
                        and not getattr(self.renderer, "_gpu_indexed_unavailable", False)):
                    # Render directly on BriefingPreview's OpenGL canvas at full native resolution.
                    self._active_dest_rect = target
                    self.renderer._gpu_canvas = canvas
                    painter.save()
                    painter.setClipRect(target)
                    self.renderer._render_scene(
                        painter,
                        QRectF(canvas.rect()),
                        background=None,
                        clean=True,
                        camera=self.renderer._camera_state(),
                        allow_transparent_background=True,
                        force_textured=True,
                    )
                    painter.restore()
                else:
                    self._active_dest_rect = None
                    max_w = 1120 if self._paused else 640
                    render_w = max(1, int(min(width, max_w)))
                    size = QSize(render_w, max(1, int(round(render_w / max(1e-6, view_aspect)))))
                    image = self.renderer.render_snapshot(size, None)
                    painter.drawImage(target, image)
                self.error = self.renderer.building_texture_warning
            except RuntimeError as exc:
                self.error = str(exc)
            finally:
                self._active_crop_uv = prev_crop
                self._active_dest_rect = prev_dest
                self.renderer._fast_depth_sort = prev_fast
                self.renderer._gpu_canvas = prev_gpu_canvas
        if self.background.isNull() or self.error:
            painter.setPen(QColor("#e6c587"))
            painter.drawText(self.rect().adjusted(15, 15, -15, -15), Qt.TextFlag.TextWordWrap,
                self.error or "Choose the installed Brief / Debrief background in the Briefing Model Settings tab.")


class BriefingControls(QWidget):
    def __init__(self, editor):
        super().__init__(editor)
        self.editor = editor
        layout = QVBoxLayout(self)
        layout.setContentsMargins(2, 3, 2, 3)
        layout.setSpacing(3)
        # Three sections: Size, Position, Preview. Size and Position each show the value they write.
        size_group = QGroupBox("Size")
        size_layout = QVBoxLayout(size_group)
        size_layout.setContentsMargins(6, 4, 6, 4)
        size_layout.setSpacing(4)
        layout.addWidget(size_group)
        label = QLabel("A larger size enlarges the model in briefing and debriefing.")
        label.setWordWrap(True)
        size_layout.addWidget(label)
        self.enabled = QCheckBox("Include briefing_size")
        self.value = QSpinBox()
        self.value.setRange(BRIEFING_SIZE_MIN, BRIEFING_SIZE_MAX)
        self.slider = QSlider(Qt.Orientation.Horizontal)
        self.slider.setRange(0, _SIZE_SLIDER_STEPS)
        self.slider.sliderPressed.connect(editor._push_undo)
        self.enabled.toggled.connect(self._enabled)
        self.value.valueChanged.connect(self._value)
        self.slider.valueChanged.connect(lambda value: self.value.setValue(slider_to_briefing_size(value)))
        size_row = QHBoxLayout()
        size_row.addWidget(self.enabled, 1)
        size_row.addWidget(self.value)
        size_layout.addLayout(size_row)
        size_layout.addWidget(self.slider)
        self.output = QLabel()
        self.output.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        size_layout.addWidget(self.output)

        position_group = QGroupBox("Position")
        position_layout = QVBoxLayout(position_group)
        position_layout.setContentsMargins(6, 4, 6, 4)
        position_layout.setSpacing(4)
        layout.addWidget(position_group)
        xyz_label = QLabel("Offset in camera axes: x+ right, y+ down, z+ away. Use the arrows to move the model.")
        xyz_label.setWordWrap(True)
        position_layout.addWidget(xyz_label)
        self.xyz_enabled = QCheckBox("Include briefing_xyz")
        self.xyz_enabled.toggled.connect(self._xyz_enabled)
        position_layout.addWidget(self.xyz_enabled)
        # The axes are display only; the arrow buttons below are the way to change them.
        self.xyz_values = {}
        row = QHBoxLayout()
        for axis, title in (("x", "X"), ("y", "Y"), ("z", "Z")):
            spin = QDoubleSpinBox()
            spin.setRange(-100000.0, 100000.0)
            spin.setDecimals(2)
            spin.setPrefix(f"{title}: ")
            spin.setReadOnly(True)
            spin.setButtonSymbols(QDoubleSpinBox.ButtonSymbols.NoButtons)
            spin.setFocusPolicy(Qt.FocusPolicy.NoFocus)
            self.xyz_values[axis] = spin
            row.addWidget(spin)
            spin.valueChanged.connect(lambda value, key=axis: self._xyz_value(key, value))
        position_layout.addLayout(row)
        # Arrow pad: Reset in the middle, the four arrows around it.
        self.xyz_buttons = {}
        pad = QGridLayout()
        pad.setSpacing(3)
        for axis, title, sign, grid_row, grid_col in (
                ("y", "↑", -1, 0, 1), ("x", "←", -1, 1, 0), ("y", "↓", 1, 2, 1), ("x", "→", 1, 1, 2)):
            button = QPushButton(title)
            button.setToolTip(f"Move {axis} by the current arrow speed")
            button.setAutoRepeat(True)
            self.xyz_buttons[(axis, sign)] = button
            button.clicked.connect(lambda _checked=False, key=axis, amount=sign: self._nudge(key, amount))
            pad.addWidget(button, grid_row, grid_col)
        reset = QPushButton("Reset position")
        reset.clicked.connect(self._reset_xyz)
        pad.addWidget(reset, 1, 1)
        position_layout.addLayout(pad)
        self.xyz_step_slider = QSlider(Qt.Orientation.Horizontal)
        self.xyz_step_slider.setRange(0, _STEP_SLIDER_MAX)
        self.xyz_step_slider.setValue(_STEP_SLIDER_DEFAULT)
        self.xyz_step_slider.setToolTip(
            "How fast the model moves in the image: distance covered by one press "
            "of the arrow buttons, 0.01 to 10000 model units.")
        position_layout.addWidget(self.xyz_step_slider)
        self.output_xyz = QLabel()
        self.output_xyz.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        position_layout.addWidget(self.output_xyz)

        preview_group = QGroupBox("Preview")
        preview_layout = QVBoxLayout(preview_group)
        preview_layout.setContentsMargins(6, 4, 6, 4)
        preview_layout.setSpacing(4)
        layout.addWidget(preview_group)
        self.mode = QComboBox()
        self.mode.addItem("Brief", "brief")
        self.mode.addItem("Debrief", "debrief")
        self.mode.currentIndexChanged.connect(self._mode)
        self.aspect = QComboBox()
        for text, ratio in (("16:10", 16/10), ("16:9", 16/9), ("4:3", 4/3)):
            self.aspect.addItem(text, ratio)
        self.aspect.currentIndexChanged.connect(lambda: editor.briefing_preview.update())
        preview_row = QHBoxLayout()
        preview_row.addWidget(self.mode, 1)
        preview_row.addWidget(self.aspect, 1)
        preview_layout.addLayout(preview_row)
        zoom_row = QHBoxLayout()
        self.zoom_box = QCheckBox("Zoom on Model Box")
        self.zoom_box.setToolTip(
            "Zoom the preview onto the briefing model box so buildings and small "
            "units are much larger and easier to frame.")
        self.zoom_box.toggled.connect(lambda: editor.briefing_preview.update())
        zoom_row.addWidget(self.zoom_box, 1)
        self.pause_btn = QPushButton("Pause")
        self.pause_btn.setCheckable(True)
        self.pause_btn.setToolTip("Pause or resume the briefing turntable rotation.")
        self.pause_btn.toggled.connect(self._toggle_pause)
        zoom_row.addWidget(self.pause_btn)
        preview_layout.addLayout(zoom_row)
        self.background_label = _OneLineLabel()
        preview_layout.addWidget(self.background_label)
        choose = QPushButton("Choose Background")
        choose.clicked.connect(self.choose_background)
        preview_layout.addWidget(choose)

        layout.addStretch(1)

    def sync(self):
        project = self.editor.project
        with QSignalBlocker(self.enabled), QSignalBlocker(self.value), QSignalBlocker(self.slider):
            self.enabled.setChecked(project.briefing_size_enabled)
            default_size = (100 if project.target_category == "building" else
                            radius_to_briefing_size(project.legacy.radius if project.legacy else 25.0))
            size = round(project.briefing_size) or default_size
            self.value.setValue(size)
            self.slider.setValue(briefing_size_to_slider(size))
        with ExitStack() as blockers:
            blockers.enter_context(QSignalBlocker(self.xyz_enabled))
            for spin in self.xyz_values.values():
                blockers.enter_context(QSignalBlocker(spin))
            self.xyz_enabled.setChecked(project.briefing_xyz_enabled)
            for axis, value in (("x", project.briefing_x), ("y", project.briefing_y), ("z", project.briefing_z)):
                self.xyz_values[axis].setValue(value)
        self.setEnabled(project.target_category != "weapon")
        if project.briefing_size_enabled:
            size_text = f"briefing_size = {round(project.briefing_size)}"
        else:
            size_text = ("Classic building size." if project.target_category == "building"
                         else "Uses the vehicle's radius.")
        self.output.setText(size_text)
        self._update_position_text()

    def _update_position_text(self):
        project = self.editor.project
        lines = briefing_xyz_data_lines(project)
        self.output_xyz.setText(lines[0] if lines else "Classic model position.")

    def _xyz_value(self, axis, value):
        if self.editor._syncing:
            return
        self.editor._push_undo()
        setattr(self.editor.project, f"briefing_{axis}", value)
        self.editor.project.briefing_xyz_enabled = True
        with QSignalBlocker(self.xyz_enabled):
            self.xyz_enabled.setChecked(True)
        self.editor._set_modified()
        self._update_position_text()
        self.editor.briefing_preview.refresh()

    def _xyz_enabled(self, enabled):
        if self.editor._syncing:
            return
        self.editor._push_undo()
        self.editor.project.briefing_xyz_enabled = enabled
        self.editor._set_modified()
        self._update_position_text()
        self.editor.briefing_preview.refresh()

    def _nudge(self, axis, amount):
        self.xyz_values[axis].setValue(self.xyz_values[axis].value() + amount * self.arrow_step())

    def _reset_xyz(self):
        self.editor._push_undo()
        self.editor.project.briefing_xyz_enabled = False
        with ExitStack() as blockers:
            blockers.enter_context(QSignalBlocker(self.xyz_enabled))
            self.xyz_enabled.setChecked(False)
            for axis, spin in self.xyz_values.items():
                blockers.enter_context(QSignalBlocker(spin))
                spin.setValue(0.0)
                setattr(self.editor.project, f"briefing_{axis}", 0.0)
        self.editor._set_modified()
        self._update_position_text()
        self.editor.briefing_preview.refresh()

    def arrow_step(self):
        """Model units moved by one arrow press (logarithmic slider: 0.01 to 10000)."""
        return 10 ** (self.xyz_step_slider.value() / 100.0 - 2)

    def _enabled(self, enabled):
        if self.editor._syncing:
            return
        self.editor._push_undo()
        self.editor.project.briefing_size_enabled = enabled
        self.editor.project.briefing_size = self.value.value()
        self.editor._set_modified()
        self.editor._sync_all()

    def _value(self, value):
        if self.editor._syncing:
            return
        if not self.slider.isSliderDown():
            self.editor._push_undo()
        self.editor.project.briefing_size_enabled = True
        self.editor.project.briefing_size = value
        self.editor._set_modified()
        self.editor._sync_all()

    def _toggle_pause(self, paused: bool) -> None:
        self.pause_btn.setText("Resume" if paused else "Pause")
        self.editor.briefing_preview.set_paused(paused)

    def _mode(self):
        self.editor.briefing_preview.refresh()
        install = bootstrap.installation()
        if install is not None and find_background(install, self.mode.currentData()) is None:
            self.choose_background()

    def choose_background(self):
        install = bootstrap.installation()
        if install is None:
            return
        path, _ = QFileDialog.getOpenFileName(self, "Choose installed briefing background", str(install.folder("levels")), "Images (*.png *.jpg *.bmp *.iff *.ilbm *.lbm *.vbmp *.PNG *.JPG *.BMP *.IFF *.ILBM *.LBM *.VBMP);;All files (*)")
        if path:
            install.preview_backgrounds[self.mode.currentData()] = Path(path)
            save_remembered(install)
            self.editor.briefing_preview.refresh()
