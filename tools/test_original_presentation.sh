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
MOD_RUNTIME_CPP="$ENGINE_DIR/src/runtime/mod_runtime.cpp"
if ! grep -Fq 'bool mandatory = false;' "$MOD_RUNTIME_CPP" ||
   ! grep -Fq 'return feature.mandatory ||' "$MOD_RUNTIME_CPP" ||
   ! grep -Fq 'feature->mandatory && !enabled' "$MOD_RUNTIME_CPP"; then
    echo "PC menu regression: mandatory mod feature policy is incomplete." >&2
    exit 1
fi
if grep -Fq 'PC command menu' "$ROOT_DIR/src/settings_menu.cpp"; then
    echo "PC menu regression: a disable switch remains in the Options screen." >&2
    exit 1
fi
MANIFEST="$ROOT_DIR/mods/preloaded/packages/craftknight.display-enhancements/1.2.0/manifest.toml"
if ! grep -A8 '^id = "pixel-smoothing"' "$MANIFEST" | grep -q 'default_enabled = false'; then
    echo "Original Mode regression: optional smoothing is not disabled by default." >&2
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

echo "Original Mode presentation checks: PASS"
