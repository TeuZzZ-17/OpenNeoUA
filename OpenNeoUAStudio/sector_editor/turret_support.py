"""Will a building turret keep its base once spawned? Same test as the engine.

At spawn a GUN mounted on a building traces a ray straight down from its mount point
(``ypagun.cpp`` CheckPedestal) through the sector collision (``yw_world_query.cpp``): the
reach is the vehicle ``height`` (absent = 150) plus (``game.gun_fall_tolerance`` - 5) x 60 from
OpenNeoUA.ini. Without that key (or 5/invalid) the reach is ``height`` alone, as in vanilla.
No collision polygon within the reach = the turret has no base and is destroyed. Levitating
guns (``gun_levitate``) never check. The building is tested in its intact state.
"""

from __future__ import annotations

from dataclasses import dataclass
import math
from pathlib import Path

from map_editor.core.sector_resolver import SUB_SIZE, ResolvedSub

DEFAULT_GUN_HEIGHT = 150.0
TOLERANCE_UNITS_PER_STEP = 60.0
TOLERANCE_MAX_STEPS = 10.0
TOLERANCE_VANILLA_STEPS = 5.0
TOLERANCE_KEY = "game.gun_fall_tolerance"
# Inner 3x3 area of a sector; the outer 150-unit ring is the terrain transition (flat here).
INNER_HALF = 1.5 * SUB_SIZE


@dataclass(frozen=True)
class SupportCheck:
    """Result for one turret: ``falls`` with the numbers that explain it."""
    falls: bool
    reach: float
    height: float
    tolerance: float
    support: float | None  # distance to the first surface found below, None = nothing at all


def parse_fall_tolerance(text: str) -> float:
    """Extra reach (world units, signed) of ``game.gun_fall_tolerance`` read like the engine.

    0..10 with 5 = vanilla, 60 units per step away from 5, decimals allowed, out of range
    clamped; absent, empty or invalid = 0 (vanilla).
    """
    value = ""
    for line in text.splitlines():
        code = line.split(";", 1)[0].strip()
        key, sep, raw = code.partition("=")
        if sep and key.strip().casefold() == TOLERANCE_KEY:
            value = raw.strip()
    if not value:
        return 0.0
    try:
        steps = float(value)
    except ValueError:
        return 0.0
    if not math.isfinite(steps):
        return 0.0
    steps = min(max(steps, 0.0), TOLERANCE_MAX_STEPS)
    return (steps - TOLERANCE_VANILLA_STEPS) * TOLERANCE_UNITS_PER_STEP


def read_fall_tolerance(data_dir: Path | None) -> float:
    """Extra reach from the ``OpenNeoUA.ini`` of ``data_dir``; no file = 0 (vanilla)."""
    if data_dir is None:
        return 0.0
    from map_editor import bootstrap
    ini = bootstrap.find_ci(Path(data_dir), "OpenNeoUA.ini")
    if ini is None:
        return 0.0
    try:
        return parse_fall_tolerance(ini.read_text(encoding="utf-8", errors="replace"))
    except OSError:
        return 0.0


def _stem(name: str) -> str:
    leaf = name.replace("\\", "/").rsplit("/", 1)[-1]
    return leaf.rsplit(".", 1)[0].casefold() if "." in leaf else leaf.casefold()


def _set_sklt_for_visual(library, visual: str) -> str:
    """Collision of the SET model whose BASE has the stem of ``visual`` (engine findSetLego)."""
    key = _stem(visual)
    for model in getattr(library.resolver.sdf, "models", ()):
        if model and model.base and _stem(model.base) == key:
            return model.sklt
    return ""


def _external_cells(library, sector_file: str):
    """``[(offset, skeleton)]`` of an external ``.sector`` in its intact state, or None."""
    from map_editor import bootstrap
    from studio.formats.sector_file import SectorFileError, read_sector, resolve_data_path
    try:
        path = resolve_data_path(bootstrap.game_data_dir(), sector_file)
        sector = read_sector(path)
    except (OSError, RuntimeError, SectorFileError):
        return None
    cells = []
    for index, name in enumerate(sector.cells):
        piece = sector.piece(name)
        model = sector.model(piece.state(0)) if piece is not None else None
        if model is None:
            return None
        collision = model.collision or _set_sklt_for_visual(library, model.visual)
        if not collision:
            return None
        skeleton = None
        beside = bootstrap.find_ci(path.parent, collision.replace("\\", "/"))
        if beside is not None and beside.is_file():
            from studio.formats.sklt import parse_sklt_bytes
            try:
                skeleton = parse_sklt_bytes(beside.read_bytes(), str(beside))
            except (OSError, ValueError):
                skeleton = None
        if skeleton is None:
            skeleton = library.collision_skeleton(collision)
        if skeleton is None:
            return None
        sub = ResolvedSub(4 if sector.single else index, -1, -1, None, None)
        cells.append((sub.offset, skeleton))
    return cells or None


