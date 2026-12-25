"""Timeline simulation behind the FX preview: spawns, flights, falls, clusters, damage marks and VP instances per frame."""

from __future__ import annotations

import math
import random
from dataclasses import dataclass, replace
from entity_designer import crater_preview, decal_smoke
from studio.rendering.particles import (
    EmitterSpec,
    ParticleSprite,
    _emit_particles,
    _rotate_vector,
)
from entity_designer import tracer_noise
from entity_designer.destruction_fx import (
    CONTEXT_VEHICLE,
    CONTEXT_WEAPON,
    CRATER_SOURCE,
    DAMAGE_AREA,
    DAMAGE_DIRECT,
    DAMAGE_DISPLAY_DIVISOR,
    DAMAGE_RATE,
    DAMAGE_FADE_IN_MS,
    DAMAGE_FADE_OUT_MS,
    DAMAGE_MARK_MS,
    DEAD_GRAVITY,
    DamageMark,
    DamageSample,
    DecalProfile,
    DestFx,
    DestFxLine,
    EffectSettings,
    FxBlock,
    FxDocument,
    FxKeyGroup,
    FxSpec,
    IDENTITY,
    IMPACT_PREVIEW_MS,
    LEGACY_DEAD_LIFETIME_MS,
    LEGACY_NESTING_LIMIT,
    LegacyFxVehicle,
    MAX_SHAKES,
    MODE_BRUCH,
    MODE_DECAL,
    MODE_PHYSICAL,
    MODE_VISUAL,
    MOVE_POSITION_FACTOR,
    Matrix3,
    PROFILE_DECAL_SOURCE,
    PreviewItem,
    PreviewTrack,
    SHAKE_FRAME_MS,
    SHAKE_SCAN_FRAMES,
    SIMULATION_STEP_MS,
    SMOKE_PREVIEW_MS,
    ScaleFx,
    ScreenFx,
    ShakeFx,
    SoundEvent,
    VEHICLE_SOUND_EVENTS,
    VisualRef,
    WEAPON_SOUND_EVENTS,
    _mat_mul,
    _random_rotation,
    _rot_y,
    _rot_z,
    interpret_block,
    sound_specs,
    spin_matrix,
    temporal_envelope,
    visual_chain_state,
)
from entity_designer.fx_unit_look import (
    CLUSTER_FLASH_MS,
    CLUSTER_FREE_FLIGHT_MS,
    CLUSTER_MAX_FLIGHT_MS,
    CLUSTER_PREVIEW_LIMIT,
    ClusterSpec,
    DEBUFF_PREVIEW_MS,
    DEBUFF_UNIT_SIZE,
    DECORATION_PERIODIC_PREVIEW_MAX_MS,
    DECORATION_PERIODIC_PREVIEW_MIN_MS,
    DECORATION_PERSISTENT_PREVIEW_MS,
    DELAY_PREVIEW_MAX_MS,
    DebuffSpec,
    MotionSpec,
    PLASMA_PREVIEW_MS,
    PLASMA_SCALE,
    UnitPhases,
    WHITE,
    WeaponDef,
    _Flight,
    _path_position,
    resolved_debuff_id,
)


# Preview events of the Visuals & FX tab.
SEQUENCE_TRIGGER = "sequence"          # vehicle: full death


KAMIKAZE_PAYLOAD_TRIGGER = "kamikaze_payload"


WEAPON_HIT_UNIT = "hit_unit"           # weapon: detonate on a unit


WEAPON_HIT_GROUND = "hit_ground"       # weapon: impact_world on terrain


WEAPON_HIT_GROUND_NO_CLUSTER = "hit_ground_no_cluster"  # same, cluster never splits


SEQUENCE_PREROLL_MS = 120.0


# How long the preview keeps the final model after the last effect ends.
MEGADETH_HOLD_MS = 1200.0


# Weapon flight shown before the impact: a vertical drop above the target.
WEAPON_FLIGHT_MS = 900.0


WEAPON_LAUNCH_HEIGHT = 550.0  # Reference distance for the existing preview speed.


DEFAULT_PROJECTILE_ALTITUDE = 300.0


def _uniform(rng: random.Random, low: float, high: float) -> float:
    return low if low == high else rng.uniform(low, high)


def _randint(rng: random.Random, low: int, high: int) -> int:
    return low if low == high else rng.randint(min(low, high), max(low, high))


def _base_key(ref: VisualRef | None) -> str:
    """BASE path whose emitters a model uses (a 3DS model has none)."""

    return ref.base_path if ref is not None and ref.base_path and not ref.mesh3ds else ""


def _is_drawn(ref: VisualRef | None, vp: int | None = None) -> bool:
    """True when a visual shows something: a VP, or a BASE that replaces it.

    A model given only by ``base_*`` has VP 0 but still runs its own emitters.
    """

    vp = ref.vp if vp is None and ref is not None else (vp or 0)
    return vp > 0 or bool(_base_key(ref))


def _external_paths(ref: VisualRef | None) -> tuple[str, ...]:
    if ref is None:
        return ()
    return tuple(path for path in (ref.mesh3ds, ref.base_path) if path)


def _look_rotation(direction) -> Matrix3:
    """Rotation turning model +Z (UA forward) toward ``direction``."""

    length = math.sqrt(sum(value * value for value in direction)) or 1.0
    forward = tuple(value / length for value in direction)
    up = (0.0, -1.0, 0.0)
    right = (up[1] * forward[2] - up[2] * forward[1],
             up[2] * forward[0] - up[0] * forward[2],
             up[0] * forward[1] - up[1] * forward[0])
    norm = math.sqrt(sum(value * value for value in right))
    if norm < 1e-6:
        # A vertical drop is parallel to the usual up axis.
        up = (0.0, 0.0, 1.0)
        right = (up[1] * forward[2] - up[2] * forward[1],
                 up[2] * forward[0] - up[0] * forward[2],
                 up[0] * forward[1] - up[1] * forward[0])
        norm = math.sqrt(sum(value * value for value in right))
        if norm < 1e-6:
            return IDENTITY
    right = tuple(value / norm for value in right)
    down = (forward[1] * right[2] - forward[2] * right[1],
            forward[2] * right[0] - forward[0] * right[2],
            forward[0] * right[1] - forward[1] * right[0])
    return tuple((right[row], down[row], forward[row]) for row in range(3))


def _cross(a, b) -> tuple[float, float, float]:
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0])


def _tracer_rotation(direction) -> Matrix3:
    """WeaponTracerRotationFromDir: columns are the mesh X, Y and Z axes."""

    hint = (0.0, 1.0, 0.0) if abs(direction[1]) < 0.9 else (1.0, 0.0, 0.0)
    x = _cross(hint, direction)
    norm = math.sqrt(sum(value * value for value in x))
    if norm < 1e-6:
        return IDENTITY
    x = tuple(value / norm for value in x)
    y = _cross(direction, x)
    norm = math.sqrt(sum(value * value for value in y)) or 1.0
    y = tuple(value / norm for value in y)
    return tuple((x[row], y[row], direction[row]) for row in range(3))


@dataclass
class _Fall:
    """Dead-state flight state (NC_STACK_ypabact::Move with flag 1)."""

    position: list[float]
    velocity: list[float]
    mass: float
    airconst: float

    def step(self, dt_s: float) -> None:
        mass = max(self.mass, 1e-6)
        force = [-self.velocity[0] * self.airconst,
                 mass * DEAD_GRAVITY - self.velocity[1] * self.airconst,
                 -self.velocity[2] * self.airconst]
        for axis in range(3):
            self.velocity[axis] += force[axis] * (dt_s / mass)
        speed = math.sqrt(sum(value * value for value in self.velocity))
        if speed > 0.1:
            for axis in range(3):
                self.position[axis] += (
                    self.velocity[axis] * dt_s * MOVE_POSITION_FACTOR)


@dataclass
class _Def:
    """A weapon being simulated: the previewed one or a cluster child."""

    unit: "UnitPhases"
    document: "FxDocument"
    specs: dict
    enabled: set | None = None
    # Source id of its events; None = the index of the item in the document.
    source: int | None = None
    salt: str = ""


