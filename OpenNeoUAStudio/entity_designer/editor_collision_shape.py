"""CollisionEditorWindow mixin: collision shapes: status, preview, generation (bake), import/export."""

from __future__ import annotations

from dataclasses import replace
import json
from pathlib import Path
import re
import sys
import tempfile

from PySide6.QtCore import (
    QProcess,
    QProcessEnvironment,
    QTimer,
)
from PySide6.QtWidgets import (
    QFileDialog,
    QMessageBox,
)

from studio.exchange.portable import find_existing_path
from entity_designer.script_model import (
    _collision_shape_export_filename,
    _data_root_for_path,
    CollisionProject,
    VEHICLE,
    WEAPON,
)
from entity_designer.shape import (
    geometry_fingerprint,
    parse_collision_shape,
    read_collision_shape,
    write_collision_shape,
)
from entity_designer.widgets import (
    _geometry_component_key,
)


class _CollisionShapeMixin:
    """Part of CollisionEditorWindow; `self` is always the CollisionEditorWindow."""

    def _prepare_collision_tracer(self, values) -> None:
        """Use a configured tracer only when the normal model has no geometry."""
        from entity_designer import destruction_fx as fx
        from entity_designer.script_model import _load_3ds_family, _resolve_data_asset_path

        root = self._collision_shape_root_owner()
        objects = self.family.all_objects() if self.family is not None else ()
        has_geometry = any(
            obj.skeleton is not None and obj.skeleton.polygons
            and (root is None or obj.owner_path == root
                 or obj.owner_path.startswith(root.rstrip("/") + "/"))
            for obj in objects)
        if self._active_visual_reference is not None and root is None:
            has_geometry = False
        tracer = fx.parse_tracer(values) if not has_geometry else None
        path = (_resolve_data_asset_path(tracer.mesh, self._active_script_path,
                                         self._active_base_path)
                if tracer is not None else None)
        key = None
        if path is not None and path.suffix.casefold() == ".3ds":
            try:
                stat = path.stat()
                key = (str(path), stat.st_mtime_ns, stat.st_size, tracer)
            except OSError:
                pass
        if key == getattr(self, "_collision_tracer_key", None):
            return
        self._collision_tracer_key = key
        self._collision_tracer_family = None
        if key is not None:
            try:
                family = _load_3ds_family(path)
                for obj in family.all_objects():
                    if obj.skeleton is not None:
                        obj.skeleton.points = [
                            (x * tracer.size_x + tracer.pos[0],
                             y * tracer.size_y + tracer.pos[1],
                             (z - 0.5) * tracer.size_z + tracer.pos[2])
                            for x, y, z in obj.skeleton.points]
                self._collision_tracer_family = family
            except (OSError, ValueError):
                self._collision_tracer_key = None
        self._collision_geometry_cache_key = None
        self._refresh_collision_geometry_widget()

    def _sync_collision_model_preview(self) -> None:
        """Switch only the collision viewport to the geometry-only 3DS."""
        family = getattr(self, "_collision_tracer_family", None)
        collision_tab = self.properties_tabs.currentIndex() in (
            self.collision_tab_index, self.collision_shape_tab_index)
        direct_3ds = (collision_tab and family is None
                      and self._active_base_path is not None
                      and self._active_base_path.suffix.casefold() == ".3ds")
        if direct_3ds and not getattr(self, "_collision_direct_3ds_mode", False):
            self._collision_direct_previous_mode = self.viewport._mode
            self.viewport.set_mode("solid")
            self._collision_direct_3ds_mode = True
        elif not direct_3ds and getattr(self, "_collision_direct_3ds_mode", False):
            self.viewport.set_mode(self._collision_direct_previous_mode)
            self._collision_direct_3ds_mode = False
        active = family is not None and collision_tab
        current = getattr(self, "_collision_tracer_preview", False)
        if active and (not current or self.viewport._family_ref is not family):
            if not current:
                self._collision_tracer_camera = self.viewport._camera_state()
                self._collision_tracer_home = self.viewport._home_camera_state
                self._collision_tracer_mode = self.viewport._mode
            self.viewport.load_family(family, None, primary_owner="root")
            self.viewport.set_mode("solid")
            self._shape_preview_settings()
            self.viewport.frame_all()
            self.viewport.capture_reset_view()
            self._collision_tracer_preview = True
        elif not active and current:
            self._collision_tracer_preview = False
            if self.family is not None:
                self.viewport.load_family(
                    self.family, {self._current_owner} if self._current_owner else None,
                    keep_camera=True, primary_owner=self._current_owner)
                self._shape_preview_settings()
                self.viewport.set_mode(self._collision_tracer_mode)
                self.viewport._set_camera_state(self._collision_tracer_camera)
                self.viewport._home_camera_state = self._collision_tracer_home

    def _active_asset_set_id(self) -> int:
        path = self._active_base_path
        if path is None:
            return 0
        for part in reversed(path.resolve(strict=False).parts):
            match = re.fullmatch(r"set(\d+)", part, re.IGNORECASE)
            if match:
                return int(match.group(1))
        return 0

    def _active_collision_shape_state(self) -> str:
        if (self.project.target_category == VEHICLE
                and hasattr(self, "collision_shape_state_combo")):
            state = self.collision_shape_state_combo.currentData()
            if state in ("normal", "wait", "fire"):
                return state
        return "normal"

    @staticmethod
    def _shape_slot_attr(state: str, suffix: str = "") -> str:
        prefix = "collision_shape" if state == "normal" else f"collision_shape_{state}"
        return f"{prefix}{suffix}"

    def _get_shape_slot(self, field: str = "", state: str | None = None):
        target_state = state or self._active_collision_shape_state()
        return getattr(self.project, self._shape_slot_attr(target_state, field))

    def _set_shape_slot(self, field: str, value, state: str | None = None) -> None:
        target_state = state or self._active_collision_shape_state()
        setattr(self.project, self._shape_slot_attr(target_state, field), value)

    def _on_collision_shape_state_changed(self, _index: int = 0) -> None:
        state = self._active_collision_shape_state()
        if hasattr(self, "toolbar_model_state_combo"):
            idx = self.toolbar_model_state_combo.findData(state)
            if idx < 0:
                idx = self.toolbar_model_state_combo.findData("normal")
            if idx >= 0 and self.toolbar_model_state_combo.currentIndex() != idx:
                self.toolbar_model_state_combo.setCurrentIndex(idx)
        self._refresh_collision_geometry_widget()
        self._shape_preview_settings()
        self._sync_collision_shape_status()
        self._sync_collision_generation_controls()

    def _collision_shape_warnings(self) -> list[str]:
        shape = self._get_shape_slot()
        if shape is None:
            return []
        warnings = []
        scale = (self.project.model_scale_x, self.project.model_scale_y,
                 self.project.model_scale_z)
        rotation = (self.project.model_rotation_x,
                    self.project.model_rotation_y,
                    self.project.model_rotation_z)
        if any(abs(a - b) > 1e-5 for a, b in zip(scale, shape.scale)):
            warnings.append("visual scale differs from generation metadata")
        if any(abs(a - b) > 1e-5
               for a, b in zip(rotation, shape.rotation)):
            warnings.append("visual rotation differs from generation metadata")
        owners = self._get_shape_slot("_owners")
        selected_keys = self._get_shape_slot("_components")
        if self.family is not None and selected_keys is None:
            warnings.append(
                "source selection not stored; geometry revision unverified")
        if (owners and selected_keys is not None and self.family is not None
                and self._collision_geometry_cache_key
                == self._current_collision_geometry_source_key()):
            by_key = {
                _geometry_component_key(component): component
                for component in self._collision_geometry_components
            }
            keys = tuple(selected_keys)
            missing = [key for key in keys if key not in by_key]
            parts = [
                (key, by_key[key].triangles)
                for key in keys if key in by_key
            ]
            fingerprint = self._collision_geometry_fingerprints.get(keys)
            if fingerprint is None and parts:
                fingerprint = geometry_fingerprint(parts)
                self._collision_geometry_fingerprints[keys] = fingerprint
            if (missing or (fingerprint is not None
                            and fingerprint != shape.source_hash)):
                warnings.append(
                    "source fingerprint differs from the current geometry "
                    "selection or one or more selected components disappeared")
        return warnings

    def _is_laser_weapon(self) -> bool:
        return (self.project.target_category == WEAPON
                and getattr(self, "_active_vehicle_model", "").strip().casefold() == "laser")

    def _is_mortar_weapon(self) -> bool:
        """Mortars are only commanded, never boarded: no HUD wireframe, no fire volume."""
        return (self.project.target_category == WEAPON
                and getattr(self, "_active_vehicle_model", "").strip().casefold()
                == "artillery_shell")

    def _is_kamikaze_weapon(self) -> bool:
        """Kamikazes explode on contact: no red legacy radius, no fire volume."""
        return (self.project.target_category == WEAPON
                and getattr(self, "_active_vehicle_model", "").strip().casefold()
                == "kamikaze")

    def _sync_collision_shape_status(self) -> None:
        shape = self._get_shape_slot()
        shape_path = self._get_shape_slot("_path")
        self.viewport.set_collision_shape(shape)
        self.collision_geometry_widget.set_shape(shape)
        if shape is None:
            if shape_path:
                self.collision_shape_status.setText(
                    "Script references a shape file that is not loaded: "
                    f"{shape_path}")
            else:
                self.collision_shape_status.setText("No collision shape loaded.")
            self.export_collision_shape_button.setEnabled(False)
            self._sync_collision_overwrite_button()
            return
        enabled_count = sum(hull.enabled for hull in shape.hulls)
        quality = f"{shape.quality.capitalize()} quality" if shape.quality else "Quality unknown"
        details = f"Shape loaded: {enabled_count}/{len(shape.hulls)} active parts — {quality}"
        if shape_path:
            details += f" — {Path(shape_path).name}"
        warnings = self._collision_shape_warnings()
        scale_warning = (
            "visual scale differs from generation metadata" in warnings)
        rotation_warning = (
            "visual rotation differs from generation metadata" in warnings)
        if scale_warning or rotation_warning:
            details += "\nVisual transform warning: " + (
                "scale and rotation differ from the generated shape."
                if scale_warning and rotation_warning else
                "scale differs from the generated shape."
                if scale_warning else
                "rotation differs from the generated shape.")
        self.collision_shape_status.setText(details)
        self.export_collision_shape_button.setEnabled(
            enabled_count > 0 and self._collision_bake_process is None
            and not self._is_laser_weapon())
        self._sync_collision_overwrite_button()

    def _sync_collision_overwrite_button(self) -> None:
        """Overwrite needs a shape, the .collision file it belongs to and
        changes that file does not have yet."""

        shape = self._get_shape_slot()
        file_path = self._get_shape_slot("_file_path")
        self.overwrite_collision_shape_button.setEnabled(
            shape is not None and any(h.enabled for h in shape.hulls)
            and bool(file_path)
            and self._collision_bake_process is None
            and not self._is_laser_weapon()
            and self._collision_shape_differs_from_file(shape, file_path))

    def _collision_shape_differs_from_file(self, shape, file_path) -> bool:
        """The last imported or written shape is the export baseline."""

        baseline = CollisionProject()
        baseline.restore(self._export_baseline)
        state = self._active_collision_shape_state()
        return (getattr(baseline, self._shape_slot_attr(state, "_file_path")) != file_path
                or getattr(baseline, self._shape_slot_attr(state)) != shape)

    def _collision_shape_components_changed(self) -> None:
        shape = self._get_shape_slot()
        if shape is None or self.collision_geometry_widget._shape is not shape:
            return
        keys = self.collision_geometry_widget.enabled_shape_keys()
        # A convex part with its own row follows that row; otherwise the
        # component row switches all parts it owns.
        states = self.collision_geometry_widget.hull_row_states()
        hulls = tuple(replace(hull, enabled=states.get(index, (
            hull.source_component or f"@hull:{index}") in keys))
            for index, hull in enumerate(shape.hulls))
        if hulls == shape.hulls:
            return
        state = self._active_collision_shape_state()
        self._push_undo()
        self._set_shape_slot("", replace(shape, hulls=hulls), state)
        baseline = CollisionProject()
        baseline.restore(self._export_baseline)
        if self._get_shape_slot("", state) == getattr(baseline, self._shape_slot_attr(state)):
            # Returning to the saved hull state also restores its existing file reference.
            self._set_shape_slot("_file_path", getattr(baseline, self._shape_slot_attr(state, "_file_path")), state)
            self._set_shape_slot("_path", getattr(baseline, self._shape_slot_attr(state, "_path")), state)
        else:
            self._set_shape_slot("_file_path", "", state)
            self._set_shape_slot("_path", "", state)
        self._set_modified(self.project.snapshot() != self._export_baseline)
        self._sync_all()

    def _shape_preview_settings(self) -> None:
        self.viewport.set_model_preview_scale(
            self.project.model_scale_x, self.project.model_scale_y,
            self.project.model_scale_z)
        self.viewport.set_model_preview_rotation(
            self.project.model_rotation_x, self.project.model_rotation_y,
            self.project.model_rotation_z)
        self.viewport.set_ground_alignment(
            self.project.target_category == VEHICLE,
            self.project.overeof_enabled, self.project.overeof)
        self.viewport.set_collision_shape(self._get_shape_slot())

    def _current_collision_geometry_source_key(self):
        if self.family is None:
            return None
        reference = self._active_visual_reference
        reference_key = None if reference is None else (
            reference.block.kind, reference.block.object_id,
            reference.vp_normal, reference.base_normal,
            reference.three_ds_normal)
        source_path = (
            str(self._active_base_path.resolve(strict=False))
            if self._active_base_path else "")
        return (
            source_path, id(self.family), reference_key,
            self._collision_shape_root_owner(), self._current_owner,
            self.project.source_model, getattr(self, "_collision_tracer_key", None))

    def _set_collision_geometry_preview(
            self, triangles, highlighted=None, excluded=None) -> None:
        self._collision_geometry_preview = (
            tuple(triangles) if triangles else None)
        widget = getattr(self, "collision_geometry_widget", None)
        components = (widget.pickable_components()
                      if widget is not None and (triangles or highlighted or excluded)
                      else ())
        self.viewport.set_geometry_component_preview(
            self._collision_geometry_preview, highlighted, excluded,
            {_geometry_component_key(component): component.triangles
             for component in components})

    def _refresh_collision_geometry_widget(self) -> None:
        widget = getattr(self, "collision_geometry_widget", None)
        if widget is None:
            return
        source_key = self._current_collision_geometry_source_key()
        if source_key == self._collision_geometry_cache_key:
            return
        self._collision_geometry_fingerprints.clear()
        if self.family is None:
            self._collision_geometry_cache_key = None
            self._collision_geometry_components = ()
            self._collision_geometry_triangles_by_owner = {}
            self._collision_geometry_owners = ()
            widget.set_geometry(None, None, (), {}, None)
            self._set_collision_geometry_preview(None)
            self._sync_collision_generation_controls()
            return

        geometry_family = getattr(self, "_collision_tracer_family", None) or self.family
        root_owner = ("root" if geometry_family is not self.family
                      else self._collision_shape_root_owner())
        eligible = [
            obj for obj in geometry_family.all_objects()
            if obj.skeleton is not None and (
                root_owner is None
                or obj.owner_path == root_owner
                or obj.owner_path.startswith(root_owner.rstrip("/") + "/"))
        ]
        if not eligible:
            self._collision_geometry_cache_key = source_key
            self._collision_geometry_components = ()
            self._collision_geometry_triangles_by_owner = {}
            self._collision_geometry_owners = ()
            widget.set_geometry(self.family, root_owner, (), {}, source_key)
            self._sync_collision_generation_controls()
            return

        from entity_designer.mesh_parts import split_triangle_components

        previous_scope = self.viewport.visible_owners()
        previous_camera = self.viewport._camera_state()
        previous_home_camera = self.viewport._home_camera_state
        owner_triangles = {}
        components = ()
        error = None
        try:
            self.viewport.load_family(
                geometry_family, {obj.owner_path for obj in eligible},
                keep_camera=True, primary_owner=root_owner)
            self._shape_preview_settings()
            owner_triangles = {
                obj.owner_path: tuple(
                    self.viewport.local_owner_triangles(obj.owner_path))
                for obj in eligible
            }
            components = split_triangle_components([
                (owner, triangles)
                for owner, triangles in owner_triangles.items()
            ], split_regions=True)
        except (TypeError, ValueError, RuntimeError) as exc:
            error = str(exc)
        finally:
            self.viewport.load_family(
                (geometry_family if getattr(self, "_collision_tracer_preview", False)
                 else self.family), previous_scope, keep_camera=True,
                primary_owner=("root" if getattr(self, "_collision_tracer_preview", False)
                               else self._current_owner))
            self._shape_preview_settings()
            self.viewport._set_camera_state(previous_camera)
            self.viewport._home_camera_state = previous_home_camera

        self._collision_geometry_cache_key = source_key
        self._collision_geometry_components = tuple(components)
        self._collision_geometry_triangles_by_owner = owner_triangles
        self._collision_geometry_owners = tuple(sorted(owner_triangles))
        widget.set_geometry(
            geometry_family, root_owner, self._collision_geometry_components,
            owner_triangles, source_key)
        if error:
            widget.summary_label.setText(f"Geometry unavailable: {error}")
        self._sync_collision_generation_controls()

    def _sync_collision_generation_controls(self) -> None:
        process_running = self._collision_bake_process is not None
        shape_allowed = not self._is_laser_weapon()
        widget = getattr(self, "collision_geometry_widget", None)
        has_selection = bool(
            widget is not None and widget.selected_components())
        if hasattr(self, "generate_collision_shape_button"):
            self.generate_collision_shape_button.setEnabled(
                shape_allowed and self.family is not None and has_selection and not process_running)
            self.collision_shape_quality.setEnabled(not process_running)
            self.import_collision_shape_button.setEnabled(
                shape_allowed and self._current_set_bas_path() is not None and not process_running)
            active_shape = self._get_shape_slot()
            self.export_collision_shape_button.setEnabled(
                active_shape is not None
                and any(h.enabled for h in active_shape.hulls)
                and not process_running and shape_allowed)
            self.export_collision_shape_action.setEnabled(
                self.export_collision_shape_button.isEnabled())
            self.delete_collision_shape_button.setEnabled(
                active_shape is not None and not process_running and shape_allowed)
            self._sync_collision_overwrite_button()
            self.collision_shape_progress.setVisible(
                process_running and not self._collision_bake_cancelled)
            if widget is not None:
                widget.setEnabled(not process_running)

    def collision_bake_request(self) -> dict:
        """The bake job for the selected components, exactly as the button sends it.

        Shared by the button and the MCP (studio_mcp/collision_worker.py), so a shape
        generated from either is the same. Raises ValueError with the reason when it
        cannot be built."""

        self._refresh_collision_geometry_widget()
        if self.family is None:
            raise ValueError("no model loaded")
        if (self._active_visual_reference is not None
                and not (self._active_visual_reference.three_ds_normal
                         or self._active_visual_reference.base_normal)
                and self._active_visual_reference.vp_normal is not None
                and self._collision_shape_root_owner() is None
                and not getattr(self, "_collision_tracer_family", None)):
            raise ValueError(
                "Generation unavailable: active VP has no model geometry.")
        selected_components = (
            self.collision_geometry_widget.selected_components())
        if not selected_components:
            raise ValueError("Select at least one geometry component.")
        try:
            parts = [
                {
                    "owner": _geometry_component_key(component),
                    "model_owner": component.owner,
                    "component_id": component.component_id,
                    "group": component.group_id,
                    "triangles": component.triangles,
                }
                for component in selected_components
            ]
            request = {
                "source": self.project.source_model
                or self.project.source_base or "Model",
                "parts": parts,
                "scale": [
                    self.project.model_scale_x,
                    self.project.model_scale_y,
                    self.project.model_scale_z,
                ],
                "rotation": [
                    self.project.model_rotation_x,
                    self.project.model_rotation_y,
                    self.project.model_rotation_z,
                ],
                "asset_set": self._active_asset_set_id(),
                "quality": self.collision_shape_quality.currentData(),
            }
            # Validates the payload the worker will read.
            json.dumps(request, allow_nan=False, separators=(",", ":"))
        except (TypeError, ValueError, RuntimeError) as exc:
            raise ValueError(f"Generation unavailable: {exc}") from exc
        return request

    def generate_collision_shape(self) -> None:
        if self._is_laser_weapon() or self._collision_bake_process is not None:
            return
        self._refresh_collision_geometry_widget()
        if self.family is None:
            return
        try:
            request = self.collision_bake_request()
        except ValueError as exc:
            self.collision_shape_status.setText(str(exc))
            return
        parts = request["parts"]
        request_bytes = json.dumps(
            request, allow_nan=False, separators=(",", ":")).encode("utf-8")

        spheres = self.project.spheres()
        if spheres:
            answer = QMessageBox.question(
                self, "Generate Collision Shape",
                "OpenNeoUA collision spheres will be removed from the Studio "
                "project after generation succeeds. The legacy radius is kept "
                "because other game functions use it. Export the shape and "
                "update the script to apply these changes. Continue?",
                QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
                QMessageBox.StandardButton.No)
            if answer != QMessageBox.StandardButton.Yes:
                return

        generation_tempdir = tempfile.TemporaryDirectory(
            prefix="OpenNeoUAStudio-collision-")
        input_path = Path(generation_tempdir.name) / "input.json"
        output_path = Path(generation_tempdir.name) / "output.json"
        try:
            input_path.write_bytes(request_bytes)
        except OSError as exc:
            generation_tempdir.cleanup()
            self.collision_shape_status.setText(
                f"Generation could not start: {exc}")
            return

        process = QProcess(self)
        process.setProcessChannelMode(QProcess.ProcessChannelMode.SeparateChannels)
        process.setWorkingDirectory(str(Path(__file__).resolve().parents[1]))
        process.setProcessEnvironment(QProcessEnvironment.systemEnvironment())
        if getattr(sys, "frozen", False):
            program = sys.executable
            arguments = [
                "--collision-bake-worker", str(input_path), str(output_path)]
        else:
            program = sys.executable
            arguments = [
                str(Path(__file__).resolve().parents[1] / "main.py"),
                "--collision-bake-worker",
                str(input_path), str(output_path),
            ]
        process.setProgram(program)
        process.setArguments(arguments)
        process.finished.connect(
            lambda code, status, p=process:
            self._collision_shape_generated(p, code, status))
        process.errorOccurred.connect(
            lambda error, p=process:
            self._collision_shape_bake_error(p, error))
        self._collision_bake_process = process
        self._collision_bake_cancelled = False
        self._collision_bake_tempdir = generation_tempdir
        self._collision_bake_context = {
            "source_path": (str(self._active_base_path.resolve(strict=False))
                            if self._active_base_path else ""),
            "source_model": self.project.source_model,
            "source_key": self._collision_geometry_cache_key,
            "project_snapshot": self.project.snapshot(),
            "scale": tuple(request["scale"]),
            "rotation": tuple(request["rotation"]),
            "owners": request["parts"],
            "output_path": str(output_path),
        }
        self.collision_shape_status.setText(
            f"Generating {len(parts)} selected parts at "
            f"{request['quality']} quality…")
        self._sync_collision_generation_controls()
        process.start()

    def _collision_shape_bake_error(self, process, error) -> None:
        if process is not self._collision_bake_process:
            return
        if self._collision_bake_cancelled:
            return
        if process.state() == QProcess.ProcessState.NotRunning:
            detail = process.errorString()
            self._collision_bake_process = None
            self._sync_collision_generation_controls()
            self._cleanup_collision_bake_tempdir()
            self.collision_shape_status.setText("Generation failed.")
            QMessageBox.warning(
                self, "Collision shape generation failed", detail)

    def _cleanup_collision_bake_tempdir(self) -> None:
        temporary = self._collision_bake_tempdir
        self._collision_bake_tempdir = None
        if temporary is not None:
            try:
                temporary.cleanup()
            except OSError:
                pass

    def _collision_shape_generated(self, process, exit_code, status) -> None:
        # After a successful generation open the export dialog at once, so the
        # user sees that the shape must be exported to be used by the game.
        if self._collision_shape_bake_finished(process, exit_code, status):
            QTimer.singleShot(0, self.export_collision_shape)

    def _collision_shape_bake_finished(
            self, process, exit_code, _status) -> bool:
        """Apply the worker result; True when the new shape was stored."""

        if process is not self._collision_bake_process:
            return False
        stderr = bytes(process.readAllStandardError()).decode(
            "utf-8", errors="replace").strip()
        context = getattr(self, "_collision_bake_context", {})
        cancelled = self._collision_bake_cancelled
        self._collision_bake_process = None
        self._sync_collision_generation_controls()
        process.deleteLater()
        response = None
        response_error = ""
        try:
            response = json.loads(
                Path(context["output_path"]).read_text(encoding="utf-8"))
        except (KeyError, OSError, ValueError) as exc:
            response_error = str(exc)
        self._cleanup_collision_bake_tempdir()
        if cancelled:
            self.collision_shape_status.setText("Generation cancelled.")
            return False
        current_source = (
            str(self._active_base_path.resolve(strict=False))
            if self._active_base_path else "")
        if (current_source != context.get("source_path")
                or self.project.source_model != context.get("source_model")
                or self._current_collision_geometry_source_key()
                != context.get("source_key")
                or tuple((self.project.model_scale_x,
                          self.project.model_scale_y,
                          self.project.model_scale_z)) != context.get("scale")
                or tuple((self.project.model_rotation_x,
                          self.project.model_rotation_y,
                          self.project.model_rotation_z))
                != context.get("rotation")):
            self.collision_shape_status.setText(
                "Generation discarded because the model changed.")
            return False
        if self.project.snapshot() != context.get("project_snapshot"):
            self.collision_shape_status.setText(
                "Generation discarded because project data changed.")
            return False
        if exit_code != 0 or (response and response.get("error")):
            detail = ((str(response.get("error")) if response else "")
                      or stderr or response_error or "worker error")
            self.collision_shape_status.setText(
                "Generation failed.")
            QMessageBox.warning(
                self, "Collision shape generation failed",
                detail if exit_code != 0
                else f"Worker returned an error: {detail}")
            return False
        try:
            if response is None:
                raise ValueError(response_error or "missing worker output")
            shape = parse_collision_shape(response["shape"])
            bake_warnings = tuple(str(value) for value in response.get(
                "warnings", ()))
        except (ValueError, KeyError, TypeError) as exc:
            self.collision_shape_status.setText(
                "Generation returned invalid data.")
            QMessageBox.warning(
                self, "Collision shape generation failed",
                f"Worker response could not be validated: {exc}")
            return False
        state = self._active_collision_shape_state()
        self._push_undo()
        self._set_shape_slot("", shape, state)
        self._set_shape_slot("_path", "", state)
        self._set_shape_slot("_file_path", "", state)
        selected_parts = tuple(context.get("owners", ()))
        self._set_shape_slot("_owners", tuple(sorted({
            part["model_owner"] for part in selected_parts
        })), state)
        self._set_shape_slot("_components", tuple(
            part["owner"] for part in selected_parts), state)
        self._set_shape_slot("_warnings", bake_warnings, state)
        self.project.compound.clear()
        self.project.sphere_isolation_active = False
        self._selected = -1
        self._selected_spheres.clear()
        self._shape_preview_settings()
        self._set_modified()
        self._sync_all()
        self._sync_collision_shape_status()
        return True

    def delete_collision_shape(self) -> None:
        if (self._collision_bake_process is not None
                or self._get_shape_slot() is None):
            return
        state = self._active_collision_shape_state()
        self._push_undo()
        self._set_shape_slot("", None, state)
        self._set_shape_slot("_path", "", state)
        self._set_shape_slot("_file_path", "", state)
        self._set_shape_slot("_owners", None, state)
        self._set_shape_slot("_components", None, state)
        self._set_shape_slot("_warnings", (), state)
        self._shape_preview_settings()
        self._sync_all()
        self._set_modified()
        self.statusBar().showMessage("Collision shape deleted.", 4500)

    def import_collision_shape(self) -> None:
        if self._current_set_bas_path() is None:
            QMessageBox.information(
                self, "SET required",
                "Open a SET.BAS archive in the Entity Designer before "
                "importing a collision shape.")
            return
        path, _ = QFileDialog.getOpenFileName(
            self, "Import collision shape", str(self._last_directory),
            "Collision shape (*.collision);;All files (*)")
        if not path:
            return
        source = Path(path)
        try:
            shape = read_collision_shape(source)
        except (OSError, ValueError) as exc:
            QMessageBox.warning(self, "Invalid collision shape", str(exc))
            return
        data_root = _data_root_for_path(source)
        script_path = ""
        if data_root is not None:
            try:
                script_path = source.resolve(strict=False).relative_to(
                    data_root.parent).as_posix()
            except ValueError:
                pass
        state = self._active_collision_shape_state()
        self._push_undo()
        self._set_shape_slot("", shape, state)
        self._set_shape_slot("_path", script_path, state)
        self._set_shape_slot("_file_path", str(
            source.resolve(strict=False)), state)
        self._set_shape_slot("_owners", None, state)
        self._set_shape_slot("_components", None, state)
        self._set_shape_slot("_warnings", (), state)
        self._shape_preview_settings()
        self._sync_all()
        self._mark_collision_shape_exported()
        self._last_directory = source.parent
        if shape.scale != (
                self.project.model_scale_x, self.project.model_scale_y,
                self.project.model_scale_z) or shape.rotation != (
                self.project.model_rotation_x, self.project.model_rotation_y,
                self.project.model_rotation_z):
            self.statusBar().showMessage(
                "Imported shape transform metadata differs from this model.",
                9000)

    def export_collision_shape(self) -> None:
        if self.collision_geometry_widget._selection_timer.isActive():
            self.collision_geometry_widget._flush_selection_changed()
        state = self._active_collision_shape_state()
        shape = self._get_shape_slot("", state)
        if shape is None:
            return
        default_name = _collision_shape_export_filename(self.project)
        stem = Path(default_name).stem
        if stem.casefold().endswith("_normal") and self.project.target_category == VEHICLE:
            stem = stem[:-len("_normal")]
        if state != "normal" and not stem.casefold().endswith(f"_{state}"):
            stem = f"{stem}_{state}"
        default_name = f"{stem}.collision"
        data_root = _data_root_for_path(
            self._active_base_path, self._active_script_path)
        file_path = self._get_shape_slot("_file_path", state)
        if data_root is not None:
            initial = (find_existing_path(data_root, "Collisions")
                       or data_root / "Collisions") / default_name
        elif file_path:
            initial = Path(file_path)
            if state == "normal" and initial.stem.casefold().endswith("_normal"):
                initial = initial.with_name(default_name)
        else:
            initial = self._last_directory / default_name
        path, _ = QFileDialog.getSaveFileName(
            self, "Export collision shape", str(initial),
            "Collision shape (*.collision)")
        if not path:
            return
        target = Path(path)
        if target.suffix.casefold() != ".collision":
            target = target.with_suffix(".collision")
        self._write_collision_shape(shape, target)

    def overwrite_collision_shape(self) -> None:
        """Rewrite the .collision file the shape came from, without a file dialog."""

        if self.collision_geometry_widget._selection_timer.isActive():
            self.collision_geometry_widget._flush_selection_changed()
        shape = self._get_shape_slot()
        file_path = self._get_shape_slot("_file_path")
        if shape is None or not file_path:
            return
        answer = QMessageBox.question(
            self, "Overwrite collision shape",
            f"Overwrite the collision shape file?\n\n{file_path}",
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
            QMessageBox.StandardButton.No)
        if answer != QMessageBox.StandardButton.Yes:
            return
        self._write_collision_shape(shape, Path(file_path))

    def _write_collision_shape(self, shape, target: Path) -> None:
        """Write ``shape`` to ``target`` and make it the unit's shape file."""

        try:
            target.parent.mkdir(parents=True, exist_ok=True)
            write_collision_shape(target, shape)
        except (OSError, ValueError) as exc:
            QMessageBox.critical(self, "Shape export failed", str(exc))
            return
        root = _data_root_for_path(target)
        canonical = ""
        if root is not None:
            try:
                canonical = target.resolve(strict=False).relative_to(
                    root.parent).as_posix()
            except ValueError:
                pass
        state = self._active_collision_shape_state()
        self._push_undo()
        self._set_shape_slot("_file_path", str(
            target.resolve(strict=False)), state)
        self._set_shape_slot("_path", canonical, state)
        self._sync_all()
        self._mark_collision_shape_exported()
        self._last_directory = target.parent
        self._sync_collision_shape_status()
        self.statusBar().showMessage(
            f"Shape exported: {canonical or target.name}.", 5000)
