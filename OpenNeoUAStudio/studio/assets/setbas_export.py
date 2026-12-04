"""SET.BAS extraction and conversion: inspection layout, runtime Loose tree and resource conversion.

Needs asset families, VISPROTO and mapping, so it sits in the asset layer; the plain archive
reader stays in ``studio.formats.setbas``.
"""

from __future__ import annotations

from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import re
import tempfile

from studio.exchange.portable import (
    same_path,
    AssetResolver,
    commit_verified_files,
    DirectoryIndex,
    find_existing_path,
    VerifiedCommitError,
)
from studio.formats.setbas import SetBasArchive

# ----------------------------------------------------------------------------
# Extract and convert SET.BAS resources (BASet capability merge).
# (formerly setbas_export.py)
# ----------------------------------------------------------------------------

DEFAULT_CLASS = "ilbm.class"


RUNTIME_LOOSE_CLASSES = {
    "ilbm.class": "texture",
    "sklt.class": "skeleton",
    "bmpanim.class": "animation",
}


_WINDOWS_RESERVED_NAMES = {
    "con", "prn", "aux", "nul",
    *(f"com{index}" for index in range(1, 10)),
    *(f"lpt{index}" for index in range(1, 10)),
}


# User-facing raw output folders for known EMRS classes (BASet convention).
FRIENDLY_RAW_DIRS = {
    "ilbm.class": "VBMP",
    "sklt.class": "SKLT",
    "bmpanim.class": "ANM",
}


class SetBasExportError(Exception):
    pass


@dataclass
class _RuntimeLooseCandidate:
    row: dict
    data: bytes




def sanitize_component(component: str) -> str:
    component = component.replace("\\", "/").strip()
    component = re.sub(r"[:*?\"<>|]", "_", component)
    component = re.sub(r"[\x00-\x1f]", "_", component)
    component = component.strip(" .")
    return component or "_"


def friendly_raw_dir(class_name: str) -> str:
    return FRIENDLY_RAW_DIRS.get(
        class_name, sanitize_component(class_name.replace("/", "_")))


def flattened_resource_name(resource_name: str) -> str:
    """Only the resource filename, dropping any archive logical folders."""

    normalized = resource_name.replace("\\", "/")
    parts = [sanitize_component(p) for p in normalized.split("/")
             if p not in ("", ".", "..")]
    return parts[-1] if parts else "unnamed_resource"


def find_external_palette(archive_path: Path) -> Path | None:
    """Set palette next to the archive (Data/SetN/PALETTE/STANDARD.PAL)."""

    for base in (archive_path.parent, archive_path.parent.parent):
        palette_dir = find_existing_path(base, "PALETTE")
        if palette_dir is None or not palette_dir.is_dir():
            continue
        standard = find_existing_path(palette_dir, "STANDARD.PAL")
        if standard is not None and standard.is_file():
            return standard
        for candidate in sorted(palette_dir.iterdir()):
            if candidate.is_file() and candidate.suffix.casefold() == ".pal":
                return candidate
    return None


def _set_id_from_name(name: str) -> int | None:
    match = re.fullmatch(r"set(\d+)", name, flags=re.IGNORECASE)
    if match is None:
        return None
    return int(match.group(1))


def _archive_set_id(archive_path: Path) -> int | None:
    """Infer SetN only from the canonical ``SetN/OBJECTS/SET.BAS`` shape."""

    archive_path = Path(archive_path)
    if archive_path.parent.name.casefold() != "objects":
        return None
    return _set_id_from_name(archive_path.parent.parent.name)


def infer_runtime_loose_root(archive_path: str | Path) -> Path | None:
    """Return the sibling ``Loose`` root for a canonical SET.BAS path."""

    archive_path = Path(archive_path)
    set_id = _archive_set_id(archive_path)
    if set_id is None or not 1 <= set_id <= 7:
        return None
    set_root = archive_path.parent.parent
    return find_existing_path(set_root, "Loose") or set_root / "Loose"


def resolve_runtime_loose_root(target: str | Path) -> tuple[Path, int]:
    """Normalize a SetN or Loose target and enforce the runtime Set1-Set7 scope."""

    target = Path(target)
    if target.name.casefold() == "loose":
        loose_root = target
        set_root = target.parent
    else:
        set_root = target
        loose_root = find_existing_path(target, "Loose") or target / "Loose"
    set_id = _set_id_from_name(set_root.name)
    if set_id is None or not 1 <= set_id <= 7:
        raise SetBasExportError(
            "Runtime Loose export requires a Data/SetN/Loose target for "
            "Set1 through Set7 (organized Data/Sets/SetN is also supported)."
        )
    return loose_root, set_id


def _runtime_logical_name(source_name: str) -> tuple[str, str]:
    """Validate a runtime logical path without sanitizing or flattening it."""

    if not source_name:
        return "", "empty logical name"
    if source_name != source_name.strip():
        return "", "leading or trailing whitespace cannot be preserved safely"
    if source_name.startswith(("/", "\\")):
        return "", "absolute logical paths are not supported"
    if ":" in source_name:
        return "", "assign/drive-qualified logical paths are not supported"

    normalized = source_name.replace("\\", "/")
    parts = normalized.split("/")
    for part in parts:
        if part in ("", ".", ".."):
            return "", "empty, current, or parent path components are unsafe"
        if any(ord(char) < 32 or char in '<>:"|?*' for char in part):
            return "", f"path component {part!r} is not portable"
        if part.endswith((" ", ".")):
            return "", f"path component {part!r} has an unsafe suffix"
        if part.split(".", 1)[0].casefold() in _WINDOWS_RESERVED_NAMES:
            return "", f"path component {part!r} is reserved on Windows"
    return "/".join(parts), ""


