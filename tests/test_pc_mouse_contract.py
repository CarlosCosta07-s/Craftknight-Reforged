import unittest
from pathlib import Path


class PCMouseNavigationContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = Path(__file__).resolve().parents[1]
        cls.mouse = (root / "src" / "mouse_menu.cpp").read_text(encoding="utf-8")
        cls.ui = (root / "src" / "ui" / "ui_kit.cpp").read_text(encoding="utf-8")

    def test_wheel_steps_are_queued_and_consumed_gradually(self):
        self.assertIn("int g_scroll_remaining = 0;", self.mouse)
        self.assertIn("std::clamp(mouse.wheel, -12, 12)", self.mouse)
        self.assertIn("std::clamp(g_scroll_remaining - delta, -24, 24)", self.mouse)
        self.assertIn("ready && g_target < 0 && g_scroll_remaining != 0", self.mouse)
        self.assertIn("press(down ? kDown : kUp);", self.mouse)

    def test_pointer_selection_cancels_queued_scroll(self):
        self.assertIn("if (mouse.moved && hovered >= 0) {\n        g_scroll_remaining = 0;", self.mouse)
        self.assertIn("if (mouse.left) {\n        g_scroll_remaining = 0;", self.mouse)

    def test_flipped_wheel_direction_is_respected(self):
        self.assertIn("SDL_MOUSEWHEEL_FLIPPED", self.ui)
        self.assertIn("direction * e->wheel.y", self.ui)


if __name__ == "__main__":
    unittest.main()
