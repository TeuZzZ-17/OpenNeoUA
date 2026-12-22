"""Run the Map Editor's map checks on one level, without a window.

Runs as a separate process (python -m studio_mcp.level_worker request.json) because the sector library
loads Qt classes, and Qt aborts the whole process when there is no QApplication.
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

from PySide6.QtWidgets import QApplication  # noqa: E402


def main() -> int:
    request = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    result = {"ok": False}
    try:
        app = QApplication.instance() or QApplication([])  # noqa: F841 - must stay alive
        from studio_mcp import core
        os.environ.setdefault("NME_GAME_DATA", str(core.data_root()))
        from map_editor.core.asset_bridge import SetAssets
        from map_editor.core.ldf_model import load_ldf
        from map_editor.core.map_diagnostics import map_issues
        from map_editor.render.sector_mesh import SectorMeshLibrary

        doc = load_ldf(Path(request["level"]))
        issues = map_issues(doc, SectorMeshLibrary(SetAssets(doc.set_number).load()))
        result.update(ok=True, issue_count=len(issues),
                      issues=[{"cell": list(i.cell), "severity": i.severity, "message": i.message}
                              for i in issues[:60]])
    except Exception as exc:  # report to the server instead of crashing silently
        result["error"] = f"{type(exc).__name__}: {exc}"
    print("RESULT_JSON " + json.dumps(result))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
