"""Tests for the Sector Editor Buildings tab and vanilla/OpenNeoUA building script store."""

from __future__ import annotations

from pathlib import Path

from sector_editor.building_store import (
    BuildingGun,
    BuildingRecord,
    delete_building,
    format_building_block,
    load_buildings,
    load_vehicle_choices,
    save_building,
)
from sector_editor.buildings_editor import BuildingBrowserWidget, BuildingEditorWidget


def test_vanilla_scr_roundtrip_without_creating_cfg(tmp_path: Path):
    scripts = tmp_path / "Scripts"
    scripts.mkdir()
    (scripts / "startup.scr").write_text("include build.scr\n", encoding="utf-8")
    (scripts / "build.scr").write_text(
        "; Vanilla buildings\n"
        "new_building 1\n"
        "    model = kraftwerk\n"
        "    name = Power_Station\n"
        "    sec_type = 20\n"
        "    enable = 1\n"
        "    energy = 50000\n"
        "    power = 100\n"
        "    sbact_act = 0\n"
        "    sbact_vehicle = 95\n"
        "    sbact_pos_x = 10\n"
        "    sbact_pos_y = -80\n"
        "    sbact_pos_z = -20\n"
        "    sbact_dir_x = 0\n"
        "    sbact_dir_y = 0\n"
        "    sbact_dir_z = 1\n"
        "end\n",
        encoding="utf-8",
    )

    records, default_source = load_buildings(scripts)
    assert default_source == "build.scr"
    assert 1 in records
    rec = records[1]
    assert rec.model == "kraftwerk"
    assert rec.sec_type == 20
    assert len(rec.guns) == 1
    assert rec.guns[0].vehicle == 95
    assert rec.guns[0].pos == (10.0, -80.0, -20.0)

    # Modify and save back to build.scr — never creates Buildings.cfg
    rec.power = 150
    rec.guns.append(BuildingGun(vehicle=96, pos=(-10.0, -90.0, 15.0), direction=(1.0, 0.0, 0.0)))
    saved = save_building(scripts, rec, original_id=1)
    assert saved == scripts / "build.scr"
    assert not (scripts / "Buildings.cfg").exists()

    reloaded, _ = load_buildings(scripts)
    assert reloaded[1].power == 150
    assert len(reloaded[1].guns) == 2
    assert reloaded[1].guns[1].vehicle == 96
    # Vanilla-safe output omits OpenNeoUA-only keys when unset
    block_text = format_building_block(reloaded[1])
    assert "production_cost" not in block_text
    assert "building_time" not in block_text


def test_openneoua_cfg_add_and_delete(tmp_path: Path):
    scripts = tmp_path / "Scripts"
    scripts.mkdir()
    (scripts / "Startup.cfg").write_text("include Buildings.cfg\ninclude Vehicles.cfg\n", encoding="utf-8")
    (scripts / "Buildings.cfg").write_text("new_building 1\n    model = building\n    sec_type = 5\nend\n", encoding="utf-8")
    (scripts / "Vehicles.cfg").write_text("new_vehicle 95\n    model = gun\n    name = Flak_A\nend\n", encoding="utf-8")

    vehicles = load_vehicle_choices(scripts)
    assert vehicles == [(95, "Flak A", True)]

    records, default_source = load_buildings(scripts)
    assert default_source == "Buildings.cfg"
    new_rec = BuildingRecord(
        id=2,
        source=default_source,
        name="Radar_Post",
        model="radar",
        sec_type=12,
        sector_file="Data/Models/Sector/Custom/Custom.sector",
        enabled_factions=[1, 6],
        energy=40000,
        radar=3,
        production_cost=1200,
        building_time=4.5,
        guns=[BuildingGun(vehicle=95, pos=(0.0, -75.0, 0.0), direction=(0.0, 0.0, 1.0))],
    )
    save_building(scripts, new_rec, original_id=None)
    reloaded, _ = load_buildings(scripts)
    assert 2 in reloaded
    assert reloaded[2].sector_file == "Data/Models/Sector/Custom/Custom.sector"
    assert reloaded[2].sec_type == 12
    assert reloaded[2].radar == 3
    assert reloaded[2].production_cost == 1200

    delete_building(scripts, reloaded[2])
    after_del, _ = load_buildings(scripts)
    assert 2 not in after_del
    assert 1 in after_del


def test_building_editor_widget_flak_and_fields():
    from PySide6.QtWidgets import QApplication
    _app = QApplication.instance() or QApplication([])
    editor = BuildingEditorWidget()
    editor.set_sector_choices([(0, "Empty"), (20, "Power")])
    editor.set_vehicle_choices([(95, "Flak A", True)])

    rec = BuildingRecord(id=10, source="build.scr", name="Defense_Hub", model="defcenter", sec_type=20, energy=60000)
    editor.load_record(rec)
    editor._add_flak()
    editor.set_selected_flak_position(25.0, -90.0, -15.0)
    collected = editor.collect_record()
    assert collected is not None
    assert collected.id == 10
    assert collected.sec_type == 20
    assert len(collected.guns) == 1
    assert collected.guns[0].pos == (25.0, -90.0, -15.0)

    browser = BuildingBrowserWidget()
    browser.set_buildings({10: collected})
    assert browser.current_building_id() == 10
    editor.close()
    browser.close()
