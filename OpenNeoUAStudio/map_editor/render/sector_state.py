"""Resolve runtime building sectors without changing the authored LDF grids."""

def sector_type(doc, lib, col, row):
    typ = int(str(doc.grids['type'][row][col]), 16)
    bid = int(str(doc.grids['blg'][row][col]), 16)
    building = lib.buildings.get(bid) if lib is not None and bid else None
    # LoadBlgMap constructs owned buildings using the prototype SecType.
    if building is not None and doc.grids['own'][row][col]:
        return building.sec_type
    return typ


def sector_file(doc, lib, col, row):
    """External .sector of the cell's building. Like the engine it is drawn with or without an
    owner: typ_map cannot name the dynamic slot of an external sector."""
    bid = int(str(doc.grids['blg'][row][col]), 16)
    building = lib.buildings.get(bid) if lib is not None and bid else None
    return getattr(building, 'sector_file', '') if building is not None else ''
