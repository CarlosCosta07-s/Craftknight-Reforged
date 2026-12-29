import re
import unittest
from pathlib import Path


class PCControlCatalogTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = Path(__file__).resolve().parents[1]
        cls.source = (root / "src" / "settings_menu.cpp").read_text(encoding="utf-8")

    def test_dpad_directions_can_be_remapped(self):
        match = re.search(r"constexpr Button kMovementButtons\[\] = \{(.*?)\};", self.source, re.S)
        self.assertIsNotNone(match)
        bindings = re.findall(r'\{\s*"[^"]+"\s*,\s*(\d+)\s*\}', match.group(1))
        self.assertEqual({int(bit) for bit in bindings}, {4, 5, 6, 7})

    def test_movement_tab_is_reachable_and_uses_the_same_binding_ui(self):
        self.assertIn('kTabs[5] = {"Game", "Video & Audio", "Controls", "Gameplay", "Movement"}', self.source)
        self.assertIn("tab = (tab + 5) % 5;", self.source)
        self.assertIn("tab == 2 || tab == 4", self.source)
        self.assertIn("movement_rows()", self.source)
        self.assertIn("host::bind_key(g_listen_bit, in.key);", self.source)
        self.assertIn("host::bind_pad_button(g_listen_bit, in.button);", self.source)


    def test_analog_stick_axes_are_accepted_for_gamepad_remapping(self):
        self.assertIn(
            "in.axis >= SDL_CONTROLLER_AXIS_LEFTX && in.axis < SDL_CONTROLLER_AXIS_MAX",
            self.source,
        )
        self.assertNotIn("in.axis >= 4", self.source)
        self.assertIn(
            "host::bind_pad_axis(g_listen_bit, in.axis, in.axis_direction);",
            self.source,
        )


    def test_mouse_wheel_navigates_regular_rows_and_adjusts_sliders(self):
        self.assertIn("if (in.wheel && hovered >= 0) {", self.source)
        self.assertIn("std::clamp(in.wheel, -12, 12)", self.source)
        self.assertIn("r.adjust(wheel_direction);", self.source)
        self.assertNotIn("for (int step = 0; step < wheel_steps; ++step) r.adjust", self.source)
        self.assertIn("const int row_direction = -wheel_direction;", self.source)
        self.assertIn("g_row = (g_row + n + row_direction) % n;", self.source)
        self.assertIn("g_reset_confirm_frames = 0;", self.source)

    def test_reset_to_default_controls_requires_second_confirmation(self):
        row_start = self.source.index('Row d{"Restore default controls"')
        action_start = self.source.index("d.activate = [] {", row_start)
        action_end = self.source.index("\n    };", action_start)
        action = self.source[action_start:action_end]
        self.assertIn("if (g_reset_confirm_frames > 0)", action)
        self.assertIn("host::reset_bindings();", action)
        self.assertIn("g_reset_confirm_frames = 180;", action)
        self.assertIn('g_reset_confirm_frames > 0 ? "Confirm" : "Reset"', self.source)


if __name__ == "__main__":
    unittest.main()
