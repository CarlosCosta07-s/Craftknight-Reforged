// In-game manager for optional community-created packages.
// It uses the same committed feature provider as the launcher; first-party PC
// options are deliberately not represented in this catalog.
#include "community_mods_menu.h"

#include "mod_runtime.h"
#include "recomp_launcher.h"
#include "common/launcher_files.h"

#include "gba_bus.h"
#include "gba_io.h"
#include "host_overlay.h"
#include "runtime_bus_bridge.h"
#include "touch_input.h"
#include "ui_kit.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace {
constexpr std::uint16_t kA = 1, kB = 2, kSelect = 4, kStart = 8;
constexpr std::uint16_t kUp = 1 << 6, kDown = 1 << 7;
constexpr int kInstallPackageScancode = 12; // SDL_SCANCODE_I
constexpr int kFirstRowY = 154, kRowStep = 60, kVisibleRows = 7;

struct FeatureDiagnostic {
    int severity = RECOMP_MOD_DIAGNOSTIC_INFO;
    std::string resource, message;
};
struct FeatureInfo {
    std::string package_id, id, package_version, package_name, name, author;
    std::string description, group, status, toggle_warning;
    std::vector<FeatureDiagnostic> diagnostics;
    bool enabled = false, has_error = false;
};
struct PackageInfo {
    std::string id, version, name;
    bool enabled = false, removable = false;
};
struct SavedFeature {
    std::string package_id, id;
    bool enabled = false;
};

bool g_visible = false;
bool g_dirty = false;
bool g_confirm_open = false;
bool g_confirm_enable = false;
bool g_confirm_discard = false;
bool g_confirm_remove = false;
int g_selected = 0, g_scroll = 0;
std::uint16_t g_host_before = 0x03FF, g_resume_block = 0;
std::string g_status, g_confirm_package, g_confirm_feature;
std::string g_confirm_version, g_confirm_warning;
std::vector<SavedFeature> g_original;
std::uint16_t (*g_previous_input)(const gbarecomp::TouchFrameInfo*) = nullptr;
void (*g_previous_overlay)(gbarecomp::HostOverlay*) = nullptr;

std::string fit_text(std::string value, int px, int width) {
    if (ui::text_width(value, px) <= width) return value;
    constexpr const char* suffix = "...";
    while (!value.empty() && ui::text_width(value + suffix, px) > width)
        value.pop_back();
    return value + suffix;
}

std::vector<std::string> bounded_lines(const std::string& value, int width,
                                       int px, int max_lines) {
    std::vector<std::string> lines;
    if (width <= 0 || max_lines <= 0) return lines;

    std::string current;
    bool clipped = false;
    const auto commit_line = [&]() {
        if (current.empty()) return;
        if (static_cast<int>(lines.size()) < max_lines)
            lines.push_back(current);
        else
            clipped = true;
        current.clear();
    };
    const auto append_word = [&](const std::string& word) {
        const std::string candidate = current.empty() ? word : current + " " + word;
        if (ui::text_width(candidate, px) <= width) {
            current = candidate;
            return;
        }
        commit_line();
        if (static_cast<int>(lines.size()) >= max_lines) {
            clipped = true;
            return;
        }
        current = word;
    };

    std::size_t at = 0;
    while (at < value.size() && !clipped) {
        while (at < value.size() &&
               (value[at] == ' ' || value[at] == '\\t' ||
                value[at] == '\\r' || value[at] == '\\n'))
            ++at;
        if (at >= value.size()) break;
        std::size_t end = at;
        while (end < value.size() && value[end] != ' ' &&
               value[end] != '\\t' && value[end] != '\\r' &&
               value[end] != '\\n')
            ++end;
        const std::string word = value.substr(at, end - at);
        if (ui::text_width(word, px) <= width) {
            append_word(word);
        } else {
            std::string fragment;
            for (char ch : word) {
                if (!fragment.empty() &&
                    ui::text_width(fragment + ch, px) > width) {
                    append_word(fragment);
                    fragment.clear();
                    if (clipped) break;
                }
                fragment.push_back(ch);
            }
            if (!clipped && !fragment.empty()) append_word(fragment);
        }
        at = end;
    }
    if (!clipped && !current.empty()) {
        if (static_cast<int>(lines.size()) < max_lines)
            lines.push_back(current);
        else
            clipped = true;
    }
    if (clipped && !lines.empty()) {
        std::string& last = lines.back();
        while (!last.empty() && ui::text_width(last + "...", px) > width)
            last.pop_back();
        last += "...";
    }
    return lines;
}

