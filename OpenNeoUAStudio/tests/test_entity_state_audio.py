import os
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
import wave

import pytest
from PySide6.QtCore import QSignalBlocker, Qt
from PySide6.QtWidgets import QApplication

from entity_designer.editor import CollisionEditorWindow
from entity_designer.fx_audio import pcm_wav
from map_editor import bootstrap
from map_editor.core.game_installation import GameInstallation
from model_editor.window import ModelEditorWindow
from snapshot_studio.window import SnapshotStudioWindow
from studio.assets import entity_audio
from studio.assets.catalog import GameObject, VisualChoice


@pytest.fixture(scope="module")
def app():
    return QApplication.instance() or QApplication([])


class _FakeVoice:
    def __init__(self):
        self.played = None
        self.volume = None
        self.stopped = False

    def play(self, path, gain, loop):
        self.played = (Path(path), float(gain), bool(loop))
        self.volume = float(gain)
        self.stopped = False

    def set_volume(self, gain):
        self.volume = float(gain)

    def stop(self):
        self.stopped = True

    def finished(self):
        return self.stopped


def _write_wav(path: Path, rate: int = 22050, frames: int = 200) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(pcm_wav(rate, 1, b"\x00\x10" * frames))
    return path


def _setup_test_data(tmp_path: Path):
    data = tmp_path / "Data"
    (data / "Scripts").mkdir(parents=True)
    (data / "Sounds").mkdir(parents=True)
    (data / "Sets" / "Set1" / "Objects").mkdir(parents=True)
    _write_wav(data / "Sounds" / "normal.wav", rate=22050)
    _write_wav(data / "Sounds" / "wait.wav", rate=22050)
    _write_wav(data / "Sounds" / "fire.wav", rate=22050)
    _write_wav(data / "Sounds" / "explode.wav", rate=22050)
    _write_wav(data / "Sounds" / "launch.wav", rate=22050)
    _write_wav(data / "Sounds" / "hit.wav", rate=22050)
    _write_wav(data / "Sounds" / "genesis.wav", rate=22050)
    _write_wav(data / "Sounds" / "spawn.wav", rate=22050)
    (data / "OpenNeoUA.ini").write_text("audio.volume = 100\n", encoding="utf-8")
    return data


def test_state_sound_event_mapping_for_vehicles_weapons_and_buildings():
    vhcl_values = {
        "snd_normal_sample": "sounds/normal.wav",
        "snd_wait_sample": "sounds/wait.wav",
        "snd_fire_sample": "sounds/fire.wav",
        "snd_genesis_sample": "sounds/genesis.wav",
        "snd_spawn_sample": "sounds/spawn.wav",
        "snd_explode_sample": "sounds/explode.wav",
    }
    for state in ("normal", "wait", "fire", "genesis", "spawn"):
        assert entity_audio.state_sound_event("vehicle", state, vhcl_values) == (state, True)
        assert entity_audio.state_sound_event("new_bruch", state, vhcl_values) == (state, True)
    assert entity_audio.state_sound_event("vehicle", "dead", vhcl_values) == ("explode", False)
    assert entity_audio.state_sound_event("vehicle", "megadeth", vhcl_values) == ("explode", False)
    assert entity_audio.state_sound_event("vehicle", "normal", {"snd_normal_sample": "0"}) is None

    weapon_values = {
        "snd_normal_sample": "sounds/normal.wav",
        "snd_launch_sample": "sounds/launch.wav",
        "snd_hit_sample": "sounds/hit.wav",
    }
    assert entity_audio.state_sound_event("weapon", "normal", weapon_values) == ("normal", True)
    assert entity_audio.state_sound_event("weapon", "fire", weapon_values) == ("launch", False)
    assert entity_audio.state_sound_event("weapon", "dead", weapon_values) == ("hit", False)
    assert entity_audio.state_sound_event("weapon", "megadeth", weapon_values) == ("hit", False)
    assert entity_audio.state_sound_event("weapon", "wait", weapon_values) is None

    bld_values = {
        "snd_normal_sample": "sounds/normal.wav",
        "snd_genesis_sample": "sounds/genesis.wav",
    }
    assert entity_audio.state_sound_event("building", "intact", bld_values) == ("normal", True)
    assert entity_audio.state_sound_event("building", "normal", bld_values) == ("normal", True)
    assert entity_audio.state_sound_event("building", "genesis", bld_values) == ("genesis", True)
    for dmg in ("damaged", "heavy", "flat"):
        assert entity_audio.state_sound_event("building", dmg, bld_values) is None


