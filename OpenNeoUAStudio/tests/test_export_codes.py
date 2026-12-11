"""Every export names the BASE, its skeletons and its animations with one fresh code."""

import shutil
from pathlib import Path

import pytest

from studio.assets.family import load_asset_family
from studio.exchange.export_codes import codify_stage, new_code, rename_references

MODELS = Path(__file__).resolve().parents[2] / "Data" / "Models" / "Base"


def _loose_models():
    for base in sorted(MODELS.glob("New/**/*.BASE")):
        if list(base.parent.glob("*.sklt")):
            yield base


def test_new_code_is_a_letter_and_five_letters_or_digits(tmp_path):
    (tmp_path / "A24721.BASE").write_bytes(b"")
    codes = {new_code(tmp_path) for _ in range(50)}
    assert len(codes) == 50 and all(len(c) == 6 and c[0].isalpha() and c.isalnum() for c in codes)
    assert "A24721" not in codes


def test_codify_stage_renames_files_and_the_base_cites_them(tmp_path):
    source = next(_loose_models(), None)
    if source is None:
        pytest.skip("no loose BASE with a skeleton in Models/Base/New")
    base = tmp_path / source.name
    shutil.copy2(source, base)
    skeleton = next(source.parent.glob("*.sklt"))
    shutil.copy2(skeleton, tmp_path / skeleton.name)
    before = load_asset_family(source)
    cited = before.root_object.base_object.skeleton_name
    if Path(cited.replace("\\", "/")).name.casefold() != skeleton.name.casefold():
        pytest.skip("the first skeleton beside the BASE is not the cited one")
    mapping = codify_stage(base, [tmp_path / skeleton.name], [], code="K7F3Q2")
    assert mapping[base].name == "K7F3Q2.BASE"
    assert mapping[tmp_path / skeleton.name].name == "K7F3Q2.sklt"
    assert sorted(path.name for path in tmp_path.iterdir()) == ["K7F3Q2.BASE", "K7F3Q2.sklt"]
    after = load_asset_family(tmp_path / "K7F3Q2.BASE")
    assert after.root_object.skeleton is not None
    assert after.root_object.skeleton.polygons == before.root_object.skeleton.polygons


def test_several_files_of_a_kind_are_numbered(tmp_path):
    base = tmp_path / "x.BASE"
    source = next(_loose_models(), None)
    if source is None:
        pytest.skip("no loose BASE")
    shutil.copy2(source, base)
    files = []
    for name in ("one.ANM", "two.ANM"):
        (tmp_path / name).write_bytes(b"x")
        files.append(tmp_path / name)
    mapping = codify_stage(base, [], files, code="ABC123")
    assert [mapping[f].name for f in files] == ["ABC123_1.ANM", "ABC123_2.ANM"]


def test_rename_references_only_touches_whole_file_names():
    from studio.exchange.export_codes import _build, _parse
    body = b"\x00\x01\x00\x06\x00\x00GENQ4-1.ANM\x00"
    data = _build(["F", b"BANI", [["C", b"STRC", body]]])
    out = rename_references(data, {"GENQ4-1.ANM": "A1B2C3.ANM"})
    assert b"A1B2C3.ANM" in out and b"GENQ4-1" not in out
    other = _build(["F", b"BANI", [["C", b"STRC", b"\x00xGENQ4-1.ANMx\x00"]]])
    assert rename_references(other, {"GENQ4-1.ANM": "A1B2C3.ANM"}) == other