def _runtime_emrs_output_path(class_name: str, logical_name: str) -> str:
    """Map embedded SET resources into the canonical flat Runtime Loose folders."""

    folder = {
        "ilbm.class": "ILBM",
        "sklt.class": "SKLT",
        "bmpanim.class": "ANM",
    }.get(class_name)
    if folder is None:
        return logical_name
    return f"{folder}/{logical_name.rsplit('/', 1)[-1]}"


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _runtime_manifest_row(*, source_name: str, class_name: str,
                          logical_name: str = "", output_path: str = "",
                          data: bytes | None = None, status: str,
                          reason: str, source_offset: int = -1) -> dict:
    return {
        "source_name": source_name,
        "class": class_name,
        "logical_name": logical_name,
        "output_path": output_path,
        "hash": _sha256(data) if data is not None else "",
        "status": status,
        "reason": reason,
        "source_offset": source_offset,
    }


def _validate_emrs_payload(class_name: str, data: bytes,
                           source_name: str) -> str:
    """Use the existing decoders to validate a runtime-supported payload."""

    if len(data) < 12 or data[:4] != b"FORM":
        return "payload is not an IFF FORM chunk"
    declared = int.from_bytes(data[4:8], "big")
    expected_size = 8 + declared + (declared & 1)
    if expected_size != len(data):
        return (f"FORM size mismatch: header requires {expected_size} bytes, "
                f"payload has {len(data)}")
    form_type = data[8:12]

    if class_name == "sklt.class":
        if form_type != b"SKLT":
            return f"sklt.class requires FORM SKLT, found {form_type!r}"
        from studio.formats.sklt import parse_sklt_bytes
        try:
            parsed = parse_sklt_bytes(data, source_name)
        except Exception as exc:
            return f"existing SKLT parser rejected the payload: {exc}"
        if not any(chunk.form_type == "SKLT" for chunk in parsed.chunks):
            return "existing SKLT parser did not find a FORM SKLT container"
        return ""

    if class_name == "ilbm.class":
        if form_type not in (b"VBMP", b"ILBM"):
            return ("ilbm.class requires FORM VBMP or FORM ILBM, found "
                    f"{form_type!r}")
        from studio.formats.images import parse_ilbm_bytes
        try:
            parsed = parse_ilbm_bytes(data, source_name)
        except Exception as exc:
            return f"existing ILBM/VBMP parser rejected the payload: {exc}"
        if parsed.kind not in ("VBMP", "ILBM"):
            return "existing ILBM/VBMP parser rejected the FORM type"
        if parsed.width <= 0 or parsed.height <= 0 or not parsed.has_body:
            return "texture has no complete positive-size BODY"
        return ""

    if class_name == "bmpanim.class":
        if form_type != b"VANM":
            return f"bmpanim.class requires FORM VANM, found {form_type!r}"
        from studio.formats.animation import parse_anm_bytes
        try:
            parsed = parse_anm_bytes(data, source_name)
        except Exception as exc:
            return f"existing VANM parser rejected the payload: {exc}"
        fatal = [warning for warning in parsed.warnings
                 if "failed" in warning.casefold()
                 or "no data" in warning.casefold()]
        if not parsed.has_form or fatal:
            return ("existing VANM parser rejected the payload"
                    + (f": {fatal[0]}" if fatal else ""))
        return ""

    return f"class {class_name!r} is not supported by Runtime Loose"


def _target_is_within(root: Path, target: Path) -> bool:
    try:
        target.resolve(strict=False).relative_to(root.resolve(strict=False))
        return True
    except (OSError, ValueError):
        return False


def _runtime_texture_png_shadows(loose_root: Path, row: dict) -> list[Path]:
    """Existing PNGs win before raw ILBM/VBMP for embedded set textures."""

    if row.get("class") != "ilbm.class":
        return []
    logical_name = row.get("logical_name", "").replace("\\", "/")
    basename = logical_name.rsplit("/", 1)[-1].casefold()
    if basename in {"fx1.ilbm", "fx1.ilb", "fx2.ilbm", "fx2.ilb",
                    "fx3.ilbm", "fx3.ilb"}:
        return []
    slash = logical_name.rfind("/")
    dot = logical_name.rfind(".")
    stem = (logical_name[:dot] if dot > slash else logical_name)
    relative_candidates = []
    for suffix in (".PNG", ".png"):
        png_name = stem.rsplit("/", 1)[-1] + suffix
        relative_candidates.append(f"ILBM/{png_name}")
    found: list[Path] = []
    seen: set[str] = set()
    for relative in relative_candidates:
        candidate = loose_root.joinpath(*relative.split("/"))
        key = str(candidate).casefold()
        if key in seen:
            continue
        seen.add(key)
        if _target_is_within(loose_root, candidate) and candidate.is_file():
            found.append(candidate)
    return found


def _legacy_three_letter_path(relative: str) -> str:
    slash = relative.rfind("/")
    dot = relative.rfind(".")
    if dot > slash and len(relative) - dot - 1 > 3:
        return relative[:dot + 4]
    return relative


