#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ENGINE_DIR="$ROOT_DIR/gbarecomp"
PRESENTATION_CORE="$ENGINE_DIR/external/shared-cores/recomp-presentation-core"
BUILD_DIR="${BUILD_DIR:-$ROOT_DIR/build/original-presentation-tests}"
CXX="${CXX:-c++}"

for tool in git cmake "$CXX"; do
    command -v "$tool" >/dev/null 2>&1 || {
        echo "Required tool not found: $tool" >&2
        exit 1
    }
done

# Fetch only the engine and the exact presentation core used by its pinned commit.
git -C "$ROOT_DIR" submodule update --init gbarecomp
git -C "$ENGINE_DIR" submodule update --init external/shared-cores/recomp-presentation-core
git -C "$ENGINE_DIR" submodule update --init external/arm-recomp-core

# Apply the same local engine patches used by build.sh, without changing the
# pinned submodule commit. Re-running this script is safe.
for patch in "$ROOT_DIR"/patches/*.patch; do
    git -C "$ENGINE_DIR" apply --reverse --check "$patch" 2>/dev/null || \
        git -C "$ENGINE_DIR" apply "$patch"
done

RUNTIME_CPP="$ENGINE_DIR/src/runtime/runtime.cpp"
if ! grep -Eq 'bool[[:space:]]+integer_scale[[:space:]]*=[[:space:]]*true;' "$RUNTIME_CPP"; then
    echo "Original Mode regression: integer scaling is not enabled by default." >&2
    exit 1
fi
if ! grep -Eq 'bool[[:space:]]+linear_filter[[:space:]]*=[[:space:]]*false;' "$RUNTIME_CPP"; then
    echo "Original Mode regression: linear filtering is enabled by default." >&2
    exit 1
fi
HOST_WINDOW_CPP="$ENGINE_DIR/src/runtime/host_window.cpp"
if ! grep -Fq 'layout = {0, 0, drawable_w, drawable_h, 0};' "$HOST_WINDOW_CPP"; then
    echo "Fullscreen regression: nearest-neighbour fill policy is missing." >&2
    exit 1
fi
GAME_NATIVE_FILES=(
    "$ROOT_DIR/src/widescreen.cpp"
    "$ROOT_DIR/src/hard_mode.cpp"
    "$ROOT_DIR/src/command_menu.cpp"
    "$ROOT_DIR/src/settings_menu.cpp"
    "$ROOT_DIR/src/mouse_menu.cpp"
)
if grep -Eq 'mod_game_id|mod_owns_adaptive_view|GBA_MOD_CONSTRUCTOR|gba_mod_register_activation_plugin|gba_mod_option_value' "${GAME_NATIVE_FILES[@]}"; then
    echo "Native PC regression: a built-in title feature still depends on the Mods catalog." >&2
    exit 1
fi
if ! grep -Fq 'opts.mod_game_id = "swordcraft2";' "$ROOT_DIR/src/game_config.cpp"; then
    echo "Community Mods regression: the title package catalog is not enabled." >&2
    exit 1
fi

# Verify that the stable target cannot accidentally absorb experimental code.
python3 -m unittest discover -s "$ROOT_DIR/tests" -p 'test_build_mode_isolation.py' -v
if ! grep -Fq 'archive.extension() != ".zip"' "$ENGINE_DIR/src/runtime/mod_runtime.cpp" ||
   ! grep -Fq '"Community mod package (.zip)"' "$ENGINE_DIR/src/runtime/mod_runtime.cpp"; then
    echo "Community Mods regression: standard ZIP package installation is unavailable." >&2
    exit 1
fi
if ! grep -Fq 'struct TitleFunctionHook' "$ENGINE_DIR/src/runtime/mod_function_hooks.cpp" ||
   ! grep -Fq 'g_title_active' "$ENGINE_DIR/src/runtime/mod_function_hooks.cpp" ||
   grep -Fq 'return gba_mod_function_entry(addr, thumb, cpu);' "$ENGINE_DIR/src/runtime/mod_function_hooks.cpp"; then
    echo "Native PC regression: title-owned hooks share the community Mods activation registry." >&2
    exit 1
fi
if ! grep -Fq 'adaptive_view_enabled_provider = adaptive_view_enabled' "$ROOT_DIR/src/widescreen.cpp"; then
    echo "Native PC regression: widescreen is not controlled by the title settings provider." >&2
    exit 1
fi
if ! grep -Fq '[[title_function_hook]]' "$ROOT_DIR/game.toml" ||
   grep -Fq '[[mod_function_hook]]' "$ROOT_DIR/game.toml"; then
    echo "Native PC regression: the title difficulty hook is not declared as a built-in title hook." >&2
    exit 1
fi
if ! grep -Fq 'gba_title_function_entry' "$ENGINE_DIR/src/armv4t/runtime_arm.h" ||
   ! grep -Fq 'gba_title_function_entry' "$ENGINE_DIR/src/recompile/emit_function.cpp" ||
   ! grep -Fq 'title_function_hook' "$ENGINE_DIR/tools/gba_recompile/config.cpp"; then
    echo "Native PC regression: native title hook plumbing is incomplete." >&2
    exit 1
fi
if ! grep -Fq 'opts.adaptive_view_enabled_provider' "$ENGINE_DIR/src/runtime/runtime.cpp"; then
    echo "Native PC regression: the runtime does not consume the title-owned view setting." >&2
    exit 1
fi
if grep -Eq 'src/remaster|remaster_mode' "$ROOT_DIR/src/main.cpp"; then
    echo "Original Mode regression: remaster code is referenced by the stable entry point." >&2
    exit 1
fi
if ! grep -Fq 'option(CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_APP' "$ROOT_DIR/CMakeLists.txt" ||
   ! grep -Fq 'SOURCES src/remaster/main.cpp' "$ROOT_DIR/CMakeLists.txt"; then
    echo "Remaster isolation regression: the separate app target is missing." >&2
    exit 1
fi
if ! grep -Fq 'set(GBARECOMP_ENABLE_PIXEL_FILTERS OFF' "$ROOT_DIR/CMakeLists.txt"; then
    echo "Native PC regression: package-based pixel filters are still enabled." >&2
    exit 1
fi
if grep -Fq 'gbarecomp_target_pixel_smoothing' "$ROOT_DIR/CMakeLists.txt"; then
    echo "Native PC regression: smoothing is still registered as a package plugin." >&2
    exit 1
fi

mkdir -p "$BUILD_DIR"
cmake -S "$PRESENTATION_CORE" -B "$BUILD_DIR/presentation-core" \
    -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=ON \
    -DRECOMP_PRESENTATION_BUILD_SDL2_TESTS=ON
cmake --build "$BUILD_DIR/presentation-core" --parallel "${JOBS:-2}"

if [[ "$(uname -s)" == "Linux" ]]; then
    SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-dummy}" \
        ctest --test-dir "$BUILD_DIR/presentation-core" --output-on-failure
else
    ctest --test-dir "$BUILD_DIR/presentation-core" --output-on-failure
fi

"$CXX" -std=c++17 -Wall -Wextra -Wpedantic \
    -I"$ENGINE_DIR/src/runtime" \
    -I"$PRESENTATION_CORE/include" \
    "$ROOT_DIR/tests/original_presentation_contract.cpp" \
    -o "$BUILD_DIR/original_presentation_contract"
"$BUILD_DIR/original_presentation_contract"

"$CXX" -std=c++17 -Wall -Wextra -Wpedantic \
    -I"$ROOT_DIR/src" \
    "$ROOT_DIR/tests/widescreen_validation_test.cpp" \
    -o "$BUILD_DIR/widescreen_validation_test"
"$BUILD_DIR/widescreen_validation_test"

"$CXX" -std=c++20 -Wall -Wextra -Wpedantic \
    -I"$ENGINE_DIR/src/runtime" \
    -I"$ENGINE_DIR/src/armv4t" \
    "$ROOT_DIR/tests/native_title_hook_registry_test.cpp" \
    "$ENGINE_DIR/src/runtime/mod_function_hooks.cpp" \
    -o "$BUILD_DIR/native_title_hook_registry_test"
"$BUILD_DIR/native_title_hook_registry_test"

echo "Original Mode presentation and community package checks: PASS"
