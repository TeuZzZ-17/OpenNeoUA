"""AssemblyWindow mixin: BASet extraction and conversion (capability merge), session texture
overrides, object selection (Large Family Mode) and completeness checks."""

from __future__ import annotations

from pathlib import Path

from PySide6.QtCore import Qt
from PySide6.QtWidgets import (
    QApplication,
    QCheckBox,
    QDialog,
    QDialogButtonBox,
    QFileDialog,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QMessageBox,
    QPushButton,
    QVBoxLayout,
)

from studio.assets.mapping import export_base_object_bytes, MappingEditError
from studio.assets.visproto import (
    normalize_base_name,
)
from studio.ui.widgets import (
    qimage_from_ilbm as _qimage_from_ilbm,
)
from studio.workbench.common import (
    _BAS_KIND_ROLE,
    _BAS_NAME_ROLE,
)
from studio.workbench.window_snapshot import _SnapshotMixin
from studio.workbench.window_dependencies import _DependenciesMixin


class _ExtractionMixin(_SnapshotMixin, _DependenciesMixin):
    """Part of AssemblyWindow; `self` is always the AssemblyWindow."""

    # -- extraction / conversion (BASet capability merge) -------------------------

    def _selected_setbas_items(self) -> list:
        """Rows currently targeted by a SET.BAS panel button or context menu."""

        context_item = self._setbas_context_item
        items = self.setbas_tree.selectedItems()
        if context_item is not None and not context_item.isSelected():
            items = [context_item]
        if not items and self.setbas_tree.currentItem() is not None:
            items = [self.setbas_tree.currentItem()]
        return items

    def _setbas_selected_resources(self) -> list:
        """Raw EMRS resources among the selected rows (BASE rows excluded:
        they have no single EMRS index of their own, see
        ``_selected_setbas_base_names``)."""

        if self._setbas is None:
            return []
        resources = []
        seen: set[int] = set()
        for item in self._selected_setbas_items():
            index = item.data(0, Qt.ItemDataRole.UserRole)
            if index is None or index in seen:
                continue
            seen.add(index)
            resources.append(self._setbas.resources[index])
        return resources

    def _selected_setbas_base_names(self) -> list[str]:
        """Distinct BASE names among the selected rows, in selection order."""

        names: list[str] = []
        seen: set[str] = set()
        for item in self._selected_setbas_items():
            if item.data(0, _BAS_KIND_ROLE) != "base":
                continue
            name = str(
                item.data(0, _BAS_NAME_ROLE) or item.text(0) or "").strip()
            key = normalize_base_name(name)
            if not name or key in seen:
                continue
            seen.add(key)
            names.append(name)
        return names

    def _extract_setbas_base_bytes(self, base_name: str) -> bytes:
        """Raw standalone bytes of one embedded BASE object, no dependencies.

        Reuses the same resolver and ``export_base_object_bytes`` already
        proven by the BASE Dependencies "Save As" flow.
        """

        family, target, _source_offset = self._resolve_setbas_base(base_name)
        tree = getattr(getattr(family, "base_asset", None), "tree", None) \
            if family is not None else None
        if target is None or tree is None:
            raise MappingEditError(
                f"{base_name}: its embedded BASE object could not be resolved")
        return export_base_object_bytes(tree.data, target.base_object)

    @staticmethod
    def _available_output_path(path: Path,
                               reserved: set[str] | None = None) -> Path:
        """Avoid overwriting files or colliding within one pending batch."""

        reserved = reserved or set()

        def unavailable(candidate: Path) -> bool:
            return (candidate.exists()
                    or str(candidate).casefold() in reserved)

        if not unavailable(path):
            return path
        for index in range(1, 10000):
            candidate = path.with_name(
                f"{path.stem}__dup{index:03d}{path.suffix}")
            if not unavailable(candidate):
                return candidate
        raise OSError(f"Could not find a free output name for {path.name}")

    def _extract_one_setbas_resource(self, resource, target: Path) -> str:
        """Extract one resource; embedded textures become usable ILBM."""

        class_id = resource.class_id.lower()
        if class_id == "ilbm.class":
            from studio.formats.setbas import decode_texture
            from studio.formats.images import write_image_as_ilbm

            image = decode_texture(self._setbas, resource)
            palette = image.palette
            palette_source = "embedded CMAP" if palette is not None else ""
            if palette is None:
                palette, palette_source = self._setbas_palette()
            result = write_image_as_ilbm(
                image, target, palette, source=resource.resource_name,
                warning=(f"palette from {palette_source}"
                         if palette_source else ""),
            )
            return (f"converted embedded VBMP to ILBM: "
                    f"{resource.resource_name} -> {result.output}")

        from studio.assets.setbas_export import extract_resource
        extract_resource(self._setbas, resource, target)
        return f"extracted {resource.resource_name} -> {target}"

    def _extract_setbas_selected(self) -> None:
        # Extracts only the raw file(s) of the selected row(s), BASE entries
        # included; it never gathers the rest of a model's resources (that is
        # "Export Model").
        resources = self._setbas_selected_resources()
        base_names = self._selected_setbas_base_names()
        total = len(resources) + len(base_names)
        if total == 0:
            QMessageBox.information(
                self, "No resource selected",
                "Select one or more embedded resources, or a BASE entry, "
                "in the SET.BAS tree first. Ctrl and Shift selection are "
                "supported.")
            return

        from studio.assets.setbas_export import flattened_resource_name

        # "resources" dump as-is via _extract_one_setbas_resource; a BASE
        # name has no raw EMRS resource of its own, so it is resolved and
        # written as a standalone .BASE instead (see
        # _extract_setbas_base_bytes).
        if total == 1:
            if resources:
                resource = resources[0]
                name = flattened_resource_name(resource.resource_name)
                if resource.class_id.lower() == "ilbm.class":
                    name = Path(name).with_suffix(".ILBM").name
                    caption = (f"Extract and convert {resource.resource_name} "
                               "to ILBM")
                    file_filter = "ILBM texture (*.ILBM *.ilbm);;All files (*)"
                else:
                    caption = f"Extract {resource.resource_name}"
                    file_filter = "All files (*)"
                suggested = Path(self._last_directory) / name
                path, _ = QFileDialog.getSaveFileName(
                    self, caption, str(suggested), file_filter)
                if not path:
                    return
                try:
                    note = self._extract_one_setbas_resource(
                        resource, Path(path))
                except Exception as exc:
                    QMessageBox.critical(
                        self, "Extraction failed", str(exc))
                    return
                self._log(note)
            else:
                base_name = base_names[0]
                suggested = Path(self._last_directory) / Path(base_name).name
                if suggested.suffix.casefold() != ".base":
                    suggested = suggested.with_suffix(".BASE")
                path, _ = QFileDialog.getSaveFileName(
                    self, f"Extract {base_name}", str(suggested),
                    "BASE model (*.BASE *.base);;All files (*)")
                if not path:
                    return
                try:
                    Path(path).write_bytes(
                        self._extract_setbas_base_bytes(base_name))
                except (MappingEditError, OSError) as exc:
                    QMessageBox.critical(
                        self, "Extraction failed", str(exc))
                    return
                self._log(f"extracted {base_name} -> {path}")
            output_folder = Path(path).parent
            self._last_directory = output_folder
            self._remember_output_folder(output_folder)
            self.statusBar().showMessage(
                f"Extracted 1 resource -> {path}", 8000)
            return

        out_dir = QFileDialog.getExistingDirectory(
            self, f"Output folder for {total} resource(s)",
            str(self._last_directory))
        if not out_dir:
            return
        root = Path(out_dir)
        reserved: set[str] = set()
        converted = 0
        raw = 0
        errors: list[str] = []
        for resource in resources:
            name = flattened_resource_name(resource.resource_name)
            if resource.class_id.lower() == "ilbm.class":
                name = Path(name).with_suffix(".ILBM").name
            candidate = self._available_output_path(root / name, reserved)
            reserved.add(str(candidate).casefold())
            try:
                note = self._extract_one_setbas_resource(resource, candidate)
            except Exception as exc:
                errors.append(f"{resource.resource_name}: {exc}")
                self._log(f"extract FAILED: {resource.resource_name}: {exc}")
                continue
            if resource.class_id.lower() == "ilbm.class":
                converted += 1
            else:
                raw += 1
            self._log(note)
        for base_name in base_names:
            name = Path(base_name).name
            if Path(name).suffix.casefold() != ".base":
                name = Path(name).with_suffix(".BASE").name
            candidate = self._available_output_path(root / name, reserved)
            reserved.add(str(candidate).casefold())
            try:
                candidate.write_bytes(
                    self._extract_setbas_base_bytes(base_name))
            except (MappingEditError, OSError) as exc:
                errors.append(f"{base_name}: {exc}")
                self._log(f"extract FAILED: {base_name}: {exc}")
                continue
            raw += 1
            self._log(f"extracted {base_name} -> {candidate}")

        self._last_directory = root
        self._remember_output_folder(root)
        message = (f"Selected extraction complete: {raw} raw resource(s), "
                   f"{converted} texture(s) converted to ILBM")
        if errors:
            message += f", {len(errors)} error(s)"
            QMessageBox.warning(
                self, "Extraction completed with errors",
                message + "\n\n" + "\n".join(errors[:12]))
        else:
            self.statusBar().showMessage(message, 10000)

    def _extract_setbas_archive(self) -> None:
        if self._setbas is None:
            return
        from PySide6.QtWidgets import QDialog, QDialogButtonBox

        dialog = QDialog(self)
        dialog.setWindowTitle("Extract SET.BAS archive")
        layout = QVBoxLayout(dialog)
        info = QLabel(
            f"Archive: {self._setbas.path}\n"
            f"{len(self._setbas.resources)} EMRS resources. Extraction is "
            "read-only for the archive;\nfiles go into raw/VBMP, raw/SKLT, "
            "raw/ANM plus manifest.json. Textures can also be converted "
            "automatically into textures_ilbm/ and textures_png/.")
        info.setWordWrap(True)
        layout.addWidget(info)
        all_check = QCheckBox("All classes (unchecked: textures only)")
        all_check.setChecked(True)
        ilbm_check = QCheckBox(
            "Convert embedded VBMP textures to usable ILBM "
            "(textures_ilbm/)")
        ilbm_check.setChecked(True)
        png_check = QCheckBox(
            "Also convert textures to indexed PNG (textures_png/)")
        png_check.setChecked(True)
        kids_check = QCheckBox(
            "Export raw BASE/KIDS chunks (slow, developer mode)")
        csv_check = QCheckBox("Write manifest.csv next to manifest.json")
        for check in (all_check, ilbm_check, png_check, kids_check,
                      csv_check):
            layout.addWidget(check)
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Ok
                                   | QDialogButtonBox.StandardButton.Cancel)
        buttons.accepted.connect(dialog.accept)
        buttons.rejected.connect(dialog.reject)
        layout.addWidget(buttons)
        if dialog.exec() != QDialog.DialogCode.Accepted:
            return

        out_dir = QFileDialog.getExistingDirectory(
            self, "Output folder for the extraction",
            str(self._last_directory))
        if not out_dir:
            return
        from studio.assets.setbas_export import extract_archive
        self._notify("Extracting archive", 0)
        try:
            summary = extract_archive(
                self._setbas, out_dir,
                all_classes=all_check.isChecked(),
                convert_ilbm=ilbm_check.isChecked(),
                convert_png=png_check.isChecked(),
                export_base_kids=kids_check.isChecked(),
                manifest_csv="manifest.csv" if csv_check.isChecked() else "",
                log=self._log,
            )
        except Exception as exc:
            QMessageBox.critical(self, "Extraction failed",
                                 f"The archive was not modified.\n\n{exc}")
            return
        self._last_directory = Path(out_dir)
        self._remember_output_folder(out_dir)
        message = (f"{summary['extracted']}/{summary['total']} resources "
                   f"extracted, {summary['duplicates']} duplicate name(s), "
                   f"{summary['errors']} error(s)")
        if ilbm_check.isChecked():
            message += (f"; ILBM: {summary['ilbm_converted']} converted, "
                        f"{summary['ilbm_errors']} error(s)")
        if png_check.isChecked():
            message += (f"; PNG: {summary['png_converted']} converted, "
                        f"{summary['png_errors']} error(s)")
        self._log(f"SET.BAS extraction: {message}")
        self._notify(f"{message} | Output: {out_dir}", 15000)

    def _export_runtime_loose_set(self) -> None:
        if self._setbas is None:
            QMessageBox.information(
                self, "No SET.BAS loaded",
                "Open a SET.BAS provider before exporting Runtime Loose data.")
            return
        from studio.assets.setbas_export import SetBasExportError, export_runtime_loose, infer_runtime_loose_root, resolve_runtime_loose_root

        suggested = infer_runtime_loose_root(self._setbas.path)
        initial_target = (suggested.parent if suggested is not None
                          else self._last_directory)
        dialog = QDialog(self)
        dialog.setWindowTitle("Export Runtime Loose SET")
        dialog.setMinimumWidth(680)
        layout = QVBoxLayout(dialog)

        target_hint = QLabel(
            "Select the destination SetN folder. Loose/ is created "
            "automatically.")
        target_hint.setWordWrap(True)
        layout.addWidget(target_hint)

        target_row = QHBoxLayout()
        target_edit = QLineEdit(str(initial_target))
        target_edit.setPlaceholderText("Data/SetN or Data/Sets/SetN")
        target_edit.setMinimumWidth(500)
        browse_button = QPushButton("Browse")
        browse_button.setMinimumWidth(100)

        def browse_target() -> None:
            selected = QFileDialog.getExistingDirectory(
                self, "Select the target Data/SetN folder",
                target_edit.text() or str(self._last_directory))
            if selected:
                target_edit.setText(selected)

        browse_button.clicked.connect(browse_target)
        target_row.addWidget(target_edit, 1)
        target_row.addWidget(browse_button)
        layout.addLayout(target_row)

        buttons = QDialogButtonBox(
            QDialogButtonBox.StandardButton.Ok
            | QDialogButtonBox.StandardButton.Cancel)
        buttons.accepted.connect(dialog.accept)
        buttons.rejected.connect(dialog.reject)
        layout.addWidget(buttons)
        if dialog.exec() != QDialog.DialogCode.Accepted:
            return

        try:
            loose_root, _set_id = resolve_runtime_loose_root(
                target_edit.text().strip())
            self._notify("Exporting Runtime Loose SET", 0)
            QApplication.processEvents()
            summary = export_runtime_loose(
                self._setbas, loose_root,
                dry_run=False,
                overwrite=False,
                log=self._log)
        except (SetBasExportError, OSError, ValueError) as exc:
            QMessageBox.critical(
                self, "Runtime Loose export failed",
                f"SET.BAS was not modified.\n\n{exc}")
            return

        validation = summary["validation"]
        message = (
            f"Export: {summary['exported']} exported, "
            f"{summary['already_current']} already current, "
            f"{summary['planned']} planned, {summary['skipped']} left to "
            f"fallback, {summary['errors']} error(s). Layout validation: "
            f"{'PASS' if validation['valid'] else 'FAIL'} "
            f"({validation['checked']} checked).")
        self._last_directory = loose_root
        self._remember_output_folder(loose_root)
        issue_text = ""
        if validation["issues"]:
            issue_text = "\n\n" + "\n".join(validation["issues"][:12])
        self._log(f"Runtime Loose SET: {message}")
        self._notify(f"{message} | Target: {loose_root}", 18000)
        if summary["errors"] or not validation["valid"]:
            QMessageBox.warning(
                self, "Runtime Loose export needs attention",
                f"{message}\n\nTarget: {loose_root}{issue_text}")

    def _preview_family_texture(self, name: str) -> None:
        if self._family is None:
            return
        loaded_name = self._ensure_model_texture_loaded(name)
        image = (self._family.textures.get(loaded_name)
                 if loaded_name is not None else None)
        if image is None or not image.has_body:
            self.statusBar().showMessage("The selected texture is not decoded.")
            return
        qimage = _qimage_from_ilbm(
            image, self._family.external_palette if image.palette is None
            else None)
        if qimage is None or qimage.isNull():
            QMessageBox.warning(self, "Preview failed",
                                f"{name} decoded to an empty image.")
            return
        self._show_image_preview(
            f"Texture preview - {name}",
            f"{name}  |  {image.width} x {image.height}  |  {image.kind}",
            qimage)

    def _export_family_textures_png(self, names: list[str]) -> None:
        if self._family is None:
            self.statusBar().showMessage("Load an asset family first.")
            return
        valid = []
        for name in names:
            loaded_name = self._ensure_model_texture_loaded(name)
            image = (self._family.textures.get(loaded_name)
                     if loaded_name is not None else None)
            valid.append((name, image))
        valid = [(name, image) for name, image in valid
                 if image is not None and image.has_body]
        if not valid:
            self.statusBar().showMessage(
                "Select one or more decoded textures first.")
            return
        from studio.formats.images import TextureConvertError, ilbm_image_to_png

        targets: list[tuple[str, object, Path]] = []
        if len(valid) == 1:
            name, image = valid[0]
            safe = Path(name.replace("\\", "/")).name
            suggested = (Path(self._last_directory)
                         / (Path(safe).stem + ".png"))
            path, _ = QFileDialog.getSaveFileName(
                self, f"Export {name} as indexed PNG", str(suggested),
                "PNG image (*.png)")
            if not path:
                return
            targets.append((name, image, Path(path)))
        else:
            directory = QFileDialog.getExistingDirectory(
                self, f"Output folder for {len(valid)} PNG textures",
                str(self._last_directory))
            if not directory:
                return
            root = Path(directory)
            reserved: set[str] = set()
            for name, image in valid:
                safe = Path(name.replace("\\", "/")).stem + ".png"
                target = self._available_output_path(root / safe, reserved)
                reserved.add(str(target).casefold())
                targets.append((name, image, target))

        errors = []
        written = 0
        for name, image, target in targets:
            try:
                ilbm_image_to_png(
                    image, target,
                    self._family.external_palette
                    if image.palette is None else None)
            except (TextureConvertError, OSError) as exc:
                errors.append(f"{name}: {exc}")
                continue
            written += 1
            self._log(f"texture exported: {name} -> {target}")
        if not written:
            QMessageBox.critical(self, "Export failed",
                                 "\n".join(errors[:12]))
            return
        output_folder = targets[0][2].parent
        self._last_directory = output_folder
        self._remember_output_folder(output_folder)
        message = f"{written} PNG texture(s) written to {output_folder}"
        if errors:
            QMessageBox.warning(
                self, "Export completed with errors",
                message + "\n\n" + "\n".join(errors[:12]))
        self.statusBar().showMessage(message, 8000)

    def _export_family_textures_ilbm(self, names: list[str]) -> None:
        if self._family is None:
            self.statusBar().showMessage("Load an asset family first.")
            return
        valid = []
        for name in names:
            loaded_name = self._ensure_model_texture_loaded(name)
            image = (self._family.textures.get(loaded_name)
                     if loaded_name is not None else None)
            valid.append((name, image))
        valid = [(name, image) for name, image in valid
                 if image is not None and image.has_body]
        if not valid:
            self.statusBar().showMessage(
                "Select one or more decoded textures first.")
            return
        from studio.formats.images import TextureConvertError, write_image_as_ilbm

        targets: list[tuple[str, object, Path]] = []
        if len(valid) == 1:
            name, image = valid[0]
            safe = Path(name.replace("\\", "/")).name
            suggested = (Path(self._last_directory)
                         / (Path(safe).stem + ".ILBM"))
            path, _ = QFileDialog.getSaveFileName(
                self, f"Export {name} as standalone ILBM", str(suggested),
                "ILBM texture (*.ILBM *.ilbm)")
            if not path:
                return
            targets.append((name, image, Path(path)))
        else:
            directory = QFileDialog.getExistingDirectory(
                self, f"Output folder for {len(valid)} ILBM textures",
                str(self._last_directory))
            if not directory:
                return
            root = Path(directory)
            reserved: set[str] = set()
            for name, image in valid:
                safe = Path(name.replace("\\", "/")).stem + ".ILBM"
                target = self._available_output_path(root / safe, reserved)
                reserved.add(str(target).casefold())
                targets.append((name, image, target))

        errors = []
        written = 0
        for name, image, target in targets:
            try:
                write_image_as_ilbm(
                    image, target,
                    self._family.external_palette
                    if image.palette is None else None,
                    source=name)
            except (TextureConvertError, OSError) as exc:
                errors.append(f"{name}: {exc}")
                continue
            written += 1
            self._log(f"texture exported: {name} -> {target}")
        if not written:
            QMessageBox.critical(self, "Export failed",
                                 "\n".join(errors[:12]))
            return
        output_folder = targets[0][2].parent
        self._last_directory = output_folder
        self._remember_output_folder(output_folder)
        message = f"{written} ILBM texture(s) written to {output_folder}"
        if errors:
            QMessageBox.warning(
                self, "Export completed with errors",
                message + "\n\n" + "\n".join(errors[:12]))
        self.statusBar().showMessage(message, 8000)

    def _export_texture_png(self) -> None:
        names = self._selected_texture_names()
        if not names:
            item = self.texture_list.currentItem()
            name = item.data(Qt.ItemDataRole.UserRole) if item else None
            names = [name] if name else []
        self._export_family_textures_png(names)

    def _convert_ilbm_to_png_dialog(self) -> None:
        files, _ = QFileDialog.getOpenFileNames(
            self, "Convert ILBM/VBMP textures to PNG",
            str(self._last_directory),
            "ILBM/VBMP (*.ilbm *.ilb *.iff *.lbm *.vbmp);;All files (*)")
        if not files:
            return
        out_dir = QFileDialog.getExistingDirectory(
            self, "Output folder for the PNG files",
            str(Path(files[0]).parent))
        if not out_dir:
            return
        from studio.formats.images import TextureConvertError, convert_to_png
        converted = 0
        failed = 0
        for source in files:
            try:
                result = convert_to_png(
                    source, Path(out_dir) / (Path(source).stem + ".png"))
            except (TextureConvertError, OSError) as exc:
                failed += 1
                self._log(f"to-png FAILED: {source}: {exc}")
                continue
            converted += 1
            note = f" [{result.warning}]" if result.warning else ""
            self._log(f"to-png: {source} -> {result.output}{note}")
        self._last_directory = Path(out_dir)
        self._remember_output_folder(out_dir)
        self.statusBar().showMessage(
            f"PNG conversion: {converted} ok, {failed} failed (see Log)",
            8000)

    def _convert_vbmp_to_ilbm_dialog(self) -> None:
        files, _ = QFileDialog.getOpenFileNames(
            self, "Convert VBMP textures to standalone ILBM",
            str(self._last_directory),
            "VBMP textures (*.vbmp *.ilbm *.ilb *.iff *.lbm);;All files (*)")
        if not files:
            return
        out_dir = QFileDialog.getExistingDirectory(
            self, "Output folder for standalone ILBM textures",
            str(Path(files[0]).parent))
        if not out_dir:
            return
        from studio.formats.images import TextureConvertError, convert_vbmp_to_ilbm

        converted = 0
        failed = 0
        for source in files:
            target = Path(out_dir) / (Path(source).stem + ".ILBM")
            target = self._available_output_path(target)
            try:
                result = convert_vbmp_to_ilbm(source, target)
            except (TextureConvertError, OSError) as exc:
                failed += 1
                self._log(f"vbmp-to-ilbm FAILED: {source}: {exc}")
                continue
            converted += 1
            note = f" [{result.warning}]" if result.warning else ""
            self._log(f"vbmp-to-ilbm: {source} -> {result.output}{note}")
        self._last_directory = Path(out_dir)
        self._remember_output_folder(out_dir)
        self.statusBar().showMessage(
            f"VBMP to ILBM: {converted} ok, {failed} failed (see Log)",
            10000)

    def _convert_png_to_ilbm_dialog(self) -> None:
        png_files, _ = QFileDialog.getOpenFileNames(
            self, "Select edited PNG textures", str(self._last_directory),
            "PNG images (*.png *.PNG);;All files (*)")
        if not png_files:
            return

        template_dir = QFileDialog.getExistingDirectory(
            self, "Select the folder containing matching original ILBM "
            "templates", str(Path(png_files[0]).parent))
        if not template_dir:
            return
        template_root = Path(template_dir)
        suffixes = {".ilbm", ".ilb", ".iff", ".lbm"}
        templates = {
            path.stem.lower(): path
            for path in sorted(template_root.rglob("*"))
            if path.is_file() and path.suffix.lower() in suffixes
        }
        if not templates:
            QMessageBox.warning(
                self, "No templates found",
                f"No ILBM template files were found in:\n{template_root}")
            return

        output_pairs: list[tuple[Path, Path | None, Path]] = []
        png_paths = [Path(path) for path in png_files]
        if len(png_paths) == 1:
            png = png_paths[0]
            template = templates.get(png.stem.lower())
            if template is None:
                QMessageBox.warning(
                    self, "Matching template missing",
                    f"No ILBM named {png.stem} was found in {template_root}.")
                return
            suggested = png.with_suffix(template.suffix or ".ILBM")
            out, _ = QFileDialog.getSaveFileName(
                self, "Output ILBM path (never the template)",
                str(suggested),
                "ILBM (*.ilbm *.ILBM *.ilb *.ILB);;All files (*)")
            if not out:
                return
            output_pairs.append((png, template, Path(out)))
        else:
            out_dir = QFileDialog.getExistingDirectory(
                self, "Output folder for converted ILBM textures",
                str(png_paths[0].parent))
            if not out_dir:
                return
            root = Path(out_dir)
            reserved: set[str] = set()
            for png in png_paths:
                template = templates.get(png.stem.lower())
                suffix = (template.suffix if template is not None
                          and template.suffix else ".ILBM")
                candidate = root / png.with_suffix(suffix).name
                target = self._available_output_path(candidate, reserved)
                reserved.add(str(target).casefold())
                output_pairs.append((png, template, target))

        from studio.formats.images import TextureConvertError, convert_png_to_ilbm

        converted = 0
        skipped = 0
        failed = 0
        warnings = 0
        for png, template, out in output_pairs:
            if template is None:
                skipped += 1
                self._log(
                    f"png-to-ilbm SKIPPED: no matching template for {png}")
                continue
            try:
                if out.resolve() == template.resolve():
                    raise TextureConvertError(
                        "output must not overwrite the template ILBM")
                result = convert_png_to_ilbm(
                    png, template, out,
                    palette=getattr(getattr(self, "_family", None), "external_palette", None))
            except (TextureConvertError, OSError) as exc:
                failed += 1
                self._log(f"png-to-ilbm FAILED: {png}: {exc}")
                continue
            converted += 1
            if result.warning:
                warnings += 1
            note = f" [{result.warning}]" if result.warning else ""
            self._log(f"png-to-ilbm: {png} -> {out}{note}")

        output_folder = output_pairs[0][2].parent
        self._last_directory = output_folder
        self._remember_output_folder(output_folder)
        message = (f"PNG to ILBM: {converted} converted, {skipped} skipped, "
                   f"{failed} failed, {warnings} warning(s)")
        self._notify(f"{message} | Output: {output_folder}", 15000)
        if failed or skipped:
            QMessageBox.warning(
                self, "Conversion completed with issues",
                message + "\n\nSee Diagnostics > Log.")

    # -- texture resolution (session-only overrides) -----------------------------

    # -- completeness ---------------------------------------------------------------













