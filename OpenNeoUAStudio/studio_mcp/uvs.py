"""UV generation for the MCP modeling tools.

UVs are one (u, v) byte pair per polygon corner, 0..255, on the block's texture (a 256x256 bitmap).
A UV *spec* is a dict with a "mode":
  planar  - project along the polygon's dominant axis and stretch to fill ``rect`` (default [16,16,240,240])
  rect    - same, but into an explicit ``rect`` [u0, v0, u1, v1]
  world   - one texture pixel = ``1/texels_per_unit`` model units, so neighbours get the same texel size;
            optional ``region`` [u0,v0,u1,v1] keeps the polygons inside that part of the texture
  copy    - take the UVs of ``from_polygon`` (same corner count) else fit into that polygon's UV box
  explicit- ``uvs`` is the list of [u, v] pairs
  adjust  - change the polygon's current UVs: ``offset`` [du, dv], ``scale`` [su, sv] or number,
            ``flip_u``, ``flip_v``, ``rotate_90`` (turns, around the UV box center)
  unwrap  - several faces at once (set_uvs only): one continuous cylindrical sheet, see ``unwrap``
"""

from __future__ import annotations

import math

from studio_mcp import core, meshmath

DEFAULT_RECT = (16, 16, 240, 240)
UV_MODES = ("planar", "rect", "world", "copy", "explicit", "adjust", "unwrap")


def project(points, natural: bool = False) -> list[tuple[float, float]]:
    """Plane coordinates of the corners, dropping the polygon's dominant normal axis.

    natural=False keeps the axis order of Studio's own planar repair (``planar_uvs``);
    natural=True puts v on the vertical y axis for wall-like faces so textures stand upright.
    """
    normal = meshmath.newell(points)
    dominant = max(range(3), key=lambda i: abs(normal[i]))
    axes = [i for i in range(3) if i != dominant]
    if natural and dominant == 0:
        axes = [2, 1]
    return [(p[axes[0]], p[axes[1]]) for p in points]


def fit(points, rect=DEFAULT_RECT, keep_aspect: bool = False, natural: bool = False) -> list[tuple[int, int]]:
    """Stretch the planar projection of ``points`` over ``rect`` = (u0, v0, u1, v1) (natural: see ``project``)."""
    if len(points) < 3:
        raise core.McpToolError("UVs need at least 3 corners")
    u0, v0, u1, v1 = (float(x) for x in rect)
    coords = project(points, natural)
    us, vs = [c[0] for c in coords], [c[1] for c in coords]
    du, dv = (max(us) - min(us)) or 1.0, (max(vs) - min(vs)) or 1.0
    su, sv = (u1 - u0) / du, (v1 - v0) / dv
    if keep_aspect:
        su = sv = min(abs(su), abs(sv))
    return [(round(u0 + (u - min(us)) * su), round(v0 + (v - min(vs)) * sv)) for u, v in coords]


def world(points, texels_per_unit: float = 1.0, offset=(0.0, 0.0), region=None) -> tuple[list[tuple[int, int]], bool]:
    """Constant texel size. Returns (uvs, shrunk): shrunk is True if the polygon was too big for the texture.

    The polygon sits where its world position falls on the texture, wrapping by whole tiles, so neighbouring
    polygons continue the pattern. ``region`` = (u0, v0, u1, v1) is the tile (default: the whole 256x256 texture);
    a polygon that would cross a tile edge slides back inside."""
    if texels_per_unit <= 0:
        raise core.McpToolError("texels_per_unit must be greater than 0")
    u0, v0, u1, v1 = (float(x) for x in (region or (0, 0, 255, 255)))
    tile_u, tile_v = max(u1 - u0, 8.0), max(v1 - v0, 8.0)
    coords = project(points, natural=True)
    us = [c[0] * texels_per_unit + offset[0] for c in coords]
    vs = [c[1] * texels_per_unit + offset[1] for c in coords]
    shrunk = False
    if max(max(us) - min(us), 1e-9) > tile_u or max(max(vs) - min(vs), 1e-9) > tile_v:
        u0, v0, tile_u, tile_v = 0.0, 0.0, 255.0, 255.0       # bigger than the region: use the whole texture
    span = max(max(us) - min(us), max(vs) - min(vs))
    if span > 255:
        factor, shrunk = 255.0 / span, True
        us, vs = [u * factor for u in us], [v * factor for v in vs]

    def fit_axis(values, low, size):
        shift = -math.floor((min(values) - low) / size) * size      # whole tiles: min lands inside [low, low + size)
        overflow = max(values) + shift - (low + size)
        return shift - overflow if overflow > 0 else shift          # crossing the tile edge: slide back inside

    shift_u, shift_v = fit_axis(us, u0, tile_u), fit_axis(vs, v0, tile_v)
    return [(round(u + shift_u), round(v + shift_v)) for u, v in zip(us, vs)], shrunk


