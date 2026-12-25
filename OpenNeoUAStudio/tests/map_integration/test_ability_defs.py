"""Faction abilities appear in the editor only when the game scripts define them."""

import os
from types import SimpleNamespace

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')

import pytest
from PySide6.QtCore import Qt
from PySide6.QtWidgets import QApplication

from map_editor.core.ability_defs import ability_icon_path, load_ability_files, parse_ability_text
from map_editor.core.ldf_model import LdfDocument, dumps_ldf, loads_ldf
from map_editor.ui.main_window import MainWindow
from map_editor.ui.tech_panel import TechPanel


@pytest.fixture(scope='module')
def app():
    return QApplication.instance() or QApplication([])


@pytest.fixture
def panel(app):
    widget = TechPanel()
    yield widget
    widget.close()
    widget.deleteLater()


@pytest.fixture
def win(app):
    window = MainWindow(LdfDocument(mw=9, mh=9))
    window._icons.stop()
    yield window
    window.dirty = False
    window.close()
    window._icon_pool.waitForDone(10000)
    window.view._pool.waitForDone(10000)


ABILITY = {3: SimpleNamespace(name='Mod Ability', enabled_factions={1})}


def test_blocks_nested_effects_overrides_and_limits():
    found = parse_ability_text(
        'new_ability 1\n name = First_One ; comment\n icon = "Graphics/a.svg"\n'
        ' begin_fx\n  name = nested\n end\n enable = 2\nend\n'
        'modify_ability 1\n enable = 1\n disable = 2\nend\n'
        'modify_ability 9\n name = ghost\nend\nnew_ability 0\n name = bad\nend\n'
        ';#! new_ability 4\n;#! name = Active\n;#! end\n; new_ability 5\n')
    assert sorted(found) == [1, 4]
    assert found[1].name == 'First One' and found[1].icon == 'Graphics/a.svg'
    assert found[1].enabled_factions == {1}
    assert found[4].name == 'Active'


def test_only_scripts_the_game_loads_count_and_icons_ignore_case(tmp_path):
    scripts = tmp_path / 'Scripts'
    (tmp_path / 'Graphics').mkdir()
    (tmp_path / 'Graphics' / 'Icon.svg').write_text('<svg/>', encoding='utf-8')
    scripts.mkdir()
    (scripts / 'Startup.cfg').write_text('; nothing\n', encoding='utf-8')
    (scripts / 'Abil.cfg').write_text('new_ability 2\nicon = graphics\\icon.svg\nend\n', encoding='utf-8')
    assert load_ability_files(scripts) == {}
    (scripts / 'Startup.cfg').write_text('include data:scripts/abil.cfg\n', encoding='utf-8')
    found = load_ability_files(scripts)
    assert list(found) == [2]
    assert ability_icon_path(scripts, found[2]).name == 'Icon.svg'
    assert ability_icon_path(scripts, None) is None


def test_tech_panel_offers_abilities_only_when_scripts_define_them(panel):
    doc = LdfDocument()
    panel.refresh(doc, {}, {}, {})
    assert panel.kind.findData('ability') < 0
    assert 'abilit' not in panel._faction_label(1)
    panel.refresh(doc, {}, {}, {}, ABILITY)
    panel.kind.setCurrentIndex(panel.kind.findData('ability'))
    panel.faction.setCurrentIndex(panel.faction.findData(1))
    assert panel.permissions('ability', 1) == [3]
    assert '1 ability' in panel._faction_label(1)
    card = panel.list.item(0)
    assert card.data(Qt.ItemDataRole.UserRole) == 3
    assert card.checkState() == Qt.CheckState.Checked
    # Scripts removed while the category is open: back to the vanilla choices.
    panel.refresh(doc, {}, {}, {})
    assert panel.kind.findData('ability') < 0
    assert panel.kind.currentData() in ('veh', 'blg')


def test_tech_and_gems_markers_follow_the_scripts(win):
    from studio.ui.shell import MIXED, VANILLA, compat_color, install_workspace_shell
    install_workspace_shell(win, 'map_editor')
    for abilities, level in ((ABILITY, MIXED), ({}, VANILLA), (ABILITY, MIXED)):
        win.tech_panel.refresh(win.doc, {}, {}, {}, abilities)
        markers = {button.text(): button.marker for button in win.palette_tabs._buttons}
        assert markers['Tech'] == markers['Gems'] == compat_color(level)


def test_level_abilities_make_the_faction_block_explicit(panel):
    doc = LdfDocument()
    assert not doc.tech_is_explicit(1)
    doc.tech_abilities[1] = [7]
    assert doc.tech_is_explicit(1)
    panel.refresh(doc, {}, {}, {}, ABILITY)
    assert panel.permissions('ability', 1) == [7]



def test_first_ability_change_keeps_everything_the_scripts_already_gave(win):
    definitions = {3: SimpleNamespace(name='Mod Ability', enabled_factions={1}),
                   4: SimpleNamespace(name='Other', enabled_factions=set())}
    lib = win._lib()
    if lib is None:
        pytest.skip('no game data')
    lib.abilities = definitions
    inherited = {key for key, visual in lib.vehicles.items() if 1 in visual.enabled_factions}
    before = win.doc.snapshot()
    win._tech_changed(1, 'ability', 4, True)
    assert set(win.doc.tech[1]['veh']) == inherited
    assert sorted(win.doc.tech_abilities[1]) == [3, 4]
    text = dumps_ldf(win.doc)
    assert 'ability = 3' in text and 'ability = 4' in text
    win.undo()
    assert win.doc.snapshot() == before
    assert 'ability' not in dumps_ldf(win.doc)


def test_gem_ability_effect_survives_a_save():
    doc = LdfDocument()
    doc.visible_gem_slots = 1
    doc.gems[1].update(x=1, y=1)
    doc.gems[1]['actions'] = [dict(target_type='modify_ability', id=6, param='enable', val=1)]
    text = dumps_ldf(doc)
    assert 'modify_ability 6' in text
    assert loads_ldf(text).gems[1]['actions'][0]['target_type'] == 'modify_ability'
    doc.gems[1]['actions'] = []
    assert 'ability' not in dumps_ldf(doc)
