import os
from pathlib import Path
import tempfile

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("NME_GAME_DATA", str(Path(__file__).resolve().parents[1] / "Data"))

from PySide6.QtWidgets import QApplication
from tests.test_collision_editor import _family
from entity_designer import CollisionEditorWindow
from studio.assets.visproto import EmbeddedVPEntry, EmbeddedVPSet, VPEntry, VPTable

app = QApplication.instance() or QApplication([])

def run(text):
    window = CollisionEditorWindow()
    family = _family()
    window.family = family
    temp = tempfile.TemporaryDirectory()
    root = Path(temp.name)
    set_bas = root / "SET.BAS"
    set_bas.write_bytes(b"placeholder")
    script = root / "Vehicles.cfg"
    script.write_text(text, encoding="utf-8")
    window._vp_embedded = EmbeddedVPSet(
        source_path=set_bas,
        container_source_offset=0,
        entries=(
            EmbeddedVPEntry(0, "Root.base", "models/root.sklt"),
            EmbeddedVPEntry(1, "Kid.base", "models/kid.sklt"),
        ))
    window._vp_table = VPTable((VPEntry(0, "Root.base"), VPEntry(1, "Kid.base")))
    window._vp_table_source = "embedded test"
    window._fill_models(family)
    ok = window.open_vehicle_script(script, object_id=1, object_kind="new_vehicle")
    print("ok", ok, "changed", window._changed_script_tabs())
    print("project path", repr(window.project.collision_shape_path))
    print("baseline path", repr(window._baseline_project().collision_shape_path))
    print("wait/fire", repr(window.project.collision_shape_wait_path), repr(window.project.collision_shape_fire_path))
    window._modified = False
    window.close()
    temp.cleanup()

def test_repro():
    run("new_vehicle 1\n name = Test\n vp_normal = 0\n radius = 10\n collision_shape_default = Data/Collisions/Static.collision\nend\n")
    run("new_vehicle 1\n name = Test\n vp_normal = 0\n radius = 10\n collision_shape = Data/Collisions/Static.collision\nend\n")
    run("new_vehicle 1\n name = Test\n vp_normal = 0\n radius = 10\n collision_shape_normal = Data/Collisions/Static.collision\nend\n")