class PreviewSimulation:
    """Deterministic preview of one destruction, as the engine plays it.

    ``trigger`` is ``"sequence"`` (vehicle death: normal -> dead +
    air_destroyed + dest_fx death -> wreck fall -> megadeth + destroyed +
    dest_fx megadeth), ``"hit_unit"``/``"hit_ground"`` (weapon flight and
    detonate / impact_world, with launch at the muzzle),
    ``"hit_ground_no_cluster"`` (terrain hit without the cluster split), or one single
    begin_fx/dest_fx trigger.
    Random choices are rolled once per seed so scrubbing always shows the
    same activation. All times are absolute ms.
    """

    def __init__(self, document: FxDocument, context: str, trigger: str, *,
                 seed: int = 1, origin=(0.0, 0.0, 0.0), ground_y: float = 0.0,
                 unit_radius: float = 0.0,
                 legacy_catalog: dict[int, LegacyFxVehicle] | None = None,
                 enabled: set[int] | None = None,
                 unit: UnitPhases | None = None,
                 weapons: dict[int, WeaponDef] | None = None,
                 debuffs: dict[int, DebuffSpec] | None = None,
                 decals: dict[int, DecalProfile] | None = None,
                 craters: bool = True,
                 root_craters: bool = True, child_craters: bool = True,
                 settings: EffectSettings | None = None,
                 shot: tuple[tuple, tuple] | None = None,
                 volley: tuple = ()) -> None:
        self.document = document
        self.context = context
        self.trigger = trigger
        self.seed = seed
        # (launch, target) of a weapon fired from a muzzle instead of dropped
        # from above its target; None keeps the vertical fall.
        self.shot = shot
        # Further (launch, target) projectiles fired together with ``shot``.
        self.volley = tuple(volley)
        self.origin = tuple(origin)
        self.ground_y = ground_y
        self.unit_radius = unit_radius
        self.catalog = legacy_catalog or {}
        self.enabled = enabled
        self.unit = unit or UnitPhases(weapon=context == CONTEXT_WEAPON)
        self.unit = self._unit_with_authored_audio(self.unit, document, enabled)
        self.notes: list[str] = []
        self._events: list[tuple] = []
        self._damage_marks: list[DamageMark] = []
        # Wreck fall [(ms, position, landed)] while air_destroyed blocks are
        # built; physical fragments with follow_carcass copy it.
        self._wreck_path: list[tuple] | None = None
        self._sounds: list[SoundEvent] = []
        self._tracks: list[PreviewTrack] = []
        self._instances: list[VpInstance] | None = None
        self._specs = {
            index: interpret_block(item, context)
            for index, item in enumerate(document.items)
            if isinstance(item, FxBlock)}
        self.weapons = weapons or {}
        self.debuffs = debuffs or {}
        self.decals = decals or {}
        self.craters = craters
        self.root_craters = root_craters
        self.child_craters = child_craters
        self.settings = settings or EffectSettings()
        self._root = _Def(self.unit, document, self._specs, enabled)
        self._cluster_projectiles = 0
        self._no_cluster = trigger == WEAPON_HIT_GROUND_NO_CLUSTER
        if trigger == SEQUENCE_TRIGGER and context == CONTEXT_VEHICLE:
            self._build_vehicle_sequence()
        elif trigger == KAMIKAZE_PAYLOAD_TRIGGER and context == CONTEXT_WEAPON:
            self._build_event("detonate", 0.0, self.origin)
            self._build_event("death", 0.0, self.origin)
            self._build_event("impact_world", 0.0, self.origin)
            self._build_event("megadeth", 0.0, self.origin)
            # The payload dies at the carrier: its "hit" sound (with the pal_hit_* and
            # shk_hit_* flash and shake) and its blast area play like any weapon hit.
            self._add_sound(self.unit.sounds, "hit", 0.0, label="weapon")
            self._add_area_damage(self.unit, self.origin, 0.0)
        elif trigger in (WEAPON_HIT_UNIT, WEAPON_HIT_GROUND, WEAPON_HIT_GROUND_NO_CLUSTER) \
                and context == CONTEXT_WEAPON:
            self._build_weapon_sequence(trigger != WEAPON_HIT_UNIT)
        else:
            self._build_event(trigger, 0.0, self.origin)

    # -- event construction ---------------------------------------------------------

    def _unit_with_authored_audio(self, unit: "UnitPhases", document: FxDocument,
                                  enabled) -> "UnitPhases":
        """Sounds, palette flashes and shakes of the enabled key groups.

        The rows of the effects list own these keys: a hidden row is silent and
        an edited row changes the preview. A document without key groups keeps
        the sounds the unit was built with.
        """

        groups = [(index, item) for index, item in enumerate(document.items)
                  if isinstance(item, FxKeyGroup)]
        if not groups:
            return unit
        values: dict[str, str] = {}
        for index, group in groups:
            if enabled is None or index in enabled:
                values.update(group.values)
        events = WEAPON_SOUND_EVENTS if unit.weapon else VEHICLE_SOUND_EVENTS
        return replace(unit, sounds=sound_specs(values, events))

    def _rng(self, source: int, salt: str) -> random.Random:
        return random.Random(hash((self.seed, source, salt)) & 0xFFFFFFFF)

    def _build_event(self, trigger: str, start: float, origin,
                     prefix: str = "", decals_only: bool = False,
                     definition: "_Def | None" = None,
                     heading: Matrix3 = IDENTITY) -> None:
        """Spawn every enabled item listening to ``trigger`` at ``start``.

        ``decals_only`` skips the document and spawns just the ground decal.
        ``heading`` is the orientation of the emitter (the projectile at its
        launch): visual offsets and models are turned with it, like the engine.
        """

        definition = definition or self._root
        for index, item in enumerate(definition.document.items):
            if decals_only:
                break
            if definition.enabled is not None and index not in definition.enabled:
                continue
            source = index if definition.source is None else definition.source
            rng = self._rng(source, trigger + definition.salt)
            if isinstance(item, FxBlock):
                spec = definition.specs[index]
                if not spec.active or trigger not in spec.trigger.split("|"):
                    continue
                if spec.mode == MODE_VISUAL:
                    self._build_visual(source, spec, rng, start, origin, prefix,
                                       heading)
                elif spec.mode == MODE_BRUCH:
                    self._build_bruch(source, spec, rng, start, origin, prefix)
                else:
                    self._build_physical(source, spec, rng, start, origin, prefix)
            elif isinstance(item, DestFxLine):
                dest = item.parsed
                if dest is None or dest.kind != trigger:
                    continue
                self._build_legacy(source, dest, origin, rng, start, 0,
                                   prefix=prefix)
        self._build_profile_decal(trigger, start, origin, prefix, definition)
        if not decals_only:
            self._build_crater(trigger, start, origin, prefix, definition)

    def _build_crater(self, trigger: str, start: float, origin, prefix: str,
                      definition: "_Def") -> None:
        """The crater a weapon digs where it hits the ground (SpawnTerrainCrater).

        A vehicle digs it under its wreck, at the same moment as its "destroyed"
        ground decal (``MakeDestroyedCrater``).
        The unit-hit preview also calls this on the ground beneath the target.
        Preview ground is always flat, so it is a crater and never a dent.
        """

        unit = definition.unit
        if (not self.craters or (definition.source is None and not self.root_craters)
                or (definition.source is not None and not self.child_craters)
                or unit.crater is None or not unit.ground_marks
                or trigger != ("impact_world" if unit.weapon else "destroyed")):
            return
        rng = self._rng(CRATER_SOURCE, trigger + definition.salt + repr(tuple(origin)))
        shape = crater_preview.roll(unit.crater, rng, origin[0], self.ground_y, origin[2])
        if shape is None:
            return
        self._events.append((CRATER_SOURCE, "crater", start, math.inf, shape))
        self._tracks.append(PreviewTrack(
            CRATER_SOURCE, f"{prefix}Crater", start, start + 4000.0, 0.0, 0.0))

    def _build_profile_decal(self, trigger: str, start: float, origin, prefix: str,
                             definition: "_Def") -> None:
        """The ground decal a unit gets from its ``ground_decal_id`` profile.

        Vehicles spawn it when destroyed, weapons on a terrain impact
        (``ResolveDecalProfileLinks``). A missing profile means no decal.
        """

        unit = definition.unit
        profile = self.decals.get(unit.ground_decal_id)
        if (profile is None or not unit.ground_marks
                or trigger != ("impact_world" if unit.weapon else "destroyed")):
            return
        spec = profile.resolve(trigger, unit.decal_size)
        if spec.size[1] <= 0:
            return
        source = PROFILE_DECAL_SOURCE if definition.source is None else definition.source
        self._build_decal(source, spec, self._rng(source, trigger + definition.salt),
                          start, origin, prefix)

    def _unit_event(self, ref: VisualRef, start: float, end: float, path,
                    label: str, heading: Matrix3 = IDENTITY,
                    main: bool = False, *, motion: MotionSpec | None = None,
                    speed: float = 0.0, frozen_at: float | None = None,
                    unit: "UnitPhases | None" = None, fade_in: int = 0) -> None:
        """Each state gets scale and tint; main states also get rotation and spin."""

        if ref.vp <= 0 and not _external_paths(ref):
            return
        flight = _Flight(path, heading, motion, speed, frozen_at, fade_in)
        self._events.append((-1, "unit", start, end,
                             (ref, flight, label, main, unit or self.unit)))

    # -- sounds ------------------------------------------------------------------------

    def _add_sound(self, sounds: dict, event: str, start: float,
                   end: float | None = None, label: str = "",
                   salt: str = "") -> None:
        """Queue ``event`` of ``sounds``: a loop when ``end`` is given."""

        spec = sounds.get(event)
        if spec is None:
            return
        rng = self._rng(hash((event, label, salt)) & 0xFFFF, "sound")
        self._sounds.append(SoundEvent(
            start, end, spec, event, _randint(rng, *spec.pitch), label))

    @property
    def sound_events(self) -> list[SoundEvent]:
        """Every sound of the preview, in start order."""

        return sorted(self._sounds, key=lambda sound: sound.start)

    def palette_effects_at(self, time_ms: float) -> list[tuple[int, float]]:
        """[(palette slot, strength)] of the flashes active at ``time_ms``."""

        settings = self.settings
        if settings.color_effects <= 0 or settings.num_palfx <= 0:
            return []
        palettes: list[tuple[int, float]] = []
        for sound in self._sounds:
            fx = sound.spec.palette
            if fx is None:
                continue
            strength = _screen_fx_strength(sound, fx, time_ms)
            if strength is not None:
                palettes.append((fx.slot, strength))
        # The engine keeps only the audio.num_palfx strongest flashes.
        palettes.sort(key=lambda entry: -entry[1])
        return palettes[:settings.num_palfx]

    def shake_angles_at(self, time_ms: float) -> tuple[float, float, float]:
        """Turn of the view (radians around X, Y, Z) caused by the shakes now.

        Like the engine: the strongest four shakes add up
        ``rnd * strength * pos`` with a new random ``rnd`` every frame.
        """

        return self._shake_frame(time_ms, int(time_ms // SHAKE_FRAME_MS))

    def shake_angles_between(self, start_ms: float, end_ms: float
                             ) -> tuple[float, float, float]:
        """The strongest shake of the preview frames between two painted frames.

        The engine draws about 60 frames a second; the preview can paint far
        fewer, and a short shake would be missed or look sparse. Every 16 ms
        frame in between is evaluated and the one that turns the view most wins.
        """

        last = int(end_ms // SHAKE_FRAME_MS)
        first = max(int(start_ms // SHAKE_FRAME_MS) + 1, last - SHAKE_SCAN_FRAMES + 1)
        best = (0.0, 0.0, 0.0)
        for frame in range(first, last + 1):
            angles = self._shake_frame(
                min(end_ms, frame * SHAKE_FRAME_MS + SHAKE_FRAME_MS / 2.0), frame)
            if sum(value * value for value in angles) > sum(value * value for value in best):
                best = angles
        return best if any(best) else self._shake_frame(end_ms, last)

    def _shake_frame(self, time_ms: float, frame: int) -> tuple[float, float, float]:
        active = []
        for sound in self._sounds:
            fx = sound.spec.shake
            if fx is None:
                continue
            strength = _shake_strength(sound, fx, time_ms)
            if strength is not None:
                active.append((strength, fx))
        if not active:
            return (0.0, 0.0, 0.0)
        rng = random.Random((self.seed * 1000003 + frame) & 0xFFFFFFFF)
        angles = [0.0, 0.0, 0.0]
        for strength, fx in sorted(active, key=lambda entry: -entry[0])[:MAX_SHAKES]:
            for axis in range(3):
                angles[axis] += rng.uniform(-1.0, 1.0) * strength * fx.pos[axis]
        return tuple(angles)

    # -- particle_fx and weapon tracer --------------------------------------

    def _decoration_window(self, unit: "UnitPhases | None" = None) -> float:
        """Preview time the parent stays active so particles can show up."""

        target = unit or self.unit
        window = 0.0
        rise = getattr(target, "particle_rise", None)
        if rise is not None and (rise[0].mesh3ds or rise[0].base_model or rise[0].pulse_vp > 0):
            window = max(DECORATION_PERSISTENT_PREVIEW_MS, 2500.0)
        deco = target.decoration
        if deco is None or not deco.spawns:
            return window
        if deco.persistent:
            return max(window, DECORATION_PERSISTENT_PREVIEW_MS)
        # Long enough for the first spawn (one interval in) to play out.
        return max(window, min(DECORATION_PERIODIC_PREVIEW_MAX_MS,
                               max(DECORATION_PERIODIC_PREVIEW_MIN_MS,
                                   1.2 * max(deco.interval) + max(deco.duration))))

    def _build_decoration(self, end: float, flight: _Flight,
                          unit: "UnitPhases | None" = None,
                          start: float = 0.0) -> None:
        """UpdateParticleFX: spawns follow the parent until it stops (``end``)."""

        target = unit or self.unit
        rise = getattr(target, "particle_rise", None)
        if rise is not None and end > start:
            smoke, offset = rise
            if smoke.mesh3ds or smoke.base_model or smoke.pulse_vp > 0:
                radius = max(20.0, float(target.overeof)) if target.overeof > 0 else 50.0
                seed = decal_smoke.hash32(1, 0x50465855, 0)
                if decal_smoke.rolls_smoke(smoke, seed):
                    count = decal_smoke.scaled_count(decal_smoke.emitter_count(smoke, seed), radius)
                    if count > 0:
                        real = (int(end - start) + max(0, smoke.fade_out)
                                if smoke.active_time[1] <= 0
                                else decal_smoke.emitter_duration(smoke, seed))
                        if real > 0:
                            self._events.append((
                                -2, "unit_rise_smoke", start, end + smoke.fade_out,
                                (smoke, offset, flight, end, radius, seed, count, real)))
                            self._tracks.append(PreviewTrack(
                                -2, "Particle FX · rise", start, end + smoke.fade_out,
                                float(smoke.fade_in), float(smoke.fade_out)))

        deco = target.decoration
        if deco is None or not deco.spawns or end <= start:
            return
        rng = self._rng(-2, f"decoration{start:.0f}")
        if deco.persistent:
            self._events.append((-2, "decoration", start, end + deco.fade_out,
                                 (deco, deco.offset, flight, end, True)))
            self._tracks.append(PreviewTrack(
                -2, "Particle FX · persistent", start, end + deco.fade_out,
                float(deco.fade_in), float(deco.fade_out)))
            return
        # The first update only arms the timer: the first spawn comes one
        # random interval after the parent appears.
        spawn = start + float(_randint(rng, *deco.interval))
        spawned = 0
        while spawn < end and spawned < 256:
            for _ in range(_randint(rng, *deco.count)):
                offset = tuple(
                    base + _uniform(rng, -deco.random_pos, deco.random_pos)
                    for base in deco.offset)
                dur = float(_randint(rng, *deco.duration))
                self._events.append((
                    -2, "decoration", spawn, min(spawn + dur, end),
                    (deco, offset, flight, end, False)))
                spawned += 1
            spawn += float(_randint(rng, *deco.interval))
        if spawned:
            self._tracks.append(PreviewTrack(
                -2, f"Decoration × {spawned}", start, end,
                float(deco.fade_in), float(deco.fade_out)))

    def _build_tracer(self, end: float, flight: _Flight,
                      unit: "UnitPhases | None" = None,
                      start: float = 0.0) -> None:
        """The mesh tracer exists only while the projectile flies."""

        tracer = (unit or self.unit).tracer
        if tracer is not None and end > start:
            self._events.append((-3, "tracer", start, end, (tracer, flight)))

    def _tracer_items(self, payload, time_ms: float) -> list[PreviewItem]:
        """RenderWeaponTracer: the last ``size_z`` of the head's path, in pieces."""

        spec, flight = payload

        def head_at(moment: float):
            position, rotation = flight.pose(moment)
            return tuple(a + b for a, b in zip(
                position, _rotate_vector(rotation, spec.pos)))

        # Head positions, newest first. A straight flight needs only its two
        # ends; chaos motion is sampled like the engine (every 16 ms).
        chain = [head_at(time_ms)]
        step = 16.0 if flight.motion is not None else max(time_ms, 1.0)
        moment, length = time_ms, 0.0
        while moment > 0 and length < spec.size_z and len(chain) < 321:
            moment = max(0.0, moment - step)
            chain.append(head_at(moment))
            length += math.dist(chain[-1], chain[-2])
        segments = []
        remaining = spec.size_z
        for newer, older in zip(chain, chain[1:]):
            span = math.dist(newer, older)
            if span <= 0.01:
                continue
            take = min(span, remaining)
            direction = tuple((n - o) / span for n, o in zip(newer, older))
            segments.append((tuple(n - d * take for n, d in zip(newer, direction)),
                             newer, take, direction))
            remaining -= take
            if remaining <= 0.01:
                break
        visible = sum(segment[2] for segment in segments)
        if visible <= 0.01:
            return []
        head_x = spec.size_x if spec.head_size is None else spec.head_size
        head_y = spec.size_y if spec.head_size is None else spec.head_size
        tail_x = spec.size_x if spec.tail_size is None else spec.tail_size
        tail_y = spec.size_y if spec.tail_size is None else spec.tail_size
        tint_head = spec.tint_head or spec.tint
        tint_tail = spec.tint_tail or spec.tint
        tapered = (abs(head_x - tail_x) > 1e-4 or abs(head_y - tail_y) > 1e-4
                   or tint_head != tint_tail)
        pulse = 1.0
        if spec.pulse_rate > 0 and spec.pulse_speed > 0:
            pulse = max(0.1, 1.0 + math.sin(
                time_ms * 0.001 * spec.pulse_speed * 2.0 * math.pi)
                * min(0.9, spec.pulse_rate * 0.1))
        glow = min(1.0, spec.glow_rate * 0.1)
        label = "tracer " + spec.mesh.replace("\\", "/").rsplit("/", 1)[-1]
        items = []
        done = 0.0
        for start, end, take, direction in segments:
            head_factor = 1.0 - done / visible
            tail_factor = 1.0 - (done + take) / visible
            done += take
            u0, u1 = max(0.0, min(tail_factor, head_factor)), min(1.0, max(tail_factor, head_factor))
            span = max(0.0001, u1 - u0)
            wanted = 1
            if tapered:
                wanted = max(wanted, math.ceil(12.0 * span))
            if spec.noise_rate > 0:
                wanted = max(wanted, math.ceil(24.0 * span))
            pieces = max(1, min(wanted, 8))
            vector = tuple(e - s0 for s0, e in zip(start, end))

            def part_point(local, factor):
                base = tuple(s0 + v * local for s0, v in zip(start, vector))
                shift = tracer_noise.noise_offset(vector, base, spec.noise_rate, factor)
                return tuple(b + n for b, n in zip(base, shift))

            for index in range(pieces):
                low, high = index / pieces, (index + 1) / pieces
                part_low = u0 + (u1 - u0) * low
                part_high = u0 + (u1 - u0) * high
                piece_start = part_point(low, part_low)
                piece_end = part_point(high, part_high)
                length = math.dist(piece_start, piece_end)
                if length <= 0.01:
                    continue
                factor = (part_low + part_high) * 0.5
                size_x = (tail_x + (head_x - tail_x) * factor) * pulse
                size_y = (tail_y + (head_y - tail_y) * factor) * pulse
                if size_x <= 0.01 and size_y <= 0.01:
                    continue
                piece_dir = tuple((e - s0) / length for s0, e in zip(piece_start, piece_end))
                basis = _tracer_rotation(piece_dir)
                center = tuple((a + b) * 0.5 for a, b in zip(piece_start, piece_end))
                tint = tuple(round(a + (b - a) * factor)
                             for a, b in zip(tint_tail, tint_head))
                for additive, alpha in ((False, 1.0), (True, glow)):
                    if alpha <= 0:
                        continue
                    items.append(PreviewItem(
                        -3, "tracer", 0, center, basis,
                        (size_x, size_y, length), alpha, tint, label,
                        (spec.mesh,), additive))
        return items

    def _build_plasma(self, start: float, position) -> None:
        """DEATH2 of a vehicle: the genesis VP appears and shrinks away."""

        unit = self.unit
        if unit.weapon:
            return
        if unit.disable_genesis in ("1", "at_death"):
            self.notes.append(f"disable_genesis = {unit.disable_genesis}: no death plasma.")
            return
        if unit.genesis.vp <= 0 and not _external_paths(unit.genesis):
            return
        end = start + min(unit.plasma_ms, PLASMA_PREVIEW_MS)
        self._events.append((-1, "plasma", start, end,
                             (unit.genesis, tuple(position), unit.plasma_ms,
                              unit.maxrot)))
        self._tracks.append(PreviewTrack(
            -1, "Unit · genesis plasma", start, end, approximate=True))

    def _build_vehicle_sequence(self) -> None:
        unit = self.unit
        death = max(SEQUENCE_PREROLL_MS, self._decoration_window())
        # The ground rule (tank/car) dies at altitude 0; air_dead keeps the flyer's
        # altitude, since DEATH2 plays in place, in mid-air.
        grounded = not unit.weapon and unit.model.casefold() in ("tank", "car")
        air_dead_flyer = unit.flies and unit.air_dead
        altitude = 0.0 if grounded else max(0.0, unit.altitude)
        kill = (self.origin[0], self.origin[1] - altitude, self.origin[2])
        self._unit_event(unit.normal, 0.0, death, [(0.0, kill, False)],
                         "normal", main=True)
        self._build_decoration(death, _Flight([(0.0, kill, False)]))
        sounds = unit.sounds
        self._add_sound(sounds, "normal", 0.0, death, "unit")
        if grounded:
            # Tank/car (engine rule): SetState(DEAD) becomes DEATH2 immediately,
            # with no falling wreck.
            land_ms, landed = death, kill
            self.notes.append(
                f"model = {unit.model}: straight to megadeth, no dead model, "
                "no air_destroyed and no dest_fx death (engine rule).")
        else:
            if unit.is_gun:
                # Every gun dies on its mount (engine rule): airexplode set and
                # DEATH2 at once, no falling wreck, no explode sound.
                land_ms, landed = death, kill
            elif air_dead_flyer:
                # air_dead only cuts the falling-wreck time short (CrashOrLand):
                # SetState(DEAD) still fires air_destroyed/dest_fx death and the
                # airexplode sound at the moment of death like any flying unit;
                # DEATH2 just follows right away instead of after landing.
                land_ms, landed = death, kill
                self.notes.append(
                    "air_dead = 1: DEATH2 plays right away in mid-air, no falling "
                    "wreck. air_destroyed and dest_fx death still play at death, "
                    "same as any flying unit.")
            else:
                # Dead wrecks fall without air resistance: CrashOrLand sets
                # _airconst = 0 for non-inline dead vehicles.
                fall = _Fall(list(kill), [0.0, 0.0, 0.0], 1.0, 0.0)
                path = self._record_path(fall, LEGACY_DEAD_LIFETIME_MS,
                                         max(unit.overeof, 0.0))
                shifted = [(death + ms, position, flag)
                           for ms, position, flag in path]
                land_ms, landed = shifted[-1][0], shifted[-1][1]
                self._wreck_path = shifted
            self._build_event("air_destroyed", death, kill, "Air · ")
            self._wreck_path = None
            self._build_event("death", death, kill, "Death · ")
            if unit.is_gun or (unit.flies and altitude > 0):
                self._add_sound(sounds, "airexplode", death, label="unit")
            if not (unit.is_gun or air_dead_flyer):
                self._add_sound(sounds, "goingdown", death, land_ms, "unit")
                self._add_sound(sounds, "crashland", land_ms, label="unit")
                self._unit_event(unit.dead, death, land_ms, shifted, "dead")
                if land_ms > death + 1.0:
                    self._tracks.append(PreviewTrack(
                        -1, "Unit · wreck falls", death, land_ms, approximate=True))
        ground = (landed[0], self.origin[1], landed[2])
        self._build_event("destroyed", land_ms, ground, "Ground · ")
        self._build_event("megadeth", land_ms, ground, "Mega · ")
        if not unit.is_gun:
            self._add_sound(sounds, "explode", land_ms, label="unit")
        self._build_plasma(land_ms, landed)
        hold_end = max(self.duration, land_ms) + MEGADETH_HOLD_MS
        self._unit_event(unit.megadeth, land_ms, hold_end,
                         [(land_ms, landed, True)], "megadeth")
        self._tracks.insert(0, PreviewTrack(
            -1, "Unit · killed", death, land_ms,
            marks=(land_ms,) if land_ms > death else ()))

    def _flight_ms(self, height: float) -> float:
        """Time a projectile needs to cover ``height`` (its flight length)."""

        unit = self.unit
        # Constant speed: a higher launch point takes proportionally longer.
        impact = max(WEAPON_FLIGHT_MS * height / WEAPON_LAUNCH_HEIGHT,
                     self._decoration_window())
        if unit.fixed_speed > 0:
            impact = max(height / (unit.fixed_speed * 0.001), 300.0,
                         self._decoration_window())
        cluster = None if self._no_cluster else unit.cluster
        if cluster is not None and cluster.trigger_time > 0:
            # A cluster that splits in flight needs a flight long enough.
            impact = max(impact, cluster.trigger_time * 1.3)
        return impact

    def _build_weapon_sequence(self, hit_ground: bool) -> None:
        unit = self.unit
        if self.shot is not None:
            launch, target = self.shot
            # The flight length stands in for the fall height in the timing below.
            height = max(math.dist(launch, target), 1.0)
        else:
            height = unit.altitude if unit.altitude > 0 else DEFAULT_PROJECTILE_ALTITUDE
            target = (self.origin[0],
                      self.ground_y if hit_ground else self.origin[1],
                      self.origin[2])
            launch = (target[0], target[1] - height, target[2])
        stop = self._build_flight(self._root, 0.0, launch, target,
                                  self._flight_ms(height),
                                  hit_ground=hit_ground, generation=0, root=True)
        for extra_launch, extra_target in self.volley:
            self._build_flight(
                self._root, 0.0, extra_launch, extra_target,
                self._flight_ms(max(math.dist(extra_launch, extra_target), 1.0)),
                hit_ground=hit_ground, generation=0, root=False)
        self._tracks.insert(0, PreviewTrack(
            -1, "Projectile flight", 0.0, stop, marks=(stop,)))
        if unit.tracer is not None:
            self._tracks.insert(1, PreviewTrack(-3, "Mesh tracer", 0.0, stop))

    def _build_flight(self, definition: "_Def", start: float, launch, target,
                      end: float, *, hit_ground: bool, generation: int,
                      root: bool) -> float:
        """One projectile from ``launch`` (at ``start``) to ``target`` (at ``end``).

        Returns the time it stops: its split time when a cluster splits it in
        flight, else its impact time.
        """

        unit = definition.unit
        heading = tuple(t - l for t, l in zip(target, launch))
        look = _look_rotation(heading)
        speed = math.dist(launch, target) / max((end - start) * 0.001, 1e-3)
        path = [(start, launch, False), (end, target, True)]
        flight = _Flight(path, look, unit.motion, speed)
        cluster = self._cluster_of(definition, generation)
        split = (start + cluster.trigger_time
                 if cluster is not None and 0 < cluster.trigger_time
                 and start + cluster.trigger_time < end else None)
        stop = end if split is None else split
        who = "weapon" if root else f"cluster{definition.salt}"
        if unit.laser is not None:
            # A laser is a beam from the muzzle to the contact, not a projectile.
            self._build_laser(unit, launch, target, look, start, end)
        else:
            self._unit_event(unit.normal, start, stop, path, "normal", look,
                             main=True, motion=unit.motion, speed=speed,
                             unit=unit,
                             # A short preview fall still ends fully faded in.
                             fade_in=min(unit.artillery_transfer_fade[0], int(end - start)))
        self._build_event("launch", start, launch, "Launch · ", definition=definition,
                          heading=look)
        self._add_sound(unit.sounds, "launch", start, label=who, salt=definition.salt)
        if root:
            self._add_sound(unit.sounds, "launch_player", start, label=who,
                            salt=definition.salt)
        self._add_sound(unit.sounds, "normal", start, stop, who, definition.salt)
        self._build_decoration(stop, flight, unit, start)
        self._build_tracer(stop, flight, unit, start)
        if split is not None:
            # The projectile is replaced by its children: no impact effects.
            # Like the engine (_position), children and flash start from the real
            # path point, not from the render-only chaos offset of the parent.
            position = _path_position(path, split)
            self._spawn_cluster(cluster, definition, position, look, split,
                                speed, generation)
            return stop
        blast = end
        if not hit_ground:
            self._hit_unit_effects(unit, target, end)
            self._add_direct_damage(unit, target, end)
            if unit.delay_time > 0 and unit.laser is None:
                # delay_time: the projectile sticks to the unit and explodes later.
                blast = end + min(float(unit.delay_time), DELAY_PREVIEW_MAX_MS)
                self._unit_event(unit.normal, end, blast, [(end, target, True)],
                                 "attached", look, main=True, unit=unit)
                if root:
                    self.notes.append(
                        f"delay_time: the weapon sticks to the unit and "
                        f"detonates {unit.delay_time} ms after the hit.")
        self._add_sound(unit.sounds, "hit", blast, label=who, salt=definition.salt)
        end = blast
        self._add_area_damage(unit, target, end)
        if hit_ground:
            # DEATH2: vp_megadeth, impact_world chain, dest_fx megadeth.
            self._build_event("impact_world", end, target, "Ground hit · ",
                              definition=definition)
            self._build_event("megadeth", end, target, "Mega · ",
                              definition=definition)
            final, label = unit.megadeth, "megadeth"
        else:
            # DEAD: vp_dead, detonate chain, dest_fx death.
            self._build_event("detonate", end, target, "Unit hit · ",
                              definition=definition)
            self._build_event("death", end, target, "Death · ",
                              definition=definition)
            if root:
                # The engine spawns ground decals only on terrain hits. They
                # are previewed here too so they can be checked without
                # switching mode.
                before = len(self._events)
                self._build_event("impact_world", end,
                                  (target[0], self.ground_y, target[2]),
                                  "Preview · ", decals_only=True)
                if len(self._events) > before:
                    self.notes.append(
                        "Hits a unit: the ground decal is shown for preview "
                        "only. The engine spawns it when the weapon hits the "
                        "terrain.")
                before = len(self._events)
                self._build_crater("impact_world", end, target,
                                   "Preview · ", definition)
                if len(self._events) > before:
                    self.notes.append(
                        "Hits a unit: the ground crater is shown for preview only.")
            final, label = unit.dead, "dead"
        # The projectile's visual motion stays frozen on its last pose.
        self._unit_event(final, end, end + IMPACT_PREVIEW_MS,
                         [(end, target, True)], label, look,
                         motion=unit.motion, speed=speed, frozen_at=end,
                         unit=unit)
        if cluster is not None and cluster.trigger_time <= 0:
            # trigger_time 0: the split happens on impact.
            self._spawn_cluster(cluster, definition, target, look, end, speed,
                                generation, ground_burst=hit_ground)
        return stop

    # -- damage overlay ----------------------------------------------------------------------

    def _add_direct_damage(self, unit: "UnitPhases", position, at: float) -> None:
        """Damage of the hit itself. Only a unit takes it (a ground hit has none)."""

        if unit.energy_per_second > 0:
            if unit.laser is None:
                self._damage_marks.append(DamageMark(
                    DAMAGE_RATE, tuple(position), at,
                    unit.energy_per_second / DAMAGE_DISPLAY_DIVISOR))
        elif unit.laser is None and unit.energy > 0:
            self._damage_marks.append(DamageMark(
                DAMAGE_DIRECT, tuple(position), at,
                unit.energy / DAMAGE_DISPLAY_DIVISOR))

    def _add_area_damage(self, unit: "UnitPhases", position, at: float) -> None:
        """Blast sphere at the detonation, like the F9 blast ring of the engine."""

        if unit.laser is None and unit.blast_radius > 0 and unit.blast_energy > 0:
            self._damage_marks.append(DamageMark(
                DAMAGE_AREA, tuple(position), at,
                unit.blast_energy / DAMAGE_DISPLAY_DIVISOR, unit.blast_radius))

    def damage_at(self, time_ms: float) -> list[DamageSample]:
        """Damage marks alive at ``time_ms``, with their fade in / fade out."""

        samples = []
        for mark in self._damage_marks:
            age = time_ms - mark.start
            if age < 0 or age >= DAMAGE_MARK_MS:
                continue
            alpha = min(1.0, age / DAMAGE_FADE_IN_MS,
                        (DAMAGE_MARK_MS - age) / DAMAGE_FADE_OUT_MS)
            samples.append(DamageSample(mark, max(0.0, alpha), age))
        return samples

    # -- laser beam and debuffs --------------------------------------------------------------

    def _build_laser(self, unit: "UnitPhases", launch, target, look: Matrix3,
                     start: float, end: float) -> None:
        """Beam from the muzzle to the contact, for the whole flight time."""

        spec = unit.laser
        length = math.dist(launch, target)
        if length <= 0.01:
            return
        if unit.energy_per_second > 0:
            self._damage_marks.append(DamageMark(
                DAMAGE_RATE, tuple(target), start,
                unit.energy_per_second / DAMAGE_DISPLAY_DIVISOR))
        # Legacy beam: normal-state models every ``spacing`` units.
        count = min(120, int(length // spec.spacing) + 1)
        positions = [tuple(l + (t - l) * ((index + 0.5) * spec.spacing / length)
                           for l, t in zip(launch, target))
                     for index in range(count)
                     if (index + 0.5) * spec.spacing <= length]
        if positions and (unit.normal.vp > 0 or _external_paths(unit.normal)):
            self._events.append((-1, "laser", start, end,
                                 (unit.normal, positions, look, unit)))

    def _hit_unit_effects(self, unit: "UnitPhases", position, at: float) -> None:
        """Debuffs a hit unit shows (debuff_id, delay_time_debuff_id).

        Like the engine, blast_debuff_id reaches the struck unit only without debuff_id.
        """

        direct = resolved_debuff_id(unit.debuff_id, unit.debuff_name, self.debuffs)
        blast = resolved_debuff_id(unit.blast_debuff_id, unit.blast_debuff_name, self.debuffs)
        for name, found in ((unit.debuff_name, direct), (unit.blast_debuff_name, blast)):
            note = f"debuff {name} is not in the loaded game scripts."
            if name and found < 0 and note not in self.notes:
                self.notes.append(note)
        if direct < 0 and blast > 0 and unit.blast_radius > 0:
            direct = blast
        for debuff_id in dict.fromkeys((direct, unit.delay_debuff_id)):
            if debuff_id < 0:
                continue
            spec = self.debuffs.get(debuff_id)
            if spec is None:
                note = f"debuff {debuff_id} is not in the loaded game scripts."
                if note not in self.notes:
                    self.notes.append(note)
                continue
            self._spawn_debuff(spec, position, at)

    def _spawn_debuff(self, spec: DebuffSpec, position, at: float) -> None:
        """Debuff visuals: once on the hit and again at every tick."""

        window = min(float(spec.duration) if spec.duration > 0 else DEBUFF_PREVIEW_MS,
                     DEBUFF_PREVIEW_MS)
        lifetime = float(max(1000, min(5000, spec.tick_time + 100)))
        rng = self._rng(-5, f"debuff{spec.debuff_id}{at:.0f}")
        radius = spec.max_offset * (DEBUFF_UNIT_SIZE / 100.0
                                    if spec.offset_percent else 1.0)
        times = [0.0]
        while spec.tick_time > 0 and times[-1] + spec.tick_time < window and len(times) < 40:
            times.append(times[-1] + spec.tick_time)
        visuals = [VisualRef(vp=vp) for vp in spec.vps]
        if spec.mesh3ds:
            visuals.append(VisualRef(mesh3ds=spec.mesh3ds))
        if spec.mesh_base:
            visuals.append(VisualRef(base_path=spec.mesh_base))
        for tick in times:
            for ref in visuals:
                offset = tuple(_uniform(rng, -radius, radius) for _ in range(3))
                self._events.append((-5, "debuff", at + tick, at + tick + lifetime,
                                     (ref, tuple(p + o for p, o in zip(position, offset)),
                                      spec)))
        if visuals:
            self._tracks.append(PreviewTrack(
                -5, f"Debuff {spec.debuff_id} · {spec.tick_time or 'once'} ms",
                at, at + window))
        if spec.sound is not None:
            loop_end = at + window if spec.tick_time <= 0 else None
            for tick in ([0.0] if loop_end else times):
                self._add_sound({"debuff": spec.sound}, "debuff", at + tick, loop_end,
                                "debuff", f"{spec.debuff_id}")

    # -- weapon clusters ------------------------------------------------------------------

    def _cluster_of(self, definition: "_Def", generation: int):
        """The cluster ``definition`` may split with at this generation."""

        spec = definition.unit.cluster
        if spec is None or self._no_cluster:
            return None
        if generation > 0 and (spec.generations <= 0
                               or generation + 1 > spec.generations):
            return None
        if spec.weapon_id not in self.weapons:
            note = (f"cluster_weapon_id {spec.weapon_id} is not in the loaded "
                    "game catalog.")
            if note not in self.notes:
                self.notes.append(note)
            return None
        return spec

    def _cluster_direction(self, rng, look: Matrix3, spec: ClusterSpec,
                           index: int, total: int):
        """Direction of one child: parent heading, cluster angles, then spread."""

        forward = tuple(look[row][2] for row in range(3))
        direction = forward
        if spec.horizontal is not None or spec.vertical is not None:
            h_low, h_high = sorted(spec.horizontal or (0.0, 0.0))
            v_low, v_high = sorted(spec.vertical or (0.0, 0.0))
            if spec.horizontal is not None and abs(h_high - h_low - 360.0) <= 0.001:
                yaw = h_low + index / total * 360.0
            elif spec.horizontal is not None:
                yaw = rng.uniform(h_low, h_high)
            else:
                yaw = 0.0
            pitch = rng.uniform(v_low, v_high) if spec.vertical is not None else 0.0
            yaw, pitch = math.radians(yaw), math.radians(pitch)
            local = (math.sin(yaw) * math.cos(pitch), math.sin(pitch),
                     math.cos(yaw) * math.cos(pitch))
            direction = _rotate_vector(look, local)
        spread_x, spread_y = spec.spread
        if spread_x > 0 or spread_y > 0:
            length = math.sqrt(sum(v * v for v in direction)) or 1.0
            aim = tuple(v / length for v in direction)
            right = tuple(look[row][0] for row in range(3))
            dot = sum(a * r for a, r in zip(aim, right))
            right = tuple(r - a * dot for r, a in zip(right, aim))
            norm = math.sqrt(sum(v * v for v in right))
            if norm > 1e-3:
                right = tuple(v / norm for v in right)
                up = _cross(aim, right)
                shift_x = rng.uniform(-1.0, 1.0) * math.tan(math.radians(spread_x))
                shift_y = rng.uniform(-1.0, 1.0) * math.tan(math.radians(spread_y))
                aim = tuple(a + r * shift_x + u * shift_y
                            for a, r, u in zip(aim, right, up))
                length = math.sqrt(sum(v * v for v in aim)) or 1.0
                direction = tuple(v / length for v in aim)
        length = math.sqrt(sum(v * v for v in direction)) or 1.0
        return tuple(v / length for v in direction)

    def _spawn_cluster(self, spec: ClusterSpec, parent: "_Def", position,
                       look: Matrix3, at: float, speed: float,
                       generation: int, *, ground_burst: bool = False) -> None:
        """TryClusterSplit: the flash, the sound and the child projectiles."""

        child = self.weapons.get(spec.weapon_id)
        if child is None:
            return
        rng = self._rng(-4 - generation, f"cluster{at:.0f}{parent.salt}")
        total = _randint(rng, *spec.count)
        position = tuple(position)
        if spec.visual.vp > 0 or _external_paths(spec.visual):
            self._events.append((-3, "cluster", at, at + CLUSTER_FLASH_MS,
                                 (spec.visual, position, look)))
        if ground_burst:
            # Like the engine, children leave the surface instead of starting inside it.
            position = (position[0], self.ground_y - 25.0, position[2])
        if spec.sound is not None:
            self._add_sound({"cluster": spec.sound}, "cluster", at,
                            label="cluster", salt=parent.salt)
        specs = {index: interpret_block(item, CONTEXT_WEAPON)
                 for index, item in enumerate(child.document.items)
                 if isinstance(item, FxBlock)}
        # Children use the speed of the previewed projectile, scaled by how
        # much faster or slower their weapon is.
        ratio = (child.unit.start_speed / parent.unit.start_speed
                 if child.unit.start_speed > 0 and parent.unit.start_speed > 0
                 else 1.0)
        child_speed = max(speed * ratio, 1.0)
        saved_tracks, self._tracks = self._tracks, []
        last = at
        spawned = 0
        for index in range(total):
            if self._cluster_projectiles >= CLUSTER_PREVIEW_LIMIT:
                break
            self._cluster_projectiles += 1
            spawned += 1
            direction = self._cluster_direction(rng, look, spec, index, total)
            # Descending children fall to the ground; others are followed
            # for a short while and burst in the air.
            hit_ground = direction[1] > 0.05 and position[1] < self.ground_y - 1.0
            distance = ((self.ground_y - position[1]) / direction[1] if hit_ground
                        else child_speed * CLUSTER_FREE_FLIGHT_MS * 0.001)
            flight_ms = min(distance / child_speed * 1000.0, CLUSTER_MAX_FLIGHT_MS)
            if flight_ms < distance / child_speed * 1000.0:
                distance, hit_ground = child_speed * flight_ms * 0.001, False
            target = tuple(p + d * distance for p, d in zip(position, direction))
            if hit_ground:
                target = (target[0], self.ground_y, target[2])
            definition = _Def(child.unit, child.document, specs, None, -4,
                              f"-{generation}-{index}-{at:.0f}")
            last = max(last, self._build_flight(
                definition, at, position, target, at + max(flight_ms, 50.0),
                hit_ground=hit_ground, generation=generation + 1, root=False))
        # Rows of clusters that split again stay; the children's own effect
        # rows would only clutter the timeline.
        nested = [track for track in self._tracks if track.source == -4]
        crater_tracks = [track for track in self._tracks if track.source == CRATER_SOURCE]
        self._tracks = saved_tracks + nested
        if crater_tracks:
            self._tracks.append(PreviewTrack(
                CRATER_SOURCE, "Cluster craters", min(track.start for track in crater_tracks),
                max(track.end for track in crater_tracks)))
        if spawned:
            self._tracks.append(PreviewTrack(
                -4, f"Cluster × {spawned} · weapon {spec.weapon_id}", at, last))

    def _build_visual(self, source, spec, rng, start, origin, prefix,
                      heading: Matrix3 = IDENTITY) -> None:
        count = _randint(rng, *spec.count)
        for _ in range(count):
            offset = tuple(_uniform(rng, low, high)
                           for low, high in zip(spec.offset_min, spec.offset_max))
            if heading is not IDENTITY:
                # SpawnChainFX: pos + rot.Transform(offset), model turned by rot.
                offset = tuple(sum(heading[row][k] * offset[k] for k in range(3))
                               for row in range(3))
            position = tuple(o + d for o, d in zip(origin, offset))
            rotation = _mat_mul(heading, _random_rotation(rng, spec.random_rotation))
            self._events.append((source, MODE_VISUAL, start,
                                 start + spec.duration,
                                 (spec, position, rotation)))
        slices = len(spec.visuals)
        marks = tuple(start + spec.duration * index / slices
                      for index in range(1, slices))
        self._tracks.append(PreviewTrack(
            source, f"{prefix}Visual × {count}", start,
            start + spec.duration, float(spec.fade_in), float(spec.fade_out),
            marks))

    def _build_bruch(self, source, spec, rng, start, origin, prefix) -> None:
        profile = self.catalog.get(spec.bruch_id)
        if profile and profile.bruch_effects:
            for part in profile.bruch_effects:
                effect = replace(part, count=spec.count, offset_min=spec.offset_min,
                                 offset_max=spec.offset_max, launch_min=spec.launch_min,
                                 launch_max=spec.launch_max,
                                 random_rotation=spec.random_rotation)
                if part.mode == MODE_VISUAL:
                    self._build_visual(source, effect, rng, start, origin, prefix)
                else:
                    self._build_physical(source, effect, rng, start, origin, prefix)
        else:
            fallback = replace(spec, physical_vehicle=spec.bruch_id)
            self._build_physical(source, fallback, rng, start, origin, prefix)

    def _build_physical(self, source, spec, rng, start, origin, prefix) -> None:
        count = _randint(rng, *spec.count)
        if spec.physical_vehicle > 0:
            # Legacy physical_vehicle path: identical to a dest_fx spawn.
            for _ in range(count):
                offset = tuple(
                    _uniform(rng, low, high)
                    for low, high in zip(spec.offset_min, spec.offset_max))
                dest = DestFx("death", spec.physical_vehicle, *offset)
                launch = tuple(_uniform(rng, low, high)
                               for low, high in zip(spec.launch_min, spec.launch_max)) if spec.has_launch else None
                self._build_legacy(source, dest, origin, rng, start, 0,
                                   random_rotation=spec.random_rotation,
                                   prefix=prefix, launch=launch)
            return
        end_max = start
        for _ in range(count):
            launch = [_uniform(rng, low, high)
                      for low, high in zip(spec.launch_min, spec.launch_max)]
            speed = math.sqrt(sum(value * value for value in launch))
            if speed > 0.001 and spec.mass > 0:
                impulse = spec.force / spec.mass
                launch = [value + value / speed * impulse for value in launch]
            vp, impact = 0, 0
            if spec.vp_models:
                pick = _randint(rng, 0, len(spec.vp_models) - 1)
                vp = spec.vp_models[pick]
                if len(spec.vp_impacts) == len(spec.vp_models):
                    impact = spec.vp_impacts[pick]
            elif len(spec.vp_impacts) == 1:
                impact = spec.vp_impacts[0]
            lifetime = float(_randint(rng, *spec.lifetime))
            rotation = _random_rotation(rng, spec.random_rotation)
            wreck = self._wreck_path
            event_spec = spec
            if spec.follow_carcass and wreck and len(wreck) > 1:
                # follow_carcass: the fragment copies the falling wreck until
                # the wreck lands, so it has no spin of its own.
                path = [(ms - start, position, landed)
                        for ms, position, landed in wreck if ms >= start]
                event_spec = replace(spec, maxrot=0.0)
            else:
                # Inline fragments keep their authored air resistance.
                position = [base + _uniform(rng, low, high)
                            for base, low, high in zip(origin, spec.offset_min, spec.offset_max)]
                fall = _Fall(position, launch, spec.mass, spec.airconst)
                path = self._record_path(fall, lifetime, max(spec.radius, 0.0))
            land_ms, final = start + path[-1][0], path[-1][1]
            self._events.append((source, MODE_PHYSICAL, start, land_ms,
                                 (event_spec, vp, path, rotation)))
            # Fragments are born dead: normal once, goingdown while they fly,
            # explode when they end.
            fragment = f"fragment {source}"
            salt = f"{start:.0f}-{len(self._events)}"
            self._add_sound(spec.sounds, "normal", start, label=fragment, salt=salt)
            self._add_sound(spec.sounds, "goingdown", start, land_ms,
                            fragment, salt)
            self._add_sound(spec.sounds, "explode", land_ms, label=fragment,
                            salt=salt)
            end = land_ms
            if impact > 0:
                self._events.append((
                    source, "impact", land_ms, land_ms + IMPACT_PREVIEW_MS,
                    (impact, final, spec.visual_scale, spec.physical_tint)))
                end = land_ms + IMPACT_PREVIEW_MS
            end_max = max(end_max, end)
        self._tracks.append(PreviewTrack(
            source, f"{prefix}Physical × {count}", start, end_max,
            approximate=True))

    def _record_path(self, fall: _Fall, lifetime: float, clearance: float):
        """Sample one dead flight every step: [(ms, position, landed)].

        DeadTimeUpdate splits each frame into three Move sub-steps; the
        flight ends on ground contact or when its lifetime expires. A
        fragment that never lands is followed for 8 s in the preview.
        """

        path = [(0.0, tuple(fall.position), False)]
        elapsed = 0.0
        limit = min(lifetime, 8000.0)
        while elapsed < limit:
            step = min(SIMULATION_STEP_MS, limit - elapsed)
            for _ in range(3):
                fall.step(step / 3000.0)
            elapsed += step
            # Ground contact counts only while descending (UA +Y is down),
            # so fragments launched upward from near the ground take off.
            landed = (fall.velocity[1] > 0.0
                      and fall.position[1] + clearance >= self.ground_y)
            if landed:
                fall.position[1] = self.ground_y - clearance
            path.append((elapsed, tuple(fall.position), landed))
            if landed:
                break
        return path

    def _build_decal(self, source, spec, rng, start, origin, prefix) -> None:
        size = _uniform(rng, *spec.size)
        stretch_x = _uniform(rng, *spec.stretch_x)
        stretch_z = _uniform(rng, *spec.stretch_z)
        angle = rng.uniform(0.0, 2.0 * math.pi) if spec.random_rotation else 0.0
        edge = (float(_randint(rng, int(spec.edge_fade[0]), int(spec.edge_fade[1])))
                if spec.edge_fade[0] != spec.edge_fade[1] else spec.edge_fade[0])
        end = math.inf if spec.permanent else start + float(spec.duration)
        position = (origin[0], self.ground_y, origin[2])
        self._events.append((source, MODE_DECAL, start, end,
                             (spec, position, angle, size * stretch_x,
                              size * stretch_z, edge)))
        shown_end = end if math.isfinite(end) else start + max(4000.0, spec.fade_in)
        self._tracks.append(PreviewTrack(
            source, f"{prefix}Ground decal", start, shown_end,
            float(spec.fade_in), float(spec.fade_out)))
        if spec.smoke is not None:
            self._build_decal_smoke(source, spec.smoke, rng, start, position,
                                    0.5 * math.hypot(size * stretch_x, size * stretch_z),
                                    prefix, end)

    def _build_decal_smoke(self, source, smoke, rng, start, position, radius,
                           prefix, decal_end) -> None:
        seed = rng.getrandbits(24)
        if not decal_smoke.rolls_smoke(smoke, seed):
            return
        count = decal_smoke.scaled_count(decal_smoke.emitter_count(smoke, seed), radius)
        real = decal_smoke.emitter_duration(smoke, seed)
        retrigger = decal_smoke.retrigger_interval(smoke, seed)
        # effect_count only matters for rise; ground_pulse flashes ignore it.
        if not decal_smoke.emits(smoke) or real <= 0 or (
                smoke.mode == decal_smoke.MODE_RISE and count <= 0):
            return
        if retrigger > 0:
            # The effect restarts until the decal ends; the preview shows a window.
            shown_end = min(decal_end, start + SMOKE_PREVIEW_MS)
        else:
            shown_end = start + min(float(real), SMOKE_PREVIEW_MS)
        shown = max(0.0, shown_end - start)
        self._events.append((source, "decal_smoke", start, shown_end,
                             (smoke, position, radius, seed, count, real)))
        self._tracks.append(PreviewTrack(
            source, f"{prefix}Decal smoke", start, shown_end,
            float(smoke.fade_in), float(smoke.fade_out) if real <= shown else 0.0,
            approximate=real > shown or retrigger > 0))
        if retrigger > 0 and (math.isinf(decal_end) or decal_end > shown_end + 0.5):
            self.notes.append(
                f"Decal smoke restarts every {retrigger / 1000:.1f} s; the "
                f"preview plays its first {shown / 1000:.0f} s.")
        elif real > shown:
            self.notes.append(
                f"Decal smoke lasts {real / 1000:.0f} s in the engine; the "
                f"preview plays its first {shown / 1000:.0f} s.")

    def _build_legacy(self, source, dest, origin, rng, start, depth, *,
                      random_rotation: bool = False,
                      radius: float | None = None, prefix: str = "",
                      launch: tuple[float, ...] | None = None) -> None:
        vehicle = self.catalog.get(dest.vehicle_id)
        if vehicle is None:
            self.notes.append(
                f"dest_fx vehicle {dest.vehicle_id} is not in the loaded "
                "game catalog.")
            return
        if vehicle.bruch_effects:
            velocity = (dest.x, dest.y, dest.z) if launch is None else launch
            emission = FxSpec(MODE_BRUCH, "", True, (), random_rotation=random_rotation,
                              launch_min=velocity, launch_max=velocity, has_launch=True,
                              bruch_id=dest.vehicle_id)
            self._build_bruch(source, emission, rng, start, origin, prefix)
            return
        radius = self.unit_radius if radius is None else radius
        offset = (dest.x, dest.y, dest.z)
        length = math.sqrt(sum(value * value for value in offset))
        position = list(origin)
        # StartDestFX: the offset is a direction scaled to the unit radius,
        # applied only to units larger than 31.
        if radius > 31.0 and length > 0.1:
            position = [o + value / length * radius
                        for o, value in zip(origin, offset)]
        rotation = _random_rotation(rng, random_rotation)
        scale_fx = vehicle.scale_fx
        label = (f"{prefix}{dest.kind} → {vehicle.name or 'vehicle'} "
                 f"{vehicle.vehicle_id}")
        if scale_fx is not None and scale_fx.vps and scale_fx.duration > 0:
            # Scale-effect vehicles stay at their spawn point
            # (CrashOrLand__sub0 replaces the movement step).
            self._events.append((source, "scale_fx", start,
                                 start + scale_fx.duration,
                                 (scale_fx, tuple(position), rotation,
                                  vehicle.maxrot)))
            fx_end = start + scale_fx.duration
            salt = f"{start:.0f}-{len(self._events)}"
            self._add_sound(vehicle.sounds, "goingdown", start, fx_end, label, salt)
            self._add_sound(vehicle.sounds, "explode", fx_end, label=label, salt=salt)
            marks = tuple(start + scale_fx.duration * index / len(scale_fx.vps)
                          for index in range(1, len(scale_fx.vps)))
            self._tracks.append(PreviewTrack(
                source, f"{label} (scale_fx)", start,
                start + scale_fx.duration, marks=marks))
            return
        # No scale_fx: the FX vehicle falls with vp_dead (no air resistance
        # for dead non-inline vehicles), then shows its megadeth VP and
        # triggers its own megadeth dest_fx chain.
        if dest.accel:
            self.notes.append(
                "dest_fx accel adds the unit's flight speed; the preview "
                "unit is static.")
        fall = _Fall(position, list(offset if launch is None else launch), vehicle.mass, 0.0)
        path = self._record_path(fall, LEGACY_DEAD_LIFETIME_MS,
                                 max(vehicle.radius, 0.0))
        land_ms = start + path[-1][0]
        final = path[-1][1]
        shifted = [(start + ms, pos, landed) for ms, pos, landed in path]
        salt = f"{start:.0f}-{len(self._events)}"
        self._add_sound(vehicle.sounds, "goingdown", start, land_ms, label, salt)
        self._add_sound(vehicle.sounds, "explode", land_ms, label=label, salt=salt)
        self._events.append((source, "legacy", start, land_ms,
                             (vehicle.vp_dead, shifted, rotation)))
        end = land_ms
        if vehicle.vp_megadeth > 0:
            self._events.append((source, "impact", land_ms,
                                 land_ms + IMPACT_PREVIEW_MS,
                                 (vehicle.vp_megadeth, final, 1.0, None)))
            end = land_ms + IMPACT_PREVIEW_MS
        self._tracks.append(PreviewTrack(
            source, label, start, end, approximate=True))
        if depth + 1 < LEGACY_NESTING_LIMIT:
            for child in vehicle.dest_fx:
                if child.kind == "megadeth":
                    self._build_legacy(source, child, final, rng, land_ms,
                                       depth + 1, radius=vehicle.radius,
                                       prefix=prefix)

    # -- sampling -----------------------------------------------------------------------

    @property
    def tracks(self) -> list[PreviewTrack]:
        return list(self._tracks)

    @property
    def duration(self) -> float:
        ends = [end for _source, kind, _start, end, _payload in self._events
                if math.isfinite(end) and kind != "unit"]
        ends += [track.end for track in self._tracks if math.isfinite(track.end)]
        return max(ends, default=0.0)

    @property
    def shows_unit(self) -> bool:
        """True when the unit is drawn through its own phase items."""

        return any(kind == "unit" for _s, kind, _a, _b, _p in self._events)

    @property
    def unit_death_ms(self) -> float | None:
        """Moment the vehicle stops being the living unit; None for weapons."""

        if self.unit.weapon:
            return None
        for _source, kind, _start, end, payload in self._events:
            if kind == "unit" and len(payload) >= 3 and payload[2] == "normal":
                return float(end)
        return None

    def items_at(self, time_ms: float) -> list[PreviewItem]:
        items: list[PreviewItem] = []
        for source, kind, start, end, payload in self._events:
            if time_ms < start or time_ms >= end:
                continue
            age = time_ms - start
            if kind == MODE_VISUAL:
                spec, position, rotation = payload
                index, size, alpha, spin = visual_chain_state(spec, age)
                visual = spec.visuals[index]
                items.append(PreviewItem(
                    source, kind, visual.vp, position,
                    _mat_mul(rotation, spin), (size, size, size), alpha,
                    visual.tint, visual.label, _external_paths(visual)))
            elif kind == MODE_PHYSICAL:
                spec, vp, path, rotation = payload
                position = _path_position(path, age)
                turn = _rot_y(spec.maxrot * age * 0.001)
                scale = spec.visual_scale
                items.append(PreviewItem(
                    source, kind, vp, position, _mat_mul(turn, rotation),
                    (scale, scale, scale), 1.0, spec.physical_tint,
                    f"VP {vp}", _external_paths(spec.physical_model)))
            elif kind == "impact":
                vp, position, scale, tint = payload
                items.append(PreviewItem(
                    source, "impact", vp, position, IDENTITY,
                    (scale, scale, scale), 1.0, tint, f"impact VP {vp}"))
            elif kind == "scale_fx":
                scale_fx, position, rotation, maxrot = payload
                size = _scale_fx_size(scale_fx, age)
                count = len(scale_fx.vps)
                index = min(int(age * count / scale_fx.duration), count - 1)
                turn = _rot_y(maxrot * age * 0.001)
                items.append(PreviewItem(
                    source, "legacy", scale_fx.vps[index], position,
                    _mat_mul(turn, rotation), (size, size, size), 1.0, None,
                    f"scale_fx VP {scale_fx.vps[index]}"))
            elif kind == "legacy":
                vp, path, rotation = payload
                position = _path_position(path, time_ms)
                items.append(PreviewItem(
                    source, "legacy", vp, position, rotation,
                    (1.0, 1.0, 1.0), 1.0, None, f"vp_dead {vp}"))
            elif kind == "unit":
                ref, flight, label, main, owner = payload
                position, heading = flight.pose(time_ms)
                scale_matrix = tuple(tuple(owner.scale[row] if row == col else 0.0
                                           for col in range(3)) for row in range(3))
                rotation = _mat_mul(heading, owner.visual_matrix(time_ms) if main else scale_matrix)
                tint = owner.tint
                items.append(PreviewItem(
                    -1, "unit", ref.vp, position,
                    rotation, (1.0, 1.0, 1.0), temporal_envelope(age, end - start, flight.fade_in, 0),
                    None if tint in (None, WHITE) else tint,
                    f"{label} · {ref.label}", _external_paths(ref)))
            elif kind == "plasma":
                ref, position, total, maxrot = payload
                size = _plasma_scale(total, age)
                tint = self.unit.tint
                items.append(PreviewItem(
                    -1, "plasma", ref.vp, position,
                    _rot_y(maxrot * 2.0 * age * 0.001), tuple(size * value for value in self.unit.scale), 1.0,
                    None if tint in (None, WHITE) else tint,
                    f"genesis plasma · {ref.label}", _external_paths(ref)))
            elif kind == "decoration":
                deco = payload[0]
                alpha = _decoration_alpha(payload, start, time_ms, trail=False)
                position, heading = _decoration_pose(payload, time_ms)
                items.append(PreviewItem(
                    -2, "decoration", deco.visual.vp, position,
                    _mat_mul(heading, spin_matrix(deco.spin, age)),
                    deco.scale, alpha,
                    None if deco.tint == WHITE else deco.tint,
                    f"decoration · {deco.visual.label}",
                    _external_paths(deco.visual)))
            elif kind == "laser":
                ref, positions, heading, owner = payload
                tint = owner.tint
                rotation = _mat_mul(heading, owner.visual_matrix(time_ms))
                for index, position in enumerate(positions):
                    distance = (index + 0.5) * owner.laser.spacing
                    total = len(positions) * owner.laser.spacing
                    alpha = min(1.0,
                                distance / owner.laser.fade_in if owner.laser.fade_in > 0 else 1.0,
                                (total-distance) / owner.laser.fade_out if owner.laser.fade_out > 0 else 1.0)
                    items.append(PreviewItem(
                        -1, "laser", ref.vp, position, rotation, (1.0, 1.0, 1.0), alpha,
                        None if tint in (None, WHITE) else tint, "laser beam", _external_paths(ref)))
            elif kind == "debuff":
                ref, position, spec = payload
                age = time_ms - start
                items.append(PreviewItem(
                    -5, "debuff", ref.vp, position, IDENTITY,
                    (spec.scale,) * 3, 1.0,
                    None if spec.tint == WHITE else spec.tint,
                    f"debuff {spec.debuff_id} · {ref.label}", _external_paths(ref)))
            elif kind == "cluster":
                ref, position, heading = payload
                items.append(PreviewItem(
                    -4, "cluster", ref.vp, position, heading, (1.0, 1.0, 1.0),
                    1.0, None, f"cluster · {ref.label}", _external_paths(ref)))
            elif kind == "tracer":
                items.extend(self._tracer_items(payload, time_ms))
            elif kind == "crater":
                shape = payload
                items.append(PreviewItem(
                    source, "crater", 0, (shape.x, shape.y, shape.z), IDENTITY,
                    (shape.radius, shape.depth, shape.rim), 1.0, None, "crater"))
            elif kind == MODE_DECAL:
                spec, position, angle, width, depth, edge = payload
                alpha = temporal_envelope(
                    age, 0.0 if spec.permanent else spec.duration,
                    spec.fade_in, spec.fade_out)
                items.append(PreviewItem(
                    source, MODE_DECAL, 0, position, _rot_y(angle),
                    (1.0, 1.0, 1.0), alpha, spec.decal_tint, "decal",
                    texture=spec.texture, decal_size=(width, depth),
                    decal_edge_fade=edge))
            elif kind == "decal_smoke":
                smoke, position, radius, seed, count, real = payload
                # Like the engine: no valid mode or no model, nothing is drawn.
                if not decal_smoke.emits(smoke):
                    continue
                state = decal_smoke.activation(smoke, seed, age)
                if state is None:
                    continue
                cycle_age, active = state
                if smoke.mode == decal_smoke.MODE_GROUND_PULSE:
                    cycle, cycle_start, interval = decal_smoke.pulse_cycle(
                        smoke, seed, cycle_age)
                    elapsed = cycle_age - cycle_start
                    life = min(smoke.pulse_time, interval)
                    if elapsed < life:
                        angle = 2.0 * math.pi * decal_smoke.hash_unit(
                            decal_smoke.hash32(seed, cycle, 0x454c4543))
                        spread = smoke.spread * 0.01 * radius
                        pos = (position[0] + math.cos(angle) * spread,
                               position[1] - decal_smoke.GROUND_LIFT,
                               position[2] + math.sin(angle) * spread)
                        scale = smoke.mesh_scale * radius / 50.0
                        items.append(PreviewItem(
                            source, "visual", smoke.pulse_vp,
                            pos, _rot_z(angle), (scale,) * 3,
                            temporal_envelope(elapsed, life, 10, life / 2),
                            smoke.tint, "decal mesh pulse",
                            tuple(path for path in (smoke.mesh3ds, smoke.base_model) if path)))
                    continue
                gain = smoke.intensity * 0.01 * smoke.tint[3] / 255.0
                for slot in range(count):
                    puff = decal_smoke.evaluate(
                        smoke, radius, seed, count, active, slot, cycle_age)
                    if puff is None:
                        continue
                    shade = min(1.0, (0.85 + 0.5 * puff.phase) * puff.shade)
                    rgb = tuple(int(round(min(255.0, value * shade)))
                                for value in smoke.tint[:3])
                    if smoke.mesh3ds:
                        items.append(PreviewItem(
                            source, kind, 0,
                            tuple(base + offset for base, offset
                                  in zip(position, puff.offset)),
                            IDENTITY, (puff.size,) * 3,
                            min(1.0, puff.alpha * gain), (*rgb, 255), "smoke",
                            (smoke.mesh3ds,)))
                    else:
                        items.append(PreviewItem(
                            source, "visual", smoke.pulse_vp,
                            tuple(base + offset for base, offset
                                  in zip(position, puff.offset)),
                            IDENTITY, (puff.size / 50.0,) * 3,
                            min(1.0, puff.alpha * gain), (*rgb, 255), "smoke",
                            (smoke.base_model,) if smoke.base_model else ()))
            elif kind == "unit_rise_smoke":
                smoke, local_offset, flight, window_end, radius, seed, count, real = payload
                if not (smoke.mesh3ds or smoke.base_model or smoke.pulse_vp > 0):
                    continue
                if smoke.active_time[1] <= 0:
                    cycle_age, active = age, real
                else:
                    state = decal_smoke.activation(smoke, seed, age)
                    if state is None:
                        continue
                    cycle_age, active = state
                gain = smoke.intensity * 0.01 * smoke.tint[3] / 255.0
                avg_period = max(200.0, 0.5 * (smoke.puff_time[0] + smoke.puff_time[1]))
                for slot in range(count):
                    puff = decal_smoke.evaluate(
                        smoke, radius, seed, count, active, slot, cycle_age)
                    if puff is None:
                        continue
                    birth_ms = max(start, min(window_end, time_ms - puff.phase * avg_period))
                    u_pos, u_rot = flight.pose(birth_ms)
                    origin = tuple(p + o for p, o in zip(u_pos, _rotate_vector(u_rot, local_offset)))
                    pos = tuple(base + offset for base, offset in zip(origin, puff.offset))
                    shade = min(1.0, (0.85 + 0.5 * puff.phase) * puff.shade)
                    rgb = tuple(int(round(min(255.0, value * shade)))
                                for value in smoke.tint[:3])
                    if smoke.mesh3ds:
                        items.append(PreviewItem(
                            source, "decal_smoke", 0, pos, IDENTITY, (puff.size,) * 3,
                            min(1.0, puff.alpha * gain), (*rgb, 255), "particle_fx rise",
                            (smoke.mesh3ds,)))
                    else:
                        items.append(PreviewItem(
                            source, "visual", smoke.pulse_vp, pos, IDENTITY, (puff.size / 50.0,) * 3,
                            min(1.0, puff.alpha * gain), (*rgb, 255), "particle_fx rise",
                            (smoke.base_model,) if smoke.base_model else ()))
        return items

    def extent(self, samples: int = 16) -> tuple[tuple, float] | None:
        """Center and radius covering every item over the whole timeline."""

        length = self.duration
        points = []
        for step in range(samples + 1):
            time_ms = length * step / samples if length > 0 else 0.0
            for item in self.items_at(time_ms):
                if item.kind == MODE_DECAL:
                    reach = 0.5 * max(item.decal_size)
                elif item.kind == "crater":
                    reach = item.scale[0] * crater_preview.REACH
                elif item.kind == "tracer":
                    reach = 0.5 * item.scale[2]
                elif item.kind == "decal_smoke":
                    reach = 0.5 * item.scale[0]
                else:
                    reach = 60.0 * max(item.scale)
                points.append((item.position, reach))
        if not points:
            return None
        lows = [min(p[axis] - r for p, r in points) for axis in range(3)]
        highs = [max(p[axis] + r for p, r in points) for axis in range(3)]
        center = tuple((low + high) * 0.5 for low, high in zip(lows, highs))
        radius = max(high - low for low, high in zip(lows, highs)) * 0.5
        return center, max(radius, 50.0)

    # -- particle emitters ------------------------------------------------------------

    def vp_instances(self) -> list["VpInstance"]:
        """Every VP render instance with its lifetime and motion.

        Each one is what the engine keeps as one ``GenRenderInstance``: a
        visual chain slot, a fragment, an impact VP, a scale_fx slot or a
        unit phase. Its particle emitters run while it exists.
        """

        if self._instances is None:
            self._instances = []
            for source, kind, start, end, payload in self._events:
                self._instances.extend(_instances_for_event(
                    source, kind, start, end, payload, self.unit))
        return self._instances

    def emitter_keys(self) -> set:
        """Every emitter key (VP, or (BASE path, VP)) of the instances of this preview."""

        return {instance.emitter_key for instance in self.vp_instances()}

    def particles_at(self, time_ms: float,
                     emitters: dict[object, list["EmitterSpec"]],
                     limit: int = 6000) -> list["ParticleSprite"]:
        """Every live particle of every emitter VP at ``time_ms``."""

        sprites: list[ParticleSprite] = []
        for index, instance in enumerate(self.vp_instances()):
            if instance.start > time_ms:
                continue
            for emitter_index, emitter in enumerate(emitters.get(instance.emitter_key, ())):
                if instance.trail[2] != 1.0:
                    emitter = replace(emitter, lifetime=max(
                        1, int(emitter.lifetime * instance.trail[2])))
                _emit_particles(sprites, instance, index, emitter_index,
                                emitter, time_ms, self.seed, limit)
                if len(sprites) >= limit:
                    return sprites
        return sprites


class VpInstance:
    """Lifetime, motion and look of one rendered VP instance."""

    def __init__(self, source: int, vp: int, start: float, end: float, *,
                 position, scale, rotation: Matrix3 = IDENTITY,
                 tint=None, alpha=None, trail=(1.0, 1.0, 1.0),
                 base_path: str = "", fade_additive: bool = False) -> None:
        self.source = source
        # Engine tintAlphaAffectsAdditive: only vp_trail_* particle controls
        # let the fade dim additive particles; begin_fx particles ignore it.
        self.fade_additive = fade_additive
        # BASE file drawn instead of the VP (base_*): its own particle.class
        # emitters run, not the ones of the SET VP.
        self.base_path = base_path
        # vp_trail_scale: X/Y size of the particles, Z their lifetime.
        self.trail = trail
        self.vp = vp
        self.start = start
        self.end = end
        self._position = position
        self._scale = scale
        self.rotation = rotation
        self.tint = tint
        self._alpha = alpha

    @property
    def emitter_key(self):
        """Where the emitters come from: the VP, or (BASE path, VP) with the VP as fallback."""
        return (self.base_path, self.vp) if self.base_path else self.vp

    def position(self, time_ms: float):
        return self._position(time_ms) if callable(self._position) else self._position

    def scale(self, time_ms: float):
        return self._scale(time_ms) if callable(self._scale) else self._scale

    def alpha(self, time_ms: float) -> float:
        return self._alpha(time_ms) if callable(self._alpha) else 1.0


def _plasma_scale(total_ms: float, age_ms: float) -> float:
    """sb_0x4874c4: scale follows the square root of the remaining plasma time."""

    return math.sqrt(max(0.0, total_ms - age_ms) / max(total_ms, 1.0)) * PLASMA_SCALE


def _fade_factor(sound: SoundEvent, duration: float, time_ms: float,
                 fade: tuple[int, int]) -> float:
    """pal_/shk_<event>_fade_inout: SFX_EffectTemporalFactor of the engine.

    A one-shot fades over the length of its package; a loop has no end, so only
    its fade-in applies.
    """

    if fade[0] <= 0 and fade[1] <= 0:
        return 1.0
    return temporal_envelope(
        time_ms - sound.start, 0.0 if sound.loops else float(duration),
        float(fade[0]), float(fade[1]))


def _screen_fx_strength(sound: SoundEvent, fx: ScreenFx, time_ms: float):
    """Strength of a palette package at ``time_ms``, None when over."""

    age = time_ms - sound.start
    if age < 0:
        return None
    if sound.loops:
        strength = fx.mag0 if time_ms < sound.end else None
    elif fx.time <= 0 or age > fx.time:
        return None
    else:
        strength = fx.mag0 + (fx.mag1 - fx.mag0) * age / fx.time
    if strength is None:
        return None
    return strength * _fade_factor(sound, fx.time, time_ms, fx.fade)


def _shake_strength(sound: SoundEvent, fx: ShakeFx, time_ms: float):
    """Strength of a shake package at ``time_ms``, None when over."""

    age = time_ms - sound.start
    if age < 0:
        return None
    if sound.loops:
        strength = fx.mag0 if time_ms < sound.end else None
    elif fx.time <= 0 or age > fx.time:
        return None
    else:
        strength = fx.mag0 + (fx.mag1 - fx.mag0) * age / fx.time
    if strength is None:
        return None
    return strength * _fade_factor(sound, fx.time, time_ms, fx.fade)


def _decoration_pose(payload, time_ms: float):
    """(position, rotation): the parent pose plus the rotated local offset.

    Once the parent stopped the decoration stays where it was left.
    """

    _deco, local, flight, window_end, _persistent = payload
    position, rotation = flight.pose(min(time_ms, window_end))
    offset = _rotate_vector(rotation, local)
    return tuple(p + o for p, o in zip(position, offset)), rotation


def _decoration_alpha(payload, start: float, time_ms: float, *, trail: bool) -> float:
    """Fade of the model (or of its VP particles when ``trail``)."""

    deco, _local, _flight, window_end, persistent = payload
    fade_in = deco.trail_fade_in if trail else deco.fade_in
    fade_out = deco.trail_fade_out if trail else deco.fade_out
    if not persistent:
        return temporal_envelope(time_ms - start, float(deco.duration[0]), fade_in, fade_out)
    # Persistent: fades in once, then out when the parent stops.
    alpha = temporal_envelope(time_ms - start, 0.0, fade_in, 0.0)
    if time_ms > window_end and fade_out > 0:
        alpha *= max(0.0, 1.0 - (time_ms - window_end) / fade_out)
    return alpha


def _instances_for_event(source, kind, start, end, payload, unit=None):
    if kind == "decoration":
        deco = payload[0]
        if deco.visual.vp <= 0:
            return []
        return [VpInstance(
            source, deco.visual.vp, start, end,
            position=lambda time_ms, payload=payload:
                _decoration_pose(payload, time_ms)[0],
            scale=deco.scale, rotation=payload[2].heading,
            tint=None if deco.trail_tint == WHITE else deco.trail_tint,
            alpha=lambda time_ms, payload=payload, start=start:
                _decoration_alpha(payload, start, time_ms, trail=True),
            trail=deco.trail_scale, fade_additive=True)]
    if kind == "cluster":
        ref, position, heading = payload
        return [VpInstance(source, ref.vp, start, end, position=position,
                           scale=(1.0, 1.0, 1.0), rotation=heading,
                           base_path=_base_key(ref))] if _is_drawn(ref) else []
    if kind == "plasma":
        ref, position, total, _maxrot = payload
        if not _is_drawn(ref):
            return []
        return [VpInstance(
            source, ref.vp, start, end, position=position,
            scale=lambda time_ms, total=total, start=start:
                (_plasma_scale(total, time_ms - start),) * 3,
            tint=None if unit is None or unit.tint in (None, WHITE) else unit.tint,
            base_path=_base_key(ref))]
    if kind == MODE_VISUAL:
        spec, position, rotation = payload
        count = len(spec.visuals)
        slice_ms = spec.duration / count

        def scale_at(time_ms, spec=spec, start=start):
            size = visual_chain_state(spec, time_ms - start)[1]
            return (size, size, size)

        def alpha_at(time_ms, spec=spec, start=start):
            return visual_chain_state(spec, time_ms - start)[2]

        return [VpInstance(source, visual.vp, start + index * slice_ms,
                           start + (index + 1) * slice_ms, position=position,
                           scale=scale_at, rotation=rotation, tint=visual.tint,
                           alpha=alpha_at, base_path=_base_key(visual))
                for index, visual in enumerate(spec.visuals) if _is_drawn(visual)]
    if kind == MODE_PHYSICAL:
        spec, vp, path, rotation = payload
        scale = (spec.visual_scale,) * 3
        return [VpInstance(
            source, vp, start, end,
            position=lambda time_ms, path=path, start=start:
                _path_position(path, time_ms - start),
            scale=scale, rotation=rotation, tint=spec.physical_tint,
            base_path=_base_key(spec.physical_model))] \
            if _is_drawn(spec.physical_model, vp) else []
    if kind == "impact":
        vp, position, scale, tint = payload
        return [VpInstance(source, vp, start, end, position=position,
                           scale=(scale,) * 3, tint=tint)]
    if kind == "scale_fx":
        scale_fx, position, rotation, _maxrot = payload
        count = len(scale_fx.vps)
        slice_ms = scale_fx.duration / count

        def scale_at(time_ms, scale_fx=scale_fx, start=start):
            size = _scale_fx_size(scale_fx, time_ms - start)
            return (size, size, size)

        return [VpInstance(source, vp, start + index * slice_ms,
                           start + (index + 1) * slice_ms, position=position,
                           scale=scale_at, rotation=rotation)
                for index, vp in enumerate(scale_fx.vps)]
    if kind in ("legacy", "unit"):
        tint, trail, base_path = None, (1.0, 1.0, 1.0), ""
        if kind == "unit":
            # The main model's matrix already carries its preview scale.
            ref, flight, _label, main, owner = payload
            unit = owner
            vp = ref.vp
            base_path = _base_key(ref)
            path, heading = flight.path, flight.heading
            scale_matrix = (tuple(tuple(unit.scale[row] if row == col else 0.0
                                        for col in range(3)) for row in range(3))
                            if unit is not None else IDENTITY)
            rotation = _mat_mul(heading, unit.transform if main and unit is not None else scale_matrix)
            if unit is not None:
                tint = unit.particle_tint(main)
                tint = None if tint in (None, WHITE) else tint
                if unit.weapon and main:
                    trail = unit.trail_scale
        else:
            vp, path, rotation = payload
        position = ((lambda time_ms, flight=flight: flight.pose(time_ms)[0])
                    if kind == "unit" else
                    (lambda time_ms, path=path: _path_position(path, time_ms)))
        return [VpInstance(
            source, vp, start, end, position=position,
            scale=(1.0, 1.0, 1.0), rotation=rotation, tint=tint,
            trail=trail, base_path=base_path)] if vp > 0 or base_path else []
    return []


def _scale_fx_size(scale_fx: ScaleFx, age_ms: float) -> float:
    """Integrate CrashOrLand__sub0: speed += accel*dt; scale += speed*dt."""

    size = scale_fx.start
    speed = scale_fx.speed
    elapsed = 0.0
    while elapsed < age_ms:
        step = min(SIMULATION_STEP_MS, age_ms - elapsed)
        dt = step / 1000.0
        speed += scale_fx.accel * dt
        size += speed * dt
        elapsed += step
    return size
