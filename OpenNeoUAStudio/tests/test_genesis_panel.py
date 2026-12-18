import os
import shutil
from pathlib import Path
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
        return Path("Data/Models/Base/VP_JET1_Genesis/ABC123.BASE")


def _panel(host):
    from entity_designer.genesis_panel import GenesisPanel

    draft = SimpleNamespace(family=host.family, close=Mock(),
                            obj=SimpleNamespace(skeleton=_skeleton(33, 40)))
    panel = GenesisPanel(host)
    panel.preview = Mock()
    with patch("model_editor.genesis_export.prepare_genesis", return_value=draft):
        panel.state_combo.setCurrentIndex(panel.state_combo.findData("normal"))
    return panel


def test_card_shows_only_the_output_and_export_is_ready(app):
    from PySide6.QtWidgets import QLabel

    panel = _panel(_Host())
    assert [label.text() for label in panel.new_card._values] == ["33", "40"]
    assert panel.new_card._output == "ABC123.BASE"
    assert panel.new_card.output_label.toolTip().endswith("ABC123.BASE")
    shown = [label.text() for label in panel.new_card.findChildren(QLabel)]
    assert "normal" not in shown and not any("sklt" in text for text in shown)
    assert panel.export_button.isEnabled()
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
    assert path.parent == data / "Models" / "Base" / "VP_JET1_Genesis"
    assert path.suffix == ".BASE" and len(path.stem) == 6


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

        def genesis_status(self):
            return "VP 8", None

        def genesis_loaded_preview(self):
            return self.family, "genesis", ""

        def genesis_file(self):
            return None

        def genesis_can_delete(self):
            return False

    host = Host()
    panel = host.genesis_panel = GenesisPanel(host)
    panel.preview = MagicMock()

    def prepare(family, obj, _setbas):
        return SimpleNamespace(family=family, obj=obj, close=Mock())

    with patch("model_editor.genesis_export.prepare_genesis", side_effect=prepare):
        panel.activate()
        assert panel.source_state == "current"
        panel.preview.load_family.assert_called_once_with(
            host.family, {"genesis"}, primary_owner="genesis")
        assert not panel.export_button.isEnabled()
        for state, count in (("normal", "33"), ("wait", "42"), ("fire", "57")):
            panel.state_combo.setCurrentIndex(panel.state_combo.findData(state))
            assert panel.draft.obj is host.objects[state]
            assert panel.new_card._values[0].text() == count
            assert panel.export_button.isEnabled()
            assert panel.status_card.isHidden()
        panel.state_combo.setCurrentIndex(panel.state_combo.findData("current"))
        assert not panel.status_card.isHidden()
        assert panel.status_card.written == "VP 8"
        panel.preview.load_family.assert_called_with(
            host.family, {"genesis"}, primary_owner="genesis")


def test_current_static_genesis_frames_vp_276(app):
    from entity_designer import CollisionEditorWindow

    data = Path(__file__).resolve().parents[2] / "Data"
    archive = data / "Sets/Set1/Objects/Set.BAS"
    if not archive.is_file():
        pytest.skip("Local game reference is unavailable")
    window = CollisionEditorWindow()
    try:
        assert window.open_vehicle_script(
            data / "Scripts/Vehicles.cfg", object_id=44, object_kind="new_vehicle",
            set_bas_path=archive)
        window.properties_tabs.setCurrentIndex(window.genesis_tab_index)
        panel = window.genesis_panel
        assert panel.status_card.written == "VP 276"
        preview = panel.preview
        assert preview.has_model
        owner = preview._primary_owner
        assert owner is not None
        low_x, low_y, low_z, high_x, high_y, high_z = preview._framing_bounds(owner)
        expected = ((low_x + high_x) / 2, (low_y + high_y) / 2, (low_z + high_z) / 2)
        assert preview._center == pytest.approx(expected)
        panel.state_combo.setCurrentIndex(panel.state_combo.findData("normal"))
        assert panel.status_card.isHidden()
        panel.state_combo.setCurrentIndex(panel.state_combo.findData("current"))
        assert preview._center == pytest.approx(expected)
        assert not panel.status_card.isHidden()
    finally:
        window._modified = False
        window.close()


