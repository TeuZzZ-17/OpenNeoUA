"""The weapon tracer's trail noise, ported from the engine (world/weapontracer.cpp).

One implementation for every preview: the same position and seed give the same disturbance as in
the game, so a trail looks the same here as in flight.  The game seeds each shot with its own id
and launch time; previews use ``PREVIEW_SEED``.
"""

from __future__ import annotations

import math

PREVIEW_SEED = 0x5EED1234
_MASK = 0xFFFFFFFF


def mix_hash32(x: int) -> int:
    x &= _MASK
    x ^= x >> 16
    x = (x * 0x7FEB352D) & _MASK
    x ^= x >> 15
    x = (x * 0x846CA68B) & _MASK
    x ^= x >> 16
    return x


def hash_signed(seed: int, key: int) -> float:
    hashed = mix_hash32((seed ^ ((key * 0x9E3779B9) & _MASK)) & _MASK)
    return (hashed & 0x00FFFFFF) / 16777215.0 * 2.0 - 1.0


def _normalise(vector):
    length = math.sqrt(sum(c * c for c in vector))
    if length <= 0.001:
        return None
    return tuple(c / length for c in vector)


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def stable_side(direction, seed: int):
    d = _normalise(direction)
    if d is None:
        return (1.0, 0.0, 0.0)
    candidate = _normalise((hash_signed(seed, 17), hash_signed(seed, 29), hash_signed(seed, 43)))
    if candidate is None:
        candidate = (0.0, 1.0, 0.0)
    along = _dot(candidate, d)
    candidate = _normalise(tuple(candidate[i] - d[i] * along for i in range(3)))
    if candidate is None:
        candidate = (0.0, 1.0, 0.0) if abs(d[1]) < 0.9 else (1.0, 0.0, 0.0)
        along = _dot(candidate, d)
        candidate = _normalise(tuple(candidate[i] - d[i] * along for i in range(3))) or (1.0, 0.0, 0.0)
    return candidate


def noise_offset(direction, base_position, noise_rate: float, factor: float,
                 seed: int = PREVIEW_SEED):
    """Sideways disturbance of one trail point; zero at both ends of the trail."""

    zero = (0.0, 0.0, 0.0)
    if not math.isfinite(noise_rate) or noise_rate <= 0.0:
        return zero
    d = _normalise(direction)
    if d is None:
        return zero
    side = stable_side(d, seed)
    up = _normalise(_cross(d, side)) or (0.0, 1.0, 0.0)
    u = min(1.0, max(0.0, factor))
    qx = math.floor(base_position[0] * 0.125) & _MASK
    qy = math.floor(base_position[1] * 0.125) & _MASK
    qz = math.floor(base_position[2] * 0.125) & _MASK
    key = mix_hash32(qx)
    key = mix_hash32(key ^ ((qy * 0x9E3779B9) & _MASK))
    key = mix_hash32(key ^ ((qz * 0x85EBCA6B) & _MASK))
    envelope = math.sin(math.pi * u)
    n1 = hash_signed(seed, (key * 2 + 1) & _MASK)
    n2 = hash_signed(seed, (key * 2 + 2) & _MASK)
    scale = noise_rate * 0.70710678 * envelope
    return tuple((side[i] * n1 + up[i] * n2) * scale for i in range(3))
