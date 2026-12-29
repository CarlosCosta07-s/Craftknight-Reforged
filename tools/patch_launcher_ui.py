#!/usr/bin/env python3
"""Create the Craftknight-specific dashboard composition from the pinned recomp-ui renderer.

The source checkout is never edited. CMake builds a generated copy so the
upstream submodule remains clean and reproducible.
"""
from __future__ import annotations

import argparse
from pathlib import Path


MARKER = "// CRAFTKNIGHT_GAME_HUB_LAYOUT_BEGIN"

# This title's options are implemented in-game. Keep the shared renderer's
# Mods support for other ports, but do not expose its Mods page in this build.
MODS_NAVIGATION = """            if (m->mods) {
                ImGui::SameLine(0, gap);
                if (rui_mods_button(launcher_model_can_open_mods(m),
                                    ui_text("Mods"), ImVec2(w, px(34))))
                    launcher_model_set_view(m, LNG_VIEW_MODS);
            }"""

DASHBOARD_NAV_COUNT = """            const int count = 1 + (m->mods ? 1 : 0) +
                              (launcher_model_custom_content_available(m) ? 1 : 0) +
                              (m->has_assist_tools ? 1 : 0) +
                              ((m->credits_text && m->credits_text[0]) ? 1 : 0);"""

DASHBOARD_INSERT = r"""
#if defined(CRAFTKNIGHT_GAME_HUB_LAYOUT)
    // Keep the shared launcher's model and callbacks, but give this GBA title
    // a game-detail layout: larger cover/game card on the left, player setup
    // and optional system cards on the right. Other profiles and narrow
    // windows continue through the upstream composition below.
    if (prof && prof->id && std::strcmp(prof->id, "gba") == 0 &&
        logical_w >= 980 && game_p && ctrl_p) {
        const float available_w = ImGui::GetContentRegionAvail().x;
        const float gap = px(18.0f);
        const float minimum_details_w = px(350.0f);
        float hero_w = std::clamp(available_w * 0.62f, px(520.0f), px(760.0f));
        if (available_w - hero_w - gap < minimum_details_w)
            hero_w = available_w - gap - minimum_details_w;

        g_game_fill_h = true;
        begin_container("craftknight_game_hero", ImVec2(hero_w, 0.0f));
        game_p->draw(m, &th);
        end_container();
        g_game_fill_h = false;

        ImGui::SameLine(0, gap);
        begin_container("craftknight_game_details", ImVec2(0, 0.0f));
        if (!m->lock_device) ctrl_p->draw(m, &th);
        if (tpak_p) {
            ImGui::Dummy(ImVec2(0, gap));
            tpak_p->draw(m, &th);
        }
        if (ident_p) {
            ImGui::Dummy(ImVec2(0, gap));
            ident_p->draw(m, &th);
        }
        if (save_p) {
            ImGui::Dummy(ImVec2(0, gap));
            save_p->draw(m, &th);
        }
        end_container();
        return;
    }
#endif
"""


class PatchError(RuntimeError):
    """Raised when the pinned upstream renderer no longer matches our patch."""


def patch_source_text(source: str) -> str:
    if MARKER in source:
        return source

    if source.count(MODS_NAVIGATION) != 1:
        raise PatchError("Could not find exactly one launcher Mods navigation block")
    if source.count(DASHBOARD_NAV_COUNT) != 1:
        raise PatchError("Could not find exactly one dashboard navigation count")

    # Hide the generic Mods entry only in this title-specific launcher build.
    # Other recomp-ui consumers compile the untouched branch.
    mods_guarded = (
        "#if !defined(CRAFTKNIGHT_GAME_HUB_LAYOUT)\n"
        + MODS_NAVIGATION
        + "\n#endif"
    )
    source = source.replace(MODS_NAVIGATION, mods_guarded, 1)

    native_count = """#if defined(CRAFTKNIGHT_GAME_HUB_LAYOUT)
            const int count = 1 +
                              (launcher_model_custom_content_available(m) ? 1 : 0) +
                              (m->has_assist_tools ? 1 : 0) +
                              ((m->credits_text && m->credits_text[0]) ? 1 : 0);
#else
""" + DASHBOARD_NAV_COUNT + """
#endif"""
    source = source.replace(DASHBOARD_NAV_COUNT, native_count, 1)

    signature = (
        "void draw_dashboard(LauncherModel* m, const LauncherTheme& th, int logical_w) {"
    )
    start = source.find(signature)
    if start < 0 or source.find(signature, start + len(signature)) >= 0:
        raise PatchError("Could not find exactly one draw_dashboard() function")

    anchor = "    if (logical_w >= 820) {"
    insert_at = source.find(anchor, start + len(signature))
    if insert_at < 0:
        raise PatchError("draw_dashboard() layout anchor changed; refusing a blind patch")

    # Validate the symbols used by our composition before inserting it. A
    # future upstream refactor must fail closed instead of generating C++ that
    # only fails much later in a Windows build.
    dashboard = source[start:insert_at]
    required = (
        "const SystemProfile* prof",
        'find_composed(prof->panels_dashboard, "game", m)',
        'find_composed(prof->panels_dashboard, "controller", m)',
        'find_composed(prof->panels_dashboard, "save", m)',
        'find_composed(prof->panels_dashboard, "tpak", m)',
        'find_composed(prof->panels_dashboard, "identity", m)',
    )
    missing = [symbol for symbol in required if symbol not in dashboard]
    if missing:
        raise PatchError(
            "draw_dashboard() no longer exposes the expected panel composition: "
            + ", ".join(missing)
        )

    # Make the marker part of the generated output for diagnostics/idempotency.
    block = (
        f"    {MARKER}\n"
        + DASHBOARD_INSERT.lstrip("\n")
        + "\n    // CRAFTKNIGHT_GAME_HUB_LAYOUT_END\n"
    )
    return source[:insert_at] + block + source[insert_at:]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    try:
        source = args.source.read_text(encoding="utf-8")
        patched = patch_source_text(source)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(patched, encoding="utf-8", newline="\n")
    except (OSError, UnicodeError, PatchError) as exc:
        parser.error(str(exc))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