def _existing_runtime_override_paths(loose_root: Path, row: dict) -> list[Path]:
    """All existing paths the runtime could use instead of SET.BAS for a row."""

    output_path = row.get("output_path", "").replace("\\", "/")
    if not output_path:
        return []
    class_name = row.get("class", "")
    relatives = ([output_path] if class_name == "visproto.lst"
                 else [output_path, _legacy_three_letter_path(output_path)])
    logical_name = row.get("logical_name", "").replace("\\", "/")
    if class_name == "ilbm.class":
        relatives.extend(
            str(path.relative_to(loose_root)).replace("\\", "/")
            for path in _runtime_texture_png_shadows(loose_root, row))
    elif class_name == "base.class" and logical_name:
        base_path = f"BASE/{logical_name}.BASE"
        relatives.extend((base_path, _legacy_three_letter_path(base_path)))

    found: list[Path] = []
    seen: set[str] = set()
    for relative in relatives:
        candidate = loose_root.joinpath(*relative.split("/"))
        key = str(candidate).casefold()
        if key in seen:
            continue
        seen.add(key)
        if _target_is_within(loose_root, candidate) and candidate.is_file():
            found.append(candidate)
    return found


def extract_resource(archive: SetBasArchive, resource,
                     out_path: str | Path) -> Path:
    """Write one EMRS payload (full chunk bytes) to ``out_path``."""

    if resource.error or resource.payload_source == "none":
        raise SetBasExportError(
            f"{resource.resource_name}: no extractable payload "
            f"({resource.error or 'missing payload'})")
    out_path = Path(out_path)
    if same_path(out_path, Path(archive.path)):
        raise SetBasExportError(
            "The extracted resource must not overwrite the source SET.BAS.")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(archive.payload_bytes(resource))
    return out_path


def extract_archive(archive: SetBasArchive, out_dir: str | Path, *,
                    class_name: str = DEFAULT_CLASS,
                    all_classes: bool = False,
                    convert_ilbm: bool = False,
                    convert_png: bool = False,
                    export_base_kids: bool = False,
                    manifest_csv: str = "",
                    dry_run: bool = False,
                    log=print) -> dict:
    """Extract EMRS payloads with a BASet-compatible manifest and layout."""

    out_dir = Path(out_dir)
    raw_root = out_dir / "raw"
    ilbm_root = out_dir / "textures_ilbm"
    png_root = out_dir / "textures_png"
    if not dry_run:
        raw_root.mkdir(parents=True, exist_ok=True)

    palette_path = find_external_palette(Path(archive.path)) \
        if (convert_ilbm or convert_png) else None
    palette = None
    if convert_ilbm or convert_png:
        from studio.formats.images import parse_pal_file
        from studio.formats.images import BUILTIN_FALLBACK_CMAP, cmap_to_palette
        if palette_path is not None:
            palette = parse_pal_file(palette_path)
        if palette is None:
            palette = cmap_to_palette(BUILTIN_FALLBACK_CMAP)
            log("texture conversion: no set palette found next to the "
                "archive; using the built-in fallback palette for VBMPs "
                "without CMAP")
        else:
            log(f"texture conversion: palette for VBMPs: {palette_path}")

    rows: list[dict] = []
    seen: dict[tuple[str, str], int] = defaultdict(int)
    skipped_by_class: Counter = Counter()
    payload_counts: Counter = Counter()
    extracted = 0
    duplicates = 0
    errors = 0
    ilbm_converted = 0
    ilbm_errors = 0
    png_converted = 0
    png_errors = 0

    for resource in archive.resources:
        wanted = (not resource.error
                  and (all_classes or resource.class_id == class_name))
        row = {
            "index": resource.index,
            "class_name": resource.class_id,
            "resource_name": resource.resource_name,
            "emrs_offset": resource.emrs_offset,
            "payload_source": resource.payload_source,
            "payload_tag": resource.payload_tag,
            "payload_form_type": resource.payload_form_type,
            "payload_offset_start": resource.payload_offset,
            "payload_offset_end": resource.payload_offset
            + resource.payload_size,
            "payload_size": resource.payload_size,
            "payload_sha1": "",
            "output_path": "",
            "duplicate_index": 0,
            "extracted": False,
            "error": resource.error,
        }
        if resource.payload_source != "none":
            payload_counts[resource.payload_form_type
                           or resource.payload_tag] += 1
        if resource.error:
            errors += 1
            rows.append(row)
            continue
        if not wanted:
            skipped_by_class[resource.class_id] += 1
            rows.append(row)
            continue
        if resource.payload_source == "none":
            errors += 1
            row["error"] = "missing payload"
            rows.append(row)
            continue

        class_dir = friendly_raw_dir(resource.class_id)
        file_name = flattened_resource_name(resource.resource_name)
        key = (class_dir, file_name)
        dup = seen[key]
        seen[key] += 1
        if dup:
            duplicates += 1
            stem, dot, ext = file_name.rpartition(".")
            file_name = (f"{stem}__dup{dup:03d}.{ext}" if dot
                         else f"{file_name}__dup{dup:03d}")
        out_path = raw_root / class_dir / file_name
        dumped = archive.payload_bytes(resource)
        row.update({
            "payload_sha1": hashlib.sha1(dumped).hexdigest(),
            "output_path": str(out_path.relative_to(out_dir)
                               ).replace("\\", "/"),
            "duplicate_index": dup,
            "extracted": True,
        })
        if not dry_run:
            out_path.parent.mkdir(parents=True, exist_ok=True)
            out_path.write_bytes(dumped)

            if (convert_ilbm or convert_png) \
                    and resource.class_id == "ilbm.class":
                try:
                    from studio.formats.images import parse_ilbm_bytes
                    from studio.formats.images import ilbm_image_to_png, write_image_as_ilbm
                    image = parse_ilbm_bytes(dumped, resource.resource_name)
                    palette_override = (
                        palette if image.palette is None else None)
                    if convert_ilbm:
                        ilbm_path = ilbm_root / (
                            Path(file_name).stem + ".ILBM")
                        try:
                            write_image_as_ilbm(
                                image, ilbm_path, palette_override,
                                source=resource.resource_name)
                            ilbm_converted += 1
                        except Exception as exc:
                            ilbm_errors += 1
                            log(f"[ILBM ERROR] {resource.resource_name}: "
                                f"{exc}")
                    if convert_png:
                        try:
                            png_path = png_root / (
                                Path(file_name).stem + ".PNG")
                            ilbm_image_to_png(
                                image, png_path, palette_override)
                            png_converted += 1
                        except Exception as exc:
                            png_errors += 1
                            log(f"[PNG ERROR] {resource.resource_name}: "
                                f"{exc}")
                except Exception as exc:  # keep extracting on decode issues
                    if convert_ilbm:
                        ilbm_errors += 1
                    if convert_png:
                        png_errors += 1
                    log(f"[TEXTURE DECODE ERROR] "
                        f"{resource.resource_name}: {exc}")
        rows.append(row)
        extracted += 1

    summary = {
        "total": len(archive.resources),
        "extracted": extracted,
        "skipped_by_class": dict(skipped_by_class),
        "payload_counts": dict(sorted(payload_counts.items())),
        "duplicates": duplicates,
        "errors": errors,
        "ilbm_converted": ilbm_converted,
        "ilbm_errors": ilbm_errors,
        "png_converted": png_converted,
        "png_errors": png_errors,
        "manifest_json": "",
        "base_kids": None,
        "metadata": None,
    }

    if dry_run:
        log("dry-run: nothing written")
        return summary

    manifest_path = out_dir / "manifest.json"
    manifest_path.write_text(json.dumps({
        "source": str(archive.path),
        "resources": rows,
    }, indent=2), encoding="utf-8")
    summary["manifest_json"] = str(manifest_path)
    log(f"wrote {manifest_path}")

    if manifest_csv:
        csv_path = out_dir / manifest_csv
        with csv_path.open("w", newline="", encoding="utf-8") as handle:
            fields = list(rows[0]) if rows else [
                "index", "class_name", "resource_name", "emrs_offset",
                "payload_source", "payload_tag", "payload_form_type",
                "payload_offset_start", "payload_offset_end", "payload_size",
                "payload_sha1", "output_path", "duplicate_index",
                "extracted", "error",
            ]
            writer = csv.DictWriter(handle, fieldnames=fields)
            writer.writeheader()
            writer.writerows(rows)
        log(f"wrote {csv_path}")

    if export_base_kids:
        import studio.formats.base_format as base_kids_export
        base_summary = base_kids_export.write_raw_base_kids(
            Path(archive.path), raw_root / "BASE_KIDS")
        summary["base_kids"] = base_summary
        log(f"BASE/KIDS raw export: {base_summary['kids_forms_exported']} "
            f"KIDS forms, {base_summary['objt_forms_exported']} OBJT forms")

    return summary


