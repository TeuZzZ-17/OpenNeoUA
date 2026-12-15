"""Icon Selector (type_icon + TYPE_NS.FON) and the script wireframe value."""

import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from pathlib import Path
import random

import pytest
from PySide6.QtGui import QColor, QImage
from PySide6.QtWidgets import QApplication

from entity_designer.script_model import (
    _SCRIPT_TAB_ICON,
    _SCRIPT_TAB_WIREFRAME,
    CollisionProject,
    apply_editable_overwrite_preview,
    build_editable_overwrite_preview,
    export_collision_text,
    find_script_blocks,
    import_type_icon_block,
    import_wireframe_block,
    plan_script_update,
    VEHICLE,
    WEAPON,
)
from entity_designer.type_icons import (
    FREE, SHARED, TAKEN, ensure_font_key, load_atlas, new_key_allowed, parse_symbol,
    symbol_text, vanilla_readable,
)
from studio.formats.font_def import glyph_token, read_font, script_glyph_key

FON = (b"PAGE.ILBM 16   ; test\n"
       b"A    1   1 20     ; USR   TIGER\n"
       b"B   22   1 20     ; USR   PICO\n"
       b"\xa3  1  18 20     ; LEOPARD\n"
       b"U+2206  1  18 20 ; alias\n"
       b"?  291    1  4     ; corner\n")


@pytest.fixture
def data(tmp_path):
    root = tmp_path / "Data"
    (root / "Fonts" / "HFonts").mkdir(parents=True)
    (root / "Fonts" / "PAGE.PNG").write_bytes(b"")
    (root / "Fonts" / "HFonts" / "TYPE_NS.FON").write_bytes(FON)
    return root


@pytest.fixture(scope="module")
def app():
    return QApplication.instance() or QApplication([])


def _atlas(root):
    return load_atlas(root, lambda _path: (316, 205))


def test_font_keys_follow_the_engine():
    assert script_glyph_key("A") == 65
    assert script_glyph_key("U+2206") == 0x2206
    assert script_glyph_key("\xec") == 0xec
    assert script_glyph_key("AB") == 65            # first byte, like GlyphKey::Parse
    assert script_glyph_key("#12") == ord("#")     # scripts have no numeric keys
    assert glyph_token(65) == "A"
    assert glyph_token(ord(";")) == "U+003B"
    assert glyph_token(0xec) == "U+00EC"
    # A bare '\' ends a script line with "continue on the next line": always U+005C.
    assert glyph_token(ord("\\")) == "U+005C" and script_glyph_key("U+005C") == ord("\\")
    assert not vanilla_readable(ord("\\")) and not vanilla_readable(ord(";"))
    assert parse_symbol("é") == 0xe9 and parse_symbol("u+00e9") is None
    assert parse_symbol("U+00E9") == 0xe9 and parse_symbol(" ") is None
    assert symbol_text(0xad) == "U+00AD"


def test_atlas_cells_and_symbol_checks(data):
    atlas = _atlas(data)
    assert (atlas.columns, atlas.rows, atlas.cell_width) == (15, 12, 20)
    assert atlas.cell_of_key(65) == (0, 0)
    assert [glyph.code for glyph in atlas.keys_on((0, 1))] == [0xa3, 0x2206]
    assert atlas.check(65, (0, 0))[0] == SHARED
    assert atlas.check(65, (3, 3))[0] == TAKEN
    assert atlas.check(0xe9, (3, 3))[0] == FREE
    free = atlas.random_free_key(random.Random(1))
    assert atlas.owner(free) is None


def test_new_symbol_is_appended_once_and_taken_symbols_are_refused(data):
    path = data / "Fonts" / "HFonts" / "TYPE_NS.FON"
    assert ensure_font_key(data, 0xe9, (3, 2), "New Tank")
    # One raw byte, like the vanilla loader reads it (never U+XXXX).
    assert path.read_bytes().endswith(b"\xe9  64  35 20 ; New Tank\n")
    assert path.read_bytes().startswith(FON)
    assert read_font(path).glyph(0xe9).x == 64
    assert not ensure_font_key(data, 0xe9, (3, 2))          # already there
    with pytest.raises(ValueError, match="TIGER"):
        ensure_font_key(data, 65, (3, 2))
    with pytest.raises(ValueError, match="one-byte"):
        ensure_font_key(data, 0x173, (3, 3))