def uv_box(uvs) -> tuple[int, int, int, int]:
    return (min(u for u, _ in uvs), min(v for _, v in uvs), max(u for u, _ in uvs), max(v for _, v in uvs))


def adjust(uvs, offset=(0, 0), scale=(1.0, 1.0), flip_u=False, flip_v=False, rotate_90=0, keep_box=False):
    """Offset / scale / flip / quarter-turn existing UVs around their box center.

    keep_box: a quarter turn of a long patch would leave its box and read beyond the
    texture patch, so the turned UVs are squeezed back into the same box.
    """
    if isinstance(scale, (int, float)):
        scale = (float(scale), float(scale))
    u0, v0, u1, v1 = uv_box(uvs)
    cu, cv = (u0 + u1) / 2.0, (v0 + v1) / 2.0
    fit_u = fit_v = 1.0
    if keep_box and int(rotate_90) % 2 and u1 > u0 and v1 > v0:
        fit_u, fit_v = (u1 - u0) / (v1 - v0), (v1 - v0) / (u1 - u0)
    result = []
    for u, v in uvs:
        x, y = u - cu, v - cv
        for _ in range(int(rotate_90) % 4):
            x, y = -y, x
        x, y = x * fit_u, y * fit_v
        if flip_u:
            x = -x
        if flip_v:
            y = -y
        result.append((round(cu + x * scale[0] + offset[0]), round(cv + y * scale[1] + offset[1])))
    return result


_AXES = {"x": (0, 2, 1), "y": (1, 0, 2), "z": (2, 0, 1)}      # axis -> (along, cross u, cross v)
_SEAM_DIRECTIONS = {"right": (1, 0, 0), "left": (-1, 0, 0), "top": (0, -1, 0), "bottom": (0, 1, 0),
                    "front": (0, 0, 1), "back": (0, 0, -1)}


def unwrap(points, rings, axis: str = "z", rect=DEFAULT_RECT, seam="bottom", mirror: bool = False,
           keep_aspect: bool = False, flip_u: bool = False, flip_v: bool = False, notes: list | None = None):
    """One continuous cylindrical UV sheet for a hull made of cross-section rings (loft, prism, fuselage).

    points: all model points; rings: the selected polygons as point-index lists. Points are grouped into
    cross sections along ``axis``; u is the arc length round each section, starting at the ``seam`` side
    (a direction name or an angle in degrees), v runs along the axis (front/top end at v0). A shared point
    gets the same UV in every face, so there is no break between faces; only the seam column repeats
    the first point at u1. mirror=True maps both halves onto the same strip (seam side u0, opposite side u1).
    Returns one UV list per polygon. Select the side faces only: end caps lie inside one section."""
    if axis not in _AXES:
        raise core.McpToolError("unwrap axis must be 'x', 'y' or 'z'")
    along, cu, cv = _AXES[axis]
    used = sorted({i for ring in rings for i in ring})
    if len(used) < 3:
        raise core.McpToolError("unwrap needs the side faces of a hull (3 or more points)")
    values = [points[i][along] for i in used]
    low, high = min(values), max(values)
    if high - low < 1e-6:
        raise core.McpToolError(f"the selected faces have no length along {axis}: pick another axis")
    if isinstance(seam, str) and seam.strip().lower() not in _SEAM_DIRECTIONS:
        try:
            seam = float(seam)                       # "200" = an angle in degrees
        except ValueError:
            raise core.McpToolError(f"seam must be one of {sorted(_SEAM_DIRECTIONS)} or an angle in degrees") from None
    if isinstance(seam, str):
        seam = seam.strip().lower()
        direction = _SEAM_DIRECTIONS[seam]
        seam_angle = math.atan2(direction[cv], direction[cu])
        if abs(direction[cu]) + abs(direction[cv]) == 0:
            raise core.McpToolError(f"seam '{seam}' lies along the {axis} axis: pick a side direction")
    else:
        seam_angle = math.radians(float(seam))

    # cross sections: points at the same position along the axis
    tolerance = max(1e-3, (high - low) * 1e-4)
    sections: list[list[int]] = []
    for index in sorted(used, key=lambda i: points[i][along]):
        if sections and abs(points[index][along] - points[sections[-1][0]][along]) <= tolerance:
            sections[-1].append(index)
        else:
            sections.append([index])
    fraction: dict[int, float] = {}
    perimeters = []
    for section in sections:
        if len(section) < 3:            # a tip or a stray point: middle of the strip
            for index in section:
                fraction[index] = 0.5
            continue
        mu = sum(points[i][cu] for i in section) / len(section)
        mv = sum(points[i][cv] for i in section) / len(section)

        def offset(i):
            return (math.atan2(points[i][cv] - mv, points[i][cu] - mu) - seam_angle) % (2 * math.pi)
        order = sorted(section, key=offset)
        start = min(range(len(order)), key=lambda k: min(offset(order[k]), 2 * math.pi - offset(order[k])))
        order = order[start:] + order[:start]
        lengths = [math.dist((points[a][cu], points[a][cv]), (points[b][cu], points[b][cv]))
                   for a, b in zip(order, order[1:] + order[:1])]
        total = sum(lengths) or 1.0
        perimeters.append(total)
        run = 0.0
        for index, length in zip(order, lengths):
            fraction[index] = run / total
            run += length

    u0, v0, u1, v1 = (float(x) for x in rect)
    span_u, span_v = u1 - u0, v1 - v0
    if keep_aspect and perimeters:
        width = (sum(perimeters) / len(perimeters)) * (0.5 if mirror else 1.0)
        scale = min(span_u / width, span_v / (high - low))
        span_u, span_v = width * scale, (high - low) * scale
    reverse_v = axis != "y"                          # z and x: the + end first; y: the top (negative y) first
    result, clamped = [], False
    for ring in rings:
        fr = [fraction[i] for i in ring]
        if mirror:
            fr = [2 * min(f, 1 - f) for f in fr]
        elif max(fr) - min(fr) > 0.5:                # the face that closes the loop: its seam corner goes to u1
            fr = [f + 1 if f < 0.5 else f for f in fr]
            clamped = clamped or any(f > 1 for f in fr if f != 1)
            fr = [min(f, 1.0) for f in fr]
        uvs = []
        for i, f in zip(ring, fr):
            t = (high - points[i][along]) / (high - low) if reverse_v else (points[i][along] - low) / (high - low)
            u = 1 - f if flip_u else f
            v = 1 - t if flip_v else t
            uvs.append((round(u0 + u * span_u), round(v0 + v * span_v)))
        result.append(uvs)
    if clamped and notes is not None:
        notes.append("unwrap: a face crosses the seam between two section points; it was squeezed to the strip edge")
    return result


