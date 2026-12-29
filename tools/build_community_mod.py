#!/usr/bin/env python3
"""Validate and package a Craftknight Reforged community cheat mod as a ZIP."""

from __future__ import annotations

import argparse
import re
import sys
import tempfile
import tomllib
import zipfile
from pathlib import Path
from typing import Any

GAME_ID = "swordcraft2"
ROM_SHA1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121"
MAX_ARCHIVE_BYTES = 256 * 1024 * 1024
MAX_ARCHIVE_FILES = 4096
MAX_DOC_BYTES = 4 * 1024 * 1024
ALLOWED_FILES = {"manifest.toml", "README.md", "LICENSE", "LICENSE.txt", "CHANGELOG.md"}
ID_RE = re.compile(r"^[a-z0-9._-]{1,96}$")
SHA1_RE = re.compile(r"^[0-9a-f]{40}$")
CODE_RE = re.compile(r"^[0-9A-Fa-f]{8}\\s+[0-9A-Fa-f]{4}$")

class ModBuildError(ValueError):
    """A package is not valid for the currently supported community format."""


def _require_table(value: Any, label: str) -> dict[str, Any]:
    if not isinstance(value, dict):
        raise ModBuildError(f"{label} must be a TOML table")
    return value


def _require_string(table: dict[str, Any], key: str, label: str) -> str:
    value = table.get(key)
    if not isinstance(value, str) or not value.strip():
        raise ModBuildError(f"{label}.{key} must be a non-empty string")
    return value.strip()


def _validate_manifest(path: Path) -> dict[str, Any]:
    try:
        raw = path.read_bytes()
        text = raw.decode("utf-8")
        manifest = tomllib.loads(text)
    except OSError as exc:
        raise ModBuildError(f"cannot read manifest.toml: {exc}") from exc
    except UnicodeError as exc:
        raise ModBuildError("manifest.toml must be UTF-8") from exc
    except tomllib.TOMLDecodeError as exc:
        raise ModBuildError(f"manifest.toml is invalid TOML: {exc}") from exc

    allowed_top = {
        "format_version", "id", "version", "name", "author", "description",
        "license", "resolver", "save_compatibility", "target", "feature", "cheat"
    }
    unknown = sorted(set(manifest) - allowed_top)
    if unknown:
        raise ModBuildError(
            "unsupported manifest sections/fields for this release: " + ", ".join(unknown)
        )

    if manifest.get("format_version") != 1:
        raise ModBuildError("format_version must be 1")
    package_id = _require_string(manifest, "id", "package")
    if not ID_RE.fullmatch(package_id) or package_id.startswith(".") or package_id.endswith("."):
        raise ModBuildError("package.id may contain only lowercase letters, digits, '.', '-' and '_'")
    _require_string(manifest, "version", "package")
    _require_string(manifest, "name", "package")
    _require_string(manifest, "author", "package")
    _require_string(manifest, "description", "package")
    _require_string(manifest, "license", "package")
    if manifest.get("resolver") != "declarative":
        raise ModBuildError('resolver must be "declarative"')
    if manifest.get("save_compatibility") not in {"shared", "backup"}:
        raise ModBuildError('save_compatibility must be "shared" or "backup"')

    targets = manifest.get("target")
    if not isinstance(targets, list) or not targets:
        raise ModBuildError("at least one [[target]] is required")
    for index, value in enumerate(targets, 1):
        target = _require_table(value, f"target[{index}]")
        if target.get("game_id") != GAME_ID:
            raise ModBuildError(f"target[{index}].game_id must be {GAME_ID!r}")
        sha1 = _require_string(target, "rom_sha1", f"target[{index}]")
        if not SHA1_RE.fullmatch(sha1) or sha1 != ROM_SHA1:
            raise ModBuildError(
                f"target[{index}].rom_sha1 must match the supported USA game image"
            )
        if set(target) - {"game_id", "rom_sha1"}:
            raise ModBuildError(f"target[{index}] contains unsupported fields")

    features = manifest.get("feature")
    if not isinstance(features, list) or not features:
        raise ModBuildError("at least one [[feature]] is required")
    feature_ids: set[str] = set()
    for index, value in enumerate(features, 1):
        feature = _require_table(value, f"feature[{index}]")
        feature_id = _require_string(feature, "id", f"feature[{index}]")
        if not ID_RE.fullmatch(feature_id) or feature_id.startswith(".") or feature_id.endswith("."):
            raise ModBuildError(f"feature[{index}].id is invalid")
        if feature_id in feature_ids:
            raise ModBuildError(f"duplicate feature id: {feature_id}")
        feature_ids.add(feature_id)
        _require_string(feature, "name", f"feature[{index}]")
        if "description" in feature and not isinstance(feature["description"], str):
            raise ModBuildError(f"feature[{index}].description must be a string")
        if "group" in feature and not isinstance(feature["group"], str):
            raise ModBuildError(f"feature[{index}].group must be a string")
        if "default_enabled" in feature and not isinstance(feature["default_enabled"], bool):
            raise ModBuildError(f"feature[{index}].default_enabled must be boolean")
        unsupported = set(feature) - {"id", "name", "description", "group", "default_enabled"}
        if unsupported:
            raise ModBuildError(
                f"feature[{index}] contains unsupported fields: {', '.join(sorted(unsupported))}"
            )

    cheats = manifest.get("cheat")
    if not isinstance(cheats, list) or not cheats:
        raise ModBuildError(
            "this builder currently supports CodeBreaker cheat packages; add at least one [[cheat]]"
        )
    owned_features: set[str] = set()
    for index, value in enumerate(cheats, 1):
        cheat = _require_table(value, f"cheat[{index}]")
        feature_id = _require_string(cheat, "feature", f"cheat[{index}]")
        if feature_id not in feature_ids:
            raise ModBuildError(f"cheat[{index}] refers to unknown feature {feature_id!r}")
        if cheat.get("format") != "codebreaker":
            raise ModBuildError(f"cheat[{index}].format must be 'codebreaker'")
        codes = cheat.get("codes")
        if not isinstance(codes, list) or not codes:
            raise ModBuildError(f"cheat[{index}].codes must be a non-empty string array")
        for code in codes:
            if not isinstance(code, str) or not CODE_RE.fullmatch(code.strip()):
                raise ModBuildError(
                    f"cheat[{index}] has an invalid code line; expected 'XXXXXXXX YYYY'"
                )
        if set(cheat) - {"feature", "format", "codes"}:
            raise ModBuildError(f"cheat[{index}] contains unsupported fields")
        owned_features.add(feature_id)

    for feature in features:
        if feature["id"] not in owned_features:
            raise ModBuildError(
                f"feature {feature['id']!r} has no supported payload; "
                "plugin and asset overrides are not yet available to community packages"
            )
        if feature.get("default_enabled", False):
            raise ModBuildError(
                f"cheat feature {feature['id']!r} must default to disabled"
            )

    return manifest