def test_entity_sound_target_resolves_case_insensitively_and_auto_genesis_pitch(tmp_path):
    data = _setup_test_data(tmp_path)
    previous = bootstrap.installation()
    bootstrap.set_installation(GameInstallation(data, {}))
    try:
        target = entity_audio.entity_sound_target(
            "vehicle",
            5,
            "genesis",
            {
                "energy": "18000",
                "snd_genesis_sample": "DATA\\SOUNDS\\GENESIS.WAV",
                "snd_genesis_volume": "90",
                "snd_genesis_pitch": "auto",
                "snd_genesis_fade_inout": "20|100",
            },
        )
        assert target is not None
        assert target.event_name == "genesis"
        assert target.loops is True
        assert target.auto_pitch == -800
        event = target.make_event()
        assert event.pitch == -800
    finally:
        bootstrap.set_installation(previous)


def test_controller_plays_switches_speeds_and_stops_idempotently(tmp_path):
    data = _setup_test_data(tmp_path)
    previous = bootstrap.installation()
    bootstrap.set_installation(GameInstallation(data, {}))
    voices = []

    def factory():
        voices.append(_FakeVoice())
        return voices[-1]

    controller = entity_audio.EntityStateSoundController(voice_factory=factory)
    try:
        normal = entity_audio.entity_sound_target(
            "vehicle", 1, "normal",
            {
                "snd_normal_sample": "sounds/normal.wav",
                "snd_normal_volume": "127",
                "snd_normal_fade_inout": "20|100",
            },
        )
        wait = entity_audio.entity_sound_target(
            "vehicle", 1, "wait",
            {
                "snd_wait_sample": "sounds/wait.wav",
                "snd_wait_volume": "64",
                "snd_wait_pitch": "1000",
            },
        )
        dead = entity_audio.entity_sound_target(
            "vehicle", 1, "dead",
            {
                "snd_explode_sample": "sounds/explode.wav",
                "snd_explode_volume": "100",
            },
        )

        # Not playing yet -> nothing starts.
        controller.sync(False, normal)
        assert voices == []

        # Start playing normal (looping, non-zero gain despite fade_in=20).
        controller.sync(True, normal)
        assert len(voices) == 1
        assert voices[0].played[2] is True
        assert voices[0].played[1] == pytest.approx(100 / 127)

        # Idempotent sync with same target does not restart voice.
        controller.sync(True, normal)
        assert len(voices) == 1
        assert not voices[0].stopped

        # Switching state stops old voice and starts wait.
        controller.sync(True, wait)
        assert voices[0].stopped
        assert len(voices) == 2
        assert voices[1].played[2] is True
        with wave.open(str(voices[1].played[0])) as wav:
            assert wav.getframerate() == 22050 + 1000

        # Changing playback speed restarts looping wait at 2x rate.
        controller.set_speed(2.0)
        assert voices[1].stopped
        assert len(voices) == 3
        with wave.open(str(voices[2].played[0])) as wav:
            assert wav.getframerate() == (22050 + 1000) * 2

        # Dead state plays explode once (non-looping).
        controller.sync(True, dead)
        assert voices[2].stopped
        assert len(voices) == 4
        assert voices[3].played[2] is False

        # Pause stops active sound.
        controller.sync(False, dead)
        assert voices[3].stopped
    finally:
        controller.close()
        bootstrap.set_installation(previous)