void draw_bounded_paragraph(int x, int first_y, int width, int px, int line_step,
                            int max_lines, const std::string& value,
                            std::uint32_t colour) {
    const std::vector<std::string> lines =
        bounded_lines(value, width, px, max_lines);
    for (std::size_t i = 0; i < lines.size(); ++i)
        ui::text(x, first_y + static_cast<int>(i) * line_step, px,
                 lines[i], colour);
}

const RecompLauncherCModProvider* provider() {
    return gba_mod_runtime_launcher_provider_c();
}

std::vector<FeatureInfo> read_features() {
    std::vector<FeatureInfo> result;
    const auto* p = provider();
    if (!p || !p->feature_count || !p->feature_get) return result;
    const int count = std::clamp(p->feature_count(p->ctx), 0, 256);
    result.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        RecompLauncherCModFeature source{};
        if (!p->feature_get(p->ctx, i, &source)) continue;
        FeatureInfo item;
        item.package_id = source.package_id;
        item.id = source.id;
        item.package_version = source.package_version;
        item.package_name = source.package_name;
        item.name = source.name;
        item.author = source.author;
        item.description = source.description;
        item.group = source.group;
        item.status = source.status;
#if defined(RECOMP_LAUNCHER_HAS_MOD_TOGGLE_WARNING)
        item.toggle_warning = source.toggle_warning;
#endif
        item.enabled = source.enabled != 0;
        item.has_error = source.has_error != 0;
        if (p->diagnostic_count && p->diagnostic_get) {
            const int diagnostic_count = std::clamp(
                p->diagnostic_count(p->ctx, source.package_id, source.id), 0, 16);
            for (int diagnostic_index = 0;
                 diagnostic_index < diagnostic_count; ++diagnostic_index) {
                RecompLauncherCModDiagnostic diagnostic{};
                if (!p->diagnostic_get(p->ctx, source.package_id, source.id,
                                       diagnostic_index, &diagnostic))
                    continue;
                item.diagnostics.push_back({
                    diagnostic.severity, diagnostic.resource, diagnostic.message
                });
            }
        }
        result.push_back(std::move(item));
    }
    return result;
}

int package_count() {
    const auto* p = provider();
    return p && p->package_count ? std::max(0, p->package_count(p->ctx)) : 0;
}

bool read_package(const std::string& package_id, PackageInfo& result) {
    const auto* p = provider();
    if (!p || !p->package_count || !p->package_get) return false;
    const int count = std::clamp(p->package_count(p->ctx), 0, 256);
    for (int index = 0; index < count; ++index) {
        RecompLauncherCModPackage source{};
        if (!p->package_get(p->ctx, index, &source)) continue;
        if (package_id != source.id) continue;
        result.id = source.id;
        result.version = source.version;
        result.name = source.name;
        result.enabled = source.enabled != 0;
        result.removable = source.removable != 0;
        return true;
    }
    return false;
}

void capture_original() {
    g_original.clear();
    for (const FeatureInfo& feature : read_features())
        g_original.push_back({feature.package_id, feature.id, feature.enabled});
    g_dirty = false;
}

void keep_selection_visible(std::size_t count) {
    if (count == 0) {
        g_selected = 0;
        g_scroll = 0;
        return;
    }
    g_selected = std::clamp(g_selected, 0, static_cast<int>(count) - 1);
    if (g_selected < g_scroll) g_scroll = g_selected;
    if (g_selected >= g_scroll + kVisibleRows)
        g_scroll = g_selected - kVisibleRows + 1;
    g_scroll = std::clamp(g_scroll, 0,
        std::max(0, static_cast<int>(count) - kVisibleRows));
}