def test_random_prefers_vanilla_readable_ascii(data):
    atlas = _atlas(data)
    for seed in range(20):
        code = atlas.random_free_key(random.Random(seed))
        assert vanilla_readable(code) and atlas.owner(code) is None
    assert not vanilla_readable(0xe9) and new_key_allowed(0xe9)
    assert not new_key_allowed(0x173) and not new_key_allowed(ord(";"))


def test_datasheet_install_checks_grid_and_keeps_keys(app, data, tmp_path):
    from entity_designer.type_icons import install_sheet, sheet_grid_problem, sheet_targets

    atlas = _atlas(data)
    assert not sheet_grid_problem(atlas, 316, 205)
    assert "whole cells" in sheet_grid_problem(atlas, 300, 205)
    fon, png = sheet_targets(data)
    assert png == data / "Graphics" / "UnitIcons" / "H_FINDER_OpenNeoUA.PNG"

    def draw(path, width, height):
        QImage(width, height, QImage.Format.Format_RGB32).save(str(path))

    install_sheet(data, atlas, None, draw)                  # nothing there yet: empty page
    assert png.exists() and fon.read_bytes().startswith(b"H_FINDER_OpenNeoUA.PNG 16")
    fon.write_bytes(fon.read_bytes() + b"U+00E9 1 1 20\r\n")
    mine = tmp_path / "Mine.PNG"
    QImage(63, 34, QImage.Format.Format_RGB32).save(str(mine))
    install_sheet(data, atlas, mine)                        # image only: the keys stay
    assert b"U+00E9" in fon.read_bytes()
    assert QImage(str(png)).width() == 63


def test_png_page_converts_to_ilbm_and_back(app, tmp_path):
    from entity_designer.icon_selector_panel import convert_font_page
    from studio.formats.images import parse_ilbm_file

    png = tmp_path / "PAGE.PNG"
    page = QImage(21, 17, QImage.Format.Format_RGB32)
    page.fill(QColor(255, 255, 0))
    page.setPixelColor(3, 4, QColor(10, 20, 30))
    page.save(str(png))
    ilbm = tmp_path / "PAGE.ILBM"
    convert_font_page(png, ilbm)
    image = parse_ilbm_file(ilbm)
    assert (image.width, image.height) == (21, 17)
    assert image.palette[image.pixels[4 * 21 + 3]] == (10, 20, 30)
    assert image.palette[image.pixels[0]] == (255, 255, 0)
    png.unlink()
    convert_font_page(ilbm, png)
    assert QImage(str(png)).pixelColor(3, 4) == QColor(10, 20, 30)


def test_convert_button_names_the_other_format(app, data, monkeypatch):
    import entity_designer.icon_selector_panel as panel_module

    page = QImage(316, 205, QImage.Format.Format_RGBA8888)
    page.fill(QColor(255, 255, 0))
    monkeypatch.setattr(panel_module, "page_image", lambda _path: page)
    monkeypatch.setattr(panel_module.IconSelectorControls, "_data_root", lambda self: data)
    window = _window(app)
    try:
        controls = window.icon_tab
        controls._load()
        controls._sync_page_buttons()
        assert Path(controls.sheet_edit.text()).name == "PAGE.PNG"   # PNG page -> offer ILBM
        assert controls.convert_button.text() == "Convert to ILBM"
        assert controls.sheet_browse.isHidden()                  # the original page is fixed
        controls.page_combo.setCurrentIndex(1)                   # OpenNeoUA, no datasheet yet
        controls._page_chosen(1)
        assert not controls.sheet_browse.isHidden() and not controls.sheet_create.isHidden()
        assert controls.sheet_edit.text().endswith("H_FINDER_OpenNeoUA.PNG")
        controls.page_combo.setCurrentIndex(0)
        controls._page_chosen(0)
        png = data / "Fonts" / "PAGE.PNG"
        png.unlink()
        (data / "Fonts" / "PAGE.ILBM").write_bytes(b"")
        controls._load()
        controls._sync_page_buttons()
        assert Path(controls.sheet_edit.text()).name == "PAGE.ILBM"  # ILBM page -> offer PNG
        assert controls.convert_button.text() == "Convert to PNG"
    finally:
        window._modified = False
        window.close()


