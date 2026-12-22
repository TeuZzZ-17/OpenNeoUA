# Studio MCP server

Lets an AI assistant (Claude Code, Codex and any other MCP client) inspect, render and **edit** OpenNeoUA models
through Studio's own parsers, writers and Retail indexed renderer. Headless: no Studio window is needed.

An assistant should start with `studio_help()`: it explains the workflow, conventions, selectors, UV modes and recipes.

Ground-decal effects need an explicit `effect_mode` (`ground_pulse` or `rise`) and an authored model, and are previewed by Entity Designer.
`effect_mode = ground_pulse` uses `effect_3ds`, `effect_base` or `effect_vp`, `effect_pulse_interval` (fixed ms or min~max, rolled per flash), `effect_pulse_time` and `effect_scale`.  In `rise`, `effect_scale` is not accepted: the puff size comes from `effect_size` only.
`effect_mode = rise` previews camera-facing puffs; the engine renders the assigned `effect_3ds` only.
`effect_retrigger_interval` (fixed ms or min~max, 0 = off) restarts the whole effect every interval for the whole decal life; each activation lasts at most the interval.

## Tools

**Read and look**

| Tool | What it does |
|---|---|
| `studio_help` | Built-in manual: start, design, conventions, selectors, uv, recipes, wireframe, ops, sets, set_ops, textures, game |
| `studio_swatches` | Named faction texture patches (`ghorkov.hull`, `taerkasten.plate`, ...) with a picture of each (`swatches.json`; the picture is cut from your own Set1 into the temp folder) |
| `studio_status` / `studio_list_vp` / `studio_list_models` | Data folder and sets, VP numbers of a set, loose models under `Data/Models` |
| `studio_describe_model` / `studio_materials` | Objects, counts, size; material blocks with texture, shading, UV box and a sample polygon to copy |
| `studio_get_geometry` | Points and polygons, optionally filtered by selectors and with UVs |
| `studio_select` | Test a selector: which point / polygon indices does it hit? |
| `studio_effects` / `studio_list_textures` | ANM elements, particle emitters, animated polygons; textures a model can use |
| `studio_analyze_model` | Quality report: no-area polygons, doubled points, inside-out solids, non-flat/non-convex polygons, UV and symmetry |
| `studio_compare_models` / `studio_validate_model` | Diff of two models; load + mapping checks |
| `studio_render_model` | Textured render, several views; `label_points`, `label_polygons`, `highlight_polygons`, `show_wire` draw indices on the image; `compare_with` shows a reference model beside it at the same scale. Polygons without material are outlined in magenta instead of blocking the render |

**Game data lookups** (`lookup.py`, read-only; help: `studio_help('game')`)

| Tool | What it does |
|---|---|
| `studio_find_param` | Search the parameter guide by name or words: syntax, range, default |
| `studio_script` | List, filter or show the definitions in `Data/Scripts/*.cfg` (vehicles, weapons, buildings, buffs, ...) |
| `studio_level` | Summary of a level and the Map Editor's checks |

**Collisions**

| Tool | What it does |
|---|---|
| `studio_generate_collision` | Collision shape of a scripted unit or weapon with Entity Designer's own generator; writes `Data/Collisions` |
| `studio_generate_collision_spheres` / `studio_set_collision_spheres` | Propose editable OpenNeoUA spheres for a unit or weapon; write them into a weapon's script (dry run by default, needs the file's SHA-256) |

**Make an editable copy, history**

| Tool | What it does |
|---|---|
| `studio_new_model` | Start a new design: an empty loose model (no polygons, plain material blocks kept); `donor` picks the Set.BAS object whose blocks it keeps (e.g. a set building) |
| `studio_export_model` | Copy a Set.BAS model into a loose BASE + skeleton under `Data/Models` |
| `studio_clone_loose_model` | Copy a single-object loose BASE and its resolved loose skeleton, textures and animations to a new folder; refuse missing or embedded-only dependencies |
| `studio_undo` / `studio_redo` / `studio_history` | Edits keep a snapshot of the BASE and skeleton |

