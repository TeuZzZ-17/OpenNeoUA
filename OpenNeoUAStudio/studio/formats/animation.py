"""Animation formats: ANM / VANM UV animations and ``particle.class`` PTCL/ATTS payloads.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
import struct

from studio.formats.images import read_iff_bytes

# ----------------------------------------------------------------------------
# Parser and fixed-layout UV writer for Urban Assault .ANM / VANM animations.
# (formerly anm_parser.py)
# ----------------------------------------------------------------------------

class AnmParseError(Exception):
    pass


@dataclass
class VanmFrame:
    frame_time: int      # duration in 1024 Hz game ticks
    frame_id: int        # bitmap index
    texcoords_id: int    # UV group index

    @property
    def duration_ms(self) -> float:
        return self.frame_time * 1000.0 / 1024.0


@dataclass
class VanmData:
    source_name: str = ""
    has_form: bool = False
    bitmap_class: str = ""
    bitmap_names: list[str] = field(default_factory=list)
    texcoord_groups: list[list[tuple[int, int]]] = field(default_factory=list)
    frames: list[VanmFrame] = field(default_factory=list)
    warnings: list[str] = field(default_factory=list)
    original_data: bytes = b""
    texcoord_offsets: list[int] = field(default_factory=list)
    timeline_dirty: bool = False
    # Created by Studio and not written to the model folder yet (see convert_polygon_to_animation).
    new_file: bool = False

    @property
    def total_duration_ms(self) -> float:
        return sum(f.duration_ms for f in self.frames)

    def summary(self) -> str:
        return (
            f"class={self.bitmap_class or '?'} bitmaps={self.bitmap_names} "
            f"uv_groups={[len(g) for g in self.texcoord_groups]} "
            f"frames={len(self.frames)} (~{self.total_duration_ms:.0f} ms/cycle)"
        )


def _read_s16(data: bytes, pos: int) -> tuple[int, int]:
    if pos + 2 > len(data):
        raise AnmParseError(f"stream truncated at offset {pos}")
    return struct.unpack_from(">h", data, pos)[0], pos + 2


def _parse_stream(data: bytes, start: int, end: int, anm: VanmData) -> None:
    view = data[:end]
    pos = start

    size, pos = _read_s16(view, pos)
    if size < 0 or pos + size > end:
        raise AnmParseError("invalid class-name block size")
    anm.bitmap_class = view[pos:pos + size].split(b"\0")[0].decode("latin-1")
    pos += size

    size, pos = _read_s16(view, pos)
    if size < 0 or pos + size > end:
        raise AnmParseError("invalid bitmap-names block size")
    anm.bitmap_names = [
        n.decode("latin-1") for n in view[pos:pos + size].split(b"\0") if n
    ]
    pos += size

    cnt, pos = _read_s16(view, pos)
    consumed = 0
    while consumed < cnt:
        num_uv, pos = _read_s16(view, pos)
        if num_uv < 0 or pos + num_uv * 2 > end:
            raise AnmParseError("invalid UV group")
        anm.texcoord_offsets.append(pos)
        anm.texcoord_groups.append(
            [(view[pos + 2 * j], view[pos + 2 * j + 1]) for j in range(num_uv)]
        )
        pos += num_uv * 2
        consumed += num_uv + 1  # runtime loop quirk (bmpAnm.cpp ReadTexCoords)

    frame_count, pos = _read_s16(view, pos)
    for _ in range(frame_count):
        if pos + 8 > end:
            raise AnmParseError("frame table truncated")
        frame_time, frame_id, texcoords_id = struct.unpack_from(">ihh", view, pos)
        pos += 8
        anm.frames.append(VanmFrame(frame_time, frame_id, texcoords_id))

    leftover = end - pos
    if leftover > 1:
        anm.warnings.append(f"{leftover} unused trailing byte(s) after frame table.")

    for frame in anm.frames:
        if not (0 <= frame.frame_id < max(1, len(anm.bitmap_names))):
            anm.warnings.append(
                f"Frame references bitmap #{frame.frame_id} but only "
                f"{len(anm.bitmap_names)} bitmap name(s) exist."
            )
        if not (0 <= frame.texcoords_id < max(1, len(anm.texcoord_groups))):
            anm.warnings.append(
                f"Frame references UV group #{frame.texcoords_id} but only "
                f"{len(anm.texcoord_groups)} group(s) exist."
            )


def parse_anm_bytes(data: bytes, source_name: str = "<memory>") -> VanmData:
    anm = VanmData(source_name=source_name, original_data=bytes(data))
    if len(data) < 4:
        anm.warnings.append("File too small.")
        return anm

    if data[:4] == b"FORM":
        tree = read_iff_bytes(data, source_name)
        anm.warnings.extend(tree.warnings)
        root = tree.roots[0] if tree.roots else None
        if root is None or not root.is_form("VANM"):
            anm.warnings.append(
                f"FORM type {(root.form_type if root else '?')!r} is not VANM."
            )
            return anm
        anm.has_form = True
        data_chunk = root.find_first("DATA")
        if data_chunk is None:
            anm.warnings.append("FORM VANM contains no DATA chunk.")
            return anm
        try:
            _parse_stream(data, data_chunk.payload_offset,
                          data_chunk.available_payload_end, anm)
        except AnmParseError as exc:
            anm.warnings.append(f"DATA stream parse failed: {exc}")
    else:
        # Raw stream without IFF wrapper (also accepted by the runtime).
        try:
            _parse_stream(data, 0, len(data), anm)
        except AnmParseError as exc:
            anm.warnings.append(f"Raw ANM stream parse failed: {exc}")
    return anm


def export_anm_bytes(anm: VanmData) -> bytes:
    """Patch same-length VANM UV groups and verify a complete round trip."""

    if not anm.original_data:
        raise AnmParseError("VANM source bytes are unavailable")
    if len(anm.texcoord_offsets) != len(anm.texcoord_groups):
        raise AnmParseError("VANM UV offsets are incomplete")
    output = bytearray(anm.original_data)
    for group_index, (offset, group) in enumerate(zip(
            anm.texcoord_offsets, anm.texcoord_groups)):
        if offset < 0 or offset + len(group) * 2 > len(output):
            raise AnmParseError(
                f"VANM UV group #{group_index} exceeds its source span")
        for point_index, uv in enumerate(group):
            if len(uv) != 2 or any(
                    not isinstance(value, int) or value < 0 or value > 255
                    for value in uv):
                raise AnmParseError(
                    f"VANM UV group #{group_index} has an invalid coordinate")
            output[offset + point_index * 2] = uv[0]
            output[offset + point_index * 2 + 1] = uv[1]
    verified = parse_anm_bytes(bytes(output), anm.source_name)
    if verified.bitmap_class != anm.bitmap_class \
            or verified.bitmap_names != anm.bitmap_names \
            or verified.texcoord_groups != anm.texcoord_groups \
            or [(frame.frame_time, frame.frame_id, frame.texcoords_id)
                for frame in verified.frames] != [
                    (frame.frame_time, frame.frame_id, frame.texcoords_id)
                    for frame in anm.frames]:
        raise AnmParseError("exported VANM failed round-trip verification")
    return bytes(output)


def parse_anm_file(path: str | Path) -> VanmData:
    file_path = Path(path)
    try:
        data = file_path.read_bytes()
    except OSError as exc:
        raise AnmParseError(f"Could not open file: {exc}") from exc
    anm = parse_anm_bytes(data, file_path.name)
    return anm


def place_new_phase(anm: VanmData, frame: VanmFrame) -> list[tuple[int, int]]:
    def bounds(points):
        u, v = zip(*points)
        return min(u), min(v), max(u), max(v)

    points = anm.texcoord_groups[frame.texcoords_id]
    if not points:
        raise AnmParseError("the selected UV phase is empty")
    left, top, right, bottom = bounds(points)
    width, height = right - left, bottom - top
    occupied = {bounds(group) for other in anm.frames
                if other.frame_id == frame.frame_id
                and 0 <= other.texcoords_id < len(anm.texcoord_groups)
                and (group := anm.texcoord_groups[other.texcoords_id])}
    # A nearest free rectangle touches either an atlas boundary, its original
    # coordinate, or an occupied rectangle plus the chosen margin.
    for gap in (4, 1):
        xs = {0, left, 255 - width}
        ys = {0, top, 255 - height}
        for x0, y0, x1, y1 in occupied:
            xs.update((x0 - width - gap, x1 + gap))
            ys.update((y0 - height - gap, y1 + gap))
        candidates = sorted(
            (abs(x - left) + abs(y - top), y, x)
            for x in xs if 0 <= x <= 255 - width
            for y in ys if 0 <= y <= 255 - height)
        for _, y, x in candidates:
            if all(x + width + gap <= x0 or x >= x1 + gap
                   or y + height + gap <= y0 or y >= y1 + gap
                   for x0, y0, x1, y1 in occupied):
                return [(u + x - left, v + y - top) for u, v in points]
    raise AnmParseError("there is no free UV area for a phase of this size")


def edit_anm_phase(anm: VanmData, index: int, *, duplicate: bool,
                   uvs: list[tuple[int, int]] | None = None) -> VanmData:
    """Duplicate or remove a timeline entry, keeping other UV indices stable.

    ``uvs`` (duplicate only) = where the new phase sits; None = the nearest free area."""
    from dataclasses import replace

    data = export_anm_bytes(anm)
    if not 0 <= index < len(anm.frames) or not anm.texcoord_offsets:
        raise AnmParseError("select a valid animation frame")
    groups = list(anm.texcoord_groups)
    frames = list(anm.frames)
    if duplicate:
        frame = frames[index]
        if not 0 <= frame.texcoords_id < len(groups):
            raise AnmParseError("the selected frame has an invalid UV phase")
        if uvs is None:
            groups.append(place_new_phase(anm, frame))
        else:
            placed = [tuple(uv) for uv in uvs]
            if len(placed) != len(groups[frame.texcoords_id]) \
                    or any(not 0 <= c <= 255 for uv in placed for c in uv):
                raise AnmParseError("the new phase needs one UV (0..255) for every vertex of the copied phase")
            groups.append(placed)
        frames.insert(index + 1, replace(frame, texcoords_id=len(groups) - 1))
    elif len(frames) > 1:
        frames.pop(index)
    else:
        raise AnmParseError("an animation must keep at least one frame")
    return _rewrite_anm_tables(anm, data, groups, frames)


def _validate_anm_winding(anm: VanmData, polygon_size: int) -> None:
    if not anm.texcoord_groups or any(
            len(group) != polygon_size for group in anm.texcoord_groups):
        raise AnmParseError("all UV phases must match the polygon winding")


def insert_anm_vertex(anm: VanmData, edge: int, polygon_size: int,
                      active_group: int, uv: tuple[int, int],
                      fraction: float) -> VanmData:
    """Insert a corner at the same place in the winding of every UV phase."""
    _validate_anm_winding(anm, polygon_size)
    groups = []
    for index, group in enumerate(anm.texcoord_groups):
        start, end = group[edge], group[(edge + 1) % polygon_size]
        point = uv if index == active_group else tuple(
            round(a + (b - a) * fraction) for a, b in zip(start, end))
        groups.append(group[:edge + 1] + [point] + group[edge + 1:])
    return _rewrite_anm_tables(anm, export_anm_bytes(anm), groups, anm.frames)


def delete_anm_vertex(anm: VanmData, vertex: int, polygon_size: int) -> VanmData:
    """Remove the same corner from every UV phase of one animated face."""
    if polygon_size <= 3 or not 0 <= vertex < polygon_size:
        raise AnmParseError("the face must keep at least three vertices")
    _validate_anm_winding(anm, polygon_size)
    groups = [group[:vertex] + group[vertex + 1:] for group in anm.texcoord_groups]
    return _rewrite_anm_tables(anm, export_anm_bytes(anm), groups, anm.frames)


def _rewrite_anm_tables(anm: VanmData, data: bytes, groups, frames) -> VanmData:
    """Write new UV groups + frame table into the VANM bytes ``data`` and verify the round trip."""

    word_count = sum(len(group) + 1 for group in groups)
    if word_count > 32767 or len(frames) > 32767:
        raise AnmParseError("VANM table exceeds the format limit")
    start = anm.texcoord_offsets[0] - 4
    end = anm.texcoord_offsets[-1] + len(anm.texcoord_groups[-1]) * 2 + 2 + 8 * len(anm.frames)
    payload = struct.pack(">h", word_count)
    payload += b"".join(struct.pack(">h", len(group))
                        + bytes(channel for uv in group for channel in uv) for group in groups)
    payload += struct.pack(">h", len(frames))
    payload += b"".join(struct.pack(">ihh", frame.frame_time, frame.frame_id, frame.texcoords_id)
                        for frame in frames)
    if anm.has_form:
        root = read_iff_bytes(data, anm.source_name).roots[0]
        chunk = root.find_first("DATA")
        if chunk is None or chunk not in root.children or end > chunk.available_payload_end:
            raise AnmParseError("unsupported VANM container")
        body = data[chunk.payload_offset:start] + payload + data[end:chunk.available_payload_end]
        replacement = b"DATA" + struct.pack(">I", len(body)) + body + b"\0" * (len(body) % 2)
        old_end = chunk.available_payload_end + chunk.size % 2
        tail = data[8:chunk.offset] + replacement + data[old_end:]
        result = data[:4] + struct.pack(">I", root.size + len(replacement) - (old_end - chunk.offset)) + tail
    else:
        result = data[:start] + payload + data[end:]
    parsed = parse_anm_bytes(result, anm.source_name)
    if parsed.frames != frames or parsed.texcoord_groups != groups \
            or parsed.bitmap_names != anm.bitmap_names:
        raise AnmParseError("edited animation failed round-trip verification")
    parsed.timeline_dirty = True
    parsed.new_file = anm.new_file
    return parsed



FRAME_MIN_MS = 1
FRAME_MAX_MS = 2_097_151_999  # largest whole millisecond value that fits signed VANM ticks


def ms_to_ticks(ms: float) -> int:
    """Milliseconds -> 1024 Hz VANM ticks (at least 1)."""
    return max(1, round(ms * 1024 / 1000))


def set_anm_frame_times(anm: VanmData, indices, milliseconds: float) -> VanmData:
    """Give the timeline entries ``indices`` the same duration (speed of those phases)."""
    from dataclasses import replace

    data = export_anm_bytes(anm)
    wanted = set(indices)
    if not wanted or not all(0 <= index < len(anm.frames) for index in wanted) or not anm.texcoord_offsets:
        raise AnmParseError("select a valid animation frame")
    if not 0 <= milliseconds <= FRAME_MAX_MS:
        raise AnmParseError(f"a phase lasts 0..{FRAME_MAX_MS} ms")
    ticks = ms_to_ticks(milliseconds)
    frames = [replace(frame, frame_time=ticks) if index in wanted else frame
              for index, frame in enumerate(anm.frames)]
    return _rewrite_anm_tables(anm, data, list(anm.texcoord_groups), frames)


def set_anm_loop_gap(anm, index, sample, milliseconds, *, ping_pong=False):
    """Edit an end pause using a regular transparent VANM frame."""
    from dataclasses import replace

    if not 0 <= milliseconds <= FRAME_MAX_MS or not anm.texcoord_offsets:
        raise AnmParseError("invalid loop gap or animation")
    frames, groups = list(anm.frames), list(anm.texcoord_groups)
    if index is None and not milliseconds:
        return anm
    ticks = ms_to_ticks(milliseconds / (2 if ping_pong else 1))
    if index is not None:
        if milliseconds:
            frames[index] = replace(frames[index], frame_time=ticks)
        else:
            frames.pop(index)
    else:
        if sample is None:
            raise AnmParseError("no transparent atlas area is available for a loop gap")
        bitmap, uvs = sample
        if uvs not in groups:
            groups.append(uvs)
        frames.insert(0 if ping_pong else len(frames), VanmFrame(ticks, bitmap, groups.index(uvs)))
    return _rewrite_anm_tables(anm, export_anm_bytes(anm), groups, frames)


# ----------------------------------------------------------------------------
# Typed decoder for ``particle.class`` PTCL/ATTS payloads.
# (formerly particle_parser.py)
# ----------------------------------------------------------------------------

PARTICLE_ATTS_V1_SIZE = 94


@dataclass(frozen=True)
class ParticleAttributes:
    version: int
    accel_start: tuple[float, float, float]
    accel_end: tuple[float, float, float]
    magnify_start: tuple[float, float, float]
    magnify_end: tuple[float, float, float]
    collide: int
    start_speed: int
    num_contexts: int
    context_lifetime: int
    context_start_generation: int
    context_stop_generation: int
    birth_rate: int
    lifetime: int
    start_size: int
    end_size: int
    noise: int
    warnings: tuple[str, ...] = ()


def parse_particle_attributes(data: bytes, chunk) -> ParticleAttributes | None:
    """Decode the confirmed version-1 PTCL/ATTS record.

    Returns ``None`` for a truncated record.  The caller still preserves the
    original particle OBJT bytes, so an undecodable emitter remains lossless.
    """

    available = chunk.available_size
    if available < PARTICLE_ATTS_V1_SIZE:
        return None
    values = struct.unpack_from(
        ">h12f11i", data, chunk.payload_offset)
    version = values[0]
    vectors = values[1:13]
    integers = values[13:]
    warnings = []
    if version != 1:
        warnings.append(
            f"PTCL ATTS version {version} uses the version-1 layout "
            "provisionally.")
    if available > PARTICLE_ATTS_V1_SIZE:
        warnings.append(
            f"PTCL ATTS has {available - PARTICLE_ATTS_V1_SIZE} trailing "
            "byte(s), preserved unchanged.")
    return ParticleAttributes(
        version=version,
        accel_start=tuple(vectors[0:3]),
        accel_end=tuple(vectors[3:6]),
        magnify_start=tuple(vectors[6:9]),
        magnify_end=tuple(vectors[9:12]),
        collide=integers[0],
        start_speed=integers[1],
        num_contexts=integers[2],
        context_lifetime=integers[3],
        context_start_generation=integers[4],
        context_stop_generation=integers[5],
        birth_rate=integers[6],
        lifetime=integers[7],
        start_size=integers[8],
        end_size=integers[9],
        noise=integers[10],
        warnings=tuple(warnings),
    )
