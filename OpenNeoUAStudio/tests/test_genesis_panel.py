import os
from types import SimpleNamespace
from unittest.mock import MagicMock, Mock, patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest
from PySide6.QtWidgets import QApplication


@pytest.fixture(scope="module")
def app():
    return QApplication.instance() or QApplication([])


def _skeleton(polygons, points):
    return SimpleNamespace(polygons=[()] * polygons, points=[(0, 0, 0)] * points)


class _Host:
    def __init__(self, normal=True):
        self.family = SimpleNamespace(base_path="X.BASE")
        self.normal = (SimpleNamespace(display_name="VP_JET1.sklt", owner_path="root")
                       if normal else None)

    def genesis_source(self):
        if self.normal is None:
            return None, None, "The normal model of this definition was not found."
        return self.family, self.normal, None

    def genesis_export_path(self):
        from pathlib import Path
        return Path("Data/Models/Base/VP_JET1_Genesis/VP_JET1_GENESIS.BASE")


def _panel(host):
    from entity_designer.genesis_panel import GenesisPanel

    draft = SimpleNamespace(family=host.family, close=Mock(),
                            obj=SimpleNamespace(skeleton=_skeleton(33, 40)))
    panel = GenesisPanel(host)
    panel.preview = Mock()
    with patch("model_editor.genesis_export.prepare_genesis", return_value=draft):
        panel.activate()
    return panel


def test_card_shows_the_new_genesis_and_export_is_ready(app):
    panel = _panel(_Host())
    assert [label.text() for label in panel.new_card._values] == ["33", "40"]
    assert [label.text() for label in panel.new_card._keys] == ["normal", "output"]
    assert panel.new_card._texts == ["VP_JET1.sklt", "VP_JET1_GENESIS.BASE"]
    assert panel.new_card._files[1].toolTip().endswith("VP_JET1_GENESIS.BASE")
    assert panel.export_button.isEnabled()
    assert not hasattr(panel, "current_card")
    panel.preview.load_family.assert_called_once()


def test_without_a_normal_model_the_error_shows_and_export_stays_off(app):
    panel = _panel(_Host(normal=False))
    assert not panel.export_button.isEnabled()
    assert "normal model" in panel.error_label.text()
    assert [label.text() for label in panel.new_card._values] == ["–", "–"]


def test_set_model_genesis_is_suggested_under_models_base(tmp_path):
    from entity_designer.editor_genesis import _GenesisMixin

    data = tmp_path / "Data"
    (data / "Scripts").mkdir(parents=True)
    obj = SimpleNamespace(base_object=SimpleNamespace(name="VP_JET1"),
                          owner_path="root", skeleton=object())
    host = SimpleNamespace(
        family=SimpleNamespace(base_path=data / "Sets" / "Set1" / "Objects" / "Set.BAS",
                               all_objects=lambda: [obj]),
        _normal_state_owner="root", _current_owner="root",
        _active_script_path=data / "Scripts" / "Vehicles.cfg",
        _active_base_path=None, _last_directory=str(data / "Scripts"))
    host._genesis_object = lambda: _GenesisMixin._genesis_object(host)
    path = _GenesisMixin.genesis_export_path(host)
    assert path == data / "Models" / "Base" / "VP_JET1_Genesis" / "VP_JET1_GENESIS.BASE"


def test_genesis_preview_has_no_edit_mode(app):
    from entity_designer.genesis_panel import GenesisPanel

    panel = GenesisPanel(_Host())
    assert not panel.preview.edit_mode_available
    assert not panel.preview.enter_edit_mode()

def test_genesis_rebuilds_for_each_selected_state(app):
    from entity_designer.editor_genesis import _GenesisMixin
    from entity_designer.genesis_panel import GenesisPanel
    from entity_designer.script_model import VEHICLE

    class Host(_GenesisMixin):
        def __init__(self):
            self.project = SimpleNamespace(target_category=VEHICLE)
            self._active_model_reference = None
            self._normal_state_owner = self._current_owner = "normal"
            self.objects = {
                name: SimpleNamespace(owner_path=name, display_name=name,
                                      skeleton=_skeleton(count, 40))
                for name, count in (("normal", 33), ("wait", 42), ("fire", 57))
            }
            self.family = SimpleNamespace(
                base_path="Set.BAS", all_objects=lambda: self.objects.values())
            self._fx_base_unit = SimpleNamespace(main_visuals=(
                None,
                SimpleNamespace(vp=7, mesh3ds="", base_path=""),
                SimpleNamespace(vp=6, mesh3ds="", base_path=""),
            ))

        def _owner_for_vp(self, vp):
            return {6: "wait", 7: "fire"}.get(vp)

        def _resource_set_bas_path(self):
            return None

        def genesis_export_path(self):
            return None

    host = Host()
    panel = host.genesis_panel = GenesisPanel(host)
    panel.preview = MagicMock()

    def prepare(family, obj, _setbas):
        return SimpleNamespace(family=family, obj=obj, close=Mock())

    with patch("model_editor.genesis_export.prepare_genesis", side_effect=prepare):
        panel.activate()
        for index, (state, count) in enumerate(
                (("normal", "33"), ("wait", "42"), ("fire", "57"))):
            panel.state_combo.setCurrentIndex(index)
            assert panel.draft.obj is host.objects[state]
            assert panel.new_card._values[0].text() == count
            assert panel.export_button.isEnabled()