void set_error_from_provider(const char* fallback) {
    const auto* p = provider();
    const char* error = p && p->last_error ? p->last_error(p->ctx) : nullptr;
    g_status = error && *error ? error : fallback;
}

void set_feature_enabled(const std::string& package_id,
                         const std::string& feature_id, bool enabled) {
    const auto* p = provider();
    if (!p || !p->feature_enable ||
        !p->feature_enable(p->ctx, package_id.c_str(), feature_id.c_str(),
                           enabled ? 1 : 0)) {
        set_error_from_provider("This feature could not be changed.");
        return;
    }
    g_dirty = true;
    g_status = "Unsaved selection. Choose Apply to save it for this game.";
}

void clear_toggle_confirmation() {
    g_confirm_open = false;
    g_confirm_enable = false;
    g_confirm_discard = false;
    g_confirm_remove = false;
    g_confirm_package.clear();
    g_confirm_feature.clear();
    g_confirm_version.clear();
    g_confirm_warning.clear();
}

void toggle_feature(int index) {
    const std::vector<FeatureInfo> features = read_features();
    if (index < 0 || static_cast<std::size_t>(index) >= features.size()) return;
    const FeatureInfo& feature = features[static_cast<std::size_t>(index)];
    const bool enable = !feature.enabled;
    if (!feature.toggle_warning.empty()) {
        g_confirm_open = true;
        g_confirm_enable = enable;
        g_confirm_package = feature.package_id;
        g_confirm_feature = feature.id;
        g_confirm_warning = feature.toggle_warning;
        return;
    }
    set_feature_enabled(feature.package_id, feature.id, enable);
}

void discard_changes();
void remove_package(const std::string& package_id, const std::string& version);

void resolve_toggle_confirmation(bool accept) {
    if (!g_confirm_open) return;
    if (g_confirm_discard) {
        clear_toggle_confirmation();
        if (accept) {
            discard_changes();
        } else {
            g_status = "Pending community mod changes were kept.";
        }
        return;
    }
    if (g_confirm_remove) {
        const std::string package_id = g_confirm_package;
        const std::string version = g_confirm_version;
        clear_toggle_confirmation();
        if (accept) remove_package(package_id, version);
        else g_status = "Package removal cancelled.";
        return;
    }
    if (accept) {
        set_feature_enabled(g_confirm_package, g_confirm_feature, g_confirm_enable);
    } else {
        g_status = "Community mod activation cancelled.";
    }
    clear_toggle_confirmation();
}

void apply_changes() {
    const auto* p = provider();
    if (!p || !p->commit || !p->commit(p->ctx, "")) {
        set_error_from_provider("The selected community mods could not be applied.");
        return;
    }
    // Rebuild only community plugins. Native title hooks use a separate
    // registry and cannot be cleared by community package activation.
    gba_mod_runtime_activate_plugins_c();
    capture_original();
    g_status = "Community mod selections saved and applied to this session.";
}

