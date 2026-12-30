import unittest
from pathlib import Path


class CharacterStatusMenuContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = Path(__file__).resolve().parents[1]
        cls.command = (root / "src" / "command_menu.cpp").read_text(encoding="utf-8")

    def test_status_entry_opens_the_pc_page_without_advancing_the_guest_menu(self):
        self.assertIn('{"Status", 1, 5, 514, "View your name, battle attributes, experience and money."}', self.command)
        self.assertIn("else if (g_selected == 8)", self.command)
        self.assertIn("g_status_visible = true;", self.command)
        self.assertIn("if (!g_status_visible) steer(page);", self.command)

    def test_profile_uses_only_values_already_read_by_command(self):
        for expression in (
            "guest_string(kCharacter + 4, 10)",
            "bus_read_u16(kCharacter + 0x22)",
            "bus_read_u16(kCharacter + 0x2C)",
            "bus_read_u16(kCharacter + 0x36)",
            "bus_read_u32(kCharacter + 0x4C)",
            "bus_read_u32(kCharacter + 0x50)",
            "guest_string(kPlace, 40)",
            "bus_read_u32(kMoney)",
        ):
            self.assertIn(expression, self.command)
        self.assertNotIn("bus_write_", self.command)

    def test_profile_uses_the_shared_menu_visual_system(self):
        self.assertIn("void compose_status()", self.command)
        for component in (
            "ui::background()",
            'ui::title(40, 46, "STATUS")',
            "ui::panel(",
            "ui::framed(",
            "ui::cutout(",
            "ui::meter(",
            "ui::hint(",
            "ui::present(overlay)",
        ):
            self.assertIn(component, self.command)
        self.assertIn("if (g_status_visible) compose_status();", self.command)

    def test_profile_can_be_closed_without_changing_game_state(self):
        self.assertIn("(down & (kB | kStart)) || mouse.right || footer_click", self.command)
        self.assertIn("g_status_visible = false;", self.command)


if __name__ == "__main__":
    unittest.main()