def _plan_runtime_loose(archive: SetBasArchive
                        ) -> tuple[list[dict], list[_RuntimeLooseCandidate]]:
    """Build one collision-aware plan from the shared SET.BAS/Base parsers."""

    rows: list[dict] = []
    candidates: list[_RuntimeLooseCandidate] = []

    for resource in archive.resources:
        payload = (archive.payload_bytes(resource)
                   if resource.payload_source != "none" else None)
        supported = resource.class_id in RUNTIME_LOOSE_CLASSES
        logical_name = ""
        output_path = ""
        path_error = ""
        if supported:
            logical_name, path_error = _runtime_logical_name(
                resource.resource_name)
            if not path_error:
                output_path = _runtime_emrs_output_path(
                    resource.class_id, logical_name)
        base_args = {
            "source_name": resource.resource_name,
            "class_name": resource.class_id,
            "logical_name": logical_name,
            "output_path": output_path,
            "data": payload,
            "source_offset": resource.emrs_offset,
        }
        if resource.error:
            rows.append(_runtime_manifest_row(
                **base_args, status="skipped_invalid",
                reason=resource.error))
            continue
        if resource.payload_source == "none" or payload is None:
            rows.append(_runtime_manifest_row(
                **base_args, status="skipped_invalid",
                reason="archive resource has no payload; SET.BAS fallback kept"))
            continue
        if not supported:
            rows.append(_runtime_manifest_row(
                **base_args, status="skipped_unsupported",
                reason=(f"runtime EMRS override does not support class "
                        f"{resource.class_id!r}; SET.BAS fallback kept")))
            continue

        if path_error:
            rows.append(_runtime_manifest_row(
                **base_args, status="skipped_unsupported",
                reason=f"{path_error}; SET.BAS fallback kept"))
            continue
        payload_error = _validate_emrs_payload(
            resource.class_id, payload, resource.resource_name)
        if payload_error:
            rows.append(_runtime_manifest_row(
                **base_args, status="skipped_invalid",
                reason=f"{payload_error}; SET.BAS fallback kept"))
            continue

        row = _runtime_manifest_row(
            **base_args, status="planned",
            reason="supported exact embedded payload")
        rows.append(row)
        candidates.append(_RuntimeLooseCandidate(row=row, data=payload))

    try:
        from studio.assets.mapping import export_base_object_bytes
        from studio.formats.base_format import parse_base_bytes

        base_asset = parse_base_bytes(
            archive.data, f"SET.BAS:{archive.path.name}")
        if base_asset.root is None:
            rows.append(_runtime_manifest_row(
                source_name=archive.path.name, class_name="base.class",
                status="skipped_invalid",
                reason="SET.BAS has no parseable root BASE object"))
        else:
            visproto_container = (base_asset.root.kids[0]
                                  if base_asset.root.kids else None)
            if visproto_container is None or not visproto_container.kids:
                rows.append(_runtime_manifest_row(
                    source_name="embedded visproto.base",
                    class_name="visproto.lst",
                    logical_name="VISPROTO", output_path="VISPROTO.LST",
                    status="skipped_invalid",
                    reason=("SET.BAS first root child does not contain the "
                            "visual-prototype table; Scripts/VISPROTO.LST "
                            "fallback kept")))
            else:
                try:
                    from studio.assets.visproto import (
                        export_visproto_bytes,
                        parse_visproto_bytes,
                        reconstruct_embedded_vps,
                    )

                    embedded_vps = reconstruct_embedded_vps(archive.path)
                    visproto_list = export_visproto_bytes(
                        embedded_vps.as_table(),
                        include_comments=False,
                        encoding="cp1252",
                        newline="\r\n",
                    )
                    verified_visproto = parse_visproto_bytes(
                        visproto_list, require_terminator=True)
                    if len(verified_visproto.entries) != len(visproto_container.kids):
                        raise SetBasExportError(
                            "VISPROTO.LST VP count verification failed")
                    expected_names = tuple(
                        entry.base_name.casefold()
                        for entry in embedded_vps.entries)
                    actual_names = tuple(
                        entry.base_name.casefold()
                        for entry in verified_visproto.entries)
                    if actual_names != expected_names:
                        raise SetBasExportError(
                            "VISPROTO.LST VP order/name verification failed")
                except Exception as exc:
                    rows.append(_runtime_manifest_row(
                        source_name="embedded visproto.base",
                        class_name="visproto.lst",
                        logical_name="VISPROTO", output_path="VISPROTO.LST",
                        status="skipped_invalid",
                        reason=f"{exc}; Scripts/VISPROTO.LST fallback kept",
                        source_offset=visproto_container.source_objt_offset))
                else:
                    row = _runtime_manifest_row(
                        source_name="embedded visproto.base",
                        class_name="visproto.lst", logical_name="VISPROTO",
                        output_path="VISPROTO.LST", data=visproto_list,
                        status="planned",
                        reason=("converted from the first SET root child to an "
                                "editable VISPROTO.LST, preserving VP order"),
                        source_offset=visproto_container.source_objt_offset)
                    rows.append(row)
                    candidates.append(
                        _RuntimeLooseCandidate(row=row, data=visproto_list))

            for base_object in base_asset.all_objects():
                if base_object is visproto_container:
                    continue
                source_name = (base_object.name or
                               f"<unnamed BASE @ 0x{base_object.source_objt_offset:X}>")
                if not base_object.name:
                    rows.append(_runtime_manifest_row(
                        source_name=source_name, class_name="base.class",
                        status="skipped_unsupported",
                        reason=("unnamed BASE containers have no runtime lookup "
                                "key; SET.BAS fallback kept"),
                        source_offset=base_object.source_objt_offset))
                    continue
                logical_name, path_error = _runtime_logical_name(
                    base_object.name)
                if path_error or "/" in logical_name:
                    rows.append(_runtime_manifest_row(
                        source_name=source_name, class_name="base.class",
                        logical_name=logical_name,
                        status="skipped_unsupported",
                        reason=((path_error or
                                 "BASE object names cannot contain path separators")
                                + "; SET.BAS fallback kept"),
                        source_offset=base_object.source_objt_offset))
                    continue
                output_path = f"BASE/{logical_name}.BASE"
                try:
                    standalone = export_base_object_bytes(
                        archive.data, base_object)
                    verified = parse_base_bytes(
                        standalone, f"Runtime Loose:{output_path}")
                    if verified.root is None \
                            or verified.root.name != base_object.name:
                        raise SetBasExportError(
                            "standalone BASE name verification failed")
                except Exception as exc:
                    rows.append(_runtime_manifest_row(
                        source_name=source_name, class_name="base.class",
                        logical_name=logical_name, output_path=output_path,
                        status="skipped_invalid",
                        reason=f"{exc}; SET.BAS fallback kept",
                        source_offset=base_object.source_objt_offset))
                    continue

                row = _runtime_manifest_row(
                    source_name=source_name, class_name="base.class",
                    logical_name=logical_name, output_path=output_path,
                    data=standalone, status="planned",
                    reason="exact source OBJT wrapped as a standalone BASE",
                    source_offset=base_object.source_objt_offset)
                rows.append(row)
                candidates.append(
                    _RuntimeLooseCandidate(row=row, data=standalone))
    except Exception as exc:
        rows.append(_runtime_manifest_row(
            source_name=archive.path.name, class_name="base.class",
            status="skipped_invalid",
            reason=f"BASE/KIDS parse failed: {exc}; SET.BAS fallback kept"))

    by_output: dict[str, list[dict]] = defaultdict(list)
    for row in rows:
        if row["output_path"] and row["class"] in (
                *RUNTIME_LOOSE_CLASSES, "base.class", "visproto.lst"):
            by_output[row["output_path"].casefold()].append(row)
    for group in by_output.values():
        if len(group) < 2:
            continue
        output_path = group[0]["output_path"]

        def source_label(row: dict) -> str:
            offset = row["source_offset"]
            offset_label = f"0x{offset:X}" if offset >= 0 else "unknown"
            return f"{row['class']}:{row['source_name']}@{offset_label}"

        # SET.BAS legitimately repeats some BASE objects byte-for-byte (for
        # example VP_SULG2 in retail Set1).  Such aliases are not ambiguous:
        # one standalone file represents every identical source object, while
        # VISPROTO.LST may still reference that filename from multiple slots.
        # Only collapse a group when every candidate was valid/planned and the
        # serialized payload hash is exactly the same.
        hashes = {row["hash"] for row in group}
        if (all(row["status"] == "planned" for row in group)
                and len(hashes) == 1 and "" not in hashes):
            canonical = group[0]
            canonical["reason"] = (
                f"{len(group)} byte-identical archive entries share "
                f"{output_path}; one canonical copy selected")
            for row in group[1:]:
                row["status"] = "skipped_identical"
                row["reason"] = (
                    f"byte-identical duplicate of {source_label(canonical)}; "
                    f"canonical {output_path} retained")
            continue

        sources = ", ".join(
            source_label(row) for row in group[:6])
        if len(group) > 6:
            sources += f", ... ({len(group)} total)"
        reason = (f"{len(group)} archive entries map case-insensitively to "
                  f"{output_path}; no candidate selected ({sources}); "
                  "SET.BAS fallback kept")
        for row in group:
            row["status"] = "skipped_ambiguous"
            row["reason"] = reason

    return rows, candidates


