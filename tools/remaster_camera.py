#!/usr/bin/env python3
"""Pure camera projection helpers for the experimental 2.5D remaster."""
from __future__ import annotations

import math


def camera_pitch_basis(pitch_degrees: float) -> tuple[float, float]:
    """Return terrain projection stretch/rise factors for a vertical pitch.

    Pitch is measured from straight down, matching the original field-view
    calibration. The valid interval excludes near-singular projections.
    """
    if not math.isfinite(pitch_degrees) or not 1.0 <= pitch_degrees <= 89.0:
        raise ValueError("camera pitch must be finite and between 1 and 89 degrees")
    pitch = math.radians(pitch_degrees)
    return 1.0 / math.cos(pitch), 1.0 / math.sin(pitch)
