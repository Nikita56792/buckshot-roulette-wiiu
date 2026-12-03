#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"
CHECK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/openbr-host-check.XXXXXX")"
trap 'rm -rf "$CHECK_DIR"' EXIT
HOST_CXX="${CXX:-clang++}"
HOST_PYTHON="${OPENBR_PYTHON:-}"
if [ -z "$HOST_PYTHON" ]; then
    for candidate in python3.14 python3.13 python3; do
        if command -v "$candidate" >/dev/null && "$candidate" -c 'import PIL' 2>/dev/null; then
            HOST_PYTHON="$(command -v "$candidate")"
            break
        fi
    done
fi
if [ -z "$HOST_PYTHON" ]; then echo "Select Python with Pillow via OPENBR_PYTHON" >&2; exit 1; fi
"$HOST_PYTHON" tools/wiiu_port/tests/test_transpiler_semantics.py
"$HOST_PYTHON" tools/wiiu_port/tests/test_openbr_net.py
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_cursor_resource.cpp -o "$CHECK_DIR/cursor-resource"
"$CHECK_DIR/cursor-resource"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_network_diagnostics.cpp -o "$CHECK_DIR/network-diagnostics"
"$CHECK_DIR/network-diagnostics"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I tools/wiiu_port/tests/gpu_stubs -I ports/wiiu/src \
    tools/wiiu_port/tests/check_gpu_completion.cpp -o "$CHECK_DIR/gpu-completion"
"$CHECK_DIR/gpu-completion"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_texture_upload_policy.cpp -o "$CHECK_DIR/texture-upload-policy"
"$CHECK_DIR/texture-upload-policy"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_deferred_files.cpp ports/wiiu/src/scene/node.cpp ports/wiiu/src/math/math.cpp -o "$CHECK_DIR/deferred-files"
"$CHECK_DIR/deferred-files" "$CHECK_DIR/saves"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_camera_projection.cpp ports/wiiu/src/scene/node.cpp ports/wiiu/src/math/math.cpp -o "$CHECK_DIR/camera-projection"
"$CHECK_DIR/camera-projection"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_scene_properties.cpp \
    ports/wiiu/src/scene/node.cpp ports/wiiu/src/math/math.cpp -o "$CHECK_DIR/properties"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_pointer_ui.cpp ports/wiiu/src/content/layout_loader.cpp \
    ports/wiiu/src/scene/node.cpp ports/wiiu/src/math/math.cpp -o "$CHECK_DIR/pointer-ui"
"$CHECK_DIR/pointer-ui" ports/wiiu/content
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_static_batch_members.cpp \
    ports/wiiu/src/scene/node.cpp ports/wiiu/src/math/math.cpp -o "$CHECK_DIR/batch-members"
"$CHECK_DIR/batch-members"
"$CHECK_DIR/properties"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_runtime_signals.cpp \
    ports/wiiu/src/scene/node.cpp ports/wiiu/src/math/math.cpp \
    -o "$CHECK_DIR/signals"
"$CHECK_DIR/signals"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_checked_await.cpp -o "$CHECK_DIR/checked-await"
"$CHECK_DIR/checked-await"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_localization.cpp -o "$CHECK_DIR/localization"
"$CHECK_DIR/localization"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_scene_content.cpp \
    ports/wiiu/src/content/layout_loader.cpp ports/wiiu/src/content/autoplay_loader.cpp \
    -o "$CHECK_DIR/scenes"
"$CHECK_DIR/scenes" ports/wiiu/content
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_skinning.cpp ports/wiiu/src/content/skin_loader.cpp \
    ports/wiiu/src/content/layout_loader.cpp ports/wiiu/src/content/mesh_loader.cpp \
    ports/wiiu/src/scene/node.cpp ports/wiiu/src/math/math.cpp -o "$CHECK_DIR/skin"
"$CHECK_DIR/skin" ports/wiiu/content/assets/skins
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_scene_picking.cpp ports/wiiu/src/content/layout_loader.cpp \
    ports/wiiu/src/scene/node.cpp ports/wiiu/src/math/math.cpp -o "$CHECK_DIR/picking"
"$CHECK_DIR/picking"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_cinematic_camera.cpp ports/wiiu/src/content/layout_loader.cpp \
    ports/wiiu/src/content/autoplay_loader.cpp ports/wiiu/src/scene/autoplay_runtime.cpp \
    ports/wiiu/src/scene/node.cpp ports/wiiu/src/math/math.cpp -o "$CHECK_DIR/cinematic-camera"
"$CHECK_DIR/cinematic-camera" ports/wiiu/content
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -O1 -I ports/wiiu/src \
    tools/wiiu_port/tests/check_bulk_mesh_loader.cpp ports/wiiu/src/content/mesh_loader.cpp \
    -o "$CHECK_DIR/bulk-mesh"
"$CHECK_DIR/bulk-mesh" ports/wiiu/content/assets/meshes
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_render_quality.cpp -o "$CHECK_DIR/render-quality"
"$CHECK_DIR/render-quality"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -O1 -I ports/wiiu/src \
    tools/wiiu_port/tests/check_binary_scenes.cpp \
    ports/wiiu/src/content/layout_loader.cpp ports/wiiu/src/content/autoplay_loader.cpp \
    -o "$CHECK_DIR/binary-scenes"
"$CHECK_DIR/binary-scenes" ports/wiiu/content
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -O1 -I ports/wiiu/src \
    tools/wiiu_port/tests/check_gpu_math_parity.cpp \
    ports/wiiu/src/content/skin_loader.cpp ports/wiiu/src/math/math.cpp \
    -o "$CHECK_DIR/gpu-math-parity"
"$CHECK_DIR/gpu-math-parity"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -O1 -I ports/wiiu/src \
    tools/wiiu_port/tests/check_asset_pack.cpp -o "$CHECK_DIR/asset-pack"
"$CHECK_DIR/asset-pack" ports/wiiu/content/assets
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -O1 -I ports/wiiu/src \
    tools/wiiu_port/tests/check_wav_adpcm.cpp -o "$CHECK_DIR/wav-adpcm"
"$CHECK_DIR/wav-adpcm" "$CHECK_DIR/wav-adpcm-data"
"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -O3 -Wstrict-aliasing=2 -Werror=strict-aliasing -I ports/wiiu/src \
    tools/wiiu_port/tests/check_review_fixes.cpp \
    ports/wiiu/src/content/autoplay_loader.cpp \
    ports/wiiu/src/scene/autoplay_runtime.cpp ports/wiiu/src/scene/node.cpp \
    ports/wiiu/src/math/math.cpp -o "$CHECK_DIR/review-fixes"
"$CHECK_DIR/review-fixes"
"$HOST_PYTHON" tools/wiiu_port/tests/check_font_assets.py
"$HOST_PYTHON" tools/wiiu_port/tests/check_mesh_attributes.py
"$HOST_PYTHON" tools/wiiu_port/tests/check_native_textures.py
"$HOST_PYTHON" tools/wiiu_port/audit_binds.py

"$HOST_CXX" -std=c++20 -fsanitize=address,undefined -I ports/wiiu/src \
    tools/wiiu_port/tests/check_animation_runtime.cpp \
    ports/wiiu/src/content/autoplay_loader.cpp \
    ports/wiiu/src/scene/autoplay_runtime.cpp ports/wiiu/src/scene/node.cpp \
    ports/wiiu/src/math/math.cpp -o "$CHECK_DIR/animations"
"$CHECK_DIR/animations"

WIIU_ANIMATION_CHECK="$CHECK_DIR/animations" "$HOST_PYTHON" tools/wiiu_port/tests/test_scene_export.py
