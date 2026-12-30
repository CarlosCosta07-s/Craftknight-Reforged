import unittest
from pathlib import Path


class CommunityModsMenuContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = Path(__file__).resolve().parents[1]
        cls.command = (root / "src" / "command_menu.cpp").read_text(encoding="utf-8")
        cls.menu = (root / "src" / "community_mods_menu.cpp").read_text(encoding="utf-8")
        cls.main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
        cls.game_config = (root / "src" / "game_config.cpp").read_text(encoding="utf-8")
        cls.remaster_main = (root / "src" / "remaster" / "main.cpp").read_text(encoding="utf-8")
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
        self.assertIn("fit_text(g_status, 18, 520)", self.menu)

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

    def test_in_game_import_uses_portable_picker_and_runtime_provider(self):
        self.assertIn('#include "common/launcher_files.h"', self.menu)
        self.assertIn("launcher_try_pick_file(", self.menu)
        self.assertIn('"*.zip"', self.menu)
        self.assertIn('"*.gbamod"', self.menu)
        self.assertIn("p->install_archive(p->ctx, archive_path)", self.menu)
        self.assertIn("feature.id.c_str(), 0", self.menu)
        self.assertIn("kInstallPackageScancode", self.menu)
        self.assertIn("I / Import ZIP", self.menu)
        self.assertIn("if (g_dirty)", self.menu)

    def test_import_shortcut_cannot_bypass_open_confirmation(self):
        self.assertLess(
            self.menu.index("if (g_confirm_open)"),
            self.menu.index("if (mouse.key == kInstallPackageScancode)"),
        )
        self.assertIn('fit_text(g_status.empty() ? "Unsaved mod selections" : g_status', self.menu)

    def test_engine_patch_accepts_zip_and_legacy_gbamod(self):
        root = Path(__file__).resolve().parents[1]
        patch = (root / "patches" / "0008-native-pc-feature-runtime.patch").read_text(encoding="utf-8")
        self.assertIn('archive.extension() != ".gbamod" &&', patch)
        self.assertIn('archive.extension() != ".zip"', patch)
        self.assertIn('    ".zip",', patch)
        self.assertIn('    "Community mod package (.zip)",', patch)
        self.assertIn('set_error(error, "Community mod archives must use .zip or .gbamod");', patch)

    def test_feature_options_use_engine_typed_option_provider(self):
        self.assertIn("p->feature_option_get", self.menu)
        self.assertIn("p->feature_choice_get", self.menu)
        self.assertIn("p->feature_set_option", self.menu)
        self.assertIn("RECOMP_MOD_OPTION_BOOLEAN", self.menu)
        self.assertIn("RECOMP_MOD_OPTION_CHOICE", self.menu)
        self.assertIn("RECOMP_MOD_OPTION_INTEGER", self.menu)
        self.assertIn("option.min_value", self.menu)
        self.assertIn("option.max_value", self.menu)
        self.assertIn("option.step", self.menu)
        self.assertIn("const std::uint64_t span", self.menu)
        self.assertIn("offset % step != 0", self.menu)
        self.assertIn("aligned_maximum", self.menu)
        self.assertIn("FEATURE OPTIONS", self.menu)
        self.assertIn("kConfigureOptionsScancode", self.menu)
        self.assertIn("C / Configure", self.menu)
        self.assertIn("LEFT/RIGHT change", self.menu)
        self.assertIn('ui::text(1109, y, 19, "+",', self.menu)

    def test_discard_restores_option_values_as_well_as_feature_states(self):
        self.assertIn("std::vector<SavedOption> g_original_options", self.menu)
        self.assertIn("read_all_option_values()", self.menu)
        self.assertIn("g_original_options.clear();", self.menu)
        self.assertIn("option.option.value", self.menu)
        self.assertIn("for (const SavedOption& option : g_original_options)", self.menu)
        self.assertIn("option.option_id.c_str(), option.value.c_str()", self.menu)
        self.assertIn("const std::vector<SavedOption> staged_options", self.menu)
        self.assertIn("The staged values were kept.", self.menu)

    def test_overlay_is_chained_after_options_in_shared_game_config(self):
        # Both executable entry points delegate to the same native title setup.
        self.assertIn("craftknight::configure_game_options(opts, mobile);", self.main)
        self.assertIn("configure_community_mods_menu(opts);", self.game_config)
        self.assertIn("configure_command_menu(opts);", self.game_config)
        self.assertIn("configure_settings_menu(opts);", self.game_config)
        self.assertIn("craftknight::configure_game_options(opts, mobile);", self.remaster_main)
        self.assertIn("configure_remaster_mode(opts);", self.remaster_main)
        self.assertIn("g_previous_overlay = opts.host_overlay;", self.menu)
        self.assertIn("g_previous_input = opts.input_frame;", self.menu)
        self.assertIn("opts.host_overlay = draw;", self.menu)

    def test_manager_is_compiled_into_native_game_target(self):
        self.assertIn("src/community_mods_menu.cpp", self.cmake)
        self.assertIn('"\u0024{RECOMP_UI_ROOT}/src"', self.cmake)
        self.assertIn('"\u0024{GBARECOMP_ROOT}/src/runtime"', self.cmake)


if __name__ == "__main__":
    unittest.main()
