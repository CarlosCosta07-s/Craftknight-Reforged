from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]


class BuildModeIsolationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        cls.original_main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")
        cls.remaster_main = (ROOT / "src/remaster/main.cpp").read_text(encoding="utf-8")
        cls.shared_config = (ROOT / "src/game_config.cpp").read_text(encoding="utf-8")
        cls.build_script = (ROOT / "build.sh").read_text(encoding="utf-8")

    def target_block(self, target):
        match = re.search(
            rf"gbarecomp_add_game\({re.escape(target)}(.*?)\)",
            self.cmake,
            flags=re.DOTALL,
        )
        self.assertIsNotNone(match, f"Missing target {target}")
        return match.group(1)

    def test_stable_target_does_not_compile_remaster_modules(self):
        stable = self.target_block("CraftknightReforged")
        self.assertNotIn("src/remaster", stable)
        self.assertNotIn("remaster_mode", stable)
        self.assertNotIn("configure_remaster_mode", self.original_main)

    def test_remaster_is_a_distinct_opt_in_target(self):
        self.assertRegex(
            self.cmake,
            r'option\(CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_APP\s+"[^"]+"\s+OFF\)',
        )
        remaster = self.target_block("CraftknightRemaster")
        self.assertIn("src/remaster/main.cpp", remaster)
        self.assertIn("src/remaster/host/remaster_mode.cpp", remaster)
        self.assertIn("src/remaster/field_runtime.cpp", remaster)
        self.assertIn("configure_remaster_mode", self.remaster_main)

    def test_both_executables_use_one_shared_title_configuration(self):
        self.assertIn("src/game_config.cpp", self.target_block("CraftknightReforged"))
        self.assertIn("src/game_config.cpp", self.target_block("CraftknightRemaster"))
        self.assertNotIn("configure_remaster_mode", self.shared_config)

    def test_regular_build_keeps_original_mode_as_default(self):
        self.assertIn("BUILD_TARGETS=(CraftknightReforged)", self.build_script)
        self.assertIn('case "${BUILD_REMASTER:-0}" in', self.build_script)
        self.assertIn("BUILD_TARGETS=(CraftknightRemaster)", self.build_script)

    def test_build_script_can_produce_both_separate_executables(self):
        self.assertIn("both)", self.build_script)
        self.assertIn(
            "BUILD_TARGETS=(CraftknightReforged CraftknightRemaster)",
            self.build_script,
        )
        self.assertIn(
            "-DCRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_APP=$REMASTER_APP",
            self.build_script,
        )

    def test_remaster_application_keeps_the_same_launcher_identity(self):
        self.assertIn(
            "target_sources(CraftknightRemaster_launcher PRIVATE",
            self.cmake,
        )
        self.assertIn(
            "CRAFTKNIGHT_GAME_HUB_LAYOUT=1",
            self.cmake,
        )

    def test_rom_and_decoded_assets_are_ignored(self):
        ignored = (ROOT / ".gitignore").read_text(encoding="utf-8")
        self.assertIn("roms/", ignored)
        self.assertIn("*.gba", ignored)
        self.assertIn("build*/", ignored)


if __name__ == "__main__":
    unittest.main()
