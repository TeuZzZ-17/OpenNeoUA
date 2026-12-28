# OpenNeoUA - Parameter Guide

> The public reference for modders: every parameter the engine understands, vanilla Urban Assault and OpenNeoUA extensions, grouped by script file and block.

## Legend

Each parameter is one line: marker, `name = value`, em dash, short description.

- 🔵 **Vanilla**: exists in the original Urban Assault and behaves as in the original.
- 🟢 **OpenNeoUA**: new, added by the engine. A vanilla parameter reused inside an OpenNeoUA-only block is also green.
- 🔵🟢 **Vanilla extended**: an original parameter whose syntax, accepted values or behavior were changed by OpenNeoUA. The name is the same as in vanilla.

## Contents

- [Introduction and general rules](#introduction-and-general-rules)
  - [Compatibility rules](#compatibility-rules)
  - [Value syntax](#value-syntax)
  - [Paths and visual models](#paths-and-visual-models)
  - [Sound pitch and fades](#sound-pitch-and-fades)
- [Vehicles (Vehicles.cfg)](#vehicles-vehiclescfg)
  - [Identity, class and production](#identity-class-and-production)
  - [Stats and physics](#stats-and-physics)
  - [Weapons and firing](#weapons-and-firing)
  - [AI behavior](#ai-behavior)
  - [Guns, flaks and radar](#guns-flaks-and-radar)
  - [Host Stations and mounted guns](#host-stations-and-mounted-guns)
  - [Appearance (models, VP, 3DS)](#appearance-models-vp-3ds)
  - [Destruction and effects](#destruction-and-effects)
  - [Buffs](#buffs)
  - [Sounds, palette flashes and shakes](#sounds-palette-flashes-and-shakes)
  - [OpenNeoUA special features](#openneoua-special-features)
- [Weapons (Weapons.cfg)](#weapons-weaponscfg)
  - [Identity and class](#identity-and-class)
  - [Special projectile classes](#special-projectile-classes)
  - [Damage and targets](#damage-and-targets)
  - [Projectile flight and physics](#projectile-flight-and-physics)
  - [Rate of fire and bursts](#rate-of-fire-and-bursts)
  - [AI fire volumes](#ai-fire-volumes)
  - [Energy cost and progressive fire rate](#energy-cost-and-progressive-fire-rate)
  - [Collisions](#collisions)
  - [Appearance (models, VP, 3DS, trails)](#appearance-models-vp-3ds-trails)
  - [Impact effects](#impact-effects)
  - [Debuffs](#debuffs)
  - [Sounds, palette flashes and shakes](#sounds-palette-flashes-and-shakes-1)
  - [OpenNeoUA special features](#openneoua-special-features-1)
- [Buildings (Buildings.cfg)](#buildings-buildingscfg)
  - [Identity and cost](#identity-and-cost)
  - [Stats](#stats)
  - [Briefing model settings for buildings](#briefing-model-settings-for-buildings)
  - [Flaks mounted on the building](#flaks-mounted-on-the-building)
  - [Appearance](#appearance)
  - [External sector files (.sector)](#external-sector-files-sector)
  - [Sounds](#sounds)
- [Bruch (Bruch.cfg)](#bruch-bruchcfg)
- [Buffs (Buffs.cfg)](#buffs-buffscfg)
- [Debuffs (Debuffs.cfg)](#debuffs-debuffscfg)
- [Fields (Fields.cfg)](#fields-fieldscfg)
- [Atmospheric Effects (Atmospheric_Effects.cfg)](#atmospheric-effects-atmospheric_effectscfg)
- [SuperItems (SuperItems.cfg)](#superitems-superitemscfg)
- [Special Abilities (Abilities.cfg)](#special-abilities-abilitiescfg)
- [Ground Decals (Ground_Decals.cfg)](#ground-decals-ground_decalscfg)
- [Startup and Game Config (Startup.cfg)](#startup-and-game-config-startupcfg)
- [OpenNeoUA.ini](#openneouaini)
  - [Game and debug](#game-and-debug)
  - [AI](#ai)
  - [Combat and physics](#combat-and-physics)
  - [Deformation and craters](#deformation-and-craters)
  - [Player controls](#player-controls)
  - [Host Station](#host-station)
  - [GEM popup](#gem-popup)
  - [Plasma](#plasma)
  - [Audio and effect falloff](#audio-and-effect-falloff)
  - [Graphics](#graphics)
  - [Regen and Drain effects](#regen-and-drain-effects)
  - [World HP and shield bars](#world-hp-and-shield-bars)
  - [User interface](#user-interface)
- [Nucleus.ini](#nucleusini)
  - [Graphics](#graphics-1)
  - [Drivers and leftovers of the original engine](#drivers-and-leftovers-of-the-original-engine)
  - [Audio](#audio)
  - [Network and multiplayer](#network-and-multiplayer)
  - [Game and menu](#game-and-menu)
  - [Palette (color effects)](#palette-color-effects)
- [World.ini](#worldini)
  - [General settings (begin_misc)](#general-settings-begin_misc)
  - [Interface colors (begin_colors)](#interface-colors-begin_colors)
  - [Menu and map backgrounds (begin_bg)](#menu-and-map-backgrounds-begin_bg)
  - [Movies (begin_movies)](#movies-begin_movies)
  - [Vanilla SuperItems (begin_superitem)](#vanilla-superitems-begin_superitem)
  - [Menu sounds and music (begin_shellsounds, begin_shelltracks)](#menu-sounds-and-music-begin_shellsounds-begin_shelltracks)
- [USER.TXT (player profile)](#usertxt-player-profile)
  - [Player data (new_user)](#player-data-new_user)
  - [Controls and keys (new_input)](#controls-and-keys-new_input)
  - [Audio (new_sound)](#audio-new_sound)
  - [Video (new_video)](#video-new_video)
  - [Completed levels and buddies](#completed-levels-and-buddies)
  - [Menu interface (new_shell)](#menu-interface-new_shell)
- [Graphic Profiles](#graphic-profiles)
- [Levels (LDF files)](#levels-ldf-files)
  - [begin_level block](#begin_level-block)
  - [Host Stations (begin_robo)](#host-stations-begin_robo)
  - [Squads (begin_squad)](#squads-begin_squad)
  - [Beam gates (begin_gate)](#beam-gates-begin_gate)
  - [Gems and upgrades (begin_gem)](#gems-and-upgrades-begin_gem)
  - [Enables (begin_enable)](#enables-begin_enable)
  - [Level SuperItems (begin_item)](#level-superitems-begin_item)
  - [Lua API (lua_script)](#lua-api-lua_script)
  - [Briefing and maps](#briefing-and-maps)
  - [Level locations (OpenNeoUA only, in LDF files)](#level-locations-openneoua-only-in-ldf-files)
- [Debug controls (F1-F12)](#debug-controls-f1-f12)
- [Retired and ignored keys](#retired-and-ignored-keys)
- [OpenNeoUA Studio notes](#openneoua-studio-notes)
  - [Models](#models)
  - [Entities and effects](#entities-and-effects)
  - [Gun points](#gun-points)
  - [Levels](#levels)

## Introduction and general rules

OpenNeoUA is an independent, open-source evolution of the Urban Assault UA_source/OpenUA engine. It extends the engine while keeping vanilla data, levels, scripts, saves and game feel working.

This guide is a reference catalog, not a configuration to copy: add only the parameters your mod needs. Example values show the syntax, not a recommended balance. The running engine is the final authority, so test every combination that changes a vanilla system.

### Compatibility rules

- An omitted OpenNeoUA parameter uses the documented fallback or the vanilla behavior. Most extensions are opt-in.
- `0`, absent or invalid usually means "off" or "vanilla"; each entry states its own fallback.
- Invalid values are ignored and logged. A group with the wrong number of parts is ignored. Script `enable`/`disable` accept faction bits 0-7; invalid values are logged and ignored. `include` nesting is limited to 64 to stop cyclic manifests. Profile IDs must be complete valid integers; malformed IDs cannot overwrite profile 0.
- Original Urban Assault parameters keep their name and syntax (`robo_gun_pos_x`, `sbact_pos_x`, `dest_fx`, ...).
- New damage parameters use energy names (`energy`, `Blast_energy`, `impact_energy`, ...). Former damage names are not aliases. Existing `damaged_*` settings and vanilla save formats are unchanged.
- Removed or renamed OpenNeoUA parameters have no fallback.
- Units whose collision shapes overlap at Genesis separate in a consistent direction with bounded movement; a brief initial overlap may stay visible.

### Value syntax

- `~` means "random between": `min~max` picks a value in the range (`count = 2~4`, `snd_launch_pitch = 900~1100`). A single value is fixed.
- `|` separates the fields of a group, in the order of the name: `offset_xyz = x|y|z`, `fade_inout = in|out`, `tint = R|G|B|A`, `vp_model = 138|193`, `trigger = detonate|impact_world`.
- Both can combine: `launch_xyz = -15~15|-20|-15~15`. Check each entry for the syntax it supports.
- `_` appears only inside names (`impact_world`, `air_destroyed`). Original Urban Assault parameters keep their underscore syntax (`dest_fx = death_46_0_0_0`) and also accept `|`.
- Compact parameters need every part: `spin_xyz = x|y|z`, `fade_inout = in|out`, `lifetime_minmax = min~max`. The old split names (`spin_x`, `fade_in`, ...) no longer exist.
- `%` is a percentage only where the entry says so; some parameters accept both `5%` and a fixed number.
- Time values are in milliseconds unless stated. "World units" is the engine distance scale (a sector is 1200 x 1200 units).
- Yes/no values: scripts (Vehicles, Weapons, Buildings, Levels and similar) are written with `0` and `1`; configuration files (`OpenNeoUA.ini`, `Nucleus.ini`, `World.ini`, `USER.TXT`) with `yes` and `no`. Original Urban Assault keys keep their original form. Every yes/no value in every file is read the same way: `1`, `yes`, `true`, `on` or any non-zero number is yes; `0`, `no`, `false` or `off` is no; anything else counts as no (an invalid ini value uses the key's default).

### Paths and visual models

- Use `/` in paths. Data-relative paths start from the game's Data folder; many model and sound paths already begin with `Data/`, so never add a second prefix. Example: `Data/Models/3ds/Tracer.3ds`. Old backslashes and older relative paths are still accepted as a fallback.
- Visual priority is `3ds_*` first, then `base_*`, then `vp_*`. A `3ds_*` asset replaces the matching `base_*` and `vp_*` when it loads; a `base_*` asset falls back to its VP.
- 3DS materials keep two standard flags: *additive* (glow that brightens what is behind it, ideal for flashes and splashes) and *two-sided* (visible from both sides).
- A `base_*` path points to one `.BASE` file, the entry point of a model family. The loader resolves KIDS/SKLT, ILBM textures, ANM/VANM animations and embedded assets from the file's folder and its subfolders.

### Sound pitch and fades

Any pitch parameter accepts `min~max`, so one event can pick a different pitch each time without duplicating assets. Distance attenuation for sounds, palette flashes and camera shakes is controlled globally by `game.smart_effect_falloff` and `game.smart_falloff_scale` in `OpenNeoUA.ini`.

- 🔵🟢 `snd_<event>_pitch = 900~1100` — Pitch of a sound event; accepts `min~max`.
- 🟢 `snd_<event>_fade_inout = 150|300` — Volume fade-in and fade-out of the event sound in milliseconds (format `in|out`). A one-shot sample fades out over its own length; a looping sound only fades in. If both fades are longer than the sound they shrink together. 0 or absent = no fade.
- 🟢 `pal_<event>_fade_inout = 150|300` — Fade-in and fade-out of a palette flash in milliseconds (format `in|out`). The fade-out ends together with `pal_<event>_time`; a looping effect only fades in. 0 or absent = no fade.
- 🟢 `shk_<event>_fade_inout = 150|300` — Fade-in and fade-out of a camera shake in milliseconds (format `in|out`). The fade-out ends together with `shk_<event>_time`; a looping effect only fades in. 0 or absent = no fade.

## Vehicles (Vehicles.cfg)

### Identity, class and production

- 🔵 `new_vehicle = 21` — Opens a new Vehicle definition with numeric ID 0-255. Invalid IDs are rejected in strict script loading. If the ID already exists, the prototype is rebuilt from scratch, so every value must be written again.
- 🔵 `modify_vehicle = 21` — Reopens an existing Vehicle so that only the listed values change. Typical use is inside level files and tech-upgrade (begin_gem / begin_action) blocks. Values not mentioned stay untouched. ID must be in 0-255.
- 🔵 `end` — Closes the current new_vehicle / modify_vehicle block.
- 🔵 `enable = 1` — Makes the Vehicle available to a faction (1 Resistance, 2 Sulgogar, 3 Mykonian, 4 Taerkasten, 5 Black Sect, 6 Ghor, 7 neutral/tutorial). One line per faction; a level uses `begin_enable` instead.
- 🔵 `disable = 1` — Removes the Vehicle from the given faction (same numbers as enable).
- 🔵 `model = tank` — Vehicle class: tank and car (ground), heli, plane, glider and zeppelin (aircraft), ufo (hovering craft), gun (fixed turret), robo (Host Station). Decides the movement model. An unknown value invalidates the whole block.
- 🔵 `name = Tiger_Tank` — Display name of the Vehicle. Underscores are shown as spaces.
- 🔵🟢 `type_icon = A` — Unit icon key in lists and on the map, mapped through TYPE_NS.FON to the H_FINDER graphic. Vanilla reads only the first byte: use a plain ASCII character (letter, digit or symbol such as `]`). A Unicode symbol or `U+XXXX` (e.g. `U+2206`) is OpenNeoUA-only (vanilla reads `U`, the Radar Station icon); prefer `U+XXXX`, pasted symbols can be corrupted by the editor encoding. Write `;`, `=`, `#`, `` as `U+003B`, `U+003D`, `U+0023`, `U+005C`. Unreadable = `A`; `U+FFFD` is rejected. In TYPE_NS.FON write new keys as one byte and keep each `U+XXXX` line above the `U` line. A second page, `Graphics/UnitIcons/H_FINDER_OpenNeoUA.PNG` defined in `H_FINDER_OpenNeoUA.FON` (`key x y width`, keys `U+XXXX` or `#number`), overrides the same TYPE_NS.FON keys, accepts any `U+XXXX` and is ignored by vanilla; missing file = original page only. `I` keeps the unit out of the Database. OpenNeoUA also accepts a Data-relative image path instead of a key (`.svg`, `.png`, `.ilbm` or `.iff`, e.g. `Graphics/UnitIcons/OpenNeoUA/resistance_rosenkranz.svg`, any case and slash style): it is fitted into the same icon cell everywhere the key is drawn; missing or unreadable file = no icon and a log warning. Vanilla does not read paths.
- 🟢 `map_direction = 1` — 0 hides the view triangle (facing direction) of the unit on the map and minimap, for static units such as spawners. The unit icon stays. Missing or 1 = vanilla.
- 🔵 `vo_type = 1` — Selects the voice set used for the unit's spoken messages. It is read as a hexadecimal number.
- 🔵 `wireframe = wireless/tiger.skl` — Wireframe outline of the unit used by the in-game interface (unit list and wireless panel). Path to a skeleton file.
- 🔵 `hud_wireframe = wireless/tigerhud.skl` — Wireframe used for the cockpit / HUD overlay while the player controls the unit.
- 🔵 `mg_wireframe = wireless/mg.skl` — Wireframe of the machine gun shown in the interface.
- 🔵 `wpn_wireframe_1 = wireless/wpn1.skl` — Wireframe of weapon 1 shown in the interface.
- 🔵 `wpn_wireframe_2 = wireless/wpn2.skl` — Wireframe of weapon 2 shown in the interface.
- 🟢 `model = cruiser` — Airborne vehicle model with smooth up/down response and comparatively rigid left/right response.
- 🟢 `model = module` — Alternate alias for model = gun; behavior is the same.
- 🟢 `model = mimic` — Mimic vehicle type. Creates a copy of itself using another eligible unit already present on the map as the visual/template source; excludes itself, robo and gun classes. Add at_death_spawn_vehicle to generate units when it dies.
- 🟢 `mimic_tint = 60|255|90|255` — RGBA multiplier applied to the visual copied by the Mimic, for both VP and 3DS visuals. Mounted unit guns and modules get the same tint.
- 🟢 `mimic_energy_cost = 20000~30000` — Energy required to create the mimic. Single value = fixed cost; `min~max` = random cost.
- 🟢 `snd_mimic_sample = sounds/sulgi.wav` — Mimic-specific sound used during disguise.
- 🟢 `snd_mimic_volume = 120` — Mimic sound volume.
- 🟢 `snd_mimic_pitch = 4500~5500` — Mimic sound pitch. Single value = fixed; `min~max` = random pitch selected on each playback.
- 🟢 `snd_mimic_fade_inout = 150|300` — Volume fade-in and fade-out of the mimic sound in milliseconds (format `in|out`). A one-shot sample fades out over its own length; a looping sound only fades in. If both fades are longer than the sound they shrink together. 0 or absent = no fade.
- 🟢 `speech_voiceset = Data/Sounds/OpenNeoUA/Voicesets/resistance-tank-medium` — Unit event voices inside new_vehicle: point directly to the final pack directory. Direct pack path under Data. Missing or 0 uses vanilla voices.

**Voice events.** `speech_voiceset` points to a folder of WAV files named after the 16 supported events: unit_ready, unit_idle, order_ack_friendly, order_ack_enemy, unit_control_entered, enemy_sector_entered, unit_recovered, enemy_unit_spotted, enemy_host_found, request_support, unit_retreating, unit_lost, enemy_unit_engaged, enemy_unit_destroyed, enemy_host_destroyed, powerstation_captured.

- Units owned by faction 5 first try the sibling `blacksect-<class>` folder for named tank, car, heli, flyer, UFO and gun packs. Missing events fall back to the configured pack, then the existing vanilla sources. Missing or disabled packs keep vanilla selection.
- Existing scripts can still use `speech_voicepack` as an alias for `speech_voiceset`.

- Host Stations: a `model = robo` prototype accepts `speech_voiceset` too. When the player returns to a Host Station with a set, its `unit_control_entered` line plays instead of the original announcement; other unit messages reported by the Host Station use the same set. Without the key, or without that WAV, the original announcement plays.
- Guns: without `speech_voiceset` they report only contacts, as in vanilla. With a set, the player's guns mounted on or placed by the player's Host Station also report being hit (`request_support`, at most once every 10 s), opening fire (`enemy_unit_engaged`, at most once every 30 s) and being destroyed (`unit_lost`).
- Numbered variants (`unit_ready_01.wav`, `unit_ready_02.wav`) are picked at random without an immediate repeat.
- A missing file falls back to the vanilla voice (`vo_type`). A Mimic uses the voice pack of the vehicle it copies.
- WAV files may be mono or stereo, 8 or 16 bit PCM; voice filters are not applied. Restart after changing scripts or audio.

- 🟢 `max_active_at_once = 15` — Maximum number of active units of this type, not counting units placed by the level. GEM unlocks can raise it. 0 or absent = no limit (vanilla). The classic GEM popup shows a MAX row only when a limit is set (not in network games). With Plasma enabled, the first two Workshop Deployable Units purchases each add 10; the third removes the limit.
- 🟢 `add_max_active_at_once = 3` — GEM upgrade value used inside modify_vehicle to increase and persist max_active_at_once.
- 🟢 `ai_max_active_at_once = 3` — Maximum active units of this type produced by each AI owner. Units placed by the level do not count. Accepts integers from 1 to 2147483647. Missing, zero or invalid values mean unlimited. GEMs, Workshop upgrades and the F11 cheat do not change it. Ignored in network games.
- 🟢 `production_cost = 150` — Displayed Genesis price for this vehicle. Overrides the vanilla energy-derived price (energy x 2 / 100) without changing hit points. The Genesis list is sorted by this final price. 0 or absent = vanilla behavior.
- 🟢 `building_time = 4.4` — Construction time in real seconds, 0-100, dot decimals; 0 = done on the first update; absent, negative, above 100 or invalid = vanilla timing. Vehicles: Genesis and production wait; the Genesis sound pitch follows it (4.4 = pitch of cost 440, 10 = cost 1000, above 10 only the duration grows). A vehicle's Genesis always grows from 10% to full size over the whole Genesis time. Buildings: time to emerge and become operational, no pitch. `disable_genesis = 1` and preplaced scripted buildings stay instant. Cost, hit points and death plasma unchanged.
- 🟢 `vehicle_description = Heavy assault unit` — Optional vehicle description shown in the Database. If absent, the Description row is not shown.
- 🟢 `purchase_cost = 1000` — Authored Plasma unlock cost shown in the Database when defined. Only unowned Host Stations with a defined price are offered for purchase in the Workshop. Ownership and the equipped Host Station are stored in the player profile.
- 🟢 `disable_database = 0` — Vehicle, Weapon and Building: 1 hides it from the Database and the Workshop (offers, owned items and mounted gun rows; for a Weapon, from the armament list of the cards). It stays usable in game, including as a mounted gun, and keeps contributing to its parent's Score. Off by default; 0, absent or invalid = normal listing. The old `hide_from_database` key is no longer read.
- 🟢 `upgrade_cost = 400` — Fixed Plasma price paid for each upgrade of this vehicle, Host Station or autonomous gun. Zero is free. If absent or invalid, the price is the displayed base production cost times the unupgraded Score times the global multiplier, rounded to the nearest integer. The price stays fixed across upgrade levels. Each unit has 10 Upgrade Points.
- 🟢 `briefing_size = 100` — Size of the unit in the briefing and debriefing preview, 1-10000: larger = bigger model. 0, absent or invalid = classic radius framing. Gameplay geometry, collisions and saves are unchanged.
- 🟢 `briefing_xyz = 0|0|0` — Preview offset in camera axes (X right, Y down, Z away from the camera), independent of `briefing_size`. Applied after screen placement, so it does not rotate with the model. Each axis -100000..100000; an invalid group keeps the previous value; absent or `0|0|0` = classic placement.

### Stats and physics

- 🔵 `energy = 1000` — Hit points (energy) of the Vehicle. In vanilla this value is also the Genesis cost of the unit; production_cost overrides the price without touching the hit points.
- 🔵 `shield = 20` — Armor as a percentage from 0 to 100: it reduces incoming damage. 100 makes the unit immune to the regular damage formula.
- 🟢 `dodge_chance = 10%` — Chance for a physical projectile to pass through the unit. Accepts 0..1 or 0..100%; absent or invalid = 0. Buff bonuses add percentage points. Applies once per projectile and target.
- 🔵 `mass = 400` — Mass of the Vehicle. Together with force and airconst it decides acceleration and how hard the unit is to push around.
- 🔵 `force = 20000` — Engine thrust. Higher values accelerate the unit faster and raise its top speed together with airconst.
- 🔵🟢 `maxrot = 1.0` — Maximum turn rate. For `gun_type = radar` and `gun_type = spawner`: continuous rotation around the mount axis in radians per second; zero, negative or non-finite = no rotation. If maxrot is missing, `spawner` stays still and `radar` keeps the vanilla default.
- 🟢 `unit_does_twist` or `unit_does_twist = 3` — Spins a mobile unit on its vertical axis at a steady visible rate; turning never adds to or cancels it. Collisions, guns and muzzles follow, not the cockpit view. Intensity 0 to 10 scales `maxrot` (1 = 10%); bare flag = 3. Waiting or destroyed units keep the angle, also after loading. Absent, 0, invalid or nonpositive `maxrot` disables it.
- 🟢 `unit_does_flux` or `unit_does_flux = 10` — Bobs a mobile unit every 6 seconds, whatever its orders or controls; collisions, mounted guns, muzzles and cockpit view rise with it. Intensity 0 to 10 scales the 25-unit maximum lift; bare flag = 10. Waiting or destroyed units keep the height, also after loading. Absent, 0 or invalid disables it.
- 🔵 `airconst = 500` — Air resistance / drag. Higher values brake the unit harder and lower its top speed; top speed is roughly where drag balances force.
- 🔵🟢 `height = 200` — Preferred flight height above the ground for flying classes (heli, plane, glider, zeppelin, ufo). On a GUN mounted on a building it is the reach of the ray that looks for its support; with nothing under it inside that reach the gun is destroyed (see `game.gun_fall_tolerance`). Absent = 150.
- 🔵🟢 `radius = 20` — Fallback physical sphere of the unit. A valid active `collision_shape` takes priority, followed by active `coll_*` spheres.
- 🔵🟢 `overeof = 10` — Distance between the unit origin and the ground. If absent, it is calculated from the lowest collision of the hull and its living Unit Guns / modules, and updated when one is destroyed. The hull height comes from the collision shape, otherwise from the collision spheres, otherwise from the vanilla `radius` sphere (25 if there is none). An `overeof` written in the script always wins, also with `collision_shape_normal`: on the ground the unit rests exactly at that height, even if the shape or the Unit Guns reach lower (they sink) or higher (it hovers). Walls and other units still collide with the full shape.
- 🔵 `vwr_radius = 20` — Collision radius used by the viewer / player camera while the unit is controlled or observed.
- 🔵 `vwr_overeof = 30` — Vertical offset used by the viewer. In practice it sets the camera height when the player enters the unit.
- 🔵 `max_pitch = 1.2` — Scales the engine sound pitch with speed. Despite the name it does not tilt the model; it is used by the movement-sound code.
- 🔵 `radar = 2` — Radius, in sectors, of the area the unit reveals around itself on the map (fog of war). 0 means no radar. Absent = 1. Database Radar uses the greatest effective radar of the unit and its mounted guns; Power is rated separately. Each Radar/Power upgrade adds one radar sector (up to 255) and increases eligible generator power by 8% of its base per level (rounded, at least +1 per level, capped at 255).
- 🔵 `unhide_radar = 1` — Radius, in sectors, in which the unit reveals enemy units that use hidden. Sectors uncovered this way make hidden enemies visible to this faction.
- 🔵 `hidden = yes` — Makes the unit invisible to other factions. It is revealed only inside the area covered by another unit's unhide_radar.
- 🔵 `add_energy = 200` — Upgrade-only (gem / script): adds the value to the current energy instead of replacing it.
- 🔵 `add_shield = 10` — Upgrade-only: adds the value to the current shield.
- 🔵 `add_radar = 1` — Upgrade-only: adds the value to the current radar radius.
- 🔵 `add_unhide_radar = 1` — Upgrade-only: adds the value to unhide_radar.
- 🟢 `disable_collision = 0` — Vehicle and Weapon: 1 disables contacts with units, shots, terrain and buildings for all collision shapes. Weapons cannot lock onto or hit the actor, blasts pass over it, and mounted guns cannot absorb carrier damage. Gravity, map bounds, lifetime and outgoing timed blasts still apply. 0, absent or invalid = normal collisions.
- 🟢 `push_resistance = 0.5` — Resistance to weapon and event push, 0-1 (above 1 is clamped). Reduces intensity by `1 - push_resistance`: 0 = full push, 0.5 = half intensity and a quarter of the nominal push distance. Also applies to Host Stations; static GUNs are excluded. Reference: 0-0.10 scouts, 0.15-0.30 light, 0.30-0.55 medium, 0.55-0.70 heavy, 0.80-0.90 super-heavy.
- 🟢 `at_death_push_force = 1.0` — Radial push intensity 0-10 at actual death. Applies to eligible units inside `at_death_push_radius`, including allies. Uses the shared push response described under Weapons. Static GUNs and missiles are excluded. 0, negative, invalid or absent disables push. Single-player only.
- 🟢 `at_death_push_radius = 300` — 3D radius of the death push, in world units. Needed together with `at_death_push_force`; 0, negative, invalid or absent = no push. 300 reaches the units around the dead one (squads spawn on a 100-unit grid) without covering a whole sector (1200).
- 🟢 `at_death_push_falloff = 0` — 1 = the push fades linearly to zero at the radius; 0 or absent = full intensity everywhere inside the radius, nothing beyond it.
- 🟢 `at_death_energy = 5000` — Damage dealt on death to every unit inside `at_death_energy_radius` (allies included; missiles excluded), reduced by the target's shield. 0, negative or absent = no damage. Not used in network games.
- 🟢 `at_death_energy_radius = 300` — 3D radius of the death damage, in world units. 0, negative, invalid or absent = no damage.
- 🟢 `at_death_energy_falloff = 1` — 1 = the damage fades linearly to zero at the radius; 0 or absent = full damage everywhere inside the radius.
- 🟢 `disable_genesis = 1` — Vehicle only, every class including Host Stations. `1` removes the Genesis plasma at creation and death: the unit appears instantly with no plasma, scale-in or sound (`dest_fx` create effects still play) and dies without plasma (the wreck still falls and explodes). `at_death` removes only the death plasma, `at_birth` only the creation Genesis (both any case). `0`, absent or invalid = vanilla.
- 🟢 `air_dead = 1` — Flyer and UFO only: `1` skips the falling wreck (`CrashOrLand`) and plays `DEATH2` in mid-air at the death position (the player destroyed-unit camera/message stays in the sky). Add `disable_genesis = at_death` to remove the mid-air death plasma too. Ground vehicles ignore it; `0`, absent or invalid = vanilla.

Mobile Power turns a vehicle into an energy source for nearby allies. A unit and the guns mounted on it are never healed by their own generator: only another unit's mobile Power or a power station can heal the unit. Generators never add up: in overlapping areas only the strongest allied one heals and only the strongest enemy one drains.

- 🟢 `power = 100` — Mobile energy given to nearby allies (and drained from nearby enemies), on the same 0-255 scale as Building `power`: at the generator it works like a power station of the same value in the unit's sector, then it fades as set by `power_falloff`. Scaled by `game.powerstation_energy_multiplier` like every power source.
- 🟢 `power_radius_xyz = 1500|60|1500` — Size of the Power area, in the generator's own frame. `X` and `Z` are the half-axes of the horizontal ellipse where allies get energy (height does not matter). `Y` only shapes the Power Field: its column runs from the ground under the generator up to `Y` above it. `X` and `Z` must be greater than 0 and `Y` 0 or more; absent or invalid = no mobile Power.
- 🟢 `power_falloff = 1` — 1 reduces Power effect strength with distance; 0 keeps it uniform within the power_radius_xyz ellipse.
- 🟢 `power_field_id = 3` — ID of the visual/audio Field associated with this Vehicle mobile Power. The Field fills the power_radius_xyz volume, so its `spawn_radius_xyz` and `spawn_offset_xyz` are ignored. -1, absent or unknown ID = no Power Field.
- 🟢 `damaged_force_malus = -50%` — Force modifier while damaged. Example: -50% reduces force by 50%.
- 🟢 `damaged_maxrot_malus = -50%` — maxrot modifier while damaged. Example: -50% reduces maxrot by 50%.
- 🟢 `damaged_mgun_shot_time_malus = -50%` — MGUN fire-rate modifier while damaged. Example: -50% reduces MGUN rate of fire by 50%; 0 or absent = unchanged.
- 🟢 `damaged_shot_time_malus = -50%` — Weapon fire-rate modifier while damaged. Example: -50% reduces Weapon rate of fire by 50%; 0 or absent = unchanged.
- 🟢 `damaged_snd_pitch = -50%` — Pitch modifier for sounds emitted by the damaged unit. Negative values lower pitch; positive values raise it. 0 or absent = unchanged.
- 🟢 `collision_shape = Data/Collisions/Tiger_Set1.collision` — Model-derived collision made by OpenNeoUA Studio (heli, tank, car, flyer, UFO). A valid profile replaces the physical spheres for movement, vehicle contacts and direct projectile, MGUN and laser hits; AoE and proximity keep their own logic. AI flyers with a shape wider than `radius` also look further ahead for obstacles, so they dodge and climb before the hull hits a building. Empty, 0, absent or invalid = radius / `coll_*`. Limits: 64 convex hulls of 128 vertices. Must match the scale and rotation it was baked from; applies to every texture SET; excludes rotors and FX; turrets stay in their authored pose; regenerate it when the model changes.
  - With exact collisions, landed aircraft use the hull for support. They stay still on slopes and descend at up to 40 units per second when support disappears.
  - If the model origin lies outside the active shape's bounds, the world-space unit marker and life bar use the center of those bounds.
- 🟢 `collision_shape_<state> = Data/Collisions/Tiger_wait_Set1.collision` — Vehicle only: there are two states, `normal` (`collision_shape_normal`; the old name `collision_shape_default` is still read) and `wait` (`collision_shape_wait`, idle/landed pose), used while the unit is in that state; empty, 0, absent or invalid = `collision_shape`. Same rules as `collision_shape`.
  - Landed planes with an active hull descend gradually if their support disappears, stopping on contact with a lower surface.
  - 3D mouse selection (including Jump into Vehicle) uses the active collision shape, else authored collision spheres or legacy radius. Collision-disabled units remain selectable by radius. The nearest hit surface wins, with Host Station module priority; terrain can still occlude units.
- 🟢 `collision_shape = Data/Collisions/Rocket_Set1.collision` — Projectile body made by Studio. A valid profile replaces the weapon's spheres for direct hits on units, swept against the target's shape (or its spheres if it has none). Terrain, building and weapon-vs-weapon impacts unchanged. Fallback, limits and paths as for Vehicles. Ignored by `model = laser`: lasers use spheres and Studio greys out their Collision Shape tab.

Up to 256 manually placed spheres replace the single legacy radius, which helps long, asymmetric or multi-part units.

- 🟢 `coll_num = 3` — Number of manually defined `coll_*` spheres. Range 0-256; negative values become 0.

When using OpenNeoUA spheres for projectile bodies, place overlapping spheres along long models and size them to the body at each position. Use the scaled visual as the reference for local centers and radii.
- 🟢 `coll_act = 0` — Selects the sphere being defined (0-255). Repeat the three `coll_*` lines for each sphere. Active compound spheres replace the legacy physical `radius` sphere even when explicitly set.
- 🟢 `coll_xyz = 50|0|0` — Sphere `X|Y|Z` position relative to unit center. Format: `x|y|z`.
- 🟢 `coll_radius = 200` — Sphere radius.

### Weapons and firing

- 🔵 `weapon = 5` — ID of the primary Weapon, taken from the weapon list (new_weapon).
- 🔵 `mgun = 3` — ID of the secondary machine-gun Weapon.
- 🟢 `num_targets = 3` — Vehicle only: how many targets a missile, guided bomb (vertical_bomb, or bomb with homing keys) or laser salvo can spread over, capped by `num_weapons` of the selected slot. 0, 1 or absent = every shot goes to the primary target. 2-255 = shots are shared round-robin among valid targets (fewer targets are reused). Incompatible weapons ignore it. Also applies to weapon_2/3/4.
- 🔵 `fire_x = 0` — Muzzle position of the projectile on the X axis (right positive), relative to the unit center.
- 🔵 `fire_y = 0` — Muzzle position on the Y axis. The engine Y axis points down, so negative values are higher.
- 🔵 `fire_z = 50` — Muzzle position on the Z axis (forward positive).
- 🔵 `gun_radius = 5` — Machine gun: radius of the hit test against targets.
- 🔵 `gun_power = 4000` — Machine gun: power (damage) of each hit.
- 🔵 `gun_angle = 0.1` — Machine gun: width of the aiming cone. Higher values make the gun more permissive about firing off-axis.
- 🔵 `kill_after_shot = 1` — The unit dies right after firing. Useful for one-shot or suicide units.
- 🔵 `kamikaze = 5000` — Car class only: the unit explodes on contact. The value is the energy of the blast. It is not the same as kill_after_shot.

MGUN is the shared hit-scan machine-gun path. Its range is `game.mgun_range`. MGUN impacts never damage buildings or sectors (units are still damaged), and AI sector attack or capture orders use the primary weapon and stop MGUN fire.

- 🟢 `mgun_name = MGUN` — Display name of the MGUN.
- 🟢 `mgun_wireframe = wireless/otlw38.sklt` — Wireframe skeleton of the MGUN shown in the interface.
- 🟢 `mgun_spread_xy = 20|20` — MGUN spread (format `x|y`): X horizontal left/right, Y vertical up/down.
- 🟢 `mgun_cockpit_camera_recoil = 1.5` — 0-10 first-person MGUN shake intensity. One shake per shot, so it follows mgun_shot_time. Only active in the player's cockpit camera and never moves the vehicle. 0, absent or invalid = no shake.
- 🟢 `mgun_energy = 900` — Energy removed by each MGUN shot. When present, the MGUN fires one shot every mgun_shot_time: sound, FIRE state, spread hit scan and energy hit all happen together. Absent, 0 or invalid = vanilla MGUN (continuous damage from gun_power).
- 🟢 `mgun_angle = 0` — MGUN angle. If absent, falls back to legacy gun_angle.
- 🟢 `mgun_vp_dead = 99` — Legacy VP for the MGUN dead impact; final fallback.
- 🟢 `mgun_base_dead = Data/Models/Base/FX/MGUN_DEAD.BASE` — BASE family for the MGUN dead impact; falls back to mgun_vp_dead.
- 🟢 `mgun_3ds_dead = Data/Models/3ds/FX/mgun_dead.3ds` — 3DS model for the dead impact; takes priority over BASE and VP.
- 🟢 `mgun_vp_megadeth = 99` — Legacy VP for the MGUN megadeth impact; final fallback.
- 🟢 `mgun_base_megadeth = Data/Models/Base/FX/MGUN_MEGADETH.BASE` — BASE family for the megadeth impact; falls back to mgun_vp_megadeth.
- 🟢 `mgun_3ds_megadeth = Data/Models/3ds/FX/mgun_megadeth.3ds` — 3DS model for the megadeth impact; takes priority over BASE and VP.
- 🟢 `mgun_shot_time = 100` — Time between two MGUN shots, shared by player and AI. With mgun_energy it sets the real fire rate (sound, FIRE state, hit scan and energy hit); without mgun_energy it only paces sound, animation and cost.
- 🟢 `mgun_shot_time_user = 100` — Player-specific time between two MGUN shots; absent or zero uses mgun_shot_time.
- 🟢 `mgun_fire_energy_cost = 0.05%` — Energy cost per MGUN shot. 0 or absent = no cost.
- 🟢 `mgun_ground_decal_id = 4` — ID of the new_decal profile used for MGUN world impacts; set its diameter with `mgun_ground_decal_size`. -1 or absent = no decal.
- 🟢 `mgun_ground_decal_size = 3~7` — Manual diameter range in world units, 0..12000. Absent, zero or invalid disables the decal.

**Spread by weapon class.** The axes of `weapon_spread_xyz` that apply depend on the class being fired:

- Bullet, rocket, missile, grenade, arc_grenade (every non-bomb class): X and Y rotate the aim direction; Z is ignored.
- Bomb and vertical_bomb: X (left/right) and Z (forward/back) push each bomb on the ground plane relative to the carrier heading, independent of pitch; Y is ignored. Bombs leave at 20% of the carrier speed, so the push uses a fixed reference launch speed and the scatter grows with the drop height.
- Laser, downward lasers included: no spread.
- Absent, 0 or invalid = no spread on that axis. The Hand Brake reduction applies to all classes; `ramp_up_max_weapon_spread_xy` applies to non-bomb weapons (its X also affects the X of a bomb's spread).

- 🟢 `weapon_spread_xyz = 20|20|20` — Random spread of each projectile, in degrees (`x|y|z`): X horizontal, Y vertical, Z forward/back (bombs and homing bombs only). See the note above for what each weapon class uses. 0, absent or invalid = none. Also applied to player fire.
- 🟢 `weapon_arc_xy = 0|0` — Fixed arc offset for each projectile (format `x|y`): X horizontal, Y vertical. Applied the same way for the player.
- 🟢 `weapon_cone_xy = 0` — XY cone width for each generated projectile, using a uniform conical distribution.
- 🟢 `scope_angle_min_max = -100|100` — Tank/car only: inclusive `min|max` limits of vanilla aim travel (-100 down, 0 parallel, 100 up). Absent = vanilla. Player: outside range, red reticle and firing/lock blocked. AI: primary weapons never fire outside this range at units or sectors (MGun unaffected).

`fire_x_*` controls a virtual firing rack. It is useful for weapons that should visibly walk across multiple muzzle positions or alternate entire salvos.

- 🟢 `fire_x_mode = sequence` — Projectile X mode: sequence = orderly X cycle; random = random X slot; salve_sequence = each whole salvo starts from one side and the next from the other; salve_mirror = splits one salvo and fires half simultaneously from each side.
- 🟢 `fire_x_start = -45` — Initial X position of the firing rack used by sequence/random.
- 🟢 `fire_x_step = 10` — X distance between adjacent firing-rack slots.
- 🟢 `fire_x_slots = 10` — Total number of X slots before the rack cycle resets.

A vehicle can expose up to four Weapon slots. Player and AI switching policies are independent, so the same vehicle may be manual for the player and smart or sequenced for AI control.

- 🟢 `weapon_2 = 2` — Optional second Weapon slot used by the unit.
- 🟢 `weapon_3 = 8` — Optional third Weapon slot used by the unit.
- 🟢 `weapon_4 = 7` — Optional fourth Weapon slot used by the unit.
- 🔵🟢 `num_weapons = 2~4` — Projectiles fired by each shot (side-by-side salvo), not a list of different weapons. Single value = fixed; `min~max` = random count 1-255 per shot. 0 or absent = vanilla single projectile.
- 🟢 `num_weapons_snd_events = 2` — Maximum number of complete weapon sound events generated for a multi-projectile shot, preventing excessive overlap when num_weapons is greater than one.
- 🟢 `num_weapons_2 = 0` — Projectile count used by weapon_2. Single value = fixed; `min~max` = random 1-255; 0 or absent = inherits num_weapons.
- 🟢 `num_weapons_3 = 0` — Projectile count used by weapon_3. Single value = fixed; `min~max` = random 1-255; 0 or absent = inherits num_weapons.
- 🟢 `num_weapons_4 = 0` — Projectile count used by weapon_4. Single value = fixed; `min~max` = random 1-255; 0 or absent = inherits num_weapons.
- 🟢 `weapon_player_switch_mode = manual` — Player changes Weapon manually using the mapped dedicated control.
- 🟢 `weapon_player_switch_mode = sequence` — Player Weapon automatically cycles through weapon, weapon_2, weapon_3, ...
- 🟢 `weapon_player_switch_mode = random` — Player Weapon automatically changes to a random configured slot.
- 🟢 `weapon_ai_switch_mode = smart` — AI picks the Weapon with the highest base energy x the target's `energy_*` multiplier; ties are random. A cluster Weapon whose own `ai_fire_trigger_*` volume holds more than one enemy (or one plus a neighbour, see `cluster_ai_group_radius`) is always preferred; among several, the best wins. Weapons without cluster or fire volume are unaffected.
- 🟢 `weapon_ai_switch_mode = sequence` — AI uses its configured Weapons in sequence.
- 🟢 `weapon_ai_switch_mode = random` — AI selects a random configured Weapon.

### AI behavior

- 🔵 `adist_sector = 1200` — Maximum distance at which the AI wants to attack or interact with a sector.
- 🔵 `sdist_sector = 300` — Minimum safe distance the AI keeps from a sector target.
- 🔵 `adist_bact = 1200` — Maximum distance at which the AI wants to engage another unit (a bact is any actor: vehicles, Host Stations, guns).
- 🔵 `sdist_bact = 300` — Minimum safe distance from another unit. The ideal band is sdist `<=` target distance `<=` adist; too far and the AI approaches, too close and it repositions.
- 🔵 `job_fightrobo = 6` — AI suitability score against Host Stations. Job values do not change damage or speed; they only tell the AI and the Host Station how well the unit fits a task.
- 🔵 `job_fightflyer = 6` — AI suitability score against aircraft (plane, glider, zeppelin, ufo).
- 🔵 `job_fighthelicopter = 6` — AI suitability score against helicopters.
- 🔵 `job_fighttank = 6` — AI suitability score against ground vehicles (tank and car).
- 🔵 `job_conquer = 6` — AI suitability score for conquering sectors.
- 🔵 `job_reconnoitre = 6` — AI suitability score for scouting and reconnaissance.
- 🟢 `job_support = 6` — AI suitability score for the support role. Above 0 together with a live mobile power generator (its own `power` or a mounted `gun_type = power` module), an AI Host Station builds the unit only for support and it ignores normal orders: it goes to the own-land zone where allied vehicles were most recently damaged or destroyed by enemies and covers the group of allies there with the most damage, standing on the side away from nearby enemies. A hot zone with no allies left is ignored: it then covers groups anywhere on own land. It never enters enemy land; with no allies to support it waits near its Host Station. When badly damaged it retreats to heal like other AI units. 0, absent, or no generator = classic behavior. Player units always keep classic behavior.

Support role rules (AI Host Stations only):

- The Host Station asks for one support unit per squad on its own land that has none, at the pace of the level's defence effort (`def_budget`); 0 = it never builds supports.
- The support follows one squad (damaged squads first, then the nearest) and keeps its generator within half of the smaller `power_radius_xyz` X/Z axis from the squad centre.
- It never enters enemy land: when the squad leaves own land it waits at the nearest own sector edge.
- An armed support fights only enemies on own land near its squad; staying with the squad comes first.
- With no squad to follow it waits around its Host Station, at the same distance and outside the station's hull, and does not engage.
- If the generator is destroyed the unit becomes a normal unit and the Host Station can give it other jobs.

AI fight affinities split the broad flyer/tank families into the newer model classes.

- A vehicle with none of the keys below keeps the vanilla behavior: plane, glider, zeppelin, cruiser and ufo use `job_fightflyer`, car uses `job_fighttank`, gun keeps the legacy AI paths, and the unit info panel shows the vanilla six job rows.
- A vehicle with at least one of them uses only its own keys: every job left out counts as 0 and its row is hidden in the unit info panel. `job_fightflyer` then only matters against flying targets without a model class.

- 🟢 `job_fightplane = 6` — AI fight affinity against model = plane.
- 🟢 `job_fightglider = 6` — AI fight affinity against model = glider.
- 🟢 `job_fightzeppelin = 6` — AI fight affinity against model = zeppelin.
- 🟢 `job_fightcruiser = 6` — AI fight affinity against model = cruiser.
- 🟢 `job_fightufo = 6` — AI fight affinity against model = ufo.
- 🟢 `job_fightcar = 6` — AI fight affinity against model = car.
- 🟢 `job_fightgun = 6` — AI fight affinity against model = gun/module.

Three-stage attack loop replacing the old sector/bact pairs: attack, retreat when too close, re-engage once enough separation is recovered. For a Weapon with an `ai_fire_trigger_*` volume these values only steer maneuvering; the volume authorizes fire.

- 🟢 `ai_attack_range = 2100` — Replaces adist_sector and adist_bact. Distance within which the AI enters its attack maneuver.
- 🟢 `ai_retreat_start_range = 140` — Replaces sdist_sector and sdist_bact. Below this distance, the AI starts retreating and moves away from the target.
- 🟢 `ai_retreat_stop_range = 550` — Distance the AI must reach while retreating before it stops retreating and resumes its attack maneuver. Must be greater than ai_retreat_start_range and not greater than ai_attack_range.
- 🟢 `vertical_force_mult = 1.5` — Climb/descent response for player and AI in `heli`, `plane`, `cruiser`, `glider`, `zeppelin`, and `ufo`. Above `1` strengthens the response and enables AI pursuit of airborne targets. Below `1` weakens the response except for AI UFOs, where only values above `1` affect pursuit lift. Player altitude limits still apply. Max `5`; absent, zero, negative or invalid = `1` (vanilla).

### Guns, flaks and radar

- 🔵 `gun_type = flak` — Turret type of a `model = gun` unit. The values are listed below.
- 🔵 `gun_side_angle = 1570` — Turret: maximum turn to each side of the mount direction, in thousandths of a radian (1570 ≈ 90°). Above 3100 the turret turns freely all round. Absent = 0: it cannot turn.
- 🔵 `gun_up_angle = 1500` — Turret: maximum elevation above the mount plane, in thousandths of a radian (1500 ≈ 86°). Absent = 0.
- 🔵 `gun_down_angle = 0` — Turret: maximum depression below the mount plane, in thousandths of a radian. Absent = 0: it cannot aim below its mount. A hanging turret is a normal turret whose model is drawn upside down, with a small `gun_up_angle` and a large `gun_down_angle`.
- 🔵🟢 `gun_type = mg` — Restored cut-content behavior: the flak uses MGUN as its primary weapon. Effective range follows game.mgun_range.
- 🟢 `gun_type = dummy` — Passive module. Attached Unit Guns and dummy guns configured as vehicle spawners do not aim or fire. A dummy spawner needs no radar or power role.
- 🟢 `gun_type = radar` — Rotates continuously through 360 degrees around its mount without pitching; it does not search or attack. Speed is `maxrot` in radians per second (a turn takes about 6.283 / maxrot seconds); zero, negative or non-finite stops it. `gun_*_angle` limits do not restrict the scan. `radar` still sets the visibility range.
- 🟢 `gun_type = power` — Compatible with power and power_radius_xyz. The gun does not attack but supplies energy to nearby units.
- 🟢 `gun_type = spawner` — Passive gun using the vehicle spawn settings: does not aim or fire; still unless `maxrot` is set, then rotates continuously on its mount. With a valid spawn setup it can show the world cooldown bar. When it dies, every living unit it spawned dies too, without exception (invulnerable, spawn-protected or still spawning), and their at-death spawns are cancelled.
- 🟢 `gun_levitate = 0` — gun/flak classes only: 1 prevents falling without a supporting surface. 0, absent or invalid = normal falling behavior.

Radar guns and legacy dummy guns with `radar` above 1 show a framed `RDS` value above their HUD wireframe. The value is the current radar radius in sectors. Power guns and passive mobile generators show their output as `PWR` in the same frame and position.

### Host Stations and mounted guns

- 🔵 `robo_num_guns = 4` — Number of gun (flak) attachments on the Host Station.
- 🔵 `robo_act_gun = 0` — Selects the gun slot being configured, starting at 0. The `robo_gun_*` lines below apply to that slot.
- 🔵 `robo_gun_pos_x = 0` — X position of the gun relative to the Host Station.
- 🔵 `robo_gun_pos_y = -100` — Y position of the gun (negative is higher).
- 🔵 `robo_gun_pos_z = 0` — Z position of the gun (forward / backward).
- 🔵 `robo_gun_dir_x = 0` — Initial aim direction X of the gun.
- 🔵 `robo_gun_dir_y = 0` — Initial aim direction Y of the gun.
- 🔵 `robo_gun_dir_z = 1` — Initial aim direction Z of the gun.
- 🔵 `robo_gun_type = 95` — ID of the Vehicle (model = gun) used as this gun.
- 🔵 `robo_gun_name = Main_Gun` — Name of the gun.
- 🔵 `robo_dock_x = 0` — X position where the Host Station releases newly created units.
- 🔵 `robo_dock_y = 0` — Y position where units are released.
- 🔵 `robo_dock_z = 0` — Z position where units are released.
- 🔵 `robo_coll_num = 3` — Number of extra collision spheres of the Host Station.
- 🔵 `robo_coll_act = 0` — Selects the collision sphere being configured, starting at 0.
- 🔵 `robo_coll_x = 0` — X position of the sphere relative to the center.
- 🔵 `robo_coll_y = 0` — Y position of the sphere.
- 🔵 `robo_coll_z = 0` — Z position of the sphere.
- 🔵 `robo_coll_radius = 300` — Radius of the collision sphere.
- 🔵 `robo_viewer_x = 0` — X position of the player camera while controlling the Host Station.
- 🔵 `robo_viewer_y = -200` — Y position of the player camera.
- 🔵 `robo_viewer_z = 0` — Z position of the player camera.
- 🔵 `robo_viewer_max_up = 0.5` — Upward rotation limit of the player camera.
- 🔵 `robo_viewer_max_down = 0.5` — Downward rotation limit of the player camera.
- 🔵 `robo_viewer_max_side = 1.0` — Sideways rotation limit of the player camera.
- 🔵🟢 `robo_does_twist` or `robo_does_twist = 3` — Turns an idle Host Station at current `maxrot` scaled by intensity (0 to 10, decimals allowed, 1 = 10%). The bare flag uses 3 (30%). Pauses under direct control, including its guns. Absent, 0, invalid intensity or nonpositive `maxrot` stops the turn.
- 🔵🟢 `robo_does_flux` or `robo_does_flux = 10` — Scales the Host Station's idle vertical motion with intensity from 0 to 10, decimals allowed (1 = 10%). The bare flag uses 10. Zero or invalid intensity disables it. When absent, the classic player-only bob remains.

Universal Unit Guns extend the Host Station gun system so guns and functional modules can be mounted on ordinary vehicles too. `unit_gun_protect` turns a mounted gun into a damage layer: it must be destroyed before the parent can be damaged directly.

- 🟢 `unit_num_guns = 2` — Evolution of robo_num_guns: number of guns/modules that can be attached to any supported unit, including Host Stations.
- 🟢 `unit_act_gun = 0` — Selects the mounted gun being defined (0, 1, ...). Repeat the `unit_gun_*` lines for each gun.
- 🟢 Mounted module icon — A live `unit_*` gun or module whose own vehicle `type_icon` is an image path shows that image among the parent unit's Status Icons, inside and above the unit; a glyph key shows nothing there. Twin modules with the same icon show it once; it disappears when the module is destroyed. Host Stations are excluded.
- 🟢 `unit_gun_pos_xyz = 0.0|-200.0|55.0` — Mounted gun local `X|Y|Z` position. Format: `x|y|z`.
- 🟢 `unit_gun_dir_xyz = 0.0|0.0|1.0` — Mounted gun initial `X|Y|Z` direction component. Format: `x|y|z`. The turret's `gun_side_angle` is centred on this direction: point it away from the hull to keep the turret from swinging into it.
- 🟢 `unit_gun_type = 95` — Gun/module type ID. A gun mounted on a unit that is still in Genesis is born with it: same Genesis time and scale, on the scaled mount point, turning with the carrier. Guns mounted on a unit or a Host Station die on their mount at once and use only the `airexplode` sound, palette and shake with the `air_destroyed` FX: their `explode` keys and `destroyed` FX never play, and they leave no death decal or crater on the ground. Building guns use both: `airexplode`/`air_destroyed` when destroyed (also when the building under them collapses), then `explode`/`destroyed` when they hit the ground.
- 🟢 `unit_gun_name = FLAK` — Display/internal name assigned to this mounted gun.
- 🟢 `unit_gun_protect = 1` — 1 lets a gun/module with active collisions absorb direct damage for the parent vehicle. Use `unit_gun_show_ui` to show the module.
- 🟢 `unit_gun_show_ui = 1` — 1 makes this gun/module a target of its own, on a vehicle or a Host Station: mouse cursor and life bar, weapon lock, Cycle Target and squad attack orders. It stays off the map, radar and squad lists. 0, absent or invalid = hidden, counted as the parent unit.
- 🟢 `unit_gun_side_angle = 725` — Overrides the horizontal turn limit for the current gun mount, in thousandths of a radian. Values above 3200 are capped at 3200. Above 3100 allows full rotation. Zero locks horizontal aiming. Missing or invalid values use the gun type's side limit.
- 🟢 `unit_gun_up_angle = 1200` — Overrides the upward aiming limit for the current gun mount, in thousandths of a radian. Values above 1600 are capped at 1600. Zero allows no upward aim. Missing or invalid values use the gun type's up limit.
- 🟢 `unit_gun_down_angle = 100` — Overrides the downward aiming limit for the current gun mount, in thousandths of a radian. Values above 1600 are capped at 1600. Zero allows no downward aim. Missing or invalid values use the gun type's down limit.
- 🟢 `unit_gun_no_switch = 1` — 1 skips this mounted gun with F6 or the next-unit button. Clicking it to take control enters its parent vehicle. Hover shows the carrier's HUD unless `unit_gun_show_ui = 1` exposes the gun as its own target. 0, absent or invalid = normal control switching. Weapons fired by a mounted gun never hit the parent unit or its other mounted guns.

### Appearance (models, VP, 3DS)

- 🔵 `vp_normal = 10` — ID of the visual model (VP) used in the normal state.
- 🔵 `vp_fire = 11` — ID of the model used while the unit is firing.
- 🔵 `vp_wait = 12` — ID of the model used while the unit is idle.
- 🔵 `vp_dead = 13` — ID of the model used when the unit is destroyed.
- 🔵 `vp_megadeth = 14` — ID of the model used for a heavy death (crash or hard impact).
- 🔵 `vp_genesis = 15` — ID of the model used for the creation (beam-in / Genesis) effect.

Physical Bruch fragments use the normal, goingdown and explode sound events. See [Bruch](#bruch-bruchcfg).

**Kamikaze decals.** When a `model = kamikaze` Weapon detonates with a positive `trigger_radius`:

- The carrier's destruction decal is created at the nearest world surface (terrain or building) touched by that sphere, tangency included. No contact = no decal, also for the later wreck impact. `size` sets the decal size, not the contact radius.
- The payload's decal and its crater or dent use the same point; the deformation also works without a decal.
- Absent, zero or invalid `trigger_radius` keeps the normal Vehicle decal. For Tank and Car, a death that begins in the air creates no decal, also on the later crash path. Decal limits apply.

- 🟢 `ground_decal_id = 1` — ID of the reusable new_decal profile. Vehicles spawn on grounded destruction; Weapons spawn on real world impact. -1, absent or unknown ID = no decal.
- 🟢 `ground_decal_size = 80~120` — Manual diameter range in world units, 0..12000. Absent, zero or invalid disables the decal. Very wide decals (radius above about 400, i.e. diameter about 570+) are laid flat from above on terrain and also mark slopes facing away from the centre, so they are not cut into pieces by hills.
- 🟢 `crater_radius = 120~160` — Vehicle: radius of the crater dug under the wreck when it ends on the ground (same moment as the destruction decal), in world units; fixed value or `min~max` (0..12000). Needs `crater_depth`: if either is missing, zero or invalid there is no crater (vanilla). A vehicle still in the air, or a multiplayer game, digs nothing.
- 🟢 `crater_depth = 40~60` — Vehicle: depth of the crater centre, `min~max` (0..12000). Never more than half the radius.
- 🟢 `crater_rim = 20` — Vehicle: raised rim in % of the depth (0..100). Absent = 20; invalid = no crater.
- 🟢 `cockpit_camera_offset_xyz = 0|0|0` — Cockpit camera `X|Y|Z` offset. Format: `x|y|z`. Defining it enables the cockpit camera for the unit; without this key the unit uses the classic view. `0|0|0` counts as defined. The view key (default C, remappable in Input Settings) switches such a unit between cockpit and classic view; on other units it does nothing. A message in the top-left log confirms each switch. The choice applies to every unit with a cockpit until the mission ends; each mission starts in cockpit view.
- 🟢 `cockpit_gun_camera_recoil = 2.0` — 0..5 multiplier for cockpit camera recoil from the gun. Does not alter physics, aiming or projectile origin.

Each lifecycle state can have its own external visual. External assets extend, never remove, the original VP states.

- Keep related BASE states and their skeleton and animation files in one model folder. Name each BASE after its state.
- Add a `Textures/SetN/` subfolder beside the BASE to enable set-specific ILBM textures. The BASE and its animations can use the same texture name across sets.
- ILBM texture lookup (same order in the game and in OpenNeoUA Studio), stopping at the first file found:
  - `Textures/SetN/` of the active set.
  - The BASE folder, then its `Textures/` folder.
  - Any subfolder of the model folder, even another set's. If several files share the name, the active set's folder wins, then alphabetical order. The game logs a warning when it uses another set's folder or must choose among several files.
  - `Models/Sectors/SetN/Textures/` (shared textures of the active set).
  - A PNG with the same name in the model folders.
  - The `SET.BAS` of the level's set, also for units built during play and for external 3DS models.
  - The `SET.BAS` of Set1 as the last resort (logged as a warning).
- The lookup never leaves the model folder, except for the shared set textures and the two `SET.BAS` files.

- 🟢 `base_<state> = Data/Models/Base/VEHICLE.BASE` — External BASE for normal, fire, wait, dead, megadeth or genesis; falls back to `vp_<state>`. A dead visual without persistent geometry reuses the normal visual during DEATH1, so the falling wreck stays visible. A BASE shared by Genesis and a regular state gets the faction plasma tint only during Genesis or beam playback.
- 🟢 `3ds_<state> = Data/Models/3ds/vehicle.3ds` — External 3DS model for a lifecycle state (same states as `base_<state>`); takes priority over `base_<state>` and `vp_<state>`.
- 🟢 `scale_xyz = 1.0|1.0|3.0` — `X|Y|Z` visual scale of all VP/BASE/3DS states, including dead and megadeth. Does not change collision geometry. Default: 1.0. Format: `x|y|z`.
- 🟢 `orientation_xyz = 0|0|0` — Fixed visual orientation in degrees around the `X|Y|Z` axes of the active main VP/BASE/3DS model. 0 or absent = no rotation. Format: `x|y|z`.
- 🟢 `spin_xyz = 0|0|0` — Continuous visual spin of the main VP/BASE/3DS model around each local axis. Strength 0–10 per axis, decimals allowed. 0 or absent = no spin. Format: `x|y|z`.
- 🟢 `tint = 40|120|255|255` — RGBA tint applied to the active main VP/BASE/3DS visual. It never tints the Genesis plasma: the Genesis uses the faction colour, and the Resistance keeps the original cyan.

Vehicle, Weapon and Building particles share one unified `particle_fx_*` system with three modes (`periodic`, `persistent`, `rise`) and `3ds` -> `base` -> `vp` visual priority. `rise` puffs stay where born (leaving trails on moving units/missiles), stop on cloaked/dying/dead entities, and use an entity emitter pool independent of `gfx.ground_decal_effect_limit`.

- 🟢 `particle_fx_mode = periodic` — Required mode: `periodic` (intermittent attached visuals), `persistent` (active while alive), or `rise` (climbing puffs/trails). Missing or invalid mode disables the effect.
- 🟢 `particle_fx_3ds = Data/Models/3ds/FX/decoration.3ds` / `particle_fx_base = Data/Models/Base/FX/DECORATION.BASE` / `particle_fx_vp = 99` — Visual source in all modes (priority: `3ds` -> `base` -> `vp`; `0` clears).
- 🟢 `particle_fx_tint = 255|95|70|200` / `particle_fx_fade_inout = 500|500` — RGBA tint and `in|out` fade in ms. Absent in `rise` defaults to dark-gray `70|70|70|150` and `3000|20000`.
- 🟢 `particle_fx_offset_xyz = 0|0|-40` / `particle_fx_random_max_offset = 100%` — `X|Y|Z` center offset plus random spread (`%` of unit silhouette or fixed distance; `0` = exact offset; absent in `rise` = `100%`).
- 🟢 `particle_fx_duration = 1000` / `particle_fx_count = 2~7` / `particle_fx_interval = 500~1500` — Instance/puff lifetime (single ms or `min~max`; defaults: `1000` in `periodic`, `4000~7500` in `rise`), spawn count (`0~50`, `rise` default `10~30`), and `periodic` spawn interval (`ms` or `min~max`).
- 🟢 `particle_fx_scale_xyz = 1.0|1.0|1.0` / `particle_fx_spin_xyz = 0|0|0` / `particle_fx_vp_trail_<tint|scale_xyz|fade_inout>` — `periodic`/`persistent` visual scale, spin (`0-10`) and VP trail tint/scale/fade controls.
- 🟢 `particle_fx_active_time = 0` — `rise` emission window in ms (`0` or absent = whole entity life; positive `ms` or `min~max` enables `particle_fx_retrigger_interval`).
- 🟢 `particle_fx_<key> = <value>` — Additional `rise` keys with the same values, limits and defaults as `new_decal` `effect_<key>` (percentages refer to entity radius): `size`, `growth`, `rise_speed`, `drift`, `intensity`, `chance`, `retrigger_interval`.

Damaged-state visuals are coupled to optional gameplay penalties. This means the damaged state can be purely cosmetic, or it can also reduce movement, turning and weapon cadence once the configured HP threshold is crossed.

- 🟢 `damaged_fx_vp = 138|138|138` — VP visuals generated while the unit is damaged. Multiple VP IDs may be separated by `|`. Repeated damaged_fx_3ds lines can add 3DS visuals.
- 🟢 `damaged_fx_3ds = Data/Models/3ds/FX/damaged.3ds` — Optional damaged-state 3DS model. Repeat the line to add multiple 3DS candidates to the random visual selection alongside VP entries.
- 🟢 `damaged_fx_scale = 1.0~1.7|1.0~1.7|0.2~0.3` — Scale of the damaged FX per VP, in the order of `damaged_fx_vp`; separate entries with `|`, each a single value or `min~max`. A single value or range applies to all VPs and 3DS visuals. Missing, non-positive or invalid entries = 1.0. With several entries, 3DS visuals use 1.0.
- 🟢 `damaged_fx_threshold = 30%` — HP threshold below which damaged FX activate. With %, uses maximum HP; without %, uses a fixed HP amount.
- 🟢 `damaged_fx_count = 1~3` — Random number of damaged FX generated per trigger. A single value gives a fixed count. Runtime maximum: 32.
- 🟢 `damaged_fx_interval = 500~1500` — Random interval in milliseconds between damaged-FX triggers. A single value gives a fixed interval.
- 🟢 `damaged_fx_random_max_offset = 25%` — Maximum random offset from the unit center. With %, effects spawn inside the unit silhouette (its `collision_shape` when present, otherwise the visual model; rotor blades and thin parts excluded): 100% = whole body, 25% = central core. Without %, a fixed distance in world units.
- 🟢 `damaged_fx_trail_only = 1` — 1 hides the main VP model while keeping its trails, particles and child effects active.

### Destruction and effects

- 🔵 `dest_fx = death_46_0_0_0` — Effect spawned on destruction. Format `type_ID_X_Y_Z`: `death` (normal destruction) or `megadeth` (heavy crash or surface hit), the effect ID (Bruch first, then a legacy Vehicle), then the X, Y, Z offset from the unit center. A fifth number can enable acceleration. `|` is also accepted as separator.
- 🔵 `ext_dest_fx = death_46_0_0_0` — Extended variant of dest_fx, with the same format. Rarely used. Alias: extended_dest_fx.
- 🔵 `scale_fx = 1_5_2.5_1500_292_291_290_289` — Scaled animation effect, usually referenced by dest_fx. Legacy format `start_speed_accel_duration_vp1_vp2`. The first three values set initial scale, scale velocity and scale acceleration. Duration is in milliseconds. Use a Bruch profile for new effects.

A Vehicle `begin_fx` block references a [Bruch](#bruch-bruchcfg) profile and controls when and where it spawns.

- 🟢 `begin_fx` — Starts an effect reference. Close the block with `end`.
- 🟢 `trigger = destroyed|air_destroyed` — Runs on ground or air destruction. Join multiple events with `|`. Any unknown trigger rejects the block.
- 🟢 `bruch_id = 1000` — Looks up a profile in Bruch first. If the same ID has no Bruch entry, uses the legacy Vehicle if it exists. Valid IDs are 1–65535. An invalid or missing ID disables a reference block.
- 🟢 `count = 2~4` — Number emitted per event. Use a fixed value or `min~max`. Maximum 32. Missing or invalid = 1.
- 🟢 `offset_xyz = -20|0|20` — Local X/Y/Z spawn offset. Each axis accepts a fixed value or `min~max`. It rolls independently for each instance. Legacy physical effects retain their original radius-based offset.
- 🟢 `launch_xyz = -30~30|-20|-30~30` — Local initial velocity for physical effects. Each axis accepts a fixed value or `min~max`. Omitted = zero initial velocity. Legacy Vehicle-style effects keep their original launch from the offset.
- 🟢 `random_rotation = 0` — 1 rolls a random orientation per instance. 0, absent or invalid preserves the normal orientation. Spawn position and launch direction stay independent.

```
begin_fx
    trigger = air_destroyed
    bruch_id = 1000
    count = 1~4
    launch_xyz = -15~15|-30~-15|-15~15
end
```

### Buffs

- 🟢 `buff_id = 1|3` — IDs of the new_buff profiles the unit is born with, separated by `|` (up to 16, repeated IDs count once). Born Buffs are permanent and never lost when something else buffs the unit. Invalid items and unknown IDs are skipped (unknown IDs also log a warning); -1, absent or nothing valid = no Buff.

### Sounds, palette flashes and shakes

- 🔵🟢 `snd_<event>_sample = sounds/engine.wav` — Sound file played for the event; accepts legacy relative paths and canonical `Data/...` paths. Events: normal (engine loop), fire, wait, genesis, explode, airexplode (OpenNeoUA: explosion in flight, also for a gun mounted on a flying unit), crashland (hits the ground), crashvhcl (hits a vehicle), goingdown (falling), cockpit, beamin, beamout, build, spawn (OpenNeoUA: loops while the spawn state of `vp_spawn` is active, see below).
- 🔵 `snd_<event>_volume = 120` — Volume of the event sound.
- 🔵🟢 `snd_<event>_pitch = 0` — Pitch of the event sound. Accepts `min~max`.
- 🔵 `snd_<event>_ext = 1_100_22050_0_0_sounds/extra.wav` — Additional sample for the event. Format loop_volume_sampleRate_offset_sampleCount_file.
- 🟢 `snd_<event>_fade_inout = 150|300` — Volume fade-in and fade-out of the event sound in milliseconds (format `in|out`). A one-shot sample fades out over its own length; a looping sound only fades in. If both fades are longer than the sound they shrink together. 0 or absent = no fade.
- 🔵 `pal_<event>_slot = 1` — Screen color flash: effect type (1 red, 2 blue, 3 green, 4 inverse, 5 dark inverse, 6 black and white, 7 turquoise inverse). Events are the same as for snd_.
- 🔵 `pal_<event>_time = 500` — Duration of the color flash in milliseconds.
- 🔵 `pal_<event>_mag0 = 1` — Starting intensity of the flash.
- 🔵 `pal_<event>_mag1 = 0` — Final intensity of the flash. The intensity fades linearly from mag0 to mag1.
- 🟢 `pal_<event>_fade_inout = 150|300` — Fade-in and fade-out of the color flash in milliseconds (format `in|out`). The fade-out ends together with `pal_<event>_time`; a looping effect only fades in. 0 or absent = no fade.
- 🔵 `shk_<event>_time = 300` — Duration of the shake in milliseconds.
- 🔵 `shk_<event>_mag0 = 1` — Starting intensity of the shake. A non-zero `mag0` or `mag1` enables the shake.
- 🔵 `shk_<event>_mag1 = 0.5` — Final intensity of the shake.
- 🔵 `shk_<event>_x = 1` — Shake strength on the X axis.
- 🔵 `shk_<event>_y = 1` — Shake strength on the Y axis.
- 🔵 `shk_<event>_z = 1` — Shake strength on the Z axis.
- 🔵 `shk_<event>_mute = 0` — Legacy shake distance attenuation factor (with `game.smart_effect_falloff = yes` it scales the shake reach by `(0.02 / mute)^0.6`, at most 2x; `0` or `0.02` leave it unchanged).
- 🟢 `shk_<event>_fade_inout = 150|300` — Fade-in and fade-out of the camera shake in milliseconds (format `in|out`). The fade-out ends together with `shk_<event>_time`; a looping effect only fades in. 0 or absent = no fade.
- 🔵🟢 `snd_genesis_pitch = auto` — `auto` = automatic Genesis sound pitch: the higher the unit's HP, the lower the pitch (opt-in, exact value `auto`). A number or `min~max` overrides it; absent = normal default. An explicit `building_time` overrides this setting and caps the automatic pitch at the 10-second reference.

### OpenNeoUA special features

- 🟢 `spy_ui_radius = 6000` — UFO classes only, player side: radius in which Spy Mode reveals unit interfaces. Toggle with the remappable UFO Spy Mode On/Off action (Spacebar by default) or the fixed middle-mouse shortcut. 0 or absent = disabled.
- 🟢 `spy_ui_radius_sound = sounds/OpenNeoUA/spy_ui.wav` — UFO classes only: optional sound played every time Spy Mode is enabled or disabled. Empty/absent/unloadable = silent.
- 🟢 `zoom_steps = 4` — UFO classes only, player side: maximum number of 1.25x optical zoom-in steps. 0, absent, or invalid locks zoom to 1x (vanilla).
- 🟢 `zoom_step_sound = sounds/OpenNeoUA/spy_zoom.wav` — UFO classes only: optional one-shot played whenever an optical zoom step is actually applied. No sound is played when input is received at an already reached zoom limit. Empty/absent/unloadable = silent.

Vehicle spawners position spawned units relative to the parent unit. Spawned units inherit the source's primary command, waypoint route and aggression, and reuse Genesis overlap separation, including instant spawns.

- 🟢 `spawn_vehicle = 188|21|75` — Vehicle ID spawned by this unit. With several IDs separated by `|`, each spawned unit picks one at random; repeat an ID to make it more likely. Invalid or non-positive entries are skipped; if none is valid, nothing spawns. A single ID works as before.
- 🟢 `spawn_count = 3` — Number of units spawned simultaneously per activation. Default: 1.
- 🟢 `spawn_interval = 6000` — Time in milliseconds between spawn activations.
- 🟢 `spawn_trigger_radius = 1800` — Enemy-presence radius that activates spawning.
- 🟢 `spawn_random_pos = 200` — XZ spawn-position randomization around the parent vehicle.
- 🟢 `spawn_offset_xyz = 0|0|0` — Spawn-position `X|Y|Z` offset from the parent vehicle. Format: `x|y|z`.
- 🟢 `spawn_max_active = 9` — Maximum number of children generated by this unit that may be active simultaneously.
- 🟢 `spawn_instant = 1` — 1 spawns children immediately without the classic Genesis sequence.
- 🟢 `vp_spawn = 42` — Optional VP used while at least one direct child created by periodic spawning is in Genesis. 0, absent or invalid = no VP fallback. Instant spawns do not activate this visual.
- 🟢 `base_spawn = Data/Models/Base/Effects/SPAWN.BASE` — External BASE for the same spawn state. Used when no valid 3DS is available. Missing or invalid falls back to `vp_spawn`.
- 🟢 `3ds_spawn = Data/Models/3ds/SPAWN.3ds` — External 3DS for the same spawn state. Takes priority over BASE and VP. If no source resolves, the regular visual state is used.
- 🟢 `snd_spawn_sample = sounds/OpenNeoUA/spawn.wav` — Spawn-state FX: every `snd_spawn_*`, `pal_spawn_*` and `shk_spawn_*` key of "Sounds, palette flashes and shakes". Starts with the spawn state and loops until it ends (last Genesis child done, death), also without a spawn model; palette and shake hold `mag0` while looping. Absent = silent, no flash, no shake.

A unit can spawn other units when it dies. The same `at_death_spawn_*` keys also work inside a Debuff (see Debuffs). The new units belong to the dead unit's side and inherit its orders. Not used in network games or for missiles.

- 🟢 `at_death_spawn_vehicle = 18|21` — Vehicle ID spawned on death. With several IDs separated by `|`, each spawned unit picks one at random; repeat an ID to make it more likely. Invalid or non-positive entries are skipped; if none is valid, nothing spawns. Absent = no spawn.
- 🟢 `at_death_spawn_count = 2` — Number of units spawned, 1-8. Default 1.
- 🟢 `at_death_spawn_random_pos = 30` — Radius around the dead unit in which spawned units are placed at random. 0, negative or absent = on the spot.
- 🟢 `at_death_spawn_instant = 1` — 1 = units appear at once, without the classic Genesis sequence. 0 or absent = Genesis sequence.
- 🟢 `at_death_spawn_immunity_time = 2000` — Milliseconds the spawned units stay invulnerable. 0, negative or absent = no immunity.
- 🟢 `at_death_spawn_units_eject_force = 1` — Strength of the random push given to each spawned unit, 0-10. 0 or absent = no push.

Radial Shot is an autonomous secondary Weapon system that fires projectiles in all directions. "classic" reacts to nearby enemies repeatedly; "at_death" fires once on unit death.

- 🟢 `radial_shot_mode = classic` — System mode: classic = activates around nearby enemies; at_death = activates once at unit death and fires all projectiles simultaneously.
- 🟢 `radial_shot_weapon = 2` — Weapon ID used by Radial Shot.
- 🟢 `radial_shot_trigger_radius = 1200` — Enemy-presence distance that activates classic mode.
- 🟢 `radial_shot_interval = 5000` — Time in milliseconds between projectile bursts in classic mode.
- 🟢 `radial_shot_shots = 20` — Number of projectiles created per system activation.
- 🟢 `radial_shot_fire_mode = all_at_once` — Classic firing mode: all_at_once = all projectiles together; sequential = one after another. at_death always uses all_at_once.
- 🟢 `radial_shot_vp_launch = 70` — Legacy VP spawned when Radial Shot projectiles launch; final fallback.
- 🟢 `radial_shot_base_launch = Data/Models/Base/FX/RADIAL_SHOT_LAUNCH.BASE` — BASE launch family, relative to Data; falls back to VP.
- 🟢 `radial_shot_3ds_launch = Data/Models/3ds/FX/radial_shot_launch.3ds` — 3DS launch model; takes priority over BASE and VP.
- 🟢 `radial_shot_sequence_delay = 100` — Delay in milliseconds between projectiles when fire_mode = sequential; ignored for all_at_once and at_death.
- 🟢 `radial_shot_vertical_angle = -90~90` — Projectile vertical angle. Single value = fixed angle; `min~max` = random angle in range. Absent = 0.
- 🟢 `radial_shot_horizontal_angle = 0~360` — Projectile horizontal angle. Single value = fixed angle; `min~max` = random angle in range. If absent, projectiles are distributed uniformly across 360 degrees.
- 🟢 `orbiter_weapon = 63` — Weapon ID of a `model = orbiter` Weapon. The unit keeps its orbiters around itself and launches them when its primary weapon fires at an enemy unit (AI, or the player with a locked target) or its primary laser touches one, or by range with the Weapon's `orbiter_trigger_radius`. weapon/weapon_2..4/mgun work as usual. 0, absent or not an orbiter = off (vanilla). Local games only.

## Weapons (Weapons.cfg)

### Identity and class

- 🔵 `new_weapon = 64` — Opens a new Weapon definition with numeric ID 0-127. Invalid IDs are rejected in strict script loading. If the ID already exists, the prototype is rebuilt from scratch.
- 🔵 `modify_weapon = 64` — Reopens an existing Weapon (ID 0-127) so that only the listed values change. Typical use is level files and tech-upgrade blocks.
- 🔵 `end` — Closes the current new_weapon / modify_weapon block.
- 🔵 `enable = 1` — Makes the Weapon available to the given faction (1 Resistance, 2 Sulgogar, 3 Mykonian, 4 Taerkasten, 5 Black Sect, 6 Ghor, 7 neutral). One line per faction.
- 🔵 `disable = 1` — Removes the Weapon from the given faction.
- 🔵 `model = rocket` — Projectile class: rocket (powered rocket), missile (steers toward its target; homing_time limits how long), grenade, and bomb or special (an alias of bomb that drops under gravity). OpenNeoUA adds more classes, described below. A bomb that authors `homing_time` or `homing_force` becomes a guided bomb: it chases targets like a missile (see `homing_time`, `homing_force`, `drive_time`, `force`).
- 🔵 `name = Example_Missile` — Name of the Weapon. Underscores are shown as spaces.
- 🔵 `wireframe = wireless/example.skl` — Wireframe outline of the Weapon shown by the interface.
- 🔵🟢 `type_icon = M` — Icon glyph key or image path of the Weapon, mapped through TYPE_NS.FON into the H_FINDER graphic. Same syntax as the Vehicle `type_icon`.
- 🟢 `weapon_use_vehicle_fire_state = 1` — When this Weapon fires, its carrier Vehicle briefly shows its own fire-state visual (VP, BASE or 3DS); for a mounted Unit Gun the parent Vehicle shows it. 0, absent or invalid = vanilla.

### Special projectile classes

OpenNeoUA adds projectile classes through the existing `model` field.

- 🟢 `model = anti_air_missile` — Missile class that inherits all `model = missile` parameters and flight, while specializing carrier behavior against non-ground targets: AI prioritizes flying units over Host Stations/turrets and both over ground `tank`/`car` units, and never fires this weapon at `tank` or `car` (using MGun instead; mounted turrets stay independent). Player: red reticle and primary fire/lock blocked when aiming at enemy `tank` or `car` (MGun free). Sectors, buildings, Host Stations and turrets are attacked normally. Set `homing_time = 0` to disable target tracking.
- 🟢 `model = vertical_bomb` — Guided bomb fired up or down: it flies toward its target, even one above the carrier, and detonates on contact. Without a valid target it applies `force` downward, including after `homing_time` expires, until an explicit `drive_time` ends. It uses normal gravity and needs `force` greater than its weight to climb. Its AI volume is the vertical cone in both directions; aircraft carrying it do not apply `game.ai_bomber_extra_altitude`.
- 🟢 `model = arc_grenade` — True ballistic arc grenade: flight uses `start_speed`, `grenade_arc_angle` and `grenade_arc_gravity`; `force` is ignored. Player aim is mortar-style: the shell lands where the crosshair meets the terrain; sky or beyond maximum range = 45 degrees, maximum distance. Dispersion = the Vehicle's `weapon_spread_xyz` (X left/right, Y shorter/longer).
- 🟢 `grenade_arc_angle = 60` — Initial vertical launch angle in degrees. With player aiming it is the preferred angle when choosing between the high and the low trajectory.
- 🟢 `grenade_arc_gravity = 35` — Gravity applied during projectile flight, controlling how quickly it falls. 0/absent/invalid = engine-standard gravity.
- 🟢 `model = kamikaze` — The firing unit becomes a kamikaze that closes on its target and detonates. It keeps obstacle avoidance and pending maneuvers; ignores `ai_attack_range`, `ai_retreat_start_range` and `ai_retreat_stop_range`; aggression still drives target and sector choice (no sector target = no sector fuse). The blast also hits building collision surfaces in `Blast_radius`, roofs included, each building slot checked separately with shields, damage rules and `Blast_falloff`.
- 🟢 `trigger_radius = 360` — Kamikaze only: XYZ fuse radius. Detonates when this sphere touches an enemy's collision surface or the active sector target's geometry, including contact during movement.

Artillery Shell supports both a real ballistic trajectory and an emulated vertical-barrage mode.

- Automatic targeting checks range, elevation limits and any radar requirement. It prefers enemy Host Stations, then enemy functional buildings, then enemy units. It picks the nearest valid target within each category, using horizontal distance. A building target defaults to the center of a surviving building slot.
- Manual Tactical Map orders use the selected position. A barrage keeps the position chosen when it was aimed.
- A shell's direct and blast damage both spare functional buildings owned by the firing faction, including power stations, radars and other special buildings. Ordinary sector structures can still take damage regardless of ownership.

- 🟢 `model = artillery_shell` — Artillery/mortar Weapon class with barrage fire, manually controllable from the Tactical Map or managed automatically.
- 🟢 `artillery_shell_mode = vertical_barrage` — ballistic = projectile reaches the target area along a real arc; vertical_barrage = emulated barrage where rounds climb out of view and descend vertically.
- 🟢 `artillery_shell_fall_delay = 2500` — vertical_barrage only: delay before projectiles begin descending from the sky toward targets.
- 🟢 `artillery_shell_transfer_fade_inout = 900|1200` — `vertical_barrage` only, ms `in|out`: fade in from the start of descent over the target, fade out at the end of ascent over the launcher; each fade stays within its own flight phase. A faded-out shell stays hidden while waiting at the top. 0–32767 each, 0 = that side off; missing or invalid = no fades. Visual only.
- 🟢 `artillery_shell_vertical_spread_xz = 2|2` — vertical_barrage only: `X|Z` spread while projectiles rise vertically. Format: `x|z`.
- 🟢 `artillery_shell_speed = 1800` — Projectile speed used by both modes.
- 🟢 `artillery_shell_range_minmax = 1600|8500` — XZ distance from the source within which a barrage area may be selected manually or acquired automatically (format `min|max`).
- 🟢 `artillery_shell_requires_radar = 1` — 1 requires the target area to be visible on the faction radar; 0 permits targeting unrevealed areas.
- 🟢 `artillery_shell_barrage_radius = 900` — Radius of the bombarded area.
- 🟢 `artillery_shell_barrage_shots = 5` — Total number of projectiles available per barrage.
- 🟢 `artillery_shell_barrage_shot_time = 550` — Time in milliseconds between successive shots in a barrage. Default: 250. Zero or negative adds no delay.
- 🟢 `artillery_shell_barrage_cooldown = 14000` — Mortar cooldown in milliseconds, starting after the last projectile of the barrage is launched.
- 🟢 `artillery_shell_arc_height = 3300` — `ballistic` only. Maximum arc height above the line from launch to impact, in game units. Default: 2500. Zero, negative or invalid values give no extra height.
- 🟢 `artillery_shell_vertical_height = 3300` — `vertical_barrage` only. Height climbed above the launcher and starting height above the target for descent, in game units. Default: 2500. Zero, negative or invalid values give no vertical travel. The engine logs a warning and ignores either height key when it does not match the selected mode.
- 🟢 `artillery_shell_airburst = 1` — 1 (default) detonates rounds at the selected target's world Y, even after terminal unit contact. For automatic fire at a functional building, an eligible defending turret supplies the aim point and height. Barrage spread affects X and Z. 0 uses the world surface at each round's own landing point. `ground_decal_id` and `crater_*` work only with 0: an airburst artillery Weapon never marks the ground.
- 🟢 `artillery_shell_manual_mode_only = 0` — 1 leaves only player manual targeting available; 0 also permits automatic acquisition.
- 🟢 `artillery_shell_marker_path = Data/Graphics/Map/Markers/artillery_ring_classic.svg` — SVG or PNG attack-area marker. Select your platform, then click the map or the 3D world to fire. In the 3D world it shows only while you are aiming (laid on the bare terrain, drawn over buildings and units); accepted orders and automatic attacks stay on the map and radar. Selecting a platform and opening Special Abilities cancel each other. Bare filenames resolve in `Data/Graphics/Map/Markers`; empty/missing/invalid = no marker. The art is drawn in the state colour (green = ready or falling, grey = queued, red = invalid target). The frame named by `ui.faction_marker_border` in OpenNeoUA.ini is drawn on top in the owner's faction colour.

Continuous beam instead of a physical projectile. Damage is tick-based, can ramp against the same target and can chain to nearby units. The beam is built from the normal-state visual (`vp_normal`, `base_normal` or `3ds_normal`) repeated every `laser_spacing`. A laser needs exactly one valid AI fire volume (`ai_fire_trigger_cone_forward_xyz` or `ai_fire_trigger_cone_vertical_xyz`): a missing, invalid or duplicate volume is a script error at startup. Forward volumes use normal vehicle combat; the vertical cone gives aircraft bomber behavior and world-down firing. While an AI beam is on the unit it is fighting, the AI keeps it there: it does not switch targets, ground units stop and burn, and the fly-away retreat waits until the unit is right on top of the target.

- 🟢 `model = laser` — Continuous laser Weapon instead of a physical projectile.
- 🟢 `laser_energy_tick_time = 150` — Damage-tick and impact-FX (`vp_dead`, `vp_megadeth`, throttled impact effects) interval in milliseconds when the Laser is used by AI (default 250 if missing or `<= 0`).
- 🟢 `laser_energy_tick_time_user = 150` — Damage-tick and impact-FX (`vp_dead`, `vp_megadeth`, throttled impact effects) interval in milliseconds when the Laser is used by the player (falls back to `laser_energy_tick_time`, default 250 if `<= 0`).
- 🟢 `laser_energy_increment_rate = 500` — Damage growth while the beam stays on the same target; a new target or lost contact restarts it. With `energy_per_second`: energy per second gained every second of contact (`5000` = `+50/s` each second, smooth). Without it: energy added on each successive tick.
- 🟢 `laser_spacing = 20` — Spacing between normal-state VP/BASE/3DS beam visuals. Lower values produce a denser beam. When `coll_*` spheres are configured, their repeated positions follow the same spacing.
- 🟢 `laser_max_energy = 50000` — Maximum damage reached through the progressive increase: energy per second with `energy_per_second`, energy per tick without it. 0 or absent = no limit.
- 🟢 `laser_chain_max_jumps = 6` — Maximum number of additional unit-to-unit jumps after the first target.
- 🟢 `laser_chain_radius = 1200` — Radius around the last hit unit used to search for the next chain target.
- 🟢 `laser_chain_energy_mult = 0.8` — Damage multiplier applied at each chain jump. 1.0 = no loss; 0.8 = each jump retains 80% of the previous damage.
- 🟢 `laser_fade_inout = 90|90` — Fades in world units: in from the muzzle `|` out toward a real impact; 0 = that side off. A missing or malformed group, or a negative or non-finite part = both off; capped at 50000. Also dims opacity and brightness of additive (glowing) beam surfaces. Visual only: damage, collision and impact position unchanged.

Laser rules:

- With `energy_per_second` above 0 the beam drains target energy every frame instead of tick bursts; the tick interval only sets debuff contact and impact FX. Example: `energy_per_second = 2000`, `laser_energy_increment_rate = 6000`, `laser_max_energy = 16000` starts at 20/s, gains 60/s every second and stops at 160/s. HUD and Database show a `+` after the rate.
- Weapon `coll_*` spheres repeat at direct-beam visual positions and hit units, terrain and buildings. The legacy `radius` does not add a central sphere. Zero-radius spheres do not collide. With no `coll_*` spheres, the original continuous collision trace is unchanged. Chain jumps keep their target-based behavior.
- `pal_normal_*` and `shk_normal_*` stay active until the beam stops (their `*_normal_time` is ignored, so only the fade-in applies); launch and hit effects keep their timing.
- In `begin_fx`, `impact_world` runs on world contact and `detonate` on unit or world contact, both at the real hit point.
- With `crater_radius` and `crater_depth` the beam digs a trench along its ground contact path: one crater every half radius (minimum 20 units), each scaled so the trench is as deep as `crater_depth`. A unit hit or no contact ends the trench.
- AI beams cannot damage or debuff allies or remove their Deflect Buff; player beams can still damage allies.
- The beam count is the Vehicle's `num_weapons` (or `num_weapons_2/3/4` of the slot). Every beam starts at its own `fire_x/y/z` muzzle using the vanilla distribution and `fire_x` modes, and a ranged count is rolled once when continuous fire starts. Every direct beam applies its own damage ticks, so concentrating beams raises the total damage.
- `num_targets` limits distinct direct targets, not chain jumps. A chain multiplier above 1 amplifies damage cumulatively after the `laser_max_energy` clamp.
- A direct `debuff_id` applies on contact ticks even when energy is 0 or armor blocks damage. AI lasers still cannot debuff allies.
- `shot_time` does not control beam density: `laser_spacing` and the model scale do. A ready-made animated tube is `Data/Models/Base/New/Shared/Laser_Tube/VP_LASER_TUBE.BASE`.

- 🟢 `model = orbiter` — Projectile carried by a Vehicle through `orbiter_weapon`, never fired from a weapon slot. Orbiters appear one at a time around the carrier and wait. When the carrier fires its primary weapon at an enemy unit (AI, or the player with a locked target), or its primary laser touches one, waiting orbiters launch after `orbiter_strike_first_delay` (with `orbiter_trigger_radius`, the nearest enemy in range is the trigger instead). A launched orbiter is a classic guided projectile: every generic projectile key works (`start_speed`, `homing_force`, `homing_time`, `chaos_factor`, `drive_time`, `life_time`, tracer, `begin_fx`, impact, blast, debuffs, Deflect). `orbiter_strike_count = 1` = classic impact. With more strikes, the first unit hit is strike 1: the orbiter passes through it, dances around it and dives through again until the last strike. Each strike deals `energy` and every hit effect where it enters and again where it leaves the collision surface; the last explodes where it leaves, with normal impact and blast. Miss = classic impact on terrain or buildings; target lost while dancing = back to guard; carrier destroyed = waiting or dancing orbiters explode in place, flying ones fly on. Every `orbiter_*` key is optional.
- Notes:
  - The launch sound and `begin_fx trigger = launch` play when an orbiter is launched, not when it appears.
  - A new trigger during an attack only changes its target; orbiters already flying keep theirs.
  - The dance dives always home in on the target; `homing_*` and `chaos_factor` apply to the launch flight.
- 🟢 `orbiter_count = 2~3` — Maximum orbiters alive around the carrier, 1..16 (`min~max` rolled once per unit). Default 1.
- 🟢 `orbiter_respawn_time = 4000~6000` — Milliseconds before a missing orbiter is replaced, 100..600000 (`min~max` rolled for each orbiter). Default 4000.
- 🟢 `orbiter_fade_in = 800` — Fade-in time in milliseconds when an orbiter appears, 0..10000 (single value). An orbiter attacks only after its fade-in. Default 800.
- 🟢 `orbiter_guard_radius = 60~90` — Distance of the guard place from the carrier centre (`min~max` rolled for each orbiter; with `orbiter_guard_speed` or `orbiter_guard_chaos_factor` every orbiter uses the middle of the range, so the ring stays even). 0 or absent = automatic from the carrier size. Never closer than the carrier body.
- 🟢 `orbiter_guard_speed = 3` — How fast the waiting orbiters turn around the carrier, 0..10, decimals allowed (5 = about one radian per second). They hold evenly spaced places on a ring turned with the carrier's heading; 0 = the ring stands still.
- 🟢 `orbiter_guard_chaos_factor = 2.5` — How unpredictable the waiting orbiters are, 0..10, decimals allowed. 0 = perfectly ordered on the ring (with `orbiter_guard_speed = 0` they stand still); higher values make each one wander wider and faster around its place (5 = like the classic orbit). If only one of the two guard keys is given, the other is 0. Both absent = the classic free orbit.
- 🟢 `orbiter_siege_radius = 100~160` — Size of the dance around the target (`min~max` rolled for each siege). 0 or absent = automatic from the target size. Never smaller than the target body.
- 🟢 `orbiter_strike_mode = one_by_one` — `all_at_once` (default) launches every ready orbiter together; `one_by_one` launches the ready one nearest the enemy, then the next after the orbiter Weapon's `shot_time` (`shot_time_user` when the player drives), until none is ready or the enemy is lost; the next trigger starts a new attack. Invalid = previous value.
- 🟢 `orbiter_trigger_radius = 1200` — Replaces the weapon trigger, for AI and player alike: every visible enemy unit within this horizontal radius of the carrier is attacked by one orbiter at a time, nearest first; spare orbiters keep guarding and replace a spent one at once. `orbiter_strike_mode` sets whether free enemies get their orbiter together or one every `shot_time`. Firing or locking no longer launches orbiters. Single value 1..20000; 0, absent or invalid = weapon trigger.
- 🟢 `orbiter_strike_first_delay = 300` — Milliseconds between the trigger and the first launch, 0..60000 (`min~max` rolled for each attack). Default 0.
- 🟢 `orbiter_strike_count = 3` — Strikes through the target, 1..20 (`min~max` rolled at each launch). 1 = one classic impact; more = the first hit starts the dance and the last strike detonates. Default 3.
- 🟢 `orbiter_strike_interval = 700~1100` — Milliseconds of dance between two strikes, 100..60000 (`min~max` rolled for each pause). Default 900.
- 🟢 `orbiter_strike_energy_mult = 1.25` — Damage cascade between consecutive strikes, 0.05..10 (single value). Strike N (its entry and its exit hit) deals energy × mult^N: 1 = always the same; 0.4 = each strike deals 40% of the previous one; 1.25 = each strike deals 25% more than the previous one. Default 1.

### Damage and targets

- 🔵 `energy = 10000` — Base damage of the projectile. Final damage is energy multiplied by the multiplier of the target class (energy_tank, energy_heli, energy_flyer, energy_robo).
- 🟢 `energy_per_second = 5000` — Energy removed from the target per second, same scale as `energy` (`5000` shows `50/s` in HUD and Database). On `model = laser` it replaces tick damage with a smooth per-frame drain; tick intervals still set FX/debuff cadence; `laser_energy_increment_rate` and `laser_max_energy` then work per second. Accepted by every Weapon and shown when set; instant-impact Weapons still deal `energy` damage. Absent/0/invalid = legacy.
- 🔵 `energy_tank = 1.0` — Damage multiplier against ground vehicles (tank and car). 1 is normal, 0.5 half, 2 double.
- 🔵 `energy_heli = 1.0` — Damage multiplier against helicopters.
- 🔵 `energy_flyer = 1.0` — Damage multiplier against aircraft (plane, glider, zeppelin and ufo).
- 🔵 `energy_robo = 1.0` — Damage multiplier against Host Stations.
- 🟢 `energy_all = 1.0` — Damage multiplier against every unit type, including types added later. Applied on top of the class multipliers: 1 = normal, 2 = double, 0 = no unit damage (max 1000). Counts for projectiles, blasts, lasers, shown damage and Database score; not for buildings or sectors. Absent, negative or invalid = 1.
- 🔵 `add_energy = 2000` — Upgrade-only: adds the value to the base damage.
- 🔵 `add_energy_tank = 0.2` — Upgrade-only: adds the value to the tank/car multiplier.
- 🔵 `add_energy_heli = 0.2` — Upgrade-only: adds the value to the helicopter multiplier.
- 🔵 `add_energy_flyer = 0.2` — Upgrade-only: adds the value to the aircraft multiplier.
- 🔵 `add_energy_robo = 0.2` — Upgrade-only: adds the value to the Host Station multiplier. The spelling add_energy_Robo is also accepted.

Damage multipliers can distinguish newer/specialized model classes while preserving the older flyer/tank families as fallbacks.

- 🟢 `energy_plane = 1.0` — Damage multiplier against model = plane. Absent = energy_flyer.
- 🟢 `energy_glider = 1.0` — Damage multiplier against model = glider. Absent = energy_flyer.
- 🟢 `energy_zeppelin = 1.0` — Damage multiplier against model = zeppelin. Absent = energy_flyer.
- 🟢 `energy_cruiser = 1.0` — Damage multiplier against model = cruiser. Absent = energy_flyer.
- 🟢 `energy_ufo = 1.0` — Damage multiplier against model = ufo. Absent = energy_flyer.
- 🟢 `energy_car = 1.0` — Damage multiplier against model = car. Absent = energy_tank.
- 🟢 `energy_gun = 1.0` — Damage multiplier against model = gun/module. Absent = generic vanilla 1.0.
- 🟢 `add_energy_plane = 1.0` — In modify_weapon, adds to energy_plane. If undefined, starts from energy_flyer.
- 🟢 `add_energy_glider = 1.0` — In modify_weapon, adds to energy_glider. If undefined, starts from energy_flyer.
- 🟢 `add_energy_zeppelin = 1.0` — In modify_weapon, adds to energy_zeppelin. If undefined, starts from energy_flyer.
- 🟢 `add_energy_cruiser = 1.0` — In modify_weapon, adds to energy_cruiser. If undefined, starts from energy_flyer.
- 🟢 `add_energy_ufo = 1.0` — In modify_weapon, adds to energy_ufo. If undefined, starts from energy_flyer.
- 🟢 `add_energy_car = 1.0` — In modify_weapon, adds to energy_car. If undefined, starts from energy_tank.
- 🟢 `add_energy_gun = 1.0` — In modify_weapon, adds to energy_gun. If undefined, starts from generic vanilla 1.0.
- 🟢 `delay_time_debuff_id = 12` — Debuff profile ID applied as soon as the projectile begins its delay_time on the struck target. Uses the same AI stack and target rules as other Debuffs.
- 🟢 `push = 4` — Direct-hit push intensity 0-10. 0, absent, negative or invalid disables direct push. Standalone GUNs are excluded. A hit on an attached GUN transfers push once to its valid parent, using the parent's `push_resistance`.
- 🟢 `recoil = 0.5` — Primary Weapon recoil, 0-10. Also works on artillery shots. On `model = gun` flaks the model slides back along its barrel axis without tilting or moving its collision. 0 or absent = off.
- 🟢 `armor_penetration_targets = 2` — Number of units the Weapon may penetrate before stopping.
- 🟢 `armor_penetration_icon = Graphics/StatusIcons/OpenNeoUA/armor_penetration.svg` — Optional Data-relative icon shown next to the Weapon damage while armor_penetration_targets is active.

Weapon Blast uses one shared radius for units, buildings and sector structures.

- 🟢 `Blast_radius = 400` — Shared 3D radius for units, buildings and sector structures. Missing or 0 disables the blast. Range: 0..12000.
- 🟢 `Blast_energy = 4000` — Energy removed from units, buildings and sector structures inside the blast, 0..100000000. With `energy` above 0 the directly struck target takes only `energy`; with `energy = 0` it takes Blast_energy too. Shown damage (DMG row, briefing, Database) = the higher of `energy` and `Blast_energy`, the latter only with active `Blast_radius` and a non-laser weapon.
- 🟢 `Blast_Push = 1.05` — Radial push intensity 0-10 inside `Blast_Radius`, reduced by `Blast_falloff` and `push_resistance`. GUN actors are excluded. A directly struck unit takes `push` if positive, otherwise it can take `Blast_Push`. 0, absent, negative or invalid disables radial push.
- 🟢 `blast_debuff_id = 2` — ID or name (e.g. `shock`) of the new_debuff profile applied by the explosion to every enemy in `Blast_radius`, even with `Blast_energy = 0`; 0, absent or unknown = none. The directly struck unit takes only `debuff_id` when that is set. Allies unaffected; Deflect blocks it; if mind control cannot apply, the other Debuff effects still do; Host Station and child rules apply.
- 🟢 `Blast_falloff = 1` — 1 reduces blast energy and push with distance; 0 keeps them uniform inside the radius. With 1 the energy decays as exp(-distance x 2.8 / 1200) with a hard cut at `Blast_radius` (about 70% is left at 150 units), while the push decays linearly to 0 at the radius.

Balance reference used by the modernized weapons (`max_active_at_once = 5` units). Rules of thumb, not engine limits:

- Direct and event push use a nominal distance of `100 * effective_intensity^2` world units after resistance and any falloff. Ground vehicles and landed aircraft slide along their support. Aircraft in flight gain horizontal velocity and show a brief model tilt. The cockpit and flight controls keep their orientation. Drag and steering affect the final distance.
- Typical direct-hit intensity is 0.2-0.6 for fast fire, 0.8-1.3 for ordinary single shots and 1.5-2.25 for heavy impacts. Tune salvos for their combined effect. With linear falloff enabled, a blast at half radius gives one quarter of its nominal center displacement before resistance.
- AOE damage: `Blast_energy` = 50% of `energy`. Exceptions: kamikaze and the 20 Tons Taerbomb keep 100%; cluster bomblets keep 25% because many blasts overlap.
- AOE radius: `Blast_radius` = 0.36 x average ground_decal_size x (1.4 + 0.6 x t), where t grows from 0 to 1 with the damage between 5000 and 100000 (cluster and salvo weapons use 80% of it, maximum 650). A weapon whose result is below 45 units is precise: it has no AOE at all.
- Precise weapons without AOE (visible explosion too small): Foxxer Dart, Small Choomba and the cluster Bomblets.
- `Blast_Push` is about 70% of `push` (half the displacement), except bombs and kamikaze where it equals `push`.
- `Blast_radius` is about 1.4-2 times the visible explosion, so the sphere drawn by F9 stays close to what the player sees.

Chain Weapon propagation continues a hit from one enemy unit to another nearby target. Damage, search radius and delay are independently configurable.

- 🟢 `chain_max_jumps = 4` — Maximum number of additional jumps/bounces after the first impact.
- 🟢 `chain_radius = 1400` — Search radius for the next enemy target after each impact.
- 🟢 `chain_energy_mult = 0.75` — Damage cascade at each jump. 1.0 = no change; 0.75 = each jump deals 75% of the previous jump's damage; values above 1 increase it (1.5 = each jump deals 50% more).
- 🟢 `chain_jump_delay = 120` — Delay in milliseconds between an impact and the next chain jump. 0 = immediate propagation.

### Projectile flight and physics

- 🔵 `mass = 50` — Mass of the projectile. With force and airconst it decides acceleration and inertia.
- 🔵 `force = 15000` — Thrust of the projectile. For missiles it is also what pulls the projectile toward its target, so together with airconst and mass it sets how well a missile tracks.
- 🔵 `maxrot = 1.5` — How fast the model rotates to align with its flight direction once the engine has burned out (bomb phase, after drive_time). It does not make a missile track better; use force, airconst and homing_force for that.
- 🔵 `airconst = 40` — Air resistance. Higher values slow the projectile down and limit its top speed.
- 🔵 `start_speed = 270` — Initial speed of the projectile when it leaves the weapon.
- 🔵🟢 `drive_time = 1200` — Duration of the engine thrust in milliseconds. Afterwards a missile enters its falling phase and a guided bomb stops using `force` to pursue; both can still turn with `homing_force` while `homing_time` runs. A guided bomb applies it only when given a positive value. Other weapons default to 7000; arc grenades do not use this phase.
- 🔵🟢 `life_time = 1300` — Maximum lifetime in milliseconds of a projectile fired at a target; it detonates when it expires. Accepts `min~max`, rolled independently for each projectile. For `model = laser` it also limits the beam duration and length, and it is the player's lock reach: the primary lock and every multi-lock target appear at the same distance (other weapons lock up to 2000).
- 🔵🟢 `life_time_nt = 1300` — Same as `life_time`, used when the projectile is fired without a unit target (free fire, or a num_targets missile or guided bomb slot with no target). Accepts `min~max`. 0 or absent = `life_time` is used.
- 🔵🟢 `delay_time = 500` — Delay in milliseconds between impact and detonation (time-fused bombs); 0 = explodes on contact. Against units the projectile attaches to the target and explodes when the timer ends; if the target dies or is removed first, the projectile disappears at once without exploding.
- 🟢 `homing_time = 3000` — Missile, anti_air_missile, bomb, vertical_bomb and launched orbiter only: guidance duration in ms. On expiry, a powered missile keeps thrusting along its last direction until `drive_time` expires. On `missile` and `anti_air_missile`, an explicit `0` disables target tracking completely; absent or invalid = no guidance time limit. A guided bomb stops steering and thrusting. A vertical_bomb without a valid target continues applying `force` downward until an explicit `drive_time` ends.
- 🟢 `homing_force = 4` — missile, bomb, vertical_bomb and launched orbiter only: extra turn speed toward the target in radians per second (about 1 gentle, 4 firm, 10 almost locked), added to normal tracking while the target is alive and `homing_time` has not expired, also after `drive_time`. Player shots: only with a locked (red) crosshair; AI unchanged. 0-10; 0, absent or invalid = vanilla.

Spiral and Chaos are alternative projectile-motion modifiers. If both are configured and valid, Chaos takes priority.

- 🟢 `chaos_factor = 2.5` — Visual chaotic-motion strength: increases the frequency of smooth random direction changes. Range 0-10, decimals allowed; 0 = disabled.
- 🟢 `chaos_radius = 30` — Maximum random-deviation radius around the central projectile trajectory. Runtime range 0-1000.
- 🟢 `boomerang_return_mode = lifetime` — lifetime returns after life_time; lifetime_or_impact also returns after normal impact damage. Follows the current muzzle and can hit each unit once. Arrival plays configured hit sound, shake and palette effects. Launcher loss or a 30-second timeout cancels the return. Missing/invalid = off. Excludes laser, artillery_shell, kamikaze, delay_time and cluster children.

### Rate of fire and bursts

- 🔵 `shot_time = 500` — Time in milliseconds between two shots (used by AI-controlled units).
- 🔵🟢 `shot_time_user = 400` — Explicit shot interval for a player-controlled unit. Absent or negative uses `shot_time` reduced by `game.player_control_shot_time_bonus` (default 20%), rounded to milliseconds. An explicit 0 keeps a zero interval. The Player Control icon shows the active bonuses in the first-person HUD.
- 🔵 `salve_shots = 3` — Number of shots in one burst before the salve_delay pause starts.
- 🔵🟢 `salve_delay = 2000` — Pause in milliseconds between bursts. It replaces the regular shot interval once a burst is complete. A player-controlled unit uses this delay reduced by `game.player_control_salve_delay_bonus` (default 20%), rounded to milliseconds.
- 🔵 `add_shot_time = -50` — Upgrade-only: adds the value to shot_time (negative values fire faster).
- 🔵🟢 `add_shot_time_user = -50` — Upgrade-only: adds to the current player interval, including the automatic interval when no override exists, and stores the result as an override. Minimum 0.
- 🟢 `fire_time_scale = 0.35` — Kamikaze, player only: time-scale intensity applied while FIRE is pressed.
- 🟢 `fire_time_scale_hp_drain = 12%` — Kamikaze, player only: HP drained per second during slow motion. With %, uses maximum HP; without %, uses fixed HP. 0 or absent = disabled.

### AI fire volumes

- **Alternatives:** the two `ai_fire_trigger_*` cones exclude each other: configure one positive volume per Weapon. Several volumes or an incompatible model give a warning and keep the legacy fire control, except lasers, which need exactly one valid volume. A single `0` disables a volume; missing, negative, non-finite or incomplete values do not enable it. When changing shape in `modify_weapon`, clear the previous volume explicitly.
- **Authorization:** the volume only authorizes a firing event. Other salvo projectiles and extra targets keep their weapon rules and may fall outside it, and acquisition does not guarantee a hit after spread and patterns.
- **Target choice:** the current unit or sector-point target has priority; otherwise the nearest valid enemy inside the volume is used (units overlap by broad collision radius, sector points by radius 0). The target center must be ahead of the muzzle for forward shapes, or, for the vertical cone, below it (above it as well for vertical_bomb).
- **Muzzles:** volumes span the whole `fire_x` interval (vanilla, sequence, random, salve modes and racks) without advancing slots or consuming random values.
- **Distance:** the depth sets the acquisition distance independently of `ai_attack_range` and the retreat ranges, which keep steering approach, retreat and re-engagement.
- **Vertical cone:** finite depth; acquisition, secondary-target choice and continuous vertical-laser retention share the volume (actual beam reach still applies).
- **Ground units:** tanks and cars use forward volumes within the vanilla reticle travel, narrowed by `scope_angle_min_max`; a broad volume cannot authorize a shot outside those limits (for units or sectors). Guns keep their own mechanical stops.
- **Scope:** volumes apply to AI attacks, including guns firing normal Weapons. Manual fire, MGUN, kamikaze and artillery_shell are unchanged. Debug: F9 draws the volume of the selected Weapon slot in orange.

- 🟢 `ai_fire_trigger_cone_vertical_xyz = 45|45|2500` — AI only: vertical elliptical cone for bomb, vertical_bomb and downward laser, `lateral_angle|fore_aft_angle|vertical_depth`. Full angles in degrees, strictly between 0 and 180; finite depth. Stays vertical despite pitch or roll, follows the heading, origin at the muzzle, covers the whole `fire_x` interval. Bomb and downward laser use the lower half; vertical_bomb uses both halves (F9 draws both).
- 🟢 `ai_fire_trigger_cone_forward_xyz = 30|20|1200` — AI only: forward elliptical cone, `horizontal_angle|vertical_angle|axial_depth`. Both full angles are in degrees, strictly between 0 and 180; `30|20` means +/-15 horizontally and +/-10 vertically. Depth ends at a flat cap. Follows pitch and roll. Models: rocket, missile, anti_air_missile, grenade, arc_grenade and non-downward laser.
- 🟢 `ai_fire_trigger_forward_max_inclination = 25` — Per Weapon with a forward cone: maximum downward tilt toward ground targets, degrees, 0 to below 90. Helicopters, fixed-wing aircraft and UFOs only: against a ground target ahead of the nose the volume tilts down (never up) toward the aim point up to this angle, so a plane over its target does not fire straight down. Tanks, cars, guns and the vertical cone do not tilt. 0 or absent = vanilla (volume on the hull axes).
- 🟢 `ai_fire_trigger_dead_zone = 150` — Per Weapon with any cone: minimum axial distance from the muzzle. Targets inside this near dead zone do not trigger fire; Z remains the far limit. A large unit can trigger when its collision sphere touches the near limit. Zero or absent disables the dead zone.
- 🟢 `ai_debuff_retarget_chance = 80%` — Single-player AI chance to switch from a target with active stacks that it can still attack to a valid enemy with no stacks or reservations for that debuff. Requires a percent sign. Values above `100%` clamp. Missing, invalid or `0%` disables the early switch.
- In single-player, the AI counts active stacks and assigned attacks for the same Debuff. When slots fill, reusable projectile weapons and lasers that still deal direct damage to that target can keep firing. They prefer less affected enemies of equal priority. Debuff-only attacks, kamikazes and `kill_after_shot` units still switch or wait. Kamikaze and `kill_after_shot` units favor less targeted enemies of equal priority. Damage-only weapons keep attacking a lone enemy. A direct attack order takes precedence over autonomous target selection and stack limits.

### Energy cost and progressive fire rate

- 🟢 `weapon_energy_cost = 0.5%` — Per-Weapon energy cost charged once per successful firing event, regardless of projectile count. 0% disables the legacy drain; absent/invalid preserves vanilla per-projectile drain.

Progressive fire rate accelerates a continuously firing Weapon from its normal shot interval toward a minimum. Releasing FIRE or breaking the sequence resets the ramp.

- 🟢 `ramp_up_time = 4000` — Time in milliseconds to reduce shot interval progressively from normal shot_time/shot_time_user to ramp_up_max_shot_time. 0/absent/invalid = disabled.
- 🟢 `ramp_up_max_shot_time = 150` — Minimum shot interval reached at the end of ramp_up_time. Ramp progress resets when FIRE is released or the sequence is interrupted.
- 🟢 `ramp_up_max_weapon_spread_xy = 1|1` — Final random spread of this Weapon at the end of ramp_up_time (format `x|y`, horizontal_vertical). Decreases the X and Y of the Vehicle's weapon_spread_xyz without increasing an already lower value. Requires active ramp-up; 0/absent/invalid = disabled for that axis.

Optional overheat behavior starts only after the Weapon has reached and then maintained ramp_up_max_shot_time for the configured delay.

- 🟢 `ramp_up_overheat_hp_drain = 4%` — Percentage of overheat damage applied after the Weapon reaches and maintains ramp_up_max_shot_time.
- 🟢 `ramp_up_overheat_time = 5000` — Time in milliseconds spent at ramp_up_max_shot_time before overheat damage begins.
- 🟢 `ramp_up_overheat_icon = Graphics/StatusIcons/OpenNeoUA/overheat.svg` — Data-relative icon shown while the unit is overheating.

### Collisions

- 🔵🟢 `radius = 50` — Fallback collision radius of the projectile against units. Used for classes whose `radius_*` value is 0 when neither a supported, valid `collision_shape` nor active `coll_*` spheres provide the collision body.
- 🔵 `radius_tank = 10` — Collision radius against ground vehicles (tank and car).
- 🔵 `radius_heli = 20` — Collision radius against helicopters.
- 🔵 `radius_flyer = 20` — Collision radius against aircraft (plane, glider, zeppelin and ufo).
- 🔵 `radius_robo = 30` — Collision radius against Host Stations.
- 🔵 `overeof = 0` — Vertical offset used by the ground collision. Rarely needs changing.
- 🔵 `vwr_radius = 0` — Radius used by the viewer camera when following the projectile. Rarely needs changing.
- 🔵 `vwr_overeof = 0` — Vertical viewer offset for the projectile. Rarely needs changing.

- Use `coll_num`, `coll_act`, `coll_xyz` and `coll_radius` (see Vehicles) for projectile collision spheres. Cover about `120%` of the in-flight model after visual scale and rotation. If a compact glow forms part of the visible projectile, measure it at its emitter using the live particle scale. Exclude particles left behind in the trail.

### Appearance (models, VP, 3DS, trails)

- 🔵 `vp_normal = 124` — ID of the visual model (VP) of the projectile in flight. This is the one that matters most.
- 🔵 `vp_dead = 125` — ID of the model shown when the projectile explodes on a unit.
- 🔵 `vp_megadeth = 125` — ID of the model shown when the projectile explodes on terrain or buildings.
- 🔵 `vp_wait = 22` — ID of the idle model. Rarely visible on vanilla weapons.
- 🔵 `vp_fire = 22` — ID of the launch model. Usually has no visible effect.
- 🔵 `vp_genesis = 22` — ID of the creation model. Usually has no visible effect.

Physical Bruch fragments use the same sound, palette and shake families as Vehicles. See [Bruch](#bruch-bruchcfg).

Weapon Ground Decal profiles paint a persistent or timed footprint on the world around the impact: terrain and buildings, never units. The decal is created only after a real projectile/world collision.

- 🟢 `ground_decal_id = 1` — ID of the reusable new_decal profile. Vehicles spawn on grounded destruction; Weapons spawn on real world impact. -1, absent or unknown ID = no decal.
- 🟢 `ground_decal_size = 80~120` — Manual diameter range in world units, 0..12000. Absent, zero or invalid disables the decal.

**Craters and dents (Weapons only).** A real impact on the world deforms what it hits, visually and in collision.

- **Ground:** on sector ground and on the seams between sectors (slopes up to about 50 degrees) it digs a crater: ground vehicles follow its height and treat steep crater facets on drivable surfaces as ground. Stalled ground vehicles try to back out of deep craters. The lower parts of nearby buildings bend with the ground.
- **Buildings:** roofs, walls and steeper slopes dent inward. Animated surfaces bend with adjacent static faces and keep playing their texture frames. Small hits add detail locally to the visible surface and collision geometry.
- **Never deformed:** Host Stations and units. A direct hit on a ground unit marks nothing on it: the crater and the decal go on the ground under the hit point. AOE does not count.
- **Stacking:** overlapping hits add up to at most 1.75 times the strongest.
- **Lifetime:** deformations are saved with the game. Destroying a building removes the dents from hits on that piece; terrain craters last for the mission, subject to the limit or to new construction in that sector. Disabled in multiplayer.
- **Decal:** the weapon decal follows the crater or dent. Smoke and new pulses start from the displaced impact point, including after overlapping hits. If its shader cannot be built (see `Data/Env/d3dlog.txt`), the decal is simply projected on the dug surface.
- **Map border:** the crater fades out near the border so the border stays whole. `game.deformation_max_craters` sets how many craters are kept.

- 🟢 `crater_radius = 260~320` — Radius of the crater (and of the dent on buildings) in world units; fixed value or `min~max` (0..12000). Needs `crater_depth`: if either is absent, zero or invalid there is no crater (vanilla).
- 🟢 `crater_depth = 60~80` — Depth at the centre or inward push on a building, in world units. Fixed value or `min~max` (0..12000), capped at half the radius. Missing, zero or invalid disables deformation. Overlapping hits and sloping terrain can produce steeper sides. Craters shallower than 20 darken proportionally less.
- 🟢 `crater_rim = 20` — Raised rim around the crater (ground only), in % of the depth, fixed value or `min~max` (0..100). Absent = 20; 0 = no rim; invalid = no crater.

Weapons use the same state visuals as Vehicles: 3DS has priority over BASE, and BASE falls back to the corresponding VP.

- 🟢 `base_<state> = Data/Models/Base/PROJECTILE.BASE` — External BASE model for a state (normal, fire, wait, dead, megadeth, genesis); falls back to `vp_<state>`.
- 🟢 `3ds_<state> = Data/Models/3ds/projectile.3ds` — External 3DS model for a state (same states as `base_<state>`); takes priority over `base_<state>` and `vp_<state>`.

Mesh tracers are an extra visual layer that follows the real projectile trajectory next to the main VP/BASE/3DS visual. They never change trajectory, speed, collision or damage.

- 🟢 `tracer_3ds = Data/Models/3ds/mgun_tracer_cross.3ds` — External 3DS model used by the Weapon tracer. Only a 3DS is accepted: the tracer is bent and shaded vertex by vertex, which VP and BASE models cannot do.
- 🟢 `tracer_tint = 255|80|80|180` — General `R|G|B|A` tracer tint. Alpha 0 disables the effect.
- 🟢 `tracer_head_tint = 255|80|80|180` — `R|G|B|A` tint of the tracer head. Absent = tracer_tint.
- 🟢 `tracer_tail_tint = 255|80|80|180` — `R|G|B|A` tint of the tracer tail. Absent = tracer_tint.
- 🟢 `tracer_size_xyz = 4|4|100` — Tracer size (format `x|y|z`): X base width (range 0..100), Y size (range 0..100; invalid inherits X), Z maximum visible length along the Weapon's real trajectory (range 0..6000). A 0/invalid X or Z disables the tracer.
- 🟢 `tracer_pos_xyz = 0|0|0` — Local `X|Y|Z` position relative to Weapon launch point. Clamped to -6000..6000. Format: `x|y|z`.
- 🟢 `tracer_head_size = 4` — Uniform X/Y head size. Range 0..100; 0 creates a point; absent/invalid uses size_x/size_y. Z length is controlled only by size_z to keep the tracer continuous.
- 🟢 `tracer_tail_size = 4` — Uniform X/Y tail size. Range 0..100; 0 closes the tail; absent/invalid uses size_x/size_y. Z length is controlled only by size_z.
- 🟢 `tracer_glow_rate = 0` — Glow intensity, range 0..10. Changes brightness only.
- 🟢 `tracer_noise_rate = 0` — Stable random trail distortion/noise, range 0..10. 0 = disabled.
- 🟢 `tracer_pulse_rate = 0` — Width-pulsation intensity, range 0..10. 0 = disabled.
- 🟢 `tracer_pulse_speed = 0` — Pulsation speed in cycles per second, range 0..10. 0 = disabled; requires tracer_pulse_rate `>` 0.
- 🟢 `tint = 40|120|255|255` — RGBA tint applied to the main VP/BASE/3DS visual. It never tints the Genesis plasma: the Genesis uses the faction colour, and the Resistance keeps the original cyan.
- 🟢 `spin_xyz = 0|0|10` — `X|Y|Z` spin intensity of the main VP/BASE/3DS visual: 0-10, decimals allowed; 0 = no spin. Format: `x|y|z`.
- 🟢 `scale_xyz = 1.0|1.0|3.0` — `X|Y|Z` visual scale of all VP/BASE/3DS states, including dead and megadeth. Does not change collision geometry. Default: 1.0. Format: `x|y|z`.
- 🟢 `orientation_xyz = 0|0|0` — Fixed `X|Y|Z` visual orientation in degrees. 0 or absent = no rotation. Format: `x|y|z`.

VP trail controls affect only embedded VP trails, particles and children; they never tint or transform an external 3DS model.

- 🟢 `vp_trail_scale_xyz = 1.0|1.0|1.0` — `X|Y|Z` scale of VP trails, particles and embedded children only. Format: `x|y|z`.
- 🟢 `vp_trail_spin_xyz = 0|0|10` — `X|Y|Z` spin intensity of VP trails, particles and embedded children only: 0-10. Format: `x|y|z`.
- 🟢 `vp_trail_tint = 255|255|255|255` — RGBA tint applied only to VP trails, particles and embedded children; does not modify a 3DS model.

Weapon particles use the same unified `particle_fx_*` system as Vehicles, with offsets relative to the projectile.

- 🟢 `particle_fx_<key> = <value>` — Same modes (`periodic`, `persistent`, `rise`), visual sources (`3ds`, `base`, `vp`), keys, limits and defaults as Vehicle `particle_fx_*`.

### Impact effects

- 🔵 `dest_fx = death_46_0_0_0` — Effect spawned on impact. Format type_ID_X_Y_Z: death when it hits a unit, megadeth when it hits terrain or buildings, then the effect ID (Bruch first, then a legacy Vehicle) and its X, Y and Z offset. The `|` separator is also accepted.
- 🔵 `ext_dest_fx = megadeth_17_10_-20_0` — Extended variant of dest_fx with the same format. Rarely used. Alias: extended_dest_fx.

Weapon `begin_fx` uses the same Bruch reference and emission fields as [Vehicle effects](#destruction-and-effects).

- 🟢 `begin_fx` — Starts an effect reference. Close the block with `end`.
- 🟢 `trigger = impact_world|detonate|launch` — Runs on terrain or building impact, detonation or launch. Laser impacts use the real beam endpoint. On immediate contact, projectile visual FX use the resolved shape or compound sphere contact when available. Launch starts at the projectile or beam origin. Join events with `|`. Any unknown trigger rejects the block.
- 🟢 `bruch_id = 1001` — Uses the same [Bruch lookup](#bruch-bruchcfg) as Vehicle effects.

### Debuffs

- 🟢 `debuff_id = 1` — ID or name of the new_debuff profile applied to the target struck directly by this Weapon (for example `debuff_id = shock`). It does not reach the blast area: use blast_debuff_id for that. Names must start with a letter and ignore case; if two profiles share a name, the lowest ID is used. -1, absent, or an unknown ID or name = no Debuff.

### Sounds, palette flashes and shakes

- 🔵🟢 `snd_<event>_sample = sounds/launch.wav` — Sound file played for the event; accepts legacy relative paths and canonical `Data/...` paths. Weapon events: normal (while flying), launch (when fired) and hit (on impact). A cluster child's launch sample continues after impact until it ends or the projectile is recycled.
- 🔵 `snd_<event>_volume = 150` — Volume of the event sound.
- 🔵🟢 `snd_<event>_pitch = 0` — Pitch of the event sound. Accepts `min~max`.
- 🔵 `snd_<event>_ext = 1_100_22050_0_0_sounds/extra.wav` — Additional sample. Format loop_volume_sampleRate_offset_sampleCount_file.
- 🟢 `snd_<event>_fade_inout = 150|300` — Volume fade-in and fade-out of the event sound in milliseconds (format `in|out`). A one-shot sample fades out over its own length; a looping sound only fades in. If both fades are longer than the sound they shrink together. 0 or absent = no fade.
- 🔵 `pal_<event>_slot = 2` — Screen color flash: effect type (1 red, 2 blue, 3 green, 4 inverse, 5 dark inverse, 6 black and white, 7 turquoise inverse).
- 🔵 `pal_<event>_time = 500` — Duration of the flash in milliseconds.
- 🔵 `pal_<event>_mag0 = 2` — Starting intensity of the flash.
- 🔵 `pal_<event>_mag1 = 1` — Final intensity of the flash.
- 🟢 `pal_<event>_fade_inout = 150|300` — Fade-in and fade-out of the color flash in milliseconds (format `in|out`). The fade-out ends together with `pal_<event>_time`; a looping effect only fades in. 0 or absent = no fade.
- 🔵 `shk_<event>_time = 300` — Duration of the shake in milliseconds.
- 🔵 `shk_<event>_mag0 = 1` — Starting intensity of the shake. A non-zero `mag0` or `mag1` enables the shake.
- 🔵 `shk_<event>_mag1 = 0.5` — Final intensity of the shake.
- 🔵 `shk_<event>_x = 1` — Shake strength on the X axis.
- 🔵 `shk_<event>_y = 1` — Shake strength on the Y axis.
- 🔵 `shk_<event>_z = 1` — Shake strength on the Z axis.
- 🔵 `shk_<event>_mute = 0` — Legacy shake distance attenuation factor (with `game.smart_effect_falloff = yes` it scales the shake reach by `(0.02 / mute)^0.6`, at most 2x; `0` or `0.02` leave it unchanged).
- 🟢 `shk_<event>_fade_inout = 150|300` — Fade-in and fade-out of the camera shake in milliseconds (format `in|out`). The fade-out ends together with `shk_<event>_time`; a looping effect only fades in. 0 or absent = no fade.
- 🔵🟢 `snd_launch_sample = sounds/Laser.WAV` — Laser-specific behavior: non-looping launch sound played when FIRE begins/is held.
- 🔵 `snd_launch_volume = 100` — Launch sound volume.
- 🔵🟢 `snd_launch_pitch = 900~1100` — Launch sound pitch. Single value = fixed; `min~max` = random pitch selected on each playback.
- 🟢 `snd_launch_at_muzzle = 1` — Plays the launch sound from a fixed position at the shooter (like the MGUN) instead of from the moving projectile, avoiding Doppler/pan drift on fast bullets. Physical projectiles only, not lasers; launch shake/palette FX are not played. 0/absent = vanilla behavior.
- 🔵🟢 `snd_normal_sample = sounds/Laser.WAV` — Laser-specific behavior: continuous looping sound used while the Laser is firing.
- 🔵 `snd_normal_volume = 100` — Normal/loop sound volume.
- 🔵🟢 `snd_normal_pitch = 900~1100` — Normal/loop sound pitch. Single value = fixed; `min~max` = random pitch selected on each playback.
- 🔵🟢 `snd_hit_sample = sounds/LaserHit.WAV` — Laser-specific behavior: serialized one-shot hit sound while the Laser contacts a surface. Continuous contact repeats it without overlapping instances.
- 🔵 `snd_hit_volume = 100` — Hit sound volume.
- 🔵🟢 `snd_hit_pitch = 900~1100` — Hit sound pitch. Single value = fixed; `min~max` = random pitch selected on each playback.

Player-only launch shake is separate from world-space SHK effects: it shakes only the player's view, not nearby AI or other observers. A non-zero `shk_launch_player_mag0` or `shk_launch_player_mag1` enables it.

- 🟢 `shk_launch_player_time = 500` — Player-only launch-shake duration in milliseconds.
- 🟢 `shk_launch_player_mag0 = 1.5` — Initial player-only launch-shake intensity.
- 🟢 `shk_launch_player_mag1 = 0.5` — Final player-only launch-shake intensity.
- 🟢 `shk_launch_player_fade_inout = 150|300` — Fade-in and fade-out of the player-only launch shake in milliseconds (format `in|out`). The fade-out ends together with `shk_launch_player_time`; a looping effect only fades in. 0 or absent = no fade.
- 🟢 `pal_cluster_slot = 4` — Palette slot used at split. 0/absent = disabled.
- 🟢 `pal_cluster_mag0 = 5` — Initial split palette intensity. Default: 1.
- 🟢 `pal_cluster_mag1 = 0` — Final split palette intensity. Default: 0.
- 🟢 `pal_cluster_time = 1500` — Split palette duration in milliseconds. Default: 1000.
- 🟢 `pal_cluster_fade_inout = 150|300` — Fade-in and fade-out of the cluster split palette effect in milliseconds (format `in|out`). The fade-out ends together with `pal_cluster_time`; a looping effect only fades in. 0 or absent = no fade.
- 🟢 `shk_cluster_mag0 = 2` — Initial split-shake intensity. A non-zero `mag0` or `mag1` enables the shake. Default: 0.
- 🟢 `shk_cluster_mag1 = 0` — Final split-shake intensity. Default: 0.
- 🟢 `shk_cluster_time = 5000` — Split-shake duration in milliseconds. Default: 1000.
- 🟢 `shk_cluster_fade_inout = 150|300` — Fade-in and fade-out of the cluster split shake in milliseconds (format `in|out`). The fade-out ends together with `shk_cluster_time`; a looping effect only fades in. 0 or absent = no fade.
- 🟢 `shk_cluster_mute = 0.02` — Legacy cluster-shake distance attenuation factor (with `game.smart_effect_falloff = yes` it scales the shake reach by `(0.02 / mute)^0.6`, at most 2x; `0` or `0.02` leave it unchanged).
- 🟢 `shk_cluster_xyz = 0.2|0.2|0.2` — Random cluster-shake strength multiplier on the `X|Y|Z` axis. Format: `x|y|z`.
- 🟢 `snd_cluster_sample = sounds/Smex02.wav` — Sound played when clustering activates.
- 🟢 `snd_cluster_pitch = 0~500` — Cluster split sound pitch. Single value = fixed; `min~max` = random pitch selected on each playback.
- 🟢 `snd_cluster_volume = 120` — Split sound volume.
- 🟢 `snd_cluster_fade_inout = 150|300` — Volume fade-in and fade-out of the cluster split sound in milliseconds (format `in|out`). A one-shot sample fades out over its own length; a looping sound only fades in. If both fades are longer than the sound they shrink together. 0 or absent = no fade.

### OpenNeoUA special features

Cluster Weapons split into child Weapons after a timer or on impact. Child count, direction, spread and generations are data-driven; keep generations and counts small, because they multiply quickly.

- 🟢 `cluster_count = 2~8` — Number of child Weapons generated per split. Single value = fixed count; `min~max` = inclusive random count. Safe range 1-64; invalid values disable clustering.
- 🟢 `cluster_weapon_id = 3` — Weapon ID generated as the cluster child.
- 🟢 `cluster_trigger_type = time_1000` — When the cluster splits. `time_<ms>` (whole milliseconds above 0, as `time_1000`) = splits mid-air after that time. `detonate` (or absent) = splits on any detonation: hit on a unit, building or ground, or end of `life_time`. Any other text is invalid, logged, and counts as `detonate`.
- 🟢 `cluster_horizontal_angle = 0~360` — Horizontal cluster direction. Single value = fixed angle; `min~max` = range. `0~360` distributes clusters uniformly.
- 🟢 `cluster_vertical_angle = -45~45` — Vertical cluster direction. Single value = fixed angle; `min~max` = random angle in range.
- 🟢 `cluster_spread_xy = 60|60` — Random `X|Y` deviation applied after the base angle direction; may be combined with angle parameters. Format: `x|y`.
- 🟢 `cluster_ai_group_radius = 600` — AI Smart only (weapon_ai_switch_mode = smart). Enemies usually enter a fire volume one at a time, so a lone enemy counts as a group when another enemy stands within this radius of the unit the shot will go to. The AI then prefers this cluster Weapon. 0 or absent = only enemies inside the volume count (two are required). Maximum 5000.
- 🟢 `cluster_target_radius = 900` — Only for cluster children with `model = missile`. Each child engages its own nearest-aligned enemy found within this radius of the split point; children spread over different enemies before any enemy gets a second one. Allies and dead units are never chosen, nor the units the parent just hit directly, which the children also pass through without touching. 0, absent or invalid = children keep the parent's target or fly free. Maximum 5000.
- 🟢 `cluster_vp = 112` — Legacy VP generated when the Weapon splits; final fallback.
- 🟢 `cluster_base = Data/Models/Base/FX/CLUSTER_SPLIT.BASE` — BASE family generated on split, relative to Data; falls back to cluster_vp.
- 🟢 `cluster_3ds = Data/Models/3ds/FX/cluster_split.3ds` — 3DS split model; takes priority over BASE and VP.
- 🟢 `cluster_generations = 3` — Allows generated cluster Weapons to trigger their own clustering for the configured number of generations.

## Buildings (Buildings.cfg)

### Identity and cost

- 🔵🟢 `new_building = 10` — Opens the definition of a new Building with the given numeric ID, 0-255 (vanilla stops at 127; 0 cannot be placed on a map). IDs 128-255 work only in OpenNeoUA; invalid IDs are rejected in strict script loading. If the ID already exists, the prototype is rebuilt from scratch.
- 🔵 `modify_building = 10` — Reopens an existing Building (ID 0-255) so that only the listed values change. Typical use is level files and tech-upgrade blocks.
- 🔵 `end` — Closes the current new_building / modify_building block.
- 🔵 `enable = 1` — Makes the Building available to the given faction (1 Resistance, 2 Sulgogar, 3 Mykonian, 4 Taerkasten, 5 Black Sect, 6 Ghor, 7 neutral/tutorial). One line per faction.
- 🔵 `disable = 1` — Removes the Building from the given faction.
- 🔵 `model = kraftwerk` — Building class: building (generic), kraftwerk (power station), radar and defcenter (defense center). sector is an OpenNeoUA alias of building, used to mark Buildings with a .sector file; the original game and older OpenNeoUA builds reject it. Unknown values make the block invalid.
- 🔵 `name = Power_Station` — Name of the Building. Underscores are shown as spaces.
- 🔵🟢 `sec_type = 20` — Building sector: a map-set sector number 0-255 (vanilla) or a `Data/....sector` file (`sec_type = Data/Models/Sectors/Sulg_Power/Sulg_Power.sector`), never both. A file that cannot be loaded gives sector 0. See [External sector files (.sector)](#external-sector-files-sector). Invalid = previous sector kept.
- 🔵🟢 `type_icon = P` — Icon glyph key or image path of the Building, mapped through TYPE_NS.FON into the H_FINDER graphic. Same syntax as the Vehicle `type_icon`.
- 🟢 `production_cost = 1400` — Displayed Genesis price for this building. Overrides the vanilla Energy-derived price without changing hit points. 0 or absent = vanilla behavior (Energy / 100).
- 🟢 `upgrade_cost = 400` — Fixed Plasma price paid for each building upgrade. An authored price takes precedence over the same automatic formula used for units. Each building has 10 Upgrade Points.
- 🟢 `max_placements = 2` — How many times the player can place this building in one mission; destroyed buildings still count and the count is kept in mission saves. An owned building uses a starting cap of one with the Workshop active. Each upgrade adds one placement, up to four. Outside the Workshop, absent, zero or invalid means unlimited. Player only, not in network games.
- 🟢 `building_time = 4.4` — Construction time in seconds (0-100) for the building to emerge from the terrain and become operational. Same rules as for Vehicles; buildings have no Genesis pitch.
- 🟢 `snd_genesis_sample = sounds/lowapp.wav` — Construction sound of this building, emitted at its position and looped from placement until completion. Overrides the Host Station `snd_build` only when a `snd_genesis_*` key is authored; 0 disables it; without Genesis keys the legacy sound is kept. Independent of `game.building_visual_genesis`.
- 🟢 `snd_genesis_volume = 120` — Volume of this building’s construction sound.
- 🟢 `snd_genesis_pitch = 0` — Fixed pitch, `min~max` range or `auto`. With `building_time` the time sets the pitch (4.4 = cost 440, 10 = cost 1000; above 10 unchanged); without it a number or range is used as written and `auto` follows the energy.
- 🟢 `snd_genesis_fade_inout = 150|300` — Volume fade-in and fade-out of the construction sound in milliseconds (format `in|out`). A one-shot sample fades out over its own length; a looping sound only fades in. If both fades are longer than the sound they shrink together. 0 or absent = no fade.
- 🟢 `pal_genesis_slot = 1` — Construction palette slot of this building. 0 or absent = off. The effect lasts the whole construction (`building_time`, or the vanilla time), going from `mag0` to `mag1`; there is no time key. Independent of audio and visual plasma.
- 🟢 `pal_genesis_mag0 = 0.25` — Initial palette effect intensity.
- 🟢 `pal_genesis_mag1 = 0` — Final palette effect intensity.
- 🟢 `pal_genesis_fade_inout = 150|300` — Fade-in and fade-out of the construction palette effect in milliseconds (format `in|out`). The fade-out ends when the construction ends. 0 or absent = no fade.
- 🟢 `shk_genesis_mag0 = 0.5` — Initial construction camera shake intensity. A non-zero `mag0` or `mag1` enables the shake for the whole construction, with no time key.
- 🟢 `shk_genesis_mag1 = 0` — Final shake intensity.
- 🟢 `shk_genesis_fade_inout = 150|300` — Fade-in and fade-out of the construction shake in milliseconds (format `in|out`). The fade-out ends when the construction ends. 0 or absent = no fade.
- 🟢 `building_description = Defense outpost` — Optional building description shown in the Database. If absent, the Description row is not shown.

### Stats

- 🔵 `energy = 50000` — Hit points of the Building. In vanilla it is also its cost; production_cost overrides the price only.
- 🔵🟢 `power = 100` — Energy produced or supplied by the Building, 0-255. Mainly used by power stations. Database rates Power separately from Radar. Each eligible Radar/Power upgrade adds 8% of base power per level (rounded, at least +1 per level, capped at 255).
- 🔵 `shield = 20` — Armor as a percentage from 0 to 100, reducing incoming damage. Values outside the range are ignored.
- 🔵 `radar = 2` — Radius in sectors the Building reveals around itself (radar). Negative values are clamped to 0.

### Briefing model settings for buildings

- 🟢 `briefing_size = 100` — Size of the building shown by its prototype in the briefing and debriefing (a gate or tech building, for example), 1-10000. 100 = classic framing; larger enlarges the model. Zero, missing or invalid = classic framing.
- 🟢 `briefing_xyz = 0|0|0` — Preview offset in the same screen axes as the Vehicle setting (X right, Y down, Z away). Zero keeps the original position.

### Flaks mounted on the building

- 🔵🟢 `sbact_act = 0` — Selects an attached gun slot, 0-65535. Repeat for each turret; an invalid slot rejects the script. Each definition starts with no selected slot. Multiplayer spawns at most eight valid mounts.
- 🔵🟢 `sbact_vehicle = 95` — Vehicle ID 0-255. Only a defined `model = gun` or `module` is mounted; other types are skipped. Zero stops the mount list; an invalid ID is rejected.
- 🔵 `sbact_pos_x = 0` — X position of the flak relative to the Building center.
- 🔵 `sbact_pos_y = -80` — Y position of the flak. Negative values place it above the Building.
- 🔵 `sbact_pos_z = 0` — Z position of the flak (forward / backward). It does not set where the flak looks.
- 🔵 `sbact_dir_x = 0` — Initial facing X of the flak when it spawns.
- 🔵 `sbact_dir_y = 0` — Initial facing Y of the flak.
- 🔵 `sbact_dir_z = 1` — Initial facing Z of the flak. These are not movement limits: those belong to the gun Vehicle (gun_side_angle, gun_up_angle, gun_down_angle).

### Appearance

Building particles use the same unified `particle_fx_*` system as Vehicles while the building is active and alive, with positions relative to the center of the building sector.

- 🟢 `particle_fx_<key> = <value>` — Same modes (`periodic`, `persistent`, `rise`), visual sources (`3ds`, `base`, `vp`), keys, limits and defaults as Vehicle `particle_fx_*`.
- 🟢 `tint = 60|255|60|255` — RGBA tint applied to the building's main visual.

### External sector files (.sector)

Each sector has a folder under `Data/Models/Sectors`. Put the four damage-state visuals and their collisions in the sector folder, or group them in subfolders by piece. Shared ILBM textures for the active set can still live in `Data/Models/Sectors/SetN/Textures`.

A `.sector` file describes one complete sector outside SET.BAS: cells, damage states, models, collision, map symbols and explosions. A Building uses it through `sec_type`.

- The sector lives in its own folder, normally `Data/Models/Sectors/<Name>/<Name>.sector`, with only the files made for it.
- Every file is searched beside the `.sector`, then in its `Original/` subfolder, then in the active set. `Original/` holds local copies of set resources (BASE, skeletons, animations, `Textures/SetN/` textures) with the same layout; it is optional and never distributed.
- A local BASE is resolved relative to the `.sector`, or by its explicit `Data/...` path. It uses the same ILBM lookup order as a vehicle BASE (see the model folder rules above), starting with `Textures/SetN/` beside that BASE, then `Original/Textures/SetN/`. Collision files follow the same order: beside the `.sector`, `Original/`, then the active set.
- On every set load the sector is installed in free model, piece and sector slots (highest free sector slot from 247 down); SET.BAS and SET.SDF are not changed. The slot can change when the set or the scripts change.
- Any error (syntax, unknown key, missing model, no free slot) skips the whole file, logs a warning and gives the building sector 0.
- A building with a `.sector` file shows that sector on its map cell, with or without an owner (typ_map cannot name the slot of an external sector). Vanilla buildings without an owner keep the sector written in typ_map.
- Syntax: `;` starts a comment, one `key = value` per line, blocks can be in any order.

- 🟢 `begin_sector` — Opens the sector block (exactly one per file). Close it with `end`.
- 🟢 `cells = G|G|G|G|CORE|G|G|G|G` — Piece names of the cells: 9 for a 3x3 sector (same order as SET.SDF, far row first) or 1 for one large cell. Required.
- 🟢 `ground = 0` — Connection family 0-5 (SET.SDF surface type): picks the transition strip to the neighbouring sectors. Required.
- 🟢 `map_symbol = 3` — Map symbol 0-255 of the sector. Default 0. Inside a `begin_model` block it is the symbol of that model, default inherited from the set model or 0.
- 🟢 `map_icon = Map_Icons/sector.svg` — Optional PNG or SVG map icon replacing `map_symbol`, beside the .sector or a `Data/...` path. In `begin_sector`: whole-sector symbol at map zoom 1 and 2 (4 and 8 px); 1 file or `zoom1|zoom2`. In `begin_model`: building-cell symbol at zoom 3, 4 and 5 (4, 8 and 16 px; 3 x 3 cells for one large cell), following the damage state; 1 file or `zoom3|zoom4|zoom5`. SVG is rasterized at each size, PNG scaled; transparent pixels show the map. Absent or missing file = the `map_symbol` glyph (logged).
- 🟢 `slurp = 5|SG05H.BASE` — Own terrain transition of the sector, repeatable: `index|file.BASE`, index 0-71 as in a set's `override.lst` (horizontal 0-35 then vertical 36-71, each `ground of the first cell * 6 + ground of the second`). Where a cell of this sector meets another cell, the transition with that index replaces the set's one (the first cell's sector wins). The file is searched like `visual`. Absent, missing or unusable file = the set's transition (logged). Index outside 0-71 or no `.BASE` = file rejected.
- 🟢 `begin_piece CORE` — Opens a piece: what fills one cell, with its four damage states. The name is unique among pieces and has no spaces. Close it with `end`.
- 🟢 `states = ok|hit|heavy|flat` — Model names for intact, damaged, heavily damaged and destroyed. One name = the same model for all four states. Two or three names are invalid.
- 🟢 `destructible = 1` — 1 = the piece is a target with hit points, 0 = ground that cannot be destroyed. Default 0.
- 🟢 `begin_model ok` — Opens a model: one visual with its collision. The name is unique among models (a piece may use the same name). Close it with `end`.
- 🟢 `visual = KRAFT_OK.BASE` — Visual of the model: a VP number of the set, a `.BASE` or `.3ds` file (beside the .sector, in its `Original/` folder, or a `Data/...` path), or the name of a set model (SET.SDF or override.lst name). A file found in neither folder falls back to the set model with the same name; a set model also gives the defaults of collision, collision_mode, map_symbol, shield and explosion. Required.
- 🟢 `collision = KRAFT_OK.sklt` — Collision skeleton: a file beside the .sector, else in its `Original/` folder, else a resource of the set. Default: the collision of the set model named in `visual`. Required when `visual` is a file or a VP.
- 🟢 `collision_mode = 0` — 0 = own collision skeleton, 1 = the set's simple sub-sector collision, 2 = the set's complex collision. Default inherited or 0.
- 🟢 `shield = 60` — Damage reduction 0-100 % of the model. Default inherited or 0.
- 🟢 `begin_effects` — Optional block inside `begin_model` grouping its destruction `explosion = ...` lines (close with `end`). Opening it replaces inherited explosions (put `explosion = none` inside when no explosions are wanted). Legacy flat `explosion = ...` directly inside `begin_model` remains accepted.
- 🟢 `explosion = 49|0|0|100` — Destruction effect `ID|x|z|height` with the same numeric order as a SET.SDF effect group, placed inside `begin_effects` (or directly in `begin_model`). The ID resolves Bruch first, then the legacy Vehicle. Repeat the line for more explosions; the first line replaces the inherited ones and `explosion = none` removes them.

```
begin_sector
    cells = G|G|G|G|CORE|G|G|G|G
    ground = 0
    map_symbol = 3
end
begin_piece G
    states = ground
end
begin_piece CORE
    states = core|core|core|ground
    destructible = 1
end
begin_model ground
    visual = ST_EMPTY.base
end
begin_model core
    visual = Ghor_Post.BASE
    collision = GHORPOST.sklt
    shield = 40
    begin_effects
        explosion = 49|0|0|100
    end
end
```

### Sounds

- 🔵 `snd_normal_sample = sounds/power.wav` — Looping sound of the Building.
- 🔵 `snd_normal_volume = 120` — Volume of the Building sound.
- 🔵🟢 `snd_normal_pitch = 0` — Pitch of the Building sound. Ranges with `min~max` are accepted.
- 🟢 `snd_normal_fade_inout = 150|300` — Volume fade-in and fade-out of the Building sound in milliseconds (format `in|out`). A one-shot sample fades out over its own length; a looping sound only fades in. If both fades are longer than the sound they shrink together. 0 or absent = no fade.

## Bruch (Bruch.cfg)

Bruch profiles share the visuals and physics formerly defined inline in Vehicle and Weapon effects. The same profile can be used by many emitters. Legacy Bruch definitions keep the original Vehicle-style fields where they reproduce retail flight, state visuals, audio and chained effects. `scale_fx`, inline `mode = visual` and `mode = physical`, and `physical_vehicle` remain readable for older content.

- 🟢 `new_bruch 1000` — Defines an effect without a Vehicle slot. Profile IDs range from 1 to 65535. `SET.SDF` and external sector explosion groups keep their original tuple format and accept the same profile IDs. Numeric references resolve Bruch first, then the legacy Vehicle.
- 🟢 `begin_effect` — Starts the shared profile body. Duration and visual sources define a timed animation. A physical fragment needs positive mass and radius plus a visual source. If both are defined, the animation and the fragment spawn together. Close this block and the outer definition with separate `end` lines.
- 🟢 `duration = 1000` — Timed animation duration in milliseconds. Must be positive. Ordered visuals divide this duration evenly.
- 🟢 `start_size = 0.1` — Initial timed animation scale. Default = 1.
- 🟢 `mid_size = 1` — Optional scale at half the animation duration. Without it, scale changes linearly from start to end.
- 🟢 `end_size = 2` — Final animation scale. Default = 0.
- 🟢 `fade_inout = 500|1000` — Timed animation fade in/out in milliseconds. Absent or 0 makes that edge immediate.
- 🟢 `spin_xyz = 0|0|10` — Timed animation spin strength per local axis. Range 0–10. 0 disables spin on that axis.
- 🟢 `vp_model = 138|193` — VP choices from the active set. For a timed animation, values play in order and repeated lines add frames. For a fragment, the last list supplies up to 32 random choices. Repeated entries increase their weight.
- 🟢 `base_model = Data/Models/Base/FX/FRAGMENT.BASE` — Optional BASE visual. In a timed sequence, put it after the matching VP to retain the VP fallback.
- 🟢 `3ds_model = Data/Models/3ds/FX/fragment.3ds` — Optional 3DS visual. It takes precedence over BASE and VP alternatives for the same element.
- 🟢 `tint = 255|255|255|255` — RGBA tint for timed visuals and fragment bodies. The last value applies to all elements. Omitted = original colours.
- 🟢 `vp_impact = 140|69` — One impact VP per physical VP choice, in the same order. 0 disables that impact visual. An external-only model can use one impact VP.
- 🟢 `scale = 1.0` — Uniform physical model scale. Nonpositive or invalid = 1.
- 🟢 `mass = 150` — Physical fragment mass. Must be positive.
- 🟢 `radius = 1.0` — Physical fragment collision radius. Must be positive.
- 🟢 `airconst = 40.0` — Physical fragment air resistance. Nonnegative, default 500.
- 🟢 `force = 6000` — Added impulse in the launch direction. Nonnegative, default 0.
- 🟢 `maxrot = 3.0` — Physical fragment rotation intensity. Nonnegative, default 0.
- 🟢 `follow_carcass = 1` — 1 lets each fragment follow the falling wreck until it lands. 0, absent or invalid gives the fragment independent flight.
- 🟢 `lifetime = 30000` — Maximum fragment flight time in milliseconds. Fixed or `min~max` per fragment. Missing, zero or invalid = 30000. Contact can end flight sooner.
- 🟢 `impact_energy = 200` — Damage on the first unit hit. Respects shields and invulnerability. 0 or absent disables damage. Single-player only.
- 🟢 `impact_energy_radius = 0` — Radius for additional impact damage. 0 restricts damage to the first direct target.
- 🟢 `snd_normal_sample = Data/Sounds/shot7.wav` — Optional fragment spawn sample. The same sound, palette and shake families support `normal`, `goingdown` and `explode`.

```
new_bruch 1000
    name = Landing_Debris
    begin_effect
        vp_model = 138
        vp_impact = 140
        mass = 60
        airconst = 1
        force = 1200
        maxrot = 3
        radius = 10
        lifetime = 30000
    end
end
```

## Buffs (Buffs.cfg)

Buffs are reusable profiles linked from a Vehicle with `buff_id`. `new_buff` may appear in any script under Data/Scripts (Buffs.cfg is the recommended file) and never inside `new_vehicle`.

A unit can carry any number of different Buffs at once and they never replace each other, the same rule as Debuffs. Each profile keeps its own icon and look (only Buffs that are currently working show their icon and glow). Several Deflect Buffs add their stacks together and are spent in the order the unit received them. An overload breaks only the Deflect in use, while laser contact breaks every Deflect. Invisibility and invulnerability are active as long as any Buff provides them. Every Buff of a unit also covers its children: mounted guns and modules, and units it spawns or produces, get their own copy with the same look and protection (a permanent Buff stays permanent, a timed one keeps the remaining time, Deflect starts with all its stacks). The stacks left are shown as a small number at the bottom-right of the Buff icon (Buffs sharing one icon add theirs up).

- 🟢 `new_buff 1` — Starts reusable Buff profile ID 1. Multiple Vehicles may reference the same ID through buff_id.
- 🟢 `name = armored` — Internal Buff name. This identifier does not change gameplay by itself; it labels the reusable Buff profile.
- 🟢 `description = Deflects incoming shots.` — Text shown under the name when hovering over the cockpit icon. Use one line with spaces. Text wraps automatically. Missing or blank hides the tooltip for this effect and leaves the icon unchanged.
- 🟢 `icon = Graphics/StatusIcons/OpenNeoUA/deflect.svg` — Data-relative Status Icon selected directly by this Vehicle's Buff. Empty/invalid = no Buff icon.

When several effects share an icon, the tooltip lists only those with a description. In either view, the icon blinks when the Buff or Debuff is applied or removed. Entering the cockpit and hovering over a unit only reveal the current phase.
- 🟢 `glow_intensity = 0.20` — Full-model Buff glow intensity, range 0..1, while at least one Buff property remains active. 0 or absent = no glow.
- 🟢 `glow_tint = 100|180|255|255` — RGBA tint of the Buff glow. Visual only: does not modify materials or gameplay values.
- 🟢 `glow_pulse_seconds = 1.25` — Duration in seconds of one complete Buff-glow pulse. 0 or absent = steady glow. Runtime maximum: 60 seconds.
- 🟢 `invisible = 1` — Keeps the unit invisible until it performs its first real attack. On reveal, this Buff property ends permanently.
- 🟢 `invisible_reveal_vp = 229` — Legacy VP generated when invisible is revealed; final fallback.
- 🟢 `invisible_reveal_base = Data/Models/Base/FX/REVEAL.BASE` — BASE reveal effect, relative to Data; falls back to invisible_reveal_vp.
- 🟢 `invisible_reveal_3ds = Data/Models/3ds/FX/reveal.3ds` — 3DS reveal effect; takes priority over BASE and VP.
- 🟢 `invulnerable = 1` — Makes the unit immune to damage while this Buff property remains active.
- 🟢 `stacks = 4` — Deflect stacks available when the unit is created, 1..99. Each normal projectile within the supported threshold spends one stack and is physically deflected; a blast (AOE) within the threshold spends one stack and is fully blocked. Deflect ends at 0 stacks. MGUN hits are blocked without spending stacks. 0 or absent = no Deflect.
- 🟢 `stacks_recharge_time = 4000` — Milliseconds to get one spent stack back, up to `stacks`, 1..600000; the Buff and its icon come back with the first one. 0 or absent = no recharge.
- 🟢 `deflect_to_enemy = 1` — 1 = a deflected round is hurled back at its shooter (allies too), else at the nearest enemy within 1500, else along the normal bounce direction, whatever side it hit; it now belongs to the deflecting unit, so it never hits that unit or its allies. 0 or absent = it bounces off at random as before. Local games only: network games keep the bounce.
- 🟢 `deflect_weapon = 52` — Weapon ID: the deflected round is replaced by this Weapon's projectile, sent the same way (at the enemy with `deflect_to_enemy = 1`, otherwise along the bounce direction). Laser, kamikaze, orbiter and artillery-shell Weapons are ignored. 0, absent or invalid = the round itself is deflected. Local games only.
- 🟢 `deflect_max_energy = 5000` — Maximum attack energy Deflect can stop. If a projectile or AOE exceeds this threshold, all remaining Deflect charges are destroyed and the attack passes through normally. 0 or absent = no energy limit.
- 🟢 `deflect_end_energy_reduction = 50%` — One-hit damage reduction applied when an attack exceeds deflect_max_energy. The hit still destroys all Deflect charges and passes through, but that single damage event is reduced by the configured percentage.
- 🟢 `deflect_vp = 229` — VP effect generated when Deflect physically redirects a projectile; final fallback after 3DS and BASE.
- 🟢 `deflect_base = Data/Models/Base/FX/DEFLECT.BASE` — BASE effect generated when Deflect redirects a projectile; falls back to deflect_vp.
- 🟢 `deflect_3ds = Data/Models/3ds/FX/deflect.3ds` — 3DS effect generated when Deflect redirects a projectile; takes priority over BASE and VP.
- 🟢 `end` — Ends the new_buff profile.

- 🟢 `born_owner = 5` — Gives the permanent Buff to all units born on this side. Uses faction IDs 1..7; absent, 0 or invalid = off.
- 🟢 `hp_multiplier = -10%` — Signed change to hull capacity and current HP. Absent or invalid = 0% change.
- 🟢 `shield_multiplier = -10%` — Signed change to shield strength. Absent or invalid = 0% change.
- 🟢 `shot_time_multiplier = +10%` — Signed change to firing intervals. Positive values add time between shots. Absent or invalid = 0% change.
- 🟢 `force_multiplier = +10%` — Signed change to engine force. Absent or invalid = 0% change.
- 🟢 `dodge_chance = 10%` — Adds points to the Vehicle's projectile dodge chance, capped at 100%.

## Debuffs (Debuffs.cfg)

Debuffs are reusable profiles linked from a Weapon with `debuff_id`, a SuperItem with its own `debuff_id`, or a Special Ability with `debuff_id`. `new_debuff` may appear in any script under Data/Scripts (Debuffs.cfg is the recommended file) and never inside `new_weapon`. Host Stations stay protected from mind control and stun even when Debuffs may affect Host Stations.

A unit can carry any number of different Debuffs at once and they never cancel or replace each other. Each profile keeps its own duration, damage ticks, icon and visuals. A new hit by a profile the unit already carries only refreshes that one (and adds a layer with `stacks`). The maluses of different Debuffs multiply, so they never pass 100% together. With several stuns the strongest `stun_motion_level` applies, and unit fire is blocked if any stun blocks it. The unit takes the tint of the newest Debuff that defines one. All Debuffs share one sound channel: the last one applied with a sound owns it.

- 🟢 `new_debuff 1` — Starts reusable Debuff profile ID 1. Multiple Weapons and SuperItems may reference the same ID through debuff_id.
- 🟢 `allow_on_host_station = 0` — Allows the debuff to affect Host Stations. Mind control and stun are still ignored on Host Stations.
- 🟢 `allow_on_children = 0` — Automatically propagates the active Debuff to child units generated directly by the affected unit. 0 or absent = disabled.
- 🟢 `stacks = 5` — Maximum layers, 1-99. Each new hit of this same profile on a unit already carrying it adds one layer of every malus (`force_malus`, `maxrot_malus`, `shield_malus`, `mgun_shot_time_malus`, `shot_time_malus`, `damage_malus`, `regen_malus`): two layers of `shield_malus = -15%` = -30%, each malus capped at -100%. Every hit renews `duration`. The layer count shows at the bottom-right of the status icon. Other Debuffs unaffected. 0, absent or invalid = no stacking, no number.
- 🟢 `icon = Graphics/StatusIcons/OpenNeoUA/electrified.svg` — Data-relative icon shown while the unit is debuffed and beside Weapon damage for direct, delayed, blast or cluster-child Debuffs. Repeated icons appear once. Empty/invalid = no icon.
- 🟢 `name = electrified` — Name of the debuff. debuff_id and blast_debuff_id can use it in place of the ID, so it must start with a letter.
- 🟢 `description = Drains HP every second.` — Text shown under the name when hovering over the cockpit icon. Use one line with spaces. Text wraps automatically. Missing or blank hides the tooltip for this effect and leaves the icon unchanged.
- 🟢 `mindcontrol = 1` — Converts the affected unit to the source faction. Does not apply to Host Stations; an inapplicable mind-control effect does not cancel the other Debuff effects.
- 🟢 `stun = 1` — Enables unit stun during the debuff. Does not apply to Host Stations.
- 🟢 `stun_motion_level = 50%` — Strength of altered movement during stun: 0% = disabled, 100% = maximum.
- 🟢 `stun_unit_fire = 1` — 1 = AI and player fire continuously while stunned; 0 = they cannot fire while stunned.
- 🟢 `energy = 2%` — Energy removed at each tick. With %, uses a percentage of target maximum HP; without %, uses a fixed amount.
- 🟢 `energy_per_second = 2%` — Energy removed continuously every second while the Debuff is active. With `%`, uses target maximum HP; without, a fixed amount. Replaces tick `energy` damage; `tick_time` still drives FX and sound. Absent, 0 or invalid = legacy tick damage.
- 🟢 `tick_time = 2000` — Time in milliseconds between damage ticks.
- 🟢 `duration = 12000` — Total debuff duration in milliseconds.
- 🟢 `force_malus = -50%` — Force modifier during debuff. Example: -50% reduces force by 50%.
- 🟢 `maxrot_malus = -50%` — maxrot modifier during debuff.
- 🟢 `shield_malus = -50%` — Shield modifier during debuff. Database and Workshop Offense estimate the extra weapon damage against a reference 50% shield, accounting for uptime, stacks and target eligibility. This contributes to Score through Offense.
- 🟢 `mgun_shot_time_malus = -40%` — Modifier to the affected unit's MGUN fire rate.
- 🟢 `shot_time_malus = -40%` — Modifier to the affected unit's primary Weapon fire rate.
- 🟢 `damage_malus = -20%` — Modifier to all damage the affected unit deals (weapons, missiles, lasers, MGUN, blast, buildings). Example: -20% reduces it by 20%. Every hit still deals at least 1. 0 or absent = unchanged.
- 🟢 `regen_malus = -50%` — Modifier to the energy the affected unit gains from friendly power stations and allied mobile generators (Host Stations only with `allow_on_host_station = 1`). Example: -50% halves the gain. The drain of enemy power stations is not changed. 0 or absent = unchanged.
- 🟢 `at_death_spawn_vehicle = 18|21` — Vehicle IDs spawned when a unit dies carrying this Debuff; same values and limits as the Vehicle key. With several such Debuffs, the most recently applied wins; it replaces the unit's own `at_death_spawn_*` completely (never two spawns). Spawned units belong to the side that applied the Debuff (unknown = the dead unit's side), keep their own AI instead of the dead unit's orders, and the player does not take control of them. Absent = no spawn from this Debuff.
- 🟢 `at_death_spawn_count = 2` — Number of units spawned, 1-8. Default 1. Same as the Vehicle key.
- 🟢 `at_death_spawn_random_pos = 30` — Radius around the dead unit for random placement. 0 or absent = on the spot. Same as the Vehicle key.
- 🟢 `at_death_spawn_instant = 1` — 1 = units appear at once, without the Genesis sequence. Same as the Vehicle key.
- 🟢 `at_death_spawn_immunity_time = 2000` — Milliseconds the spawned units stay invulnerable. Same as the Vehicle key.
- 🟢 `at_death_spawn_units_eject_force = 1` — Strength of the random push given to each spawned unit, 0-10. Same as the Vehicle key.
- 🟢 `snd_pitch_malus = -50%` — Pitch modifier for sounds emitted by the affected unit. Negative lowers pitch, positive raises it. 0 or absent = unchanged.
- 🟢 `vp = 123|123|123|123|123|123|123|123` — VP visuals generated by the debuff. Multiple VP IDs may be separated with `|`. If 3ds is configured, the 3DS visual is generated alongside the VPs.
- 🟢 `3ds = Data/Models/3ds/electrified.3ds` — Optional external 3DS visual generated alongside the debuff VPs, relative to Data. If missing/unloadable, configured VP visuals remain active.
- 🟢 `base = Data/Models/Base/Experimental/Effects/Burning_Aura/Burning_Aura_Normal.BASE` — Optional external BASE visual generated alongside the debuff VP/3DS visuals, relative to Data. If missing/unloadable, the other visuals remain active.
- 🟢 `tint = 0|255|0|255` — RGBA tint applied to debuff VP and 3DS visuals.
- 🟢 `scale = 1.0` — Uniform scale applied to debuff VP and 3DS visuals. Visual only: no effect on debuff gameplay values. A particle-only VP keeps its particle size and is born at the chosen offset point.
- 🟢 `random_max_offset = 25%` — Maximum random visual offset from the unit center: % of the unit silhouette (see `damaged_fx_random_max_offset`) or, without %, a fixed distance.
- 🟢 `vp_trail_tint = 0|255|0|255` — RGBA tint applied only to VP trails, particles and child effects belonging to the debuff.
- 🟢 `target_tint = 140|255|140|150` — RGBA tint applied to the affected unit model; compatible with VP and 3DS mesh visuals.
- 🟢 `snd_sample = sounds/zap.wav` — Debuff sound. Without tick_time, remains looped for the entire debuff duration.
- 🟢 `snd_pitch = 0~500` — Debuff sound pitch. Single value = fixed; `min~max` = random pitch selected on each playback.
- 🟢 `snd_volume = 180` — Volume of snd_sample.
- 🟢 `snd_fade_inout = 150|300` — Volume fade-in and fade-out of the debuff sound in milliseconds (format `in|out`). A one-shot sample fades out over its own length; a looping sound only fades in. If both fades are longer than the sound they shrink together. 0 or absent = no fade.
- 🟢 `pal_slot = 4` — Palette-effect slot used by the debuff.
- 🟢 `pal_mag0 = 5` — Initial debuff palette intensity.
- 🟢 `pal_mag1 = 0` — Final debuff palette intensity.
- 🟢 `pal_time = 1500` — Debuff palette-effect duration in milliseconds.
- 🟢 `pal_fade_inout = 150|300` — Fade-in and fade-out of the debuff palette effect in milliseconds (format `in|out`). The fade-out ends together with `pal_time`; a looping effect only fades in. 0 or absent = no fade.
- 🟢 `shk_mag0 = 2` — Initial debuff-shake intensity. Both intensities default to zero. A non-zero `mag0` or `mag1` enables the shake. A positive legacy `shk_slot` supplies an intensity of 1 if neither intensity is set.
- 🟢 `shk_mag1 = 0` — Final debuff-shake intensity.
- 🟢 `shk_time = 1500` — Debuff-shake duration in milliseconds.
- 🟢 `shk_fade_inout = 150|300` — Fade-in and fade-out of the debuff shake in milliseconds (format `in|out`). The fade-out ends together with `shk_time`; a looping effect only fades in. 0 or absent = no fade.
- 🟢 `shk_mute = 0.02` — Legacy debuff-shake distance attenuation factor (with `game.smart_effect_falloff = yes` it scales the shake reach by `(0.02 / mute)^0.6`, at most 2x; `0` or `0.02` leave it unchanged).
- 🟢 `end` — Ends the new_debuff profile.

## Fields (Fields.cfg)

Fields are local auras. A mobile generator uses `power_field_id` and supplies its own position and `power_radius_xyz`. Atmospheric effects use a separate list of IDs. Both lists accept nonnegative integer IDs. The last valid definition of an ID in each list wins.

- 🟢 `new_field 3` — Starts a local Field. Requires a visual source and a positive count.

The following keys are shared with [Atmospheric Effects](#atmospheric-effects-atmospheric_effectscfg).

- 🟢 `name = Generator_Power_Aura` — Optional display name. Links use the numeric ID.
- 🟢 `loop_sound = Sounds/OpenNeoUA/Weather/Snow.wav` — One WAV file relative to Data, played while the effect is active. Missing or unreadable files give silence.
- 🟢 `loop_sound_volume = 54` — Loop volume, clamped to 0 through 127. Default 100, zero mutes the loop.
- 🟢 `3ds = Data/Models/3ds/Weather/Snow.3ds` — Optional external 3DS model. Takes priority over BASE and VP.
- 🟢 `base = Data/Models/Base/New/Example/Example.BASE` — Optional external BASE model. Takes priority over VP.
- 🟢 `vp = 12` — Optional positive VP number. Zero or absent disables this source.
- 🟢 `count = 135` — Number of particles. Missing or nonpositive disables visual profiles. Capped at 512, or 8192 with `weather`.
- 🟢 `spawn_radius_xyz = 320|210|320` — Viewer-centered half-extents in world units. Missing, negative or nonfinite axes become zero. Weather requires three positive axes and clamps each to 1 through 4000. Mobile Power ignores this key.
- 🟢 `spawn_offset_xyz = 0|260|0` — Offset from the viewer in world units. Defaults to zero. Mobile Power ignores this key.
- 🟢 `lifetime_minmax = 5000~9000` — Lifetime range in ms. Reversed ends are swapped. One positive value fixes the lifetime. No positive value gives 1000 ms.
- 🟢 `velocity_xyz = 18|21|-8` — Base velocity in world units per second. Positive Y points down. Defaults to zero.
- 🟢 `velocity_random_xyz = 6|8|5` — Random velocity spread per axis. Missing, negative or nonfinite axes become zero.
- 🟢 `scale_xyz = 1|1|1` — Model scale per axis. Missing, nonpositive or nonfinite axes use 1.
- 🟢 `spin_xyz = 0.20|0.55|0.25` — Continuous rotation per axis. Defaults to zero.
- 🟢 `fade_inout = 300|700` — Fade-in and fade-out durations in ms. Missing or negative values use zero.
- 🟢 `tint = 170|255|145|165` — Color and opacity in `R|G|B|A` order, each clamped to 0 through 255. Defaults to opaque white.
- 🟢 `end` — Closes the profile.

## Atmospheric Effects (Atmospheric_Effects.cfg)

Select one effect in a level with `atmospheric_effect_id`. SuperItem fallout can run alongside it. The supplied IDs are 1 for radiation, 2 for spores, 3 for rain, 4 for snow, 5 for desert sand and 6 for wind.

- 🟢 `new_atmospheric_effect 4` — Starts an effect using the [shared profile keys](#fields-fieldscfg). Supply a visual source and positive count, or omit both the source and `weather` and set `loop_sound` for sound alone.
- 🟢 `weather = snow` — Use `rain` for thin streaks, passing downpours and splashes, `snow` for drifting flakes, `sand` for desert dust, `wind` for blowing debris or `spores` for floating clouds. Omit for floating models or sound alone. Unknown values disable the profile. Weather has no combat effects.
- 🟢 `gust = 0.9` — Wind variation from 0 to 2, clamped. Affects weather motion and level loop volume. Defaults to 0 for steady conditions.

Weather uses the static root geometry of the model and draws particles together by material. Use lightweight models with transparent textures. Motion and fading follow the weather type, so `lifetime_minmax`, `spin_xyz` and `fade_inout` apply only to ordinary models.

## SuperItems (SuperItems.cfg)

SuperItem profiles are defined with `new_superitem <id>` in scripts loaded by Startup.cfg (SuperItems.cfg is the organizational file). A level links one through `superitem_id` in its `begin_item` block: placement stays in the level, while the profile owns wave, damage, push and extra FX.

- 🟢 `superitem_id = 1` — ID of the new_superitem profile linked by the level begin_item block. -1, absent or unknown ID = vanilla SuperItem.
- 🟢 `new_superitem 1` — Reusable SuperItem profile linked by its numeric ID.
- 🟢 `name = stoudson_nuclear` — Profile and bomb display name; underscores are displayed as spaces. Linking uses the numeric ID.
- 🟢 `fallout_atmospheric_effect_id = 1` — Atmospheric effect behind the wave once it passes the viewer. Accepts floating models or sound alone. Weather profiles and missing, negative, invalid or unknown IDs give no fallout effect.
- 🟢 `wave_vp = 283` — Legacy VP used for the expanding wave front; final fallback for wave_3ds/wave_base.
- 🟢 `wave_base = Data/Models/Base/FX/NUCLEAR_WAVE.BASE` — External BASE family for the wave front, relative to Data; automatically falls back to wave_vp.
- 🟢 `wave_3ds = Data/Models/3ds/FX/nuclear_wave.3ds` — 3DS model for the wave front, relative to Data; takes priority over wave_base and wave_vp.
- 🟢 `wave_scale_xyz = 1.0|1.0|1.0` — Base `X|Y|Z` scale multipliers for the VP/BASE/3DS wave visual (format `x|y|z`). X and Z grow automatically with the wave radius; the vertical Y does not. `<=` 0 or invalid = 1.0 for that axis.
- 🟢 `wave_tint = 255|255|255|255` — RGBA tint applied to the wave visual for VP, BASE and 3DS.
- 🟢 `wave_start_speed = 0` — Initial wave-front speed in world units per second. 0 allows the wave to start from rest.
- 🟢 `wave_speed_ramp_time = 10000` — Linear transition time in milliseconds from wave_start_speed to wave_end_speed. 0 = use the final speed immediately.
- 🟢 `wave_end_speed = 2000` — Final wave-front speed in world units per second. Must be positive.
- 🟢 `wave_push_force = 6` — One-shot push intensity 0..10 applied to every unit reached by the wave. Uses the shared push curve: `100 * intensity^2` after push_resistance. Also affects allies and invulnerable units; static GUNs are excluded. The per-target one-shot state is saved.
- 🟢 `wave_unit_energy = 50000` — Base energy removed from valid enemy units reached by the wave. Passes through the target's shield. 0 = no unit energy removed.
- 🟢 `wave_building_total_destruction = 15%` — Percentage of intact buildings reached by the wave that are destroyed completely. Remaining buildings are damaged when possible.
- 🟢 `push_force = 10` — Instantaneous push intensity 0..10 generated at the detonation center. Uses the same shared curve, `100 * intensity^2`, after falloff and push_resistance.
- 🟢 `push_radius = 2000` — XZ radius of the instantaneous detonation push. `<=` 0 disables push_force.
- 🟢 `push_falloff = 1` — Detonation-push falloff: 1 reduces intensity with distance; 0 keeps the same intensity throughout push_radius.
- 🟢 `fade_inout = 500|1000` — Fade-in and fade-out in milliseconds for the VP/BASE/3DS wave visual (format `in|out`). The fade-out happens when the wave reaches the map's natural limit. 0 or absent = immediate.
- 🟢 `debuff_id = 2` — ID of the new_debuff profile applied when the wave reaches a unit. -1, absent or unknown = no Debuff.
- 🟢 `snd_detonate_sample = sounds/OpenNeoUA/detonate.wav` — One-shot sound played at the SuperItem center when detonation begins.
- 🟢 `snd_detonate_volume = 250` — Detonation sound volume.
- 🟢 `snd_detonate_pitch = 0~500` — Detonation sound pitch. Single value = fixed; `min~max` = random pitch selected on each playback.
- 🟢 `snd_detonate_fade_inout = 150|300` — Volume fade-in and fade-out of the detonation sound in milliseconds (format `in|out`). A one-shot sample fades out over its own length; a looping sound only fades in. If both fades are longer than the sound they shrink together. 0 or absent = no fade.
- 🟢 `pal_detonate_slot = 1` — Palette-effect slot activated at detonation. 0 = disabled.
- 🟢 `pal_detonate_mag0 = 20` — Initial palette intensity for detonation.
- 🟢 `pal_detonate_mag1 = 10` — Final palette intensity for detonation.
- 🟢 `pal_detonate_time = 6000` — Detonation palette-effect duration in milliseconds.
- 🟢 `pal_detonate_fade_inout = 150|300` — Fade-in and fade-out of the detonation palette effect in milliseconds (format `in|out`). The fade-out ends together with `pal_detonate_time`; a looping effect only fades in. 0 or absent = no fade.
- 🟢 `shk_detonate_mag0 = 1` — Initial detonation-shake intensity. A non-zero `mag0` or `mag1` enables the shake.
- 🟢 `shk_detonate_mag1 = 2` — Final detonation-shake intensity.
- 🟢 `shk_detonate_time = 6000` — Detonation-shake duration in milliseconds.
- 🟢 `shk_detonate_mute = 0.02` — Legacy distance attenuation factor (with `game.smart_effect_falloff = yes` it scales the shake reach by `(0.02 / mute)^0.6`, at most 2x; `0` or `0.02` leave it unchanged).
- 🟢 `shk_detonate_fade_inout = 150|300` — Fade-in and fade-out of the detonation shake in milliseconds (format `in|out`). The fade-out ends together with `shk_detonate_time`; a looping effect only fades in. 0 or absent = no fade.
- 🟢 `shk_detonate_x = 0.2` — Random shake strength multiplier on the X axis.
- 🟢 `shk_detonate_y = 0.2` — Random shake strength multiplier on the Y axis.
- 🟢 `shk_detonate_z = 1.0` — Random shake strength multiplier on the Z axis.
- 🟢 `snd_wave_sample = sounds/OpenNeoUA/wave.wav` — Looping sound attached to the wave front and positioned at the point on the front nearest the listener.
- 🟢 `snd_wave_volume = 250` — Wave sound volume.
- 🟢 `snd_wave_pitch = 0~500` — Wave sound pitch. Single value = fixed; `min~max` = random pitch selected on each playback.
- 🟢 `snd_wave_fade_inout = 150|300` — Volume fade-in and fade-out of the wave sound in milliseconds (format `in|out`). A one-shot sample fades out over its own length; a looping sound only fades in. If both fades are longer than the sound they shrink together. 0 or absent = no fade.
- 🟢 `pal_wave_slot = 1` — Palette-effect slot activated when the wave front enters the active effect range. 0 = disabled.
- 🟢 `pal_wave_mag0 = 10` — Initial palette intensity of the wave.
- 🟢 `pal_wave_mag1 = 5` — Final palette intensity of the wave.
- 🟢 `pal_wave_time = 12000` — Wave palette-effect duration in milliseconds.
- 🟢 `pal_wave_fade_inout = 150|300` — Fade-in and fade-out of the wave palette effect in milliseconds (format `in|out`). The fade-out ends together with `pal_wave_time`; a looping effect only fades in. 0 or absent = no fade.
- 🟢 `shk_wave_mag0 = 0.1` — Initial wave-shake intensity. A non-zero `mag0` or `mag1` enables the shake.
- 🟢 `shk_wave_mag1 = 0` — Final wave-shake intensity.
- 🟢 `shk_wave_time = 12000` — Wave-shake duration in milliseconds.
- 🟢 `shk_wave_mute = 0.02` — Legacy distance attenuation factor (with `game.smart_effect_falloff = yes` it scales the shake reach by `(0.02 / mute)^0.6`, at most 2x; `0` or `0.02` leave it unchanged).
- 🟢 `shk_wave_fade_inout = 150|300` — Fade-in and fade-out of the wave shake in milliseconds (format `in|out`). The fade-out ends together with `shk_wave_time`; a looping effect only fades in. 0 or absent = no fade.
- 🟢 `shk_wave_x = 0.2` — Random wave-shake strength multiplier on the X axis.
- 🟢 `shk_wave_y = 0.2` — Random wave-shake strength multiplier on the Y axis.
- 🟢 `shk_wave_z = 1.0` — Random wave-shake strength multiplier on the Z axis.
- 🟢 `begin_fx` — Starts an additional visual effect reference at the SuperItem detonation.
- 🟢 `trigger = detonate` — Runs when detonation begins.
- 🟢 `bruch_id = 1002` — Plays the timed visual portion of a [Bruch](#bruch-bruchcfg). Uses offset and random rotation from the caller and emits one instance.

## Special Abilities (Abilities.cfg)

Special Abilities are Host Station powers. With `game.special_abilities = yes`, a button between Genesis and Map opens a Genesis-style list (name, icon, cost, remaining cooldown) in the same position; opening it closes Genesis and the other way round. Pick an ability, then click a target in the 3D view or on the map: a round area preview follows the cursor (faction colour = valid, red = not allowed). Right click cancels. Opening abilities cancels a selected artillery platform, and clicking your own artillery platform cancels the armed ability and selects it. A target must be inside the caster's radar view. The AI uses abilities marked `ai_cast` on visible enemy groups, Host Stations and power stations, counting only the targets inside the ability `radius`.

After a cast every side gets a message, the countdown appears under the SuperItem timers and the area stays on the map; then the effect opens, releases its waves, strikes or light and closes. A level gives an ability to a faction with `ability = <id>` in `begin_enable`. Profiles live in `new_ability <id>` blocks of scripts loaded by Startup.cfg. Each profile selects one effect with `mode`. Cooldowns and running effects are not saved in savegames. Times are in milliseconds.

- 🟢 `new_ability 1` — Starts Special Ability ID 1 (1-255). Other IDs are ignored with a warning; a repeated ID replaces the earlier one.
- 🟢 `modify_ability 1` — Reopens an existing Special Ability so that only the listed values change. Typical use is the `begin_action` block of a tech upgrade gem. An unknown ID is skipped with a warning.
- 🟢 `enable = 1` / `disable = 1` — Gives the ability to a faction, or takes it away (1 Resistance, 2 Sulgogar, 3 Mykonian, 4 Taerkasten, 5 Black Sect, 6 Ghor, 7 neutral). One line per faction. Inside a gem the unlock shows the icon and name on screen, is listed in the debriefing and stays in savegames.
- 🟢 `name = Spore_Portal` — Name shown in the list, messages and countdown; `_` is shown as a space. Absent = `#<id>`.
- 🟢 `description = Opens a portal that sends friendly units into the area.` — Plain text shown beside the selected ability in a narrow framed Genesis panel at the right edge (about a quarter of the screen wide), on the same Genesis panel as the VS info. Keep it short. The HUD wraps it to fit and shows up to twelve lines. Absent or empty = no description panel text.
- 🟢 `icon = Graphics/Abilities/spore_portal.svg` — SVG or PNG list icon. Absent or missing = no icon.
- 🟢 `marker_path = Data/Graphics/Map/Markers/ability_vortex.svg` — SVG or PNG area marker (grey = aiming, not placed yet; red = cannot cast there; green = cast in progress; `ui.faction_marker_border` adds the owner-colour frame): under the cursor on the map or 3D world while aiming, then on the map after the cast. Same path rules and 3D look as the weapon key `artillery_shell_marker_path`. Absent or invalid = no marker.
- 🟢 `energy_cost = 1500` — Cost in Genesis list units (the player pays from the Host Station battery, the AI from its energy). 0 or absent = free.
- 🟢 `cooldown = 240000` — Time before the same faction can cast it again. 0 or absent = none.
- 🟢 `countdown = 9000` — Delay between the cast and the effect. 0 or absent = immediate.
- 🟢 `duration = 32000` — How long the effect stays open and releases waves. 0 or absent = it closes at once.
- 🟢 `radius = 700` — Horizontal area affected around the selected point. Strike targets, unit damage and spawn positions stay inside this area. Structures qualify if their footprint overlaps. Default = 700.
- 🟢 `ai_cast = 1` — 1 lets AI Host Stations use it; they keep about a third of their maximum energy in reserve. 0 or absent = player only.
- 🟢 `debuff_id = Burning` — ID or name of the new_debuff profile applied to live enemies hit by ability strikes, including Host Stations when the profile allows it. Works with 0 damage. Neutral units and missiles are excluded. Numeric ID 0 is valid; -1, absent or unknown = no Debuff. Names ignore case; the lowest matching ID wins.
- 🟢 `buff_id = 5` — Numeric ID of the new_buff profile applied to live units of the caster's faction hit by ability strikes, even with 0 damage. Lasts until the unit dies and shares normal Buff refresh rules. Spawn-only modes have no strike. ID 0 is valid; absent, negative, invalid or unknown = no Buff.
- 🟢 `mode = spore_vortex` — `spawn` (default) uses standard spawning and FX. `spore_vortex` adds a portal that opens in 1.25 s. `laser_storm` fires simultaneous strikes. `sancta_crux` burns the whole `radius` at every `interval`. `electric_storm` releases branching bolts. `signal_hijack` sweeps the area once. `air_raid` fires missiles from craft. `scrap_rain` drops burning wrecks vertically from a dark gate.
  - `signal_hijack` starts its rings at `height` and lowers them to the terrain as the sweep completes. It applies a `mindcontrol = 1` Debuff to eligible enemies within the horizontal `radius` at or below the emitter. Use a `duration` greater than 650 ms so the sweep can complete. The AI scores visible locations by eligible units in range and casts from four targets.
  - Each Signal Hijack pulse forms a fresh squad from the units it converts. The captured unit closest to the target in the horizontal plane leads the squad.
  - `air_raid` takes models, sounds and weapon from `spawn_vehicle`. The craft are visual only, never units: they dive from the portal in about 2.4 s, circle at 80% of `radius` above the highest terrain, fire in turn and fly home before the portal shuts.
  - `air_raid` missiles are real projectiles with a drawn trail: they explode on the first roof, slope or unit they meet and the ability's damage lands there, on a struck building at any height. The weapon's own damage, blast, ground marks, `chaos_factor` and `chaos_radius` are not used.
  - `scrap_rain` picks every wreck at random among all loaded vehicles, mods included. Empty slots, Host Stations, guns, missiles, hidden vehicles, Mimics and vehicles without a model never fall. The optional `spawn_vehicle` list narrows the choice.
  - `scrap_rain` wrecks are visual only, never units; the storm ring spans `radius` with the crest centred inside, wrecks fall vertically from their sky rift and each hits when it lands with the `megadeth` visual of its vehicle.
- 🟢 `count = 2~4` — Fixed count or range picked once per wave. Counts units for spawn modes, or simultaneous damaging strikes in storm modes, missiles in `air_raid` and wrecks in `scrap_rain`. Zero = no units or strikes. Not used by `sancta_crux` and `signal_hijack`.
- 🟢 `interval = 600` — Milliseconds between waves, volleys or pulses. Minimum 50 for Laser Storm and 100 for the other modes. Missing or zero = one wave for spawning, 120 for Laser Storm, 300 for `air_raid` and `scrap_rain`, 500 for Sancta Crux.
- 🟢 `energy = 4000` — Raw enemy unit damage per storm strike or beam pulse. Falls to 45% at the edge of `blast_radius` for strikes, of `radius` for `sancta_crux`. Missing or zero = no unit damage. Debuffs can still apply.
- 🟢 `energy_per_second = 5000` — Continuous energy removed from every live enemy unit inside `radius` every second while the ability is open, in the same scale as `energy` (`5000` = `50/s`). Replaces `energy` strike or pulse damage; strikes and beam pulses keep debuffs, buffs and `energy_building`. Absent, 0 or invalid = legacy strike damage.
- 🟢 `energy_building = 12500` — Raw structure damage per ground strike or beam pulse, reduced with distance and structure shield. Friendly sectors and buildings under construction are skipped. `sancta_crux` is a column: distance is measured flat, so a tall building takes it like a low one, and a compact building counts across its whole sector. Zero or absent disables building damage.
- 🟢 `blast_radius = 165` — Spherical splash around an individual Laser Storm or Electric Storm strike, `air_raid` missile or `scrap_rain` wreck. Falls from full damage at the impact point to 45% at the edge. Zero or absent = 135.
- 🟢 `height = 1250` — Height above the target of the ability emitter or spawn origin. Missing or zero = 1350 for Laser Storm, 1250 for Sancta Crux, Electric Storm, Signal Hijack, `air_raid` and `scrap_rain`, 0 for spawn modes. In Black Sect `spawn` with `spawn_vehicle = all`, it raises the spectral muster field and crest and spans the aerial recruit column.
- 🟢 `host_damage_mult = 0.15` — Direct damage multiplier for enemy Host Stations. Zero = no direct damage. Missing = 0.25.
- 🟢 `ground_decal_id = 3` — Optional `new_decal` ID. Laser Storm, `air_raid` and `scrap_rain` mark every world hit. Electric Storm has a 40% chance per world hit, Sancta Crux leaves one mark at the centre with its first pulse, however many pulses follow. Direct air hits leave no mark. Missing or invalid ID disables the decal.
- 🟢 `ground_decal_size = 100~155` — Diameter or `min~max` override for impact decals. Vertical strikes on buildings use the visible roof when the collision surface spans multiple steps.
- 🟢 `crater_radius = 55~78` / `crater_depth = 18~27` / `crater_rim = 8~14` — Laser Storm, `air_raid` and `scrap_rain` dig at every world hit. Sancta Crux digs at every pulse: the first crater at the centre, the next ones at random points within 60% of `radius`, so a shorter `interval` also digs more often. Its mark and craters go into the terrain: where the beam meets a building, the ground under it is marked and dug instead of the roof, and the building is not dented. Its beam and light follow the dug surface. Electric Storm rolls 30% per world hit. Air hits never dig. Requires valid radius and depth. Limits and defaults match weapon craters.
- 🟢 `faction = 5` — Native access for this faction in every level with special abilities enabled. Absent, 0 or invalid = use normal level grants only.
- 🟢 `spawn_vehicle = 92|51|97` — Vehicles released by the effect; each unit picks one at random, repeat an ID to raise its odds. Invalid IDs are skipped; none valid = no units. In `air_raid` the craft take the IDs in order. In `scrap_rain` absent = every vehicle can fall. In `spawn`, `all` selects valid loaded combat vehicles except Host Stations, guns and projectiles; Black Sect (`faction = 5`) draws its high spectral muster field and crest at `height` over `radius`, and aerial recruits spawn across the full height. Waves join the same squad when its leader survives.
- 🟢 `spawn_total = 150` — Total units for the whole effect; when reached the waves stop. 0 or absent = no limit. In `air_raid` = number of craft, up to 16, default 6. In `scrap_rain` = number of wrecks.
- 🟢 `spawn_max_active = 30` — Maximum units of this cast alive at once; waves wait while it is reached. 0 or absent = no limit.
- 🟢 `spawn_random_pos = 115` — Horizontal scatter radius around the spawn point. 0 or absent = exact horizontal point.
- 🟢 `spawn_instant = 0` — 1 = units appear without the Genesis build-up. 0 or absent = normal Genesis appearance.
- 🟢 `voice_cast = 21111` / `voice_open` / `voice_close` — Speech clips played at the cast, opening and closing, one after the other when the Host Station voice is free; join several with `|`. A plain name uses the installed speech language. Relative paths load from Data, and absolute paths load external files. Missing clips are skipped.
- Sounds use `snd_<event>_*`, with the events `cast`, `open`, `loop`, `pulse` and `close`. Each event can play sound, palette and shake independently. Missing or invalid audio skips only the sound. The cast event plays once when the target is confirmed and the cast is accepted, before the countdown if configured. Open plays when the countdown ends. The loop stays active until the ability closes. Each sound event supports matching palette (`pal_<event>_*`) and camera shake (`shk_<event>_*`) settings. Both use `time`, `fade_inout` (milliseconds, `in|out`), `mag0` and `mag1`. Palette uses `slot`. Shake also accepts `slot`, `mute`, `x`, `y` and `z`. The shipped profiles configure all three together for each sound event.
- 🟢 `begin_fx` — Visual effect block (`mode = visual` only) with the triggers `cast` (target marker during the countdown), `open`, `pulse` (every wave) and `close`. It accepts `count`, `offset_xyz`, the timed sizes, `duration`, `fade_inout`, `spin_xyz`, `tint` and VP/BASE/3DS models.

```
new_ability 1
    name = Spore_Portal
    mode = spore_vortex
    energy_cost = 1500
    cooldown = 240000
    countdown = 9000
    duration = 32000
    radius = 700

    count = 8~12
    interval = 2200
    spawn_vehicle = 92|51|97
    spawn_total = 64
    spawn_max_active = 30
    spawn_random_pos = 115
    height = 320
    spawn_instant = 1
end

new_ability 2
    name = Laser_Storm
    mode = laser_storm
    energy_cost = 1400
    cooldown = 240000
    countdown = 7000
    duration = 12000
    radius = 700

    count = 2~4
    interval = 200
    energy = 9500
    energy_building = 6000
    blast_radius = 165
    host_damage_mult = 0.35
    debuff_id = Burning
    ground_decal_id = 3
    ground_decal_size = 100~155
    crater_radius = 55~78
    crater_depth = 18~27
    crater_rim = 8~14
end

new_ability 3
    name = Sancta_Crux
    mode = sancta_crux
    energy_cost = 1500
    cooldown = 240000
    countdown = 8000
    duration = 12500
    radius = 625

    interval = 500
    energy = 6500
    energy_building = 9000
    host_damage_mult = 0.7
    debuff_id = Burning
    ground_decal_id = 8
    ground_decal_size = 1700~1900
    crater_radius = 450~560
    crater_depth = 110~160
    crater_rim = 15~20
end
```

With F9 collision debug enabled, active casts show the main area and current phase. Short-lived spheres show the individual strike volumes.


## Ground Decals (Ground_Decals.cfg)

A decal is projected per pixel onto what is really drawn, so it looks the same on terrain, slopes, buildings and every LEGO piece, and never lands on units. It keeps its real proportions, continues from the ground up a nearby wall and over edges, and follows the geometry as a building changes state. Destroying a building removes the decals from hits on that piece, with their smoke and pulses. A large decal on a roof also marks the ground around the building when it is within reach. An invisible collision surface receives nothing: the decal lands on the real surface behind it, and a thin wall does not stop a decal on flat ground.

Profiles are defined with `new_decal <id>` in scripts loaded by Startup.cfg (the file name is organizational). Vehicles and Weapons link a profile with `ground_decal_id`, MGUN with `mgun_ground_decal_id`.

`effect_mode` is mandatory: without a valid mode the effect emits nothing and a warning is logged. The engine has no built-in effect model, so an authored model is always required.

- `ground_pulse`: short intermittent flashes around the decal (sparks, electric discharges). Keys: `effect_3ds`, `effect_base`, `effect_vp` (model priority in that order), `effect_pulse_interval`, `effect_pulse_time`, `effect_scale`.
- `rise`: camera-facing puffs that climb away from the decal (smoke, radioactive particles). Only `effect_3ds` is used. Keys: `effect_fade_inout`, `effect_count`, `effect_size`, `effect_growth`, `effect_rise_speed`, `effect_puff_time`, `effect_drift`, `effect_intensity`.
- Both modes: `effect_active_time`, `effect_retrigger_interval`, `effect_chance`, `effect_spread`, `effect_tint`.

A key written for the other mode is ignored and logged. Invalid `effect_*` values use their defaults, runtime bounds are applied, and reversed `min~max` ranges (for example `30~10`) are reordered by the engine.

- 🟢 `new_decal 1` — Starts Ground Decal profile ID 1, linked by `ground_decal_id`.
- 🟢 `name = destroyed` — Profile name; links use the numeric ID.
- 🟢 `effect_mode = rise` — Mandatory: rise = climbing puffs; ground_pulse = flashes around the decal.
- 🟢 `effect_3ds = Data/Models/3ds/Smoke.3ds` — Effect model (3DS). `rise` uses only this key: a missing or unloadable 3DS emits nothing. For `ground_pulse` it is tried first, then `effect_base`, then `effect_vp`.
- 🟢 `effect_base = Data/Models/Base/FX/Spark.BASE` — ground_pulse only. BASE model of the flash, used when `effect_3ds` is absent or unloadable.
- 🟢 `effect_vp = 2` — ground_pulse only. Legacy VP of the flash, the last fallback.
- 🟢 `effect_pulse_interval = 700~1500` — ground_pulse only. Pause between flashes in ms, 200..60000; single value or `min~max` (a new pause is rolled for every flash).
- 🟢 `effect_pulse_time = 180` — ground_pulse only. How long each flash stays lit, 20..1000 ms, at most the interval of that flash.
- 🟢 `effect_scale = 0.08` — ground_pulse only. Flash size at decal radius 50. Range 0.001-10; default 0.1. `rise` has no scale key: its size is set by `effect_size`.
- 🟢 `texture = Graphics/GroundDecals/Impact.png` — Optional Data-relative texture; empty = procedural shape, unloadable file = decal discarded.
- 🟢 `stretch_xz = 0.8~1.2|0.8~1.2` — Local `X|Z` stretch (format `x|z`). Each axis takes a single value (fixed) or a random `min~max`. Default: `1|1`; stretched axes rotate with the decal.
- 🟢 `tint = 255|255|255|180` — RGBA tint; alpha 0 rejects the profile.
- 🟢 `random_rotation = 1` — Only exact 1 enables random rotation; other values or absent disable it.
- 🟢 `edge_fade = 5~10` — Edge fade in range 0-10; single value or random whole-number `min~max`.
- 🟢 `duration = permanent` — Required: permanent or positive milliseconds. Missing/invalid rejects the profile. Still subject to gfx.ground_decal_limit.
- 🟢 `fade_inout = 0|1000` — Decal fade-in and fade-out in milliseconds (format `in|out`); in 0 = immediate, out is ignored for permanent duration.
- 🟢 `effect_active_time = 20000~25000` — How long the effect keeps emitting over the decal, in ms; single value or `min~max`. Default `20000~25000`; maximum 3600000. The decal itself lasts `duration`. Valid in both modes.
- 🟢 `effect_retrigger_interval = 30000~45000` — How often the whole effect restarts, in ms; single value or `min~max`. 0 = one activation only (default). With an interval the effect repeats for the whole decal life and each activation lasts at most the interval. Maximum 3600000. Valid in both modes.
- 🟢 `effect_fade_inout = 3000|20000` — Rise only. Smoke fade-in and fade-out in milliseconds (format `in|out`). Default: `3000|20000`; in 0 = immediate appearance, out 0 = abrupt stop.
- 🟢 `effect_count = 10~30` — Rise only. Concurrent puffs for radius 50, scaled with decal size and capped at 50. Single value or `min~max`; 0 = no smoke. Default: `10~30`.
- 🟢 `effect_size = 35~50` — Rise only. Initial puff width as a percentage of decal radius (the model is normalised by the engine, whatever the 3DS units); single value or `min~max`. Range: 0.5-200; default: `35~50`. Use `4~7` for tiny fragments (Speck.3ds).
- 🟢 `effect_growth = 3.3` — Rise only. Final puff size divided by initial size. Range: 1-10; default: 3.3.
- 🟢 `effect_rise_speed = 25` — Rise only. Rise as a percentage of radius per second. Range: 0-200; default: 25.
- 🟢 `effect_puff_time = 4000~7500` — Rise only. Individual puff lifetime in milliseconds; single value or `min~max`. Range: 200-60000; default: `4000~7500`.
- 🟢 `effect_drift = 35` — Rise only. Sideways drift as a percentage of rise. Range: 0-300; default: 35.
- 🟢 `effect_spread = 35` — Initial emission area as a percentage of radius. Range: 0-100; default: 35. Also used by ground_pulse.
- 🟢 `effect_intensity = 120` — Rise only. Opacity percentage. Range: 0-300; default: 120.
- 🟢 `effect_tint = 70|70|70|150` — Effect RGBA tint. Default: `70|70|70|150`. Also used by ground_pulse.
- 🟢 `effect_chance = 100` — Probability that a decal emits the effect, in percent; the roll is fixed per decal. Range: 0-100; default: 100; 0 = never.
- 🟢 `end` — Ends the profile.

Examples:

```text
new_decal 2
name = mykonian_electric
texture = Graphics/GroundDecals/Mykonian_Electric.png
duration = permanent
effect_mode = ground_pulse
effect_vp = 2
effect_pulse_interval = 700~1500
effect_pulse_time = 180
effect_scale = 0.08
effect_active_time = 7000~11000
effect_spread = 30
effect_tint = 255|255|255|230
end

new_decal 4
name = mgun_hit
texture = Graphics/GroundDecals/Impact.png
random_rotation = 1
edge_fade = 5~10
duration = 60000
fade_inout = 0|2000
end
```

## Startup and Game Config (Startup.cfg)

OpenNeoUA uses .cfg files as the modern script/Game Config layout while retaining the original .scr entrypoints only where vanilla levels or data reference them.

- 🟢 `Data/Scripts/Startup.cfg` — Canonical OpenNeoUA script entrypoint, preferred by the engine; loads Buffs, Debuffs, Ground_Decals, Fields, Atmospheric_Effects, SuperItems, Abilities, Weapons, Buildings, Bruch and Vehicles. Absent = the real vanilla Data/Scripts/Startup.scr. The in-game Database also reads every other `.scr`/`.cfg` under Data, later definitions winning: other loose scripts, then a vanilla Startup.scr include chain if present, then Startup.cfg.
- 🟢 `Data/Scripts/Multiplayer.cfg` — Standard multiplayer Game Config. Loads Startup.cfg and directly contains the definitions/overrides formerly split across Net_bldg.scr, Net_robo.scr and Netrflak.scr.
- 🟢 `Data/Scripts/Multiplayer_Internet.cfg` — Internet multiplayer Game Config. Loads Startup.cfg and directly contains the definitions/overrides formerly split across Net_bldg.scr, Inetrobo.scr and Netrflak.scr.
- 🟢 `include data:scripts/net_ypa.scr` (levels) — Original network manifests included by a level: when the file is absent, `net_ypa` loads Multiplayer.cfg and `inet_ypa` loads Multiplayer_Internet.cfg, whatever the extension.
- 🟢 `include data:scripts/startup2.scr` (levels) — Any other absent original script (startup2, startup, ...) is logged as `missing include ...; skipped` and the level loads with the prototypes already in memory.
- 🟢 `OpenNeoUA` / `OpenNeoUA.exe` (Launcher CLI) — Launches the classic Launcher UI by default. Supports `--play` (starts `bin/OpenNeoUA_Engine` immediately), `--studio` (opens OpenNeoUA Studio with `ONUA_DATA` set), `--data <folder>` (selects and remembers the `Data` folder), `--version` (prints the `VERSION` file), and `--help`.
- 🟢 `bin/OpenNeoUA_Engine` (Startup path flags) — Accepts `--gamedir <folder>` (sets the working directory to the game root) and `--data <folder>` (resolves the parent game root when pointing at `Data/`). When launched directly from `bin/` with no flags, automatically steps up to `..` if `../Data/OpenNeoUA.ini` exists.

## OpenNeoUA.ini

OpenNeoUA.ini is loaded after Nucleus.ini: when a key exists in both files, OpenNeoUA.ini wins. Settings handled by Advanced Graphics Settings are documented under Graphic Profiles.

### Game and debug

**Crash diagnostics** (`game.crash_diagnostics`):

- Each launch creates `Data/Env/Diagnostics/<date_time_pid>/` with SessionInfo.txt, copies of the two INI files, Events.log and LatestState.txt (updated about once per second).
- The event journal holds engine logs, mission transitions, unit creation, deletion and deaths. Events.log and Events.previous.log keep about 16 MiB each; overruns are reported.
- LatestState.txt records the engine phase, level, frame progress, unit count, active unit and prototype, position and memory use.
- On Windows, unhandled exceptions, abort and `std::terminate` write CrashReport.txt and try CrashDump.dmp from a separate process (15-second timeout). A gameplay stall above 2.5 seconds writes `HangReport_*.txt`; `Checkpoint_*.txt` records requested snapshots; SessionEnd.txt marks an orderly shutdown.
- These are observations, not a save or a replay. A forced kill or power loss can prevent a report, logging costs disk space and session folders are never removed automatically. Keep the matching executable for source-line analysis.

- 🟢 `game.building_visual_genesis = yes` — yes = buildings under construction show the vehicles' animated Genesis plasma in the constructor's faction color, keeping the emergence; the set's plain ground is drawn under the plasma (no black void). Terrain and gameplay unchanged; classic and VBO rendering supported. no, absent or invalid = off. Does not toggle the per-building sound, palette or shake.
- 🟢 `game.new.debug = yes` — yes enables the new debug controls F1-F12 (see Debug controls). no or absent keeps normal key behavior.
- 🟢 `game.briefing_text_render = no` — Briefing unit presentation: yes = show text instead of the unit visual; no/0 or absent = render the available VP/BASE/3DS model.
- 🟢 `game.spectator_mode = yes` — Enables spectator mode, starting without a faction and in free camera. The spectator vehicle is read from Data/Scripts/spectator_vehicle.cfg and should define a hidden, invulnerable UFO.
- 🟢 `game.crash_diagnostics = yes` — yes enables persistent crash diagnostics from startup, independent of `game.new.debug` (restart required). no, absent or invalid = off. Each launch creates a session folder under `Data/Env/Diagnostics/`; see the note above.
- 🟢 `game.pause_on_focus_loss = yes` — Pauses single-player gameplay automatically when the game window loses focus or is minimized. `yes` or absent = enabled; `no` lets matches keep running in the background.
- 🟢 `game.special_abilities = no` — Also exposed in the game options. yes enables Host Station Special Abilities in single player; no, absent or invalid = off, no button and no AI casting. Never active in network games.
- 🟢 `game.play_as_other_factions = yes` — Also exposed in the game options. Allows other factions to be selected and played from the briefing screen.

### AI

- 🟢 `game.new_ai = yes` — Improves the AI. Host Stations weigh sector defenders, spread squads over targets, answer nearby threats and finish weak enemy Hosts. Units check lines of fire, seek clear shots, retreat, switch to close attackers, recover flyers, avoid walls and parked allies and spread out at goals. Absent or `no` keeps vanilla AI.
  - In single player, the Host Station routes both new and reassigned ground squads around blocked corners. Each tank or car follows its own turns before rejoining formation. If no route exists from the dock, the squad waits for another order.
  - Near friendly destinations, ground vehicles in single player adjust steering and throttle to pass parked allies and turn back toward the goal. They can abandon a blocked straight maneuver and steer again toward the ordered sector.
- 🟢 `game.ai_robo_player_behavior = yes` — Enables Host Station Flight. The player's Host Station flies to the selected destination like AI Host Stations and can use flux and twist. With `no` it teleports.
- 🟢 `game.ai_target_acquisition_range = 2160` — Maximum automatic target-acquisition distance for AI. 0 = vanilla behavior. Positive values are also applied to the player-side acquisition path. Maximum: 2160.
- 🟢 `game.ai_mgun_fire_alignment = 0.80` — Global forward-alignment requirement for AI MGUN fire. Lower values are more permissive. Default: 0.85.
- 🟢 `game.ai_max_altitude_above_ground = 1800` — Maximum altitude above ground for AI-controlled airborne units. 0, absent or invalid = vanilla behavior.
- 🟢 `game.ai_bomber_extra_altitude = 100` — AI aircraft carrying a bomb or a laser with a downward fire volume (vertical_bomb excluded) try to fly this far above an airborne target or building roof (ground-unit targets are excluded). Maximum 3000; absent, zero or invalid = vanilla.

### Combat and physics

- 🟢 `game.weapon_vs_weapon_collision = yes` — Enables weapon-versus-weapon collisions only: a projectile can hit another hostile or neutral projectile (it does not affect hits on units, buildings or terrain). Projectiles owned by the same faction do not collide with one another. Also exposed in the Options menu.
- 🟢 `game.recoil_kick_time = 0` — Global time in milliseconds for recoil to reach maximum displacement. 0 = immediate kick. Range: 0-5000.
- 🟢 `game.recoil_hold_time = 0` — Global time in milliseconds to remain at maximum recoil before returning. 0 = no hold. Range: 0-5000.
- 🟢 `game.recoil_return_time = 420` — Global time in milliseconds for recoil to return to neutral. Runtime default: 420. Range: 0-5000.
- 🟢 `game.powerstation_energy_multiplier = 2.0` — Multiplies energy recharge and drain at Power Stations, Host Stations and mobile power sources. 1.0 = vanilla behavior. GUN actors (Host Station Robo-Guns, building turrets, flak and radar modules) never regenerate: no sector or mobile power heals them and they never show the Regen icon or particles; enemy drain still applies.
- 🟢 `game.energy_flow_dynamic = yes` — Power stations and mobile generators move HP every frame, not every 1.5 s. Regen/Drain icons and particles show only while HP really rise or fall: stations, generators, plasma, damage over time, damage areas, sprint, kamikaze fire (not hits or shot costs). Engine default no. In multiplayer, other players' units may miss some.
- 🟢 `game.fall_energy = 2%` — Energy removed by real fall/crash damage. With %, uses a percentage of maximum HP; without %, uses a fixed amount. Shield reduces the energy loss. Absent = vanilla damage. In single-player, falling tanks and cars can bounce downhill up to four times before settling. These hops count as one impact.
  - In single-player, a tank or car that keeps bouncing off obstacles or other vehicles without landing is destroyed on the first failed contact at least 15 seconds after the first bounce. Stable ground resets the timer. Free fall alone never starts it. This rule is independent of `game.fall_energy`.
  - AI tanks and cars check support even while waiting. On building surfaces more than 50 units above the sector base, they check their footprint before driving over a drop. Manual driving is unchanged. If a roof disappears or the vehicle is pushed clear of its edge, normal falling physics resume.
- 🟢 `game.push_at_death_mult = 2.0` — Multiplies push and Blast_Push only when the hit kills the target. Range: 0..10; final effective intensity remains capped at 10. Absent or 1.0 = no extra push. Does not increase damage.
- 🟢 `game.gun_fall_tolerance = 5` — Building turrets (flaks, radars, other GUN actors on a building): length of the ray that looks for their support. 0..10, decimals allowed, 5 = vanilla (`height` alone); each step away from 5 adds or removes 60 world units (7 = `height` + 120, 3 = `height` - 120, 0 = -300, 10 = +300); out of range is clamped. Below 5 turrets lose their base more easily; with no length left they always fall. Above 5 later checks reach the measured support (at most `height`) plus the extra, so terrain or a low ruin under a destroyed platform never keeps them up. Absent or invalid = 5. Host Station Robo-Guns and levitating guns are never affected.
- 🟢 `game.mgun_range = 1800` — Range of MGUN hit-scan fire in world units; also the range of `gun_type = mg` flaks. Default 1000; values above 6000 are capped.
- 🟢 `game.unit_enemy_collision_energy = 5%` — Energy removed from enemy units in a collision. With %, uses a percentage of target maximum HP; without %, uses a fixed amount. Shield reduces the energy loss. 0 or absent = no energy removed.
- 🟢 `game.unit_friendly_collision_energy = 1%` — Energy removed from allied units in a collision. With %, uses a percentage of target maximum HP; without %, uses a fixed amount. Shield reduces the energy loss. 0 or absent = no energy removed.

### Deformation and craters

- 🟢 `game.deformation_max_craters = 128` — How many craters and dents (Weapons with `crater_radius` and `crater_depth`) are kept at once. Past the limit the oldest goes and the ground or building there returns to its original shape. 0 disables craters; negative = 128; maximum 2000; `no_limit` = no limit.
- 🟢 `game.deformation_ground_limit = 10` — Maximum terrain displacement: value × 100 world units. Decimal 0..10; 0 stops terrain movement. Missing/invalid retains the old behavior.
- 🟢 `game.deformation_building_limit = 0.4` — Maximum total displacement of buildings and their foundations: 0.4 = 40 world units. Decimal 0..10; 0 stops building movement. Nearby ground joins the foundation limit over 150 units. Graphics and collision share the limit, including overlapping hits and loaded saves. Missing/invalid retains the old behavior.

### Player controls

- 🟢 `game.sprint_energy_cost = 1%` — Continuous Sprint energy cost per second. With %, uses maximum energy; without %, uses a fixed cost. 0 or absent = no cost.
- 🟢 `game.sprint_energy_drain_interval_ms = 1000` — Interval in milliseconds between continuous Sprint drain applications. 0 = continuous/accumulated application.
- 🟢 `game.fixed_tick_tank_ground_pose_mult = 5.5` — Controls how quickly the physical body of tanks and cars aligns to the ground, as seen when driving one. The tilt slows down as it reaches the slope. Lower values are softer; higher values follow the ground more tightly. Range `2.0~30.0`. Defaults to `5.5` if missing or invalid. Restart to apply changes.
- 🟢 `game.tank_visual_slope_response = 5.5` — Controls how quickly tanks and cars tilt to follow slopes in external views. Lower values start the tilt earlier, before the slope, and make it longer and softer; higher values make it later and sharper. Applies when visual suspension is active. Range `2.0~30.0`. Defaults to `5.5` if missing or invalid. Restart to apply changes.
- 🟢 `game.handbrake_power = 1.0` — Handbrake strength multiplier. Affects braking behavior and reduces recoil/spread while the handbrake system is engaged. Runtime default: 1.0.
- 🟢 `game.handbrake_sound = sounds/OpenNeoUA/handbrake.wav` — Sound played when the handbrake is activated.
- 🟢 `game.player_tank_brake_time = 1500` — Time in milliseconds for a player tank to come to a natural stop after releasing acceleration. `<=` 0 or absent = vanilla behavior.
- 🟢 `game.sprint_force_up = 60%` — Maximum force increase during Sprint. With %, a proportion of the unit's original force; without %, a fixed amount.
- 🟢 `game.sprint_pitch_up = 20%` — Maximum engine-pitch increase during Sprint. This value must be written as a percentage.
- 🟢 `game.sprint_ramp_time = 3000` — Ramp-up and ramp-down duration of Sprint in milliseconds.
- 🟢 `game.player_max_altitude_above_ground = 1600` — Maximum altitude above ground for player-controlled airborne units. 1600.0 = vanilla behavior.
- 🟢 `game.player_control_shot_time_bonus = 20%` — Percentage reduction applied by Player Control to a Weapon's `shot_time` when `shot_time_user` is absent. 0 disables it; above 100 clamps; absent or invalid = 20%. Explicit `shot_time_user` overrides it.
- 🟢 `game.player_control_salve_delay_bonus = 20%` — Percentage reduction applied by Player Control to a Weapon's `salve_delay`. 0 disables it; above 100 clamps; absent or invalid = 20%.

### Host Station

- 🟢 `game.robo_building_collision_energy = 5%` — Energy removed from each building the Host Station destroys in a collision. With %, uses a percentage of maximum HP; without %, uses a fixed amount. Shield reduces the energy loss. 0 or absent = no energy removed.
- 🟢 `game.robo_mobile_move_energy_cost_multiplier = 1.0` — Multiplier for the mobile Host Station movement battery cost. Absent/invalid = 1.0.
- 🟢 `game.robo_mobile_main_energy_cost_multiplier = 0.33` — Multiplier for the mobile Host Station main-energy battery cost. Absent/invalid = 0.33.
- 🟢 `game.robo_mobile_build_energy_cost_multiplier = 0.33` — Multiplier for the mobile Host Station build/life battery cost. Absent/invalid = 0.33.
- 🟢 `game.robo_death_time_scale = 0.3` — Time scale applied when a Host Station is destroyed. 1.0 (runtime default) disables the slow motion; suggested range 0.05-1.0. Also exposed as a toggle in the Options menu (which preserves custom INI values when enabled).
- 🟢 `game.robo_death_time_scale_duration = 2000` — Duration in milliseconds of the Host Station destruction slow-motion effect. 0 or absent = disabled. Also exposed as a toggle in the Options menu.
- 🟢 `game.robo_death_time_scale_max_distance = 0` — Maximum XZ distance from the player at which a Host Station death can trigger slow motion. 0 = unlimited distance.

### GEM popup

- 🟢 `game.gem_unlock_duration = 2000` — GEM popup duration in milliseconds. Default: 10000 (vanilla). 0 = hide the popup. Does not slow game time.
- 🟢 `game.gem_unlock_sound` — Optional sound played when a GEM is unlocked. Set a licensed sound path starting with Data/. Empty = no sound (as in the original game).
- 🟢 `game.gem_unlock_popup_y = -0.04` — Vertical anchor of the GEM popup: -1 = top edge, 0 = screen center, 1 = bottom edge (the vehicle panel extends above and below this point). Default: -0.5 = original game position; -0.04 = almost centered. Invalid values keep the default.

### Plasma

- 🟢 `game.plasma_currency_enable = yes` — Enables the global Plasma reserve in single-player and the Workshop for owned units, Host Stations, guns and buildings. Upgrades apply when the player's units and buildings are created. Alternate-faction missions use the level's roster and Host Station. Always off in network games and alternate-faction missions. Absent or no = disabled and vanilla behavior.
- 🟢 `game.workshop_upgrade_cost_multiplier = 1.0` — Global multiplier for automatically priced upgrades. Price is `round(base production cost × unupgraded Score × multiplier)`. Explicit script prices take precedence. Zero is accepted. Missing, negative or invalid values use 1.0.
- 🟢 `game.plasma_currency_gain = 0.1%` — Plasma added to the global reserve when collected. With %, grants a fraction of the collected Plasma; without %, adds a fixed amount.
- 🟢 `game.ai_plasma_recovery = no` — Allows friendly AI units in single-player to recover energy by collecting death plasma, independent of `game.plasma_currency_enable`. Absent or no = vanilla behavior (only the player-controlled unit heals from plasma).
- 🟢 `game.plasma_death_duration_mult = 10` — Multiplies how long Plasma dropped by dead units remains in single-player. 1.0/absent/0/negative/invalid = vanilla duration. Netgame always uses vanilla behavior.
- 🟢 `game.plasma_death_magnet_radius = 900` — 3D attraction radius. The nearest eligible collector wins, including physical pickup. The controlled unit can heal; player-owned AI collects enemy residue only for currency, even at full health. Friendly residue heals only the wounded controlled unit and never awards currency. Single-player only; 0/absent/invalid disables attraction.
- 🟢 `game.plasma_death_magnet_speed = 600` — Speed at which dropped Plasma moves toward its nearest eligible collector. Applies to the player-controlled unit and friendly AI units. 0/absent/invalid = disabled; also requires a positive magnet radius.
- 🟢 `game.plasma_snd_pickup_sample = sounds/pickup.wav` — Sound played by the unit that collects Plasma, including the player.
- 🟢 `game.plasma_snd_pickup_volume = 90` — Plasma pickup sound volume.
- 🟢 `game.plasma_snd_pickup_pitch = 0` — Plasma pickup sound pitch.

### Audio and effect falloff

- 🟢 `game.smart_effect_falloff = yes` — Smooth power-based distance fade for sounds, palette flashes and camera shakes: stronger effects (`volume`, `mag0`/`mag1`) reach farther and fade to 0 without hard cutoffs. Looping sounds count as volume 250 at most (one-shot sounds are not capped). Camera shakes also honour `shk_*_mute`, as in vanilla: a higher value shortens the reach of that shake; palette flashes and sounds have no mute. `no` or absent = legacy vanilla attenuation (`shk_*_mute`, 2400/6000 cutoffs).
- 🟢 `game.smart_falloff_scale = 1.0` — Global reach multiplier for `game.smart_effect_falloff`. Range 0.1-10; `2.0` doubles all effect distances, `0.5` halves them. Missing or invalid = 1.

### Graphics

> **Graphics chip.** The game draws through SDL_GPU on Vulkan: it needs a graphics driver with Vulkan support, otherwise it shows an error and closes. On a computer with two graphics chips it picks the dedicated card by itself, so no setting is needed. `Data/Env/ypa_log.txt` names the chip in use ("Graphics chip in use") and warns when it is a built-in one, which can cost most of the frame rate. On Windows the card can also be chosen for OpenNeoUA.exe in Settings `>` System `>` Display `>` Graphics; on Linux start the game with `prime-run` (NVIDIA) or `DRI_PRIME=1` (AMD or Intel).

- 🟢 `game.black_sect_units_tint = 140|140|140|255` — Black Sect unit tint in `R|G|B|A` format. Each component ranges from 0 to 255. An alpha below 255 makes the units translucent; they are drawn after the opaque world. If missing or invalid, `140|140|140|255` is used.
- 🟢 `gfx.blending = 1` — Graphics blending mode: 0 = default, 1 = additive, 2 = sharp.
- 🟢 `gfx.vsync = 2` — Vertical synchronization: 0 = off (frames shown at once, tearing possible), 1 = on, 2 = low latency without tearing (mailbox) where the display allows it, otherwise 1. Missing or invalid = 1.
- 🟢 `gfx.color_effects = 1` — Draws the 3D scene into its own image and finishes it with `res/clreff.ps` (palette flashes, visual filter). 0 = drawn straight to the window, no post-processing effects. If the shader cannot be built, 0 is used.
- 🟢 `gfx.maxfps = 60` — FPS limit. Safe default: 60. The FPS/Hz menu can expose values up to 240. A lower cap applies by itself while nobody is watching: 30 FPS with the window unfocused or on the pause screen, 10 FPS with it minimized or covered (30 in network games). Game speed does not change.
- 🟢 `gfx.windowed = yes` — Runs the entire game (menus, briefing and gameplay) in windowed mode. no, absent or invalid = uses the player profile setting. Also synchronized with the launcher and in-game Options menu.
- 🟢 `gfx.ground_decal_limit = 256` — Maximum number of active Ground Decals. 0 disables them; negative/invalid = 256; values above 10000 are clamped to 10000; `no_limit` = no limit.
- 🟢 `gfx.ground_decal_effect_limit = 256` — Maximum number of simultaneous decal effects (the `effect_*` profile keys); the oldest stops first. 0 disables them. The effective maximum never exceeds `gfx.ground_decal_limit`, also when either key uses `no_limit`. Default 256.
- 🟢 `gfx.ground_decal_effect_draw_limit = 96` — Maximum number of decal effects drawn in one frame, nearest to the camera first; the farthest fade out. None is removed: they come back when the camera gets close. Unit and building `particle_fx` are not counted. 0 draws none; `no_limit` or missing draws all. Default `no_limit`.
- 🟢 `gfx.sky_render = yes` — Enables or disables sky rendering. yes = enabled, no = disabled.
- 🟢 `gfx.horizon_fog_enable = yes` — Enables transparent horizon fog independently from horizon darkening.
- 🟢 `gfx.horizon_fog_color = 150|155|160` — Transparent horizon-fog color in `R|G|B` format. `150|155|160` is a light gray.
- 🟢 `gfx.horizon_dark_enable = yes` — Enables horizon darkening independently from transparent fog.
- 🟢 `gfx.horizon_dark_color = 0|0|0` — Horizon-darkening color in `R|G|B` format. `0|0|0` is pure black.
- 🟢 `gfx.vhs_filter_shader = res/ua_cinematic_1998_vhs.ps` — Post shader of the VHS filter. Missing or not compiling = filter disabled (the error is in `Data/Env/ypa_log.txt`).

Post shaders (`res/clreff.ps`, `res/atmosphere.ps`, `res/original_video.ps` and the VHS one) are GLSL 450 fragment shaders, compiled to SPIR-V at startup:
- The file holds only its functions and `main()`, which writes `fragColor`.
- The engine adds in front: the samplers `uTexture` (image being processed) and `uAux` (filter ramp, or the VHS image), the `PostParams` block (`normclr`, `invclr`, `filterStrength`, `vhsStrength`, `screenSize`, `randval`, `millisecs`, `atmosphere*`), the input `texCoords` (0,0 = bottom-left) and `sampleScreen(image, uv)` to read a screen image at a `texCoords` position.
- A leading `#version` line is ignored; OpenGL-only shaders (`gl_FragColor`, `varying`, `uniform` outside the block) do not compile.
- 🟢 `gfx.atmosphere_fx = yes` — Enables the world Atmosphere pass. no = vanilla rendering; missing shader = vanilla fallback.

### Regen and Drain effects

Regen and Drain feedback can use external VP/BASE/3DS visuals; without one, OpenNeoUA falls back to procedural + and - symbols. Either way each spawn is an independent, short-lived world-space mark: it rises away from its spawn point and fades in/out, and does not follow or rotate with the unit afterward. These effects are presentation only: gameplay comes from the Regen and Drain systems of the unit. They are not spawned on the unit you drive while you look through it (first-person or cockpit camera), where they would sit in front of the lens; other units and other views show them normally.

- 🟢 `gfx.regen_fx_vp = 0` — Legacy VP for the Regen effect; final fallback before the procedural + symbol.
- 🟢 `gfx.regen_fx_base = Data/Models/Base/FX/REGEN.BASE` — BASE family for the Regen effect, relative to Data; automatically falls back to gfx.regen_fx_vp.
- 🟢 `gfx.regen_fx_3ds = Data/Models/3ds/FX/regen.3ds` — 3DS model for the Regen effect, relative to Data; takes priority over BASE and VP.
- 🟢 `gfx.regen_fx_scale = 1.0` — Uniform scale of the Regen effect: the VP/BASE/3DS visual, or the generated + symbol (30 units at 1.0, max 500). `<=` 0 or invalid = 1.0.
- 🟢 `gfx.regen_fx_spin_xyz = 0|0|0` — `X|Y|Z` spin intensity for the Regen VP/BASE/3DS visual: 0-10, decimals allowed; 0 = no spin. Format: `x|y|z`.
- 🟢 `gfx.regen_fx_tint = 80|255|120|230` — RGBA tint of the Regen effect, applied to VP/BASE/3DS or to the procedural + symbol.
- 🟢 `gfx.regen_fx_duration = 1000` — Lifetime in milliseconds of each Regen visual effect.
- 🟢 `gfx.regen_fx_interval = 300~600` — Random interval range in milliseconds between Regen-effect spawns. A single value gives a fixed interval.
- 🟢 `gfx.regen_fx_count = 2~4` — Random number of Regen effects created per trigger. A single value gives a fixed count. Runtime maximum: 32.
- 🟢 `gfx.regen_fx_random_max_offset = 80%` — Maximum random offset from the unit center: % of the unit silhouette (see `damaged_fx_random_max_offset`) or, without %, a fixed distance.
- 🟢 `gfx.regen_symbol_thickness = 5` — Bar thickness of the generated + symbols at scale 1.0 (multiplied by gfx.regen_fx_scale, never above the symbol size), used only when none of gfx.regen_fx_3ds, gfx.regen_fx_base or gfx.regen_fx_vp is set.
- 🟢 `gfx.regen_symbol_rise_speed = 100` — Upward movement speed of the Regen effect: the generated + symbol, or a configured gfx.regen_fx_3ds/base/vp. 0 = does not rise.
- 🟢 `gfx.regen_symbol_fade_inout = 150|300` — Fade-in and fade-out durations in milliseconds for the Regen effect: the generated + symbol, or a configured gfx.regen_fx_3ds/base/vp (format `in|out`). 0 = immediate appearance/disappearance.
- 🟢 `gfx.drain_fx_vp = 0` — Legacy VP for the Drain effect; final fallback before the procedural - symbol.
- 🟢 `gfx.drain_fx_base = Data/Models/Base/FX/DRAIN.BASE` — BASE family for the Drain effect, relative to Data; automatically falls back to gfx.drain_fx_vp.
- 🟢 `gfx.drain_fx_3ds = Data/Models/3ds/FX/drain.3ds` — 3DS model for the Drain effect, relative to Data; takes priority over BASE and VP.
- 🟢 `gfx.drain_fx_scale = 1.0` — Uniform scale of the Drain effect: the VP/BASE/3DS visual, or the generated - symbol (30 units at 1.0, max 500). `<=` 0 or invalid = 1.0.
- 🟢 `gfx.drain_fx_spin_xyz = 0|0|0` — `X|Y|Z` spin intensity for the Drain VP/BASE/3DS visual: 0-10, decimals allowed; 0 = no spin. Format: `x|y|z`.
- 🟢 `gfx.drain_fx_tint = 255|80|80|230` — RGBA tint of the Drain effect, applied to VP/BASE/3DS or to the procedural - symbol.
- 🟢 `gfx.drain_fx_duration = 1000` — Lifetime in milliseconds of each Drain visual effect.
- 🟢 `gfx.drain_fx_interval = 300~600` — Random interval range in milliseconds between Drain-effect spawns. A single value gives a fixed interval.
- 🟢 `gfx.drain_fx_count = 2~4` — Random number of Drain effects created per trigger. A single value gives a fixed count. Runtime maximum: 32.
- 🟢 `gfx.drain_fx_random_max_offset = 80%` — Maximum random offset from the unit center: % of the unit silhouette (see `damaged_fx_random_max_offset`) or, without %, a fixed distance.
- 🟢 `gfx.drain_symbol_thickness = 5` — Bar thickness of the generated - symbols at scale 1.0 (multiplied by gfx.drain_fx_scale, never above the symbol size), used only when none of gfx.drain_fx_3ds, gfx.drain_fx_base or gfx.drain_fx_vp is set.
- 🟢 `gfx.drain_symbol_rise_speed = 100` — Upward movement speed of the Drain effect: the generated - symbol, or a configured gfx.drain_fx_3ds/base/vp. 0 = does not rise.
- 🟢 `gfx.drain_symbol_fade_inout = 150|300` — Fade-in and fade-out durations in milliseconds for the Drain effect: the generated - symbol, or a configured gfx.drain_fx_3ds/base/vp (format `in|out`). 0 = immediate appearance/disappearance.

### World HP and shield bars

- 🟢 `gfx.world_new_hp_bar_enable = no` — yes enables the configurable mesh-based world HP bar.
- 🟢 `gfx.world_new_hp_bar_full_tint = 0|217|81|255` — RGBA tint and opacity of the full-health portion of the bar.
- 🟢 `gfx.world_new_hp_bar_low_tint = 255|0|0|255` — RGBA tint toward which the HP bar gradually shifts as the vehicle takes damage.
- 🟢 `gfx.world_new_hp_bar_empty_tint = 255|0|0|0` — RGBA tint and opacity of the empty portion of the HP bar.
- 🟢 `gfx.world_new_shield_bar_enable = no` — yes enables the world shield bar drawn under the unit HP bar (thinner and shorter than it). While active it replaces the classic world shield row; the cockpit shield display is not affected.
- 🟢 `gfx.world_new_shield_bar_tint = 0|137|170|255` — RGBA tint and opacity of the shield bar fill. Defaults to the same teal as the cockpit shield squares. The missing portion is drawn as a semi-transparent track of the same color.
- 🟢 `gfx.world_new_cooldown_bar_enable = no` — Set to yes to show a cooldown bar above the energy bar for visible active spawners and mortars of any faction. With no or when omitted, mortars keep their classic bar.
- 🟢 `gfx.world_new_cooldown_bar_tint = 255|255|255|255` — Cooldown bar tint and opacity in `R|G|B|A` (0–255). The track uses the same tint at reduced opacity. Missing or invalid values use white.

### User interface

- 🟢 `ui.menu_font = Xolonium_Regular` — Selects the in-game UI font. Long names and labels in fixed-width cells, including the HUD and Genesis list, use smaller glyphs to fit. Exceptionally narrow cells can also downscale the rendered text.
- 🟢 `ui.retro_interface = yes` — Enables the rougher retro-style interface presentation.
- 🟢 `ui.retro_cursors = yes` — yes = the alpha/beta cursor set, no = the release set (default, vanilla). The Windows executable uses embedded cursors when built with local cursor sources; loose Data/Res/Retro or Data/Res files remain valid fallbacks. Also the Retro Cursors checkbox of the Options menu, which saves this key.
- 🟢 `ui.status_icon_blink_count = 3` — Number of complete on/off blink cycles when a status icon appears or disappears. Third-person transitions follow the unit's status independently of hover. 0 = immediate change; runtime range 0..10. Plasma popup behavior is handled separately. With `game.energy_flow_dynamic`, Regen/Drain keep blinking while active.
- 🟢 Faction graphics — The map toolbar (`Graphics/Map/Buttons`), the Squad compact button (`Graphics/Squad/Buttons`), Special Ability buttons (`Graphics/Abilities`) and the plasma popup (`Graphics/Plasma`) load `<faction>_<name>` files, with `<faction>` = `neutral`, `resistance`, `sulgogar`, `mykonian`, `taerkasten`, `blacksect`, `ghor` or `drones` (owner 0-7), e.g. `ghor_zoom_in_active.svg`. Missing file = that element keeps its default look.
- 🟢 `ui.wireframe_tints_owner_<0..7> = 50|150|255|255` — RGBA tint of the in-game wireframe silhouettes (vehicle, projectile, MGUN) in the info panel, per owner 0-7. 0 or absent = original colors. Reticles, lock markers, visor overlays, text and notifications are not tinted. `ui.wireframe_tints_owner_01` equals `ui.wireframe_tints_owner_1`.
- 🟢 `ui.status_icon_regen = Graphics/StatusIcons/OpenNeoUA/regen.svg` — Data-relative Regen icon path. Empty/invalid = disables only this icon.
- 🟢 `ui.status_icon_drain = Graphics/StatusIcons/OpenNeoUA/drain.svg` — Data-relative Drain icon path. Empty/invalid = disables only this icon.
- 🟢 `ui.energy_flow_levels = 1|3` — With `game.energy_flow_dynamic`: medium|strong thresholds, % of max HP per second (slow starts at 0.1). Icon blink phase 0.4 s slow, 0.2 s medium, 0.1 s strong; particles half as often when slow, twice when strong. `ui.status_icon_blink_count = 0` keeps the icon fixed. Missing or invalid = 1|3.
- 🟢 `ui.status_icon_damaged = Graphics/StatusIcons/OpenNeoUA/damaged.svg` — Data-relative damaged-state icon path. Empty/invalid = disables only this icon.
- 🟢 `ui.status_icon_sprint = Graphics/StatusIcons/OpenNeoUA/sprint.svg` — Data-relative Sprint icon path. Empty/invalid = disables only this icon.
- 🟢 `ui.status_icon_handbrake = Graphics/StatusIcons/OpenNeoUA/handbrake.svg` — Data-relative Handbrake icon path. Empty/invalid = disables only this icon.
- 🟢 `ui.map_marker_icon = Data/Graphics/Map/Markers/map_marker.svg` — SVG or PNG of a placed map marker, drawn in the owner's faction colour. Same path rules as `marker_path`. Empty/missing/invalid = the marker is not drawn.
- 🟢 `ui.attack_order_icon = Data/Graphics/Actions/AttackOrder/attack_order.svg` — SVG or PNG of the attack order marker on enemy targets, drawn in the owner's faction colour. Paths starting with `Data/` or `Graphics/` are used as written. Empty/missing/invalid = not drawn.
- 🟢 `ui.move_order_icon = Data/Graphics/Actions/MoveOrder/move_order.svg` — SVG or PNG of the move order feedback, drawn in the owner's faction colour. Paths starting with `Data/` or `Graphics/` are used as written. Empty/missing/invalid = not drawn.
- 🟢 `ui.robo_move_order_icon = Data/Graphics/Actions/MoveOrder/robo_move_order.svg` — SVG or PNG of the Host Station relocation marker, drawn in the owner's faction colour. Paths starting with `Data/` or `Graphics/` are used as written. Empty/missing/invalid = not drawn.
- 🟢 `ui.map_marker_sound = sounds/alarm.wav` — Sound played once after a map marker is created successfully. Empty/unloadable = no sound.
- 🟢 `ui.faction_marker_border = Data/Graphics/Map/Markers/brackets.svg` — Faction-coloured frame drawn over every artillery and Special Ability area marker, on the map, radar and 3D world. Paths work like `marker_path`: SVG or PNG, full path or short (`hex.svg`, resolved in `Data/Graphics/Map/Markers`). Shipped shapes: `brackets`, `circle`, `dashed`, `hex`. Empty/missing/invalid = no frame.
- 🟢 `ui.workshop_upgrade_sound = sounds/OpenNeoUA/upgrade.wav` — Data-relative WAV played once after a Workshop upgrade succeeds. Empty/absent/unloadable = no sound.
- 🟢 `ui.workshop_equip_sound = sounds/OpenNeoUA/upgrade.wav` — Data-relative WAV played once after a Host Station is equipped in the Workshop. Empty/absent = `ui.workshop_upgrade_sound`; unloadable = no sound.
- 🟢 `ui.workshop_purchase_sound = sounds/OpenNeoUA/purchase.wav` — Data-relative WAV played once after a Workshop purchase succeeds. Empty/absent/unloadable = no sound.
- 🟢 `ui.genesis_list_x = 0` — X position of the Genesis/Creation list. 0 = attached to the left edge; absent/invalid = legacy position.
- 🟢 `ui.genesis_list_width = 180` — Width of the Genesis/Creation list. Absent/invalid/`<= 0` = legacy width.
- 🟢 `ui.genesis_list_height = 220` — Height of the Genesis/Creation list. Absent/invalid/`<= 0` = legacy height.
- 🟢 `ui.genesis_list_opacity = 220` — Genesis/Creation list background opacity and fallback for the ability list, VS info, ability description and buff/debuff tooltip panel opacities. 0 = fully transparent, 255 = fully opaque. Icons, text and numbers are unaffected. Absent/invalid = 220.
- 🟢 `ui.list_order = energy` — Order of both the Genesis/Creation list and the Special Ability list: classic = vanilla type groups then final cost; energy = final Energy cost only (a Mimic uses the minimum of its `mimic_energy_cost` range; equal costs keep ID order, so the list never shifts after a build); alpha = display name alphabetical (equal names keep ID order). Options menu Classic/Energy/Alphabetical saves it in OpenNeoUA.ini. price is not supported; Special Abilities: classic = script order (ID), energy = energy cost, alpha = display name. missing/unknown = classic.
- 🟢 `ui.ability_list_x = 0` — X position of the Special Ability list. Absent/invalid/`< 0` = `ui.genesis_list_x`.
- 🟢 `ui.ability_list_width = 180` — Width of the Special Ability list, minimum 60. Absent/invalid/`<= 0` = `ui.genesis_list_width`.
- 🟢 `ui.ability_list_height = 220` — Maximum height of the Special Ability list in pixels. Absent/invalid/`<= 0` = `ui.genesis_list_height`.
- 🟢 `ui.ability_list_opacity = 220` — Special Ability list background opacity. 0 = fully transparent, 255 = fully opaque. Absent/invalid/out of range = `ui.genesis_list_opacity`.
- 🟢 `ui.ability_description_opacity = 220` — Ability description panel background opacity. Absent/invalid/out of range = `ui.genesis_list_opacity`.
- 🟢 `ui.genesis_vs_info_opacity = 220` — Genesis VS info panel background opacity. 0 = fully transparent, 255 = fully opaque. Absent/invalid/out of range = 220 (does not follow `ui.genesis_list_opacity`).
- 🟢 `ui.map_opacity = 70` — Map background opacity. 0 = fully transparent, 255 = fully opaque. The top bar, icons, grid and markers are unaffected. Absent/invalid = 70.
- 🟢 `ui.squadron_manager_opacity = 180` — Squadron Manager background opacity. 0 = fully transparent, 255 = fully opaque. The top bar, icons, text and numbers are unaffected. Absent/invalid = 180.
- 🟢 `ui.weapon_name = no` — Shows the full Weapon name in the vehicle Wireless interface, scaling long names to fit. `yes`/`1` = visible. `no`/`0` or absent = hidden.

## Nucleus.ini

Base configuration file of the engine. OpenNeoUA.ini is loaded after it and wins on conflicts. The `input.slider`, `input.button` and `input.hotkey` keys work exactly as in USER.TXT.

### Graphics

- 🔵 `gfx.dither = on` — Texture dithering.
- 🔵 `gfx.filter = on` — Linear texture filtering (smooth).
- 🔵🟢 `gfx.antialias = on` — FXAA over the finished 3D world image: smooths the stair steps of polygon edges, the 2D interface stays sharp. The Advanced Graphics Settings checkbox saves it here. Missing = off.
- 🔵 `gfx.zbuf_when_tracy = no` — Also use the depth buffer for transparent objects.
- 🔵 `gfx.colorkey = no` — Color-key transparency for textures.
- 🔵 `gfx.movie_player = yes` — yes plays the movies. no skips them.
- 🔵 `gfx.disable_lowres = no` — yes hides the low resolutions.
- 🔵 `gfx.export_window_mode = no` — Window-mode export option.
- 🔵 `gfx.solidfont = off` — off draws text with soft edges; on uses a solid font.
- 🔵 `gfx.custommodes = 1920x1080,2560x1440` — Extra resolutions to add to the list, separated by commas.
- 🔵 `gfx.palette = standard.pal` — Color palette loaded at startup.

### Drivers and leftovers of the original engine

- 🔵 `input.timer = wintimer` — Name of the timer driver. Keep the original value.
- 🔵 `input.wimp = winp` — Name of the windowing / mouse driver. Keep the original value.
- 🔵 `input.keyboard = winp` — Name of the keyboard driver. Keep the original value.

### Audio

- 🔵🟢 `audio.channels = 128` — Number of sound channels mixed together (1 to 256; clamped if the OpenAL driver provides fewer sources).
- 🔵 `audio.volume = 127` — Initial master volume (0 to 127).
- 🔵 `audio.num_palfx = 4` — Maximum number of palette flash effects active together, 8 at most.
- 🔵 `audio.rev_stereo = no` — yes swaps the left and right stereo channels.

### Network and multiplayer

- 🔵 `net.versioncheck = on` — on requires network players to run the same version.
- 🔵 `net.waitstart = 150000` — Multiplayer: maximum wait in milliseconds before the match starts.
- 🔵 `net.kickoff = 20000` — Multiplayer: milliseconds of silence after which a player is kicked.
- 🔵 `netgame.exclusivegem = on` — Multiplayer: when a player takes a gem, the upgrade is broadcast to everyone.
- 🔵 `net.gmode = 0` — Delivery mode for guaranteed network messages.
- 🔵 `game.debug = off` — on writes network debug information to the log.

### Game and menu

- 🔵🟢 `game.timeline = 600000` — Host AI time scale in game ticks (1024 per second). Default 600000. With `game.new_ai`, the repeat delay is `timeline * (100 - budget) / 100`, rounded down. Zero or negative values give no repeat delay. After an order that found no unit, the Host retries within 10000 ticks. Support uses one sixth of the time scale.
- 🔵 `menu.windowed = off` — on opens the menu in a window.

### Palette (color effects)

Palette slots are reusable color-effect channels. Original slots retain their vanilla behavior; OpenNeoUA additionally allows custom RGB slots to be defined in Nucleus.ini and referenced by vehicle/Weapon PAL events.

Classic slots:

- 🟢 `gfx.color_eff_pwr[1] = 100` — Red
- 🟢 `gfx.color_eff_pwr[2] = 100` — Blue
- 🟢 `gfx.color_eff_pwr[3] = 100` — Green
- 🟢 `gfx.color_eff_pwr[4] = 100` — Inverse
- 🟢 `gfx.color_eff_pwr[5] = 100` — Inverse Dark
- 🟢 `gfx.color_eff_pwr[6] = 100` — Black & White
- 🟢 `gfx.color_eff_pwr[7] = 100` — Inverse Turquoise

Custom slots:

- 🟢 `gfx.color_eff[9] = 255|102|7` — Defines a custom palette slot (8..16) with `R|G|B` parts 0-255; PAL parameters reference it through `pal_*_slot`. Can also be declared in OpenNeoUA.ini. Vanilla slots are unchanged. Example: `gfx.color_eff[9] = 255|102|7` is orange.

Palette balance rules for the events explode, airexplode, goingdown, launch, hit and normal of Vehicles and Weapons (applied to every script entry that defines them; cluster, beam, build, genesis, detonate and wave events are not covered). The screen is the scene times the sum of (magnitude x slot colour) plus the normal image weighted by 1 minus the total magnitude, so effects active together add up (up to `audio.num_palfx`, 8 at most) and a total above 1 hides the normal image.

- Range: `mag0` and `mag1` are 0 (effect off) or go from 0.5 to 5.0 in steps of 0.5 (0.2 or 0.75 are not allowed). Most effects fade to 0, so the battlefield does not light up like a Christmas tree. `time` goes from 250 to 700 ms; only host station explosions (1500) and the 20 Tons Taerbomb (1000) are longer.
- One colour per faction, for vehicle and weapon events alike: Resistance slot 11 (light blue), Ghor slot 1 (red), Taerkasten slot 8 (yellow), Mykonians slot 2 (blue), Sulgogar slot 16 (green), Black Sect flak vehicles slot 5. Classic inverse slots (4, 5, 6, 7) are not used for faction units, except the Black Sect one.
- Vehicle explode / airexplode peak (`mag0`) grows with the vehicle's `energy`: up to 6500 = 1.0, 10000 = 1.5, 15000 = 2.0, 22000 = 2.5, 30000 = 3.0, 45000 = 3.5, more = 4.0. A `vwr_radius` of 60 or more adds 0.5 (maximum 4.5). Host stations explode at 5.0. `mag1` is 0. `time` = 300 + (peak - 1) x 100 ms; airexplode lasts 50 ms more (maximum 700).
- Vehicle goingdown: 0 (off) for explosion peaks up to 2.0, 0.5 up to 3.5, 1.0 above; it ends at 0 and lasts as long as the explode event.
- Weapon hit peak: score s = sqrt(energy / 2000) x min(1, shot_time / 600)^0.7, then `mag0` = 0.55 x s rounded down to 0.5 (maximum 5.0; under 0.5 it becomes 0). Weapons with `shot_time` of 300 ms or less have no hit flash (0). `mag1` is 0. `time` = 250 + (peak - 0.5) x 100 ms (250 when the peak is 0). Weapons 17, 36, 38 and 39 (kamikaze and very large weapons) use the maximum 5.0.
- Weapon launch follows the hit peak: 0 (off) under 2.0, 0.5 from 2.0, 1.0 from 3.5, 1.5 at 5.0; it ends at 0 and lasts 250 ms (300 ms from 1.0). Weapon normal (glow in flight) is 0 under 1.5, 0.5 from 1.5, 1.0 from 4.0, so only strong projectiles tint the screen, lightly. Host station normal effects (Mykonian ramp) are kept.

## World.ini

### General settings (begin_misc)

- 🔵 `begin_misc` — Opens the general settings block of World.ini. Closed by end.
- 🔵 `one_game_res = no` — yes makes the menu and the game use the same resolution.
- 🔵 `shell_default_res = 640_480` — Default resolution of the menu shell. For high resolutions also change size_x and size_y in begin_bg.
- 🔵 `game_default_res = 640_480` — Default resolution of the game.
- 🔵 `max_impulse = 10000` — Upper limit of the impulse (push) that an explosion can give to a unit.
- 🔵 `beam_energy_start = 500` — Beam energy capacity at the start of a level.
- 🔵 `beam_energy_add = 50` — Beam energy capacity gained when the player destroys an enemy Host Station.
- 🔵 `unit_limit = 800` — Default unit limit for every level; a level can override it.
- 🔵 `unit_limit_type = 1` — Limit type: 0 hard block, 1 power-station penalty, 2 more expensive units.
- 🔵 `unit_limit_arg = 5` — Extra argument of the limit.
- 🔵 `easy_cheat_keys = 0` — 1 lets the cheat keys (keypad `*` and `/`) work without holding the right mouse button.
- 🔵 `multi_building = yes` — yes allows several buildings in the same sector.
- 🔵 `hidden_fractions = 0` — Factions hidden by default, as a bit mask.

### Interface colors (begin_colors)

- 🔵 `begin_colors` — Opens the interface color block. Every color is four numbers R_G_B_A (alpha is the intensity). Closed by end.
- 🔵 `owner_0 = 000_000_000_6` — Color of faction 0 (nobody).
- 🔵 `owner_1 = 000_110_194_15` — Color of faction 1 (Resistance).
- 🔵 `owner_2 = 000_179_066_37` — Color of faction 2 (Sulgogar).
- 🔵 `owner_3 = 232_232_232_207` — Color of faction 3 (Mykonian).
- 🔵 `owner_4 = 255_171_028_11` — Color of faction 4 (Taerkasten).
- 🔵 `owner_5 = 073_073_073_5` — Color of faction 5 (Black Sect).
- 🔵 `owner_6 = 255_000_000_10` — Color of faction 6 (Ghor).
- 🔵 `owner_7 = 000_000_000_0` — Color of faction 7 (undefined).
- 🔵 `map_direction = 255_255_255_1` — Map: color of the direction arrow.
- 🔵 `map_primtarget = 255_171_0_11` — Map: color of the primary target.
- 🔵 `map_sectarget = 255_000_000_10` — Map: color of the secondary target.
- 🔵 `map_commander = 000_167_200_15` — Map: color of the commander marker.
- 🔵 `map_dragbox = 000_150_250_15` — Map: color of the drag selection box.
- 🔵 `map_viewer = 255_255_255_1` — Map: color of the viewer cone.
- 🔵 `hud_weapon = 080_160_160_1` — HUD: color of the weapon indicator.
- 🔵 `hud_weapon_1 = 235_245_255_1` — HUD: weapon indicator color, alternate state (_1).
- 🔵 `hud_vehicle = 080_160_160_1` — HUD: color of the vehicle indicator.
- 🔵 `hud_vehicle_1 = 235_245_255_1` — HUD: vehicle indicator, alternate state.
- 🔵 `hud_compass_commandvec = 000_137_170_15` — HUD compass: command vector.
- 🔵 `hud_compass_commandvec_1 = 000_147_180_15` — HUD compass: command vector, alternate state.
- 🔵 `hud_compass_primtarget = 255_171_000_11` — HUD compass: primary target.
- 🔵 `hud_compass_primtarget_1 = 245_161_000_11` — HUD compass: primary target, alternate state.
- 🔵 `hud_compass_locktarget = 255_000_000_10` — HUD compass: locked target.
- 🔵 `hud_compass_locktarget_1 = 245_000_000_10` — HUD compass: locked target, alternate state.
- 🔵 `hud_compass_compass = 060_130_140_1` — HUD compass: the compass itself.
- 🔵 `hud_compass_compass_1 = 235_245_255_1` — HUD compass: the compass, alternate state.
- 🔵 `hud_visor_mg = 255_255_255_1` — HUD visor: machine gun.
- 🔵 `hud_visor_mg_1 = 100_180_180_1` — HUD visor: machine gun, alternate state.
- 🔵 `hud_visor_locked = 255_000_000_10` — HUD visor: locked target.
- 🔵 `hud_visor_locked_1 = 255_100_000_10` — HUD visor: locked, alternate state.
- 🔵 `hud_visor_autonom = 100_180_180_1` — HUD visor: autonomous mode.
- 🔵 `hud_visor_autonom_1 = 255_255_255_1` — HUD visor: autonomous, alternate state.
- 🔵 `brief_lines = 125_200_255_103` — Briefing: color of the lines.
- 🔵 `text_default = 010_150_150_1` — Text: default color.
- 🔵 `text_list = 020_160_160_1` — Text: lists.
- 🔵 `text_list_sel = 255_255_255_1` — Text: selected list entry.
- 🔵 `text_tooltip = 150_200_200_1` — Text: tooltips.
- 🔵 `text_message = 150_200_200_1` — Text: messages.
- 🔵 `text_hud = 070_150_150_1` — Text: HUD.
- 🔵 `text_briefing = 065_123_134_103` — Text: briefing.
- 🔵 `text_debriefing = 065_123_134_103` — Text: debriefing.
- 🔵 `text_button = 180_221_221_50` — Text: buttons.

### Menu and map backgrounds (begin_bg)

- 🔵 `begin_bg` — Opens the menu and map background images. Closed by end. One block can be written per set.
- 🔵 `size_x = 640` — Width of the images. For high resolutions use the real size, for example 1920. All images must share the same size.
- 🔵 `size_y = 480` — Height of the images.
- 🔵 `background_map = bg/normal.png` — Background of the mission selection map.
- 🔵 `rollover_map = bg/white.png` — Image shown while the mouse hovers over a mission.
- 🔵 `finished_map = bg/done.png` — Image of completed missions.
- 🔵 `enabled_map = bg/en.png` — Image of selectable missions.
- 🔵 `mask_map = bg/maske.png` — Mask image: the color index of every area selects which level it opens (index 1 opens L0101). The background must be index 0.
- 🔵 `tut_background_map = bg/tut1.png` — Same as background_map, for the tutorial map.
- 🔵 `tut_rollover_map = bg/tut2.png` — Same as rollover_map, for the tutorial.
- 🔵 `tut_mask_map = bg/tutmask.png` — Same as mask_map, for the tutorial.
- 🔵 `menu_map = bg/startup.png` — Background of the main menu.
- 🔵 `input_map = bg/settings.png` — Background of the input menu.
- 🔵 `settings_map = bg/settings.png` — Background of the settings menu.
- 🔵 `network_map = bg/settings.png` — Background of the network menu.
- 🔵 `locale_map = bg/settings.png` — Background of the language menu.
- 🔵 `save_map = bg/settings.png` — Background of the save menu.
- 🔵 `about_map = bg/settings.png` — Background of the about screen.
- 🔵 `help_map = bg/settings.png` — Background of the help screen.
- 🔵 `brief_map = bg/brief.png` — Background of the briefing.
- 🔵 `debrief_map = bg/debrief.png` — Background of the debriefing.

### Movies (begin_movies)

- 🔵 `begin_movies` — Opens the movie list. Closed by end.
- 🔵 `game_intro = mov:intro.mpg` — Intro movie of the game.
- 🔵 `win_extro = mov:win.mpg` — Ending movie when the game is won.
- 🔵 `lose_extro = mov:lose.mpg` — Movie shown when the game is lost.
- 🔵 `user_intro = mov:user.mpg` — Intro movie of the Resistance campaign.
- 🔵🟢 `ghor_intro = mov:kyt.mpg` — Intro movie of the Ghor campaign. The legacy `kyt_intro` key is also accepted.
- 🔵 `taer_intro = mov:taer.mpg` — Intro movie of the Taerkasten campaign.
- 🔵 `myk_intro = mov:myk.mpg` — Intro movie of the Mykonian campaign.
- 🔵 `sulg_intro = mov:sulg.mpg` — Intro movie of the Sulgogar campaign.
- 🔵 `black_intro = mov:black.mpg` — Intro movie of the Black Sect campaign.

### Vanilla SuperItems (begin_superitem)

- 🔵 `begin_superitem` — Opens the vanilla SuperItem settings. Closed by end.
- 🔵 `superbomb_wall_vproto = 135` — Model ID of the super bomb shock wall.

### Menu sounds and music (begin_shellsounds, begin_shelltracks)

- 🔵 `begin_shellsounds` — Opens the menu sounds. Closed by end. Each sound has _sample, _volume and _pitch.
- 🔵 `<sound>_sample = sounds/stahlbr.wav` — Menu sound file. Sounds: volume, left, right, button, quit, slider, welcome, menuopen, overlevel, levelselect, textappear, objectappear, sectorconquered, vhcldestroyed, bldgconquered, timercount, select, error, attention, secret, plasma.
- 🔵 `<sound>_volume = 60` — Volume of the menu sound.
- 🔵 `<sound>_pitch = 0` — Pitch of the menu sound.
- 🔵 `begin_shelltracks` — Opens the menu music tracks. Closed by end.
- 🔵 `shelltrack = 3` — Menu music track. Optionally followed by _minPause_maxPause in milliseconds.
- 🔵 `missiontrack = 2` — Music track of the mission selection screen.
- 🔵 `loadingtrack = 0` — Music track of the loading screen.
- 🔵 `debriefingtrack = 0` — Music track of the debriefing.

## USER.TXT (player profile)

### Player data (new_user)

- 🔵 `new_user` — Opens the player data block. It is written by the game and closed by end.
- 🟢 `plasma_bank = 1500` — Plasma currency collected by the player (OpenNeoUA currency).
- 🟢 `workshop_owned = 42` — ID of a vehicle owned in the Workshop. One line per vehicle. Ownership only grows: every vehicle enabled for the Resistance at the end of a mission is added, and owned vehicles stay available in every level. The Resistance Host Station (34) is always owned.
- 🟢 `workshop_host = 35` — ID of the Host Station selected in the Workshop. Absent or invalid ID = Resistance Host Station (34).
- 🟢 `workshop_building = 32` — ID of a building owned in the Workshop. One line per building; it grows like `workshop_owned`. An invalid ID drops the line.
- 🟢 `workshop_version = 2` — Current profile format. Legacy levels are combined where applicable and discarded purchases receive a conventional Plasma refund when imported.
- 🟢 `workshop_unit_v2 = 12|3|1|2|0|3` — Unit levels in the order `id|offense|defense|agility|support|deploy`.
- 🟢 `workshop_building_v2 = 32|0|1|0|1|3` — Building levels in the order `id|offense|defense|legacy_power|support|max_per_match`. Earlier separate Power and Radar levels merge into the higher Support level.
- 🟢 `workshop_upgrade = 12|3|1|0|2|1|1|9` — Legacy v1 vehicle upgrade record imported into `workshop_unit_v2`; extra legacy fields merge and discarded purchases are refunded. Prefer `workshop_unit_v2`.
- 🟢 `workshop_building_upgrade = 32|1|0|1|5` — Legacy v1 building upgrade record imported into `workshop_building_v2`; legacy offense is ignored and discarded purchases are refunded. Prefer `workshop_building_v2`.
- 🔵 `maxroboenergy = 0` — Highest Host Station energy reached so far, kept as a record.
- 🔵 `maxreloadconst = 0` — Highest reload constant reached so far, kept as a record.
- 🔵 `beamenergy = 500` — Current beam energy capacity of the player.
- 🔵 `playerstatus = 1_0_0_0_0_0_0_0` — Statistics of one faction. Format faction_destroyedUnits_destroyedByUser_elapsedTime_sectorsTaken_score_power_upgrades. One line per faction (0 to 7).
- 🔵 `jodiefoster = 0_0_0_0_0_0_0_0` — Contact flags for the 8 factions (the game's own label is 'the contact flags').

### Controls and keys (new_input)

- 🔵 `new_input` — Opens the input block: it clears the assigned keys and loads new ones. Closed by end.
- 🔵 `modify_input` — Like new_input, but changes only the listed controls and keeps the others.
- 🔵 `joystick = yes` — yes enables the joystick.
- 🔵 `altjoystick = yes` — yes selects the alternative joystick model.
- 🔵 `forcefeedback = yes` — yes enables force feedback.
- 🔵 `input.slider[0] = ~#$a_#$d` — Aircraft: left / right. The value is a pair of keys: the first moves negative, the second positive. $ stands for winp: and _ separates the two keys.
- 🔵 `input.slider[1] = ~#$s_#$w` — Aircraft: nose down / up.
- 🔵 `input.slider[2] = ~#$z_#$q` — Aircraft: decelerate / accelerate.
- 🔵 `input.slider[3] = ~#$a_#$d` — Ground unit: left / right.
- 🔵 `input.slider[4] = ~#$s_#$w` — Ground unit: back / forward.
- 🔵 `input.button[0] = $return` — Fire the primary weapon.
- 🔵 `input.button[1] = $tab` — Weapon switch (in vanilla: launch a missile with its camera).
- 🔵 `input.button[2] = $x` — Fire the machine gun.
- 🔵 `input.button[3] = $space` — Brake / auto-level the helicopter.
- 🟢 `input.button[5] = $grave` — Missile camera (OpenNeoUA).
- 🟢 `input.button[6] = $tab` — Cycle target (OpenNeoUA).
- 🟢 `input.button[7] = $f` — Alternative view (OpenNeoUA): looks straight down while the selected weapon is a bomb, vertical_bomb or downward laser, otherwise looks back.
- 🔵 `input.hotkey[0] = o` — Give orders to units.
- 🔵 `input.hotkey[1] = space` — Jump into gun turrets.
- 🔵 `input.hotkey[2] = c` — Create a vehicle or building.
- 🔵 `input.hotkey[3] = q` — Add a vehicle to the current squad.
- 🔵 `input.hotkey[4] = j` — Jump into a vehicle.
- 🔵 `input.hotkey[7] = b` — Beam the Host Station.
- 🔵 `input.hotkey[8] = m` — Map on / off.
- 🔵 `input.hotkey[9] = e` — Squadron Manager on / off.
- 🔵 `input.hotkey[16] = numplus` — Map: zoom in.
- 🔵 `input.hotkey[17] = numminus` — Map: zoom out.
- 🔵 `input.hotkey[20] = f7` — Cycle through squad leaders.
- 🔵 `input.hotkey[21] = f4` — Jump to the Host Station.
- 🔵 `input.hotkey[22] = f6` — Cycle through the units of the squad.
- 🔵 `input.hotkey[23] = f5` — Jump to the current squad leader.
- 🔵 `input.hotkey[24] = esc` — Abort / quit.
- 🔵 `input.hotkey[25] = h` — HUD on / off.
- 🔵 `input.hotkey[27] = i` — Information log on / off.
- 🔵 `input.hotkey[31] = f8` — Jump to the last message sender.
- 🔵🟢 `input.hotkey[32] = p` — Pause. Single-player games also pause by themselves when the window loses focus or is minimized; any key resumes.
- 🔵 `input.hotkey[37] = rshift` — Send a chat message (multiplayer).
- 🔵 `input.hotkey[38] = 1` — Aggression level 1.
- 🔵 `input.hotkey[39] = 2` — Aggression level 2.
- 🔵 `input.hotkey[40] = 3` — Aggression level 3.
- 🔵 `input.hotkey[41] = 4` — Aggression level 4.
- 🔵 `input.hotkey[42] = 5` — Aggression level 5.
- 🔵 `input.hotkey[44] = bs` — Jump to the last occupied unit.
- 🔵 `input.hotkey[45] = l` — Become the current squad leader.
- 🔵 `input.hotkey[46] = f2` — Situation analyzer.
- 🟢 `input.hotkey[48] = r` — Sprint (OpenNeoUA).
- 🟢 `input.hotkey[49]` — Place a map marker (OpenNeoUA). Markers are disabled in Spectator Mode, including the right-click shortcut.
- 🟢 `input.hotkey[52] = space` — UFO: toggle Spy mode (OpenNeoUA).
- 🟢 `input.hotkey[53] = e` — Map focus (OpenNeoUA).
- 🟢 `input.hotkey[54] = c` — Switch between cockpit and classic view, only for units that have a cockpit; a message confirms the change (OpenNeoUA).

Only the indices listed above are active bindings; retired slots are listed under Retired and ignored keys. Remaining `input.slider`, `input.button` and `input.hotkey` numbers are rejected by the input parser as unknown.

### Audio (new_sound)

- 🔵 `new_sound` — Opens the audio block. Closed by end.
- 🔵 `volume = 127` — Sound effect volume (0 to 127).
- 🔵 `cdvolume = 127` — Music volume (0 to 127).
- 🔵 `invertlr = no` — yes swaps the left and right stereo channels.
- 🔵 `cdsound = yes` — CD music switch: stores the flag that makes the game ignore its music commands.

### Video (new_video)

- 🔵 `new_video` — Opens the video block. Closed by end.
- 🔵 `videomode = 2621920` — Game resolution as one number: width x 4096 + height (2621920 is 640 x 480).
- 🔵 `gfxmode = 800_600_0` — Modern resolution: width_height_windowed (0 fullscreen, 1 windowed).
- 🔵 `farview = yes` — yes enables the far view, which renders more sectors.
- 🔵 `drawprimitive = no` — Flag of the original graphics driver (draw primitive).
- 🔵 `16bittexture = yes` — Flag of the original graphics driver (16-bit textures).
- 🔵 `softmouse = yes` — yes draws the mouse cursor in software.
- 🔵 `heaven = yes` — yes renders the sky.
- 🔵 `enemyindicator = yes` — yes shows the enemy indicator.
- 🔵 `fxnumber = 16` — Maximum number of visual effects (explosions, sparks) active at once.

These values are saved per user profile rather than used as global mod settings.

- 🟢 `interface_style = retro` — Saved virtual UI style: retro = nearest/pixelated presentation, smooth = linear/smoother presentation. If absent, the profile starts from ui.retro_interface.
- 🟢 `palette_theme = Original` — Saved palette-theme name. Original selects the standard palette set; another value selects that named theme when available.

### Completed levels and buddies

- 🔵 `begin_levelstatus = 1` — Opens the status of one level (decimal ID 0-255). Invalid IDs skip the block without changing level progress. Closed by end.
- 🔵 `status = 2` — Level status: 1 locked, 2 available, 3 completed.
- 🔵 `begin_buddy` — Opens a saved buddy. Closed by end.
- 🔵 `commandid = 1` — Command ID of the buddy.
- 🔵 `type = 2` — Vehicle ID of the buddy.
- 🔵 `energy = 1000` — Energy of the buddy.

### Menu interface (new_shell)

- 🔵 `new_shell` — Opens the menu interface block. Closed by end.
- 🔵 `language = english` — Selected language, among those available in Locale.
- 🔵 `robo_map_status = 1_1_0_0_200_200` — State of the Host Station map window: valid_open_x_y_width_height.
- 🔵 `robo_finder_status = 1_1_0_0_200_200` — State of the Host Station finder window (same format).
- 🔵 `vhcl_map_status = 1_1_0_0_200_200` — State of the vehicle map window (same format).
- 🔵 `vhcl_finder_status = 1_1_0_0_200_200` — State of the vehicle finder window (same format).

## Graphic Profiles

Graphic Profiles are editable .cfg files in Data/Scripts/Graphic_Profiles/ (legacy .txt profiles are still accepted). The file name is the preset name shown in Advanced Graphics Settings. The parameters below belong in Graphic Profile files, not in OpenNeoUA.ini; changing one of them manually in the menu switches the active preset to Custom.

In the menu the on/off keys (`gfx.video_filter_mode`, `gfx.dynamic_lights`, `gfx.mipmaps`, `gfx.antialias`) are checkboxes under the sliders; `gfx.map_border` is chosen with the Map Border selector of the video options. Profiles also store `gfx.antialias`, which the menu saves in Nucleus.ini (see Nucleus.ini, Graphics). The lighting and filtering options change only the image, never gameplay, saves or netplay.

Classic Low-Res (`gfx.video_filter_mode = 1`) reduces the final composed frame, UI included, keeping the display resolution and aspect ratio: a 4:3 frame uses 320x240 and other aspect ratios adjust the width. Menu saves go to OpenNeoUA.ini while the editable preset values stay in the .cfg files. An older preset without `video_filter_mode` selects VHS mode.

- 🟢 `gfx.palette_filter = Black_Sect_Anvil.pal` — Full-screen palette filter loaded from Data/Filters. Standard disables the filter.
- 🟢 `gfx.palette_filter_strength = 0.50` — Palette-filter strength. 0.00 = no effect; 1.00 = full strength.
- 🟢 `gfx.atmosphere_strength = 0.50` — Overall strength of the atmosphere post-process.
- 🟢 `gfx.atmosphere_exposure = 1.70` — Atmosphere exposure / overall brightness response.
- 🟢 `gfx.atmosphere_contrast = 0.95` — Image contrast used by the atmosphere pass.
- 🟢 `gfx.atmosphere_saturation = 0.80` — Color saturation used by the atmosphere pass.
- 🟢 `gfx.atmosphere_vignette = 0.60` — Dark-edge vignette strength.
- 🟢 `gfx.map_border = soft_fade` — Energy walls at the map edge, chosen with the Map Border selector of the video options: `classic` (vanilla walls), `soft_fade` (softens the upper 45% of the walls and dims them with distance: full light up close, about a third of the light from three sectors away) or `hidden` (no walls). Visual only: ground, playable area and draw distance do not change. Missing or unknown = `classic`.
- 🟢 `gfx.skydistance = 60000` — Horizontal radius of the sky horizon (1200–60000). Scales the sky and adjusts sector coverage automatically. With a sky active, the 3D world, including terrain, buildings, units, projectiles and effects, is clipped per pixel at this radius from the camera. Individual effects can fade sooner. Does not limit the HUD.
- 🟢 `gfx.sky_height = -400` — Vertical sky-dome offset relative to the player. More negative values lower the dome; higher values raise it. Menu range: -3000..3000.
- 🟢 `gfx.horizon_fog_start = 4000` — Distance at which transparent horizon fog begins.
- 🟢 `gfx.horizon_fog_length = 2000` — Length of the horizon-fog transition. Higher values produce a softer fade.
- 🟢 `gfx.horizon_fog_strength = 0.80` — Horizon-fog strength. 0.00 disables it; 1.00 is maximum strength.
- 🟢 `gfx.horizon_dark_start = 2000` — Distance at which horizon darkening begins.
- 🟢 `gfx.horizon_dark_length = 2000` — Length of the horizon-darkening transition.
- 🟢 `gfx.horizon_dark_strength = 0.65` — Horizon-darkening strength. 0.00 disables it; 1.00 is maximum strength.
- 🟢 `game.world_ui_max_distance = 5700` — Maximum distance for supported world-space unit UI. Menu range: 100-20000.
- 🟢 `gfx.video_filter_mode = 0` — Final-frame filter: 0 = existing VHS, 1 = Classic Low-Res (240-line reduction with bilinear enlargement, without VHS noise or distortion). Missing/invalid values use 0. Classic selects 1.
- 🟢 `gfx.vhs_filter_strength = 0.60` — Selected video-filter strength: 0.00 bypasses it; 1.00 applies it fully. Classic uses 1.00. The legacy key name is retained for compatibility.
- 🟢 `gfx.particles.limit = 9000` — Maximum active-particle limit stored by the profile. The menu supports values up to 20000.
- 🟢 `gfx.shadow_distance = 0` — Shadow reach in world units, clamped to `0~12000`. Missing or `0` disables shadows. At or above `gfx.skydistance`, shadows use the same horizontal cutoff as their casters. Shorter ranges fade over the last fifth of caster distance. Without a sky, fading follows view depth. Longer reach softens edges and can cost more.
  - Units and buildings cast shadows. Terrain only receives them. Shadows fade on surfaces facing away from the sun. Building shadows also fade on surfaces `100~300` units below their sector.
- 🟢 `gfx.shadow_angle = 130` — Horizontal angle of the shadows in degrees, `0~360` (values outside are clamped); controls which direction shadows are cast across the map. Missing = 130.
- 🟢 `gfx.dynamic_lights = yes` — Point lights over the normal shading of world and units: explosions, destroyed units, muzzle flashes, flying rockets (not bombs or grenades), a steady glow under host stations and a slow pulse over power stations. Up to 8 per frame, brightest and nearest first; fire, smoke, particles and sky are not lit. Missing = no.
- 🟢 `gfx.bloom = 0.00` — Strength of the soft glow around the light of the additive layers (explosions, lasers, engine fire, glowing parts), `0.00~1.00`; `0.00` disables bloom, higher values make the glow stronger. The rest of the image does not glow. Missing = 0.00.
- 🟢 `gfx.mipmaps = yes` — Smoother world textures at a distance and at grazing angles: mipmaps (down to 16 texels) with 16x anisotropic filtering (mipmaps only on devices without it) on opaque terrain, buildings, units and the sky. Cut-out and transparent layers and the 2D interface are unchanged; needs `gfx.filter = on`. Missing = no.

## Levels (LDF files)

### begin_level block

- 🔵 `begin_level` — Opens the general level block. Closed by end.
- 🔵 `title_default = My_Level` — Level title. A language line such as `title_italian` wins when that language is active; `title_default` is the fallback.
- 🔵 `set = 1` — Graphic set number (sectors and textures). Write it before anything else; changing it after building the sectors breaks the map.
- 🔵 `sky = objects/sky1.base` — Sky object of the level (a .base file).
- 🟢 `filter = Filters/test.pal` — Visual filter of the level, a `.pal` file inside Data (`/` or `\`). It replaces the player's `gfx.palette_filter` until the level ends; the strength stays `gfx.palette_filter_strength`, and `gfx.color_effects = 0` hides it. Absent, or file not found = the player's filter.
- 🔵 `typ = typ1.iff` — Original format: file name of the image holding the sector types. Used instead of the begin_maps block.
- 🔵 `own = own1.iff` — Original format: file name of the image holding the sector owners.
- 🔵 `hgt = hgt1.iff` — Original format: file name of the image holding the heights.
- 🔵 `blg = blg1.iff` — Original format: file name of the image holding the functional buildings.
- 🔵 `palette = palette/standard.pal` — Color palette of the level. Equivalent to slot0.
- 🔵 `slot0 = palette/standard.pal` — Palette of slot 0. Slots 0 to 7 hold the palettes used by color effects (`pal_*_slot`).
- 🔵 `slot1 = palette/red.pal` — Palette of slot 1 (red).
- 🔵 `slot2 = palette/blue.pal` — Palette of slot 2 (blue).
- 🔵 `slot3 = palette/green.pal` — Palette of slot 3 (green).
- 🔵 `slot4 = palette/inverse1.pal` — Palette of slot 4 (inverse).
- 🔵 `slot5 = palette/inverse2.pal` — Palette of slot 5 (dark inverse).
- 🔵 `slot6 = palette/white.pal` — Palette of slot 6 (black and white).
- 🔵 `slot7 = palette/inverse3.pal` — Palette of slot 7 (turquoise inverse).
- 🔵 `script = data:scripts/startup2.scr` — Prototype script loaded for the level (weapons, vehicles, buildings), normally startup2.scr or net_ypa.scr. The level fails to load if the script cannot be read.
- 🔵 `ambiencetrack = 3_30000_60000` — Ambient music: track number, then optionally the minimum and maximum pause in milliseconds between repeats.
- 🔵 `movie = mov:intro.mpg` — Movie shown when the level starts.
- 🔵 `win_movie = mov:win.mpg` — Movie shown when the level is won.
- 🔵 `lose_movie = mov:lose.mpg` — Movie shown when the level is lost.
- 🔵 `event_loop = 1` — Tutorial lesson hook: the values 1, 2 and 3 load lesson1.lua, lesson2.lua and lesson3.lua. Other values do nothing.
- 🔵 `slow_connection = yes` — Multiplayer only: mode intended for slow connections.
- 🔵 `unit_limit = 800` — Maximum number of units in the level. Overrides the unit_limit of World.ini.
- 🔵 `unit_limit_type = 1` — What happens beyond the limit: 0 is a hard block, 1 applies a penalty to power stations, 2 makes units more expensive.
- 🔵 `unit_limit_arg = 5` — Extra argument of the limit, used by types 1 and 2.
- 🔵 `multi_building = yes` — Allows several buildings to be built in the same sector for this level.
- 🔵 `hidden_fractions = 0` — Factions hidden from the enemy, as a bit mask over the faction number.
- 🔵 `end` — Closes the block.

Level-side settings override broader defaults where explicitly documented. This lets a map define its own ambience, SuperItem profile and atmospheric presentation without forcing the same setup on every level.

- 🟢 `superitem_id = 1` — ID of the new_superitem profile linked by the level begin_item block. -1, absent or unknown ID = vanilla SuperItem.
- 🟢 `atmospheric_effect_id = 4` — Atmospheric effect active throughout the level. Missing, negative, invalid or unknown IDs leave the level without an effect.
- 🔵 `lua_script = level_intro.lua` — Optional per-level Lua script, loaded from Data/res/. If absent or unloadable, the level runs with vanilla behavior and no errors. Tutorial levels (EventLoopID 1..3) use lessonN.lua instead. The engine calls init(ts) on level start, update(ts, delta) on every game tick, and makesave() to persist a custom string into saves.

### Host Stations (begin_robo)

- 🔵 `begin_robo` — Opens a Host Station of the level (7 at most). Closed by end.
- 🔵 `owner = 1` — Owning faction (1 Resistance, 2 Sulgogar, 3 Mykonian, 4 Taerkasten, 5 Black Sect, 6 Ghor). The first Host Station of the file is the player's.
- 🔵 `vehicle = 56` — ID of the Vehicle (model = robo) used as the Host Station.
- 🔵 `sec_x = 8` — Sector column. Places the Host Station at the center of that sector.
- 🔵 `sec_y = 5` — Sector row.
- 🔵 `pos_x = 9960` — X position in world units (alternative to sec_x). A sector is 1200 x 1200 units. Avoid coordinates ending in 0 or 5, which sit on sector edges.
- 🔵 `pos_y = -300` — Height in world units (negative is above ground).
- 🔵 `pos_z = -6600` — Z position in world units (rows go negative).
- 🔵 `energy = 400000` — Starting energy of the Host Station.
- 🔵 `reload_const = 500000` — Reload constant. Required when the energy exceeds 500000 (enemies) or 550000 (player); otherwise the station can never be depleted.
- 🔵 `viewangle = 0` — Initial view / facing angle.
Host AI budgets range from `0` to `100` per task. They do not need to total 100. Zero disables the task. Initial delays use game ticks (1024 per second). Missing budgets and delays default to zero in level files.

- 🔵 `con_budget = 50` — AI budget for conquest, 0 to 100. For this and the next budgets, 0 disables the task and higher values give it priority or, with `game.new_ai`, shorter pauses.
- 🔵 `def_budget = 20` — AI budget for defense.
- 🔵 `rob_budget = 20` — AI budget for attacks against enemy Host Stations.
- 🔵 `rec_budget = 10` — AI budget for reconnaissance.
- 🔵 `pow_budget = 10` — AI budget for building power stations.
- 🔵 `rad_budget = 10` — AI budget for building radar stations.
- 🔵🟢 `saf_budget = 10` — AI budget for building flak defenses.
- 🔵🟢 `cpl_budget = 10` — AI budget for relocating the Host Station. With `game.new_ai`, an endangered Host below 45% energy can bypass the delay when a better sector is ready and the building slot is free.
- 🔵🟢 `con_delay = 0` — Initial delay before conquest, in game ticks (1024 per second). This and the next delays also work without `game.new_ai`.
- 🔵🟢 `def_delay = 0` — Delay before the defense budget. Enemies within two sectors of the Host Station are answered at once.
- 🔵 `rob_delay = 0` — Delay before the attack budget.
- 🔵 `rec_delay = 0` — Delay before the reconnaissance budget.
- 🔵 `pow_delay = 0` — Delay before the power-station budget.
- 🔵 `rad_delay = 0` — Delay before the radar budget.
- 🔵 `saf_delay = 0` — Delay before the flak budget.
- 🔵 `cpl_delay = 0` — Delay before the Host Station relocation budget.
- 🔵 `mb_status = known` — Briefing visibility: known (visible), unknown (marked but unidentified) or hidden.

### Squads (begin_squad)

In single player, all living Host Stations of the same faction share their squads, including preplaced squads and vehicles produced during the mission. Allied AI orders appear on the map and use the squad's order feedback. An AI Host Station can assign idle squads, but it does not replace an active player order. When a Host Station is destroyed, mobile squads transfer to a surviving Host Station of the faction. Entering a different Host Station returns the previous one to AI control.

- 🔵 `begin_squad` — Opens a squad of pre-placed units (32 units at most). Closed by end.
- 🔵 `owner = 1` — Owning faction of the squad.
- 🔵 `vehicle = 2` — ID of the Vehicle in the squad. Required.
- 🔵 `num = 4` — Number of vehicles in the squad. Required.
- 🔵 `pos_x = 5000` — X position in world units. Required.
- 🔵 `pos_z = -3000` — Z position in world units. Required.
- 🔵 `useable` — When present, the player can command the squad.
- 🔵 `mb_status = known` — Briefing visibility (known, unknown, hidden).

### Beam gates (begin_gate)

- 🔵 `begin_gate` — Opens a beam gate (a passage to other levels). Closed by end.
- 🔵 `sec_x = 10` — Sector column of the gate.
- 🔵 `sec_y = 7` — Sector row of the gate.
- 🔵 `closed_bp = 5` — Building ID used while the gate is closed.
- 🔵 `opened_bp = 6` — Building ID used while the gate is open.
- 🔵 `target_level = 12` — Level the gate leads to. Repeat the line for several destinations.
- 🔵 `keysec_x = 3` — Column of a key sector needed to open the gate (up to 16). Always followed by keysec_y.
- 🔵 `keysec_y = 4` — Row of the key sector, written right after keysec_x.
- 🔵 `mb_status = known` — Briefing visibility (known, unknown, hidden).

### Gems and upgrades (begin_gem)

- 🔵 `begin_gem` — Opens a technology-upgrade sector (gem). Closed by end.
- 🔵 `sec_x = 8` — Sector column of the gem.
- 🔵 `sec_y = 1` — Sector row of the gem.
- 🔵 `building = 4` — ID of the Building shown on the gem sector.
- 🔵 `type = 3` — Sound played by the upgrade, from 0 to 6.
- 🔵 `script = data:scripts/gem1.scr` — Optional script run by the gem. The file must exist.
- 🔵 `msg_default = New_technology` — Message displayed. A language line `msg_<language>` wins when that language is active.
- 🔵 `nw_vproto_num = 11_12` — Vehicle numbers (up to 4) listed as newly available in the briefing.
- 🔵 `nw_bproto_num = 5` — Building numbers (up to 4) listed as newly available.
- 🔵 `begin_action` — Opens the list of changes applied when the gem is collected (modify_vehicle, modify_weapon, modify_building, 🟢 modify_ability). Closed by end_action.
- 🔵 `mb_status = known` — Briefing visibility (known, unknown, hidden).

### Enables (begin_enable)

- 🔵 `begin_enable = 1` — Opens the list of enabled units, buildings and abilities for faction 1-7. Invalid faction values outside 0-7 skip the block without changing masks; legacy bit 0 is accepted for units and buildings. Closed by end.
- 🔵 `vehicle = 6` — ID of a Vehicle to enable for the faction of the block.
- 🔵 `building = 4` — ID of a Building to enable for the faction of the block.
- 🟢 `ability = 1` — ID of a Special Ability (`new_ability`) given to the faction of the block. Unknown IDs are skipped with a warning; without it the faction has no ability in this level.

### Level SuperItems (begin_item)

- 🔵 `begin_item` — Opens a SuperItem (super bomb or wave) in the level. Closed by end.
- 🔵 `sec_x = 1` — Sector column of the SuperItem.
- 🔵 `sec_y = 12` — Sector row of the SuperItem.
- 🔵 `inactive_bp = 35` — Building ID while the SuperItem is inactive.
- 🔵 `active_bp = 36` — Building ID while the SuperItem is active.
- 🔵 `trigger_bp = 37` — Building ID in the trigger phase.
- 🔵 `type = 1` — Type: 1 is a super bomb, 2 is a wave.
- 🔵 `countdown = 998000` — Countdown in milliseconds.
- 🔵 `keysec_x = 3` — Column of a key sector that arms the SuperItem; always followed by keysec_y.
- 🔵 `keysec_y = 4` — Row of the key sector.
- 🔵 `mb_status = known` — Briefing visibility (known, unknown, hidden).

### Lua API (lua_script)

- `World`: ShowMessageID(msgId), StartIterateUnits() returns an iterator (first unit or nil), GetUnits() returns a 0-based list, GetUserRobo(), GetUserUnit(), IsInRoboGun() returns bool, GetUserSquadsCount(), GetSector(x, y), GetSectorInfo(sector) returns {owner, w_type, x, y, type_id}, GetPowerStations() returns a list of {sector, power, effpwr}, GetGates() returns a list of {sector, mbstatus, keysectors}, ExitTutorialWindow(), IsRoboMapOpen() returns bool.
- `Bact`: GetStatus() returns a `Bact.STATUS_*` constant (NOPE, NORMAL, DEAD, IDLE, CREATE, BEAM), GetVehicleId(), GetOwner(), GetType() returns a `Bact.TYPE_*` constant (NOPE, BACT, TANK, ROBO, MISSLE, ZEPP, FLYER, UFO, CAR, GUN), StartIterateKids() returns an iterator, GetKids() returns a 0-based list, GetPSector().
- `IterUnits`: Next(iterator) and Get(iterator) return the next unit or nil; Free(iterator) releases the iterator.
- `System.RunScript(filename)` loads another script. All standard Lua libraries are available.

### Briefing and maps

- 🔵 `begin_mbmap` — Opens the mission-briefing background definition. Closed by end.
- 🔵 `begin_dbmap` — Opens the debriefing background definition. Closed by end.
- 🔵 `name = DEFAULT.IFF` — Image file name (under levels/mbpix/). Used by both mbmap and dbmap.
- 🔵 `size_x = 640` — Image width.
- 🔵 `size_y = 480` — Image height.
- 🔵 `begin_maps` — Opens the four maps of the level. Closed by end.
- 🔵 `typ_map` — Sector type map (hexadecimal): the visual type of every sector. It is followed by the width and height line and then the grid.
- 🔵 `own_map` — Owner map: 0 nobody, 1 Resistance, 2 Sulgogar, 3 Mykonian, 4 Taerkasten, 5 Black Sect, 6 Ghor, 7 neutral (power stations, radars, beam gates).
- 🔵 `hgt_map` — Height map, from 0 to 255.
- 🔵 `blg_map` — Map of functional buildings (power, radar, flak and others), in hexadecimal.
- 🟢 `begin_briefing_text` — Optional LDF block after `begin_mbmap` / `begin_dbmap`, closed by `end`: level-local mission briefing. Non-blank text overrides the language-file briefing; missing or blank = locale briefing. Line breaks kept, semicolons literal; escape a line that is only `end` with a leading backslash. Remove the block when targeting the original engine.

```text
begin_briefing_text
Secure the power station.
Keep your Host Station alive.
end
```

### Level locations (OpenNeoUA only, in LDF files)

Location blocks belong in an LDF, never in OpenNeoUA.ini or Nucleus.ini. Without `begin_location` blocks, location notifications are off. A level that uses them requires OpenNeoUA and is not compatible with the vanilla engine.

- 🟢 `begin_location 1` — Unique positive ID. A level supports up to 256 locations.
- 🟢 `name = Dairopoli` — Display name, 1-96 characters. UTF-8 and Windows-1252 accents are supported. No semicolons/newlines.
- 🟢 `color = white` — Area colour. Used for in-game title text, perimeter lines, translucent map fill, and HUD name badges in briefing and debriefing screens. Default white; allowed values: white, yellow, orange, red, pink, purple, blue, cyan, green, lime, gray.
- 🟢 `sound = Data/Sounds/Locations/City.wav` — Optional entry sound. A missing/invalid sound does not prevent the title from appearing.
- 🟢 `fade_in_ms = 450` — Fade-in duration, 0-10000 ms; default 450. Zero means immediate appearance.
- 🟢 `hold_ms = 2800` — Fully visible duration, 0-60000 ms; default 2800.
- 🟢 `fade_out_ms = 750` — Fade-out duration, 0-10000 ms; default 750. Zero means immediate disappearance.
- 🟢 `point = 4800|-6000` — Polygon vertex in world `X|Z` coordinates. Repeat for every vertex (3-256).
- 🟢 `end` — Implicitly joins the last vertex to the first.

> **Location rules.** Use 3-256 distinct vertices forming a simple, non-zero-area polygon (concave is allowed). Coordinates accept `|` or `_` as separator. Only the directly controlled unit triggers in-game entry, at any altitude; leaving and re-entering repeats the notice, switching units inside the same location does not. The last listed area wins overlaps. A mission that starts inside an area announces it; loading a save inside does not. In briefing and debriefing, location areas are rendered immediately on the map with a color-tinted translucent fill, perimeter outlines, and a tactical HUD name badge with a dark backing. The in-game title uses Xolonium Bold and the color applies to the location name, briefing/debriefing perimeter, fill tint, and map badge. New saves keep the definitions; older saves without them use the original LDF. Sound paths are game-root-relative `Data/...` with `/` separators (no absolute paths, virtual prefixes or traversal). Invalid geometry, IDs or timing are logged and skipped; an invalid sound is ignored on its own; an unknown color falls back to white.

## Debug controls (F1-F12)

- 🟢 `F1` — Debug: in the Workshop menu it adds 10000 Plasma to the profile bank and saves it, without a message. In game it toggles an info panel at the top left: build, FPS (measured, average, 1% low), frame time, display refresh rate (Hz), VSync, FPS cap, resolution, graphics chip in use (integrated/iGPU or dedicated) and graphics API, position and sector, level and time, draw distance, sectors, polygons, unit and effect counts.
- 🟢 `F2` — Tap to slow the world to 80%, 60%, 40%, then 20%. The controlled unit, its mounted parts, actions and player-fired projectiles remain at normal speed. Further taps keep 20%. Hold for 2 real seconds to restore normal speed. Single-player only.
- 🟢 `F3` — Tap to speed up the game to 200%, 400%, 600%, 800%, then 1000%. Further taps keep 1000%. Hold for 2 real seconds to restore normal speed.
- 🟢 `F4` — New debug mode: toggles game-time freeze; useful for screenshots and video capture. It can freeze time while slow or fast debug speed is active.
- 🟢 `F5` — New debug mode: instantly destroys the vehicle or gun under the mouse.
- 🟢 `F6` — New debug mode: toggles invulnerability for the allied vehicle under the mouse, or the player-controlled vehicle when the mouse is not over a unit.
- 🟢 `F7` — New debug mode: toggles whether enemy AI ignores the allied vehicle under the mouse, or the player-controlled vehicle when the mouse is not over a unit. This runtime-only setting is not saved; the vehicle stays visible and can still attack, and its attacks do not cancel the exclusion. Projectiles already fired, crossfire and area damage can still hit it.
- 🟢 `F8` — New debug mode: toggles invulnerability for all units.
- 🟢 `F9` — New debug mode: displays legacy collisions, main compound spheres, projectile blast spheres on impact and the vertical and forward cone AI fire volumes (the vertical cone of a vertical_bomb is drawn in both directions). The selected Weapon slot is drawn in orange without a dimension label. Invisible bridges are not shown.
- 🟢 `F10` — New debug mode: toggles the in-game HUD visibility; useful for screenshots and video capture.
- 🟢 `F11` — Debug: fills the three Host Station bars (Genesis, Energy, Move), makes Host-issued in-game actions free, bypasses max_active_at_once for player production and skips the Genesis scale-in of vehicles the player's Host Station builds (ready on the first update). Turning it off restores the limit without removing units or changing prototype/GEM values.
- 🟢 `F12` — New debug mode: switches the player faction and lets the player control the enemy vehicle or gun under the mouse. Requires a living Host Station of that faction; does not change the unit owner. Single-player only.

F2 and F3 exclude each other: enabling one disables the other. F4 can freeze time while slow or fast mode is active. Built-in slowdown effects take priority over debug acceleration.

## Retired and ignored keys

The engine still reads these keys so old scripts, profiles and saves load, but they have no effect. Do not use them in new content.

- 🟢 `<status>_icon = ...` — Vehicles. `regen_icon`, `drain_icon`, `damaged_icon`, `spawn_icon`, `radar_icon` and `power_icon` are read and ignored: Status Icons come from Buffs, Debuffs, `ui.status_icon_*` and the `type_icon` of mounted modules.
- 🔵 `robo_data_slot = 0` — Vehicles (Host Station). Read and ignored.
- 🔵 `shk_<event>_slot = 1` — Vehicles, Weapons, Buildings, Debuffs and SuperItems (including `shk_slot`, `shk_cluster_slot`, `shk_launch_player_slot`, `shk_genesis_slot`, `shk_detonate_slot`, `shk_wave_slot`). Shakes now activate automatically from non-zero `mag0` or `mag1`; a legacy non-zero slot with no magnitude still falls back to `mag0 = 1` for vanilla compatibility.
- 🟢 `wave_push_radius = 2000` — SuperItems. Deprecated; the wave push now uses `wave_push_force` alone. A warning is logged.
- 🟢 `wave_push_falloff = 1` — SuperItems. Deprecated, same as `wave_push_radius`.
- 🔵 `superbomb_center_vproto = 134` — World.ini `begin_superitem`. Read and ignored; only `superbomb_wall_vproto` is used.
- 🔵 `vehicle_sector_ratio = 1.0` — Levels (`begin_level`). Read and ignored.
- 🟢 `default_view = 0` — USER.TXT. Retired; the cockpit camera comes from the Vehicle key `cockpit_camera_offset_xyz`.
- 🔵 `username = Player` — USER.TXT. Read and ignored.
- 🔵 `netname = Player` — USER.TXT. Read and ignored.
- 🔵 `numbuddies = 0` — USER.TXT. Read and ignored.
- 🔵 `palettefx = 0` — USER.TXT. Read and ignored.
- 🔵 `qualmode = 0` — USER.TXT. Read and ignored.
- 🔵 `filtering = yes` — USER.TXT `new_video`. Read and ignored.
- 🔵 `channels = 128` — USER.TXT `new_sound`. Read and ignored; use `audio.channels` in Nucleus.ini.
- 🔵 `sound = yes` — USER.TXT `new_sound`. Read and ignored.
- 🟢 `genesis_list_order = energy` — USER.TXT. Retired; use `ui.list_order` in OpenNeoUA.ini.
- 🔵 `input.slider[5] = ~#$1_#$2` — USER.TXT. Retired gun-height binding: read and cleared at load.
- 🔵 `input.button[4] = $rshift` — USER.TXT. Retired map waypoint binding: read and cleared at load.
- 🔵 `input.hotkey[10] = num1` — USER.TXT. Retired map sector-detail binding: read and cleared at load.
- 🔵 `input.hotkey[11] = num2` — USER.TXT. Retired map ownership binding: read and cleared at load.
- 🔵 `input.hotkey[12] = num3` — USER.TXT. Retired map vehicle-status binding: read and cleared at load.
- 🔵 `input.hotkey[14] = num5` — USER.TXT. Retired map lock-view binding: read and cleared at load.
- 🔵 `input.hotkey[18] = num4` — USER.TXT. Retired map resize binding: read and cleared at load.
- 🔵 `input.hotkey[43] = f1` — USER.TXT. Retired help binding: read and cleared at load.
- 🟢 `input.hotkey[47] = k` — USER.TXT. Retired cockpit camera toggle: read and cleared at load; the cockpit camera comes from `cockpit_camera_offset_xyz`; see `input.hotkey[54]`.
- 🟢 `input.hotkey[50]` / `input.hotkey[51]` — USER.TXT. Legacy split Camera Zoom slots: accepted only to migrate old defaults to the remappable Zoom In/Out keys, then cleared.

Nucleus.ini also keeps a few keys of the original graphics driver that nothing reads any more: `gfx.all_modes`, `gfx.alpha`, `gfx.display`, `gfx.display2`, `gfx.force_alpha_textures`, `gfx.force_emul`, `gfx.force_soft_cursor`, `gfx.mode`, `gfx.newsky`, `gfx.skylength`, `gfx.use_draw_primitive`, `gfx.xres`, `gfx.yres`, `tform.backplane`, `tform.frontplane`, `tform.zoomx`, `tform.zoomy` and `input.debug`.

`gfx.render_sectors` is removed: the sector window is derived automatically from `gfx.skydistance`, and saving options deletes the old key from OpenNeoUA.ini.

## OpenNeoUA Studio notes

The vehicle Model row can edit the optional Spawn state. The asset browser lists its resolved 3DS, BASE or VP source.

How the parameters above are handled in OpenNeoUA Studio. They do not change the engine.

- **Editor tabs** — Use **Open Editor** or **+** to open another editor. Use **Open File**, available directly in the menu bar and in the **+** menu, to choose files. Drop local files anywhere in the workspace to open an editor or a read-only preview. Studio focuses an already open file tab. A tab with unsaved edits shows `*` and asks whether to save before closing.

### Models

- **Missing texture fallback:** Import Model and the Studio preview try the first readable same-named file in the model folder and its subfolders after a normal lookup reports a missing texture. The orange Loaded (fallback) status warns that it is outside the active set lookup and may display different colors. Choose Source can override it. Resources `>` Model Resources reopens the importer with the open external model, its current archive and manual choices.
- **Export Model:** choose **Lite Version** to write the BASE, its geometry and any resources that differ from the selected `SET.BAS`. Shared textures and animations come from that set, along with its palette and rendering tables. Choose **Full Version** to export the model with the dependencies and rendering tables needed to open it without `SET.BAS`. Keep exports containing original game files for local use.
- **Apply to States** (Model Editor toolbar or File `>` Apply Changes to Other States): select a destination to set its copy options and compare Before and After. Tick the destinations to write. State-specific differences are optional. Genesis can take the source shape with Genesis materials when its shape differs. Other states need matching faces. Geometry changes are blocked if a destination shares its skeleton with the source or another listed state.
- **Viewport context menu:** Select All Emitters and Deselect All Emitters operate on the current model's emitter anchor vertices. With one vertex selected, Add Emitter attaches the chosen emitter to that vertex. With the selection cleared, Add Emitter lets you pick the anchor after choosing the emitter. Clear the selection to use Add Texture or Add ANM. Add Texture places a static, rectangular face with the chosen bitmap and its aspect ratio. Replace Texture and Replace ANM follow the selected faces' material bindings.
- **Generate Model Genesis:** converts every polygon surface of the current model, regardless of selection.
- **Bas Manager:** click a BASE model to preview it. Double-click a supported texture, animation or skeleton to preview that resource.
- **Genesis (Entity Designer):** Current Genesis previews the loaded script's Genesis from a VP, BASE or 3DS and shows its reference. Normal, Wait and Fire preview a new Genesis generated from the selected model state.
- **Mirror ANM** (Edit menu, ANM buttons and context menu): adds a back face using the same animation and UV order. The corners reflect across the face's horizontal axis to preserve the forward direction. A flat face uses its longest edge as the axis. Existing back faces and shared ANMs are skipped. The operation can be undone.
- **Face selection and ANM timing:** a click selects a matching back face and `Ctrl`+click deselects one face. Frame Time edits visible frames. `0` uses one native tick. Loop Gap edits or removes (`0`) the transparent pause. Sliders cover `1` to `10000` ms. Fields accept longer times. A new gap needs a transparent atlas area. For SET.BAS models, use Export Asset Family to save your edits.
- **UV vertices on an animated face:** with one face and a dedicated ANM, Add New Vertex Here puts a corner at the pointer in the displayed frame or selected phase. The new 3D point lies on the nearest corresponding edge and the same edge position is used in the other phases. Add Vertex After splits the selected edge at its midpoint. Delete Vertex removes the corner from every phase. Faces keep 3–12 corners. Both edits support Undo.
- **Tracer preview:** a weapon with `tracer_3ds` shows its trail behind the model in the Model Editor and in the Entity Designer tabs other than Visual Effects and Fire Area. With Play it animates head and tail size and tint, glow, pulse and the trail noise, which uses the game's own noise function. The Visual Effects tab draws the trail the same way, with its glow, pulse and noise.
- **ANM texture preview:** the effect atlases (FX1, FX2, FX3) are shown from the HI/ALPHA PNG files the game uses, so the lightning keeps its real blue colour. Only materials the 3D view draws additively use those PNG files; the others show the original ILBM.
- **Texture mapping copy:** previews and copies the selected faces' mappings to chosen loose BASE states. Faces must match uniquely and the destination must resolve the same texture.
- **Replace Texture, Import External Texture:** the Choose Texture dialog can load a PNG or a loose `.ILBM` file from outside the set. An ILBM keeps its own palette. A PNG is accepted only if every pixel already matches a color of the replaced texture's palette (or the family's shared external palette); the shared SET palette is never changed, so a PNG with unmatched colors is refused rather than quantized. On an animated (`bmpanim`) binding the import replaces a single-image animation's picture only; an animation with more than one distinct frame image is refused.
- **Emitter and ANM previews:** the Add Emitter dialog, the simulated emitter preview and the ANM/Emitter preview panel approximate additive (flat-tracy) particle stages with the engine's own HI/ALPHA effect PNG override when one exists, or otherwise with "luma" alpha (brightness-normalized color, alpha from the brightest channel) instead of the raw indexed palette colors - closer to the engine's additive glow while staying transparent. True additive compositing (`CompositionMode_Plus`) is not used for the preview: with many overlapping particles in one frame it saturates to an opaque black square instead of staying transparent, which "luma" avoids by design.
- **MCP texture coordinates:** `studio_set_uvs` edits ordinary AMESH faces and static ILBM AREA terrain faces. Animated AREA faces retain their animation coordinates. Explicit UV lists are supplied per selected polygon, or in a dictionary keyed by polygon ID.
- **Emitter settings:** the Emitter Settings dialog (viewport context menu and emitter panel) and MCP `set_emitter` change every particle emitter setting stored in the BASE (acceleration and direction vectors, start speed, emission window, birth rate, lifetimes, sizes, noise) of a loose model. Birth rate must be 1-1024 and both lifetimes at least 1: other values would crash or hang the game. Noise is a per-frame random walk (value / 10 units per step at 60 fps), scaled so its spread is the same at any frame rate. `use_set_animation` points a loose `.ANM` at the same animation of the installed `Set.BAS`, so no copy of the original file is needed.
- **Live emitter preview:** Emitter Settings updates the 3D viewport as you edit. OK applies one undoable edit to the model. Cancel restores the original values and playback. The catalog and 3D viewport use luminance-based transparency for flat-TRACY particles. The game uses additive blending when `gfx.blending = 1`, which can make overlapping particles brighter.
- **Emitters:** deleting geometry keeps particle emitter source points and updates their references; it is refused if a source point is already invalid. Copy Emitter duplicates and Cut Emitter moves an emitter: both start an animated gray preview, click a point to place it, Esc or right-click cancels. During Cut the original circle disappears unless other emitters share that point.
- **Ground Alignment tab:** a schematic 2D profile of the model surfaces against flat ground. The profile and From model exclude particles and, when other surfaces exist, additive effects (an additive-only estimate is marked). Scroll over the profile to adjust `overeof`. With **Include Overeof** off, the tab shows the automatic value used by the engine; **From model** writes an estimate taken from the model surfaces. Exact collisions can support landed aircraft on the active collision shape. Use a matching `collision_shape_wait` when the Wait model changes the contact point.
- **Generate Collision Spheres:** Studio and its MCP fit the same projectile profile. Higher accuracy uses more overlapping spheres to follow the projectile more closely while retaining about `120%` coverage. Single-axis visual spin is included. Detached trails are excluded. A projectile spinning about multiple axes uses a single enclosing sphere.
- **Entity Designer Overwrite:** Ground Alignment, Collision Spheres and Collision Shape are tracked separately. Changing only `overeof` leaves the collision settings as written in the script.
- **Origin marker:** Edit Mode always shows the model's local origin (0, 0, 0) as the exact vanilla faction arrow (`Wireless/TRIANGLE.SKL`), tinted with the active theme's accent color. It shows the unit's world position and the default faction marker anchor. See `collision_shape` for vehicles with a displaced hull. It is a visual indicator only, not interactive or selectable; move the origin with **Set Origin to Model Center** (formerly "Center Model at Origin") or **Set Selection as Origin** (formerly "Center Selection at Origin"). Both apply the same offset to every local vertex, preserving the shape. Both commands keep the model in place on screen while moving the marker to the model bounds center, the selected point or the selection bounds center. Particle previews follow their anchor vertices. Overwrite automatically saves root origin changes to matching loose states in the model folder and its subfolders, including their emitter anchors and sensors. Undo before saving cancels the pending change. Both commands are in the Origin section and in the viewport context menu, including when an emitter anchor is selected.

### Entities and effects

OpenNeoUA Studio resolves Bruch IDs for entity and sector effect previews using the installed script catalog. The entity effect editor preserves the `bruch_id` reference when saving.

- **Entity Designer, Add:** accepts supported effects and routes model, decal and crater keys to their rows. Unknown keys inside `begin_fx` are preserved in the saved text. Several rows (for example `crater_*` with `ground_decal_id`) can be written in one Add. Model, decal and crater keys cannot share an effect with `begin_fx`, `dest_fx` or sound keys; an unknown key or an unknown sound event gets a message that names the key.
- **Buff preview:** a Vehicle born with `buff_id` shows its camera-facing Status Icons above the center of the model and gets the Buff glow (`glow_intensity`, `glow_tint`); Play animates `glow_pulse_seconds` exactly like the game. The Visuals & FX preview hides the icons and glow once the unit is dead.
- **Visuals & FX:** lists existing items or drafts; craters, decals and Death behavior are marked red because vanilla does not support them. Each `begin_fx` row shows its header comment, the number and IDs of its VPs and any BASE or 3DS names. Click an effect in the 3D view to select its row (white border; direct hits take priority); double-click empty space in the preview to deselect every effect; dragging orbits; the unit and hidden effects cannot be clicked. The timeline starts at 0.25x, with a speed menu. The flight altitude starts at 300 for flying units and the weapon preview starts at 300 (an artillery shell uses its arc height). Weapon preview modes: Hits a unit, Hits the ground, and No cluster detonation (enabled only for a weapon with a cluster: it hits the ground with all its own effects and never splits).
- **Crater and Ground decal rows:** values typed in a new effect are transferred to the Crater row. Delete removes the Crater and Ground decal settings from the definition's scripts, `modify_*` blocks included. For cluster weapons put craters on the child that hits the ground: the cluster preview shows them read-only, and a parent's crater applies to its own impact only. On a ground burst the preview lifts the children 25 units, like the engine, so children that land also leave their own ground decals. When a cluster weapon spawns itself, both crater rows share the same settings.
- **Death behavior row (vehicles only):** edits `disable_genesis` and `air_dead` as free text, like the Crater and Ground decal rows; values typed in a new effect are routed here. The death-sequence preview follows them: `air_dead = 1` on a Flyer or UFO model skips the falling wreck and plays the terminal state in place, in mid-air; `disable_genesis = 1` or `at_death` removes the death plasma from the preview (`at_birth` keeps it) (the row's tooltip explains both keys, and a note under the timeline confirms which rule fired). Weapons never show this row; saving either key on a weapon block is refused.
- **Yes/no values:** Studio reads every yes/no form the engine accepts (`1`, `yes`, `true`, `on`, any non-zero number, and their opposites) in effect and Death behavior definitions, and saves scripts in the vanilla `0`/`1` form.
- **Kamikaze payload:** Visuals & FX opens Payload effects to edit the charge effects in place; the menu switches to the carrier model and its destruction sequence. The payload preview also plays the hit sound with its palette flash and shake, and draws the blast sphere.
- **Wireframe Editor:** previews components from other entities or files and saves them as separate files linked to the vehicle or weapon. Right-click a file and choose Copy Path to copy its path.
- **Fire volumes:** for a vertical cone, opposite handles adjust the same symmetric angles.
- **Fire Area spread preview:** The selected firing unit supplies `weapon_spread_xyz`. Each projectile gets a fresh sample on replay or loop restart. Projectile weapons use X/Y aim dispersion. Bombs show the X/Z impact offset for a stationary carrier over flat ground. Continuous laser beams keep their aim.
- **Mortar weapons:** a weapon with `model = artillery_shell` has no Fire Area and no Wireframe Generator tab, since it is only commanded and never boarded. Changing its `model` brings both back.
- **MCP collision shapes:** `studio_generate_collision` runs the Entity Designer's own Generate (same geometry parts, all components selected, chosen quality) on a `new_vehicle` or `new_weapon` and writes `Data/Collisions/<name>.collision`; the result is the same file the Generate button produces.
- **Icon Selector:** the Page list switches between the original H_FINDER page and the OpenNeoUA page (`Graphics/UnitIcons`). New `type_icon` keys are written only to the OpenNeoUA page; the original page and TYPE_NS.FON are never changed. Clicking a cell with no symbol gives it a random free one; Random or the Symbol field change it. File picks an image below Data (`.svg`, `.png`, `.ilbm`, `.iff`) as `type_icon`, and a path typed in Symbol works the same; the preview shows it as the game draws it. The Font Page box shows the path of the page on show. On Original it is the H_FINDER found in the game, fixed. On OpenNeoUA it is the datasheet (`Graphics/UnitIcons/H_FINDER_OpenNeoUA.PNG` and `.FON`, the only files the game reads): Browse checks that a PNG has the same grid as the original icons and copies it there; Create makes an empty one. The OpenNeoUA page can be opened even when the datasheet is missing. A `.FON` next to the chosen PNG is copied too, otherwise the current keys stay. Replaced files keep a `.bak` copy. Cockpit View: with the camera offset disabled, the preview shows no unit.

### Sectors

- **External sectors (Sector Editor, File menu):** Export Sector writes the current sector as a folder (`Data/Models/Sectors/<Name>/<Name>.sector`) or as a `.onua` archive of that folder. Models, skeletons and textures that exist in `Set.BAS` are written by name; your own loose files are copied beside the `.sector`. A folder export also copies the set resources the sector uses into `Original/` (BASE, skeletons, animations, and textures from every installed set under `Original/Textures/SetN/`), so the sector loads in every set; a texture only one set has (also your own `Textures/SetN/` copy) is recoloured for the other sets in their colours. The set's own transitions of the sector's ground (`slurp` lines of its `override.lst`) are written as `slurp` lines, with their BASE, skeletons and recoloured textures in `Original/`. git ignores `Original/` and `.onua` archives never include it. Import Sector opens a `.sector` file or a `.onua` archive (unpacked into `Data/Models/Sectors/<Name>` first) in a free slot for editing. Its own models are never saved into the set: export it again, then clear or wipe the slot before Overwrite Set (the save is refused while a sector still uses them).
- **Map Editor faction abilities:** when the game scripts define special abilities, the Tech tab adds an Abilities category (written as `ability` in `begin_enable`) and the Gems tab adds an Ability effect (`modify_ability`). The compatibility dot of both tabs is then yellow. Without such scripts neither appears, the dots stay green and levels stay unchanged.
- **Map Editor Host AI** presets set eight independent budgets and initial delays. Levels store the values. Editing a preset does not change existing levels. Flak uses `saf_budget` and relocation uses `cpl_budget`.
- **Map Editor and Entity Designer:** building previews and the 3D map show the external sector of a building's `sec_type`, with or without an owner (sector 0 if it cannot load); sector icons and typ_map use sector 0, which the game replaces with the external sector when the level loads. Map > Map Issues lists missing resources and ownership problems; click a row to find its sector.
- **Map icons tab:** the current sector at the five map zooms (own icons where set, vanilla symbols elsewhere). Generate icons draws them from the geometry of the sector's own models (every zoom and damage state); set models keep their vanilla symbol. Load cell icon / Load sector icon take your PNG or SVG; Generate missing icons on export is on by default. Icons go into the `map/` folder of the exported sector.
- **Play:** The Sector Editor opens with playback enabled. Play/Pause keeps the same preview, camera, zoom and selection. All editors share the same Play/Pause button. Play, `>>` and Speed animate the entire sector in the main preview, including every cell's animated textures and emitters. The explicitly selected model preview still plays that model alone. Changing damage state while playing shows each cell's outgoing destruction effects at its sector position; an effect whose FX vehicle is not defined in the scripts is reported in the status bar.
- **Destruction effects:** Definitions shows named effect choices and separate Side X, Forward Z and Height fields. Forward Z is displayed in model-space coordinates; the editor converts it back to the original file axes on save. Preview selected plays that row in the main sector view. Unknown effect IDs are preserved and identified as missing from the scripts.
- **Definitions** follows the model of the selected cell in the current damage state.
- **Buildings tab:** a blinking red `!` beside a turret means it loses its base once spawned: the engine's support ray (vehicle `height` changed by `game.gun_fall_tolerance`, `height` alone when the key is missing or 5) finds no collision of the intact sector below it; hover it for the numbers. Levitating guns and unreadable collisions show no mark. Every building edit, turrets included, is one step of the Sector Editor Undo/Redo; leaving a building with unsaved edits offers Overwrite Building, Discard or Cancel. New Building takes a SET sector or, with External > Browse, a `.sector` file (written as `sec_type = Data/...`); the preview below shows the chosen sector in the active set.
- **MCP:** `export_external_sector` (with `map_icons`, default true) and `import_external_sector` operations of `studio_set_edit` (see `studio_help('sets')`). `sector_map_icons` draws the map icons of an existing .sector into its `Map_Icons/` folder and changes only its `map_icon` lines.

### Gun points

- **Host Stations:** gun points accept only vehicles with `model = gun`, the `unit_*` family included. In Gun Points the Move strength starts at 50.
- **Buildings:** choose Buildings in Entity List; buildings with mounts expose Gun Points. Show Mounted Flak toggles the 3D models while the direction markers stay; Restore Loaded Position restores the script coordinates of the selected mount; Move to 0 / 0 / 0 places it at the model origin. Edits write the vanilla `sbact_*` fields. The Vehicle menu lists only Flak vehicles of the catalog (`model = gun`), so adding a gun point needs at least one Flak. A zero `sbact_vehicle` ends the active list, inherited slots in `modify_building` included.
- **Numeric script output:** Generated numeric fields use at most two decimal places. The Fire Area dead zone is always a whole number, read and saved rounded half up (`.5` and above up, below down). The Fire Area preview and script export share the same output.
- **Briefing Model Settings:** turrets mounted on Host Stations and buildings rotate with the model, in Debriefing mode too.

### Levels

- **Level Info:** Atmosphere selects `atmospheric_effect_id` and shows an approximate animated map preview for visual effects. Filter and Briefing text edit `filter` and `begin_briefing_text`. Studio escapes a briefing line that is only `end`.
- **Locations tab:** red OpenNeoUA-only marker, polygon editing with the chosen map color, text color, Undo/Redo and an animated/audio preview.
- **Launcher integration (`ONUA_DATA`):** when started from the OpenNeoUA Launcher (or with `ONUA_DATA` set), Studio opens that `Data` folder automatically ahead of the remembered installation, falling back to `../Data` next to `OpenNeoUAStudio/` when no installation is saved.
