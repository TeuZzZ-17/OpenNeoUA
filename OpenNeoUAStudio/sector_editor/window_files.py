"""Sector Editor files: external sector import/overwrite/export, preview images, custom textures and opening sets."""

from __future__ import annotations

from copy import deepcopy
import math
from pathlib import Path
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED
from PySide6.QtCore import Qt
from PySide6.QtWidgets import QApplication, QFileDialog, QMessageBox
from map_editor import bootstrap
from map_editor.core.asset_bridge import SetAssets
from map_editor.render.sector_mesh import SectorMeshLibrary
from studio.exchange.portable import commit_verified_files
from studio.rendering.snapshot_export import (
    CONTACT_SHEET_BACKGROUND,
    compose_contact_sheet,
    write_static_image_atomic,
)
from studio.ui.widgets import loading_resources, show_export_image_preview
from .document import SetDocument, sector_texture_sets
from .textures import LOOSE_SETS, import_textures
from .window_common import png_bytes


class _SectorFilesMixin:
    def import_sector(self):
        """File > Import Sector: an external sector (.sector / .onua) or native .sdf definitions."""
        if self.document is None or not self._commit_forms():
            return
        path, _ = QFileDialog.getOpenFileName(
            self, "Import Sector", str(self.document.sectors_folder()),
            "Sectors (*.sector *.onua *.sdf *.SDF);;External sectors (*.sector *.onua);;"
            "Native SET.SDF definitions (*.sdf *.SDF)")
        if not path:
            return
        if Path(path).suffix.casefold() == ".sdf":
            self._import_definitions(path)
            return
        self._import_external_sector_path(Path(path))

    def open_workspace_sector(self, path: Path) -> bool:
        if path.suffix.casefold() == ".sdf":
            native = path.name.casefold() == "set.sdf" and path.parent.name.casefold() == "scripts"
            folder = None if native else getattr(self.document, "folder", None)
            if not self.open_set(path, resource_folder=folder):
                return False
        else:
            temporary = (tempfile.TemporaryDirectory(prefix="OpenNeoUAStudio_sector_tab_")
                         if path.suffix.casefold() == ".onua" else None)
            if not self._import_external_sector_path(path, unpack_to=temporary.name if temporary else None):
                if temporary is not None:
                    temporary.cleanup()
                return False
            self._workspace_sector_archive = temporary
            self._workspace_sector_number = self.current_sector
            # Installing the imported definitions in the preview is the initial state.
            self.document.saved = deepcopy(self.document.sdf)
        self._workspace_sector_path = path
        if self._workspace_sector_number is not None:
            self.actions["save"].setText("Save Opened Sector")
            self._update_overwrite_sector_action()
        return True

    def _import_external_sector_path(self, path: Path, *, unpack_to=None):
        tex_sets = sector_texture_sets(path)
        if len(tex_sets) == 1:
            target_set = next(iter(tex_sets))
            if self.document is None or target_set != self.document.number:
                if self.sets.findData(target_set) >= 0:
                    if not self.open_set(bootstrap.set_dir(target_set)):
                        return False
        if self.document is None:
            QMessageBox.warning(self, "Cannot open sector", "Choose a game set for previewing this sector.")
            return False
        free = [n for n in self._selected_slots() if n not in self.document.sdf.sectors]

        def apply():
            try:
                self.current_sector = self.document.import_external_sector(
                    path, free[0] if free else None, unpack_to=unpack_to)
            except RuntimeError as exc:      # unsafe or invalid .onua archive
                raise ValueError(str(exc)) from exc
            self._remember_sector_origin(self.current_sector, Path(path))
            self.statusBar().showMessage(
                f"External sector opened in slot {self.current_sector:03d}. "
                "Use File > Overwrite Sector to write it back.", 8000)
            return True
        return bool(self._run_edit(apply, reset=True))

    def _remember_sector_origin(self, number, source):
        """Remember the external sector (folder + name, or .onua) a slot came from / went to."""
        source = Path(source)
        if source.suffix.casefold() == ".onua":
            origin = (source, source.stem)
        elif source.is_dir():
            origin = (source, source.name)
        else:                                   # a .sector file: its folder takes the file's name
            origin = (source.parent, source.stem)
        self._sector_origins[number] = origin
        self._sector_write_snapshots[number] = deepcopy(self.document.sector_snapshot(number))
        item = self._item_by_id(self.sectors, number)
        if item is not None:
            self._set_sector_card(item, number)
        self._update_overwrite_sector_action()

    def _sector_origin(self, number):
        """(folder or .onua, name) of the external sector a slot came from, while it still exists."""
        origin = self._sector_origins.get(number)
        if origin is None or not (origin[0].exists() or origin[0].parent.exists()):
            return None
        return origin

    def _sector_origin_text(self, number):
        """The external file of a slot as a sec_type path (Data/...), or "" for a SET.SDF sector."""
        origin = self._sector_origin(number)
        if origin is None:
            return ""
        folder, name = origin
        path = folder if folder.suffix.casefold() == ".onua" else folder / f"{name}.sector"
        data = bootstrap.game_data_dir().resolve()
        try:
            return (Path(data.name) / path.resolve().relative_to(data)).as_posix()
        except ValueError:
            return path.as_posix()

    def overwrite_sector(self):
        """File > Overwrite Sector: write the current sector back to where it was imported/exported."""
        if not self._sector_has_changes() or not self._commit_forms():
            return
        if not self._sector_has_changes(include_pending=False):
            return
        number = self.current_sector
        if number == self._workspace_sector_number:
            self._save_opened_sector()
            return
        origin = self._sector_origin(number)
        if origin is None:
            # A SET.SDF sector is written back with the set; never ask for a destination.
            if self._set_has_changes() and self.save():
                self._sector_write_snapshots[number] = deepcopy(self.document.sector_snapshot(number))
                self._update_overwrite_sector_action()
                self.statusBar().showMessage(f"Sector {number:03d} overwritten in {self.document.folder}", 8000)
            return
        target, name = origin
        try:
            written = self.document.export_external_sector(
                number, target, name=name, generate_icons=True, overwrite=True)
            self._sector_write_snapshots[number] = deepcopy(self.document.sector_snapshot(number))
            self._update_overwrite_sector_action()
            self.statusBar().showMessage(f"Sector {number:03d} overwritten in {written}", 8000)
        except (OSError, ValueError, RuntimeError) as exc:
            QMessageBox.warning(self, "Cannot overwrite sector", str(exc))

    def _save_opened_sector(self):
        number = self._workspace_sector_number
        snapshot = self.document.sector_snapshot(number)
        origin = self._sector_origin(number)
        if snapshot is None or origin is None:
            QMessageBox.warning(self, "Cannot save sector", "Restore the opened sector before saving it.")
            return False
        if self._opened_sector_changed():
            target, name = origin
            try:
                written = self.document.export_external_sector(
                    number, target, name=name, generate_icons=True, overwrite=True)
            except (OSError, ValueError, RuntimeError) as exc:
                QMessageBox.warning(self, "Cannot overwrite sector", str(exc))
                return False
            self._sector_write_snapshots[number] = deepcopy(snapshot)
            saved = self.document.saved
            sector, pieces, models, *_ = deepcopy(snapshot)
            saved.sectors[number] = sector
            for table, rows in ((saved.buildings, pieces), (saved.models, models)):
                for row in rows:
                    if row.id < len(table):
                        table[row.id] = row
                    elif row.id == len(table):
                        table.append(row)
            self._update_overwrite_sector_action()
            self.statusBar().showMessage(f"Sector overwritten in {written}", 8000)
        if self._set_has_changes():
            QMessageBox.information(
                self, "Other set changes", "Edits outside the opened sector are still pending. Use Export Set to keep them.")
        return True

    def _import_definitions(self, path):
        targets = self._selected_slots()
        defined = [n for n in targets if n in self.document.sdf.sectors]
        if defined:
            choice = QMessageBox.question(self, "Import Sector",
                f"Replace the {len(defined)} selected defined sector(s) with the imported definitions? "
                "Extra definitions go into free slots.")
            if choice != QMessageBox.StandardButton.Yes:
                return
        def apply():
            numbers = self.document.import_definitions(path, targets)
            self.current_sector = numbers[0]
            self.statusBar().showMessage(f"Imported {len(numbers)} sector(s) from slot {numbers[0]:03d}.", 6000)
        self._run_edit(apply, reset=True)

    def export_sector(self, *, current_only=False):
        """File > Export Sector: external folder / .onua (current sector) or native .sdf (selection)."""
        if self.document is None or not self._commit_forms():
            return
        numbers = [self.current_sector] if current_only else self._selected_sector_numbers()
        if not numbers:
            return
        number = numbers[0]
        # Uncompressed export is a folder holding <name>.sector; the dialog names it NAME.sector.
        folder_filter, archive_filter = "External sector (*.sector)", "OpenNeoUA archive (*.onua)"
        sdf_filter = "Native SET.SDF definitions (*.sdf)"
        path, chosen = QFileDialog.getSaveFileName(
            self, "Export Sector (SET resources stay in the SET)",
            str(self.document.sectors_folder() / f"Sector{number:03d}.sector"),
            f"{folder_filter};;{archive_filter};;{sdf_filter}")
        if not path:
            return
        target = Path(path)
        if chosen == folder_filter and target.suffix.casefold() in (".sector", ".onua"):
            target = target.with_suffix("")          # the folder takes the bare name
        try:
            if target.suffix.casefold() == ".sector":
                target = target.with_suffix("")      # typed "X.sector" under another filter
            if chosen == sdf_filter or target.suffix.casefold() == ".sdf":
                target = target.with_suffix(".sdf")
                self.document.export_definitions(numbers, target)
                self.statusBar().showMessage(f"Exported {len(numbers)} definition(s) to {target}", 6000)
                return
            if chosen == archive_filter and target.suffix.casefold() != ".onua":
                target = target.with_suffix(".onua")
            written = self.document.export_external_sector(
                number, target, generate_icons=True)
            self._remember_sector_origin(number, target)
            self.statusBar().showMessage(f"Exported sector {number:03d} to {written}", 8000)
        except (OSError, ValueError, RuntimeError) as exc:
            QMessageBox.warning(self, "Cannot export sector", str(exc))

    def _sector_image(self, number, width):
        self.view.show_sector(self.library, number, state=self.state.currentIndex(), reset=True)
        image = self.view.capture_preview(width)
        if image.isNull():
            raise OSError(f"Sector {number} could not be rendered.")
        return image

    def _render_sectors(self, width, label):
        """Render every defined sector with the same framing, then restore the view."""
        numbers = sorted(self.document.sdf.sectors)
        images = []
        self.cancel_preview()
        self.view.show()
        try:
            with loading_resources(self, label):
                for number in numbers:
                    images.append((number, self._sector_image(number, width)))
                    QApplication.processEvents()
        finally:
            self._preview(reset=True)
        return images

    def export_preview(self):
        if self.library is None or self.current_sector not in self.document.sdf.sectors:
            return
        try:
            image = self.view.capture_preview()
        except (OSError, ValueError, RuntimeError) as exc:
            QMessageBox.warning(self, "Cannot export image", str(exc))
            return
        header = (
            f"Sector {self.current_sector:03d} [{self.current_sector:02X}]"
            f"   |   Output: {image.width()} x {image.height()}"
            f"   |   Format: PNG"
        )
        if not show_export_image_preview(
            self,
            "Export Current Sector Image",
            image,
            confirm_text="Export...",
            header_text=header,
            file_names=[f"Sector{self.current_sector:03d}.png"],
        ):
            return
        path, _ = QFileDialog.getSaveFileName(
            self, "Export Current Sector Image", f"Sector{self.current_sector:03d}.png", "PNG image (*.png)"
        )
        if path:
            try:
                write_static_image_atomic(image, Path(path), "png")
                self.statusBar().showMessage(f"Saved sector image to {path}", 6000)
            except (OSError, ValueError, RuntimeError) as exc:
                QMessageBox.warning(self, "Cannot export image", str(exc))

    def export_all_images(self):
        if self.library is None or not self.document.sdf.sectors:
            return
        path, _ = QFileDialog.getSaveFileName(self, "Export all sector images",
                                              f"Set{self.document.number}-sectors.zip", "ZIP archive (*.zip)")
        if not path:
            return
        try:
            images = self._render_sectors(768, "Rendering sector images…")
            with tempfile.TemporaryDirectory(prefix="sector-images-") as directory:
                stage = Path(directory) / "images.zip"
                with ZipFile(stage, "w", ZIP_DEFLATED) as archive:
                    for number, image in images:
                        archive.writestr(f"Sector{number:03d}.png", png_bytes(image))
                with ZipFile(stage) as archive:
                    if archive.testzip() is not None:
                        raise OSError("ZIP verification failed.")
                commit_verified_files([(stage, Path(path))])
            self.statusBar().showMessage(f"Exported {len(images)} sector images to {path}", 8000)
        except (OSError, ValueError, RuntimeError) as exc:
            QMessageBox.warning(self, "Cannot export images", str(exc))

    def export_sheet(self):
        if self.library is None or not self.document.sdf.sectors:
            return
        try:
            images = self._render_sectors(320, "Rendering sector sheet…")
            cells = [(f"{number:03d} [{number:02X}]", image) for number, image in images]
            sheet = compose_contact_sheet(cells, CONTACT_SHEET_BACKGROUND, columns=math.ceil(math.sqrt(len(cells))))
        except (OSError, ValueError, RuntimeError) as exc:
            QMessageBox.warning(self, "Cannot export sheet", str(exc))
            return
        default_name = f"Set{self.document.number}-sheet.png"
        header = (
            f"Sectors: {len(cells)}"
            f"   |   Output: {sheet.width()} x {sheet.height()}"
            f"   |   Format: PNG"
        )
        if not show_export_image_preview(
            self,
            "Export Sector Sheet",
            sheet,
            confirm_text="Export...",
            header_text=header,
            file_names=[default_name],
        ):
            return
        path, _ = QFileDialog.getSaveFileName(
            self, "Export Sector Sheet", default_name, "PNG image (*.png)"
        )
        if not path:
            return
        try:
            write_static_image_atomic(sheet, Path(path), "png")
            self.statusBar().showMessage(f"Saved sheet with {len(cells)} sectors to {path}", 8000)
        except (OSError, ValueError, RuntimeError) as exc:
            QMessageBox.warning(self, "Cannot export sheet", str(exc))

    def import_custom_textures(self):
        if self.document is None or self.assets is None:
            return
        if self.document.number not in LOOSE_SETS:
            QMessageBox.information(self, "Custom textures",
                "The game reads custom set textures only for Set1 to Set7. Studio will still show them.")
        folder = QFileDialog.getExistingDirectory(self, "Choose the folder with the custom textures (ILBM or PNG, vanilla names)")
        if not folder:
            return
        try:
            written, skipped = import_textures(self.document.folder, self.assets.archive, [folder])
        except OSError as exc:
            QMessageBox.warning(self, "Cannot import textures", str(exc))
            return
        if written:
            self.reload_assets()
        lines = [f"Imported {len(written)} texture(s) into {Path(self.document.folder) / 'Loose' / 'ILBM'}."]
        if skipped:
            lines += ["", f"Skipped {len(skipped)}:", *skipped[:15]]
            if len(skipped) > 15:
                lines.append(f"… and {len(skipped) - 15} more")
        QMessageBox.information(self, "Custom textures", "\n".join(lines))

    def _choose_installed(self, index):
        if index < 0:
            return
        number = self.sets.itemData(index)
        path = self.sets.itemData(index, Qt.ItemDataRole.UserRole + 1) or bootstrap.set_dir(number)
        if not self.open_set(path) and self.document is not None:
            self._sync_set_combo()

    def _sync_set_combo(self):
        self.sets.blockSignals(True)
        number = self.document.number
        index = self.sets.findData(number)
        if index < 0:
            self.sets.addItem(f"Set {number} (opened folder)", number)
            index = self.sets.count() - 1
        self.sets.setItemData(index, str(self.document.folder), Qt.ItemDataRole.UserRole + 1)
        self.sets.setCurrentIndex(index)
        self.sets.blockSignals(False)

    def choose_set(self):
        path = QFileDialog.getExistingDirectory(self, "Open Set folder", str(self.document.folder) if self.document else "")
        if path:
            self.open_set(path)

    def _set_has_changes(self):
        return bool(self.document is not None and (
            self.document.dirty or self._pending_model() or self._pending_sector_fields()
            or self._opened_sector_changed()))

    def _opened_sector_changed(self):
        number = self._workspace_sector_number
        return number is not None and self.document.sector_snapshot(number) != self._sector_write_snapshots.get(number)

    def _guard_unsaved(self):
        if not self._guard_unsaved_building():
            return False
        if not self._set_has_changes():
            return True
        prompt = "Save the changes to the opened sector?" if self._workspace_sector_number is not None else "Overwrite the definitions with your changes?"
        choice = QMessageBox.question(self, "Unsaved changes", prompt,
                                      QMessageBox.StandardButton.Save | QMessageBox.StandardButton.Discard | QMessageBox.StandardButton.Cancel,
                                      QMessageBox.StandardButton.Cancel)
        if choice == QMessageBox.StandardButton.Save:
            return self.save() and (self._workspace_sector_number is None or not self._set_has_changes())
        return choice == QMessageBox.StandardButton.Discard

    def open_set(self, path, *, check_unsaved=True, resource_folder=None):
        if check_unsaved and not self._guard_unsaved():
            return False
        try:
            with loading_resources(self, "Loading sector models and set materials…"):
                document = SetDocument.open(path, resource_folder=resource_folder)
                assets = SetAssets(document.number, set_dir=document.folder).load()
                assets.sdf = document.sdf
                if assets.family is None:
                    raise ValueError("Objects/SET.BAS is required to preview this set.")
                library = SectorMeshLibrary(assets, set_only=True)
            self.document, self.assets, self.library = document, assets, library
            if self._workspace_sector_archive is not None:
                self._workspace_sector_archive.cleanup()
            self._workspace_sector_archive = self._workspace_sector_path = self._workspace_sector_number = None
            self.actions["save"].setText("Overwrite Set")
            self._sector_origins.clear()
            self._sector_write_snapshots.clear()
            self.effects.load_catalog()
            self._sync_set_combo()
            document.assets = assets
            document.embedded_names = [obj.base_object.name for obj in assets.family.root_object.kids[1].kids]
            self.cancel_interaction()
            self._copied_cells = None
            self._model_titles = None
            self._editing_model_id = self._model_snapshot = None
            self._sector_fields_number = None
            self.previews.reset(library)
            self.current_sector = min(document.sdf.sectors, default=0)
            self.path_label.setText(f"Set {document.number} · Sectors")
            self.path_label.setToolTip(str(document.folder))
            self._load_asset_names()
            self._refresh(reset=True)
            self._refresh_buildings_for_active_set()
            return True
        except (OSError, ValueError, RuntimeError) as exc:
            QMessageBox.warning(self, "Cannot open set", str(exc))
            return False

    def _load_asset_names(self):
        names = {getattr(obj.base_object, "name", "") for obj in self.assets.family.all_objects()} - {""}
        names = sorted({name if name.casefold().endswith(".base") else name + ".base" for name in names}, key=str.casefold)
        names = set(names)
        names.update(path.with_suffix(".base").name for path in self.assets._index_loose().values()
                     if path.is_relative_to(self.assets.set_dir))
        names = sorted(set(names) | {m.base for m in self.document.sdf.models}, key=str.casefold)
        self.base.clear()
        self.base.addItems(names)
        skeletons = {m.sklt for m in self.document.sdf.models}
        if self.assets.archive:
            skeletons.update(r.resource_name for r in self.assets.archive.resources if r.class_id.lower() == "sklt.class")
        self.sklt.clear()
        self.sklt.addItems(sorted(skeletons, key=str.casefold))

    @staticmethod
    def _item_by_id(browser, target_id):
        """Find a list item by its UserRole ID, even when the list is sorted."""
        if target_id is None:
            return None
        if isinstance(target_id, int) and 0 <= target_id < browser.count():
            fast = browser.item(target_id)
            if fast is not None and fast.data(Qt.ItemDataRole.UserRole) == target_id:
                return fast
        for row in range(browser.count()):
            item = browser.item(row)
            if item is not None and item.data(Qt.ItemDataRole.UserRole) == target_id:
                return item
        return None