@pytest.mark.parametrize("window_cls", [ModelEditorWindow, SnapshotStudioWindow])
def test_model_and_snapshot_play_state_sounds_for_static_models(app, tmp_path, window_cls):
    from tests.test_selection_runtime_v3 import _selection_family

    data = _setup_test_data(tmp_path)
    previous = bootstrap.installation()
    bootstrap.set_installation(GameInstallation(data, {}))
    voices = []
    window = window_cls()
    try:
        controller = window._entity_sound_controller()
        controller.player._voice_factory = lambda: voices.append(_FakeVoice()) or voices[-1]

        entity = GameObject(
            "vehicle",
            5,
            data / "Scripts" / "Vehicles.cfg",
            {
                "name": "Marauder",
                "vp_normal": "173",
                "vp_wait": "174",
                "vp_dead": "175",
                "snd_normal_sample": "sounds/normal.wav",
                "snd_normal_volume": "80",
                "snd_wait_sample": "sounds/wait.wav",
                "snd_wait_volume": "70",
                "snd_explode_sample": "sounds/explode.wav",
                "snd_explode_volume": "120",
            },
        )
        other = GameObject(
            "building",
            10,
            data / "Scripts" / "Buildings.cfg",
            {
                "name": "Power",
                "sec_type": "1",
                "snd_normal_sample": "sounds/normal.wav",
                "snd_normal_volume": "60",
            },
        )
        normal_path = data / "Models" / "marauder_normal.base"
        wait_path = data / "Models" / "marauder_wait.base"
        dead_path = data / "Models" / "marauder_dead.base"
        choices_map = {
            ("vehicle", 5): [
                VisualChoice("Normal — BASE", normal_path, state="normal"),
                VisualChoice("Wait — BASE", wait_path, state="wait"),
                VisualChoice("Dead — BASE", dead_path, state="dead"),
            ],
            ("building", 10): [
                VisualChoice("Sector slot 1 — Intact", data / "Models" / "power_intact.base", state="intact"),
                VisualChoice("Sector slot 1 — Damaged", data / "Models" / "power_dmg.base", state="damaged"),
            ],
        }

        def fake_load(path, *_args, **_kwargs):
            family, _obj, _model = _selection_family()
            family.base_path = Path(path)
            return family

        with patch("studio.assets.catalog.visual_choices",
                   side_effect=lambda obj, _set: choices_map[(obj.kind, obj.object_id)]), \
             patch("studio.workbench.window.load_asset_family", side_effect=fake_load):
            with QSignalBlocker(window.entity_browser.set_combo):
                window.entity_browser.set_combo.clear()
                window.entity_browser.set_combo.addItem("Set 1", 1)
            window.entity_browser.objects = [entity, other]
            window.entity_browser.fill()

            # Select Marauder: no auto-play on selection, but Play & Speed are enabled without VANM.
            window._entity_selected(entity)
            assert not window.viewport.has_animation
            assert window.play_button.isEnabled()
            assert not window.step_button.isEnabled()
            assert window.speed_spin.isEnabled()
            assert not window.play_button.isChecked()
            assert voices == []

            # Enter / Play starts normal looping sound.
            window.entity_browser._toggle_playback(window)
            assert window.play_button.isChecked()
            assert len(voices) == 1
            assert voices[0].played[2] is True

            # Switching State dropdown while playing switches to wait sound.
            window.entity_state.setCurrentIndex(1)
            assert window.play_button.isChecked()
            assert voices[0].stopped
            assert len(voices) == 2
            assert voices[1].played[2] is True

            # Switching State dropdown to Dead plays explode (one-shot).
            window.entity_state.setCurrentIndex(2)
            assert voices[1].stopped
            assert len(voices) == 3
            assert voices[2].played[2] is False

            # Selecting another entity stops playback and switches context.
            window._entity_selected(other)
            assert voices[2].stopped
            assert not window.play_button.isChecked()
            assert window.play_button.isEnabled()

            # Play Intact building -> plays normal sound; Damaged -> no sound/anim, stops & disables Play.
            window.play_button.setChecked(True)
            assert len(voices) == 4
            assert voices[3].played[2] is True
            window.entity_state.setCurrentIndex(1)
            assert voices[3].stopped
            assert not window.play_button.isChecked()
            assert not window.play_button.isEnabled()
    finally:
        window.close()
        bootstrap.set_installation(previous)