def test_open_with_runs_the_chosen_program(app, data, monkeypatch, tmp_path):
    import entity_designer.icon_selector_panel as panel_module

    page = QImage(316, 205, QImage.Format.Format_RGBA8888)
    page.fill(QColor(255, 255, 0))
    monkeypatch.setattr(panel_module, "page_image", lambda _path: page)
    monkeypatch.setattr(panel_module.IconSelectorControls, "_data_root", lambda self: data)
    program = tmp_path / "viewer.exe"
    program.write_bytes(b"")
    calls = []
    monkeypatch.setattr(panel_module.subprocess, "Popen", lambda args, **kw: calls.append(args))
    saved = {}

    class Settings:                                   # keep the real registry untouched
        def __init__(self, *_args):
            pass

        def value(self, key, default=""):
            return saved.get(key, default)

        def setValue(self, key, value):
            saved[key] = value

    monkeypatch.setattr(panel_module, "QSettings", Settings)
    window = _window(app)
    try:
        controls = window.icon_tab
        controls._load()
        choice = [str(program)]
        monkeypatch.setattr(panel_module.QFileDialog, "getOpenFileName",
                            lambda *a, **k: (choice[0], ""))
        controls._open_page_with()
        assert calls == [[str(program), str(data / "Fonts" / "PAGE.PNG")]]
        assert saved[panel_module._OPEN_WITH_SETTING] == str(program)
        choice[0] = ""                                 # cancelled: nothing starts
        controls._open_page_with()
        assert len(calls) == 1
        with pytest.raises(FileNotFoundError):
            panel_module.launch_with(tmp_path / "missing.exe", "x.png")
    finally:
        window._modified = False
        window.close()


SCRIPT = ("new_vehicle 7\n"
          "    name = Tank\n"
          "    type_icon = A\n"
          "    wireframe = wireless/old.sklt\n"
          "end\n"
          "new_weapon 3\n"
          "    name = Shot\n"
          "end\n")


def test_script_values_are_read_written_and_copied():
    vehicle, weapon = find_script_blocks(SCRIPT)
    assert import_type_icon_block(SCRIPT, vehicle) == 65
    assert import_wireframe_block(SCRIPT, vehicle) == "wireless/old.sklt"
    project = CollisionProject(type_icon=0xe9, wireframe="Wireless/New.SKL")
    preview = build_editable_overwrite_preview(
        "new_vehicle", 7, project, {_SCRIPT_TAB_ICON, _SCRIPT_TAB_WIREFRAME})
    assert "; [Tab: Icon Selector]" in preview
    assert "type_icon = U+00E9" in preview
    assert "wireframe = Wireless/New.SKL" in preview
    updated, groups = apply_editable_overwrite_preview(SCRIPT, preview, "new_vehicle", 7)
    assert groups == {_SCRIPT_TAB_ICON, _SCRIPT_TAB_WIREFRAME}
    assert "type_icon = U+00E9" in updated and "type_icon = A" not in updated
    assert "wireframe = Wireless/New.SKL" in updated
    assert "wireless/old.sklt" not in updated.replace("; wireframe", "")
    applied, _diff, _name = plan_script_update(SCRIPT, "new_vehicle", 7, project)
    assert "type_icon = U+00E9" in applied and "wireframe = Wireless/New.SKL" in applied
    copied = export_collision_text(project)
    assert "type_icon = U+00E9" in copied and "wireframe = Wireless/New.SKL" in copied
    # Weapons get the wireframe, never the icon tab.
    weapon_project = CollisionProject(target_category=WEAPON, type_icon=65,
                                      wireframe="Wireless/Shot.SKL")
    preview = build_editable_overwrite_preview(
        "new_weapon", 3, weapon_project, {_SCRIPT_TAB_ICON, _SCRIPT_TAB_WIREFRAME})
    assert "Icon Selector" not in preview and "type_icon" not in preview
    assert "wireframe = Wireless/Shot.SKL" in preview


def _window(app):
    from entity_designer.editor import CollisionEditorWindow
    window = CollisionEditorWindow()
    window.show()
    app.processEvents()
    return window


def test_exported_wireframe_becomes_the_script_value(app, tmp_path):
    window = _window(app)
    try:
        script = tmp_path / "Data" / "Scripts" / "Vehicles.cfg"
        target = tmp_path / "Data" / "Wireless" / "New" / "Cube.SKL"
        target.parent.mkdir(parents=True)
        script.parent.mkdir(parents=True)
        window._active_script_path = script
        message = window.wireframe_exported(target)
        assert window.project.wireframe == "Wireless/New/Cube.SKL"
        assert "wireframe = Wireless/New/Cube.SKL" in message
        outside = window.wireframe_exported(tmp_path / "Other.SKL")
        assert "outside" in outside
        assert window.project.wireframe == "Wireless/New/Cube.SKL"
    finally:
        window._modified = False
        window.close()