def compute(spec, points, current=None, reference=None, notes: list | None = None):
    """UVs for one polygon from a UV spec.

    ``points``     corner coordinates;  ``current`` its present UVs (for adjust);
    ``reference``  UVs of the polygon the new one is modeled on (for copy and the default patch).
    """
    spec = dict(spec or {})
    mode = spec.get("mode") or ("copy" if reference is not None and len(reference) == len(points) else
                                ("planar" if reference is None else "rect"))
    if mode not in UV_MODES:
        raise core.McpToolError(f"Unknown uv mode {mode!r}. Use one of {list(UV_MODES)}")
    keep_aspect = bool(spec.get("keep_aspect", False))
    if mode == "unwrap":
        raise core.McpToolError("uv mode 'unwrap' maps several faces together: use it in set_uvs")
    if mode == "planar":
        return fit(points, spec.get("rect") or (uv_box(reference) if reference else DEFAULT_RECT), keep_aspect)
    if mode == "rect":
        rect = spec.get("rect") or (uv_box(reference) if reference else None)
        if rect is None or len(rect) != 4:
            raise core.McpToolError("uv mode 'rect' needs rect [u0, v0, u1, v1]")
        return fit(points, rect, keep_aspect)
    if mode == "world":
        uvs, shrunk = world(points, float(spec.get("texels_per_unit", 1.0)), spec.get("offset", (0.0, 0.0)),
                            spec.get("region"))
        if shrunk and notes is not None:
            notes.append("a polygon was larger than the 256-pixel texture: its UVs were scaled down")
        return uvs
    if mode == "copy":
        if reference is None:
            raise core.McpToolError("uv mode 'copy' needs from_polygon")
        if len(reference) == len(points):
            return [tuple(uv) for uv in reference]
        return fit(points, uv_box(reference), keep_aspect)
    if mode == "explicit":
        uvs = spec.get("uvs")
        if not uvs or len(uvs) != len(points):
            raise core.McpToolError(f"uv mode 'explicit' needs {len(points)} [u, v] pairs in 'uvs'")
        return [tuple(uv) for uv in uvs]
    if current is None:
        raise core.McpToolError("uv mode 'adjust' needs a polygon that already has UVs")
    return adjust(current, spec.get("offset", (0, 0)), spec.get("scale", (1.0, 1.0)), bool(spec.get("flip_u")),
                  bool(spec.get("flip_v")), int(spec.get("rotate_90", 0)))
