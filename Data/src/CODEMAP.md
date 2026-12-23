# Code map

Where things are, so nobody (person or AI assistant) has to read whole files to find out.
`Data/src` is the engine (C++20), `OpenNeoUAStudio` the editor suite (Python).

## Find it with a command

Run from the repository root; it needs only Python.

| Command | Answer |
|---|---|
| `python Data/src/codemap.py find laser` | Files whose path or description contains every word given |
| `python Data/src/codemap.py outline game/yw_plasma.cpp` | Functions and types of one file with their line ranges |
| `python Data/src/codemap.py where LaunchMissile` | Where a function, method or class is defined |

Read only the line range you need. The description is the first line of each file: write one in every
new file and correct it when the file changes purpose.

## Engine folders

| Folder | Content |
|---|---|
| `game/` | Game logic: units, weapons, AI, world, HUD, menus, network game messages |
| `world/` | Script parsers, prototypes, saves, collision shapes, decals, craters, Workshop ratings |
| `system/` | Rendering (SDL_GPU), sound, input, virtual file system, INI settings, movies, frame pacing |
| `nucleus/` | Original object model and file formats (BASE, skeleton, ILBM) |
| `gui/` | Widgets and windows |
| `netlib/` | Network transport (client, server, single) |
| `common/`, `locale/`, `platform/`, `launcher/` | Helpers, texts, OS layer, launcher |
| `third_party/`, `fmtlib/`, `any-lite/`, `svg/` | External code: do not edit or search |

## File families in `game/`

| Prefix | Subject |
|---|---|
| `ypabact*` | Every unit: update, physics, damage, fire, AI. The other unit classes derive from it |
| `ypatank*`, `ypacar`, `ypaflyer*`, `ypaufo`, `ypagun` | One vehicle type each |
| `yparobo*` | Host Station: AI, production, player control |
| `ypamissile*` | Projectiles: flight, collision, blast, chain, orbiter |
| `yw_ui_*`, `yw_game_ui*` | In-game HUD, map, panels and their input |
| `yw_shell*`, `yw_menu_lists`, `yw_options` | Menus. Controls are created in `yw_shell_ui_*`, input is handled in `yw_shell_input*` |
| `yw_net*` | Multiplayer messages and synchronisation |
| `yw_game*`, `yw*.cpp` | The world: sectors, levels, spawning, effects, saves |

`*_internal.h`, `*_impl.h` and `*_parts.h` are shared only inside their family.

## Entry points

| Question | Start here |
|---|---|
| What runs in a frame? | `ProcessGameplayFrame` in `main.cpp`, then `NC_STACK_ypaworld::Process` in `game/yw.cpp` |
| What does a unit do in a frame? | `game/ypabact_update.cpp`, then `AI_layer1` / `AI_layer2` / `AI_layer3` |
| How is a vehicle or weapon parameter read? | `world/parsers_vehicle.cpp`, `world/parsers_weapon.cpp`; fields in `world/protos.h` |
| How is a level loaded? | `game/yw_game_level.cpp` and `world/parsers_level.cpp` |
| Which INI keys exist? | `system/inivals.cpp` |
| How are collisions computed? | `world/collision_shape.md` |

## Change one thing, check the others

* **Script or INI parameter:** parser, prototype field, `OpenNeoUA_Parameter_Guide_EN.md`, the Entity
  Designer (`entity_designer/script_model.py`), Database/Workshop when it affects stats, `tests/`.
* **Unit state:** saves (`game/yw_save.cpp`, `world/saveparsers.cpp`) and network (`game/yw_net*`).
* **New C++ file:** add it to `Data/src/CMakeLists.txt`.
* **Gameplay scripts:** they are part of the multiplayer checksum (`SendCRC` in `game/yw_net.cpp`).

## Studio folders (`OpenNeoUAStudio`)

| Folder | Content |
|---|---|
| `studio/` | Shared code: `formats`, `assets`, `rendering`, `exchange`, `ui`, and the model `workbench` |
| `model_editor/`, `wireframe_editor/`, `snapshot_studio/` | Tools built on the shared code |
| `entity_designer/` | Vehicles, weapons and FX scripts, with previews |
| `sector_editor/` | Sets, sectors and buildings |
| `map_editor/` | Level maps: `core` (data), `render`, `tools`, `ui` |
| `studio_mcp/` | MCP server for AI assistants (see its `README.md`); tools are declared in `server.py` |

Large windows are split in mixins named after the window: `window_*.py`, `main_window_*.py`, `editor_*.py`.

## Build and test

| What | Command |
|---|---|
| Engine | Option of `OpenNeoUA_Tools.bat`, or `bash Data/src/cmake/build_mingw.sh` from an MSYS2 MinGW64 shell |
| All engine tests | `python Data/src/world/tests/run_native_probe.py --all` (needs a built engine) |
| Some of them | `python Data/src/world/tests/run_native_probe.py --all power` |
| Memory and undefined-behaviour checks | build with `ONUA_MEMORY_CHECKS` (see `Data/src/CMakeLists.txt`, `platform/memcheck.cpp`), then the same script with `--build BuildCheck` |
| Studio | `python -m pytest tests -n auto` inside `OpenNeoUAStudio`; one file while working |

The build goes to `Data/Build`. The launcher starts the engine in `bin/`, so a new build has to be deployed there.
