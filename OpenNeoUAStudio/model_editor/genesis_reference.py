"""Reference data for the Genesis material, written from the file formats.

Nothing here is copied from a game file. The five animation regions (``ATLAS_REGIONS``)
are plain coordinates that point into the ``FX2.ILBM`` atlas of the installed SET, which
the person owns; the atlas itself is never embedded. ``synthetic_fx_texture`` makes a
generated stand-in for tests and for a missing atlas.
"""

import math
import struct

from studio.assets.animated_polygons import area_material_bytes
from studio.formats.images import iff_chunk

FRAME_TIME = 80
BITMAP_CLASS = "ilbm.class"
BITMAP_NAME = "FX2.ILBM"

# One triangle of the atlas per animation phase (texture coordinates in atlas pixels).
ATLAS_REGIONS = (
    ((20, 53), (56, 1), (49, 65)),
    ((4, 67), (14, 1), (28, 68)),
    ((89, 65), (99, 3), (135, 66)),
    ((42, 59), (84, 2), (99, 60)),
    ((213, 255), (235, 212), (255, 255)),
)

# area.class blocks: the triangle and the quad material, each with its own animation name.
TRIANGLE_AREA = area_material_bytes((1, 4, 0, 14, 0), (1, 0, 0, 0, 0x8A, 0, 0x8000), "GENES3-1.ANM")
QUAD_AREA = area_material_bytes((1, 4, 0, 0, 0), (1, 0, 0, 1, 0x8A, 0, 0x8000), "GENES4-1.ANM")


def _vanm_bytes():
    bitmap_class = BITMAP_CLASS.encode("latin-1") + b"\0"
    bitmaps = BITMAP_NAME.encode("latin-1") + b"\0"
    bitmaps += b"\0" * (len(bitmaps) % 2)   # the name list keeps an even length
    data = struct.pack(">h", len(bitmap_class)) + bitmap_class
    data += struct.pack(">h", len(bitmaps)) + bitmaps + struct.pack(">h", sum(len(r) + 1 for r in ATLAS_REGIONS))
    for region in ATLAS_REGIONS:
        data += struct.pack(">h", len(region)) + bytes(c for uv in region for c in uv)
    data += struct.pack(">h", len(ATLAS_REGIONS))
    for index in range(len(ATLAS_REGIONS)):
        data += struct.pack(">ihh", FRAME_TIME, 0, index)
    chunk = b"DATA" + struct.pack(">I", len(data)) + data + (b"\0" if len(data) % 2 else b"")
    return b"FORM" + struct.pack(">I", len(chunk) + 4) + b"VANM" + chunk


TRIANGLE_ANIMATION = _vanm_bytes()


def synthetic_fx_texture():
    """A generated 256 x 256 VBMP plasma pattern: a stand-in for the FX2 atlas, never a game file."""
    pixels = bytearray(256 * 256)
    for y in range(256):
        for x in range(256):
            wave = (math.sin(x / 11.0) + math.sin(y / 13.0) + math.sin((x + y) / 17.0)) / 3.0
            pixels[y * 256 + x] = 1 + int((wave + 1.0) * 0.5 * 253)
    head = struct.pack(">3H", 256, 256, 0)
    payload = b"VBMP" + iff_chunk(b"HEAD", head) + iff_chunk(b"BODY", bytes(pixels))
    return iff_chunk(b"FORM", payload)
