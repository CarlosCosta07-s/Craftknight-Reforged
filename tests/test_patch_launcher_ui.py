import unittest

from tools.patch_launcher_ui import MARKER, MODS_NAVIGATION, PatchError, patch_source_text


class LauncherDashboardPatchTests(unittest.TestCase):
    def setUp(self):
        self.source = """#include <algorithm>
void draw_launcher_navigation(LauncherModel* m) {
            const int count = 1 + (m->mods ? 1 : 0) +
                              (launcher_model_custom_content_available(m) ? 1 : 0) +
                              (m->has_assist_tools ? 1 : 0) +
                              ((m->credits_text && m->credits_text[0]) ? 1 : 0);
            if (m->mods) {
                ImGui::SameLine(0, gap);
                if (rui_mods_button(launcher_model_can_open_mods(m),
                                    ui_text("Mods"), ImVec2(w, px(34))))
                    launcher_model_set_view(m, LNG_VIEW_MODS);
            }
}
void draw_dashboard(LauncherModel* m, const LauncherTheme& th, int logical_w) {
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    const LauncherPanel* game_p = find_composed(prof->panels_dashboard, "game", m);
    const LauncherPanel* ctrl_p = find_composed(prof->panels_dashboard, "controller", m);
    const LauncherPanel* save_p = find_composed(prof->panels_dashboard, "save", m);
    const LauncherPanel* tpak_p = find_composed(prof->panels_dashboard, "tpak", m);
    const LauncherPanel* ident_p = find_composed(prof->panels_dashboard, "identity", m);

    if (logical_w >= 820) {
        draw_original_layout();
    }
}
"""

    def test_adds_game_hub_branch_before_shared_layout(self):
        patched = patch_source_text(self.source)
        self.assertIn(MARKER, patched)
        self.assertIn('std::strcmp(prof->id, "gba") == 0', patched)
        self.assertIn("logical_w >= 980", patched)
        self.assertIn("available_w * 0.62f", patched)
        self.assertLess(patched.index(MARKER), patched.index("draw_original_layout()"))

    def test_preserves_community_mods_navigation_and_spacing(self):
        patched = patch_source_text(self.source)
        self.assertIn(MODS_NAVIGATION, patched)
        self.assertIn("(m->mods ? 1 : 0)", patched)
        self.assertIn("rui_mods_button", patched)
        self.assertIn("LNG_VIEW_MODS", patched)

    def test_patch_is_idempotent(self):
        once = patch_source_text(self.source)
        self.assertEqual(patch_source_text(once), once)

    def test_unknown_upstream_shape_fails_closed(self):
        with self.assertRaises(PatchError):
            patch_source_text("void draw_dashboard() { /* upstream changed */ }")

    def test_missing_panel_contract_fails_closed(self):
        incompatible = self.source.replace(
            '    const LauncherPanel* ctrl_p = find_composed(prof->panels_dashboard, "controller", m);', ""
        )
        with self.assertRaises(PatchError):
            patch_source_text(incompatible)

    def test_missing_mods_navigation_fails_closed(self):
        incompatible = self.source.replace(MODS_NAVIGATION, "")
        with self.assertRaises(PatchError):
            patch_source_text(incompatible)


    def test_details_column_preserves_optional_panel_order(self):
        patched = patch_source_text(self.source)
        controller = patched.index("if (!m->lock_device) ctrl_p->draw(m, &th);")
        tpak = patched.index("if (tpak_p)", controller)
        identity = patched.index("if (ident_p)", tpak)
        save = patched.index("if (save_p)", identity)
        close = patched.index("end_container();", save)
        self.assertLess(controller, tpak)
        self.assertLess(tpak, identity)
        self.assertLess(identity, save)
        self.assertLess(save, close)

    def test_wide_layout_reserves_a_minimum_details_column(self):
        patched = patch_source_text(self.source)
        self.assertIn("const float minimum_details_w = px(350.0f);", patched)
        self.assertIn(
            "if (available_w - hero_w - gap < minimum_details_w)", patched
        )
        self.assertIn(
            "hero_w = available_w - gap - minimum_details_w;", patched
        )

    def test_locked_device_hides_only_controller_configuration(self):
        patched = patch_source_text(self.source)
        details_start = patched.index('begin_container("craftknight_game_details"')
        details_end = patched.index("end_container();", details_start)
        details = patched[details_start:details_end]
        self.assertIn("if (!m->lock_device) ctrl_p->draw(m, &th);", details)
        self.assertIn("if (tpak_p)", details)
        self.assertIn("if (ident_p)", details)
        self.assertIn("if (save_p)", details)

    def test_dashboard_children_fill_available_height(self):
        patched = patch_source_text(self.source)
        self.assertIn('ImVec2(hero_w, 0.0f)', patched)
        self.assertIn('ImVec2(0, 0.0f)', patched)


if __name__ == "__main__":
    unittest.main()
