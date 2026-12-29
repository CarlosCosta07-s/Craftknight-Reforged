import unittest
from pathlib import Path


class CommunityModsMenuContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = Path(__file__).resolve().parents[1]
        cls.command = (root / "src" / "command_menu.cpp").read_text(encoding="utf-8")
        cls.menu = (root / "src" / "community_mods_menu.cpp").read_text(encoding="utf-8")
        cls.main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
        cls.cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")

    def test_command_menu_exposes_pc_only_community_entry(self):
        self.assertIn("constexpr int kEntries = 11;", self.command)
        self.assertIn('{"Community Mods", 0, -1, 586', self.command)
        self.assertIn("if (kMenu[entry].page == 0) return false;", self.command)
        self.assertIn("open_community_mods_menu();", self.command)

    def test_manager_uses_the_shared_launcher_feature_provider(self):
        self.assertIn("gba_mod_runtime_launcher_provider_c()", self.menu)
        self.assertIn("p->feature_count", self.menu)
        self.assertIn("p->feature_get", self.menu)
        self.assertIn("p->feature_enable", self.menu)
        self.assertIn('p->commit(p->ctx, "")', self.menu)
        self.assertIn("gba_mod_runtime_activate_plugins_c();", self.menu)

    def test_manager_displays_engine_validation_diagnostics(self):
        self.assertIn("p->diagnostic_count", self.menu)
        self.assertIn("p->diagnostic_get", self.menu)
        self.assertIn("RecompLauncherCModDiagnostic diagnostic", self.menu)
        self.assertIn("diagnostic.resource + \": \" + diagnostic.message", self.menu)
        self.assertIn("feature.diagnostics.size()", self.menu)

    def test_save_changing_features_require_engine_warning_confirmation(self):
        self.assertIn("source.toggle_warning", self.menu)
        self.assertIn("item.toggle_warning = source.toggle_warning;", self.menu)
        self.assertIn("if (!feature.toggle_warning.empty())", self.menu)
        self.assertIn("void resolve_toggle_confirmation(bool accept)", self.menu)
        self.assertIn("CONFIRM COMMUNITY MOD", self.menu)
        self.assertIn("g_confirm_warning", self.menu)
        self.assertIn("if (g_confirm_open)", self.menu)

    def test_discarding_unapplied_changes_requires_confirmation(self):
        self.assertIn("void discard_changes();", self.menu)
        self.assertIn("void request_discard()", self.menu)
        self.assertIn("if (!g_dirty)", self.menu)
        self.assertIn("g_confirm_discard = true;", self.menu)
        self.assertIn("DISCARD UNSAVED CHANGES", self.menu)
        self.assertIn("Pending community mod changes were kept.", self.menu)
        self.assertIn("request_discard();", self.menu)

    def test_pending_changes_can_be_discarded(self):
        self.assertIn("void discard_changes()", self.menu)
        self.assertIn("g_original", self.menu)
        self.assertIn("g_visible = false;", self.menu)
        self.assertIn("if (g_resume_block) {", self.menu)
        self.assertLess(self.menu.index("if (g_resume_block) {"), self.menu.index("return g_previous_input ? g_previous_input(info)"))
        self.assertIn("void apply_changes()", self.menu)

    def test_untrusted_package_text_is_bounded_to_panel_geometry(self):
        self.assertIn("std::string fit_text(std::string value, int px, int width)", self.menu)
        self.assertIn("std::vector<std::string> bounded_lines(", self.menu)
        self.assertIn("ui::text_width(candidate, px) <= width", self.menu)
        self.assertIn("last += \"...\";", self.menu)
        self.assertIn("draw_bounded_paragraph(842, 292, 354, 20, 24, 3", self.menu)
        self.assertIn("fit_text(message, 16, 354)", self.menu)
        self.assertIn("draw_bounded_paragraph(218, 300, 844, 23, 34, 4", self.menu)
        self.assertIn("fit_text(g_status, 20, 738)", self.menu)

    def test_package_removal_requires_disabled_features_and_confirmation(self):
        self.assertIn("p->package_get", self.menu)
        self.assertIn("p->remove_package", self.menu)
        self.assertIn("if (g_dirty)", self.menu)
        self.assertIn("if (package.enabled)", self.menu)
        self.assertIn("current.version != version", self.menu)
        self.assertIn("current.enabled", self.menu)
        self.assertIn("fit_text(feature.name, 29, 640)", self.menu)
        self.assertIn("g_confirm_remove = true;", self.menu)
        self.assertIn("kSelect = 4", self.menu)
        self.assertIn("if (down & kSelect)", self.menu)
        self.assertIn("ui::key_name(2) + \" / Remove package\"", self.menu)
        self.assertIn("Remove package", self.menu)
        self.assertIn("p->commit(p->ctx, \"\")", self.menu)
        self.assertIn("gba_mod_runtime_activate_plugins_c();", self.menu)
        self.assertIn("Package removal cancelled.", self.menu)

    def test_overlay_is_chained_after_options(self):
        self.assertIn("configure_community_mods_menu(opts);", self.main)
        self.assertIn("g_previous_overlay = opts.host_overlay;", self.menu)
        self.assertIn("g_previous_input = opts.input_frame;", self.menu)
        self.assertIn("opts.host_overlay = draw;", self.menu)

    def test_manager_is_compiled_into_native_game_target(self):
        self.assertIn("src/community_mods_menu.cpp", self.cmake)
        self.assertIn('"\u0024{RECOMP_UI_ROOT}/src"', self.cmake)
        self.assertIn('"\u0024{GBARECOMP_ROOT}/src/runtime"', self.cmake)


if __name__ == "__main__":
    unittest.main()
