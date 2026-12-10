import os
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest

from map_editor.core.game_installation import GameInstallation
from studio.assets.buff_status import (
    BuffGlow,
    glow_multiplier,
    linked_buff_ids,
    parse_buff_profiles,
    buff_status_for_vehicle,
)


SVG = (
    '<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16">'
    '<rect width="16" height="16" fill="#ffffff"/></svg>')


def _installation(tmp_path, *scripts):
    root = tmp_path / "Game"
    scripts_dir = root / "Scripts"
    scripts_dir.mkdir(parents=True)
    (scripts_dir / "Startup.cfg").write_text(
        "".join(f"include {name}\n" for name in scripts), encoding="utf-8")
    return GameInstallation(root, {"scripts": scripts_dir})


def _write(installation, name, text):
    (installation.folder("scripts") / name).write_text(text, encoding="utf-8")


def test_buff_profiles_are_read_in_manifest_order(tmp_path):
    install = _installation(tmp_path, "first.cfg", "second.cfg")
    _write(install, "first.cfg", (
        "new_buff 1\n"
        "    name = old\n"
        "    icon = Graphics/StatusIcons/one.svg\n"
        "    stacks = 6\n"
        "end\n"))
    _write(install, "second.cfg", (
        "new_buff 4\n"
        "    name = deflect_electric\n"
        "    icon = Graphics/StatusIcons/one.svg\n"
        "    stacks = 12\n"
        "    glow_intensity = 3\n"
        "    glow_tint = 255|255|255\n"
        "    glow_pulse_seconds = 2\n"
        "end\n"
        "new_buff 1\n"
        "    name = current\n"
        "    invulnerable = 1\n"
        "end\n"))
    profiles = parse_buff_profiles(install)
    assert set(profiles) == {1, 4}
    assert profiles[1].name == "current" and profiles[1].invulnerable
    assert profiles[4].glow_intensity == 1.0
    assert profiles[4].glow_tint == (255, 255, 255, 255)
    assert profiles[4].glow_pulse_seconds == 2.0


def test_linked_buff_ids_skip_invalid_and_repeats():
    values = {"buff_id": "4| 2 |4|0|-3|bad|0x1"}
    assert linked_buff_ids(values) == (4, 2, 1)
    many = "|".join(str(number) for number in range(1, 25))
    assert len(linked_buff_ids({"buff_id": many})) == 16
    assert linked_buff_ids({}) == ()


def test_status_icons_dedupe_and_badges_add_stacks(tmp_path):
    install = _installation(tmp_path, "Buffs.cfg")
    _write(install, "Buffs.cfg", (
        "new_buff 1\n"
        "    name = deflect\n"
        "    icon = Graphics/StatusIcons/shield.svg\n"
        "    stacks = 6\n"
        "    glow_intensity = 0.2\n"
        "    glow_tint = 180|180|50|255\n"
        "    glow_pulse_seconds = 2\n"
        "end\n"
        "new_buff 2\n"
        "    name = deflect_strong\n"
        "    icon = Graphics/StatusIcons/shield.svg\n"
        "    stacks = 12\n"
        "    glow_intensity = 0.8\n"
        "end\n"
        "new_buff 3\n"
        "    name = look_only\n"
        "    icon = Graphics/StatusIcons/look.svg\n"
        "end\n"))
    icons_dir = install.data / "Graphics" / "StatusIcons"
    icons_dir.mkdir(parents=True)
    (icons_dir / "shield.svg").write_text(SVG, encoding="utf-8")
    (icons_dir / "look.svg").write_text(SVG, encoding="utf-8")
    values = {"buff_id": "1|2|3"}
    icons, glow = buff_status_for_vehicle(
        values, install.folder("scripts") / "Buffs.cfg", install)
    assert [(icon.path.name, icon.badge) for icon in icons] == [
        ("shield.svg", 18), ("look.svg", 0)]
    # The first working Buff with a glow wins, like the engine.
    assert glow == BuffGlow(0.2, (180, 180, 50, 255), 2.0)


def test_missing_or_inactive_buffs_show_nothing(tmp_path):
    install = _installation(tmp_path, "Buffs.cfg")
    _write(install, "Buffs.cfg", (
        "new_buff 1\n"
        "    deflect_to_enemy = 1\n"
        "end\n"))
    icons, glow = buff_status_for_vehicle(
        {"buff_id": "1|99"}, None, install)
    assert icons == () and glow is None