def _validate_runtime_row_bytes(row: dict, data: bytes) -> str:
    class_name = row["class"]
    if class_name == "visproto.lst":
        from studio.assets.visproto import parse_visproto_bytes
        try:
            table = parse_visproto_bytes(data, require_terminator=True)
        except Exception as exc:
            return f"VISPROTO.LST parse failed: {exc}"
        if not table.entries:
            return "VISPROTO.LST contains no VP entries"
        return ""

    if class_name != "base.class":
        return _validate_emrs_payload(
            class_name, data, row["source_name"])

    from studio.formats.base_format import parse_base_bytes
    parsed = parse_base_bytes(data, row["output_path"])
    if parsed.root is None:
        return "standalone BASE parser found no root object"
    if parsed.root.name != row["logical_name"]:
        return (f"standalone BASE NAME {parsed.root.name!r} does not match "
                f"{row['logical_name']!r}")
    return ""


def _resolver_check(loose_root: Path, row: dict,
                    cache: dict[tuple[Path, str], AssetResolver]) -> str:
    output_parts = row["output_path"].replace("\\", "/").split("/")
    class_name = row["class"]
    if class_name == "visproto.lst":
        if row["output_path"].casefold() != "visproto.lst":
            return "VISPROTO override must be Loose/VISPROTO.LST"
        expected = loose_root / "VISPROTO.LST"
        if not expected.is_file() or expected.is_symlink():
            return "canonical Loose/VISPROTO.LST is missing or unsafe"
        return ""
    canonical_folder = {
        "ilbm.class": "ILBM",
        "sklt.class": "SKLT",
        "bmpanim.class": "ANM",
        "base.class": "BASE",
    }.get(class_name)
    if canonical_folder is None or not output_parts \
            or output_parts[0].casefold() != canonical_folder.casefold():
        return f"output is outside canonical {canonical_folder or 'Runtime Loose'} folder"
    resolver_root = loose_root / output_parts[0]
    lookup_name = "/".join(output_parts[1:])
    kind = ("base" if class_name == "base.class"
            else RUNTIME_LOOSE_CLASSES.get(class_name, "any"))

    key = (resolver_root, kind)
    resolver = cache.get(key)
    if resolver is None:
        resolver = AssetResolver([resolver_root])
        cache[key] = resolver
    resolved = resolver.resolve(lookup_name, kind)
    if resolved.status == "ambiguous":
        return (f"shared AssetResolver reports an ambiguity for "
                f"{lookup_name}: {len(resolved.candidates)} candidates")
    if not resolved.found or resolved.path is None:
        return f"shared AssetResolver cannot resolve {lookup_name}"
    expected = loose_root.joinpath(*output_parts)
    try:
        if resolved.path.resolve() != expected.resolve():
            return (f"shared AssetResolver selected {resolved.path}, expected "
                    f"{expected}")
    except OSError as exc:
        return f"could not compare resolved paths: {exc}"
    return ""


