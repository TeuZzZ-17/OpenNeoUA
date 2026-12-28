"""OpenNeoUA Studio MCP server: model inspection, rendering and editing for AI assistants.

Start: python -m studio_mcp.server   (stdio transport)

Tools come in two groups: fixed tools written here (inspect, render, export, undo ...) and one tool per
modeling operation of ``edit.OPS``, generated below so the operation list has a single source of truth.
"""

from __future__ import annotations

import inspect
import io
import json
import hashlib
import math
import os
import shutil
import subprocess
import sys
import tempfile
import traceback
import uuid
from pathlib import Path
from typing import Annotated, Any

try:  # mcp 2.x
    from mcp.server.mcpserver import Image, MCPServer as _Server
except ImportError:  # mcp 1.x
    from mcp.server.fastmcp import FastMCP as _Server, Image

from PIL import Image as PilImage, ImageDraw
from pydantic import Field

from studio_mcp import analysis, core, edit, guide, history, lookup, sets, textures, wire
from studio_mcp.loose import resolve_base
from studio_mcp.select import select_points, select_polygons, view_of_object

INSTRUCTIONS = """OpenNeoUA Studio tools for Urban Assault 3D models, HUD wireframes, textures, sets and sectors
(inspect, render, EDIT, undo). FIRST call studio_help() (or 'design', 'wireframe', 'sets', 'textures', 'game', 'ops', 'set_ops').
Sources: 'set1:77' (VP number from studio_list_vp), 'set1:VPwGLID2' (object name) or a path to a .BASE file
(absolute, or relative to the game Data folder). Editing a Set.BAS model needs a loose copy: studio_export_model first
(or studio_new_model for a brand-new design). Coordinates: x right, y DOWN (negative = up), z forward.
Writes are limited to Data/Models, Data/Wireless, Data/Sets and Data/Collisions; every edit keeps an undo snapshot.
Several edits can be chained atomically with studio_edit_batch / studio_wire_edit / studio_set_edit.
Any question on script parameters, units, weapons, buildings, atmospheric effects or levels: studio_find_param, studio_script, studio_level
(short answers) instead of opening the guide or Data/Scripts, which are huge."""

mcp = _Server("openneoua-studio", instructions=INSTRUCTIONS)

MODEL_HELP = "Loose model: the .BASE path (or a folder with exactly one .BASE); relative paths start at the game Data folder"
SELECTOR_HELP = "Selector (see studio_help('selectors')): list of indices, or a dict of conditions; omit for everything"


def _json(value) -> str:
    return json.dumps(value, indent=1, ensure_ascii=False)


def _guard(function, *args, **kwargs) -> str:
    """Run a tool body and turn errors into a readable message (a failed edit never leaves a half-written model)."""
    try:
        return _json(function(*args, **kwargs))
    except core.McpToolError as exc:
        return "ERROR: " + str(exc)
    except Exception as exc:  # unexpected: say what happened instead of killing the server
        print(traceback.format_exc(), file=sys.stderr)
        return f"ERROR (unexpected, nothing was written): {type(exc).__name__}: {exc}"


# --- guide, discovery -------------------------------------------------------------------


@mcp.tool()
def studio_help(topic: str = "start") -> str:
    """Manual for modeling, wireframes, textures, sets/sectors and game data lookups with this server.
    Topics: start, design, conventions, selectors, uv, recipes, wireframe, ops, sets, set_ops, textures, game, all."""
    return guide.help_text(topic)


@mcp.tool()
def studio_status() -> str:
    """Show the game Data folder, the sets found and where writes are allowed."""
    return _guard(lambda: {"data_root": str(core.data_root()), "sets": core.list_sets(),
                           "writable_roots": [str(p) for p in core.writable_roots()]})


@mcp.tool()
def studio_find_param(
        query: Annotated[str, Field(description="Parameter name or words, e.g. 'crater_radius' or 'homing speed'")] = "",
        section: Annotated[str, Field(description="Only chapters containing this text, e.g. 'Weapons', 'World.ini'")] = "",
        limit: int = 12) -> str:
    """Search the OpenNeoUA parameter guide (scripts, ini files, levels): syntax, range, default and guide line.
    Exact names come first, then names and descriptions containing all the words."""
    return _guard(lookup.find_params, query, section, limit)


@mcp.tool()
def studio_script(
        kind: Annotated[str, Field(description="vehicle, weapon, building, buff, debuff, field, atmospheric_effect, superitem, ability, decal")],
        which: Annotated[str, Field(description="id, part of the name, 'key' (has it) or 'key=value'; empty = all")] = "",
        keys: Annotated[list[str] | None, Field(description="Only these values, e.g. ['energy', 'speed']")] = None,
        full: Annotated[bool, Field(description="Whole text of every match (one match is always whole)")] = False,
        limit: int = 60) -> str:
    """Read definitions from Data/Scripts/*.cfg: list them, compare a few values, or show one block with its lines."""
    return _guard(lookup.find_definitions, kind, which, keys, full, limit)


@mcp.tool()
def studio_level(
        level: Annotated[str, Field(description="Name (L0101), number (1) or path of an .ldf file")],
        check: Annotated[bool, Field(description="Also run the Map Editor's map checks (about 2 seconds)")] = True) -> str:
    """Summary of a level (set, size, owners, buildings, host stations, gates) and the problems the Map Editor finds."""
    def run():
        report = lookup.level_report(level)
        if check:
            result = _run_worker({"level": report["file"]}, _render_dir(), 300, "studio_mcp.level_worker")
            report["checks"] = result if not result.pop("ok") else {k: result[k] for k in ("issue_count", "issues")}
        return report
    return _guard(run)


@mcp.tool()
def studio_list_vp(set_name: str = "set1", text_filter: str = "") -> str:
    """List the visual prototypes (VP numbers) of a set, optionally filtered by text (e.g. 'GLID')."""
    return _guard(lambda: core.list_vp(set_name, text_filter))


