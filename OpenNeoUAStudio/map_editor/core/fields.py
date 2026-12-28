"""OpenNeoUA atmospheric-effect profiles and the particle motion used by the map preview.

Parsing follows the engine (parsers_world.cpp, AtmosphericFXProfileParser) and the motion follows
yw_fx.cpp (UpdateAtmosphericFX): meshes drift with their own velocity and are replaced when they
expire or leave the volume. Studio spreads that volume over the whole map instead of the viewer.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

from studio.exchange.portable import find_existing_path

from .script_catalog import script_texts
from .three_ds import read_3ds

MAX_COUNT = 8192
# Upper bound for the particles Studio spawns to cover a large map at the game density.
MAX_MAP_COUNT = 4000
FALLBACK_LIFETIME_MS = 1000


@dataclass
class AtmosphericEffectProfile:
    id: int
    name: str = ''
    vp: int = 0
    path_3ds: str = ''
    base: str = ''
    count: int = 0
    spawn_radius: tuple = (0.0, 0.0, 0.0)
    spawn_offset: tuple = (0.0, 0.0, 0.0)
    lifetime: tuple = (0, 0)
    velocity: tuple = (0.0, 0.0, 0.0)
    velocity_random: tuple = (0.0, 0.0, 0.0)
    scale: tuple = (1.0, 1.0, 1.0)
    spin: tuple = (0.0, 0.0, 0.0)
    fade: tuple = (0, 0)
    tint: tuple = (1.0, 1.0, 1.0, 1.0)
    weather: str = ''
    gust: float = 0.0
    sound: str = ''
    volume: int = 100

    @property
    def label(self) -> str:
        return f'{self.id} - {self.name}' if self.name else str(self.id)


def _tuple(value: str, count: int, convert=float, separator='|'):
    parts = value.split(separator)
    if len(parts) != count:
        return None
    try:
        result = tuple(convert(part) for part in parts)
    except ValueError:
        return None
    return result if all(math.isfinite(v) for v in result) else None


def _tint(value: str):
    parts = value.split('|')
    if len(parts) not in (3, 4):
        return None
    try:
        numbers = [int(part) for part in parts]
    except ValueError:
        return None
    numbers += [255] * (4 - len(numbers))
    return tuple(max(0, min(255, n)) / 255 for n in numbers)


def _finish(profile: AtmosphericEffectProfile):
    """Accept model profiles, weather profiles, and sound-only profiles."""
    visual = profile.vp > 0 or profile.path_3ds or profile.base
    if not visual and not profile.weather and profile.sound:
        profile.count = 0
    elif not visual or profile.count <= 0:
        return None
    profile.count = min(max(0, profile.count), MAX_COUNT if profile.weather else 512)
    if profile.weather:
        if any(v <= 0 for v in profile.spawn_radius):
            return None
        profile.spawn_radius = tuple(max(1.0, min(4000.0, v)) for v in profile.spawn_radius)
    low, high = profile.lifetime
    if low <= 0 and high <= 0:
        low = high = FALLBACK_LIFETIME_MS
    elif low <= 0:
        low = high
    elif high <= 0:
        high = low
    profile.lifetime = (min(low, high), max(low, high))
    profile.scale = tuple(v if v > 0 else 1.0 for v in profile.scale)
    profile.gust = max(0.0, min(2.0, profile.gust)) if math.isfinite(profile.gust) else 0.0
    profile.volume = max(0, min(127, int(profile.volume)))
    return profile


def parse_atmospheric_effect_profiles(text: str) -> dict[int, AtmosphericEffectProfile]:
    """Collect every usable `new_atmospheric_effect` block; repeated IDs replace earlier ones."""
    profiles: dict[int, AtmosphericEffectProfile] = {}
    current = None
    for raw in text.splitlines():
        line = raw.split(';', 1)[0].strip()
        if not line:
            continue
        words = line.split(None, 1)
        word = words[0].lower()
        if word == 'new_atmospheric_effect':
            current = None
            try:
                number = int(words[1].strip(), 0) if len(words) > 1 else -1
            except ValueError:
                number = -1
            if 0 <= number <= 2147483647:
                current = AtmosphericEffectProfile(number)
            continue
        if current is None:
            continue
        if word == 'end':
            ready = _finish(current)
            if ready is not None:
                profiles[ready.id] = ready
            current = None
            continue
        key, value = (line.split('=', 1) + [''])[:2] if '=' in line else (word, words[1] if len(words) > 1 else '')
        key, value = key.strip().lower(), value.strip()
        if key == 'name':
            current.name = value
        elif key == '3ds':
            current.path_3ds = value
        elif key == 'base':
            current.base = value
        elif key == 'vp':
            try:
                current.vp = int(value, 0)
            except ValueError:
                pass
        elif key == 'count':
            try:
                current.count = int(value, 0)
            except ValueError:
                pass
        elif key in ('spawn_radius_xyz', 'velocity_random_xyz'):
            numbers = _tuple(value, 3)
            if numbers is not None:
                setattr(current, 'spawn_radius' if key == 'spawn_radius_xyz' else 'velocity_random',
                        tuple(max(0.0, v) for v in numbers))
        elif key in ('spawn_offset_xyz', 'velocity_xyz', 'spin_xyz', 'scale_xyz'):
            numbers = _tuple(value, 3)
            if numbers is not None:
                setattr(current, {'spawn_offset_xyz': 'spawn_offset', 'velocity_xyz': 'velocity',
                                  'spin_xyz': 'spin', 'scale_xyz': 'scale'}[key], numbers)
        elif key in ('lifetime_minmax', 'fade_inout'):
            # lifetime_minmax is a random range (min~max); fade_inout is a pair (in|out).
            numbers = _tuple(value, 2, separator='~' if key == 'lifetime_minmax' else '|')
            if numbers is not None:
                setattr(current, 'lifetime' if key == 'lifetime_minmax' else 'fade',
                        tuple(max(0, int(v)) for v in numbers))
        elif key == 'tint':
            tint = _tint(value)
            current.tint = tint if tint is not None else (1.0, 1.0, 1.0, 1.0)
        elif key == 'weather':
            if value.casefold() in ('rain', 'snow', 'sand', 'wind', 'spores'):
                current.weather = value.casefold()
            else:
                current = None
        elif key == 'gust':
            try:
                current.gust = float(value)
            except ValueError:
                pass
        elif key == 'loop_sound':
            current.sound = value
        elif key == 'loop_sound_volume':
            try:
                current.volume = int(value, 0)
            except ValueError:
                pass
    return profiles


def load_atmospheric_effect_profiles(scripts: Path, extra: str = '') -> dict[int, AtmosphericEffectProfile]:
    """Every atmospheric profile reachable from Startup.cfg and Atmospheric_Effects.cfg."""
    profiles: dict[int, AtmosphericEffectProfile] = {}
    try:
        for text in script_texts(Path(scripts), extra):
            profiles.update(parse_atmospheric_effect_profiles(text))
    except OSError:
        pass
    return dict(sorted(profiles.items()))


@dataclass
class FieldMesh:
    """Merged 3DS geometry of a profile: vertices (V,3) and triangles (F,3)."""
    vertices: np.ndarray = field(default_factory=lambda: np.zeros((0, 3)))
    faces: np.ndarray = field(default_factory=lambda: np.zeros((0, 3), dtype=int))


def load_field_mesh(data: Path, reference: str) -> FieldMesh | None:
    value = reference.replace('\\', '/').strip()
    if value.casefold().startswith('data/'):
        value = value[5:]
    path = find_existing_path(Path(data), value)
    if path is None or not path.is_file():
        return None
    try:
        meshes, _materials = read_3ds(path)
    except (OSError, ValueError):
        return None
    vertices, faces, offset = [], [], 0
    for mesh in meshes:
        vertices.extend(mesh.vertices)
        faces.extend((a + offset, b + offset, c + offset) for a, b, c in mesh.faces)
        offset += len(mesh.vertices)
    if not faces:
        return None
    return FieldMesh(np.array(vertices, dtype=float), np.array(faces, dtype=int))


def spin_matrices(spin, age_ms: np.ndarray) -> np.ndarray:
    """Per-particle rotation (N,3,3): each spin point is one revolution per second, like World::Spin."""
    angles = np.outer(age_ms * 0.001 * 2 * math.pi, np.clip(np.nan_to_num(spin), 0, 10))
    c, s = np.cos(angles), np.sin(angles)
    one, zero = np.ones(len(age_ms)), np.zeros(len(age_ms))
    rx = np.stack([one, zero, zero, zero, c[:, 0], -s[:, 0], zero, s[:, 0], c[:, 0]], 1).reshape(-1, 3, 3)
    ry = np.stack([c[:, 1], zero, s[:, 1], zero, one, zero, -s[:, 1], zero, c[:, 1]], 1).reshape(-1, 3, 3)
    rz = np.stack([c[:, 2], -s[:, 2], zero, s[:, 2], c[:, 2], zero, zero, zero, one], 1).reshape(-1, 3, 3)
    return rx @ ry @ rz


def fade_envelope(age: np.ndarray, life: np.ndarray, fade_in: float, fade_out: float) -> np.ndarray:
    """World::ComputeTemporalEnvelope: linear fade-in and fade-out, scaled down when they overlap."""
    total = fade_in + fade_out
    scale = np.where(total > life, life / max(total, 1e-9), 1.0)
    fin, fout = fade_in * scale, fade_out * scale
    factor = np.ones_like(age)
    if fade_in > 0:
        factor = np.where(age < fin, age / np.maximum(fin, 1e-9), factor)
    if fade_out > 0:
        start = life - fout
        factor = np.where(age > start, np.minimum(factor, (life - age) / np.maximum(fout, 1e-9)), factor)
    return np.clip(factor, 0.0, 1.0)


def map_particle_count(profile: AtmosphericEffectProfile, area: float) -> int:
    """Particles needed to keep the game's density when the volume grows to the whole map."""
    footprint = 4.0 * profile.spawn_radius[0] * profile.spawn_radius[2]
    if footprint <= 0 or area <= footprint:
        return profile.count
    return min(MAX_MAP_COUNT, math.ceil(profile.count * area / footprint))


