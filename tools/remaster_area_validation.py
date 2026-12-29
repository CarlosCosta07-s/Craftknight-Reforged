#!/usr/bin/env python3
"""Validate hand-authored 2.5D relief profiles before scene reconstruction."""
from __future__ import annotations

import json
import math
import re
from pathlib import Path
from typing import Any

_NAME = re.compile(r"^[A-Za-z][A-Za-z0-9_-]{0,63}$")
_REGION_FIELDS = {
    "cliff": {"name", "x", "y", "kind", "top", "bottom"},
    "ramp": {"name", "x", "y", "kind", "top", "bottom", "height"},
    "hanging": {"name", "x", "y", "kind", "top"},
    "blend": {"name", "x", "y", "kind", "from", "to"},
}


class AreaValidationError(ValueError):
    """Raised when a remaster area profile is ambiguous or unsafe to build."""


def _finite_number(value: Any, label: str) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise AreaValidationError(f"{label} must be a number")
    result = float(value)
    if not math.isfinite(result):
        raise AreaValidationError(f"{label} must be finite")
    return result


def _pixel_pair(value: Any, label: str) -> tuple[int, int]:
    if not isinstance(value, list) or len(value) != 2:
        raise AreaValidationError(f"{label} must contain exactly two pixel coordinates")
    coordinates: list[int] = []
    for index, component in enumerate(value):
        if isinstance(component, bool) or not isinstance(component, int):
            raise AreaValidationError(f"{label}[{index}] must be an integer pixel coordinate")
        if component < 0:
            raise AreaValidationError(f"{label}[{index}] cannot be negative")
        coordinates.append(component)
    return coordinates[0], coordinates[1]


def validate_area_config(config: Any) -> dict[str, Any]:
    """Validate a complete area profile and return it unchanged.

    Height regions are rectangles and the current scene builder selects the
    first matching region. Overlaps are therefore rejected rather than being
    resolved by accidental JSON ordering.
    """
    if not isinstance(config, dict):
        raise AreaValidationError("area profile root must be a JSON object")
    if "tree_sample" not in config or "heights" not in config:
        raise AreaValidationError("area profile requires tree_sample and heights")
    _pixel_pair(config["tree_sample"], "tree_sample")

    regions = config["heights"]
    if not isinstance(regions, list) or not regions:
        raise AreaValidationError("heights must be a non-empty array")
    if len(regions) > 1024:
        raise AreaValidationError("area profile cannot contain more than 1024 height regions")

    by_name: dict[str, dict[str, Any]] = {}
    bounds: dict[str, tuple[float, float, float, float]] = {}
    for index, region in enumerate(regions):
        label = f"heights[{index}]"
        if not isinstance(region, dict):
            raise AreaValidationError(f"{label} must be an object")
        name = region.get("name")
        kind = region.get("kind")
        if not isinstance(name, str) or not _NAME.fullmatch(name):
            raise AreaValidationError(f"{label}.name must be a short identifier")
        if name in by_name:
            raise AreaValidationError(f"duplicate height region name: {name}")
        if kind not in _REGION_FIELDS:
            raise AreaValidationError(f"{label}.kind must be one of cliff, ramp, hanging, blend")
        missing = _REGION_FIELDS[kind] - region.keys()
        unexpected = region.keys() - _REGION_FIELDS[kind]
        if missing:
            raise AreaValidationError(f"{label} is missing fields: {', '.join(sorted(missing))}")
        if unexpected:
            raise AreaValidationError(f"{label} contains unsupported fields: {', '.join(sorted(unexpected))}")

        x0, x1 = _pixel_pair(region["x"], f"{label}.x")
        y0, y1 = _pixel_pair(region["y"], f"{label}.y")
        if x0 >= x1 or y0 >= y1:
            raise AreaValidationError(f"{label}.x and .y ranges must have positive size")
        bounds[name] = (float(x0), float(y0), float(x1), float(y1))
        by_name[name] = region

        if kind in {"cliff", "ramp"}:
            top = _finite_number(region["top"], f"{label}.top")
            bottom = _finite_number(region["bottom"], f"{label}.bottom")
            if not y0 <= top < bottom <= y1:
                raise AreaValidationError(f"{label} requires y0 <= top < bottom <= y1")
        elif kind == "hanging":
            top = _finite_number(region["top"], f"{label}.top")
            if not y0 <= top < y1:
                raise AreaValidationError(f"{label}.top must be inside the region's y range")
        elif kind == "ramp":
            # Kept explicit below for readability if the supported kinds grow.
            pass

        if kind == "ramp":
            height = _finite_number(region["height"], f"{label}.height")
            if height <= 0.0:
                raise AreaValidationError(f"{label}.height must be greater than zero")
        elif kind == "blend":
            for endpoint in ("from", "to"):
                target = region[endpoint]
                if not isinstance(target, str) or not _NAME.fullmatch(target):
                    raise AreaValidationError(f"{label}.{endpoint} must name a height region")

    # A first-match lookup cannot represent overlapping region rectangles
    # unambiguously. Shared boundaries are fine; positive-area overlap is not.
    names = list(by_name)
    for index, left_name in enumerate(names):
        lx0, ly0, lx1, ly1 = bounds[left_name]
        for right_name in names[index + 1:]:
            rx0, ry0, rx1, ry1 = bounds[right_name]
            if max(lx0, rx0) < min(lx1, rx1) and max(ly0, ry0) < min(ly1, ry1):
                raise AreaValidationError(
                    f"height regions {left_name!r} and {right_name!r} overlap"
                )

    for region in regions:
        if region["kind"] == "blend":
            for endpoint in ("from", "to"):
                if region[endpoint] not in by_name:
                    raise AreaValidationError(
                        f"blend region {region['name']!r} references missing region "
                        f"{region[endpoint]!r}"
                    )
                if region[endpoint] == region["name"]:
                    raise AreaValidationError(
                        f"blend region {region['name']!r} cannot reference itself"
                    )

    # Detect indirect blend cycles before Heights.level() can recurse at render time.
    visiting: set[str] = set()
    visited: set[str] = set()

    def visit(name: str) -> None:
        if name in visiting:
            raise AreaValidationError(f"cyclic blend dependency involving region {name!r}")
        if name in visited:
            return
        visiting.add(name)
        region = by_name[name]
        if region["kind"] == "blend":
            visit(region["from"])
            visit(region["to"])
        visiting.remove(name)
        visited.add(name)

    for name in by_name:
        visit(name)

    return config


def load_area_config(path: str | Path) -> dict[str, Any]:
    """Read and validate a JSON area profile from disk."""
    source = Path(path)
    try:
        with source.open("r", encoding="utf-8") as stream:
            config = json.load(stream)
    except OSError as exc:
        raise AreaValidationError(f"cannot read area profile {source}: {exc}") from exc
    except json.JSONDecodeError as exc:
        raise AreaValidationError(
            f"invalid JSON in area profile {source} at line {exc.lineno}, column {exc.colno}"
        ) from exc
    return validate_area_config(config)