@mcp.tool()
def studio_list_models(text_filter: str = "", limit: int = 200) -> str:
    """List the loose .BASE models under Data/Models (paths as used in the game scripts), e.g. text_filter='DEAD'."""
    return _guard(lambda: core.list_models(text_filter, limit))


# --- reading ----------------------------------------------------------------------------


@mcp.tool()
def studio_describe_model(source: str, set_hint: str = "") -> str:
    """Summarize a model: objects, point/polygon counts, size, textures and material blocks."""
    return _guard(lambda: core.describe(core.resolve_source(source, set_hint)))


@mcp.tool()
def studio_materials(source: str, set_hint: str = "") -> str:
    """List the material blocks (texture, shading, polygon count, UV box, a sample polygon to copy) and which
    blocks accept new polygons."""
    return _guard(lambda: analysis.materials(core.resolve_source(source, set_hint)))


@mcp.tool()
def studio_get_geometry(source: str, owner_path: str = "", set_hint: str = "",
                        points: Annotated[Any, Field(description=SELECTOR_HELP)] = None,
                        polygons: Annotated[Any, Field(description=SELECTOR_HELP)] = None,
                        with_uvs: bool = False, precision: int = 3) -> str:
    """Points and polygons (with their material block, optionally UVs) of a model's skeleton. Pass selectors in
    `points` / `polygons` to get only part of a big model."""
    return _guard(lambda: core.geometry(core.resolve_source(source, set_hint), owner_path, points, polygons,
                                        with_uvs, precision))


@mcp.tool()
def studio_select(source: str, points: Annotated[Any, Field(description=SELECTOR_HELP)] = None,
                  polygons: Annotated[Any, Field(description=SELECTOR_HELP)] = None, set_hint: str = "") -> str:
    """Test a selector: which point and/or polygon indices does it hit? Returns counts, indices, bounding box."""
    def run():
        obj = analysis._object(core.resolve_source(source, set_hint))
        view = view_of_object(obj)
        result = {}
        if points is not None:
            ids = select_points(points, view)
            result["points"] = {"count": len(ids), "indices": ids[:400],
                                "bbox": edit.meshmath.bbox([view.points[i] for i in ids])}
        if polygons is not None:
            ids = select_polygons(polygons, view)
            used = sorted({i for pid in ids for i in view.polygons[pid]})
            result["polygons"] = {"count": len(ids), "ids": ids[:400],
                                  "bbox": edit.meshmath.bbox([view.points[i] for i in used])}
        if not result:
            raise core.McpToolError("give `points` and/or `polygons`")
        return result
    return _guard(run)


@mcp.tool()
def studio_effects(source: str, set_hint: str = "") -> str:
    """List a model's ANM elements (flames/smoke planes, with the index studio_add_fx/studio_delete_fx use),
    particle emitters (block + anchor point) and animated polygons."""
    return _guard(lambda: analysis.effects(core.resolve_source(source, set_hint)))


@mcp.tool()
def studio_list_textures(source: str, name_filter: str = "", set_hint: str = "") -> str:
    """Textures available to a model (loaded ones and every decodable bitmap of its set), for studio_set_texture."""
    return _guard(lambda: analysis.textures(core.resolve_source(source, set_hint), name_filter))


@mcp.tool()
def studio_analyze_model(source: str, set_hint: str = "") -> str:
    """Quality report: polygons without area, doubled points, inside-out solids, non-flat/non-convex polygons,
    missing materials, UV problems, symmetry. 'problems' must be fixed, 'warnings' are worth a look."""
    return _guard(lambda: analysis.analyze(core.resolve_source(source, set_hint)))


@mcp.tool()
def studio_compare_models(first: str, second: str, set_hint: str = "") -> str:
    """Compare two models (e.g. the original and your edit): size, counts, moved points or added/removed polygons."""
    return _guard(lambda: analysis.compare(core.resolve_source(first, set_hint), core.resolve_source(second, set_hint)))


@mcp.tool()
def studio_validate_model(source: str, set_hint: str = "") -> str:
    """Check a model: loads, skeleton found, every polygon has a material, no broken point references."""
    return _guard(lambda: core.validate(core.resolve_source(source, set_hint)))


@mcp.tool()
def studio_generate_collision(script: str, object_id: int, kind: str = "vehicle", quality: str = "low",
                              set_name: str = "set1", file_name: str = "") -> str:
    """Generate a unit's collision shape exactly like Studio's Entity Designer "Generate" button (same geometry
    parts, CoACD, quality low/normal/high): script = 'Scripts/Vehicles.cfg' or 'Scripts/Weapons.cfg', object_id =
    the new_vehicle/new_weapon number, kind = vehicle/weapon. Writes Data/Collisions/<file_name or unit name>.collision
    and returns the script line to add. Never hand-build .collision files: they differ from what the user generates."""
    def run():
        if kind not in ("vehicle", "weapon"):
            raise core.McpToolError("kind must be 'vehicle' or 'weapon'")
        if file_name and (Path(file_name).name != file_name or not file_name.lower().endswith(".collision")):
            raise core.McpToolError("file_name must be a plain name ending in .collision")
        out_dir = core.ensure_writable(core.under_data("Collisions"))
        work = _render_dir()
        request = {"script": str(core.resolve_existing(script)), "object_id": int(object_id),
                   "object_kind": f"new_{kind}", "quality": quality, "file_name": file_name,
                   "set_bas": core._set_info(set_name)["set_bas"], "out_dir": str(out_dir)}
        result = _run_worker(request, work, 900, "studio_mcp.collision_worker")
        if not result.get("ok"):
            raise core.McpToolError(result.get("error", "collision worker failed"))
        result["script_line"] = f"collision_shape = Data/Collisions/{Path(result['path']).name}"
        return result
    return _guard(run)