def validate_runtime_loose_layout(
        target: str | Path, manifest: dict | str | Path, *,
        planned_payloads: dict[str, bytes] | None = None,
        archive: SetBasArchive | None = None) -> dict:
    """Validate hashes, payloads and shared-resolver lookup for one layout."""

    loose_root, set_id = resolve_runtime_loose_root(target)
    if not isinstance(manifest, dict):
        try:
            manifest = json.loads(Path(manifest).read_text(encoding="utf-8"))
        except (OSError, ValueError, TypeError) as exc:
            raise SetBasExportError(f"could not read Runtime Loose manifest: {exc}") from exc

    is_plan = planned_payloads is not None
    planned_payloads = planned_payloads or {}
    issues: list[str] = []
    checked = 0
    resolver_checked = 0
    fallback_count = 0
    asset_family_checked = 0
    resolver_cache: dict[tuple[Path, str], AssetResolver] = {}
    DirectoryIndex.clear_cache()

    for row in manifest.get("resources", []):
        status = row.get("status", "")
        output_path = row.get("output_path", "")
        output_file: Path | None = None
        if output_path:
            normalized_output, path_error = _runtime_logical_name(output_path)
            if path_error:
                issues.append(
                    f"{output_path}: invalid manifest output path: {path_error}")
                continue
            output_file = loose_root.joinpath(*normalized_output.split("/"))
            if not _target_is_within(loose_root, output_file):
                issues.append(f"{output_path}: target escapes the Loose root")
                continue
        if status.startswith("skipped_"):
            fallback_count += 1
            if status == "skipped_conflict":
                issues.append(
                    f"{output_path}: existing file conflicts with archive payload")
            elif status in ("skipped_ambiguous", "skipped_invalid") \
                    and output_path:
                shadowing = _existing_runtime_override_paths(loose_root, row)
                if shadowing:
                    issues.append(
                        f"{output_path}: skipped fallback path is still shadowed "
                        "by existing loose file(s): "
                        + ", ".join(str(path) for path in shadowing))
            continue
        if status == "error":
            issues.append(
                f"{output_path or row.get('source_name', '?')}: "
                f"{row.get('reason', 'export error')}")
            continue
        if status not in ("planned", "planned_overwrite", "exported",
                          "already_current"):
            continue
        if not output_path:
            issues.append(f"{row.get('source_name', '?')}: active row has no output path")
            continue

        key = output_path.casefold()
        if status in ("planned", "planned_overwrite"):
            data = planned_payloads.get(key)
            if data is None:
                issues.append(f"{output_path}: planned payload is unavailable")
                continue
        else:
            assert output_file is not None
            if not output_file.is_file() or output_file.is_symlink():
                issues.append(f"{output_path}: output is missing or is a symbolic link")
                continue
            try:
                data = output_file.read_bytes()
            except OSError as exc:
                issues.append(f"{output_path}: could not read output: {exc}")
                continue

        checked += 1
        actual_hash = _sha256(data)
        if actual_hash != row.get("hash", ""):
            issues.append(
                f"{output_path}: SHA-256 mismatch ({actual_hash})")
            continue
        try:
            payload_error = _validate_runtime_row_bytes(row, data)
        except Exception as exc:
            payload_error = f"existing payload parser failed: {exc}"
        if payload_error:
            issues.append(f"{output_path}: {payload_error}")
            continue
        if status in ("exported", "already_current"):
            resolver_error = _resolver_check(
                loose_root, row, resolver_cache)
            if resolver_error:
                issues.append(f"{output_path}: {resolver_error}")
            else:
                resolver_checked += 1

    if archive is not None and not is_plan:
        try:
            from studio.assets.family import load_asset_family

            family = load_asset_family(
                archive.path, extra_roots=[loose_root], setbas=archive)
            if family.root_object is None:
                issues.append(
                    "shared AssetFamily could not reconstruct the SET root")
            relevant_kinds = {
                "skeleton", "texture", "tracy_texture",
                "animation", "anm_bitmap",
            }
            unresolved = [
                dependency for dependency in family.dependencies
                if dependency.kind in relevant_kinds
                and dependency.status in (
                    "ambiguous", "missing", "failed_load")
            ]
            asset_family_checked = sum(
                dependency.kind in relevant_kinds
                for dependency in family.dependencies)
            if unresolved:
                sample = ", ".join(
                    f"{dependency.kind}:{dependency.raw_ref} "
                    f"({dependency.status})"
                    for dependency in unresolved[:8])
                issues.append(
                    f"shared AssetFamily reports {len(unresolved)} unresolved "
                    f"runtime relation(s): {sample}")
        except Exception as exc:
            issues.append(f"shared AssetFamily validation failed: {exc}")

    return {
        "valid": not issues,
        "set_id": set_id,
        "mode": "dry-run plan" if is_plan else "written layout",
        "checked": checked,
        "resolver_checked": resolver_checked,
        "asset_family_checked": asset_family_checked,
        "fallback_count": fallback_count,
        "issues": issues,
    }