def _set_cells(library, sec_type: int):
    resolved = library.resolver.resolve_typ(sec_type)
    if resolved.sector is None or not resolved.subs:
        return None
    cells = []
    for sub in resolved.subs:
        skeleton = library.collision_skeleton(sub.sklt_name) if sub.sklt_name else None
        if skeleton is None:
            return None
        cells.append((sub.offset, skeleton))
    return cells


def sector_collision_cells(library, sec_type: int, sector_file: str = ""):
    """Intact collision of a building sector as ``(single, [((ox, oz), skeleton)])``.

    An external ``.sector`` that cannot be read falls back to the SET sector, like the
    engine; None when the collision cannot be resolved (no warning is shown then).
    """
    if library is None or not hasattr(library, "resolver"):
        return None
    cells = _external_cells(library, sector_file) if sector_file else None
    if cells is None:
        cells = _set_cells(library, sec_type)
    if cells is None:
        return None
    return len(cells) == 1, cells


def _polygon_hit(points, polygon, x, y, z, reach):
    """Distance along a downward ray to ``polygon`` (engine plane + inside test), or None."""
    if len(polygon) < 3:
        return None
    p0, p1, p2 = (points[i] for i in polygon[:3])
    dx1, dy1, dz1 = p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]
    dx2, dy2, dz2 = p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2]
    nx, ny, nz = dy1 * dz2 - dy2 * dz1, dz1 * dx2 - dx1 * dz2, dx1 * dy2 - dx2 * dy1
    length = math.sqrt(nx * nx + ny * ny + nz * nz)
    if length == 0.0:
        return None
    nx, ny, nz = nx / length, ny / length, nz / length
    along = ny * reach
    if along <= 0.0:  # the engine only tests faces whose normal follows the ray
        return None
    d = -(nx * p0[0] + ny * p0[1] + nz * p0[2])
    t = -(nx * x + ny * y + nz * z + d) / along
    if not 0.0 < t <= 1.0:
        return None
    # Vertical ray: the hit point is inside when (x, z) lies in the polygon outline.
    inside = False
    ring = [points[i] for i in polygon]
    for a, b in zip(ring, ring[1:] + ring[:1]):
        if (a[2] > z) != (b[2] > z):
            cross = a[0] + (z - a[2]) * (b[0] - a[0]) / (b[2] - a[2])
            if x < cross:
                inside = not inside
    return t * reach if inside else None


def support_distance(collision, pos, reach):
    """First surface below ``pos`` (building space, sector centre at 0) within ``reach``."""
    x, y, z = (float(v) for v in pos)
    if reach <= 0.0:
        return None
    if abs(x) >= INNER_HALF or abs(z) >= INNER_HALF:
        # Terrain transition ring: flat ground at sector height (y = 0).
        return -y if 0.0 < -y <= reach else None
    single, cells = collision
    if single:
        # One large cell: the engine places its collision at the sector centre.
        skeleton, ox, oz = cells[0][1], 0.0, 0.0
    else:
        for (ox, oz), skeleton in cells:
            if abs(x - ox) <= SUB_SIZE / 2 and abs(z - oz) <= SUB_SIZE / 2:
                break
        else:
            return None
    lx, lz = x - ox, z - oz
    best = None
    for polygon in skeleton.polygons:
        hit = _polygon_hit(skeleton.points, polygon, lx, y, lz, reach)
        if hit is not None and (best is None or hit < best):
            best = hit
    return best


def check_turret(collision, pos, height: float, tolerance: float, levitate: bool = False) -> SupportCheck:
    """Spawn check of one turret; levitating turrets never fall."""
    reach = max(0.0, float(height) + float(tolerance))
    if levitate:
        return SupportCheck(False, reach, height, tolerance, None)
    support = support_distance(collision, pos, reach)
    if support is None:
        # Look further to tell how far the real support is (for the explanation only).
        support = support_distance(collision, pos, reach + 100000.0)
        return SupportCheck(True, reach, height, tolerance, None if support is None else round(support, 1))
    return SupportCheck(False, reach, height, tolerance, support)


def fall_warning_text(index: int, check: SupportCheck) -> str:
    """Tooltip of the red warning mark."""
    lines = [f"Flak #{index} will fall once spawned: no support under it within its reach."]
    if check.tolerance != 0.0:
        steps = check.tolerance / TOLERANCE_UNITS_PER_STEP + TOLERANCE_VANILLA_STEPS
        lines.append(
            f"Reach {check.reach:g} = height {check.height:g} {check.tolerance:+g} "
            f"({TOLERANCE_KEY} {steps:g}, 5 = vanilla, in OpenNeoUA.ini).")
    else:
        lines.append(
            f"Reach {check.reach:g} = height {check.height:g} "
            f"(vanilla: {TOLERANCE_KEY} missing or 5 in OpenNeoUA.ini).")
    if check.support is None:
        lines.append("Nothing below the mount point.")
    else:
        lines.append(f"First surface below: {check.support:g} (needs a reach of at least that).")
    lines.append("Move the turret closer to the building, or raise the vehicle height or the tolerance.")
    return "\n".join(lines)