@mcp.tool()
def studio_generate_collision_spheres(script: str, object_id: int, kind: str = "weapon",
                                      quality: str = "medium", set_name: str = "set1") -> str:
    """Propose OpenNeoUA collision spheres using Entity Designer's generator.
    Returns editable local x/y/z/radius values and coverage metrics; does not modify the script.
    Quality: low, medium, high or ultra. Inspect the result before applying it."""
    def run():
        if kind not in ("vehicle", "weapon"):
            raise core.McpToolError("kind must be 'vehicle' or 'weapon'")
        if quality not in ("low", "medium", "high", "ultra"):
            raise core.McpToolError("quality must be low, medium, high or ultra")
        request = {"operation": "spheres", "script": str(core.resolve_existing(script)),
                   "object_id": int(object_id), "object_kind": f"new_{kind}",
                   "quality": quality, "set_bas": core._set_info(set_name)["set_bas"]}
        result = _run_worker(request, _render_dir(), 900, "studio_mcp.collision_worker")
        if not result.get("ok"):
            raise core.McpToolError(result.get("error", "sphere worker failed"))
        return result
    return _guard(run)


def _sphere_script_patch(text: str, kind: str, object_id: int, spheres: list) -> str:
    from entity_designer.script_model import patch_script_family

    if not spheres or len(spheres) > 256:
        raise core.McpToolError("provide between 1 and 256 spheres")
    lines = [f"coll_num = {len(spheres)}"]
    for index, sphere in enumerate(spheres):
        if not isinstance(sphere, dict) or set(sphere) != {"x", "y", "z", "radius"}:
            raise core.McpToolError("each sphere must contain x, y, z and radius")
        try:
            x, y, z, radius = (float(sphere[k]) for k in ("x", "y", "z", "radius"))
        except (ValueError, TypeError):
            raise core.McpToolError("sphere coordinates and radius must be numbers")
        if not all(math.isfinite(v) for v in (x, y, z, radius)) or radius <= 0:
            raise core.McpToolError("sphere values must be finite and radius must be positive")
        lines.extend([f"coll_act = {index}", f"coll_xyz = {x:g}|{y:g}|{z:g}",
                      f"coll_radius = {radius:g}"])
    target = f"new_{kind}"
    text = patch_script_family(text, target, object_id, "collision spheres",
                               {"coll_num", "coll_act", "coll_xyz", "coll_radius"}, lines)
    return patch_script_family(text, target, object_id, "collision shape",
                               {"collision_shape"}, [])


@mcp.tool()
def studio_set_collision_spheres(script: str, object_id: int, spheres: list[dict[str, float]],
                                 kind: str = "weapon", expected_sha256: str = "",
                                 dry_run: bool = True) -> str:
    """Set editable OpenNeoUA spheres and remove collision_shape from one weapon.
    Each sphere is {x,y,z,radius} in model coordinates. A dry run returns the proposed
    spheres and current SHA-256. To write, pass dry_run=false and that exact hash."""
    def run():
        from entity_designer.script_model import read_script_file
        if kind != "weapon":
            raise core.McpToolError("only weapon scripts are supported by this operation")
        path = core.resolve_existing(script).resolve()
        try:
            path.relative_to(core.under_data("Scripts").resolve())
        except ValueError:
            raise core.McpToolError("script must be inside Data/Scripts")
        raw = path.read_bytes()
        digest = hashlib.sha256(raw).hexdigest()
        text, encoding, bom = read_script_file(path)
        updated = _sphere_script_patch(text, kind, int(object_id), spheres)
        data = updated.encode(encoding)
        if bom:
            data = b"\xef\xbb\xbf" + data
        if not dry_run:
            if expected_sha256 != digest:
                raise core.McpToolError("script changed or expected_sha256 missing; run a new preview")
            if path.read_bytes() != raw:
                raise core.McpToolError("script changed during preparation")
            fd, temporary = tempfile.mkstemp(prefix=".sphere_edit_", dir=path.parent)
            try:
                with os.fdopen(fd, "wb") as stream:
                    stream.write(data)
                os.replace(temporary, path)
            finally:
                if os.path.exists(temporary):
                    os.unlink(temporary)
        return {"script": str(path), "object_id": object_id, "kind": kind,
                "dry_run": dry_run, "original_sha256": digest,
                "updated_sha256": hashlib.sha256(data).hexdigest(),
                "sphere_count": len(spheres), "spheres": spheres}
    return _guard(run)


def _compare_scene(source: str, compare_with: str, axis: str, set_hint: str) -> tuple[str, str]:
    """A throw-away copy of `source` with `compare_with` pasted beside it, both standing on the same ground,
    so one render shows them at the same scale. Returns (copy, placement note)."""
    if axis not in ("x", "z"):
        raise core.McpToolError("compare_axis must be 'x' (side by side: front/top/iso views) or 'z' (one behind "
                                "the other: left/right/top views)")
    folder = core.work_dir() / f"compare_{uuid.uuid4().hex[:8]}"
    folder.mkdir(parents=True)
    main = core.resolve_source(source, set_hint)
    if main.set_object is not None:
        old = Path(main.set_object.skeleton_name.replace("\\", "/")).stem
        stem = ("Q" if old[0].upper() != "Q" else "Z") + old[1:]
        base = core.export_model(main, str(folder), "COMPARE", stem)["base_file"]
    else:
        for item in main.base_path.parent.iterdir():
            if item.is_file() and item.suffix.lower() in (".base", ".sklt", ".anm", ".ilbm", ".iff"):
                shutil.copy2(item, folder / item.name)
        base = str(folder / main.base_path.name)
    first = core.geometry(core.resolve_source(base, set_hint))["bbox"]
    other = core.geometry(core.resolve_source(compare_with, set_hint))["bbox"]
    along = 0 if axis == "x" else 2
    across = 2 if along == 0 else 0
    gap = 0.15 * max(first["size"][along], other["size"][along], 10.0)
    shift = [0.0, first["max"][1] - other["max"][1], 0.0]          # same ground: equal lowest point (y down)
    shift[along] = first["min"][along] - gap - other["max"][along]
    shift[across] = (first["min"][across] + first["max"][across] - other["min"][across] - other["max"][across]) / 2
    edit.run(base, [{"op": "import_geometry", "source": compare_with, "translate": shift, "exclude_fx": True}],
             label="compare", set_hint=set_hint)
    side = "left (-x)" if axis == "x" else "behind (-z)"
    return base, (f"Same scale: {compare_with} stands {side} of {source}. Size {source} = {first['size']}, "
                  f"{compare_with} = {other['size']} (x wide, y tall, z long).")


