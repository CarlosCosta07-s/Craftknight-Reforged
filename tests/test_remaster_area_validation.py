from __future__ import annotations

import copy
import unittest
from pathlib import Path

from tools.remaster_area_validation import (
    AreaValidationError,
    load_area_config,
    validate_area_config,
)


ROOT = Path(__file__).resolve().parents[1]


def valid_profile():
    return {
        "comment": "minimal deterministic test profile",
        "tree_sample": [20, 30],
        "heights": [
            {"name": "cliff", "x": [0, 10], "y": [0, 20],
             "kind": "cliff", "top": 5, "bottom": 20},
            {"name": "ramp", "x": [10, 20], "y": [0, 20],
             "kind": "ramp", "top": 5, "bottom": 20, "height": 8},
            {"name": "side", "x": [20, 30], "y": [0, 20],
             "kind": "blend", "from": "cliff", "to": "ramp"},
        ],
    }


class RemasterAreaValidationTests(unittest.TestCase):
    def test_checked_in_field_profile_is_valid(self):
        profile = load_area_config(ROOT / "tools" / "remaster_areas" / "field-start.json")
        self.assertEqual(profile["tree_sample"], [256, 300])
        self.assertEqual(len(profile["heights"]), 4)

    def test_accepts_a_valid_profile_without_mutating_it(self):
        profile = valid_profile()
        original = copy.deepcopy(profile)
        self.assertEqual(validate_area_config(profile), original)

    def test_rejects_duplicate_names(self):
        profile = valid_profile()
        profile["heights"][1]["name"] = "cliff"
        with self.assertRaisesRegex(AreaValidationError, "duplicate"):
            validate_area_config(profile)

    def test_rejects_zero_width_or_reversed_regions(self):
        profile = valid_profile()
        profile["heights"][0]["x"] = [10, 10]
        with self.assertRaisesRegex(AreaValidationError, "positive size"):
            validate_area_config(profile)

    def test_rejects_overlapping_regions(self):
        profile = valid_profile()
        profile["heights"][1]["x"] = [9, 20]
        with self.assertRaisesRegex(AreaValidationError, "overlap"):
            validate_area_config(profile)

    def test_rejects_zero_height_ramps(self):
        profile = valid_profile()
        profile["heights"][1]["height"] = 0
        with self.assertRaisesRegex(AreaValidationError, "greater than zero"):
            validate_area_config(profile)

    def test_rejects_degenerate_ramp_run(self):
        profile = valid_profile()
        profile["heights"][1]["top"] = 20
        with self.assertRaisesRegex(AreaValidationError, "top < bottom"):
            validate_area_config(profile)

    def test_rejects_unknown_region_kinds(self):
        profile = valid_profile()
        profile["heights"][0]["kind"] = "unknown"
        with self.assertRaisesRegex(AreaValidationError, "kind"):
            validate_area_config(profile)

    def test_rejects_non_string_region_kind(self):
        profile = valid_profile()
        profile["heights"][0]["kind"] = []
        with self.assertRaisesRegex(AreaValidationError, "kind"):
            validate_area_config(profile)

    def test_rejects_missing_blend_references(self):
        profile = valid_profile()
        profile["heights"][2]["from"] = "missing"
        with self.assertRaisesRegex(AreaValidationError, "references missing"):
            validate_area_config(profile)

    def test_rejects_cyclic_blend_dependencies(self):
        profile = valid_profile()
        profile["heights"][2]["to"] = "side2"
        profile["heights"].append({
            "name": "side2", "x": [30, 40], "y": [0, 20],
            "kind": "blend", "from": "side", "to": "ramp",
        })
        with self.assertRaisesRegex(AreaValidationError, "cyclic"):
            validate_area_config(profile)

    def test_camera_pitch_changes_both_projection_factors(self):
        from tools.remaster_camera import camera_pitch_basis

        stretch_40, rise_40 = camera_pitch_basis(40.0)
        stretch_60, rise_60 = camera_pitch_basis(60.0)
        self.assertNotAlmostEqual(stretch_40, stretch_60)
        self.assertNotAlmostEqual(rise_40, rise_60)

    def test_camera_pitch_rejects_singular_or_non_finite_values(self):
        from tools.remaster_camera import camera_pitch_basis

        for pitch in (0.0, 90.0, float("nan"), float("inf")):
            with self.subTest(pitch=pitch):
                with self.assertRaisesRegex(ValueError, "between 1 and 89"):
                    camera_pitch_basis(pitch)

    def test_rejects_non_finite_values(self):
        profile = valid_profile()
        profile["heights"][1]["height"] = float("nan")
        with self.assertRaisesRegex(AreaValidationError, "finite"):
            validate_area_config(profile)

    def test_rejects_non_integer_tree_sample(self):
        profile = valid_profile()
        profile["tree_sample"] = [20.5, 30]
        with self.assertRaisesRegex(AreaValidationError, "integer pixel"):
            validate_area_config(profile)

    def test_rejects_hanging_top_outside_region(self):
        profile = valid_profile()
        profile["heights"].append({
            "name": "ledge", "x": [30, 40], "y": [0, 20],
            "kind": "hanging", "top": 20,
        })
        with self.assertRaisesRegex(AreaValidationError, "inside the region"):
            validate_area_config(profile)

    def test_rejects_non_object_profile_root(self):
        with self.assertRaisesRegex(AreaValidationError, "JSON object"):
            validate_area_config([])


if __name__ == "__main__":
    unittest.main()