def test_entity_designer_plays_unit_state_sound_and_silences_on_fx_tab(app, tmp_path):
    from tests.test_selection_runtime_v3 import _selection_family

    data = _setup_test_data(tmp_path)
    scripts = data / "Scripts"
    vehicles_cfg = scripts / "Vehicles.cfg"
    vehicles_cfg.write_text(
        "new_vehicle 5\n"
        "    name = Marauder\n"
        "    model = plane\n"
        "    base_normal = Data/Models/m_norm.base\n"
        "    vp_normal = 10\n"
        "    vp_wait = 11\n"
        "    vp_dead = 12\n"
        "    snd_normal_sample = sounds/normal.wav\n"
        "    snd_normal_volume = 100\n"
        "    snd_wait_sample = sounds/wait.wav\n"
        "    snd_wait_volume = 90\n"
        "    snd_explode_sample = sounds/explode.wav\n"
        "    snd_explode_volume = 120\n"
        "end\n",
        encoding="utf-8",
    )
    (data / "Models").mkdir(parents=True)
    base_file = data / "Models" / "m_norm.base"
    base_file.write_bytes(b"")

    previous = bootstrap.installation()
    bootstrap.set_installation(GameInstallation(data, {"scripts": scripts, "models": data / "Models"}))
    voices = []
    window = CollisionEditorWindow()
    try:
        controller = window._entity_sound_controller()
        controller.player._voice_factory = lambda: voices.append(_FakeVoice()) or voices[-1]

        def fake_load_family(_path, setbas=None):
            family, _obj, _model = _selection_family()
            family.base_path = base_file
            return family

        entity = GameObject(
            "vehicle",
            5,
            vehicles_cfg,
            {
                "name": "Marauder",
                "base_normal": "Data/Models/m_norm.base",
                "vp_normal": "10",
                "vp_wait": "11",
                "vp_dead": "12",
                "snd_normal_sample": "sounds/normal.wav",
                "snd_normal_volume": "100",
                "snd_wait_sample": "sounds/wait.wav",
                "snd_wait_volume": "90",
                "snd_explode_sample": "sounds/explode.wav",
                "snd_explode_volume": "120",
            },
            bodies=[vehicles_cfg.read_text(encoding="utf-8").splitlines()[1:-1][0]],
            body_sources=[(vehicles_cfg, 0, 15)],
        )
        # Re-read using catalog loader so bodies/body_sources match exactly.
        from studio.assets.catalog import load_game_objects
        loaded_entity = load_game_objects(bootstrap.installation())[0]

        with patch.object(window, "_load_family", side_effect=fake_load_family), \
             patch("entity_designer.script_model.load_asset_family", side_effect=fake_load_family), \
             patch("studio.assets.catalog.set_assets",
                   return_value=SimpleNamespace(setbas_path=None)):
            window.game_object_browser.objects = [loaded_entity]
            window.game_object_browser.fill()
            assert window._open_game_object(loaded_entity)

            # Inject extra visual states for the unit to verify state switching.
            window._model_state_vps = {"wait": 11, "dead": 12}
            with patch.object(window, "_owner_for_vp", return_value="root"):
                window._fill_model_state_combo()
                window._sync_animation_controls()

                assert not window.viewport.has_animation
                assert window.play_button.isEnabled()
                assert not window.play_button.isChecked()
                assert voices == []

                # Play Normal state sound.
                window.play_button.setChecked(True)
                assert len(voices) == 1
                assert voices[0].played[2] is True

                # Switch state to Wait while Play is active.
                window.toolbar_model_state_combo.setCurrentIndex(
                    window.toolbar_model_state_combo.findData("wait"))
                assert voices[0].stopped
                assert len(voices) == 2
                assert voices[1].played[2] is True

                # Entering Visuals & FX stops entity state sound; leaving restores it.
                window.properties_tabs.setCurrentIndex(window.fx_tab_index)
                assert voices[1].stopped

                window.properties_tabs.setCurrentIndex(window.collision_tab_index)
                assert len(voices) == 3
                assert voices[2].played[2] is True

                # Switch to Dead -> plays explode once.
                window.toolbar_model_state_combo.setCurrentIndex(
                    window.toolbar_model_state_combo.findData("dead"))
                assert voices[2].stopped
                assert len(voices) == 4
                assert voices[3].played[2] is False
    finally:
        window.close()
        bootstrap.set_installation(previous)
