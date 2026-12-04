"""Constants and helpers shared by the Sector Editor window and its mixins."""

from PySide6.QtCore import QBuffer, QByteArray, QIODevice, Qt

from studio.rendering.asset_viewport import VIEW_PRESETS

STATES = ("Intact", "Damaged", "Heavily damaged", "Destroyed")
COLLISION_MODES = ("Own collision skeleton", "Standard small cell", "Standard large cell")
PREVIEW_ROLE = int(Qt.ItemDataRole.UserRole) + 10
# The Bottom view looks at the underside of the ground: never useful for sectors.
SECTOR_VIEWS = tuple(name for name in VIEW_PRESETS if name != "Bottom")


def png_bytes(image):
    data = QByteArray()
    buffer = QBuffer(data)
    buffer.open(QIODevice.OpenModeFlag.WriteOnly)
    if image.isNull() or not image.save(buffer, "PNG"):
        raise OSError("The sector image could not be encoded.")
    return bytes(data)
