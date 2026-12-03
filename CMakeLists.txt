cmake_minimum_required(VERSION 3.13)
project(BuckshotRouletteWiiU CXX C)

set(CMAKE_CXX_STANDARD 20)   # C++20 for coroutines (translated GDScript `await` -> co_await)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_filename_component(PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
find_package(Python3 COMPONENTS Interpreter)

# ─── Source files ─────────────────────────────────────────────────────────────
file(GLOB_RECURSE ALL_SRC_FILES "src/*.cpp")
set(SRC_FILES ${ALL_SRC_FILES})

# The transpiler may emit every .gd file into src/generated/, but only a reviewed,
# runtime-wired subset should participate in the Wii U build.
list(FILTER SRC_FILES EXCLUDE REGEX ".*/src/generated/.*\\.cpp$")
list(FILTER SRC_FILES EXCLUDE REGEX ".*/src/audio/audio_engine\\.cpp$")

set(INTEGRATED_GENERATED_SOURCES
    # Phase 2: 1:1-translated dealer-room gameplay linked into the build
    # (compiled with -fpermissive below). Runtime gameplay helpers are named
    # *Runtime to avoid clashing; SaveFileManager / GlobalVariables / menu /
    # options / MP / autoload (open_b_r__global) stay hand-written and are excluded.
    src/generated/save_file_manager.cpp
    src/generated/leaderboard_manager.cpp
    src/generated/main.cpp
    src/generated/match_fixing_handler.cpp
    src/generated/clickable.cpp
    src/generated/checkbox.cpp
    src/generated/achievement_manager.cpp
    src/generated/amount_resource.cpp
    src/generated/blinker_branch.cpp
    src/generated/blockout_manager.cpp
    src/generated/blood_splatter_plane.cpp
    src/generated/bpm_light.cpp
    src/generated/briefcase_machine.cpp
    src/generated/burner_phone.cpp
    src/generated/button_class.cpp
    src/generated/button_class__main.cpp
    src/generated/camera_manager.cpp
    src/generated/camera_shaker.cpp
    src/generated/camera_socket.cpp
    src/generated/checmark_branch.cpp
    src/generated/colorblind_manager.cpp
    src/generated/compartment_manager.cpp
    src/generated/crt_button_branch.cpp
    src/generated/crt_icon.cpp
    src/generated/crt_manager.cpp
    src/generated/cursor_manager.cpp
    src/generated/dealer_intelligence.cpp
    src/generated/death.cpp
    src/generated/death_manager.cpp
    src/generated/debugging.cpp
    src/generated/decision_text_manager.cpp
    src/generated/defib_blade.cpp
    src/generated/defib_cutter.cpp
    src/generated/description_manager.cpp
    src/generated/dialogue_manager.cpp
    src/generated/dialogue_manager__ending.cpp
    src/generated/don_unlock_manager.cpp
    src/generated/filter_controller.cpp
    src/generated/user_exit.cpp
    src/generated/return_to_title_handler.cpp
    src/generated/mesh_instance_3d_match_fixing.cpp
    src/generated/dot_remover.cpp
    src/generated/ending_manager.cpp
    src/generated/endless_mode.cpp
    src/generated/game_over_manager.cpp
    src/generated/grid_branch.cpp
    src/generated/hand_manager.cpp
    src/generated/handcuff_manager.cpp
    src/generated/health_counter.cpp
    src/generated/heaven.cpp
    src/generated/heaven_manager.cpp
    src/generated/interaction_branch.cpp
    src/generated/interaction_manager.cpp
    src/generated/intro_manager.cpp
    src/generated/item_amounts.cpp
    src/generated/item_grid_indicator.cpp
    src/generated/item_interaction.cpp
    src/generated/item_manager.cpp
    src/generated/item_properties.cpp
    src/generated/item_resource.cpp
    src/generated/jank_preventer.cpp
    src/generated/key_rebind_branch.cpp
    src/generated/localization_manager.cpp
    src/generated/medicine_manager.cpp
    src/generated/mouse_raycast.cpp
    src/generated/music_manager.cpp
    src/generated/object_shaker.cpp
    src/generated/open_b_r__config.cpp
    src/generated/open_b_r__logger.cpp
    src/generated/partition_branch.cpp
    src/generated/permission_manager.cpp
    src/generated/pickup_indicator.cpp
    src/generated/pipeline_manager.cpp
    src/generated/player_camera_test.cpp
    src/generated/player_data.cpp
    src/generated/reset_manager.cpp
    src/generated/round_batch.cpp
    src/generated/round_class.cpp
    src/generated/round_manager.cpp
    src/generated/scene_change_notification.cpp
    src/generated/scene_changer.cpp
    src/generated/segment_manager.cpp
    src/generated/shell_branch.cpp
    src/generated/shell_drop_manager.cpp
    src/generated/shell_eject_manager.cpp
    src/generated/shell_examine.cpp
    src/generated/shell_loader.cpp
    src/generated/shell_spawner.cpp
    src/generated/shooting_decision_text.cpp
    src/generated/shotgun_shooting.cpp
    src/generated/signature_button_branch.cpp
    src/generated/signature_manager.cpp
    src/generated/smoke_controller.cpp
    src/generated/speaker_controller.cpp
    src/generated/speaker_controller3_d.cpp
    src/generated/statue_manager.cpp
    src/generated/temp_death_screen.cpp
    src/generated/text_fire.cpp
    src/generated/text_interaction.cpp
    src/generated/text_shaker.cpp
    src/generated/time_scale_manager.cpp
    src/generated/track_instance.cpp
    src/generated/typing_manager.cpp
    src/generated/visibility_pipe.cpp
    # Phase 4: 1:1-translated offline dual-screen multiplayer managers
    src/generated/m_p__active_user_properties.cpp
    src/generated/m_p__blinker_branch.cpp
    src/generated/m_p__briefcase_machine.cpp
    src/generated/m_p__burner_phone.cpp
    src/generated/m_p__button_class_main.cpp
    src/generated/m_p__camera_manager.cpp
    src/generated/m_p__camera_shaker.cpp
    src/generated/m_p__camera_socket.cpp
    src/generated/m_p__center_piece.cpp
    src/generated/m_p__command_line_checker.cpp
    src/generated/m_p__controller_manager.cpp
    src/generated/m_p__cursor_manager.cpp
    src/generated/m_p__death_manager.cpp
    src/generated/m_p__description_manager.cpp
    src/generated/m_p__dialogue_manager.cpp
    src/generated/m_p__editor_debug.cpp
    src/generated/m_p__environmental_event.cpp
    src/generated/m_p__filter_controller.cpp
    src/generated/m_p__game_state_manager.cpp
    src/generated/m_p__hand_manager.cpp
    src/generated/m_p__health_counter.cpp
    src/generated/m_p__hover_pan.cpp
    src/generated/m_p__ingame_lobby_u_i.cpp
    src/generated/m_p__interaction_branch.cpp
    src/generated/m_p__interaction_intermediary.cpp
    src/generated/m_p__interaction_manager.cpp
    src/generated/m_p__intro_manager.cpp
    src/generated/m_p__item_interaction.cpp
    src/generated/m_p__item_manager.cpp
    src/generated/m_p__item_remover.cpp
    src/generated/m_p__item_remover__handler.cpp
    src/generated/m_p__item_remover__main.cpp
    src/generated/m_p__item_resource.cpp
    src/generated/m_p__item_resource__user.cpp
    src/generated/m_p__item_stealing.cpp
    src/generated/m_p__jammer.cpp
    src/generated/m_p__jammer_button.cpp
    src/generated/m_p__light_controller.cpp
    src/generated/m_p__light_flicker.cpp
    src/generated/m_p__lobby_controller.cpp
    src/generated/m_p__lobby_manager.cpp
    src/generated/m_p__lobby_u_i.cpp
    src/generated/m_p__main_hand_instance.cpp
    src/generated/m_p__main_hand_instance_branch.cpp
    src/generated/m_p__match_customization.cpp
    src/generated/m_p__match_customization__branch.cpp
    src/generated/m_p__match_customization__item_properties.cpp
    src/generated/m_p__matchmaking.cpp
    src/generated/m_p__matchmaking__result.cpp
    src/generated/m_p__member_checker.cpp
    src/generated/m_p__mouse_raycast.cpp
    src/generated/m_p__music_manager.cpp
    src/generated/m_p__oscillate.cpp
    src/generated/m_p__oscillate_manager.cpp
    src/generated/m_p__outro_manager.cpp
    src/generated/m_p__packet_manager.cpp
    src/generated/m_p__packet_verification.cpp
    src/generated/m_p__pickup_indicator.cpp
    src/generated/m_p__prop_audio_device.cpp
    src/generated/m_p__prop_volt_meter.cpp
    src/generated/m_p__rand_blinker_branch.cpp
    src/generated/m_p__round_batch.cpp
    src/generated/m_p__round_class.cpp
    src/generated/m_p__round_manager.cpp
    src/generated/m_p__separate_lerp.cpp
    src/generated/m_p__sequence_batch_resource.cpp
    src/generated/m_p__shell_branch.cpp
    src/generated/m_p__shell_ejection.cpp
    src/generated/m_p__shell_loader.cpp
    src/generated/m_p__shotgun_interaction.cpp
    src/generated/m_p__smoke_particles.cpp
    src/generated/m_p__speaker_controller.cpp
    src/generated/m_p__text_fire.cpp
    src/generated/m_p__text_shaker.cpp
    src/generated/m_p__track_instance.cpp
    src/generated/m_p__turn_order.cpp
    src/generated/m_p__user_camera_look.cpp
    src/generated/m_p__user_customization.cpp
    src/generated/m_p__user_debug.cpp
    src/generated/m_p__user_info_segment.cpp
    src/generated/m_p__user_inspection.cpp
    src/generated/m_p__user_instance_handler.cpp
    src/generated/m_p__user_instance_properties.cpp
    src/generated/m_p__user_look.cpp
    src/generated/m_p__user_permissions.cpp
    src/generated/m_p__user_state_manager.cpp
    src/generated/m_p__user_timeout.cpp
    src/generated/m_p__user_timeout__bar_lerp.cpp
    src/generated/m_p__user_timeout__branch.cpp
    src/generated/m_p__viewblocker.cpp
    src/generated/m_p__win_manager.cpp
    src/generated/mp_lobby.cpp
)
list(APPEND SRC_FILES ${INTEGRATED_GENERATED_SOURCES})