void import_package() {
    if (g_dirty) {
        g_status = "Apply or discard pending changes before importing a package.";
        return;
    }
    const auto* p = provider();
    if (!p || !p->install_archive || !p->commit || !p->feature_enable) {
        g_status = "Community package installation is not available in this build.";
        return;
    }

    const char* const patterns[] = {"*.zip", "*.gbamod"};
    char archive_path[4096]{};
    const int picked = launcher_try_pick_file(
        "Install community package", patterns, 2,
        "Community packages (*.zip, *.gbamod)",
        archive_path, sizeof(archive_path));
    if (picked == 0) {
        g_status = "Package import cancelled.";
        return;
    }
    if (picked < 0) {
        g_status = "No native file picker is available. On Linux, install zenity or kdialog.";
        return;
    }

    const std::vector<FeatureInfo> before = read_features();
    if (!p->install_archive(p->ctx, archive_path)) {
        set_error_from_provider("The selected community package could not be installed.");
        return;
    }

    const std::vector<FeatureInfo> after_install = read_features();
    std::vector<FeatureInfo> imported_features;
    for (const FeatureInfo& feature : after_install) {
        const bool existed = std::any_of(before.begin(), before.end(),
            [&](const FeatureInfo& old) {
                return old.package_id == feature.package_id &&
                       old.package_version == feature.package_version;
            });
        if (!existed) imported_features.push_back(feature);
    }

    // A community package is inert when imported. Explicitly stage every new
    // feature OFF even if a hand-authored manifest requests a different default.
    for (const FeatureInfo& feature : imported_features) {
        if (!p->feature_enable(p->ctx, feature.package_id.c_str(),
                               feature.id.c_str(), 0)) {
            set_error_from_provider(
                "The package was installed, but one of its features could not be disabled.");
            capture_original();
            return;
        }
    }

    if (!p->commit(p->ctx, "")) {
        set_error_from_provider(
            "The package was installed, but its disabled selection could not be saved.");
        capture_original();
        return;
    }

    gba_mod_runtime_activate_plugins_c();
    capture_original();
    const std::vector<FeatureInfo> installed = read_features();
    for (std::size_t i = 0; i < installed.size(); ++i) {
        const bool is_new = std::any_of(imported_features.begin(), imported_features.end(),
            [&](const FeatureInfo& feature) {
                return feature.package_id == installed[i].package_id &&
                       feature.package_version == installed[i].package_version;
            });
        if (is_new) {
            g_selected = static_cast<int>(i);
            break;
        }
    }
    keep_selection_visible(installed.size());
    g_status = imported_features.empty()
        ? "Package installed. No toggleable features were found."
        : "Package installed. Its features remain disabled until you enable them.";
}

void remove_package(const std::string& package_id, const std::string& version) {
    PackageInfo current;
    if (g_dirty || !read_package(package_id, current) ||
        current.version != version || !current.removable || current.enabled) {
        g_status = "Package state changed. Review its features before removing it.";
        return;
    }
    const auto* p = provider();
    if (!p || !p->remove_package || !p->commit ||
        !p->remove_package(p->ctx, package_id.c_str(), version.c_str())) {
        set_error_from_provider("The community package could not be removed.");
        return;
    }
    if (!p->commit(p->ctx, "")) {
        set_error_from_provider(
            "The package was removed, but the remaining mod selection could not be saved.");
        capture_original();
        gba_mod_runtime_activate_plugins_c();
        return;
    }
    gba_mod_runtime_activate_plugins_c();
    capture_original();
    g_status = "Community package removed from this installation.";
}

void request_remove_package() {
    if (g_dirty) {
        g_status = "Apply or discard pending changes before removing a package.";
        return;
    }
    const std::vector<FeatureInfo> features = read_features();
    if (features.empty() || g_selected < 0 ||
        static_cast<std::size_t>(g_selected) >= features.size()) {
        g_status = "Select an installed package first.";
        return;
    }
    const FeatureInfo& feature = features[static_cast<std::size_t>(g_selected)];
    PackageInfo package;
    if (!read_package(feature.package_id, package) || !package.removable) {
        g_status = "This community package cannot be removed.";
        return;
    }
    if (package.enabled) {
        g_status = "Disable every feature in this package and Apply before removal.";
        return;
    }
    const auto* p = provider();
    if (!p || !p->remove_package) {
        g_status = "Package removal is not available in this build.";
        return;
    }
    g_confirm_open = true;
    g_confirm_remove = true;
    g_confirm_package = package.id;
    g_confirm_version = package.version;
    g_confirm_warning = "Remove " + package.name + " " + package.version +
        "? This removes every feature in the package from this installation.";
}

void discard_changes() {
    clear_toggle_confirmation();
    const auto* p = provider();
    if (p && p->feature_enable) {
        for (const SavedFeature& feature : g_original) {
            (void)p->feature_enable(p->ctx, feature.package_id.c_str(),
                                    feature.id.c_str(), feature.enabled ? 1 : 0);
        }
    }
    g_dirty = false;
    g_visible = false;
    g_resume_block = 0x03FF;
    g_status.clear();
}