def test_glow_multiplier_matches_the_engine_pulse():
    glow = BuffGlow(0.6, (255, 255, 255, 255), 2.0)
    steady = glow_multiplier(glow, 0.0, False)
    assert steady == pytest.approx((1.6, 1.6, 1.6))
    assert glow_multiplier(glow, 0.0, True) is None
    halfway = glow_multiplier(glow, 1000.0, True)
    assert halfway == pytest.approx((1.6, 1.6, 1.6))
    quarter = glow_multiplier(glow, 500.0, True)
    assert quarter == pytest.approx((1.3, 1.3, 1.3))
    assert glow_multiplier(BuffGlow(0.0), 0.0, True) is None
    assert glow_multiplier(None, 0.0, True) is None


def test_fx_preview_hides_the_buff_after_the_unit_dies():
    from PySide6.QtWidgets import QApplication

    from entity_designer.destruction_fx import CONTEXT_VEHICLE, FxDocument
    from entity_designer.fx_preview_sim import PreviewSimulation
    from entity_designer.fx_unit_look import UnitPhases, VisualRef
    from entity_designer.viewport import CollisionViewport

    QApplication.instance() or QApplication([])
    simulation = PreviewSimulation(
        FxDocument(), CONTEXT_VEHICLE, "sequence",
        unit=UnitPhases(
            normal=VisualRef(vp=1), dead=VisualRef(vp=4),
            megadeth=VisualRef(vp=2), model="tank"))
    death = simulation.unit_death_ms
    assert death is not None and death > 0.0

    viewport = CollisionViewport()
    viewport.set_buff_status((), BuffGlow(0.6, (255, 255, 255, 255), 2.0))
    viewport.set_fx_preview(
        active=True, time_ms=death - 1.0, unit_death_ms=death,
        buff_visible=True)
    assert viewport._buff_status_visible()
    assert viewport._buff_glow_multiplier() == pytest.approx((1.6, 1.6, 1.6))
    viewport.set_fx_preview(
        active=True, time_ms=death, unit_death_ms=death, buff_visible=True)
    assert not viewport._buff_status_visible()
    assert viewport._buff_glow_multiplier() is None
    viewport.deleteLater()


def test_icon_and_glow_are_painted_without_a_native_window():
    from PySide6.QtGui import QColor, QImage, QPainter
    from PySide6.QtWidgets import QApplication

    from studio.assets.buff_status import BuffIcon
    from studio.rendering.asset_viewport import AssetViewport
    from studio.rendering.asset_viewport_paint import _glow_image
    from studio.rendering.status_icons import (
        draw_status_badge, status_icon_pixmap)

    app = QApplication.instance() or QApplication([])
    viewport = AssetViewport()
    viewport.set_buff_status(
        (BuffIcon(Path("missing.svg"), 6, "deflect"),),
        BuffGlow(0.6, (255, 255, 255, 255), 2.0))
    assert viewport.has_animation
    assert viewport._buff_glow_multiplier() == pytest.approx((1.6, 1.6, 1.6))
    viewport.play_animation(True)
    assert viewport._buff_glow_multiplier() is None
    viewport.play_animation(False)

    image = QImage(2, 2, QImage.Format.Format_RGBA8888)
    image.fill(QColor(100, 100, 100, 255))
    brighter = _glow_image(image, (1.6, 1.6, 1.6))
    assert brighter.pixelColor(0, 0).red() == 160

    assert status_icon_pixmap("missing.svg", 32).isNull()
    painter = QPainter(image)
    draw_status_badge(painter, image.rect(), 12)
    painter.end()
    viewport.deleteLater()


def test_buff_icon_strip_follows_model_when_the_camera_moves():
    from unittest.mock import patch

    from PySide6.QtCore import QPointF, QRectF, Qt
    from PySide6.QtGui import QColor, QImage, QPainter, QPixmap
    from PySide6.QtWidgets import QApplication

    from studio.assets.buff_status import BuffIcon
    from studio.rendering.asset_viewport import AssetViewport

    QApplication.instance() or QApplication([])
    viewport = AssetViewport()
    viewport.resize(400, 300)
    viewport._scale = 0.01
    viewport._static_points = lambda: [(-20.0, -40.0, -20.0), (20.0, 0.0, 20.0)]
    viewport.set_buff_status((BuffIcon(Path("shield.svg"), 6, "deflect"),), None)
    pixmap = QPixmap(32, 32)
    pixmap.fill(QColor(255, 0, 0))

    def render():
        image = QImage(400, 300, QImage.Format.Format_RGBA8888)
        image.fill(Qt.GlobalColor.transparent)
        painter = QPainter(image)
        viewport._draw_buff_status(painter, QRectF(0, 0, 400, 300))
        painter.end()
        return image

    with patch("studio.rendering.status_icons.status_icon_pixmap",
               return_value=pixmap):
        first = render()
        viewport._yaw += 47.0
        viewport._pitch += 23.0
        viewport._pan = QPointF(35.0, -18.0)
        second = render()
    assert first != second
    viewport.deleteLater()