def test_export_overwrite_and_delete_use_the_chosen_name(app, tmp_path):
    """The whole chain on a real loose model: Export, Overwrite to Existing Script, Delete."""

    from PySide6.QtWidgets import QMessageBox
    from entity_designer import CollisionEditorWindow
    from entity_designer.dialogs import ApplyScriptDialog

    root = Path(__file__).resolve().parents[2] / "Data"
    archive = root / "Sets/Set1/Objects/Set.BAS"
    source = root / "Models/Base/New/Sulgogar/Red_Brood_Pool"
    mesh = root / "Models/3ds/Tracer.3ds"
    if not archive.exists() or not source.is_dir() or not mesh.is_file():
        pytest.skip("Local game reference is unavailable")
    data = tmp_path / "Data"
    folder = data / "Models" / "Base" / "Pool"
    shutil.copytree(source, folder)
    script = data / "Scripts" / "Vehicles.cfg"
    script.parent.mkdir(parents=True)
    script.write_text(
        "new_vehicle 7\n"
        "    model = tank\n"
        "    name = Pool\n"
        "    vp_normal = 158\n"
        "    base_normal = Data/Models/Base/Pool/Red_Brood_Pool_Normal.BASE\n"
        "    vp_genesis = 159\n"
        "    3ds_genesis = Data/Meshes/Old.3ds\n"
        "    energy = 100\n"
        "end\n", encoding="utf-8")

    def apply_overwrite(dialog):
        previews.append(dialog.preview.toPlainText())
        assert dialog.apply_button.isEnabled()
        dialog._apply()
        return dialog.result()

    previews = []
    yes = QMessageBox.StandardButton.Yes
    with patch.object(QMessageBox, "warning", return_value=yes), \
            patch.object(QMessageBox, "question", return_value=yes), \
            patch.object(QMessageBox, "critical", return_value=yes), \
            patch.object(QMessageBox, "information", return_value=yes), \
            patch.object(ApplyScriptDialog, "exec", apply_overwrite):
        window = CollisionEditorWindow()
        try:
            assert window.open_vehicle_script(
                script, object_id=7, object_kind="new_vehicle", set_bas_path=archive)
            window.properties_tabs.setCurrentIndex(window.genesis_tab_index)
            panel = window.genesis_panel
            panel.state_combo.setCurrentIndex(panel.state_combo.findData("normal"))
            assert panel.export_button.isEnabled()
            assert window.project.genesis_3ds == "Data/Meshes/Old.3ds"
            assert not window.save_loaded_script_action.isEnabled()
            # Old.3ds has no folder on disk: nothing to open.
            assert not panel.folder_button.isEnabled()
            panel.state_combo.setCurrentIndex(panel.state_combo.findData("current"))
            assert panel.error_label.text() == "External Genesis unavailable. Showing VP 159."
            external = data / "Meshes" / "Old.3ds"
            external.parent.mkdir()
            shutil.copyfile(mesh, external)
            panel.activate()
            assert Path(panel.preview._family_ref.base_path).resolve() == external.resolve()
            assert panel.error_label.text() == ""
            panel.state_combo.setCurrentIndex(panel.state_combo.findData("normal"))

            target = panel._output().parent / "ABC.BASE"
            with patch("entity_designer.genesis_panel.QFileDialog.getSaveFileName",
                       return_value=(str(target), "")):
                panel._export()
            value = "Data/Models/Base/Pool/ABC.BASE"
            assert target.is_file() and (target.parent / "ABC.sklt").is_file()
            assert panel.new_card._output == "ABC.BASE" == panel._output().name
            assert window.project.genesis_base == value
            assert panel.status_card.pending == value
            assert window.save_loaded_script_action.isEnabled()
            with patch("entity_designer.genesis_panel._reveal_in_file_manager") as reveal:
                assert panel.folder_button.isEnabled()
                panel.folder_button.click()
            assert reveal.call_args.args[0].resolve() == target.resolve()
            assert "base_genesis" not in script.read_text(encoding="utf-8")

            window.overwrite_loaded_script()
            assert "; [Tab: Genesis]" in previews[-1] and f"base_genesis = {value}" in previews[-1]
            text = script.read_text(encoding="utf-8")
            assert f"base_genesis = {value}" in text and "3ds_genesis" not in text
            assert "vp_genesis = 159" in text and "energy = 100" in text
            assert (panel.status_card.written, panel.status_card.pending) == (value, None)
            assert not window.save_loaded_script_action.isEnabled()
            panel.state_combo.setCurrentIndex(panel.state_combo.findData("current"))
            assert Path(panel.preview._family_ref.base_path).resolve() == target.resolve()
            assert panel.preview._primary_owner is None
            assert not panel.status_card._loaded[1].isHidden()
            panel.state_combo.setCurrentIndex(panel.state_combo.findData("normal"))
            assert panel.status_card._loaded[1].isHidden()
            assert panel.status_card.written == value

            panel._delete()
            assert panel.status_card.pending == ""
            assert panel.folder_button.isEnabled()   # the written file is still there
            assert window.save_loaded_script_action.isEnabled()
            window.undo()
            assert window.project.genesis_base == value
            panel._delete()
            window.overwrite_loaded_script()
            text = script.read_text(encoding="utf-8")
            assert "base_genesis" not in text and "vp_genesis = 159" in text
            assert (panel.status_card.written, panel.status_card.pending) == ("VP 159", None)
            assert target.is_file()
            assert not panel.folder_button.isEnabled()   # internal VP
            assert not panel.delete_button.isEnabled()
            panel.state_combo.setCurrentIndex(panel.state_combo.findData("current"))
            vp_family, vp_owner = window._fx_set_vp_source(159)
            assert panel.preview._family_ref is vp_family
            assert panel.preview.visible_owners() == {vp_owner}
        finally:
            window._modified = False
            window.close()


def test_export_refuses_to_overwrite_the_source_model(tmp_path):
    from model_editor.genesis_export import MappingEditError, prepare_genesis, write_genesis
    from studio.assets.family import load_asset_family

    root = Path(__file__).resolve().parents[2] / "Data"
    archive = root / "Sets/Set1/Objects/Set.BAS"
    source = root / "Models/Base/New/Sulgogar/Red_Brood_Pool"
    if not archive.exists() or not source.is_dir():
        pytest.skip("Local game reference is unavailable")
    folder = tmp_path / "Pool"
    shutil.copytree(source, folder)
    model = folder / "Red_Brood_Pool_Normal.BASE"
    before = model.read_bytes()
    family = load_asset_family(model, setbas=archive)
    draft = prepare_genesis(family, family.root_object, archive)
    try:
        with pytest.raises(MappingEditError, match="overwrite the model"):
            write_genesis(draft, model)
    finally:
        draft.close()
    assert model.read_bytes() == before