void request_discard() {
    if (!g_dirty) {
        discard_changes();
        return;
    }
    g_confirm_open = true;
    g_confirm_discard = true;
    g_confirm_warning =
        "You have community mod changes that have not been applied. "
        "Discard them and return to COMMAND?";
}

void move_selection(int direction, std::size_t count) {
    if (count == 0) return;
    g_selected = (g_selected + direction + static_cast<int>(count)) %
                 static_cast<int>(count);
    keep_selection_visible(count);
}

std::uint16_t input() {
    gba::GbaBus* bus = gbarecomp::active_bus();
    if (!bus) return 0x03FF;
    const std::uint16_t host =
        static_cast<std::uint16_t>(bus->io().host_keyinput() & 0x03FF);
    const std::uint16_t down =
        static_cast<std::uint16_t>(g_host_before & ~host);
    g_host_before = host;
    bus->io().set_blocked_keyinput(0x03FF);

    const std::vector<FeatureInfo> features = read_features();
    keep_selection_visible(features.size());
    const ui::Input& mouse = ui::input();

    // Save-changing features expose an engine-owned warning. Require an
    // explicit confirmation before staging the requested activation.
    if (g_confirm_open) {
        int modal_x = 0, modal_y = 0;
        const bool modal_pointed = ui::pointer(modal_x, modal_y);
        if (down & kA) {
            resolve_toggle_confirmation(true);
        } else if ((down & kB) || mouse.right) {
            resolve_toggle_confirmation(false);
        } else if (mouse.left && modal_pointed) {
            if (modal_y >= 430 && modal_y <= 510) {
                if (modal_x >= 650 && modal_x <= 930)
                    resolve_toggle_confirmation(true);
                else if (modal_x >= 950 && modal_x <= 1200)
                    resolve_toggle_confirmation(false);
            }
        }
        return 0x03FF;
    }

    if (mouse.key == kInstallPackageScancode) {
        import_package();
        return 0x03FF;
    }

    if (down & kUp) move_selection(-1, features.size());
    if (down & kDown) move_selection(1, features.size());
    if (mouse.wheel) move_selection(mouse.wheel > 0 ? -1 : 1, features.size());

    int x = 0, y = 0;
    const bool pointed = ui::pointer(x, y);
    if (down & kSelect) {
        request_remove_package();
    } else if ((down & kA) && !features.empty()) {
        toggle_feature(g_selected);
    } else if (down & kStart) {
        apply_changes();
    } else if ((down & kB) || mouse.right) {
        request_discard();
    } else if (mouse.left && pointed) {
        if (x >= 1020 && x < 1214 && y >= 104 && y < 148) {
            import_package();
        } else if (x >= 830 && x < 1220 && y >= 548 && y < 598) {
            request_remove_package();
        } else if (y >= 626 && y < 694) {
            if (x >= 820 && x < 1018) apply_changes();
            else if (x >= 1028 && x < 1228) request_discard();
        } else if (x >= 48 && x < 772 && y >= 128 && y < 560) {
            const int row = (y - kFirstRowY + kRowStep / 2) / kRowStep;
            const int index = g_scroll + row;
            if (row >= 0 && row < kVisibleRows &&
                index >= 0 && static_cast<std::size_t>(index) < features.size()) {
                g_selected = index;
                toggle_feature(g_selected);
            }
        }
    }
    return 0x03FF;
}