@mcp.tool()
def studio_render_model(source: str, views: list[str] | None = None, width: int = 480, height: int = 360,
                        zoom_percent: int = 100, background: str = "#1f2228", set_hint: str = "",
                        highlight_polygons: Annotated[Any, Field(description="Selector of polygons to paint magenta")] = None,
                        label_points: Annotated[Any, Field(description="Selector of points to mark with their index number")] = None,
                        label_polygons: Annotated[Any, Field(description="Selector of polygons to mark with P<id>")] = None,
                        show_wire: bool = False, compare_with: str = "", compare_axis: str = "x") -> list:
    """Render a model with Studio's own textured Retail renderer. Views: iso, iso_left, iso_back, iso_back_left,
    front, back, left, right, top, bottom. Several views come back as one labelled contact sheet.
    highlight_polygons / label_points / label_polygons / show_wire draw on top so you can read indices off the image.
    compare_with='set1:201' shows a reference model next to this one AT THE SAME SCALE (compare_axis 'x' = side by
    side for front/top/iso, 'z' = in a row for left/right): the quickest proportion check for a new design."""
    views = views or ["iso"]
    if not 64 <= width <= 1600 or not 64 <= height <= 1600:
        return ["ERROR: width and height must be between 64 and 1600"]
    compare_note, scene_dir = "", None
    if compare_with:
        if highlight_polygons is not None or label_points is not None or label_polygons is not None:
            return ["ERROR: compare_with cannot be combined with highlight/label overlays (the indices would mix)"]
        try:
            scene, compare_note = _compare_scene(source, compare_with, compare_axis, set_hint)
        except core.McpToolError as exc:
            return ["ERROR: " + str(exc)]
        scene_dir, source = Path(scene).parent, scene
    out_dir = _render_dir()
    request = {"spec": source, "views": views, "size": [width, height], "zoom": zoom_percent,
               "background": background, "out_dir": str(out_dir), "set_hint": set_hint,
               "highlight_polygons": highlight_polygons, "label_points": label_points,
               "label_polygons": label_polygons, "show_wire": show_wire}
    try:
        result = _run_worker(request, out_dir, 180)
    finally:
        if scene_dir is not None:
            shutil.rmtree(scene_dir, ignore_errors=True)
    if not result.get("ok"):
        return ["ERROR: " + result.get("error", "unknown render error")]
    sheet = _contact_sheet(result["images"], width, height)
    sheet_file = out_dir / "sheet.png"
    sheet_file.write_bytes(sheet)
    _prune_renders(out_dir.parent)
    note = (f"Rendered {source} ({result.get('renderer', '')}), views: {', '.join(i['view'] for i in result['images'])}\n"
            f"Image file (for clients that cannot show images): {sheet_file}")
    if result["warnings"]:
        note += "\nWarnings: " + "; ".join(result["warnings"][:4])
    if compare_note:
        note += "\n" + compare_note
    return [note, Image(data=sheet, format="png")]


def _render_dir() -> Path:
    return Path(tempfile.gettempdir()) / "onua_studio_mcp" / f"render_{uuid.uuid4().hex[:8]}"


