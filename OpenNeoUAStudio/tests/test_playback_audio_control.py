import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from pathlib import Path
import pytest
from PySide6.QtWidgets import QApplication, QToolBar

from entity_designer.editor import CollisionEditorWindow
from entity_designer.fx_audio import pcm_wav
from entity_designer.fx_panel import DestructionFxPanel
from map_editor import bootstrap
from map_editor.core.game_installation import GameInstallation
from map_editor.ui.main_window import MainWindow as MapEditorWindow
from model_editor.window import ModelEditorWindow
from sector_editor.window import SectorEditorWindow
from snapshot_studio.window import SnapshotStudioWindow
from studio.assets.catalog import GameObject, VisualChoice
from studio.ui.playback_controls import (
    DEFAULT_AUDIO_VOLUME,
    PlaybackAudioControl,
    studio_audio_state,
)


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


def test_audio_control_starts_at_50_percent_and_syncs_mute(app):
    state = studio_audio_state()
    state.set_volume(DEFAULT_AUDIO_VOLUME)
    state.set_muted(False)

    a = PlaybackAudioControl()
    b = PlaybackAudioControl()
    try:
        assert a.volume() == 50
        assert a.volume_slider.value() == 50
        assert a.volume_label.text() == "50%"
        assert not a.is_muted()
        assert a.effective_gain() == pytest.approx(0.50)

        a.volume_slider.setValue(80)
        assert b.volume_slider.value() == 80
        assert b.volume_label.text() == "80%"
        assert b.effective_gain() == pytest.approx(0.80)

        a.mute_button.setChecked(True)
        assert b.is_muted()
        assert b.volume_label.text() == "Mute"
        assert b.effective_gain() == 0.0
        # Slider keeps its numeric position so unmuting restores 80%.
        assert b.volume_slider.value() == 80

        b.mute_button.setChecked(False)
        assert not a.is_muted()
        assert a.volume_label.text() == "80%"
        assert a.effective_gain() == pytest.approx(0.80)
    finally:
        a.close()
        b.close()


@pytest.mark.parametrize("window_cls", [
    ModelEditorWindow,
    SnapshotStudioWindow,
    CollisionEditorWindow,
    SectorEditorWindow,
])
def test_playback_editors_place_audio_control_next_to_play(app, window_cls):
    window = window_cls()
    try:
        assert hasattr(window, "audio_control")
        assert isinstance(window.audio_control, PlaybackAudioControl)
        assert window.audio_control.isEnabled()
        assert window.audio_control.volume_slider.value() == 50
        assert not window.audio_control.is_muted()

        if window_cls is SnapshotStudioWindow:
            row = window.play_button.parentWidget().layout().itemAt(0).layout()
            # Walk layouts to find vanm_row containing play_button
            found = None
            box_layout = window.play_button.parentWidget().layout()
            for i in range(box_layout.count()):
                sub = box_layout.itemAt(i).layout()
                if sub is not None and sub.indexOf(window.play_button) >= 0:
                    found = sub
                    break
            assert found is not None
            assert found.indexOf(window.audio_control) == found.indexOf(window.step_button) + 1
            assert found.indexOf(window.speed_spin) > found.indexOf(window.audio_control)
        else:
            bars = [window.animation_toolbar] if hasattr(window, "animation_toolbar") else window.findChildren(QToolBar)
            target_bar = next(b for b in bars if any(b.widgetForAction(a) is window.play_button for a in b.actions()))
            widgets = [target_bar.widgetForAction(a) for a in target_bar.actions()]
            play_i = widgets.index(window.play_button)
            step_i = widgets.index(window.step_button)
            audio_i = widgets.index(window.audio_control)
            speed_i = widgets.index(window.speed_spin)
            assert play_i < step_i < audio_i < speed_i
        window.resize(1920, 900)
        window.show()
        app.processEvents()
        app.processEvents()
        assert window.audio_control.width() <= 155
        step_right = window.step_button.geometry().right()
        audio_left = window.audio_control.geometry().left()
        assert 0 <= audio_left - step_right <= 12
        mute_right = window.audio_control.mute_button.geometry().right()
        slider_left = window.audio_control.volume_slider.geometry().left()
        slider_right = window.audio_control.volume_slider.geometry().right()
        label_left = window.audio_control.volume_label.geometry().left()
        assert 0 <= slider_left - mute_right <= 8
        assert 0 <= label_left - slider_right <= 8
    finally:
        window.close()


def test_map_editor_has_audio_toolbar_synced_with_music_action(app):
    win = MapEditorWindow()
    try:
        assert hasattr(win, "audio_control")
        assert win.audio_control.volume_slider.value() == 50
        assert win.music_preview.audio.volume() == pytest.approx(0.50, abs=0.01)
        assert not win.music_action.isChecked()

        win.audio_control.volume_slider.setValue(25)
        assert win.music_preview.audio.volume() == pytest.approx(0.25, abs=0.01)

        win.audio_control.mute_button.setChecked(True)
        assert win.music_action.isChecked()
        assert not win.music_preview.enabled

        win.music_action.setChecked(False)
        assert not win.audio_control.is_muted()
        assert win.music_preview.enabled
    finally:
        win.close()


def test_live_volume_slider_scales_active_entity_and_fx_voices(app, tmp_path):
    data = tmp_path / "Data"
    (data / "Sounds").mkdir(parents=True)
    (data / "Scripts").mkdir(parents=True)
    (data / "Sets" / "Set1" / "Objects").mkdir(parents=True)
    (data / "OpenNeoUA.ini").write_text("audio.volume = 127\n", encoding="utf-8")
    wav = data / "Sounds" / "loop.wav"
    wav.write_bytes(pcm_wav(22050, 1, b"\x00\x10" * 200))

    previous = bootstrap.installation()
    bootstrap.set_installation(GameInstallation(data, {}))
    voices = []
    window = ModelEditorWindow()
    panel = DestructionFxPanel()
    try:
        from studio.assets.catalog import VisualChoice

        controller = window._entity_sound_controller()
        controller.player._voice_factory = lambda: voices.append(_FakeVoice()) or voices[-1]
        entity = GameObject(
            "vehicle", 1, data / "Scripts" / "Vehicles.cfg",
            {"name": "Tank", "vp_normal": "10", "snd_normal_sample": "sounds/loop.wav", "snd_normal_volume": "127"},
        )
        window._entity_model_active = True
        window._current_entity = entity
        window._loaded_entity_choice = VisualChoice("Normal — BASE", data / "Models" / "tank.base", state="normal")
        window._model_state = "normal"
        window.play_button.setEnabled(True)
        window.play_button.setChecked(True)

        assert len(voices) == 1
        assert voices[0].volume == pytest.approx(0.50)

        window.audio_control.volume_slider.setValue(20)
        assert voices[0].volume == pytest.approx(0.20)
        assert panel.sound.user_gain == pytest.approx(0.20)

        window.audio_control.mute_button.setChecked(True)
        assert voices[0].stopped
        assert panel.mute_button.isChecked()
        assert panel.volume_slider.value() == 20

        window.audio_control.mute_button.setChecked(False)
        assert len(voices) == 2
        assert voices[1].volume == pytest.approx(0.20)
    finally:
        panel.close()
        window.close()
        bootstrap.set_installation(previous)