void compose() {
    using ui::Align;
    const std::vector<FeatureInfo> features = read_features();
    keep_selection_visible(features.size());
    ui::background();
    ui::title(40, 46, "COMMUNITY MODS");
    ui::panel(30, 90, 760, 516);
    ui::panel(810, 90, 428, 516);
    ui::panel(30, 626, 1208, 68);

    ui::text(56, 118, 28, "Installed features", ui::kRed);
    ui::text(760, 118, 24,
             std::to_string(package_count()) + " packages / " +
                 std::to_string(features.size()) + " features",
             ui::kInk, Align::Right);

    if (features.empty()) {
        ui::text(80, 206, 34, "No community mods installed.", ui::kInk);
        ui::paragraph(80, 260, 650, 27, 36,
            "Use Import ZIP to install a community package here, or use the PC "
            "launcher's Mods page. Native game options are built into the game.",
            ui::kInk);
    } else {
        const int end = std::min<int>(static_cast<int>(features.size()),
                                      g_scroll + kVisibleRows);
        for (int index = g_scroll; index < end; ++index) {
            const FeatureInfo& feature = features[static_cast<std::size_t>(index)];
            const int row = index - g_scroll;
            const int y = kFirstRowY + row * kRowStep;
            const bool selected = index == g_selected;
            if (selected) ui::framed(48, y - 22, 724, 46, ui::kLight, ui::kRim);
            ui::text(72, y, 29, fit_text(feature.name, 29, 640),
                     feature.has_error ? ui::kRed : selected ? ui::kRed : ui::kInk,
                     Align::Left, true);
            ui::text(742, y, 24, feature.enabled ? "ON" : "OFF",
                     feature.enabled ? ui::kRed : ui::kFaint, Align::Right);
            if (feature.has_error)
                ui::text(72, y + 17, 18,
                         fit_text(feature.status.empty() ? "Needs attention" : feature.status,
                                  18, 620), ui::kRed);
        }
        if (features.size() > kVisibleRows) {
            ui::text(742, 574, 20,
                std::to_string(g_scroll + 1) + "-" + std::to_string(end) +
                    " / " + std::to_string(features.size()),
                ui::kFaint, Align::Right);
        }
    }

    ui::text(842, 126, 32, "Feature details", ui::kRed);
    ui::framed(1020, 104, 194, 44, ui::kCream, ui::kEdge);
    ui::text(1117, 126, 18, "I / Import ZIP", ui::kRed, Align::Center);
    if (!features.empty()) {
        const FeatureInfo& feature = features[static_cast<std::size_t>(g_selected)];
        ui::text(842, 176, 30, fit_text(feature.name, 30, 354), ui::kInk);
        ui::text(842, 218, 22, fit_text(feature.package_name, 22, 354), ui::kRed);
        ui::text(842, 254, 22,
                 fit_text(feature.group.empty() ? "Community feature" : feature.group,
                          22, 354), ui::kFaint);
        draw_bounded_paragraph(842, 292, 354, 20, 24, 3,
            feature.description.empty()
                ? "No description was supplied by the package author."
                : feature.description, ui::kInk);
        ui::text(842, 382, 19,
                 fit_text(feature.author.empty() ? "Author not listed" : feature.author,
                          19, 354), ui::kInk);
        if (!feature.diagnostics.empty()) {
            ui::text(842, 420, 18, "Validation", ui::kRed);
            const int shown = std::min<int>(2, feature.diagnostics.size());
            for (int i = 0; i < shown; ++i) {
                const FeatureDiagnostic& diagnostic =
                    feature.diagnostics[static_cast<std::size_t>(i)];
                const std::string message = diagnostic.resource.empty()
                    ? diagnostic.message
                    : diagnostic.resource + ": " + diagnostic.message;
                const std::uint32_t color =
                    diagnostic.severity == RECOMP_MOD_DIAGNOSTIC_ERROR
                        ? ui::kRed : ui::kFaint;
                ui::text(842, 450 + i * 27, 16,
                         fit_text(message, 16, 354), color);
            }
            if (feature.diagnostics.size() > static_cast<std::size_t>(shown))
                ui::text(842, 506, 16,
                    "+" + std::to_string(feature.diagnostics.size() - shown) +
                        " more diagnostics", ui::kFaint);
        } else if (feature.has_error) {
            draw_bounded_paragraph(842, 450, 354, 17, 20, 2,
                feature.status.empty() ? "This feature needs attention."
                                       : feature.status, ui::kRed);
        }

        PackageInfo selected_package;
        const bool package_found = read_package(feature.package_id, selected_package);
        const bool can_remove = package_found && selected_package.removable &&
                                 !selected_package.enabled && !g_dirty;
        if (package_found && selected_package.enabled)
            ui::text(842, 530, 16,
                     "Disable all package features and Apply first.", ui::kFaint);
        else if (g_dirty)
            ui::text(842, 530, 16,
                     "Apply or discard pending changes before removal.", ui::kFaint);
        ui::framed(842, 548, 354, 42, ui::kCream,
                   can_remove ? ui::kEdge : ui::kRim);
        ui::text(1019, 569, 17,
                 ui::key_name(2) + " / Remove package",
                 can_remove ? ui::kRed : ui::kFaint, Align::Center);
    } else {
        ui::paragraph(842, 214, 354, 25, 32,
            "Community packages are optional. They must never be required for "
            "the native PC features to work.", ui::kInk);
    }

    if (g_dirty)
        ui::text(56, 660, 20,
                 fit_text(g_status.empty() ? "Unsaved mod selections" : g_status,
                          20, 738), ui::kRed);
    else if (!g_status.empty())
        ui::text(56, 660, 20, fit_text(g_status, 20, 738), ui::kInk);
    else
        ui::hint(620, 660, ui::key_name(0), "Toggle selected feature");

    ui::framed(820, 638, 198, 44, ui::kCream, ui::kEdge);
    ui::text(919, 660, 25, "Apply changes", ui::kInk, Align::Center);
    ui::framed(1028, 638, 200, 44, ui::kCream, ui::kEdge);
    ui::text(1128, 660, 25, "Discard / back", ui::kInk, Align::Center);

    if (g_confirm_open) {
        ui::fill(0, 0, 1280, 720, 0xB020160Du);
        ui::framed(172, 204, 936, 318, ui::kCream, ui::kRim);
        ui::title(212, 244, g_confirm_discard
            ? "DISCARD UNSAVED CHANGES" : "CONFIRM COMMUNITY MOD");
        draw_bounded_paragraph(218, 300, 844, 23, 34, 4,
                               g_confirm_warning, ui::kInk);
        ui::framed(650, 444, 270, 58, ui::kLight, ui::kEdge);
        ui::text(785, 473, 26, g_confirm_discard ? "Discard changes" : "Confirm",
                 ui::kInk, Align::Center);
        ui::framed(950, 444, 250, 58, ui::kGold, ui::kEdge);
        ui::text(1075, 473, 28, "Cancel", ui::kInk, Align::Center);
        ui::hint(610, 473, ui::key_name(0), "Confirm");
        ui::hint(610, 506, ui::key_name(1), "Cancel");
    }
}

