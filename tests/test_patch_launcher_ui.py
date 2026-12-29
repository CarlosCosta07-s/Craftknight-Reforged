import unittest

from tools.patch_launcher_ui import MARKER, PatchError, patch_source_text


class LauncherDashboardPatchTests(unittest.TestCase):
    def setUp(self):
        self.source = """#include <algorithm>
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

    def test_dashboard_children_fill_available_height(self):
        patched = patch_source_text(self.source)
        self.assertIn('ImVec2(hero_w, 0.0f)', patched)
        self.assertIn('ImVec2(0, 0.0f)', patched)


if __name__ == "__main__":
    unittest.main()