def _verify_committed_runtime_outputs(
        loose_root: Path, rows: list[dict]) -> None:
    """Verify every active override while coordinated rollback is available."""

    issues: list[str] = []
    resolver_cache: dict[tuple[Path, str], AssetResolver] = {}
    DirectoryIndex.clear_cache()
    for row in rows:
        if row.get("status") not in ("exported", "already_current"):
            continue
        output_path = str(row.get("output_path", ""))
        normalized, path_error = _runtime_logical_name(output_path)
        if path_error:
            issues.append(f"{output_path}: {path_error}")
            continue
        target = loose_root.joinpath(*normalized.split("/"))
        if not _target_is_within(loose_root, target) \
                or not target.is_file() or target.is_symlink():
            issues.append(
                f"{output_path}: committed output is missing, unsafe, or "
                "a symbolic link")
            continue
        try:
            data = target.read_bytes()
        except OSError as exc:
            issues.append(f"{output_path}: committed output is unreadable: {exc}")
            continue
        if _sha256(data) != row.get("hash", ""):
            issues.append(f"{output_path}: committed SHA-256 mismatch")
            continue
        try:
            payload_error = _validate_runtime_row_bytes(row, data)
        except Exception as exc:
            payload_error = f"existing payload parser failed: {exc}"
        if payload_error:
            issues.append(f"{output_path}: {payload_error}")
            continue
        resolver_error = _resolver_check(
            loose_root, row, resolver_cache)
        if resolver_error:
            issues.append(f"{output_path}: {resolver_error}")
    if issues:
        raise SetBasExportError(
            "coordinated Runtime Loose verification failed:\n"
            + "\n".join(issues[:12]))