void draw(gbarecomp::HostOverlay* overlay) {
    if (!g_visible) {
        if (g_previous_overlay) g_previous_overlay(overlay);
        return;
    }
    (void)ui::capture_frame(overlay);
    compose();
    ui::present(overlay);
}

std::uint16_t chained(const gbarecomp::TouchFrameInfo* info) {
    if (!g_visible) {
        if (g_resume_block) {
            if (gba::GbaBus* bus = gbarecomp::active_bus()) {
                const std::uint16_t host =
                    static_cast<std::uint16_t>(bus->io().host_keyinput() & 0x03FF);
                g_resume_block = static_cast<std::uint16_t>(g_resume_block & ~host);
                bus->io().set_blocked_keyinput(g_resume_block);
            }
            // Do not let the closing key or click leak into COMMAND on the
            // first frame after leaving the manager.
            if (g_resume_block) {
                ui::clear_input();
                return 0x03FF;
            }
        }
        return g_previous_input ? g_previous_input(info) : 0x03FF;
    }
    const std::uint16_t keys = input();
    ui::clear_input();
    return keys;
}
}  // namespace

namespace craftknight {
void open_community_mods_menu() {
    g_visible = true;
    g_selected = 0;
    g_scroll = 0;
    g_status.clear();
    clear_toggle_confirmation();
    capture_original();
}
void configure_community_mods_menu(gbarecomp::RunOptions& opts) {
    ui::watch_input();
    g_previous_input = opts.input_frame;
    g_previous_overlay = opts.host_overlay;
    opts.input_frame = chained;
    opts.host_overlay = draw;
}
bool community_mods_menu_visible() { return g_visible; }
}  // namespace craftknight