# The translated TUs rely on -fpermissive (Node*→subclass downcasts that the scene
# structure guarantees) and need the project include root for "scene/node.h" etc.
if(INTEGRATED_GENERATED_SOURCES)
    set_source_files_properties(${INTEGRATED_GENERATED_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-fpermissive;-Wno-write-strings")
endif()

# Phase-3 platform-boundary stubs include generated headers, so they need the same
# -fpermissive relaxation as the generated TUs.
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/src/scene/manager_env_stubs.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/scene/script_controller.cpp"
    PROPERTIES COMPILE_OPTIONS "-fpermissive;-Wno-write-strings")

# ─── Shader compilation ───────────────────────────────────────────────────────
# latte-assembler compiles GLSL vertex + pixel shader pairs to GFD binary
# (.gsh) format consumed by WHBGfxLoadGFDShaderGroup().
#
# On macOS hosts the reliable path is usually a Decaf-built latte-assembler
# running `compile` through Wine + AMD GPU ShaderAnalyzer, so we allow the
# executable to be overridden via -DLATTE_ASSEMBLER=... or LATTE_ASSEMBLER env.
#
# The compiled .gsh files are packaged into content/shaders/ alongside other
# game assets so the runtime can load them from /vol/content/shaders/ on Wii U.
#
# If latte-assembler is not found (e.g. non-devkitPro host builds for CI),
# the shader compilation step is skipped. The runtime gracefully reports a
# missing shader and the renderer initialises in a degraded no-draw mode.

if(NOT LATTE_ASSEMBLER AND DEFINED ENV{LATTE_ASSEMBLER} AND EXISTS "$ENV{LATTE_ASSEMBLER}")
    set(LATTE_ASSEMBLER "$ENV{LATTE_ASSEMBLER}" CACHE FILEPATH
        "Path to latte-assembler for GX2 shader compilation")
endif()

if(NOT LATTE_ASSEMBLER)
    find_program(LATTE_ASSEMBLER latte-assembler
        HINTS "$ENV{DEVKITPRO}/tools/bin"
        DOC "latte-assembler for GX2 shader compilation")
endif()

if(NOT WUHBTOOL)
    find_program(WUHBTOOL wuhbtool
        HINTS "$ENV{DEVKITPRO}/tools/bin"
        DOC "wuhbtool for packaging Wii U homebrew bundles")
endif()

set(SHADER_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/shaders")
set(SHADER_OUT_DIR "${PROJECT_ROOT}/ports/wiiu/content/shaders")
set(SHADER_STAMP   "${CMAKE_CURRENT_BINARY_DIR}/openbr_compile_shaders.stamp")
set(GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(MAIN_SHADER_BUILD_HEADER "${GENERATED_INCLUDE_DIR}/openbr_wiiu_shader_build_id.h")
set(MAIN_CONTENT_BUILD_HEADER "${GENERATED_INCLUDE_DIR}/openbr_wiiu_content_build_id.h")

set(MESH_GSH  "${SHADER_OUT_DIR}/mesh.gsh")
set(UI_GSH    "${SHADER_OUT_DIR}/ui.gsh")

file(MAKE_DIRECTORY "${SHADER_OUT_DIR}")
file(MAKE_DIRECTORY "${GENERATED_INCLUDE_DIR}")
set(CAS_VENDOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/vendor/fidelityfx-cas")
add_custom_command(OUTPUT "${GENERATED_INCLUDE_DIR}/openbr_cas_source.h"
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_ROOT}/tools/wiiu_port/build_cas_source.py"
        "${CAS_VENDOR_DIR}" "${GENERATED_INCLUDE_DIR}/openbr_cas_source.h"
    DEPENDS "${CAS_VENDOR_DIR}/ffx_a.h" "${CAS_VENDOR_DIR}/ffx_cas.h"
        "${PROJECT_ROOT}/tools/wiiu_port/build_cas_source.py"
    VERBATIM)
add_custom_target(openbr_cas_source DEPENDS "${GENERATED_INCLUDE_DIR}/openbr_cas_source.h")
find_program(CAFEGLSL_COMPILER NAMES glslcompiler
    HINTS "$ENV{CAFEGLSL_BIN_DIR}" DOC "Native CafeGLSL CLI (v1.0.0-rc1 or newer)")
if(CAFEGLSL_COMPILER)
    set(NATIVE_SHADER_STAMP "${CMAKE_CURRENT_BINARY_DIR}/native-shaders.stamp")
    add_custom_command(OUTPUT "${NATIVE_SHADER_STAMP}"
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_ROOT}/tools/wiiu_port/compile_cafeglsl.py"
            --compiler "${CAFEGLSL_COMPILER}"
            --source "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/runtime_shader_sources.h"
            --cas-header "${GENERATED_INCLUDE_DIR}/openbr_cas_source.h"
            --output "${SHADER_OUT_DIR}"
        COMMAND ${CMAKE_COMMAND} -E touch "${NATIVE_SHADER_STAMP}"
        DEPENDS "${PROJECT_ROOT}/tools/wiiu_port/compile_cafeglsl.py"
            "${PROJECT_ROOT}/tools/wiiu_port/translate_procedural_sky.py"
            "${PROJECT_ROOT}/multiplayer/misc/mp_sky shader.tres"
            "${PROJECT_ROOT}/multiplayer/misc/mp_shader_sky.gdshader"
            "${PROJECT_ROOT}/tools/wiiu_port/build_source_postprocess.py"
            "${PROJECT_ROOT}/main player/vignette.gdshader"
            "${PROJECT_ROOT}/main player/posterization test.gdshader"
            "${PROJECT_ROOT}/tools/wiiu_port/translate_lobby_canvas.py"
            "${PROJECT_ROOT}/tools/wiiu_port/export_lobby_canvas.gd"
            "${PROJECT_ROOT}/multiplayer/scenes/mp_lobby.tscn"
            "${PROJECT_ROOT}/multiplayer/misc/vhs_shader.gdshader"
            "${PROJECT_ROOT}/multiplayer/misc/vhs3.gdshader"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/runtime_shader_sources.h"
            "${GENERATED_INCLUDE_DIR}/openbr_cas_source.h"
        VERBATIM)
    add_custom_target(openbr_native_shaders DEPENDS "${NATIVE_SHADER_STAMP}")
endif()
file(WRITE "${MAIN_SHADER_BUILD_HEADER}"
    "#pragma once\n#define OPENBR_WIIU_SHADER_BUILD_ID \"not-built\"\n")
file(WRITE "${MAIN_CONTENT_BUILD_HEADER}"
    "#pragma once\n#define OPENBR_WIIU_CONTENT_BUILD_ID \"not-built\"\n")

option(OPENBR_OFFLINE_SHADERS
    "Compile optional GFD shaders with a working Windows/Wine latte-assembler" OFF)

if(NOT OPENBR_OFFLINE_SHADERS)
    # The production GX2 renderer compiles its lighting/UI/post shaders through
    # CafeGLSL on the console. Native macOS latte-assembler cannot invoke AMD's
    # Windows ShaderAnalyzer, even when find_program locates the executable.
    file(WRITE "${MAIN_SHADER_BUILD_HEADER}"
        "#pragma once\n#define OPENBR_WIIU_SHADER_BUILD_ID \"CafeGLSL-runtime\"\n")
    add_custom_target(openbr_compile_shaders
        COMMENT "Using CafeGLSL runtime shaders with packaged GFD fallback")
elseif(LATTE_ASSEMBLER AND Python3_Interpreter_FOUND)
    message(STATUS "latte-assembler found: ${LATTE_ASSEMBLER}")

    add_custom_command(
        OUTPUT "${SHADER_STAMP}"
        BYPRODUCTS "${MESH_GSH}" "${UI_GSH}" "${MAIN_SHADER_BUILD_HEADER}"
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/build_gx2_shaders.py"
            --latte-assembler "${LATTE_ASSEMBLER}"
            --shader-src-dir "${SHADER_SRC_DIR}"
            --output-dir "${SHADER_OUT_DIR}"
        COMMAND ${Python3_EXECUTABLE} -c
            "from pathlib import Path; import datetime; mesh = Path(r'${MESH_GSH}').stat().st_size; ui = Path(r'${UI_GSH}').stat().st_size; stamp = datetime.datetime.now(datetime.timezone.utc).isoformat(timespec='seconds'); Path(r'${MAIN_SHADER_BUILD_HEADER}').write_text('#pragma once\\n#define OPENBR_WIIU_SHADER_BUILD_ID \\\"%s mesh=%d ui=%d\\\"\\n' % (stamp, mesh, ui), encoding='ascii')"
        COMMAND ${CMAKE_COMMAND} -E touch "${SHADER_STAMP}"
        DEPENDS
            "${PROJECT_ROOT}/tools/wiiu_port/build_gx2_shaders.py"
            "${SHADER_SRC_DIR}/mesh.vert"
            "${SHADER_SRC_DIR}/mesh.frag"
            "${SHADER_SRC_DIR}/ui.vert"
            "${SHADER_SRC_DIR}/ui.frag"
        COMMENT "Compiling GX2 shaders → mesh.gsh, ui.gsh"
        VERBATIM
    )

    add_custom_target(openbr_compile_shaders
        DEPENDS "${SHADER_STAMP}"
        COMMENT "GX2 shader compilation complete"
    )
elseif(LATTE_ASSEMBLER)
    message(WARNING
        "latte-assembler found, but Python3 is unavailable — GX2 shader "
        "compilation skipped.")
    add_custom_target(openbr_compile_shaders COMMENT "shader compilation skipped")
else()
    message(WARNING
        "latte-assembler not found — GX2 shader compilation skipped.\n"
        "Set DEVKITPRO to your devkitPro install root or provide "
        "pre-compiled mesh.gsh / ui.gsh in ${SHADER_OUT_DIR}.")
    add_custom_target(openbr_compile_shaders COMMENT "shader compilation skipped")
endif()

# ─── Isolated GX2 diagnostic title ────────────────────────────────────────────
# Separate from the OpenBR scene/runtime code. This target draws only a
# generated colour triangle and checkerboard texture so GX2 shader attributes,
# texture upload, sampler binding, TV/DRC target order and file logging can be
# validated before fixes are moved back into the full game.
set(HELLO_GX2_DIR "${CMAKE_CURRENT_SOURCE_DIR}/hello_gx2")
set(HELLO_GX2_SHADER_SRC_DIR "${HELLO_GX2_DIR}/shaders")
set(HELLO_GX2_SHADER_OUT_DIR "${HELLO_GX2_DIR}/content/shaders")
set(HELLO_GX2_SHADER_STAMP "${CMAKE_CURRENT_BINARY_DIR}/openbr_gx2_hello_shaders.stamp")
set(HELLO_SHADER_BUILD_HEADER "${GENERATED_INCLUDE_DIR}/openbr_gx2_hello_shader_build_id.h")

file(MAKE_DIRECTORY "${HELLO_GX2_SHADER_OUT_DIR}")
file(WRITE "${HELLO_SHADER_BUILD_HEADER}"
    "#pragma once\n#define OPENBR_GX2_HELLO_SHADER_BUILD_ID \"not-built\"\n")

if(LATTE_ASSEMBLER AND Python3_Interpreter_FOUND)
    add_custom_command(
        OUTPUT "${HELLO_GX2_SHADER_STAMP}"
        BYPRODUCTS
            "${HELLO_GX2_SHADER_OUT_DIR}/mesh.gsh"
            "${HELLO_GX2_SHADER_OUT_DIR}/ui.gsh"
            "${HELLO_SHADER_BUILD_HEADER}"
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/build_gx2_shaders.py"
            --latte-assembler "${LATTE_ASSEMBLER}"
            --shader-src-dir "${HELLO_GX2_SHADER_SRC_DIR}"
            --output-dir "${HELLO_GX2_SHADER_OUT_DIR}"
        COMMAND ${Python3_EXECUTABLE} -c
            "from pathlib import Path; import datetime; mesh = Path(r'${HELLO_GX2_SHADER_OUT_DIR}/mesh.gsh').stat().st_size; ui = Path(r'${HELLO_GX2_SHADER_OUT_DIR}/ui.gsh').stat().st_size; stamp = datetime.datetime.now(datetime.timezone.utc).isoformat(timespec='seconds'); Path(r'${HELLO_SHADER_BUILD_HEADER}').write_text('#pragma once\\n#define OPENBR_GX2_HELLO_SHADER_BUILD_ID \\\"%s mesh=%d ui=%d\\\"\\n' % (stamp, mesh, ui), encoding='ascii')"
        COMMAND ${CMAKE_COMMAND} -E touch "${HELLO_GX2_SHADER_STAMP}"
        DEPENDS
            "${PROJECT_ROOT}/tools/wiiu_port/build_gx2_shaders.py"
            "${HELLO_GX2_SHADER_SRC_DIR}/mesh.vert"
            "${HELLO_GX2_SHADER_SRC_DIR}/mesh.frag"
            "${HELLO_GX2_SHADER_SRC_DIR}/ui.vert"
            "${HELLO_GX2_SHADER_SRC_DIR}/ui.frag"
        COMMENT "Compiling isolated GX2 hello shaders"
        VERBATIM
    )
    add_custom_target(openbr_gx2_hello_shaders
        DEPENDS "${HELLO_GX2_SHADER_STAMP}")
else()
    add_custom_target(openbr_gx2_hello_shaders
        COMMENT "isolated GX2 hello shader compilation skipped")
endif()

# ─── Fix devkitPro SDL2_mixer broken static dependency (-lstdc instead of -lstdc++) ──
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/dummy.c "")
add_library(stdc STATIC ${CMAKE_CURRENT_BINARY_DIR}/dummy.c)

# ─── Dependencies ─────────────────────────────────────────────────────────────
# Required system libraries are provided by modern WUT through `libwut.a`.
# GX2 / AX / coreinit / VPAD / WHB headers remain usable exactly the same way,
# but they are no longer shipped as separate `libgx2.a`, `libcoreinit.a`, etc.
#
# SDL2 is kept for event handling (SDL_PollEvent, SDL_GameController) while
# the rendering path is now GX2-direct via WHBGfx.  SDL2 video/renderer are
# NOT initialised at runtime — only SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER.
#
# SDL2_mixer is no longer used; AXAudioEngine handles all audio via sndcore2.

find_package(SDL2 REQUIRED)
# SDL2_mixer removed — replaced by AXAudioEngine (sndcore2 / AX)
# find_package(SDL2_mixer REQUIRED)

set(WIIU_LINK_LIBS
    SDL2::SDL2-static   # events + game controller (no SDL video)
    stdc
)

# ─── Target factory ───────────────────────────────────────────────────────────
option(OPENBR_BUILD_WUHB "Also build the optional Aroma homebrew container" ON)

function(configure_wiiu_target target_name)
    add_executable(${target_name} ${SRC_FILES})
    add_dependencies(${target_name} openbr_cas_source)
    target_include_directories(${target_name} PRIVATE src "${GENERATED_INCLUDE_DIR}")
    target_link_libraries(${target_name} PRIVATE ${WIIU_LINK_LIBS})

    # Aggressive optimisation: -O3 + link-time optimisation for 60 FPS target.
    # -ffast-math is safe here because we do not rely on strict IEEE754 NaN/Inf
    # signalling in the renderer hot path.
    target_compile_options(${target_name} PRIVATE
        -O3
        -ffast-math
        -fno-stack-protector  # reduce stack frame overhead on Espresso
        # No C++ exceptions on Wii U: the EH runtime is fragile here, and a C++20
        # coroutine's ramp wraps its body in an implicit try/catch (for
        # unhandled_exception). With exceptions enabled that can fault on the very
        # first resume even when nothing throws. -fno-exceptions removes the
        # try/catch and matches the env the generated code was validated in.
        -fno-exceptions
        # C++20 coroutine resume dispatches on the suspend-point index. GCC lowers
        # that to an indirect jump through a jump table once there are >=2 suspend
        # points; those indirect jump tables are miscompiled/mishandled on Espresso
        # (a coroutine with >=2 awaits crashes on resume, before its first line).
        # -fno-jump-tables forces compare/branch dispatch instead. Mandatory for the
        # translated managers (every one has many awaits). Negligible perf cost.
        -fno-jump-tables
    )

    wut_create_rpx(${target_name})
    if(OPENBR_BUILD_WUHB)
    if(target_name STREQUAL "openbr_wiiu")
        wut_create_wuhb(${target_name}
            OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/BuckshotRoulette.wuhb"
            CONTENT "${PROJECT_ROOT}/ports/wiiu/content"
            NAME "Buckshot Roulette"
            SHORTNAME "Buckshot Roulette"
            AUTHOR "Open Source"
            ICON "${PROJECT_ROOT}/title-logo.jpg"
            TVSPLASH "${PROJECT_ROOT}/wall.png"
            DRCSPLASH "${PROJECT_ROOT}/wall.png"
        )
    else()
        wut_create_wuhb(${target_name}
            CONTENT "${PROJECT_ROOT}/ports/wiiu/content"
            NAME "${target_name}"
            SHORTNAME "${target_name}"
            AUTHOR "Open Source"
        )
    endif()
    endif()
endfunction()

# Smoke-check build (early-phase)
configure_wiiu_target(openbr_wiiu_hello)

add_executable(openbr_gx2_hello "${HELLO_GX2_DIR}/main.cpp")
target_include_directories(openbr_gx2_hello PRIVATE "${GENERATED_INCLUDE_DIR}")
target_compile_options(openbr_gx2_hello PRIVATE
    -O2
    -fno-stack-protector
)
target_link_libraries(openbr_gx2_hello PRIVATE stdc)
wut_create_rpx(openbr_gx2_hello)
# `openbr_gx2_hello` now prefers runtime CafeGLSL compilation and only falls
# back to prebuilt GFD shaders when they are available. Keep the shader-build
# target callable for hosts that can run latte-assembler, but do not make the
# diagnostic binary itself depend on it.

option(OPENBR_FILE_LOGGING "Write openbr_debug.txt debug log files to SD/save" OFF)
set_source_files_properties(src/main.cpp PROPERTIES
    COMPILE_DEFINITIONS "OPENBR_AUTO_START=$<BOOL:${OPENBR_AUTO_START}>;OPENBR_AUTO_PLAY=$<BOOL:${OPENBR_AUTO_PLAY}>;OPENBR_FILE_LOGGING=$<BOOL:${OPENBR_FILE_LOGGING}>")

# Main runtime target
configure_wiiu_target(openbr_wiiu)
# Cemu 2.6 does not advance past conditional tw/twi instructions. Keep
# compiler-generated checks as compare + branch + trap, preserving the check
# on hardware and avoiding a never-taken conditional trap in the emulator.
target_compile_options(openbr_wiiu PRIVATE -fno-if-conversion -fno-if-conversion2)

# Shaders must be compiled before the binary can run.
add_dependencies(openbr_wiiu openbr_compile_shaders)
if(TARGET openbr_native_shaders)
    add_dependencies(openbr_wiiu openbr_native_shaders)
endif()

# ─── Content pipeline (layout / autoplay / textures / fonts) ──────────────────
if(Python3_Interpreter_FOUND)
    execute_process(COMMAND "${Python3_EXECUTABLE}" -c "import PIL, numpy"
        RESULT_VARIABLE OPENBR_PYTHON_ASSET_MODULES OUTPUT_QUIET ERROR_QUIET)
    if(NOT OPENBR_PYTHON_ASSET_MODULES EQUAL 0)
        message(FATAL_ERROR
            "${Python3_EXECUTABLE} needs Pillow and numpy. Select a prepared interpreter with -DPython3_EXECUTABLE=...")
    endif()
    file(GLOB_RECURSE SINGLE_PLAYER_SCENE_INPUTS CONFIGURE_DEPENDS
        "${PROJECT_ROOT}/scripts/*.gd" "${PROJECT_ROOT}/widgets/*.gd"
        "${PROJECT_ROOT}/instances/*.tscn" "${PROJECT_ROOT}/resources/*.tres")
    set(TERMINAL_SCENE_OUTPUTS)
    foreach(scene main death win heaven)
        list(APPEND TERMINAL_SCENE_OUTPUTS
            "${PROJECT_ROOT}/ports/wiiu/content/scenes/${scene}.layout"
            "${PROJECT_ROOT}/ports/wiiu/content/scenes/${scene}.autoplay")
    endforeach()
    add_custom_command(
        OUTPUT ${TERMINAL_SCENE_OUTPUTS}
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_ROOT}/tools/wiiu_port/export_single_player_scenes.py"
        DEPENDS ${SINGLE_PLAYER_SCENE_INPUTS}
            "${PROJECT_ROOT}/project.godot"
            "${PROJECT_ROOT}/default_bus_layout.tres"
            "${PROJECT_ROOT}/tools/wiiu_port/export_single_player_scenes.py"
            "${PROJECT_ROOT}/tools/wiiu_port/convert_embedded_meshes.py"
            "${PROJECT_ROOT}/tools/wiiu_port/extract_main_layout.py"
            "${PROJECT_ROOT}/tools/wiiu_port/extract_autoplay_animations.py"
            "${PROJECT_ROOT}/tools/wiiu_port/export_scene_manifest.gd"
            "${PROJECT_ROOT}/tools/wiiu_port/export_skinned_meshes.gd"
            "${PROJECT_ROOT}/scenes/main.tscn"
            "${PROJECT_ROOT}/scenes/death.tscn"
            "${PROJECT_ROOT}/scenes/win.tscn"
            "${PROJECT_ROOT}/scenes/heaven.tscn"
        WORKING_DIRECTORY "${PROJECT_ROOT}"
        COMMENT "Exporting original single-player scenes with Godot manifests"
        VERBATIM)
    add_custom_target(openbr_terminal_scenes DEPENDS ${TERMINAL_SCENE_OUTPUTS})
    set(MP_SCENE_OUTPUTS
        "${PROJECT_ROOT}/ports/wiiu/content/scenes/mp_lobby.layout"
        "${PROJECT_ROOT}/ports/wiiu/content/scenes/mp_lobby.autoplay"
        "${PROJECT_ROOT}/ports/wiiu/content/scenes/mp_main.layout"
        "${PROJECT_ROOT}/ports/wiiu/content/scenes/mp_main.autoplay"
    )
    add_custom_command(
        OUTPUT ${MP_SCENE_OUTPUTS}
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_ROOT}/tools/wiiu_port/export_multiplayer_scenes.py"
        DEPENDS
            "${PROJECT_ROOT}/tools/wiiu_port/export_multiplayer_scenes.py"
            "${PROJECT_ROOT}/tools/wiiu_port/convert_embedded_meshes.py"
            "${PROJECT_ROOT}/tools/wiiu_port/extract_main_layout.py"
            "${PROJECT_ROOT}/tools/wiiu_port/extract_autoplay_animations.py"
            "${PROJECT_ROOT}/tools/wiiu_port/export_scene_manifest.gd"
            "${PROJECT_ROOT}/tools/wiiu_port/export_skinned_meshes.gd"
            "${PROJECT_ROOT}/multiplayer/scenes/mp_lobby.tscn"
            "${PROJECT_ROOT}/multiplayer/scenes/mp_main.tscn"
        WORKING_DIRECTORY "${PROJECT_ROOT}"
        COMMENT "Exporting original multiplayer scenes (mp_lobby, mp_main) with Godot manifests"
        VERBATIM)
    add_custom_target(openbr_multiplayer_scenes DEPENDS ${MP_SCENE_OUTPUTS})
    file(GLOB PREFAB_SOURCES CONFIGURE_DEPENDS "${PROJECT_ROOT}/instances/item_*.tscn")
    file(GLOB PREFAB_MATERIALS CONFIGURE_DEPENDS "${PROJECT_ROOT}/materials/*.tres")
    set(PREFAB_STAMP "${CMAKE_CURRENT_BINARY_DIR}/prefabs.stamp")
    add_custom_command(OUTPUT "${PREFAB_STAMP}"
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_ROOT}/tools/wiiu_port/export_gameplay_prefabs.py"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PREFAB_STAMP}"
        DEPENDS ${PREFAB_SOURCES} ${PREFAB_MATERIALS}
            "${PROJECT_ROOT}/instances/shell.tscn"
            "${PROJECT_ROOT}/tools/wiiu_port/export_gameplay_prefabs.py"
            "${PROJECT_ROOT}/tools/wiiu_port/export_skinned_meshes.gd"
            "${PROJECT_ROOT}/tools/wiiu_port/export_scene_manifest.gd"
            "${PROJECT_ROOT}/tools/wiiu_port/convert_embedded_meshes.py"
            "${PROJECT_ROOT}/tools/wiiu_port/extract_main_layout.py"
        WORKING_DIRECTORY "${PROJECT_ROOT}"
        COMMENT "Exporting original single-player item and shell scenes"
        VERBATIM)
    add_custom_target(openbr_gameplay_prefabs DEPENDS "${PREFAB_STAMP}")
    set(LOCALIZATION_STAMP "${CMAKE_CURRENT_BINARY_DIR}/localization.stamp")
    add_custom_command(OUTPUT "${LOCALIZATION_STAMP}"
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_ROOT}/tools/wiiu_port/export_localization.py"
        COMMAND "${CMAKE_COMMAND}" -E touch "${LOCALIZATION_STAMP}"
        DEPENDS "${PROJECT_ROOT}/tools/wiiu_port/export_localization.py"
            "${PROJECT_ROOT}/localization/Buckshot Roulette - Localization Sheet - Sheet47.csv"
        WORKING_DIRECTORY "${PROJECT_ROOT}" VERBATIM)
    add_custom_target(openbr_localization DEPENDS "${LOCALIZATION_STAMP}")
    set(MAIN_LAYOUT_OUT   "${PROJECT_ROOT}/ports/wiiu/content/scenes/main.layout")
    set(MENU_LAYOUT_OUT   "${PROJECT_ROOT}/ports/wiiu/content/scenes/menu.layout")
    set(MAIN_AUTOPLAY_OUT "${PROJECT_ROOT}/ports/wiiu/content/scenes/main.autoplay")
    set(MENU_AUTOPLAY_OUT "${PROJECT_ROOT}/ports/wiiu/content/scenes/menu.autoplay")
    set(FONT_ATLAS_STAMP  "${PROJECT_ROOT}/tools/wiiu_port/build/font_atlases.stamp")

    add_custom_command(
        OUTPUT
            "${MENU_LAYOUT_OUT}"
            "${MENU_AUTOPLAY_OUT}"
            "${FONT_ATLAS_STAMP}"
            "${MAIN_CONTENT_BUILD_HEADER}"
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/convert_textures.py"
                --output "ports/wiiu/content/assets/textures"
                --manifest "tools/wiiu_port/build/textures_manifest.json"
        COMMAND /Applications/Godot.app/Contents/MacOS/Godot --headless --path "${PROJECT_ROOT}"
                --script "${PROJECT_ROOT}/tools/wiiu_port/export_native_textures.gd" --
                "${PROJECT_ROOT}/tools/wiiu_port/build/textures_manifest.json"
                "${PROJECT_ROOT}/ports/wiiu/content/assets/textures"
                "${PROJECT_ROOT}/tools/wiiu_port/build/native_textures.json"
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/convert_embedded_meshes.py"
                --scene "scenes/menu.tscn"
                --output-dir "ports/wiiu/content/assets/meshes"
                --texture-dir "ports/wiiu/content/assets/textures"
                --textures-manifest "tools/wiiu_port/build/textures_manifest.json"
                --manifest "tools/wiiu_port/build/embedded_meshes_menu_manifest.json"
                --prefix "embedded__menu"
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/extract_main_layout.py"
                --input "scenes/menu.tscn"
                --output "ports/wiiu/content/scenes/menu.layout"
                --mesh-dir "ports/wiiu/content/assets/meshes"
                --embedded-manifest "tools/wiiu_port/build/embedded_meshes_menu_manifest.json"
                --embedded-prefix "embedded__menu"
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/extract_autoplay_animations.py"
                --input "scenes/menu.tscn"
                --output "ports/wiiu/content/scenes/menu.autoplay"
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/build_font_atlases.py"
                --project-root "${PROJECT_ROOT}"
                --layouts "ports/wiiu/content/scenes/main.layout" "ports/wiiu/content/scenes/menu.layout" "ports/wiiu/content/scenes/death.layout" "ports/wiiu/content/scenes/win.layout" "ports/wiiu/content/scenes/heaven.layout" "ports/wiiu/content/scenes/mp_lobby.layout" "ports/wiiu/content/scenes/mp_main.layout" "ports/wiiu/content/scenes/prefab_user_instance_main_1.layout"
                --output-dir "ports/wiiu/content/assets/fonts"
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/build_binary_scenes.py"
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/build_asset_packs.py"
        COMMAND ${Python3_EXECUTABLE} -c
                "from pathlib import Path; import datetime; stamp = datetime.datetime.now(datetime.timezone.utc).isoformat(timespec='seconds'); Path(r'${MAIN_CONTENT_BUILD_HEADER}').write_text('#pragma once\\n#define OPENBR_WIIU_CONTENT_BUILD_ID \\\"%s\\\"\\n' % stamp, encoding='ascii')"
        COMMAND ${CMAKE_COMMAND} -E touch "${FONT_ATLAS_STAMP}"
        WORKING_DIRECTORY "${PROJECT_ROOT}"
        DEPENDS
            "${PROJECT_ROOT}/tools/wiiu_port/build_asset_packs.py"
            "${PROJECT_ROOT}/tools/wiiu_port/lz4_pack_helper.cpp"
            "${PROJECT_ROOT}/tools/wiiu_port/export_native_textures.gd"
            "${PROJECT_ROOT}/tools/wiiu_port/convert_textures.py"
            "${PROJECT_ROOT}/tools/wiiu_port/convert_embedded_meshes.py"
            "${PROJECT_ROOT}/tools/wiiu_port/extract_main_layout.py"
            "${PROJECT_ROOT}/tools/wiiu_port/extract_autoplay_animations.py"
            "${PROJECT_ROOT}/tools/wiiu_port/build_font_atlases.py"
            "${PROJECT_ROOT}/scenes/heaven.tscn"
            "${PROJECT_ROOT}/scenes/death.tscn"
            "${PROJECT_ROOT}/scenes/win.tscn"
            "${PROJECT_ROOT}/scenes/main.tscn"
            "${PROJECT_ROOT}/scenes/menu.tscn"
        COMMENT "Generating content pipeline: meshes, layouts, autoplay, fonts"
        VERBATIM
    )

    add_custom_target(openbr_generate_layout
        DEPENDS
            "${MAIN_LAYOUT_OUT}" "${MENU_LAYOUT_OUT}"
            "${MAIN_AUTOPLAY_OUT}" "${MENU_AUTOPLAY_OUT}"
            "${FONT_ATLAS_STAMP}"
            "${MAIN_CONTENT_BUILD_HEADER}"
    )
    add_dependencies(openbr_generate_layout openbr_compile_shaders)
    add_dependencies(openbr_generate_layout openbr_terminal_scenes)
    add_dependencies(openbr_generate_layout openbr_multiplayer_scenes)
    add_dependencies(openbr_generate_layout openbr_gameplay_prefabs)
    add_dependencies(openbr_generate_layout openbr_localization)
    add_dependencies(openbr_wiiu openbr_generate_layout)

    add_custom_target(openbr_package_title
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${HELLO_GX2_DIR}/content/glslcompiler.rpl"
                "${PROJECT_ROOT}/ports/wiiu/content/glslcompiler.rpl"
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/package_title.py"
                --build-dir "${CMAKE_CURRENT_BINARY_DIR}"
                --target "openbr_wiiu"
        WORKING_DIRECTORY "${PROJECT_ROOT}"
        DEPENDS openbr_wiiu openbr_generate_layout openbr_compile_shaders
        COMMENT "Packaging Wii U title layout (code/content/meta/shaders)"
        VERBATIM
    )

    add_custom_command(TARGET openbr_wiiu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${HELLO_GX2_DIR}/content/glslcompiler.rpl"
                "${PROJECT_ROOT}/ports/wiiu/content/glslcompiler.rpl"
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/package_title.py"
                --build-dir "${CMAKE_CURRENT_BINARY_DIR}"
                --target "openbr_wiiu"
        COMMENT "Packaging Wii U title layout (code/content/meta/shaders)"
        VERBATIM
    )
    if(OPENBR_BUILD_WUHB)
    add_custom_command(TARGET openbr_wiiu POST_BUILD
        COMMAND ${WUHBTOOL}
                "${CMAKE_CURRENT_BINARY_DIR}/openbr_wiiu.rpx"
                "${CMAKE_CURRENT_BINARY_DIR}/BuckshotRoulette.wuhb"
                --content=${CMAKE_CURRENT_BINARY_DIR}/title/OpenBuckshotRoulette_WiiU/content
                --name "Buckshot Roulette"
                --short-name "Buckshot Roulette"
                --author "Open Source"
                --icon=${PROJECT_ROOT}/title-logo.jpg
                --tv-image=${PROJECT_ROOT}/wall.png
                --drc-image=${PROJECT_ROOT}/wall.png
        COMMENT "Packaging Wii U title layout (code/content/meta/shaders)"
        VERBATIM
    )
    endif()
    # Metadata is produced by POST_BUILD too. Changes to console boot assets or
    # its generator must rerun that step even when no C++ source changed.
    set_property(TARGET openbr_wiiu APPEND PROPERTY LINK_DEPENDS
        "${PROJECT_ROOT}/tools/wiiu_port/package_title.py"
        "${PROJECT_ROOT}/ports/wiiu/packaging/bootLogoTex.tga"
        "${PROJECT_ROOT}/ports/wiiu/packaging/bootMovie.h264"
        "${PROJECT_ROOT}/ports/wiiu/packaging/app.xml.in"
        "${PROJECT_ROOT}/ports/wiiu/packaging/cos.xml.in"
        "${PROJECT_ROOT}/ports/wiiu/packaging/meta.xml.in"
        "${PROJECT_ROOT}/title-logo.jpg"
        "${PROJECT_ROOT}/wall.png"
        "${PROJECT_ROOT}/logo-music.WAV")

    add_custom_target(openbr_gx2_hello_package
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/package_title.py"
                --build-dir "${CMAKE_CURRENT_BINARY_DIR}"
                --target "openbr_gx2_hello"
                --title-name "OpenBR_GX2_Hello"
                --title-id "000500001337B0F1"
                --product-code "WUP-P-OGX2"
                --long-name "OpenBR GX2 Hello"
                --short-name "GX2Hello"
                --assets-dir "ports/wiiu/hello_gx2/content/assets"
                --scenes-dir "ports/wiiu/hello_gx2/content/scenes"
                --shaders-dir "ports/wiiu/hello_gx2/content/shaders"
                --bundle "ports/wiiu/hello_gx2/content/wiiu_content_bundle.txt"
        WORKING_DIRECTORY "${PROJECT_ROOT}"
        DEPENDS openbr_gx2_hello
        COMMENT "Packaging isolated GX2 hello title"
        VERBATIM
    )

    add_custom_command(TARGET openbr_gx2_hello POST_BUILD
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_ROOT}/tools/wiiu_port/package_title.py"
                --build-dir "${CMAKE_CURRENT_BINARY_DIR}"
                --target "openbr_gx2_hello"
                --title-name "OpenBR_GX2_Hello"
                --title-id "000500001337B0F1"
                --product-code "WUP-P-OGX2"
                --long-name "OpenBR GX2 Hello"
                --short-name "GX2Hello"
                --assets-dir "ports/wiiu/hello_gx2/content/assets"
                --scenes-dir "ports/wiiu/hello_gx2/content/scenes"
                --shaders-dir "ports/wiiu/hello_gx2/content/shaders"
                --bundle "ports/wiiu/hello_gx2/content/wiiu_content_bundle.txt"
        COMMAND ${WUHBTOOL}
                "${CMAKE_CURRENT_BINARY_DIR}/openbr_gx2_hello.rpx"
                "${CMAKE_CURRENT_BINARY_DIR}/openbr_gx2_hello.wuhb"
                --content=${PROJECT_ROOT}/ports/wiiu/hello_gx2/content
                --name "OpenBR GX2 Hello"
                --short-name "GX2 Hello"
                --author "Open Source"
        WORKING_DIRECTORY "${PROJECT_ROOT}"
        COMMENT "Packaging isolated GX2 hello title"
        VERBATIM
    )
endif()

# Output is an RPX implicitly by the toolchain.
