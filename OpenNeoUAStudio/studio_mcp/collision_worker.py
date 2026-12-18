"""Generate collision profiles through Studio's Entity Designer, without a window.

Runs as a separate process (python -m studio_mcp.collision_worker request.json) because the
Entity Designer needs a Qt application. The job is built by the same
``CollisionEditorWindow.collision_bake_request`` the "Generate" button uses, so the file is
identical to one the user generates in Studio with the same quality.
"""

from __future__ import annotations

import json
import os
import sys
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

STUDIO_ROOT = Path(__file__).resolve().parents[1]
if str(STUDIO_ROOT) not in sys.path:
    sys.path.insert(0, str(STUDIO_ROOT))

from PySide6.QtWidgets import QApplication, QMessageBox  # noqa: E402


def _no_dialogs() -> None:
    """A modal box would hang an offscreen process: turn every box into an error."""

    def refuse(_parent, title, text, *_args, **_kwargs):
        raise RuntimeError(f"{title}: {text}")

    for name in ("critical", "warning", "question", "information"):
        setattr(QMessageBox, name, staticmethod(refuse))


def _slender_projectile_spheres(triangles, animated):
    """Cover the solid body in overlapping sections along its principal axis."""
    import math
    import numpy as np

    effects = set(animated)
    body = [triangle for index, triangle in enumerate(triangles) if index not in effects]
    if not body:
        return []
    points = np.unique(np.asarray(body).reshape(-1, 3), axis=0)
    origin = points.mean(axis=0)
    if len(points) < 3:
        return []
    _, _, axes = np.linalg.svd(points - origin, full_matrices=False)
    axis = axes[0]
    if axis[np.argmax(np.abs(axis))] < 0:
        axis = -axis
    along = (points - origin) @ axis
    transverse = points - origin - along[:, None] * axis
    low, high = float(along.min()), float(along.max())
    length = high - low
    width = float(np.linalg.norm(transverse, axis=1).max())
    if length <= 0 or width <= 0 or length < 1.8 * width:
        return []
    count = min(256, max(2, math.ceil(length / (3.4 * width))))
    spacing = length / count
    radius = math.hypot(spacing / 2, width) * 1.04
    return [
        dict(zip(("x", "y", "z", "radius"),
                 map(float, [*(origin + axis * (low + (i + 0.5) * spacing)), radius])))
        for i in range(count)
    ]


def main() -> int:
    request = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    result = {"ok": False}
    try:
        app = QApplication.instance() or QApplication([])  # noqa: F841 - must stay alive
        _no_dialogs()
        from studio_mcp import core
        os.environ.setdefault("NME_GAME_DATA", str(core.data_root()))
        from entity_designer.editor import CollisionEditorWindow
        from entity_designer.script_model import _collision_shape_export_filename
        from entity_designer.shape import _worker_response, parse_collision_shape, write_collision_shape

        window = CollisionEditorWindow()
        if not window.open_vehicle_script(
                request["script"], object_id=int(request["object_id"]),
                object_kind=request["object_kind"], set_bas_path=request["set_bas"]):
            raise RuntimeError("the script object could not be opened")
        if request.get("operation") == "spheres":
            from dataclasses import asdict
            from entity_designer.sphere_generator import generate_collision_spheres
            animated = []
            triangles = window.viewport.local_owner_triangles(
                window._current_owner, animated_indices=animated)
            profile = {}
            if request["object_kind"] == "new_weapon" and not window._is_laser_weapon():
                from entity_designer.shape import visual_transform_point

                viewport = window.viewport
                triangles = [
                    [visual_transform_point(point, viewport.model_preview_scale,
                                            viewport.model_preview_rotation) for point in triangle]
                    for triangle in triangles
                ]
                sections = _slender_projectile_spheres(triangles, animated)
                if sections:
                    profile = {"spheres": sections, "method": "slender_projectile_sections"}
            if not profile:
                generated = generate_collision_spheres(
                    triangles, request["quality"], animated_triangles=animated)
                profile = asdict(generated)
            result.update(ok=True, **profile,
                          triangle_count=len(triangles),
                          source_model=window.project.source_model)
            print("RESULT_JSON " + json.dumps(result))
            return 0
        if window._is_laser_weapon():
            raise RuntimeError("laser weapons have no collision shape")
        index = window.collision_shape_quality.findData(request["quality"])
        if index < 0:
            raise RuntimeError("quality must be low, normal or high")
        window.collision_shape_quality.setCurrentIndex(index)
        bake = window.collision_bake_request()
        response = _worker_response(bake)
        shape = parse_collision_shape(response["shape"])
        target = Path(request["out_dir"]) / (request.get("file_name")
                                             or _collision_shape_export_filename(window.project))
        if target.suffix.casefold() != ".collision":
            target = target.with_suffix(".collision")
        target.parent.mkdir(parents=True, exist_ok=True)
        write_collision_shape(target, shape)
        result.update(ok=True, path=str(target), source=shape.source, quality=shape.quality,
                      parts=len(bake["parts"]), hulls=len(shape.hulls),
                      metrics=response["metrics"], warnings=response["warnings"])
    except Exception as exc:  # report to the server instead of crashing silently
        result["error"] = f"{type(exc).__name__}: {exc}"
    print("RESULT_JSON " + json.dumps(result))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