class FieldSimulation:
    """Particles of one profile spread over a fixed map box, stepped with real elapsed time.

    The game keeps the field only around the viewer to save performance. Studio fills the whole
    map instead (box = (x_min, x_max, z_min, z_max)); `ground_y` replaces the viewer height.
    """

    def __init__(self, profile: AtmosphericEffectProfile, box: tuple, ground_y: float = 0.0,
                 count: int | None = None, seed: int | None = None):
        self.profile = profile
        self.box = box
        self.ground_y = ground_y
        self.rng = np.random.default_rng(seed)
        n = profile.count if count is None else count
        self.pos = np.zeros((n, 3))
        self.vel = np.zeros((n, 3))
        self.life = np.ones(n)
        self.age = np.zeros(n)
        self._started = False
        self._weather_variation = None
        self._weather_phase = None

    def _respawn(self, index: np.ndarray, fresh_age: bool):
        p, n = self.profile, len(index)
        if not n:
            return
        x0, x1, z0, z1 = self.box
        signed = lambda extent: (self.rng.random((n, 3)) * 2 - 1) * np.asarray(extent)
        self.pos[index, 0] = self.rng.uniform(x0, x1, n)
        self.pos[index, 2] = self.rng.uniform(z0, z1, n)
        self.pos[index, 1] = self.ground_y + p.spawn_offset[1] + signed(p.spawn_radius)[:, 1]
        self.vel[index] = np.asarray(p.velocity) + signed(p.velocity_random)
        self.life[index] = self.rng.uniform(p.lifetime[0], p.lifetime[1], n)
        # A new preview starts with a running field instead of an empty map.
        self.age[index] = 0.0 if fresh_age else self.rng.random(n) * self.life[index]

        if p.weather:
            self.pos[:, 1] = self.ground_y + p.spawn_offset[1] - self.rng.random(n) * p.spawn_radius[1]
            self.age.fill(0)
            self._weather_variation = self.vel.copy()
            self._weather_phase = self.rng.uniform(-math.pi, math.pi, n)

    def step(self, dt_ms: float):
        if not self._started:
            self._respawn(np.arange(len(self.age)), fresh_age=False)
            self._started = True
        dt_ms = max(0.0, min(dt_ms, 150.0))
        if self.profile.weather:
            dt = dt_ms * 0.001
            t = (self.age.max() if len(self.age) else 0.0) * 0.001
            wind = max(0.05, 1.0 + self.profile.gust * (
                0.50 * math.sin(t * 0.79) + 0.31 * math.sin(t * 1.73 + 2.8) +
                0.19 * math.sin(t * 0.37 - 1.2)))
            phase = self._weather_phase + t * 1.3
            eddy = np.sin(0.019 * self.pos[:, 0] + 0.013 * self.pos[:, 2] - t * 1.4)
            velocity = self._weather_variation.copy()
            velocity[:, 0] *= wind
            velocity[:, 2] *= wind
            if self.profile.weather in ('snow', 'spores'):
                velocity[:, 0] += 8 * np.sin(phase) + 6 * eddy
                velocity[:, 2] += 6 * np.cos(phase * 0.83)
                velocity[:, 1] += 3 * np.cos(phase * 1.6)
            elif self.profile.weather in ('sand', 'wind'):
                velocity[:, 1] += 18 * eddy * wind
                velocity[:, 2] += 12 * np.sin(phase)
            self.vel = velocity
            self.pos += velocity * dt
            height = self.profile.spawn_radius[1]
            top = self.ground_y + self.profile.spawn_offset[1] - height
            self.pos[:, 1] = top + (self.pos[:, 1] - top) % height
            x0, x1, z0, z1 = self.box
            center_x, center_z = (x0 + x1) / 2, (z0 + z1) / 2
            half_x, half_z = (x1 - x0) / 2, (z1 - z0) / 2
            self.pos[:, 0] = center_x + ((self.pos[:, 0] - center_x + half_x) % (2 * half_x)) - half_x
            self.pos[:, 2] = center_z + ((self.pos[:, 2] - center_z + half_z) % (2 * half_z)) - half_z
            self.age += dt_ms
            return
        self.age += dt_ms
        self.pos += self.vel * (dt_ms / 1000.0)
        x0, x1, z0, z1 = self.box
        reach = np.maximum(200.0, np.asarray(self.profile.spawn_radius[1]) * 2 + 200.0)
        outside = ((self.pos[:, 0] < x0) | (self.pos[:, 0] > x1) | (self.pos[:, 2] < z0)
                   | (self.pos[:, 2] > z1) | (np.abs(self.pos[:, 1] - self.ground_y
                                                       - self.profile.spawn_offset[1]) > reach)
                   | (self.age >= self.life))
        self._respawn(np.nonzero(outside)[0], fresh_age=True)

    def alpha(self) -> np.ndarray:
        if self.profile.weather:
            return np.full_like(self.age, self.profile.tint[3])
        return fade_envelope(self.age, self.life, *self.profile.fade) * self.profile.tint[3]