**Edit** (one tool per operation, plus `studio_edit_batch` to chain several steps atomically)

| Group | Operations |
|---|---|
| Move points | `transform_points` (move/rotate/scale, `mirror` = the editor's Mirror Select), `set_points`, `snap_points`, `smooth_points`, `symmetrize_model`, `fit_model`, `center_at_origin` |
| Build new designs | `loft` (closed hull from cross-sections), `paint` (faction swatch onto polygons), `auto_shade` (baked light like the originals); `swatch=` also works on `add_polygons` and `create_primitive` |
| Add / remove geometry | `add_points`, `add_polygons`, `create_primitive` (box, wedge, prism/cylinder/cone, sphere, plane), `extrude_polygons`, `subdivide_polygons`, `duplicate_polygons`, `cut_paste`, `mirror_polygons`, `flip_polygons`, `weld_points`, `delete_polygons`, `cleanup_model`, `clear_model` |
| Other models | `import_geometry` (copy/paste polygons from another model, materials are matched or added), `copy_from_state` (carry one visual state's changes over to another) |
| Materials | `set_material`, `set_texture`, `set_uvs` (planar / rect / world / copy / explicit / adjust), `map_polygons`, `add_material_block`, `delete_material_block` |
| Effects | `add_fx`, `delete_fx`, `animate_polygons` (texture animation on chosen polygons), `add_emitter`, `move_emitter`, `set_emitter` (all emitter settings), `delete_emitter`, `use_set_animation` (point a loose `.ANM` at the same animation of the installed `Set.BAS`, so no copy is shipped), `generate_genesis` |
| Wireframes (`.SKL`) | `studio_wire_get`, `studio_wire_render` (drawn like the game: +z up, first segment of each entry), `studio_wire_new`, `studio_wire_edit` (`add_lines`, `add_shape` circle/arc/rect/cross/brackets/dashes, `trace_image`, `normalize`, `split_outlines`, ...), `studio_wire_from_model` (Studio's wireframe generator, effects left out by default) |

**Sets and sectors** (the Sector Editor's document, `sets.py`; help: `studio_help('sets')`, `'set_ops'`)

| Tool | What it does |
|---|---|
| `studio_set_list` / `studio_set_info` | Sets with their counts; one set's free slots, connection families, problems |
| `studio_set_sectors` / `studio_set_models` / `studio_set_buildings` / `studio_set_list_textures` | The SET.SDF tables (cells, damage states, usage) and the set textures |
| `studio_set_render` | Sectors (same scale), set models, building rows or a grid of sectors with transition strips; `label_cells` |
| `studio_set_edit` | Batch of set operations, written once after the Sector Editor's checks; one tool per operation too (`studio_set_new_sector`, `studio_set_place_model`, `studio_set_install_model`, `studio_set_add_texture`, ...) |
| `studio_set_create` | New SetN: a copy of a set without sectors 0-247 (or single folders from other sets) |
| `studio_set_undo` / `studio_set_redo` / `studio_set_history` | Undo snapshots of SET.SDF, override.lst and every file an edit wrote (new files are removed) |

`install_model` brings a loose model from `Data/Models` into a set: BASE to `Objects/<name>.bas` (loaded through
`Scripts/override.lst`), skeleton to `Loose/SKLT` (Set1-Set7) or `Skeleton/*.skl` (later sets), missing textures re-mapped to the set palette into `Loose/ILBM`
(Set1-Set7) or the set root. New skeleton, texture and model names must not exist in the set's SET.BAS.
Copying a set with Loose resources to Set8 or later is refused: the engine cannot load those overrides there.

**Textures** (`textures.py`; help: `studio_help('textures')`)

| Tool | What it does |
|---|---|
| `studio_texture_preview` | A set texture, a file or picture layers shown in a set's palette (optional UV grid) |
| `studio_make_texture` | A new ILBM in a set's palette beside a model under `Data/Models` (then `set_texture`) |
| `studio_make_texture_sets` | The same new texture for several sets at once |

Selectors describe *which* points or polygons to edit (`{"x":[0,null]}`, `{"facing":"up"}`, `{"connected_to":12}`,
`{"mirror_of":{...}}` ...) so assistants do not have to list hundreds of numbers. See `studio_help('selectors')`.

## How edits are made safe

* Edits run on an in-memory copy of Studio's own data structures; the files are written **once**, after the
  staged result was re-read and checked. If any step of a batch fails, nothing is written.
* The commit reuses the Studio window's writers (`build_topology_states`, `save_model_base_copy`,
  `save_sklt_with_poo2_pol2_structure`) and its clipboard / material / ANM routines: no format is re-implemented.
* Writes are limited to `Data/Models`, `Data/Wireless`, `Data/Sets` (set tools only), `Data/Collisions` (collision tools) and a temp work folder (more
  roots via `ONUA_MCP_WRITE_ROOTS`). Set.BAS files are only read.
* Set edits use `SetDocument` (`sector_editor/document.py`) for every table change and save. The Sector Editor is
  in beta: when its document changes, update `sets.py`, `set_render.py`, `studio_help('sets')` and
  `tests/test_studio_mcp_sets.py` in the same change.
* Particle emitters are tied to point numbers; when an edit renumbers points the emitters follow their point.
* New polygons copy the shading and texel density of the model's original polygons of that material.

## Connect a client

Claude Code reads `.mcp.json` in the project folder. Codex reads `~/.codex/config.toml`:

```toml
[mcp_servers.openneoua-studio]
command = 'C:\Users\<you>\AppData\Local\Python\pythoncore-3.14-64\python.exe'
args = ["-m", "studio_mcp.server"]
startup_timeout_sec = 60
tool_timeout_sec = 180

[mcp_servers.openneoua-studio.env]
ONUA_DATA = 'C:\...\OpenNeoUA\Data'
PYTHONPATH = 'C:\...\OpenNeoUA\OpenNeoUAStudio'
```

The server reads `ONUA_DATA` (game Data folder); by default it uses `../Data` next to `OpenNeoUAStudio/`. After changing the
server code, restart the client session so it launches the new version.

## Run / test

```bash
python -m studio_mcp.server                       # stdio server (set PYTHONPATH to the Studio folder)
python -m pytest tests/test_studio_mcp.py         # helpers, editing on real models, wireframes, a real MCP round trip
python -m pytest tests/test_studio_mcp_sets.py    # set tools on a temporary copy of Set1/Set3
```

Renders, collisions and level checks run in separate processes (`*_worker.py`) so a Qt problem never stops the server.
Requires `mcp` (2.x or 1.x), `PySide6`, `numpy`, `Pillow`, `PyOpenGL`.

## Files

| File | Role |
|---|---|
| `server.py` | Tool registration; one tool per entry of `edit.OPS`, generated from the operation's signature and docstring |
| `edit.py`, `edit_materials.py` | The modeling operations and the batch runner |
| `edit_build.py`, `swatches.json` | New-design operations (loft, paint, auto_shade) and the faction swatch catalog |
| `loose.py` | A loose model opened for editing and its verified atomic commit |
| `select.py`, `uvs.py`, `shapes.py`, `meshmath.py` | Selectors, UV generation, primitives, vector helpers |
| `analysis.py` | Materials, effects, textures, quality report, comparison |
| `wire.py` | Wireframe (`.SKL`) editing |
| `sets.py`, `set_render.py` | Set and sector tools on the Sector Editor's document; sector pictures (in the render worker) |
| `lookup.py`, `level_worker.py` | Parameter guide, script and level lookups; map checks (needs Qt) |
| `collision_worker.py` | Collision generation through the Entity Designer (needs Qt) |
| `state_sync.py` | Carries the changes made on one visual state (Normal, Fire, Dead ...) over to the others |
| `textures.py` | Texture pictures from layers, palette mapping, ILBM writing |
| `history.py` | Undo / redo snapshots |
| `guide.py` | Text of `studio_help` |
| `core.py`, `render_worker.py` | Locations, sources, export; headless render with overlays |