def _run_worker(request: dict, out_dir: Path, timeout: int, module: str = "studio_mcp.render_worker") -> dict:
    """Run a Qt worker (render_worker.py by default) in its own process (Qt owns its main thread there)."""
    request_file = out_dir.with_suffix(".json")
    request_file.parent.mkdir(parents=True, exist_ok=True)
    request_file.write_text(json.dumps(request), encoding="utf-8")
    try:
        process = subprocess.run([sys.executable, "-m", module, str(request_file)],
                                 cwd=str(core.STUDIO_ROOT), capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        return {"ok": False, "error": f"timed out after {timeout} s"}
    line = next((ln for ln in process.stdout.splitlines() if ln.startswith("RESULT_JSON ")), None)
    if line is None:
        return {"ok": False, "error": "render worker failed:\n" + (process.stderr or process.stdout)[-1500:]}
    return json.loads(line[len("RESULT_JSON "):])


def _prune_renders(folder: Path, keep: int = 20) -> None:
    """Keep only the newest render folders/requests in the work folder.

    Every Studio MCP server shares that folder, so another one may delete an entry while this one is listing it."""
    runs = []
    for path in folder.glob("render_*"):
        try:
            if path.is_dir():
                runs.append((path.stat().st_mtime, path))
        except OSError:
            continue
    for _, old in sorted(runs)[:-keep]:
        shutil.rmtree(old, ignore_errors=True)
        try:
            old.with_suffix(".json").unlink(missing_ok=True)
        except OSError:
            continue


def _contact_sheet(images: list[dict], width: int, height: int, columns: int = 0) -> bytes:
    tiles = [PilImage.open(item["path"]).convert("RGBA") for item in images]
    columns = columns or (1 if len(tiles) == 1 else 2)
    rows = (len(tiles) + columns - 1) // columns
    sheet = PilImage.new("RGBA", (columns * width, rows * height), (31, 34, 40, 255))
    for index, (tile, item) in enumerate(zip(tiles, images)):
        x, y = (index % columns) * width, (index // columns) * height
        sheet.alpha_composite(tile, (x, y))
        if len(tiles) > 1:
            ImageDraw.Draw(sheet).text((x + 6, y + 4), item["view"], fill=(230, 230, 230, 255))
    buffer = io.BytesIO()
    sheet.convert("RGB").save(buffer, format="PNG")
    return buffer.getvalue()


# --- making an editable copy, history -------------------------------------------------------


@mcp.tool()
def studio_new_model(out_dir: str, base_name: str, skeleton_stem: str, donor: str = "") -> str:
    """Start a NEW design: an empty loose model (no polygons) in out_dir, ready for loft / create_primitive /
    add_polygons / import_geometry. skeleton_stem: a new unique name of 6, 7 or 8 characters (e.g. 'VPNBOMB1').
    donor: the Set.BAS object whose material blocks the shell keeps, e.g. 'set3:ST_CITY1' for a sector building
    with that set's facade textures (the stem must then be as long as the donor's skeleton name).
    Writable folders: Data/Models/... for the game, or the server temp folder for drafts."""
    return _guard(lambda: core.new_model(out_dir, base_name, skeleton_stem, donor))


@mcp.tool()
def studio_swatches(faction: str = "") -> list:
    """Named faction texture patches for paint / loft / create_primitive (swatch='ghor.hull'): texture, rect
    and what the original units use them for, plus a picture of every patch (cut from your own Set1 on request,
    not shipped with Studio). faction filters
    (resistance, ghor, taerkasten, mykonian, sulgogar, blacksect)."""
    info = edit.edit_build.describe_swatches(faction)
    result = [_json(info)]
    board = Path(info["board"]) if info["board"] else None
    if board and board.is_file():
        result.append(Image(data=board.read_bytes(), format="png"))
    return result


@mcp.tool()
def studio_export_model(source: str, out_dir: str, base_name: str, skeleton_stem: str) -> str:
    """Copy a Set.BAS model (e.g. 'set1:VPwGLID2') into a loose BASE + skeleton under Data/Models, so it can be
    edited and used with base_dead/base_wait/... in Vehicles.cfg. skeleton_stem must have the same number of
    characters as the original skeleton name (VPWGLID2 -> VPKGLID2) and differ from it."""
    return _guard(lambda: core.export_model(core.resolve_source(source), out_dir, base_name, skeleton_stem))


@mcp.tool()
def studio_clone_loose_model(source: str, out_dir: str, base_name: str, skeleton_stem: str,
                             set_hint: str = "") -> str:
    """Clone a loose single-object BASE, its skeleton and authored loose dependencies to a new folder.

    The new skeleton stem must be unique and the same length as the original. Dependencies must be
    resolved; installed SET.BAS resources remain references and are not extracted. Missing resources
    and existing target folders are refused. Use only authored loose resources in distributable models.
    The original stays untouched and the clone is reloaded and checked before writing the destination.
    """
    return _guard(lambda: core.clone_loose_model(
        core.resolve_source(source, set_hint), out_dir, base_name, skeleton_stem))


def _history_key(model: str) -> Path:
    """Undo stacks belong to a .BASE model, a bare wireframe .SKL file or a texture made by studio_make_texture."""
    path = core.resolve_existing(model)
    return path if path.is_file() and path.suffix.lower() in (".skl", ".ilbm", ".ilb") else resolve_base(model)


@mcp.tool()
def studio_undo(model: Annotated[str, Field(description=MODEL_HELP + " (or a wireframe .SKL)")], steps: int = 1) -> str:
    """Undo the last edit(s) of this model (every write took a snapshot of the BASE and skeleton)."""
    return _guard(lambda: history.undo(_history_key(model), steps))


@mcp.tool()
def studio_redo(model: Annotated[str, Field(description=MODEL_HELP + " (or a wireframe .SKL)")], steps: int = 1) -> str:
    """Redo edits that were undone (until the next new edit)."""
    return _guard(lambda: history.redo(_history_key(model), steps))


@mcp.tool()
def studio_history(model: Annotated[str, Field(description=MODEL_HELP + " (or a wireframe .SKL)")]) -> str:
    """List the undo/redo entries kept for this model."""
    return _guard(lambda: history.listing(_history_key(model)))


# --- wireframes (bare .SKL skeletons) -----------------------------------------------------------


@mcp.tool()
def studio_wire_get(skeleton: str) -> str:
    """Read a wireframe skeleton (e.g. 'Wireless/ARROW.SKL'): points as [x, z], lines/outlines as point-index
    lists, OTL2 outline points. See studio_help('wireframe')."""
    return _guard(wire.get, skeleton)


@mcp.tool()
def studio_wire_render(skeleton: str, labels: bool = True,
                       highlight: Annotated[Any, Field(description=SELECTOR_HELP)] = None,
                       frame: bool = False) -> list:
    """Picture of a wireframe as the game draws it (x across, +z UP, only the first segment of each entry; unused
    parts of longer entries dim red) with point numbers. frame=true shows the real HUD scale: the box is the
    +-1000 screen frame (use it for sights and cockpit frames)."""
    try:
        return [Image(data=wire.render_png(skeleton, 520, labels, highlight, frame), format="png")]
    except core.McpToolError as exc:
        return ["ERROR: " + str(exc)]


@mcp.tool()
def studio_wire_from_model(source: str, skeleton: str, view: str = "unit", detail: float = 3.0,
                           include_effects: bool = False, overwrite: bool = False, set_hint: str = "") -> list:
    """Generate a HUD wireframe from a 3D model with Studio's wireframe generator and save it as `skeleton`
    (e.g. 'Wireless/New/My_Tank.SKL'). view: 'unit' (Isometric Front Left, like the original unit outlines),
    'weapon' (Left: side view, nose to the right, like the weapon outlines) or any render view name.
    detail 0..4: 0 = every edge, 1 = High (keeps panel seams), 3 = Simple (default), 4 = Minimal.
    Flames, smoke, rotor discs and particles are left out unless include_effects=true. Edit the result with
    studio_wire_edit; undo with studio_undo."""
    presets = {"unit": "Isometric Front Left", "weapon": "Left"}
    from studio_mcp.render_worker import VIEW_ALIASES
    preset = presets.get(view) or VIEW_ALIASES.get(view, view)
    try:
        target = wire.resolve_skeleton(skeleton, must_exist=False)
        core.ensure_writable(target)
        if target.exists() and not overwrite:
            return [f"ERROR: {target} already exists (overwrite=true replaces it; studio_undo brings it back)"]
        if not 0 <= float(detail) <= 4:
            return ["ERROR: detail must be between 0 and 4"]
    except core.McpToolError as exc:
        return ["ERROR: " + str(exc)]
    out_dir = _render_dir()
    staged = out_dir / target.name
    request = {"task": "wireframe", "spec": source, "set_hint": set_hint, "out_dir": str(out_dir),
               "preset": preset, "detail": float(detail), "include_effects": include_effects,
               "wire_out": str(staged), "size": [480, 360], "views": []}
    result = _run_worker(request, out_dir, 240)
    if not result.get("ok"):
        return ["ERROR: " + result.get("error", "unknown generator error")]
    request_file = out_dir.with_suffix(".json")
    if target.exists():
        history.snapshot(target, [target], "wire_from_model")
    else:
        target.parent.mkdir(parents=True, exist_ok=True)
    shutil.move(str(staged), str(target))
    shutil.rmtree(out_dir, ignore_errors=True)
    request_file.unlink(missing_ok=True)
    note = f"Wireframe of {source} ({preset}, detail {detail}) saved: {target} - {result['points']} points, " \
           f"{result['lines']} lines."
    if wire._is_under_data(target):
        note += f" Script path: Data/{target.relative_to(core.data_root()).as_posix()}"
    return [note, Image(data=wire.render_png(str(target), 520, False), format="png")]


@mcp.tool()
def studio_wire_new(skeleton: str) -> str:
    """Create an empty wireframe file (writable: Data/Models and Data/Wireless); fill it with studio_wire_edit."""
    return _guard(wire.new, skeleton)


@mcp.tool()
def studio_wire_edit(skeleton: str, operations: Annotated[list[dict], Field(description="Steps {'op': name, ...}; "
                     "see studio_help('wireframe'). Add 'save_as' to name new points/polygons.")],
                     label: str = "", dry_run: bool = False) -> str:
    """Edit a wireframe skeleton: add_lines (polyline from [x, z] points), add_shape (circle, arc, rect, cross,
    brackets, regular shapes), add_points, add_polygons (lines between points), trace_image (silhouette of a
    picture), delete_points, delete_polygons, transform (move/rotate/scale, mirror symmetry), set_points, align,
    mirror_copy, weld, normalize (fit to +-1000), split_outlines, outline_move. +z is UP. Steps run on one copy and
    are written once; undo with studio_undo. See studio_help('wireframe')."""
    return _guard(wire.run, skeleton, operations, label, dry_run)


# --- textures ---------------------------------------------------------------------------------


LAYERS_HELP = "Picture layers in order, each {'op': name, ...}; see studio_help('textures')"


@mcp.tool()
def studio_texture_preview(source: str = "", layers: Annotated[Any, Field(description=LAYERS_HELP)] = None,
                           size: list[int] | None = None, set_name: str = "set1", uv_grid: bool = False) -> list:
    """Show a texture in a set's palette without writing anything: a set texture ('set3:CITY1.ILBM'), an ILBM or
    PNG file, and/or picture layers on top. uv_grid=true marks UV 0..255 every 32 (to pick set_uvs rects)."""
    try:
        info, png = textures.preview(layers, size, set_name, source, uv_grid)
    except core.McpToolError as exc:
        return ["ERROR: " + str(exc)]
    return [_json(info), Image(data=png, format="png")]


@mcp.tool()
def studio_make_texture(target: str, layers: Annotated[Any, Field(description=LAYERS_HELP)] = None,
                        source: str = "", size: list[int] | None = None, set_name: str = "set1",
                        overwrite: bool = False) -> list:
    """Write a NEW texture file for a model being built, e.g. 'Models/Base/New/Tower_Intact/NXWALL.ILBM' (beside
    its BASE), mapped to the palette of set_name (the set the model is for). Then studio_set_texture
    texture='NXWALL.ILBM' on the model; studio_set_install_model copies it into the set. Keep the name at most as
    long as the texture it replaces on the model. Undo: studio_undo with the file path."""
    try:
        info, png = textures.make(target, layers, size, set_name, source, overwrite)
    except core.McpToolError as exc:
        return ["ERROR: " + str(exc)]
    return [_json(info), Image(data=png, format="png")]


@mcp.tool()
def studio_make_texture_sets(target: str, source: str = "", sets: list[str] | None = None,
                             match: dict | None = None, overwrite: bool = False) -> list:
    """One copy of a custom texture per set: writes <model folder>/Textures/SetN/<name> recoloured with each
    set's own mood (Set1 classic, Set3 pale lunar...), measured on the atlases the user's sets repaint.
    target = the texture beside the BASE (painted in the classic Set1 look, kept as the fallback);
    source = another picture to start from; sets = e.g. ['set1','set3'] (default: every installed set);
    match = {"texture":"FAERROBO.ILBM","rect":[u0,v0,u1,v1],"area":[u0,v0,u1,v1],"contrast":1.0}: our texture
    imitates that original patch; the colour shift is measured on it and our `area` gets its tone and contrast
    in every set (compare the result with the original in each set before keeping it).
    Original textures never need this: the game takes them from the level's SET.BAS. Undo: studio_undo target."""
    try:
        info, png = textures.set_variants(target, source, sets, match, overwrite)
    except core.McpToolError as exc:
        return ["ERROR: " + str(exc)]
    return [_json(info), Image(data=png, format="png")]


# --- sets and sectors (Sector Editor document) -------------------------------------------------------

SET_HELP = "Set: 'set3', 'Set3' or 3"


@mcp.tool()
def studio_set_list() -> str:
    """The sets under Data/Sets with their sector, model and building counts. Start set work with
    studio_help('sets')."""
    return _guard(sets.list_sets)


@mcp.tool()
def studio_set_info(set_name: Annotated[str, Field(description=SET_HELP)]) -> str:
    """Overview of one set: free sector slots, model/building table use, connection families (ground 0-5) with
    example sectors, override.lst use and every problem the Sector Editor would report."""
    return _guard(sets.info, set_name)


@mcp.tool()
def studio_set_sectors(set_name: Annotated[str, Field(description=SET_HELP)], sectors: list[int] | None = None,
                       text_filter: str = "", detail: bool = False, model: Any = None) -> str:
    """Sector definitions: layout, ground (connection family), map symbol, comment and the 9 cells
    ('b<building>:<intact BASE>', cell 0 far-left ... 8 near-right). detail=true gives building ids and the four
    damage-state models. model = only sectors using that model (id or BASE name)."""
    return _guard(sets.sectors, set_name, sectors, text_filter, detail, model)


@mcp.tool()
def studio_set_models(set_name: Annotated[str, Field(description=SET_HELP)], text_filter: str = "",
                      ids: list[int] | None = None, unused: bool = False) -> str:
    """Model rows of SET.SDF: BASE, collision SKLT, symbol, shield, collision mode, effects, how many building
    rows use it and where the game takes the picture from (SET.BAS position or override.lst)."""
    return _guard(sets.models, set_name, text_filter, ids, unused)


@mcp.tool()
def studio_set_buildings(set_name: Annotated[str, Field(description=SET_HELP)], ids: list[int] | None = None,
                         model: Any = None, unused: bool = False) -> str:
    """Building rows (four damage states: intact, damaged, heavy, destroyed) with their use in sectors."""
    return _guard(sets.buildings, set_name, ids, model, unused)


@mcp.tool()
def studio_set_list_textures(set_name: Annotated[str, Field(description=SET_HELP)], text_filter: str = "") -> str:
    """Textures of a set: SET.BAS ones, repainted ones (Loose/ILBM) and new ones. Look at one with
    studio_texture_preview(source='set3:CITY1.ILBM')."""
    return _guard(sets.set_texture_list, set_name, text_filter)


@mcp.tool()
def studio_set_render(set_name: Annotated[str, Field(description=SET_HELP)], sectors: list[int] | None = None,
                      models: list[Any] | None = None, buildings: list[int] | None = None,
                      grid: list[list[int | None]] | None = None, state: int = 0, views: list[str] | None = None,
                      label_cells: bool = False, width: int = 360, height: int = 270,
                      background: str = "#1f2228") -> list:
    """Picture of sectors (same scale for all, to compare variants), set models or building rows, with the
    Sector Editor's renderer. grid = rows of sector numbers placed as on a map (row 0 far) with the set's
    transition strips, to check how sectors join. state 0 intact .. 3 destroyed. views: iso, iso_left, iso_back,
    iso_back_left, top. label_cells marks the cell numbers 0-8 (or sector numbers on a grid)."""
    if not 64 <= width <= 1600 or not 64 <= height <= 1600:
        return ["ERROR: width and height must be between 64 and 1600"]
    out_dir = _render_dir()
    request = {"task": "set_render", "set": set_name, "sectors": sectors, "models": models,
               "buildings": buildings, "grid": grid, "state": state, "views": views or ["iso"],
               "label_cells": label_cells, "size": [width, height], "background": background,
               "out_dir": str(out_dir)}
    result = _run_worker(request, out_dir, 180)
    if not result.get("ok"):
        return ["ERROR: " + result.get("error", "unknown render error")]
    count = len(result["images"])
    sheet = _contact_sheet(result["images"], width, height, columns=min(4, max(1, round(count ** 0.5 + 0.49))))
    sheet_file = out_dir / "sheet.png"
    sheet_file.write_bytes(sheet)
    _prune_renders(out_dir.parent)
    note = f"Rendered {count} picture(s) of {set_name}, state {state}.\nImage file: {sheet_file}"
    if result["warnings"]:
        note += "\nWarnings: " + "; ".join(result["warnings"][:6])
    return [note, Image(data=sheet, format="png")]


@mcp.tool()
def studio_set_edit(set_name: Annotated[str, Field(description=SET_HELP)],
                    operations: Annotated[list[dict], Field(description="Steps {'op': name, ...}; see "
                                                            "studio_help('set_ops'). 'save_as' names a result.")],
                    label: str = "", dry_run: bool = False) -> str:
    """Edit a set like the Sector Editor: sectors, cells, model and building rows, new models (install_model)
    and textures (add_texture). Steps run on one in-memory copy; SET.SDF, override.lst and the new files are
    written ONCE after the Sector Editor's checks, with an undo snapshot. If a step fails nothing is written."""
    return _guard(sets.run, set_name, operations, label, dry_run)


@mcp.tool()
def studio_set_create(number: int, from_set: str = "set1", keep_sectors: bool = False,
                      folders: dict | None = None) -> str:
    """Create a new set SetN under Data/Sets. Default: a full copy of from_set (its SET.BAS with vehicles,
    textures and installed models) with no sectors, ready for new sectors. keep_sectors=true keeps them (a set
    variant). folders = take single folders from other sets, e.g. {'Palette': 'set3', 'HI': 'set3'} (Sector
    Editor New Set). Sets 1-9 also read Loose/ overrides in game; higher numbers do not."""
    return _guard(sets.create, number, from_set, keep_sectors, folders)


@mcp.tool()
def studio_set_undo(set_name: Annotated[str, Field(description=SET_HELP)], steps: int = 1) -> str:
    """Undo the last set edit(s): SET.SDF, override.lst and the files written by the edit come back (new files
    are removed)."""
    return _guard(sets.undo, set_name, steps)


@mcp.tool()
def studio_set_redo(set_name: Annotated[str, Field(description=SET_HELP)], steps: int = 1) -> str:
    """Redo set edits that were undone."""
    return _guard(sets.redo, set_name, steps)


@mcp.tool()
def studio_set_history(set_name: Annotated[str, Field(description=SET_HELP)]) -> str:
    """The undo/redo entries kept for a set."""
    return _guard(sets.history_listing, set_name)


def _make_set_op_tool(op_name: str, function):
    """One MCP tool per set operation, with docstring and defaults taken from sets.SET_OPS."""
    parameters = [inspect.Parameter("set_name", inspect.Parameter.POSITIONAL_OR_KEYWORD,
                                    annotation=Annotated[str, Field(description=SET_HELP)])]
    defaults = {}
    for name, parameter in inspect.signature(function).parameters.items():
        if name in ("ctx", "save_as"):
            continue
        default = None if parameter.default is inspect.Parameter.empty else parameter.default
        defaults[name] = default
        parameters.append(inspect.Parameter(name, inspect.Parameter.POSITIONAL_OR_KEYWORD, default=default,
                                            annotation=_annotation(default)))
    for name, default in (("label", ""), ("dry_run", False)):
        parameters.append(inspect.Parameter(name, inspect.Parameter.POSITIONAL_OR_KEYWORD, default=default,
                                            annotation=_annotation(default)))

    def tool(**kwargs):
        target = kwargs.pop("set_name")
        label, dry_run = kwargs.pop("label"), kwargs.pop("dry_run")
        arguments = {name: value for name, value in kwargs.items() if value != defaults.get(name)}
        return _guard(sets.run, target, [{"op": op_name, **arguments}], label or op_name, dry_run)

    tool.__signature__ = inspect.Signature(parameters, return_annotation=str)
    tool.__name__ = sets.tool_name(op_name)
    mcp.add_tool(tool, name=sets.tool_name(op_name), description=" ".join((function.__doc__ or op_name).split()))


# --- editing ----------------------------------------------------------------------------------


@mcp.tool()
def studio_edit_batch(model: Annotated[str, Field(description=MODEL_HELP)],
                      operations: Annotated[list[dict], Field(description="Steps, each {'op': name, ...arguments}; "
                                                              "see studio_help('ops'). Add 'save_as' to name a result.")],
                      label: str = "", dry_run: bool = False, owner_path: str = "", set_hint: str = "") -> str:
    """Run several modeling steps in order on one in-memory copy and write ONCE after verification. If a step
    fails nothing is written. dry_run=true checks the steps without saving. Steps can share results: give a step
    "save_as":"name" and use {"named":"name"} in later selectors."""
    return _guard(edit.run, model, operations, label, owner_path, set_hint, dry_run)


def _annotation(default):
    if isinstance(default, bool):
        return bool
    if isinstance(default, int):
        return int
    if isinstance(default, float):
        return float
    return Any


SELECTOR_ARGS = {"select": SELECTOR_HELP, "points": SELECTOR_HELP, "polygons": SELECTOR_HELP}


def _make_op_tool(op_name: str, function):
    """One MCP tool for one modeling operation, with its docstring and defaults taken from edit.OPS."""
    parameters = [inspect.Parameter("model", inspect.Parameter.POSITIONAL_OR_KEYWORD,
                                    annotation=Annotated[str, Field(description=MODEL_HELP)])]
    defaults = {}
    for name, parameter in inspect.signature(function).parameters.items():
        if name in ("ctx", "save_as"):
            continue
        default = None if parameter.default is inspect.Parameter.empty else parameter.default
        defaults[name] = default
        annotation = _annotation(default)
        if name in SELECTOR_ARGS:
            annotation = Annotated[Any, Field(description=SELECTOR_ARGS[name])]
        parameters.append(inspect.Parameter(name, inspect.Parameter.POSITIONAL_OR_KEYWORD, default=default,
                                            annotation=annotation))
    common = {"label": "", "dry_run": False, "owner_path": "", "set_hint": ""}
    for name, default in common.items():
        parameters.append(inspect.Parameter(name, inspect.Parameter.POSITIONAL_OR_KEYWORD, default=default,
                                            annotation=_annotation(default)))

    def tool(**kwargs):
        target = kwargs.pop("model")
        extras = {name: kwargs.pop(name) for name in common}
        arguments = {name: value for name, value in kwargs.items() if value != defaults.get(name)}
        return _guard(edit.run, target, [{"op": op_name, **arguments}], extras["label"] or op_name,
                      extras["owner_path"], extras["set_hint"], extras["dry_run"])

    tool.__signature__ = inspect.Signature(parameters, return_annotation=str)
    tool.__name__ = edit.tool_name(op_name)
    description = " ".join((function.__doc__ or op_name).split())
    mcp.add_tool(tool, name=edit.tool_name(op_name), description=description)


for _name, _function in sorted(edit.OPS.items()):
    _make_op_tool(_name, _function)

for _name, _function in sorted(sets.SET_OPS.items()):
    _make_set_op_tool(_name, _function)


def main() -> None:
    mcp.run()


if __name__ == "__main__":
    main()