def _collect_files(source: Path) -> list[Path]:
    if not source.is_dir():
        raise ModBuildError(f"source directory does not exist: {source}")
    files: list[Path] = []
    for entry in sorted(source.iterdir(), key=lambda item: item.name.lower()):
        if entry.is_symlink():
            raise ModBuildError(f"symbolic links are not allowed: {entry.name}")
        if entry.is_dir():
            raise ModBuildError(
                f"nested folders are not supported in this package format: {entry.name}"
            )
        if not entry.is_file():
            raise ModBuildError(f"unsupported filesystem entry: {entry.name}")
        if entry.name not in ALLOWED_FILES:
            raise ModBuildError(
                f"unsupported package file {entry.name!r}; only {', '.join(sorted(ALLOWED_FILES))} are accepted"
            )
        if entry.stat().st_size > MAX_DOC_BYTES and entry.name != "manifest.toml":
            raise ModBuildError(f"{entry.name} is larger than the 4 MiB documentation limit")
        files.append(entry)

    if not any(file.name == "manifest.toml" for file in files):
        raise ModBuildError("source folder must contain manifest.toml at its root")
    if len(files) > MAX_ARCHIVE_FILES:
        raise ModBuildError("package contains too many files")
    if sum(file.stat().st_size for file in files) > MAX_ARCHIVE_BYTES:
        raise ModBuildError("expanded package is larger than 256 MiB")
    return files


def build_package(source: Path, output: Path) -> tuple[str, list[str]]:
    source = source.resolve()
    output = output.resolve()
    files = _collect_files(source)
    manifest = _validate_manifest(source / "manifest.toml")
    if output.suffix.lower() != ".zip":
        raise ModBuildError("output filename must end in .zip")
    if output in (file.resolve() for file in files):
        raise ModBuildError("output ZIP cannot overwrite a source file")

    output.parent.mkdir(parents=True, exist_ok=True)
    temporary: Path | None = None
    try:
        with tempfile.NamedTemporaryFile(
            prefix=output.stem + ".", suffix=".tmp", dir=output.parent, delete=False
        ) as handle:
            temporary = Path(handle.name)
        with zipfile.ZipFile(
            temporary, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9
        ) as archive:
            for file in files:
                archive.write(file, arcname=file.name)
        if temporary.stat().st_size > MAX_ARCHIVE_BYTES:
            raise ModBuildError("compressed package is larger than 256 MiB")
        with zipfile.ZipFile(temporary, "r") as archive:
            bad_member = archive.testzip()
            if bad_member:
                raise ModBuildError(f"ZIP CRC verification failed for {bad_member}")
            names = archive.namelist()
            if names.count("manifest.toml") != 1 or any(
                Path(name).name != name or name.startswith(("/", "\\"))
                for name in names
            ):
                raise ModBuildError("generated ZIP failed its safe-path check")
        temporary.replace(output)
    except Exception:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
        raise

    package_id = manifest["id"]
    version = manifest["version"]
    return f"{package_id} {version}", [file.name for file in files]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", required=True, type=Path, help="folder containing manifest.toml")
    parser.add_argument("--output", required=True, type=Path, help="destination .zip file")
    args = parser.parse_args(argv)
    try:
        package, files = build_package(args.source, args.output)
    except (OSError, zipfile.BadZipFile, ModBuildError) as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 2
    print(f"Created {args.output} ({package})")
    print("Included: " + ", ".join(files))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