def test_icon_tab_picks_cells_and_blocks_taken_symbols(app, data, monkeypatch):
    import entity_designer.icon_selector_panel as panel_module

    page = QImage(316, 205, QImage.Format.Format_RGBA8888)
    page.fill(QColor(255, 255, 0))
    monkeypatch.setattr(panel_module, "page_image", lambda _path: page)
    monkeypatch.setattr(panel_module.IconSelectorControls, "_data_root", lambda self: data)
    window = _window(app)
    try:
        window.properties_tabs.setCurrentIndex(window.icon_tab_index)
        app.processEvents()
        controls = window.icon_tab
        assert controls.view.isVisible() and not window.viewport.isVisible()
        # No model loaded: the page can be browsed, but nothing is assigned or modified.
        controls._cell_picked(1, 0)
        assert controls.view.selected == (1, 0)
        assert window.project.type_icon == 0
        assert not window._modified
        assert "Open a vehicle" in controls.status_label.text()
        window.project.source_model = "Tiger"
        window._sync_all()
        controls._cell_picked(1, 0)                         # cell of 'B'
        assert window.project.type_icon == ord("B")
        assert window.project.type_icon_cell is None
        controls._cell_picked(4, 4)                         # empty cell: random free symbol at once
        picked = window.project.type_icon
        assert picked not in (0, ord("A"), ord("B")) and vanilla_readable(picked)
        assert window.project.type_icon_cell == (4, 4)
        controls.symbol_edit.setText("A")
        controls._symbol_edited("A")                        # 'A' draws another cell
        assert window.project.type_icon == picked
        assert "TIGER" in controls.status_label.text()
        controls.symbol_edit.setText("U+0173")
        controls._symbol_edited("U+0173")                   # not one byte
        assert window.project.type_icon == picked
        assert "one-byte" in controls.status_label.text()
        controls._random_symbol()
        assert window.project.type_icon not in (0, ord("A"), ord("B"))
        assert vanilla_readable(window.project.type_icon)
        assert window.project.type_icon_cell == (4, 4)
        window.undo()
        assert window.project.type_icon == picked
        window.undo()
        assert window.project.type_icon == ord("B")
        # Switching to a weapon closes the icon page and disables its tab.
        window.project.target_category = WEAPON
        window._sync_all()
        app.processEvents()
        assert not window.properties_tabs.isTabEnabled(window.icon_tab_index)
        assert not window.properties_tab_strip.buttons()[window.icon_tab_index].isEnabled()
        assert window.properties_tabs.currentIndex() == window.collision_tab_index
        assert not controls.view.isVisible() and window.viewport.isVisible()
        window.project.target_category = VEHICLE
        window._sync_all()
        assert window.properties_tabs.isTabEnabled(window.icon_tab_index)
        assert window.properties_tab_strip.buttons()[window.icon_tab_index].isEnabled()
    finally:
        window._modified = False
        window.close()


def test_unsaved_prompt_ignores_model_only_changes(app):
    window = _window(app)
    try:
        # Opening or picking a model raises the flag, but nothing is lost by switching.
        window.project.source_model = "Tiger"
        window.project.source_base = "Set.BAS"
        window._set_modified()
        assert window._modified and not window._has_unexported_work()
        assert window._confirm_script_unit_switch()
        # A real edit still asks.
        window.project.type_icon = ord("B")
        assert window._has_unexported_work()
    finally:
        window._modified = False
        window.close()


EXTRA_FON = (b"H_FINDER_OpenNeoUA.PNG 16   ; OpenNeoUA\r\n"
             b"U+0041  1  1 20   ; custom Tiger\r\n"
             b"U+2206  22 1 20   ; custom Leopard\r\n")


@pytest.fixture
def data_extra(data):
    folder = data / "Graphics" / "UnitIcons"
    folder.mkdir(parents=True)
    (folder / "H_FINDER_OpenNeoUA.PNG").write_bytes(b"")
    (folder / "H_FINDER_OpenNeoUA.FON").write_bytes(EXTRA_FON)
    return data


def _size(path):
    return (169, 86) if "OPENNEOUA" in Path(path).name.upper() else (316, 205)