def export_runtime_loose(archive: SetBasArchive, target: str | Path, *,
                         dry_run: bool = False, overwrite: bool = False,
                         log=print) -> dict:
    """Export the supported SET.BAS subset to a validated runtime Loose tree."""

    loose_root, set_id = resolve_runtime_loose_root(target)
    source_set_id = _archive_set_id(Path(archive.path))
    if source_set_id is not None and source_set_id != set_id:
        raise SetBasExportError(
            f"source archive belongs to Set{source_set_id}, but target belongs "
            f"to Set{set_id}; refusing a silent cross-SET export")
    if loose_root.exists() and not loose_root.is_dir():
        raise SetBasExportError(f"Loose target is not a directory: {loose_root}")
    if same_path(loose_root, Path(archive.path)):
        raise SetBasExportError("Loose target must not be the source SET.BAS")

    rows, candidates = _plan_runtime_loose(archive)

    planned_payloads: dict[str, bytes] = {}
    pending_writes: list[tuple[dict, bytes, Path]] = []
    for candidate in candidates:
        row = candidate.row
        if row["status"] != "planned":
            continue
        relative_parts = row["output_path"].replace("\\", "/").split("/")
        out_path = loose_root.joinpath(*relative_parts)
        if not _target_is_within(loose_root, out_path):
            row["status"] = "error"
            row["reason"] = "resolved output escapes the Loose root"
            continue
        if same_path(out_path, Path(archive.path)):
            row["status"] = "error"
            row["reason"] = "output would overwrite the source SET.BAS"
            continue
        png_shadows = _runtime_texture_png_shadows(loose_root, row)
        if png_shadows:
            row["status"] = "skipped_conflict"
            row["reason"] = (
                "higher-priority runtime PNG already exists and was left "
                "untouched: " + ", ".join(str(path) for path in png_shadows))
            continue
        if out_path.is_symlink():
            row["status"] = "skipped_conflict"
            row["reason"] = "existing symbolic link was not followed or replaced"
            continue

        replacing_existing = False
        if out_path.exists():
            if not out_path.is_file():
                row["status"] = "skipped_conflict"
                row["reason"] = "output path already exists and is not a file"
                continue
            try:
                existing_hash = _sha256(out_path.read_bytes())
            except OSError as exc:
                row["status"] = "error"
                row["reason"] = f"could not inspect existing output: {exc}"
                continue
            if existing_hash == row["hash"]:
                row["status"] = "already_current"
                row["reason"] = "existing Loose file already matches the archive payload"
                continue
            if not overwrite:
                row["status"] = "skipped_conflict"
                row["reason"] = (
                    "different Loose file already exists; enable overwrite "
                    "explicitly to replace it")
                continue
            replacing_existing = True
            if dry_run:
                row["status"] = "planned_overwrite"
                row["reason"] = "dry-run: different existing file would be replaced"
                planned_payloads[row["output_path"].casefold()] = candidate.data
                continue

        if dry_run:
            planned_payloads[row["output_path"].casefold()] = candidate.data
            continue
        row["status"] = "exported"
        row["reason"] = ("replaced an explicitly approved existing Loose file"
                         if replacing_existing
                         else "written from the exact SET.BAS payload")
        pending_writes.append((row, candidate.data, out_path))

    status_counts = dict(sorted(Counter(
        row["status"] for row in rows).items()))
    manifest = {
        "format": "OpenNeoUA Runtime Loose SET",
        "version": 1,
        "source": {
            "name": Path(archive.path).name,
            "path": str(archive.path),
            "sha256": _sha256(archive.data),
        },
        "layout": {
            "set_id": set_id,
            "loose_root": str(loose_root),
            "logical_root": f"Data/Set{set_id}/Loose",
            "folders": ["ILBM", "ANM", "SKLT", "BASE"],
            "root_files": ["VISPROTO.LST"],
        },
        "hash_algorithm": "sha256",
        "dry_run": dry_run,
        "overwrite": overwrite,
        "summary": {
            "total": len(rows),
            "status_counts": status_counts,
        },
        "resources": rows,
    }
    if dry_run:
        validation = validate_runtime_loose_layout(
            loose_root, manifest,
            planned_payloads=planned_payloads,
            archive=archive)
        manifest["validation"] = validation
        log("Runtime Loose dry-run: nothing written")
    else:
        validation_holder: dict[str, dict] = {}
        manifest["validation"] = {
            "valid": False,
            "mode": "pending coordinated commit",
            "issues": [],
        }
        try:
            with tempfile.TemporaryDirectory(
                    prefix="OpenNeoUAStudio_runtime_loose_") as temp_dir:
                stage_root = Path(temp_dir)
                staged_pairs: list[tuple[Path, Path]] = []
                for row, data, target_path in pending_writes:
                    relative = Path(*row["output_path"].split("/"))
                    staged = stage_root / relative
                    staged.parent.mkdir(parents=True, exist_ok=True)
                    staged.write_bytes(data)
                    if _sha256(staged.read_bytes()) != row["hash"]:
                        raise SetBasExportError(
                            f"staging hash mismatch: {row['output_path']}")
                    staged_pairs.append((staged, target_path))

                def verify_commit() -> None:
                    _verify_committed_runtime_outputs(loose_root, rows)
                    validation = validate_runtime_loose_layout(
                        loose_root, manifest, archive=archive)
                    validation_holder["result"] = validation
                    manifest["validation"] = validation

                warnings = commit_verified_files(
                    staged_pairs, verify=verify_commit)
                for warning in warnings:
                    log(f"warning: {warning}")
        except (OSError, SetBasExportError, VerifiedCommitError) as exc:
            rollback = getattr(exc, "rollback_complete", True)
            suffix = ("; previous Loose files restored"
                      if rollback else "; rollback incomplete")
            raise SetBasExportError(str(exc) + suffix) from exc
        validation = validation_holder["result"]
        log(f"Runtime Loose export verified: {loose_root}")

    skipped = sum(count for status, count in status_counts.items()
                  if status.startswith("skipped_"))
    errors = status_counts.get("error", 0)
    summary = {
        "total": len(rows),
        "exported": status_counts.get("exported", 0),
        "already_current": status_counts.get("already_current", 0),
        "planned": (status_counts.get("planned", 0)
                    + status_counts.get("planned_overwrite", 0)),
        "skipped": skipped,
        "errors": errors,
        "status_counts": status_counts,
        "manifest_json": "",
        "validation": validation,
        "manifest": manifest,
    }
    return summary


