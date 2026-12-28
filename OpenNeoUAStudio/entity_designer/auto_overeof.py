"""Studio mirror of the engine's automatic ``overeof`` (``ypabact_overeof.cpp``).

With no authored value the ground height is the lowest point, y pointing down,
among the hull collisions and every mounted Unit Gun / module in rest pose.
"""

from __future__ import annotations

from dataclasses import dataclass

DEFAULT_OVEREOF = 25.0


@dataclass(frozen=True)
class AutoOvereof:
    value: float
    hull: float | None
    lowest_gun: float | None

    def detail(self) -> str:
        parts = ([f"hull {self.hull:g}"] if self.hull is not None
                 else [f"no collision: default {DEFAULT_OVEREOF:g}"])
        if self.lowest_gun is not None:
            parts.append(f"lowest gun {self.lowest_gun:g}")
        return " · ".join(parts)


def unit_extent(shape, spheres, legacy=None) -> float | None:
    """Downward reach of one unit: shape, else spheres, else vanilla radius."""

    if shape is not None:
        heights = [vertex[1] for hull in shape.hulls if hull.enabled
                   for vertex in hull.vertices]
        if heights:
            return float(max(heights))
    heights = [sphere.y + sphere.radius for sphere in spheres
               if sphere.radius > 0.01]
    if heights:
        return float(max(heights))
    if legacy is not None and legacy.radius > 0.01:
        return float(legacy.radius)
    return None


def compute(hull: float | None, guns) -> AutoOvereof:
    """``guns`` holds one ``(mount_y, gun_extent_or_None)`` pair per mount."""

    reaches = [float(mount_y) + float(extent or 0.0) for mount_y, extent in guns]
    lowest = round(max(reaches), 2) if reaches else None
    hull = None if hull is None else round(hull, 2)
    value = hull if hull is not None else DEFAULT_OVEREOF
    if lowest is not None:
        value = max(value, lowest)
    return AutoOvereof(max(0.0, value), hull, lowest)