def test_openua_page_extends_the_grid_and_wins_over_type_ns(data_extra):
    atlas = load_atlas(data_extra, _size)
    assert (atlas.base_rows, atlas.extra_rows, atlas.extra_columns) == (12, 5, 8)
    assert atlas.rows == 17 and atlas.in_extra((0, 12)) and not atlas.in_extra((0, 11))
    assert atlas.has_cell((7, 16)) and not atlas.has_cell((8, 12)) and not atlas.has_cell((15, 0))
    # 'A' now draws the OpenNeoUA cell (row 12), like the engine; its old cell has no key.
    assert atlas.cell_of_key(65) == (0, 12)
    assert atlas.keys_on((0, 0)) == []
    assert [g.code for g in atlas.keys_on((1, 12))] == [0x2206]
    # A vanilla key cannot be rebound to another cell from the selector.
    assert atlas.check(66, (3, 13))[0] == TAKEN


def test_new_symbol_goes_to_the_openua_page_only(data_extra):
    fon = data_extra / "Fonts" / "HFonts" / "TYPE_NS.FON"
    extra = data_extra / "Graphics" / "UnitIcons" / "H_FINDER_OpenNeoUA.FON"
    before = fon.read_bytes()
    with pytest.raises(ValueError, match="OpenNeoUA"):
        ensure_font_key(data_extra, 0xe9, (3, 2), "x", _size)
    assert ensure_font_key(data_extra, 0x173, (2, 13), "New Tank", _size)
    assert fon.read_bytes() == before
    text = extra.read_bytes()
    assert text.startswith(EXTRA_FON) and text.endswith(b"U+0173  43  18 20 ; New Tank\r\n")
    # The page-local y is stored (row 13 is local row 1: y 18), not the shifted one.
    assert read_font(extra).glyph(0x173).y == 18
    assert not ensure_font_key(data_extra, 0x173, (2, 13), "New Tank", _size)


def test_without_openua_page_nothing_changes(data):
    atlas = _atlas(data)
    assert atlas.extra_path is None and not atlas.in_extra((0, 12)) and atlas.rows == 12


def test_type_icon_image_paths_round_trip_like_the_engine(app, tmp_path):
    from map_editor.ui.game_icons import _file_icon
    from studio.formats.font_def import icon_path, is_path_key, locate_icon_file
    from studio.rendering.status_icons import type_icon_file_image

    key = script_glyph_key(r"Data\Graphics\UnitIcons\OpenNeoUA\X.svg")
    assert is_path_key(key)
    # Case and slash style share one key; the path is written back normalised.
    assert script_glyph_key("graphics/unitIcons/openneoua/x.SVG") == key
    assert parse_symbol("Graphics/UnitIcons/OpenNeoUA/X.svg") == key
    assert glyph_token(key) == icon_path(key) == "Graphics/UnitIcons/OpenNeoUA/X.svg"
    assert symbol_text(key) == glyph_token(key)
    # One character is always a glyph, never a file.
    assert script_glyph_key("W") == ord("W") and not is_path_key(ord("W"))

    vehicle = find_script_blocks(SCRIPT)[0]
    text = SCRIPT.replace("type_icon = A", "type_icon = Graphics/UnitIcons/OpenNeoUA/X.svg")
    assert import_type_icon_block(text, vehicle) == key
    project = CollisionProject(type_icon=key)
    applied, _diff, _name = plan_script_update(SCRIPT, "new_vehicle", 7, project)
    assert "type_icon = Graphics/UnitIcons/OpenNeoUA/X.svg" in applied

    folder = tmp_path / "Graphics" / "UnitIcons" / "OpenNeoUA"
    folder.mkdir(parents=True)
    (folder / "x.svg").write_text(
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10" width="10" height="10">'
        '<rect width="10" height="10" fill="#f00"/></svg>', encoding="utf-8")
    found = locate_icon_file(tmp_path, icon_path(key))
    assert found is not None
    image = type_icon_file_image(str(found))
    # A square drawing fills the cell height and is centred in the 20x16 cell.
    assert (image.width(), image.height()) == (20, 16)
    assert image.pixelColor(1, 8).alpha() == 0
    assert image.pixelColor(10, 8).red() > 200
    assert locate_icon_file(tmp_path, "Graphics/UnitIcons/missing.svg") is None
    assert _file_icon(str(tmp_path), "Graphics/UnitIcons/missing.svg", True, False, False).isNull()
    assert not _file_icon(str(tmp_path), icon_path(key), True, False, False).isNull()
