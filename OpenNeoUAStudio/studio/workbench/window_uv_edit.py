"""UV editing of the workbench window: unified UV groups, topology edits, editor refresh, revert and reset."""

from __future__ import annotations

import copy
import json
from PySide6.QtWidgets import QMessageBox
from studio.formats.animation import AnmParseError, delete_anm_vertex, insert_anm_vertex
from studio.ui.uv_editor import (
    apply_uv_vertex_deletion,
    apply_uv_vertex_insertion,
    build_unified_uv_proxy,
    evaluate_unified_uv_proxy,
    plan_uv_edge_insertion,
    plan_uv_vertex_deletion,
    plan_uv_vertex_insertion,
    spread_unified_uvs,
    uv_loops_are_seamless_patch,
    UVLoop,
    UVTopologyError,
)


class _UvEditMixin:
    def _load_persisted_unified_uv_groups(self) -> None:
        groups = self._uv_unified_groups_map()
        groups.clear()
        model_id = self._uv_model_persistence_id()
        if not model_id:
            return
        try:
            raw = self._uv_settings().value(f"uv_unified_groups/{model_id}", "")
            if not raw:
                return
            entries = json.loads(str(raw))
            if not isinstance(entries, list):
                return
            for entry in entries:
                keys = [
                    (str(item[0]), int(item[1]), int(item[2]))
                    for item in entry.get("keys", [])
                    if isinstance(item, (list, tuple)) and len(item) == 3
                ]
                proxy_uvs = [
                    (int(uv[0]), int(uv[1]))
                    for uv in entry.get("proxy_uvs", [])
                    if isinstance(uv, (list, tuple)) and len(uv) == 2
                ]
                raw_weights = entry.get("weights", {})
                if len(keys) < 2 or len(proxy_uvs) < 3 or not isinstance(raw_weights, dict):
                    continue
                weights_by_key = {}
                valid = True
                for k in keys:
                    w = raw_weights.get(f"{k[0]}|{k[1]}|{k[2]}")
                    if not isinstance(w, list) or not w:
                        valid = False
                        break
                    weights_by_key[k] = [[float(val) for val in row] for row in w]
                if not valid:
                    continue
                group_id = frozenset(keys)
                proxy_key = ("@UNIFIED", tuple(sorted(keys, key=repr)))
                groups[group_id] = (proxy_key, weights_by_key, proxy_uvs)
        except Exception:
            groups.clear()

    def _is_current_uv_unified(self) -> bool:
        return getattr(self, "_uv_unified_proxy", None) is not None

    def _uv_unify_action_label(self) -> str:
        return "Separate UVs" if self._is_current_uv_unified() else "Unify UVs"

    def _uv_unify_reason(self) -> str:
        if not self._editing_allowed():
            return "Edit Mode is required."
        if getattr(self, "_uv_timeline", None) is not None:
            return "Unify UVs is not available on animated VANM timelines."
        if self._is_current_uv_unified():
            return ""
        entries = [
            (key, ctx) for key, ctx in self._uv_contexts.items()
            if ctx[1] is not None
            and (ctx[1].class_id or "").lower() == "amesh.class"
            and self.uv_editor.loop_editable(key)
        ]
        if len(entries) < 2:
            return "Select at least two editable mapped polygons to unify."
        texture_names = {
            (ctx[1].texture.name if ctx[1].texture else "").casefold()
            for _key, ctx in entries
        }
        if len(texture_names) > 1:
            return "All selected polygons must share the same texture."
        return ""

    def _sync_3d_vertices_from_unified_uv(self, *_args) -> None:
        """Keep all 3D vertices of the unified polygon group selected and draggable."""
        proxy = getattr(self, "_uv_unified_proxy", None)
        if proxy is None:
            return
        session = getattr(self.viewport, "edit_session", None)
        if session is None or self.viewport.edit_owner != self._selected_owner:
            return
        _proxy_key, weights_by_key, _proxy_uvs = proxy
        target_vertices: set[int] = set()
        for key in weights_by_key:
            ctx = self._uv_contexts.get(key)
            if ctx is None:
                continue
            fam_obj, _block, _bi, _ai, poly_id = ctx
            model = getattr(fam_obj, "skeleton", None)
            if model is None or not (0 <= poly_id < len(model.polygons)):
                continue
            target_vertices.update(model.polygons[poly_id])
        valid = sorted(
            v for v in target_vertices
            if 0 <= v < len(session.model.points)
        )
        if valid and set(session.selection) != set(valid):
            session.set_selection(valid)
            self.viewport.update()

    def _unify_selected_uvs(self) -> None:
        if self._is_current_uv_unified():
            proxy_key, weights_by_key, _proxy_uvs = self._uv_unified_proxy
            self._uv_unified_groups_map().pop(frozenset(weights_by_key.keys()), None)
            self._uv_unified_proxy = None
            self._save_persisted_unified_uv_groups()
            self._update_uv_editor(self._selected_poly)
            self._sync_editor_context()
            self._notify(
                "Separated unified UVs back into individual polygon loops.", 5000)
            return
        reason = self._uv_unify_reason()
        if reason:
            self._notify(f"Unify UVs refused: {reason}", 7000)
            return
        editor_loops = self.uv_editor.loop_uvs()
        current_loops = {}
        points_by_key = {}
        entries = []
        owner = None
        for key, ctx in self._uv_contexts.items():
            fam_obj, block, _block_index, atts_index, poly_id = ctx
            if block is None or (block.class_id or "").lower() != "amesh.class":
                continue
            if not self.uv_editor.loop_editable(key):
                continue
            model = fam_obj.skeleton
            if not (0 <= poly_id < len(model.polygons)):
                continue
            owner = fam_obj.owner_path
            entries.append((key, ctx))
            current_loops[key] = [
                tuple(uv) for uv in (editor_loops.get(key) or block.olpl[atts_index])
            ]
            points_by_key[key] = [model.points[pi] for pi in model.polygons[poly_id]]
        spread_applied = False
        working_loops = current_loops
        if not uv_loops_are_seamless_patch(current_loops):
            try:
                spread_loops = spread_unified_uvs(
                    points_by_key,
                    current_loops,
                    camera_project=lambda pt, active_owner=owner:
                        self.viewport.project_model_point_to_view(
                            pt, owner=active_owner),
                    to_view=self.uv_editor.uv_to_view_space,
                    from_view=self.uv_editor.view_space_to_uv,
                )
            except UVTopologyError as exc:
                self._notify(f"Unify UVs failed: {exc}", 7000)
                return
            before_snapshot = {
                key: list(current_loops[key]) for key in spread_loops
                if spread_loops[key] != current_loops[key]
            }
            if before_snapshot:
                after_snapshot = {
                    key: list(spread_loops[key]) for key in before_snapshot
                }
                if not self._apply_uv_histories(after_snapshot, refresh=False):
                    self._notify("Unify UVs failed; all selected loops were left unchanged.", 7000)
                    return
                live_uvs = {}
                for key, updated in after_snapshot.items():
                    ctx = self._uv_contexts.get(key)
                    if ctx is not None and ctx[1] is not None:
                        fam_obj, _block, block_index, _atts_index, poly_id = ctx
                        live_uvs[(fam_obj.owner_path, int(block_index), int(poly_id))] = updated
                if live_uvs:
                    self.viewport.update_face_uvs(live_uvs)
                self._record_edit_command({
                    "kind": "uv_multi",
                    "before": before_snapshot,
                    "after": after_snapshot,
                    "label": "Unify UVs",
                })
                self._sync_geometry_save_controls()
                self._update_editor_status()
                spread_applied = True
            working_loops = spread_loops
        try:
            proxy_uvs, weights_by_key = build_unified_uv_proxy(working_loops)
        except UVTopologyError as exc:
            self._notify(f"Unify UVs failed: {exc}", 7000)
            return
        group_id = frozenset(weights_by_key.keys())
        proxy_key = ("@UNIFIED", tuple(sorted(weights_by_key.keys(), key=repr)))
        proxy_state = (proxy_key, weights_by_key, list(proxy_uvs))
        self._uv_unified_proxy = proxy_state
        self._uv_unified_groups_map()[group_id] = proxy_state
        self._save_persisted_unified_uv_groups()
        self._selected_polys = {ctx[4] for _k, ctx in entries}
        self.viewport.set_highlight_polys(self._selected_polys)
        primary_poly_id = entries[0][1][4]
        image = self.uv_editor.current_image()
        self.uv_editor.set_loops(
            image,
            [UVLoop(proxy_key, primary_poly_id, proxy_uvs, True)],
            f"Unified {len(entries)} polygon(s) into {len(proxy_uvs)}-vertex UV contour.")
        self.uv_editor.select_all()
        self._sync_3d_vertices_from_unified_uv()
        self._sync_uv_add_vertex_button()
        suffix = " (texture spread continuously; Undo is available)." if spread_applied else "."
        self._notify(
            f"Unified {len(entries)} polygon UVs into a single {len(proxy_uvs)}-vertex contour{suffix}",
            6000)

    def _run_uv_topology_from_handle(self, operation: str, handle) -> None:
        self.uv_editor.select_handle(*handle)
        if operation == "add":
            self._add_uv_vertex()
        else:
            self._delete_uv_vertex()

    def _add_uv_vertex(self) -> None:
        reason = self._uv_add_vertex_reason()
        if reason:
            self._notify(f"Add Vertex refused: {reason}", 8000)
            return
        self._apply_uv_topology_edit("add")

    def _delete_uv_vertex(self) -> None:
        reason = self._uv_delete_vertex_reason()
        if reason:
            self._notify(f"Delete Vertex refused: {reason}", 8000)
            return
        self._apply_uv_topology_edit("delete")

    def _plan_animated_uv_topology(self, operation, handle, target_uv=None):
        key, vertex = handle
        context = self._uv_contexts.get(key)
        if context is None or not self.uv_editor.loop_editable(key):
            raise UVTopologyError("select an editable animated UV handle")
        obj, _, name, group, poly_id = context
        if poly_id is None or self._selected_polys != {poly_id}:
            raise UVTopologyError("select exactly one animated polygon")
        entry = self._animation_for_name(name)
        if entry is None:
            raise UVTopologyError("the animation is unavailable")
        canonical, animation = entry
        matches = [
            (owner, block) for owner in self._family.all_objects()
            for block in owner.base_object.ades
            if block.texture is not None
            and block.texture.kind == "bmpanim"
            and block.texture.name.casefold() == canonical.casefold()
        ]
        if (len(matches) != 1 or matches[0][0] is not obj
                or matches[0][1].ade_poly_id != poly_id):
            raise UVTopologyError("use a dedicated animation before changing this polygon's vertices")
        base_path = self._family.base_path
        if base_path is not None:
            try:
                token = canonical.lower().encode("ascii")
                if any(token in path.read_bytes().lower()
                       for path in base_path.parent.iterdir()
                       if path != base_path and path.is_file()
                       and path.suffix.casefold() == ".base"):
                    raise UVTopologyError("this animation is shared with another BASE model")
            except (OSError, UnicodeError) as exc:
                raise UVTopologyError("could not check whether the animation is shared") from exc
        model = obj.skeleton
        polygon = model.polygons[poly_id]
        plan = None
        try:
            if operation == "add":
                # The engine's POL2 reader stores at most GFX_MAX_VERTEX indices.
                if len(polygon) >= 12:
                    raise UVTopologyError("POL2 supports at most 12 vertices per polygon")
                plan = plan_uv_edge_insertion(
                    model, poly_id, group, polygon, animation.texcoord_groups[group],
                    vertex, target_uv)
                updated = insert_anm_vertex(
                    animation, vertex, len(polygon), group, plan.uv, plan.edge_fraction)
            else:
                updated = delete_anm_vertex(animation, vertex, len(polygon))
        except AnmParseError as exc:
            raise UVTopologyError(str(exc)) from exc
        return canonical, updated, plan

    def _apply_uv_topology_edit(
            self, operation: str, target_uv=None) -> None:
        key, selected = next(iter(self.uv_editor.selected_handles()))
        context = self._uv_contexts[key]
        fam_obj, block, _block_index, atts_index, poly_id = context
        owner = fam_obj.owner_path
        model = fam_obj.skeleton
        label = "Add Vertex" if operation == "add" else "Delete Vertex"
        animated = key[0] == "@VANM"
        try:
            if animated:
                name, updated_animation, plan = self._plan_animated_uv_topology(
                    operation, (key, selected), target_uv)
        except UVTopologyError as exc:
            self._notify(f"{label} refused: {exc}.", 8000)
            return
        before = self._capture_topology_state(owner, name if animated else None)
        if before is None:
            self._notify(
                f"{label} refused: topology snapshot unavailable.", 8000)
            return
        previous_topology_original = self._topology_original.get(owner)
        previous_geom_original = copy.deepcopy(
            self._geom_original.get(owner))
        previous_dirty = self._geom_dirty.get(owner)
        previous_undo = list(self._edit_undo_stack)
        previous_redo = list(self._edit_redo_stack)
        try:
            if not animated and operation == "add":
                plan = plan_uv_vertex_insertion(
                    model, block, poly_id, atts_index, selected,
                    target_uv=target_uv)
            elif not animated:
                plan = plan_uv_vertex_deletion(
                    model, block, poly_id, atts_index, selected)
            self._topology_original.setdefault(owner, copy.deepcopy(before))
            self._remember_geometry_original(owner)
            if animated:
                if name not in self._topology_original[owner]["animations"]:
                    baseline = copy.deepcopy(self._topology_original[owner])
                    baseline["animations"][name] = copy.deepcopy(before["animations"][name])
                    baseline["vanm_uv_original"].update({
                        key: copy.deepcopy(uvs)
                        for key, uvs in before["vanm_uv_original"].items()
                        if key[0] == name
                    })
                    self._topology_original[owner] = baseline
                polygon = model.polygons[poly_id]
                if plan is not None:
                    model.points.append(plan.point)
                    polygon.insert(plan.insert_at, plan.new_point_index)
                    selected_handle = plan.insert_at
                else:
                    polygon.pop(selected)
                    selected_handle = min(selected, len(polygon) - 1)
                self._family.animations[name] = updated_animation
                for tracked_key in list(self._vanm_uv_original):
                    if tracked_key[0] == name:
                        del self._vanm_uv_original[tracked_key]
                selected_vertex = polygon[selected_handle]
            elif operation == "add":
                apply_uv_vertex_insertion(model, block, plan)
                selected_handle = plan.insert_at
                selected_vertex = plan.new_point_index
            else:
                apply_uv_vertex_deletion(model, block, plan)
                selected_handle = min(
                    plan.vertex_index, len(model.polygons[poly_id]) - 1)
                selected_vertex = model.polygons[poly_id][selected_handle]
            self._uv_history_before = None
            self._refresh_object_material_faces(fam_obj)
            self._selected_owner = owner
            self._selected_polys = {poly_id}
            self._selected_poly = poly_id
            self.viewport.refresh_family_materials()
            self._rebuild_workbench(self._family, owner)
            self._refresh_fx_elements()
            self.viewport.set_selected_owner(owner)
            self.viewport.set_selected_polygon(poly_id)
            self.viewport.set_highlight_polys({poly_id})
            if self.edit_toggle_action.isChecked():
                self.viewport.enter_edit_mode_with_vertices(
                    owner, [selected_vertex], pick_polygons=True)
                self.viewport.configure_edit_interaction(
                    selected_only=False, pick_polygons=True)
                session = self.viewport.edit_session
                if session is not None:
                    session._undo.clear()
                    session._redo.clear()
            self._on_geometry_edited(owner)
            after = self._capture_topology_state(owner)
            if after is None:
                raise UVTopologyError(
                    "the committed topology could not be verified")
            self._record_edit_command({
                "kind": "topology",
                "owner": owner,
                "before": before,
                "after": after,
                "label": label,
            })
            self._fill_polygon_inspector(poly_id)
            self.uv_editor.select_handle(key, selected_handle)
            self._sync_edit_action_states()
            if animated and operation == "add":
                message = "Added a vertex to the polygon and every UV phase. Undo is available."
            elif animated:
                message = "Removed the corner from the polygon and every UV phase. Undo is available."
            elif operation == "add":
                message = (
                    f"Added POO2 #{plan.new_point_index} and connected it "
                    f"between winding vertices {plan.edge_start} and "
                    f"{plan.insert_at}. Undo is available.")
            else:
                message = (
                    f"Removed winding/OLPL vertex {plan.vertex_index}; "
                    f"POO2 #{plan.point_index} was retained to preserve shared "
                    "indices. Undo is available.")
            self._notify(message, 8000)
        except Exception as exc:
            try:
                rolled_back = self._restore_topology_state(owner, before)
            except Exception as rollback_exc:
                rolled_back = (
                    self._topology_content(
                        self._capture_topology_state(owner))
                    == self._topology_content(before))
                self._log(
                    f"{label} rollback UI refresh failed after data restore: "
                    f"{rollback_exc}")
            if previous_topology_original is None:
                self._topology_original.pop(owner, None)
            else:
                self._topology_original[owner] = previous_topology_original
            if previous_geom_original is None:
                self._geom_original.pop(owner, None)
            else:
                self._geom_original[owner] = previous_geom_original
            if previous_dirty is None:
                self._geom_dirty.pop(owner, None)
            else:
                self._geom_dirty[owner] = previous_dirty
            self._edit_undo_stack[:] = previous_undo
            self._edit_redo_stack[:] = previous_redo
            self._uv_history_before = None
            try:
                self._refresh_object_material_faces(fam_obj)
                self.viewport.refresh_family_materials()
                self._rebuild_workbench(self._family, owner)
                self._refresh_fx_elements()
                self.viewport.set_selected_owner(owner)
                self.viewport.set_selected_polygon(poly_id)
                self.viewport.set_highlight_polys({poly_id})
                self._fill_polygon_inspector(poly_id)
                self._sync_editor_context()
            except Exception as refresh_exc:
                self._log(
                    f"{label} rollback UI refresh failed: {refresh_exc}")
            self._notify(
                f"{label} failed and "
                f"{'was rolled back' if rolled_back else 'rollback failed'}: "
                f"{exc}.", 8000)
        finally:
            self._sync_uv_add_vertex_button()

    def _update_uv_editor(self, poly_id: int | None) -> None:
        self._uv_timeline = None
        self._uv_phase_links = {}
        self._uv_ctx = None
        self._uv_contexts = {}
        self._uv_unified_proxy = None
        if hasattr(self, "viewport") and hasattr(self.viewport, "set_unified_uv_active"):
            self.viewport.set_unified_uv_active(False)
        if poly_id is None or self._workbench_obj is None \
                or self._mapping_index is None:
            self._uv_timeline_token = None
            self.uv_editor.set_loops(
                None, [],
                "Select a mapped polygon to edit its texture coordinates.")
            self._sync_uv_add_vertex_button()
            return

        element = self._fx_element_for_polygon(poly_id)
        if element is not None:
            self._update_fx_uv_editor(element)
            return
        self._uv_timeline_token = None

        requested = self._resolved_geometry_polys()
        if not requested:
            requested = set(self._selected_polys)
        if not requested:
            requested = {poly_id}
        ordered = [poly_id] + sorted(requested - {poly_id})
        loops = []
        skipped: list[tuple[int, str]] = []
        image = None
        message = ""
        model = self._workbench_obj.skeleton
        for selected_poly in ordered:
            if not (0 <= selected_poly < len(model.polygons)):
                skipped.append((selected_poly, "invalid polygon"))
                continue
            refs = self._mapping_index.refs.get(selected_poly, [])
            if len(refs) != 1:
                skipped.append((
                    selected_poly,
                    "unmapped" if not refs else "duplicate mapping"))
                continue
            ref = refs[0]
            block = ref.block
            texture = block.texture
            if texture is not None and texture.kind == "bmpanim":
                if len(requested) != 1:
                    skipped.append((selected_poly, "animated/VANM"))
                    continue
                frame = self.viewport.current_animation_frame_data(
                    self._workbench_obj.owner_path, ref.block_index)
                animation_group = self.viewport.current_animation_group(
                    self._workbench_obj.owner_path, ref.block_index)
                source_uvs = []
                if frame is not None:
                    source_uvs = list(
                        frame[1][:len(model.polygons[selected_poly])])
                    image = frame[0]
                    message = (
                        f"UV source: VANM current {frame[2]}. Coordinate edits "
                        "are exported as a verified ANM file by Export Asset "
                        "Family.")
                elif ref.atts_index < len(block.olpl):
                    source_uvs = list(block.olpl[ref.atts_index])
                    message = "The current VANM frame group is unavailable."
                if source_uvs:
                    key = (
                        ("@VANM", animation_group[0], animation_group[1])
                        if animation_group is not None else
                        (self._workbench_obj.owner_path,
                         ref.block_index, ref.atts_index))
                    editable = bool(
                        animation_group is not None
                        and self._animation_uv_writable(
                            animation_group[0], animation_group[1]))
                    if editable:
                        self._uv_contexts[key] = (
                            self._workbench_obj, None,
                            animation_group[0], animation_group[1],
                            selected_poly)
                    loops.append(UVLoop(
                        key, selected_poly, source_uvs, editable))
                else:
                    skipped.append((selected_poly, "VANM frame unavailable"))
                continue
            block_class = (block.class_id or "").lower()
            if block_class == "area.class":
                # Sky panels and other area.class faces use the texture OTL2
                # outline directly. It is read-only, but belongs in the UV
                # preview and must use the same lazy texture loader as amesh.
                if ref.atts_index >= len(block.olpl):
                    skipped.append((selected_poly, "missing OTL2 outline"))
                    continue
                uvs = list(block.olpl[ref.atts_index])
                if not uvs or len(uvs) != len(model.polygons[selected_poly]):
                    skipped.append((
                        selected_poly, "POL2/OTL2 count mismatch"))
                    continue
                key = (self._workbench_obj.owner_path,
                       ref.block_index, ref.atts_index)
                loops.append(UVLoop(key, selected_poly, uvs, False))
                if image is None:
                    texture_name = texture.name if texture else ""
                    if texture_name:
                        loaded_name = self._ensure_model_texture_loaded(
                            texture_name, show_error=False)
                        image = self._texture_qimage(
                            loaded_name or texture_name)
                message = "area.class OTL2 preview (read-only)."
                continue
            if block_class != "amesh.class":
                skipped.append((selected_poly, "non-amesh mapping"))
                continue
            if ref.atts_index >= len(block.olpl):
                skipped.append((selected_poly, "missing OLPL"))
                continue
            uvs = list(block.olpl[ref.atts_index])
            if not uvs or len(uvs) != len(model.polygons[selected_poly]):
                skipped.append((selected_poly, "POL2/OLPL count mismatch"))
                continue
            key = (
                self._workbench_obj.owner_path,
                ref.block_index, ref.atts_index)
            context = (
                self._workbench_obj, block, ref.block_index,
                ref.atts_index, selected_poly)
            self._uv_contexts[key] = context
            loops.append(UVLoop(
                key, selected_poly, uvs, self._editing_allowed()))
            if image is None:
                texture_name = (
                    texture.name if texture else "")
                if texture_name:
                    # Archive-only textures are decoded lazily when selected
                    # in the resource list.  Polygon selection reaches the
                    # UV editor directly, so request the same lazy load here
                    # or the 3D viewport can be textured while UV stays on
                    # its checkerboard.
                    loaded_name = self._ensure_model_texture_loaded(
                        texture_name, show_error=False)
                    image = self._texture_qimage(
                        loaded_name or texture_name)

        if loops:
            first_key = next(
                (loop.key for loop in loops
                 if loop.key in self._uv_contexts), None)
            if first_key is not None:
                self._uv_ctx = self._uv_contexts[first_key]
        category_counts = {}
        for _skipped_poly, category in skipped:
            category_counts[category] = category_counts.get(category, 0) + 1
        if len(requested) > 1:
            details = ", ".join(
                f"{count} {category}"
                for category, count in sorted(category_counts.items()))
            message = (
                f"{len(loops)} compatible UV loop(s) shown; "
                f"{len(skipped)} incompatible polygon(s) skipped"
                + (f" ({details})." if details else "."))
            self.statusBar().showMessage(message, 7000)
        elif not loops:
            if skipped and skipped[0][1] == "unmapped":
                message = (
                    "This polygon has no UV mapping (a material "
                    "block must be assigned first).")
            else:
                reason = skipped[0][1] if skipped else "UV data unavailable"
                message = f"This polygon is not editable: {reason}."
        group_id = frozenset(loop.key for loop in loops)
        saved_proxy = (
            self._uv_unified_groups_map().get(group_id)
            if len(loops) >= 2 and all(
                loop.key in self._uv_contexts
                and self._uv_contexts[loop.key][1] is not None
                and (self._uv_contexts[loop.key][1].class_id or "").lower() == "amesh.class"
                for loop in loops)
            else None
        )
        if saved_proxy is not None:
            proxy_key, weights_by_key, proxy_uvs = saved_proxy
            current_map = {loop.key: [tuple(uv) for uv in loop.uvs] for loop in loops}
            if evaluate_unified_uv_proxy(proxy_uvs, weights_by_key) != current_map:
                try:
                    proxy_uvs, weights_by_key = build_unified_uv_proxy(current_map)
                    saved_proxy = (proxy_key, weights_by_key, list(proxy_uvs))
                    self._uv_unified_groups_map()[group_id] = saved_proxy
                except UVTopologyError:
                    self._uv_unified_groups_map().pop(group_id, None)
                    saved_proxy = None
        if saved_proxy is not None:
            proxy_key, weights_by_key, proxy_uvs = saved_proxy
            self._uv_unified_proxy = (proxy_key, weights_by_key, list(proxy_uvs))
            self.uv_editor.set_loops(
                image,
                [UVLoop(proxy_key, poly_id, list(proxy_uvs), self._editing_allowed())],
                f"Unified {len(loops)} polygon(s) into {len(proxy_uvs)}-vertex UV contour.")
            self._sync_3d_vertices_from_unified_uv()
            self._sync_uv_add_vertex_button()
            return
        self._uv_unified_proxy = None
        self.uv_editor.set_loops(image, loops, message)
        self._sync_uv_add_vertex_button()

    def _expand_uv_phase_updates(self, loop_uvs):
        proxy = getattr(self, "_uv_unified_proxy", None)
        if proxy is not None:
            proxy_key, weights_by_key, _proxy_uvs = proxy
            if proxy_key in loop_uvs:
                updated_proxy = [tuple(uv) for uv in loop_uvs[proxy_key]]
                updated_state = (proxy_key, weights_by_key, updated_proxy)
                self._uv_unified_proxy = updated_state
                self._uv_unified_groups_map()[frozenset(weights_by_key.keys())] = updated_state
                return evaluate_unified_uv_proxy(updated_proxy, weights_by_key)
        expanded = dict(loop_uvs)
        for primary, links in getattr(self, "_uv_phase_links", {}).items():
            if primary in expanded:
                for key, indices in links:
                    expanded[key] = [expanded[primary][index] for index in indices]
        return expanded

    def _on_uv_changed(self, loop_uvs: dict) -> None:
        if not self._editing_allowed():
            self._update_uv_editor(self._selected_poly)
            return
        if not self._uv_contexts:
            return
        loop_uvs = self._expand_uv_phase_updates(loop_uvs)
        changed = {}
        before = {}
        for key, uvs in loop_uvs.items():
            if key not in self._uv_contexts:
                continue
            storage = self._uv_storage(key)
            if storage is None:
                return
            current = self._uv_storage_points(storage)
            updated = [tuple(uv) for uv in uvs]
            if current != updated:
                before[key] = current
                changed[key] = updated
        if not changed:
            return
        history_before = copy.deepcopy(self._uv_history_before)
        if self._uv_history_before is None:
            self._uv_history_before = {}
        for key, current in before.items():
            self._uv_history_before.setdefault(key, current)
        if not self._apply_uv_histories(changed, refresh=False):
            self._uv_history_before = history_before
            self._notify(
                "UV edit failed; all selected loops were left unchanged.",
                7000)
            self._update_uv_editor(self._selected_poly)
            return
        live_uvs = {}
        for key, updated in changed.items():
            ctx = self._uv_contexts.get(key)
            if ctx is not None and ctx[1] is not None:
                fam_obj, _block, block_index, _atts_index, poly_id = ctx
                live_uvs[(fam_obj.owner_path, int(block_index), int(poly_id))] = updated
        if live_uvs:
            self.viewport.update_face_uvs(live_uvs)
        self._sync_geometry_save_controls()
        self._update_editor_status()
        self._sync_uv_add_vertex_button()

    def _on_uv_edit_finished(self) -> None:
        if not self._editing_allowed():
            return
        if not self._uv_contexts or self._family is None:
            return
        history = self._uv_history_before or {}
        self._uv_history_before = None
        before_snapshot = {}
        after_snapshot = {}
        for key, before in history.items():
            storage = self._uv_storage(key)
            if storage is None:
                continue
            after = self._uv_storage_points(storage)
            if list(before) != after:
                before_snapshot[key] = list(before)
                after_snapshot[key] = after
        if before_snapshot:
            self._record_edit_command({
                "kind": "uv_multi",
                "before": before_snapshot,
                "after": after_snapshot,
                "label": (
                    "UV multi-loop edit"
                    if len(before_snapshot) > 1 else "UV edit"),
            })
        poly_id = self._uv_ctx[4] if self._uv_ctx else self._selected_poly
        self.viewport.refresh_family_materials()
        self.viewport.set_selected_polygon(poly_id)
        self._sync_animation_controls()
        self._sync_editor_context()
        if self._is_current_uv_unified():
            self.viewport.set_highlight_polys(self._selected_polys)
            self._sync_3d_vertices_from_unified_uv()
            self._save_persisted_unified_uv_groups()
        self._sync_uv_add_vertex_button()

    def _restore_uv(self, key: tuple[str, int, int],
                    uvs: list[tuple[int, int]]) -> None:
        storage = self._uv_storage(key)
        if storage is None:
            return
        updated = [tuple(uv) for uv in uvs]
        kind, fam_obj_or_name, container, atts_index = storage
        if kind == "vanm":
            container.texcoord_groups[atts_index] = updated
            return
        fam_obj = fam_obj_or_name
        block = container
        block_index = int(key[1])
        block.olpl[atts_index] = updated
        entry = block.atts[atts_index] if atts_index < len(block.atts) else None
        if block_index < len(fam_obj.materials) and entry is not None:
            group = fam_obj.materials[block_index]
            for index, (pid, _old_uvs, shade) in enumerate(group.faces):
                if pid == entry.poly_id:
                    group.faces[index] = (pid, updated, shade)
                    break

    def _refresh_selected_uvs(self) -> None:
        if self._selected_emitter() is not None:
            self._show_emitter_stage()
        else:
            self._update_uv_editor(self._selected_poly)

    def _revert_selected_uv(self) -> None:
        reason = self._uv_revert_reason()
        if reason:
            self._notify(f"UV revert refused: {reason}", 6000)
            return
        selected = self.uv_editor.selected_handles()
        targets = {}
        before = {}
        reverted_count = 0
        for key, index in selected:
            if isinstance(key, tuple) and key and key[0] == "@UNIFIED":
                proxy = getattr(self, "_uv_unified_proxy", None)
                if proxy is None or proxy[0] != key:
                    continue
                for orig_key in proxy[1]:
                    tracker, tracked_key = self._uv_original_tracker(orig_key)
                    original = tracker.get(tracked_key)
                    storage = self._uv_storage(orig_key)
                    if original is None or storage is None:
                        continue
                    current = self._uv_storage_points(storage)
                    if current != list(original):
                        before.setdefault(orig_key, current)
                        targets[orig_key] = [tuple(uv) for uv in original]
                        reverted_count += 1
                continue
            tracker, tracked_key = self._uv_original_tracker(key)
            original = tracker.get(tracked_key)
            storage = self._uv_storage(key)
            if original is None or storage is None:
                continue
            current = self._uv_storage_points(storage)
            if not (index < len(original) and index < len(current)) \
                    or current[index] == tuple(original[index]):
                continue
            before.setdefault(key, current)
            target = targets.setdefault(key, list(current))
            target[index] = tuple(original[index])
            reverted_count += 1
        targets = self._expand_uv_phase_updates(targets)
        for key in targets:
            if key not in before:
                storage = self._uv_storage(key)
                if storage is not None:
                    before[key] = self._uv_storage_points(storage)
        if not targets or not self._apply_uv_histories(targets):
            self._notify(
                "UV revert failed; all selected loops were left unchanged.",
                7000)
            return
        self._record_edit_command({
            "kind": "uv_multi",
            "before": before,
            "after": targets,
            "label": "UV revert",
        })
        self._refresh_selected_uvs()
        self.uv_editor.select_handles(selected)
        self._sync_geometry_save_controls()
        self._update_editor_status()
        self._sync_uv_add_vertex_button()
        self.statusBar().showMessage(
            f"Reverted {reverted_count} selected UV handle(s).", 4000)

    def _reset_all_uvs(self) -> None:
        if not self._require_editing("Reset All UVs"):
            return
        owner = self._selected_owner
        targets = {
            key: list(original)
            for key, original in self._uv_original.items()
            if key[0] == owner and self._uv_storage(key) is not None
        }
        targets.update({
            ("@VANM", name, group_index): list(original)
            for (name, group_index), original
            in self._vanm_uv_original.items()
            if (name, group_index) in self._owner_vanm_uv_keys(owner)
            and self._uv_storage(
                ("@VANM", name, group_index)) is not None
        })
        if not targets:
            return
        before = {}
        poly_ids = set()
        for key in targets:
            storage = self._uv_storage(key)
            before[key] = self._uv_storage_points(storage)
            if storage[0] == "olpl":
                _kind, _fam_obj, block, atts_index = storage
                if atts_index < len(block.atts):
                    poly_ids.add(block.atts[atts_index].poly_id)
        if len(targets) > 1 or len(poly_ids) > 1:
            answer = QMessageBox.warning(
                self, "Reset all UVs?",
                f"Restore {len(targets)} changed UV loops across "
                f"{len(poly_ids)} polygon(s)?",
                QMessageBox.StandardButton.Yes
                | QMessageBox.StandardButton.No,
                QMessageBox.StandardButton.No)
            if answer != QMessageBox.StandardButton.Yes:
                return
        if not self._apply_uv_histories(targets):
            self._notify(
                "Reset All UVs failed; all loops were left unchanged.", 7000)
            return
        self._uv_unified_groups_map().clear()
        self._uv_unified_proxy = None
        self._save_persisted_unified_uv_groups()
        self._record_edit_command({
            "kind": "uv_multi",
            "before": before,
            "after": targets,
            "label": "reset all UVs",
        })
        self._refresh_selected_uvs()
        self._sync_geometry_save_controls()
        self._update_editor_status()
        self._sync_uv_add_vertex_button()
        self._notify(
            f"Reset {len(targets)} UV loop(s) to their loaded positions.",
            5000)

    def _reset_model(self) -> None:
        if not self._require_editing("Reset Model"):
            return
        owner = self._selected_owner
        has_geometry = owner in self._geom_dirty
        has_texture = any(key[0] == owner for key in self._texture_original)
        has_uv = (
            any(key[0] == owner for key in self._uv_original)
            or bool(self._owner_vanm_uv_keys(owner)))
        if owner is None or not (has_geometry or has_texture or has_uv):
            return
        answer = QMessageBox.warning(
            self, "Reset model?",
            "Reset restores the selected model to its original state and "
            "discards its current vertex edits and texture previews. Continue?",
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
            QMessageBox.StandardButton.No,
        )
        if answer != QMessageBox.StandardButton.Yes:
            return
        fam_obj = self._owner_to_obj.get(owner)
        model = getattr(fam_obj, "skeleton", None)
        texture_keys = [key for key in self._texture_original
                        if key[0] == owner]
        uv_keys = [key for key in self._uv_original if key[0] == owner]
        topology_original = self._topology_original.get(owner)
        topology_animations = (topology_original or {}).get("animations", {})
        vanm_uv_keys = [
            key for key in self._owner_vanm_uv_keys(owner)
            if key[0] not in topology_animations
        ]
        before_state = {
            "topology": self._capture_topology_state(owner)
            if owner in self._topology_original else None,
            "geometry": (
                list(model.points)
                if model is not None and owner not in self._topology_original
                else None),
            "textures": {
                key: getattr(
                    self._owner_to_obj[key[0]].base_object.ades[key[1]],
                    key[2]).name
                for key in texture_keys
            },
            "uvs": {
                key: list(self._owner_to_obj[key[0]].base_object
                          .ades[key[1]].olpl[key[2]])
                for key in uv_keys
            },
            "vanm_uvs": {
                key: self._uv_storage_points(
                    self._uv_storage(("@VANM", key[0], key[1])))
                for key in vanm_uv_keys
            },
        }
        resume_edit = self.edit_toggle_action.isChecked()
        if self.viewport.is_edit_mode:
            self.viewport.exit_edit_mode()
        original = self._geom_original.get(owner)
        if topology_original is not None:
            self._restore_topology_state(owner, topology_original)
        elif model is not None and original is not None:
            model.points[:] = list(original)
        texture_restore = {
            key: original
            for key, original in self._texture_original.items()
            if key[0] == owner
        }
        if texture_restore:
            self._apply_texture_history(texture_restore)
        for key, uvs in list(self._uv_original.items()):
            if key[0] != owner:
                continue
            self._restore_uv(key, uvs)
            del self._uv_original[key]
        for key in self._owner_vanm_uv_keys(owner):
            self._restore_uv(
                ("@VANM", key[0], key[1]),
                self._vanm_uv_original[key])
            del self._vanm_uv_original[key]
        after_state = {
            "topology": self._capture_topology_state(owner)
            if topology_original is not None else None,
            "geometry": (
                list(model.points)
                if model is not None and topology_original is None
                else None),
            "textures": {
                key: getattr(
                    self._owner_to_obj[key[0]].base_object.ades[key[1]],
                    key[2]).name
                for key in texture_keys
            },
            "uvs": {
                key: list(self._owner_to_obj[key[0]].base_object
                          .ades[key[1]].olpl[key[2]])
                for key in uv_keys
            },
            "vanm_uvs": {
                key: self._uv_storage_points(
                    self._uv_storage(("@VANM", key[0], key[1])))
                for key in vanm_uv_keys
            },
        }
        self._geom_dirty.pop(owner, None)
        if not texture_restore:
            self.viewport.refresh_family_materials()
        self._fill_polygon_inspector(self._selected_poly)
        self._sync_geometry_save_controls()
        self._update_editor_status()
        if resume_edit:
            self.edit_toggle_action.setChecked(True)
        self._sync_editor_context()
        self._record_edit_command({
            "kind": "model_state", "owner": owner,
            "before": before_state, "after": after_state,
            "label": "model reset",
            "origin_delta": tuple(-value for value in
                                  self._pending_origin_deltas.get(owner, (0.0, 0.0, 0.0))),
        })
        self.statusBar().showMessage("Model reset to its original state.", 5000)
