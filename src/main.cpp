// ─── SDL2 is kept for event handling and controller input ONLY.
// Rendering:  GX2Renderer (WHBGfx / direct GX2 hardware)
// Audio:      AXAudioEngine (sndcore2 / AX hardware DSP)
// SDL_INIT_VIDEO and SDL_CreateRenderer are NOT used.
#include <SDL2/SDL.h>
// SDL_mixer REMOVED — audio is now handled by AXAudioEngine (sndcore2)
// #include <SDL2/SDL_mixer.h>
#include <coreinit/debug.h>
#include <coreinit/memdefaultheap.h>
#include <coreinit/memexpheap.h>
#include <coreinit/memfrmheap.h>
#include <coreinit/time.h>
#include <coreinit/title.h>
#include <malloc.h>
#include <whb/log.h>
#include <whb/log_cafe.h>   // WHBLogCafeInit → OSReport (no foreground-heap dependency)
#include <whb/proc.h>
#include <sysapp/launch.h>  // SYSLaunchMenu — return to the Wii U Menu on exit

#include <cmath>
#include <cerrno>
#include <cstdarg>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <unordered_set>
#include <unordered_map>
#include <sys/stat.h>
#include <unistd.h>
#include "scene/scene_manager.h"
#include "scene/special_nodes.h"
#include "scene/autoplay_runtime.h"
#include "scene/scene_signal_bindings.h"
#include "scene/manager_factory.h"
#include "scene/script_node_bridge.h"   // Phase 3: translated-manager instantiation/binding
#include "scene/scene_picking.h"     // mouse-ray picking over exported colliders
// Shared player-state Resource (PlayerData declared in manager_factory.h). Built in the
// -fpermissive stubs TU since PlayerData is a generated type; main.cpp holds it opaquely
// and hands it to every PlayerData* @export. (Global scope so the symbols match the TU.)
PlayerData* makeSharedPlayerDataFromGlobals();
bool playerDataHasSignedWaiver(PlayerData* pd);
int  playerDataBatchIndex(PlayerData* pd);
#include "content/asset_pack.h"
#include "content/mesh_loader.h"
#include "content/layout_loader.h"
#include "content/scene_paths.h"
#include "content/autoplay_loader.h"
#include "audio/audio_engine.h"     // legacy API type kept for g_audio extern
#include "audio/ax_audio_engine.h"  // AX hardware DSP backend
#include "gfx/gx2_renderer.h"       // GX2 hardware renderer
#include "gfx/particle_system.h"    // CPU billboard particles (Phase F)
#include "core/save_file_manager.h"
#include "core/wiiu_accounts.h"
#include "core/render_quality.h"
#include "scene/mp_dual_screen_runtime.h"
#include "scene/mp_local_hover.h"
#include "generated/m_p__hover_pan.h"
#include "core/sequence.h"
#include "input/input_manager.h"
#include "gameplay/game_state.h"
#include "gameplay/global_vars.h"
#include "gameplay/camera_manager.h"
#include "gameplay/shaker_runtime.h"
#include "ui/ui_renderer.h"
#include "ui/menu_manager.h"
#include "ui/ui_layout.h"
#include "ui/game_hud.h"
#include "ui/result_screen.h"
#include "core/timer_queue.h"
#include "core/co_task.h"            // C++20 coroutine runtime for translated `await`
#include "core/app_controller.h"
#include "core/scene_route.h"
#include "core/network_diagnostics.h"
#include "core/player_state_bridge.h"
#include "ui/ui_input_router.h"
#include "ui/wiiu_swkbd.h"
#include "scene/authored_materials.h"
#include "core/open_br_global.h"
#include "core/godot_compat.h"
#include "generated/global_variables.h"
#include "generated/signature_manager.h"  // translated Signature (machine flip)
#include "generated/interaction_branch.h"
#include "generated/round_manager.h"
#include "generated/shell_spawner.h"
#include "generated/interaction_manager.h"
#include "generated/heaven_manager.h"
#if OPENBR_AUTO_START
#include "generated/player_data.h"
#include "generated/intro_manager.h"
#include "generated/briefcase_machine.h"
#endif
#if OPENBR_AUTO_PLAY
#include "generated/m_p__item_manager.h"
#include "generated/m_p__item_resource.h"
#include "generated/m_p__interaction_manager.h"
#include "generated/m_p__interaction_branch.h"
#include "generated/m_p__shotgun_interaction.h"
#include "generated/m_p__game_state_manager.h"
#include "generated/m_p__round_manager.h"
#include "generated/m_p__music_manager.h"
#include "generated/m_p__outro_manager.h"
#include "generated/m_p__text_fire.h"
#include "generated/m_p__lobby_manager.h"
#include "generated/m_p__jammer.h"
#include "generated/m_p__match_customization.h"
#include "generated/m_p__button_class_main.h"
#include "generated/segment_manager.h"
#endif
#include "generated/item_manager.h"
#include "generated/pickup_indicator.h"
#include "generated/ending_manager.h"
#include "generated/cursor_manager.h"     // translated CursorManager (cursor backend)
#include "openbr_wiiu_content_build_id.h"
#include "openbr_wiiu_shader_build_id.h"

// ─── Bring-up bisection: HELLO-ONLY mode ──────────────────────────────────────
// When enabled, main() runs ONLY a self-contained openbr_gx2_hello replica and
// returns — bypassing GX2Renderer, SDL, audio, scene and the whole game. Same
// binary (links SDL2, same compiler flags), but the minimal possible runtime
// code path. Isolates "the binary/linkage breaks GPU rendering" from "something
// in GX2Renderer/gfx.init() breaks it". Set to 1 to re-enable; 0 = real game.
#ifndef OPENBR_AUTO_PLAY
#define OPENBR_AUTO_PLAY 0
#endif
#ifndef OPENBR_AUTO_START
#define OPENBR_AUTO_START 0
#endif
#ifndef OPENBR_HELLO_ONLY
#define OPENBR_HELLO_ONLY 0
#endif

// ─── Global singletons used by generated code ────────────────────────────────
// These are declared `extern` in each generated .cpp translation unit.
// g_audio points to the AXAudioEngine instance which exposes the same API
// as the old AudioEngine (loadSFX, playSFX, loadMusic, playMusic, etc.).
AXAudioEngine*    g_audio  = nullptr;
TimerQueue*       g_timers = nullptr;
SceneManager*     g_scene  = nullptr;
AppController*    g_app    = nullptr;
InputManager*     g_input  = nullptr;
AutoplayRuntime*  g_autoplay = nullptr;   // for translated AnimationPlayer refs
OpenBRGlobalData  OpenBRGlobal;

// Absolute scene-path lookup for generated @onready / get_node() resolution.
// Defined here (SceneManager is complete) so generated TUs need only forward-declare it.
Node* gd_get_node(const std::string& path) {
    return g_scene ? g_scene->getNode(path) : nullptr;
}

// ── Camera ray + physics picking bridges ─────────────────────────────────────
// The translated managers work in Godot's viewport space (960x540 — the
// original project's coordinate system: mouseRaycastVector overrides, Control
// positions). ManagerInputRouter converts the port's 1280x720 cursor into this
// space; these bridges unproject through the ACTIVE runtime camera.
static ScenePicking g_scenePicking;
static constexpr float kGodotViewportW = 960.0f;
static constexpr float kGodotViewportH = 540.0f;
// Port cursor space (0..1280 x 0..720) -> Godot viewport space.
static constexpr float kPortToGodotPointer = kGodotViewportW / 1280.0f;

Vec3 gd_camera_project_position(const Vec2& screen, float depth) {
    CameraNode* cam = g_scene ? g_scene->activeCamera : nullptr;
    if (!cam) return {0.0f, 0.0f, 0.0f};
    return cameraProjectPosition(*cam,screen,depth);
}

Vec3 gd_camera_ray_origin(const Vec2&) {
    CameraNode* cam = g_scene ? g_scene->activeCamera : nullptr;
    if (!cam) return {0.0f, 0.0f, 0.0f};
    const Mat4 xf = cameraWorldTransform(*cam);
    return {xf.m[12], xf.m[13], xf.m[14]};
}

Vec3 gd_camera_ray_origin_for(Node* cam, const Vec2&) {
    if (!cam) return gd_camera_ray_origin({});
    const Mat4 xf = cameraWorldTransform(*cam);
    return {xf.m[12], xf.m[13], xf.m[14]};
}

Vec3 gd_camera_project_position_for(Node* cam, const Vec2& screen, float depth) {
    if (!cam) return gd_camera_project_position(screen, depth);
    return cameraProjectPosition(*cam,screen,depth);
}

Variant gd_intersect_ray(const PhysicsRayQueryParameters3D* query) {
    Variant out;   // empty = miss (falsy, count("collider")==0) — Godot's {}
    if (!query) return out;
    const ScenePicking::Hit hit = g_scenePicking.intersectRay(query->from, query->to);
    if (hit.hit) {
        out.value = true;          // truthy (`if result:`)
        out.collider = hit.collider;
        out.position = hit.position;
        out.normal = hit.normal;
    }
    return out;
}

// One Wii U process hosts both players. Source HoverPan assumes only one
// is_active player per process; apply its collider state per query, then restore.
Variant gd_intersect_ray_for_player(const PhysicsRayQueryParameters3D* query,int userId) {
    if(!query) return {};
    const int viewer=GlobalSteam.screen_for_user(userId);
    if(viewer<0 || !GlobalSteam.local_dual_screen) return gd_intersect_ray(query);
    mp_runtime::applyScreenPerspective(viewer, /*applyViewPoses=*/false);
    struct Saved {Node* node;bool disabled;};
    Saved saved[4]{};
    int savedCount = 0;
    for(int screen=0;screen<2;++screen) {
        auto* p=mp_runtime::localPlayerProps(screen);
        auto* h=p ? p->hover_pan : nullptr;
        if(!h || !h->collision_shape || !h->collision_shape_self) continue;
        const bool enabled=!h->collision_shape->disabled || !h->collision_shape_self->disabled;
        saved[savedCount++] = {h->collision_shape, h->collision_shape->disabled};
        saved[savedCount++] = {h->collision_shape_self, h->collision_shape_self->disabled};
        h->collision_shape->disabled=!(enabled && screen!=viewer && p->health_current!=0);
        h->collision_shape_self->disabled=!(enabled && screen==viewer);
    }
    const auto hit=g_scenePicking.intersectRay(query->from,query->to,[&](Node* body,Node*) {
        if((body->collision_layer & query->collision_mask)==0) return false;
        for(Node* n=body;n;n=n->parent) if(!n->viewVisible) return false;
        return true;
    });
    for(int i = 0; i < savedCount; ++i) saved[i].node->disabled = saved[i].disabled;
    Variant out;
    if(hit.hit) {out.value=true;out.collider=hit.collider;out.position=hit.position;out.normal=hit.normal;}
    return out;
}

// ── Migration gates ──────────────────────────────────────────────────────────
// Per-system flip seams consulted by (postfix-patched) generated code. The round
// flow is still hand-written: the translated Signature must NOT start the
// translated MainBatchSetup after the waiver is signed — main.cpp bridges back
// to the hand-written gameplay loop instead. Flip when the round flow migrates.
#ifndef OPENBR_TRANSLATED_GAMEPLAY
#define OPENBR_TRANSLATED_GAMEPLAY 1
#endif
static constexpr bool kMigrateRoundFlow = OPENBR_TRANSLATED_GAMEPLAY != 0;
bool gd_round_flow_migrated() { return kMigrateRoundFlow; }

// Godot `Input` singleton bridge (declared in godot_compat.h) — routes the
// translated managers' polling queries to the port's real InputManager.
bool gd_input_action_pressed(const std::string& action) {
    return g_input && g_input->isActionPressed(action);
}
bool gd_input_action_just_pressed(const std::string& action) {
    return g_input && g_input->isActionJustPressed(action);
}
bool gd_input_action_just_released(const std::string& action) {
    return g_input && g_input->isActionJustReleased(action);
}
bool gd_input_key_pressed(int keycode) {
    return g_input && g_input->isKeyPressed(keycode);
}

// ── Godot autoload singletons ─────────────────────────────────────────────────
class GlobalVariables GlobalVariables;
_OpenBRConfigData OpenBRConfig;
_SceneChangerData SceneChanger;
_InputMapData     InputMap;

// ─── File-based debug log (WHBLogCafeInit → OSReport is silent in Cemu 2.6) ──
// Real Wii U launch environments vary: save storage may be unavailable, the
// app folder name may differ, and relative paths may not persist. Prefer the
// SD root, then try the compatibility locations. One sink avoids duplicating
// synchronous SD writes during asset loading.
#ifndef OPENBR_FILE_LOGGING
#define OPENBR_FILE_LOGGING 0
#endif

static FILE* g_debugLog = nullptr;
#if OPENBR_FILE_LOGGING
static constexpr std::size_t kMaxDebugLogFiles = 1;
static std::array<FILE*, kMaxDebugLogFiles> g_debugLogs = {};
static std::array<std::string, kMaxDebugLogFiles> g_debugLogPaths = {};
static std::size_t g_debugLogCount = 0;
static bool g_fileLogHandlerInstalled = false;

#if !OPENBR_AUTO_START
static OSMutex g_debugLogBufMutex{};
static OSMutex g_debugLogIoMutex{};
static OSThread g_debugLogThread{};
static void* g_debugLogStack = nullptr;
static bool g_debugLogMutexReady = false;
static bool g_debugLogThreadStarted = false;
static volatile bool g_debugLogStop = false;
static std::string g_debugLogPending;

static void debugLogDrainPendingToFiles(bool doFlush) {
    if (!g_debugLogMutexReady) return;
    std::string chunk;
    OSLockMutex(&g_debugLogBufMutex);
    if (!g_debugLogPending.empty()) {
        chunk.swap(g_debugLogPending);
    }
    OSUnlockMutex(&g_debugLogBufMutex);
    if (chunk.empty() && !doFlush) return;
    OSLockMutex(&g_debugLogIoMutex);
    for (std::size_t i = 0; i < g_debugLogCount; ++i) {
        FILE* file = g_debugLogs[i];
        if (!file) continue;
        if (!chunk.empty()) {
            std::fwrite(chunk.data(), 1, chunk.size(), file);
        }
        if (doFlush) {
            std::fflush(file);
        }
    }
    OSUnlockMutex(&g_debugLogIoMutex);
}

static int32_t debugLogWorkerEntry(int32_t, const char**) {
    while (!g_debugLogStop) {
        if (!deferred_files::isBusy()) {
            bool hasData = false;
            OSLockMutex(&g_debugLogBufMutex);
            hasData = !g_debugLogPending.empty();
            OSUnlockMutex(&g_debugLogBufMutex);
            if (hasData) {
                debugLogDrainPendingToFiles(true);
            }
        }
        OSSleepTicks(OSMillisecondsToTicks(500));
    }
    debugLogDrainPendingToFiles(true);
    return 0;
}
#endif

static void debugFileLogHandler(const char* message) {
    if (!message) return;
    const std::size_t size = std::char_traits<char>::length(message);
#if !OPENBR_AUTO_START
    if (g_debugLogThreadStarted && g_debugLogMutexReady) {
        OSLockMutex(&g_debugLogBufMutex);
        // Cap pending buffer so even extreme log bursts stay bounded in RAM.
        if (g_debugLogPending.size() < 256u * 1024u) {
            g_debugLogPending.append(message, size);
            if (size == 0 || message[size - 1] != '\n') g_debugLogPending.push_back('\n');
        }
        OSUnlockMutex(&g_debugLogBufMutex);
        return;
    }
#endif
    for (std::size_t i = 0; i < g_debugLogCount; ++i) {
        FILE* file = g_debugLogs[i];
        if (!file) continue;
        fputs(message, file);
        if (size == 0 || message[size - 1] != '\n') fputc('\n', file);
        // Batch the verbose loading trace. A synchronous SD flush per script,
        // texture and manager can dominate Start on the console.
        if (std::strstr(message, "[Input]") || std::strstr(message, "[Script error]") ||
            std::strstr(message, "Shutdown") || std::strstr(message, "Exit:"))
            fflush(file);
    }
}
#endif // OPENBR_FILE_LOGGING

static std::string dirnameOf(const std::string& path) {
    const std::size_t pos = path.find_last_of("/\\");
    if (pos == std::string::npos) return {};
    return path.substr(0, pos);
}

#if OPENBR_FILE_LOGGING
static bool ensureDirRecursive(const std::string& dir) {
    if (dir.empty()) return false;
    std::string normalized = dir;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');

    std::size_t pos = 0;
    if (!normalized.empty() && normalized[0] == '/') pos = 1;

    while (true) {
        pos = normalized.find('/', pos);
        const std::string part = (pos == std::string::npos) ? normalized : normalized.substr(0, pos);
        if (!part.empty()) {
            if (::mkdir(part.c_str(), 0777) != 0 && errno != EEXIST) {
                return false;
            }
        }
        if (pos == std::string::npos) break;
        pos += 1;
    }
    return true;
}
#endif

static bool isInstalledOwnTitle() {
    static constexpr uint64_t kOpenBRTitleId = 0x000500001337B001ULL;
    return OSGetTitleID() == kOpenBRTitleId;
}

static void debugLogOpen() {
#if !OPENBR_FILE_LOGGING
    g_debugLog = nullptr;
    return;
#else
    static const std::array<const char*, 10> kLogCandidates = {{
        "/vol/external01/openbr_debug.txt",
        "/vol/external01/wiiu/openbr_debug.txt",
        "/vol/external01/wiiu/apps/openbr_debug.txt",
        "/vol/save/openbr/debug.txt",
        "/vol/save/common/openbr/debug.txt",
        "/vol/save/debug.txt",
        "/vol/external01/wiiu/apps/BuckshotRoulette/debug.txt",
        "/vol/external01/wiiu/apps/BuckshotRoulette/openbr_debug.txt",
        "/vol/external01/wiiu/apps/OpenBuckshotRoulette/debug.txt",
        "debug.txt",
    }};
    const bool ownTitle = isInstalledOwnTitle();

    g_debugLog = nullptr;
    g_debugLogCount = 0;
    g_debugLogs.fill(nullptr);
    g_debugLogPaths.fill(std::string{});

    for (const char* candidate : kLogCandidates) {
        const std::string path(candidate);
        // When launched as a .wuhb under Aroma, never write into the host app's /vol/save.
        if (!ownTitle && path.rfind("/vol/save", 0) == 0) {
            continue;
        }
        const std::string dir = dirnameOf(path);
        if (!dir.empty()) {
            ensureDirRecursive(dir);
        }
        FILE* file = fopen(path.c_str(), "w");
        if (!file) {
            continue;
        }

        bool duplicate = false;
        for (std::size_t i = 0; i < g_debugLogCount; ++i) {
            if (g_debugLogPaths[i] == path) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            fclose(file);
            continue;
        }
        if (g_debugLogCount >= kMaxDebugLogFiles) {
            fclose(file);
            break;
        }

        g_debugLogs[g_debugLogCount] = file;
        g_debugLogPaths[g_debugLogCount] = path;
        if (!g_debugLog) {
            g_debugLog = file;
        }
        ++g_debugLogCount;
        if (g_debugLogCount == kMaxDebugLogFiles) break;
    }

    g_fileLogHandlerInstalled = WHBAddLogHandler(debugFileLogHandler);
#if !OPENBR_AUTO_START
    if (g_debugLogCount > 0 && !g_debugLogThreadStarted) {
        if (!g_debugLogMutexReady) {
            OSInitMutex(&g_debugLogBufMutex);
            OSInitMutex(&g_debugLogIoMutex);
            g_debugLogMutexReady = true;
        }
        g_debugLogStop = false;
        constexpr uint32_t kLogStackBytes = 32u * 1024u;
        if (!g_debugLogStack) g_debugLogStack = memalign(32, kLogStackBytes);
        if (g_debugLogStack) {
            g_debugLogThreadStarted = OSCreateThread(
                &g_debugLogThread, debugLogWorkerEntry, 0, nullptr,
                static_cast<char*>(g_debugLogStack) + kLogStackBytes,
                kLogStackBytes, 26, OS_THREAD_ATTRIB_AFFINITY_CPU2);
            if (g_debugLogThreadStarted) {
                OSResumeThread(&g_debugLogThread);
            }
        }
    }
#endif
    if (g_debugLogCount > 0) {
        WHBLogPrintf("debugLogOpen: %u file sink(s) active", static_cast<unsigned>(g_debugLogCount));
        for (std::size_t i = 0; i < g_debugLogCount; ++i) {
            WHBLogPrintf("debugLogOpen[%u]: %s",
                         static_cast<unsigned>(i),
                         g_debugLogPaths[i].c_str());
        }
    } else {
        WHBLogPrintf("debugLogOpen: failed to open any debug log path");
    }
#endif
}
static void debugLogPrintf(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    WHBLogPrintf("%s", buf);
#if OPENBR_FILE_LOGGING
    if (!g_fileLogHandlerInstalled) debugFileLogHandler(buf);
#endif
}
static void debugLogCheckpoint(bool forceCommit = false) {
#if !OPENBR_FILE_LOGGING
    (void)forceCommit;
    return;
#else
    // Some Cemu host-file backends and Wii U FAT32 SD writes acknowledge fflush
    // without updating the directory entry size until close/reopen. Reopen on
    // startup, scene loads, and fatal events so hardware logs are never 0 bytes.
#if !OPENBR_AUTO_START
    // On real Wii U hardware, periodic Core-1 fflush() to FAT32 SD stalls the main
    // thread for 40-90 ms (and up to 2000 ms when contending with save writes).
    // The Core-2 debugLogWorker flushes asynchronously when idle; Core-1 only
    // forces a synchronous commit on scene transitions, GPU faults, and shutdown.
    if (!forceCommit) return;
    debugLogDrainPendingToFiles(true);
    if (g_debugLogMutexReady) OSLockMutex(&g_debugLogIoMutex);
    g_debugLog = nullptr;
    for (std::size_t i = 0; i < g_debugLogCount; ++i) {
        if (!g_debugLogs[i]) continue;
        g_debugLogs[i] = freopen(g_debugLogPaths[i].c_str(), "a", g_debugLogs[i]);
        if (!g_debugLog) g_debugLog = g_debugLogs[i];
    }
    if (g_debugLogMutexReady) OSUnlockMutex(&g_debugLogIoMutex);
#else
    (void)forceCommit;
    g_debugLog = nullptr;
    for (std::size_t i = 0; i < g_debugLogCount; ++i) {
        if (!g_debugLogs[i]) continue;
        g_debugLogs[i] = freopen(g_debugLogPaths[i].c_str(), "a", g_debugLogs[i]);
        if (!g_debugLog) g_debugLog = g_debugLogs[i];
    }
#endif
#endif
}

static void logMem2Usage(const char* tag) {
    MEMHeapHandle heap = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM2);
    const uint32_t heapFree = heap ? MEMGetTotalFreeSizeForExpHeap(heap) : 0u;
    const uint32_t heapLargest = heap ? MEMGetAllocatableSizeForExpHeapEx(heap, 64) : 0u;
    MEMHeapHandle mem1 = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM1);
    const uint32_t mem1Free = mem1 ? MEMGetAllocatableSizeForFrmHeapEx(mem1, 64) : 0u;
    MEMHeapHandle fg = MEMGetBaseHeapHandle(MEM_BASE_HEAP_FG);
    const uint32_t fgFree = fg ? MEMGetAllocatableSizeForFrmHeapEx(fg, 64) : 0u;
    const struct mallinfo mi = mallinfo();
    const double mallocUsedMB = static_cast<double>(mi.uordblks) / 1048576.0;
    const double mallocFreeMB = static_cast<double>(mi.fordblks) / 1048576.0;
    const double arenaMB = static_cast<double>(mi.arena) / 1048576.0;
    debugLogPrintf("[MEM2] %s heapFree=%.2f MB largest=%.2f MB mallocUsed=%.2f MB mallocFree=%.2f MB arena=%.2f MB mem1Free=%.2f MB fgFree=%.2f MB",
                   tag ? tag : "",
                   heapFree / 1048576.0, heapLargest / 1048576.0,
                   mallocUsedMB, mallocFreeMB, arenaMB,
                   mem1Free / 1048576.0,
                   fgFree / 1048576.0);
}
static void debugLogClose() {
#if !OPENBR_FILE_LOGGING
    g_debugLog = nullptr;
    return;
#else
    if (g_fileLogHandlerInstalled) WHBRemoveLogHandler(debugFileLogHandler);
    g_fileLogHandlerInstalled = false;
#if !OPENBR_AUTO_START
    if (g_debugLogThreadStarted) {
        g_debugLogStop = true;
        OSJoinThread(&g_debugLogThread, nullptr);
        g_debugLogThreadStarted = false;
        if (g_debugLogStack) {
            free(g_debugLogStack);
            g_debugLogStack = nullptr;
        }
    }
    debugLogDrainPendingToFiles(true);
#endif
    for (std::size_t i = 0; i < g_debugLogCount; ++i) {
        if (g_debugLogs[i]) {
            fclose(g_debugLogs[i]);
            g_debugLogs[i] = nullptr;
        }
        g_debugLogPaths[i].clear();
    }
    g_debugLog = nullptr;
    g_debugLogCount = 0;
#endif
}

// ─── Coroutine runtime self-test ─────────────────────────────────────────────
// The translated-GDScript port is built entirely on C++20 coroutines (co::Task /
// co_await), so the coroutine runtime MUST work on real Wii U / Cemu before the
// manager runtime can be enabled. This test isolates, step by step, which
// coroutine primitive faults — each stage logs via WHBLogPrintf (which provably
// reaches the Cemu log). One run tells us the exact failing primitive: if a
// stage's "Tn ok" line is missing, that stage crashed.
//   T1 = frame allocation + initial_suspend (build a Task, never resumed)
//   T2 = detach an empty coroutine -> runs to completion -> compiler auto-frees frame
//   T3 = a coroutine body actually executes (logs from inside) then auto-frees
//   T4 = drainDeferredDestroy (now a no-op; detached frames self-free)
//   T5 = timer suspend (co_await co::wait) + nested co_await (awaited destroy in ~Task)
static co::Task coNop() { co_return; }
static co::Task coBodyLogs() { WHBLogPrintf("[CoTest]   T3 body executed"); co_return; }
// A coroutine with a SINGLE real suspend point (no nesting) — isolates whether a
// multi-state coroutine frame can be resumed to its first statement, suspended at
// co_await co::wait, and later resumed by the timer.
static co::Task coWaitOnly() {
    WHBLogPrintf("[CoTest]   T5 wait-only body: begin (before co_await)");
    co_await co::wait(0.05f);
    WHBLogPrintf("[CoTest]   T5 wait-only body: resumed after 0.05s");
}

// TWO suspend points, but only co::wait (no Task await) — isolates "multi-state
// coroutine with >1 resume" from "awaiting another Task (symmetric transfer)".
static co::Task coTwoWaits() {
    WHBLogPrintf("[CoTest]   T6 two-waits body: begin");
    co_await co::wait(0.05f);
    WHBLogPrintf("[CoTest]   T6 two-waits body: after wait 1");
    co_await co::wait(0.05f);
    WHBLogPrintf("[CoTest]   T6 two-waits body: after wait 2 (done)");
}

static co::Task coSelfTestSub(int id) {
    WHBLogPrintf("[CoTest]   sub %d begin", id);
    co_await co::wait(0.10f);
    WHBLogPrintf("[CoTest]   sub %d done (after 0.10s)", id);
}
static co::Task coSelfTestRoot() {
    WHBLogPrintf("[CoTest]   root begin");
    co_await co::wait(0.05f);
    WHBLogPrintf("[CoTest]   root after 0.05s wait; awaiting sub 1");
    co_await coSelfTestSub(1);                 // nested awaited coroutine (symmetric transfer)
    WHBLogPrintf("[CoTest]   root resumed after sub 1; detaching sub 2");
    co::detach(coSelfTestSub(2));              // fire-and-forget nested coroutine
    WHBLogPrintf("[CoTest]   root done");
}
static void runCoroutineSelfTest() {
    WHBLogPrintf("[CoTest] T0 starting coroutine runtime self-test");

    // T1: allocate a coroutine frame (operator new) + run to initial_suspend.
    WHBLogPrintf("[CoTest] T1 building empty Task (frame alloc)...");
    { co::Task t = coNop(); WHBLogPrintf("[CoTest] T1 ok valid=%d", (int)t.valid()); }

    // T2: detach an empty coroutine -> resume from initial_suspend, hit co_return,
    //     fall off final_suspend (no continuation) -> compiler frees the frame.
    WHBLogPrintf("[CoTest] T2 detaching empty coroutine (run to completion, auto-free)...");
    co::detach(coNop());
    WHBLogPrintf("[CoTest] T2 ok");

    // T3: detach a coroutine whose body logs (proves the body runs + auto-frees).
    WHBLogPrintf("[CoTest] T3 detaching coroutine with a logging body...");
    co::detach(coBodyLogs());
    WHBLogPrintf("[CoTest] T3 ok");

    // T4: drain is now a no-op (detached frames self-free); kept for the call site.
    WHBLogPrintf("[CoTest] T4 drain (no-op now)...");
    co::drainDeferredDestroy();
    WHBLogPrintf("[CoTest] T4 ok");

    // T5: a coroutine with ONE suspend point. Split so we know exactly which step
    //     faults: frame alloc (T5a->T5b), resume-to-first-statement (the body 'begin'
    //     line), the suspend at co_await co::wait (T5b->T5c), or the timer resume
    //     (the body 'resumed' line, across later frames).
    WHBLogPrintf("[CoTest] T5a building coWaitOnly Task (frame alloc, has suspend point)...");
    {
        co::Task t5 = coWaitOnly();
        WHBLogPrintf("[CoTest] T5b Task valid=%d; detaching (resume to first suspend)...", (int)t5.valid());
        co::detach(std::move(t5));
        WHBLogPrintf("[CoTest] T5c detached ok (suspended at co_await without crashing)");
    }

    // T6: two suspend points but NO Task await (only co::wait). If this works but T7
    //     crashes, the fault is specifically in awaiting a Task (symmetric transfer).
    WHBLogPrintf("[CoTest] T6a building coTwoWaits Task...");
    {
        co::Task t6 = coTwoWaits();
        WHBLogPrintf("[CoTest] T6b valid=%d; detaching...", (int)t6.valid());
        co::detach(std::move(t6));
        WHBLogPrintf("[CoTest] T6c detached ok");
    }

    // T7: the full nested-await scenario (co_await of a Task -> symmetric transfer +
    //     the awaited callee's ~Task destroy). Split frame-alloc vs resume.
    WHBLogPrintf("[CoTest] T7a building coSelfTestRoot Task...");
    {
        co::Task t7 = coSelfTestRoot();
        WHBLogPrintf("[CoTest] T7b valid=%d; detaching (resume; expect 'root begin')...", (int)t7.valid());
        co::detach(std::move(t7));
        WHBLogPrintf("[CoTest] T7c detached (rest resumes across frames)");
    }
}

// ─── Состояние приложения ────────────────────────────────
enum class AppPhase { MENU, INTRO, SIGNATURE, GAME, HEAVEN, DEATH };

// ─── Runtime layout/scene helpers ─────────────────────────
namespace {

bool fileExists(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return f.good();
}

constexpr float kPi = 3.14159265358979323846f;

float degToRad(float degrees) {
    return degrees * (kPi / 180.0f);
}

void multiply3x3(const float a[9], const float b[9], float out[9]) {
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            out[row * 3 + col] =
                a[row * 3 + 0] * b[0 * 3 + col] +
                a[row * 3 + 1] * b[1 * 3 + col] +
                a[row * 3 + 2] * b[2 * 3 + col];
        }
    }
}

Mat4 cameraMatrixFromGodotEulerYXZ(const Vec3& pos, const Vec3& rotDeg) {
    const float rx = degToRad(rotDeg.x);
    const float ry = degToRad(rotDeg.y);
    const float rz = degToRad(rotDeg.z);

    const float cx = std::cos(rx);
    const float sx = std::sin(rx);
    const float cy = std::cos(ry);
    const float sy = std::sin(ry);
    const float cz = std::cos(rz);
    const float sz = std::sin(rz);

    const float rotY[9] = {
        cy, 0.0f, sy,
        0.0f, 1.0f, 0.0f,
        -sy, 0.0f, cy,
    };
    const float rotX[9] = {
        1.0f, 0.0f, 0.0f,
        0.0f, cx, -sx,
        0.0f, sx, cx,
    };
    const float rotZ[9] = {
        cz, -sz, 0.0f,
        sz, cz, 0.0f,
        0.0f, 0.0f, 1.0f,
    };

    float tmp[9];
    float basis[9];
    multiply3x3(rotY, rotX, tmp);
    multiply3x3(tmp, rotZ, basis);

    Mat4 out = Mat4::identity();
    out.m[0]  = basis[0];
    out.m[1]  = basis[3];
    out.m[2]  = basis[6];
    out.m[4]  = basis[1];
    out.m[5]  = basis[4];
    out.m[6]  = basis[7];
    out.m[8]  = basis[2];
    out.m[9]  = basis[5];
    out.m[10] = basis[8];
    out.m[12] = pos.x;
    out.m[13] = pos.y;
    out.m[14] = pos.z;
    return out;
}

Mat4 cameraMatrixLookAt(const Vec3& eye, const Vec3& target, const Vec3& upHint) {
    Vec3 forward = (target - eye).normalize();
    if (forward.length() <= 0.000001f) {
        forward = {0.0f, 0.0f, -1.0f};
    }
    Vec3 right = vec3_cross(forward, upHint).normalize();
    if (right.length() <= 0.000001f) {
        right = {1.0f, 0.0f, 0.0f};
    }
    Vec3 up = vec3_cross(right, forward).normalize();

    Mat4 out = Mat4::identity();
    out.m[0] = right.x;
    out.m[1] = right.y;
    out.m[2] = right.z;
    out.m[4] = up.x;
    out.m[5] = up.y;
    out.m[6] = up.z;
    out.m[8] = -forward.x;
    out.m[9] = -forward.y;
    out.m[10] = -forward.z;
    out.m[12] = eye.x;
    out.m[13] = eye.y;
    out.m[14] = eye.z;
    return out;
}

void applyMenuTitlePresentation(Node& root, const CameraNode& camera) {
    Node* title = root.getNode("title");
    if (!title) {
        return;
    }

    const Mat4 cameraTransform = camera.getGlobalTransform();
    const Vec3 eye = {cameraTransform.m[12], cameraTransform.m[13], cameraTransform.m[14]};
    const Vec3 cameraRight = {cameraTransform.m[0], cameraTransform.m[1], cameraTransform.m[2]};
    const Vec3 cameraUp = {cameraTransform.m[4], cameraTransform.m[5], cameraTransform.m[6]};
    Vec3 cameraForward = {-cameraTransform.m[8], -cameraTransform.m[9], -cameraTransform.m[10]};
    if (cameraForward.length() <= 0.000001f) {
        cameraForward = {0.0f, 0.0f, -1.0f};
    } else {
        cameraForward = cameraForward.normalize();
    }

    constexpr float kLogoAspect = 1.4960861f;
    constexpr float kDistance = 2.9f;
    constexpr float kVerticalOffset = 0.58f;
    constexpr float kHorizontalOffset = -0.08f;
    constexpr float kWidthScale = 0.9f;
    constexpr float kHeightScale = kWidthScale / kLogoAspect;
    constexpr float kNormalScale = 0.05f;

    const Vec3 right = cameraRight.normalize();
    const Vec3 up = cameraUp.normalize();
    const Vec3 facing = (cameraForward * -1.0f).normalize();
    const Vec3 center = eye
        + cameraForward * kDistance
        + up * kVerticalOffset
        + right * kHorizontalOffset;

    Mat4 titleTransform = Mat4::identity();
    titleTransform.m[0] = right.x * kWidthScale;
    titleTransform.m[1] = right.y * kWidthScale;
    titleTransform.m[2] = right.z * kWidthScale;
    titleTransform.m[4] = facing.x * kNormalScale;
    titleTransform.m[5] = facing.y * kNormalScale;
    titleTransform.m[6] = facing.z * kNormalScale;
    titleTransform.m[8] = -up.x * kHeightScale;
    titleTransform.m[9] = -up.y * kHeightScale;
    titleTransform.m[10] = -up.z * kHeightScale;
    titleTransform.m[12] = center.x;
    titleTransform.m[13] = center.y;
    titleTransform.m[14] = center.z;
    title->setLocalTransformMatrix(titleTransform);

    if (Node* titleBox = root.getNode("title/MeshInstance3D3")) {
        titleBox->setVisible(false);
    }
}

void prepareMenuWaterfallSeamlessLoop(Node& root) {
    // Unify the three vertical tiles (segment1/2/3 at y = +5.03222, +2.51611, 0.0)
    // onto the identical tile mesh from segment1 so a 1-period vertical loop
    // (Bone.y: -1.258055 -> -3.774165, ΔY = 2.51611) transitions with zero
    // vertices entering or leaving the camera frustum at the wrap seam.
    static constexpr const char* kWaterfalls[] = {"shell waterfall2", "shell waterfall4"};
    static constexpr const char* kSurfaces[] = {"", "/__surface_1", "/__surface_2"};
    for (const char* wfName : kWaterfalls) {
        Node* bone = root.getNode(std::string(wfName) + "/shell waterfall parent/Bone");
        if (!bone) continue;
        for (const char* suffix : kSurfaces) {
            Node* s1 = bone->getNode(std::string("segment1") + suffix);
            if (!s1 || !s1->isMeshNode()) continue;
            auto* m1 = static_cast<MeshNode*>(s1);
            for (const char* dstName : {"segment2", "segment3"}) {
                Node* dst = bone->getNode(std::string(dstName) + suffix);
                if (!dst || !dst->isMeshNode()) continue;
                auto* md = static_cast<MeshNode*>(dst);
                md->mesh = m1->mesh;
                md->overrideTexturePath = m1->overrideTexturePath;
                md->cachedBoundsMesh = nullptr;
                md->cachedBoundsVer = 0;
            }
        }
    }
    // Hide the stray black CylinderMesh attached to shell waterfall4/Bone so it
    // cannot pop mid-screen across the 1-period seamless wrap.
    if (Node* strayCyl = root.getNode("shell waterfall4/shell waterfall parent/Bone/MeshInstance3D")) {
        strayCyl->setVisible(false);
    }
}

void applyCameraPose(CameraNode& camera, const Vec3& pos, const Vec3& rotDeg, float fovDeg) {
    camera.setLocalTransformMatrix(cameraMatrixFromGodotEulerYXZ(pos, rotDeg));
    camera.fov = fovDeg;
}

Vec3 applyCameraOffsets(const Vec3& pos, const Vec3& rotDeg, float hOffset, float vOffset) {
    Mat4 m = cameraMatrixFromGodotEulerYXZ(pos, rotDeg);
    const Vec3 right = {m.m[0], m.m[1], m.m[2]};
    const Vec3 up = {m.m[4], m.m[5], m.m[6]};
    return {
        pos.x + right.x * hOffset + up.x * vOffset,
        pos.y + right.y * hOffset + up.y * vOffset,
        pos.z + right.z * hOffset + up.z * vOffset,
    };
}

static std::string findFirstExistingDir(const std::initializer_list<const char*>& dirs) {
    for (const char* d : dirs) {
        struct stat st{};
        if (::stat(d, &st) == 0 && S_ISDIR(st.st_mode)) return d;
    }
    return {};
}

std::string resolveMeshPath(const std::string& meshName) {
    if (content::AssetPackRegistry::instance().meshes.find(meshName)) {
        return meshName;
    }
    static const std::string cachedDir = findFirstExistingDir({
        "/vol/content/assets/meshes",
        "/vol/content/content/assets/meshes",
        "content/assets/meshes",
        "ports/wiiu/content/assets/meshes",
        "ports/wiiu/build/title/OpenBuckshotRoulette_WiiU/content/assets/meshes",
    });
    if (!cachedDir.empty()) {
        std::string p = cachedDir + "/" + meshName;
        struct stat st{};
        if (::stat(p.c_str(), &st) == 0 && !S_ISDIR(st.st_mode)) return p;
    }
    return {};
}

std::string resolveLayoutPath(const std::string& layoutName) {
    static const std::string cachedDir = findFirstExistingDir({
        "/vol/content/scenes",
        "/vol/content/content/scenes",
        "content/scenes",
        "ports/wiiu/content/scenes",
        "ports/wiiu/build/title/OpenBuckshotRoulette_WiiU/content/scenes",
    });
    if (!cachedDir.empty()) {
        struct stat st{};
        if (layoutName.ends_with(".layout")) {
            std::string bp = cachedDir + "/" + layoutName.substr(0, layoutName.size() - 7) + ".blayout";
            if (::stat(bp.c_str(), &st) == 0 && !S_ISDIR(st.st_mode)) return bp;
        } else if (layoutName.ends_with(".autoplay")) {
            std::string bp = cachedDir + "/" + layoutName.substr(0, layoutName.size() - 9) + ".bautoplay";
            if (::stat(bp.c_str(), &st) == 0 && !S_ISDIR(st.st_mode)) return bp;
        }
        std::string p = cachedDir + "/" + layoutName;
        if (::stat(p.c_str(), &st) == 0 && !S_ISDIR(st.st_mode)) return p;
    }
    return {};
}

std::string resolveAutoplayPath(const std::string& autoplayName) {
    return resolveLayoutPath(autoplayName);
}

std::string toWavPath(std::string path) {
    const std::size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) {
        path += ".wav";
        return path;
    }
    path = path.substr(0, dot) + ".wav";
    return path;
}

std::string resolveAnimationAudioPath(const std::string& streamPath) {
    if (streamPath.empty()) {
        return {};
    }

    std::string relative = streamPath;
    const std::string resPrefix = "res://";
    if (relative.rfind(resPrefix, 0) == 0) {
        relative = relative.substr(resPrefix.size());
    }
    relative = toWavPath(relative);

    std::vector<std::string> relativeCandidates = {relative};
    const std::string audioPrefix = "audio/";
    if (relative.rfind(audioPrefix, 0) == 0) {
        relativeCandidates.push_back(relative.substr(audioPrefix.size()));
    }

    for (const auto& rel : relativeCandidates) {
        const std::vector<std::string> candidates = {
            "/vol/content/assets/audio/" + rel,
            "/vol/content/content/assets/audio/" + rel,
            "content/assets/audio/" + rel,
            "ports/wiiu/content/assets/audio/" + rel,
            "ports/wiiu/build/title/OpenBuckshotRoulette_WiiU/content/assets/audio/" + rel,
        };
        for (const auto& c : candidates) {
            if (fileExists(c)) {
                return c;
            }
        }
    }

    return {};
}

struct SharedMeshNode : public MeshNode {
    std::shared_ptr<Mesh> sharedMesh;
};

struct OwnedMeshNode : public MeshNode {
    std::unique_ptr<Mesh> ownedMesh;
};

void fitMeshToView(OwnedMeshNode& node) {
    if (!node.mesh || node.mesh->vertices.empty()) return;
    Vec3 mn = node.mesh->vertices[0].pos;
    Vec3 mx = node.mesh->vertices[0].pos;

    for (const auto& v : node.mesh->vertices) {
        mn.x = std::min(mn.x, v.pos.x);
        mn.y = std::min(mn.y, v.pos.y);
        mn.z = std::min(mn.z, v.pos.z);
        mx.x = std::max(mx.x, v.pos.x);
        mx.y = std::max(mx.y, v.pos.y);
        mx.z = std::max(mx.z, v.pos.z);
    }

    Vec3 center = {(mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, (mn.z + mx.z) * 0.5f};
    Vec3 ext = {mx.x - mn.x, mx.y - mn.y, mx.z - mn.z};
    float maxDim = std::max(ext.x, std::max(ext.y, ext.z));
    float scale = (maxDim > 0.0001f) ? (2.2f / maxDim) : 1.0f;

    node.setLocalScale({scale, scale, scale});
    node.setLocalPosition({-center.x * scale, -center.y * scale - 0.45f, -center.z * scale});
}

bool nodeNameMatches(const std::string& actual, const std::string& expected) {
    if (actual == expected) return true;
    const std::string variantPrefix = expected + " [";
    return actual.rfind(variantPrefix, 0) == 0;
}

std::string pathParent(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    if (slash == std::string::npos) return {};
    return path.substr(0, slash);
}

std::string pathLeaf(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    if (slash == std::string::npos) return path;
    return path.substr(slash + 1);
}

Node* upgradePlaceholderNodeToSharedMeshNode(Node* existing) {
    if (!existing) {
        return nullptr;
    }
    if (auto* meshNode = dynamic_cast<SharedMeshNode*>(existing)) {
        return meshNode;
    }
    Node* parent = existing->parent;
    if (!parent) {
        return nullptr;
    }

    auto it = std::find_if(
        parent->children.begin(),
        parent->children.end(),
        [&](const std::unique_ptr<Node>& child) { return child.get() == existing; }
    );
    if (it == parent->children.end()) {
        return nullptr;
    }

    std::unique_ptr<Node> oldNode = std::move(*it);
    auto meshNode = std::make_unique<SharedMeshNode>();
    meshNode->name = oldNode->name;
    meshNode->parent = parent;
    meshNode->setVisible(oldNode->visible);
    meshNode->setModulateColor(oldNode->modulateColor);
    meshNode->ui = oldNode->ui;
    if(oldNode->hasUiSubtree) meshNode->markUiSubtree();
    if(oldNode->hasLabel3DSubtree) meshNode->markLabel3DSubtree();
    meshNode->setLocalTransformMatrix(oldNode->getLocalTransform());
    meshNode->children = std::move(oldNode->children);
    for (auto& child : meshNode->children) {
        child->parent = meshNode.get();
    }

    Node* raw = meshNode.get();
    *it = std::move(meshNode);
    Node::notifyTopologyChanged();
    return raw;
}

std::string normalizeScenePath(const std::string& path) { return content::normalizeScenePath(path); }
std::string resolveRelativeScenePath(const std::string& base, const std::string& path) {
    return content::resolveRelativeScenePath(base,path);
}

const content::LayoutManager* findLayoutManagerByScript(const content::SceneLayout& layout, const std::string& scriptPath) {
    for (const auto& manager : layout.managers) {
        if (manager.scriptPath == scriptPath) {
            return &manager;
        }
    }
    return nullptr;
}

const content::LayoutManager* findLayoutManagerByPath(const content::SceneLayout& layout, const std::string& path) {
    for (const auto& manager : layout.managers) {
        if (manager.path == path) {
            return &manager;
        }
    }
    return nullptr;
}

const content::LayoutManagerBinding* findLayoutManagerBinding(
    const content::LayoutManager* manager,
    const std::string& field,
    const char* kind = nullptr
) {
    if (!manager) {
        return nullptr;
    }
    for (const auto& binding : manager->bindings) {
        if (binding.field != field) {
            continue;
        }
        if (kind && binding.kind != kind) {
            continue;
        }
        return &binding;
    }
    return nullptr;
}

std::string resolveManagerNodeBinding(
    const content::LayoutManager* manager,
    const std::string& field,
    const std::string& fallback
) {
    const content::LayoutManagerBinding* binding = findLayoutManagerBinding(manager, field, "node");
    if (!binding || binding->stringValues.empty()) {
        return fallback;
    }
    return resolveRelativeScenePath(manager->path, binding->stringValues.front());
}

std::vector<std::string> resolveManagerNodeArrayBinding(
    const content::LayoutManager* manager,
    const std::string& field
) {
    std::vector<std::string> out;
    const content::LayoutManagerBinding* binding = findLayoutManagerBinding(manager, field, "node_array");
    if (!binding) {
        return out;
    }
    out.reserve(binding->stringValues.size());
    for (const auto& value : binding->stringValues) {
        out.push_back(resolveRelativeScenePath(manager->path, value));
    }
    return out;
}

bool resolveManagerBoolBinding(
    const content::LayoutManager* manager,
    const std::string& field,
    bool fallback
) {
    const content::LayoutManagerBinding* binding = findLayoutManagerBinding(manager, field, "bool");
    if (!binding) {
        return fallback;
    }
    return binding->boolValue;
}

float resolveManagerFloatBinding(
    const content::LayoutManager* manager,
    const std::string& field,
    float fallback
) {
    const content::LayoutManagerBinding* binding = findLayoutManagerBinding(manager, field, "float");
    if (!binding) {
        return fallback;
    }
    return binding->floatValue;
}

std::string resolveManagerStringBinding(
    const content::LayoutManager* manager,
    const std::string& field,
    const std::string& fallback
) {
    const content::LayoutManagerBinding* binding = findLayoutManagerBinding(manager, field, "string");
    if (!binding || binding->stringValues.empty()) {
        return fallback;
    }
    return binding->stringValues.front();
}

// ─── Phase 3: translated-manager runtime (DISABLED by default) ───────────────
// Instantiates the 1:1-translated managers from the layout, binds their @export
// refs to the right targets (a ref to another manager resolves to that manager's
// OBJECT, not the bare scene node), and drives their lifecycle. GUARDED behind
// kEnableManagerRuntime so the working hand-written runtime is never disturbed.
// Coexistence rule: migrate one system at a time, Cemu-verify, never run both.
// Phase-3 incremental migration. build() always constructs + binds ALL layout managers
// (they reference each other), but init()/tick() run ONLY for whitelisted stems below —
// so we migrate one self-contained system at a time, disabling its hand-written
// counterpart, and Cemu-verify. Empty whitelist = nothing runs (safe baseline = game
// unchanged). Always keep kEnableManagerRuntime=true once migrating.
static constexpr bool kEnableManagerRuntime = true;
static constexpr bool kValidateManagerConstruction = false;
static constexpr bool kValidateManagerInit = false;

// Stems whose init()/tick() are LIVE (the migrated systems). Add a system's manager
// stem(s) here and disable its hand-written equivalent in the same change.
static const std::unordered_set<std::string> kMigratedManagerStems = {
    "round_manager",
};
// BIG-BANG toggle: run init()/tick() for EVERY translated manager at once (full
// translated runtime alongside the hand-written game). Tried 2026-06-05: hits a long tail
// of per-manager binding/data crashes (heap corruption from unresolved @exports) AND
// conflicts with the hand-written game on START. Re-enabled to test the null-object
// sentinel fix (audit showed the crashes were null-bind heap corruption, now neutralized).
static constexpr bool kMigrateAllManagers = true;
// Excluded from the big-bang: complex sequence-driver coroutines that crash (unbound
// data / bad casts) or conflict hard with the hand-written game. Skipped so the rest of
// the runtime can be surveyed; each will be fixed/migrated deliberately later.
static const std::unordered_set<std::string> kExcludedManagerStems = {
    // Cleared: testing whether the null-object sentinel (unresolved node @exports now hit
    // a harmless Node, not nullptr) fixes the prior corruption crashes (intro/dialogue/…).
};
static bool managerStemMigrated(const std::string& stem) {
    if (kExcludedManagerStems.count(stem)) return false;
    return kMigrateAllManagers || kMigratedManagerStems.count(stem) != 0;
}

static std::string managerStemFromScript(const std::string& scriptPath) {
    std::string base = scriptPath;                       // "scripts/RoundManager.gd"
    if (auto s = base.find_last_of('/'); s != std::string::npos) base = base.substr(s + 1);
    if (base.size() > 3 && base.compare(base.size() - 3, 3, ".gd") == 0) base.resize(base.size() - 3);
    std::string out;                                     // RoundManager -> round_manager
    for (size_t i = 0; i < base.size(); ++i) {
        char c = base[i];
        if (c >= 'A' && c <= 'Z') { if (i) out += '_'; out += char(c - 'A' + 'a'); }
        else out += c;
    }
    return out;
}

struct ManagerRuntime {
    SceneSignalBindings signalBindings;
    bool signalBindingsReady = true;
    struct ActiveManagerSlot {
        ManagerInstance* m = nullptr;
        std::weak_ptr<int> life;
    };
    std::vector<ManagerInstance*> instances;
    std::vector<ActiveManagerSlot> tickList;
    std::vector<ActiveManagerSlot> inputList;
    std::vector<ActiveManagerSlot> unhandledInputList;
    std::vector<ScriptNodeBridge> scriptBridges;
    std::vector<std::unique_ptr<Node>> displacedAnchors;
    std::vector<std::unique_ptr<Node>> resourceObjects;
    std::vector<std::unique_ptr<Node>> detachedScripts;
    std::vector<std::unique_ptr<AudioStream>> ownedAudioStreams;
    std::vector<std::unique_ptr<CompressedTexture2D>> ownedTextures;
    std::vector<std::unique_ptr<PackedScene>> ownedPackedScenes;
    std::unordered_map<ManagerInstance*, std::weak_ptr<int>> lifetimes;
    std::vector<std::shared_ptr<ManagerRuntime>> prefabs;
    std::weak_ptr<int> prefabLifetime;
    std::shared_ptr<content::SceneLayout> ownedLayout;
    std::unique_ptr<AutoplayRuntime> prefabAutoplay;
    int playerScreenIndex = -1; // -1 = shared/scene, 0 = TV P1 prefab, 1 = DRC P2 prefab
    bool audioRoutingChecked = false;
    uint32_t tickPrunedTopo = 0;
    bool attached = true;
    std::unordered_map<std::string, std::unique_ptr<StandardMaterial3D>> materials;
    ~ManagerRuntime() { reset(); }
    std::unordered_map<std::string, Node*> managerByPath;   // scene path -> manager OBJECT
    std::unordered_map<std::string, int> speakerByPath;     // AudioStreamPlayer path -> AudioChannelHandle
    std::unordered_map<std::string, Node*> resourceById;    // sub_resource id -> constructed Resource object (shared)
    Node* sceneRoot = nullptr;
    const content::SceneLayout* layoutRef = nullptr;        // for LayoutResource lookup
    PlayerData* sharedPlayerData = nullptr;                  // one instance for all PlayerData* @exports
    Node* bindSentinel = nullptr; // Unassigned Godot exports stay null.

    struct Binder : ExportBinder {
        const content::LayoutManager* lm = nullptr;          // null when binding a Resource's props
        const std::vector<content::LayoutManagerBinding>* srcBinds = nullptr;  // manager bindings OR resource props
        ManagerRuntime* rt = nullptr;                        // for resolveResource (res/res_array binds)
        Node* root = nullptr;
        const std::unordered_map<std::string, Node*>* byPath = nullptr;
        PlayerData* sharedPlayerData = nullptr;
        Node* sentinel = nullptr;   // returned for node @exports that don't resolve

        const content::LayoutManagerBinding* find(const std::string& field, const char* kind) const {
            if (!srcBinds) return nullptr;
            for (const auto& b : *srcBinds) {
                if (b.field != field) continue;
                if (kind && b.kind != kind) continue;
                return &b;
            }
            return nullptr;
        }

        // resolveManagerNodeBinding/resolveManagerNodeArrayBinding already return
        // ABSOLUTE scene paths (resolveRelativeScenePath + normalizeScenePath walk
        // the manager-relative "../" NodePaths). Do NOT absolutize again here — a
        // second pass concatenates two absolute paths into garbage, every bind
        // silently misses byPath/getNode and lands on the sentinel.
        Node* resolve(const std::string& absPath) {
            if (absPath.empty()) return nullptr;
            if (byPath) { auto it = byPath->find(absPath); if (it != byPath->end()) return it->second; }
            return root ? root->getNode(absPath) : nullptr;
        }
        // Scalar node @export: a real scene node when it resolves, a constructed
        // custom-script Resource for a `res` bind, else the shared null-object
        // sentinel (NEVER null) so a manager writing through an unresolved @export
        // hits a harmless Node instead of corrupting low memory. Safe because the
        // port's UI node types (Control/ColorRect/Label3D/MeshInstance3D…) are all `Node`.
        Node* node(const std::string& f) override;                  // defined after ManagerRuntime
        std::vector<Node*> nodeArray(const std::string& f) override; // (needs resolveResource)
        std::string nodePath(const std::string& f) override {   // absolute scene path of a node bind
            return resolveManagerNodeBinding(lm, f, "");        // already absolute
        }
        AutoplayRuntime* autoplayRuntime() override {
            return (rt && rt->prefabAutoplay) ? rt->prefabAutoplay.get() : nullptr;
        }
        CompressedTexture2D* texture(const std::string& f) override {
            const auto* b = find(f, "texture");
            if (!b || b->stringValues.empty()) return nullptr;
            if (rt) {
                rt->ownedTextures.push_back(std::make_unique<CompressedTexture2D>(b->stringValues.front()));
                return rt->ownedTextures.back().get();
            }
            return new CompressedTexture2D(b->stringValues.front());
        }
        std::vector<CompressedTexture2D*> textureArray(const std::string& f) override {
            std::vector<CompressedTexture2D*> result;
            if (const auto* b = find(f, "texture_array")) {
                for (const auto& path : b->stringValues) {
                    if (rt) {
                        rt->ownedTextures.push_back(std::make_unique<CompressedTexture2D>(path));
                        result.push_back(rt->ownedTextures.back().get());
                    } else {
                        result.push_back(new CompressedTexture2D(path));
                    }
                }
            }
            return result;
        }
        StandardMaterial3D* material(const std::string& f) override {
            const auto* b = find(f, "material");
            return b && !b->stringValues.empty() && rt ? rt->resolveMaterial(b->stringValues.front()) : nullptr;
        }
        PackedScene* packedScene(const std::string& f) override {
            const auto* b = find(f, "packed_scene");
            if (!b || b->stringValues.empty()) return nullptr;
            if (rt) {
                rt->ownedPackedScenes.push_back(std::make_unique<PackedScene>(PackedScene{b->stringValues.front()}));
                return rt->ownedPackedScenes.back().get();
            }
            return new PackedScene{b->stringValues.front()};
        }
        Node* sceneNode(const std::string& f) override {
            const std::string path = resolveManagerNodeBinding(lm, f, "");
            // Engine-typed exports must address the actual Camera/Mesh/Control,
            // not a detached script component attached to that special node.
            if (root && !path.empty()) {
                if (Node* target = root->getNode(path)) {
                    target->markPropertyTracked();
                    return target;
                }
            }
            return node(f);
        }
        std::vector<Node*> sceneNodeArray(const std::string& f) override {
            const auto paths = resolveManagerNodeArrayBinding(lm, f);
            std::vector<Node*> result;
            result.reserve(paths.size());
            for (const auto& path : paths) {
                Node* target = (root && !path.empty()) ? root->getNode(path) : nullptr;
                if (target) target->markPropertyTracked();
                result.push_back(target);
            }
            return result;
        }
        PlayerData* playerData() override { return sharedPlayerData; }
        bool boolean(const std::string& f, bool d) override {
            const auto* b = find(f, "bool");
            return b ? b->boolValue : d;
        }
        float number(const std::string& f, float d) override {
            if (const auto* b = find(f, "float")) return b->floatValue;
            if (const auto* b = find(f, "int"))   return static_cast<float>(b->intValue);
            return d;
        }
        std::string str(const std::string& f, const std::string& d) override {
            const auto* b = find(f, "string");
            return (b && !b->stringValues.empty()) ? b->stringValues.front() : d;
        }
        AudioStream* audioStream(const std::string& f) override {
            const auto* b = find(f, "audio");
            auto makeStream = [&](std::string p) -> AudioStream* {
                if (rt) {
                    rt->ownedAudioStreams.push_back(std::make_unique<AudioStream>(AudioStream{std::move(p), -1}));
                    return rt->ownedAudioStreams.back().get();
                }
                return new AudioStream{std::move(p), -1};
            };
            if (b && !b->stringValues.empty()) return makeStream(b->stringValues.front());
            return makeStream({});   // silent default — never null (setStream is no-op-safe)
        }
        std::vector<int> speakerArray(const std::string& f) override;
        int speaker(const std::string& f) override;   // defined after ManagerRuntime (speakerByPath)
        std::vector<AudioStream*> audioArray(const std::string& f) override {
            std::vector<AudioStream*> out;
            auto makeStream = [&](std::string p) -> AudioStream* {
                if (rt) {
                    rt->ownedAudioStreams.push_back(std::make_unique<AudioStream>(AudioStream{std::move(p), -1}));
                    return rt->ownedAudioStreams.back().get();
                }
                return new AudioStream{std::move(p), -1};
            };
            if (const auto* b = find(f, "audio_array")) {
                out.reserve(b->stringValues.size());
                for (const auto& path : b->stringValues) out.push_back(makeStream(path));
                return out;
            }
            // node_array bind (e.g. speaker node lists typed Array[AudioStream] in the
            // translation): managers INDEX these — keep the size with silent defaults.
            if (const auto* b = find(f, "node_array")) {
                out.reserve(b->stringValues.size());
                for (std::size_t i = 0; i < b->stringValues.size(); ++i) out.push_back(makeStream({}));
            }
            return out;
        }
        std::vector<std::string> strArray(const std::string& f) override {
            const auto* b = find(f, "str_array");
            return b ? b->stringValues : std::vector<std::string>{};
        }
        std::vector<int> boolArray(const std::string& f) override {
            const auto* b = find(f, "bool_array");
            return b ? b->intValues : std::vector<int>{};
        }
        std::vector<float> numberArray(const std::string& f) override {
            const auto* b = find(f, "float_array");
            return b ? b->floatValues : std::vector<float>{};
        }
        std::vector<Vec3> vec3Array(const std::string& f) override {
            std::vector<Vec3> out;
            if (const auto* b = find(f, "vec3_array"))
                for (std::size_t i = 0; i + 2 < b->floatValues.size(); i += 3)
                    out.push_back({b->floatValues[i], b->floatValues[i + 1], b->floatValues[i + 2]});
            return out;
        }
        Vec3 vec3(const std::string& f, const Vec3& d) override {
            const auto* b = find(f, "vec3");
            return b ? b->vec3Value : d;
        }
        Color color(const std::string& f, const Color& d) override {
            Color result = d;
            if (const auto* binding = find(f, "raw"))
                if (!binding->stringValues.empty()) content::parseSceneColor(binding->stringValues[0], result);
            return result;
        }
        Vec2 vec2(const std::string& f, const Vec2& d) override {
            const auto* b = find(f, "vec2");
            return b ? Vec2{b->vec3Value.x, b->vec3Value.y} : d;
        }
    };

    ManagerRuntime* materialParent = nullptr;
    StandardMaterial3D* resolveMaterial(const std::string& id) {
        if (materialParent && id.find('/') != std::string::npos)
            if (auto* shared = materialParent->resolveMaterial(id)) return shared;
        auto found = materials.find(id);
        if (found != materials.end()) return found->second.get();
        if (!layoutRef) return nullptr;
        for (const auto& source : layoutRef->materials) if (source.id == id) {
            auto mat = std::make_unique<StandardMaterial3D>();
            mat->albedo_color = source.albedo; mat->emission = source.emission;
            mat->emission_enabled = source.emissionEnabled; mat->emission_energy = source.energy;
            mat->metallic = source.metallic; mat->roughness = source.roughness;
            mat->depth_draw_mode = source.depthDrawMode;
            mat->transparency = source.transparency; mat->texturePath = source.texture;
            auto* result = mat.get(); materials[id] = std::move(mat); return result;
        }
        return nullptr;
    }

    // Construct (once) the translated Resource class for a layout sub_resource id
    // and apply its resource_prop records. Shared per id — Godot SubResources are
    // shared within the scene, so two managers binding the same id must see the
    // same object. Returns the sentinel for unknown ids/classes — never null.
    Node* resolveResource(const std::string& id) {
        auto it = resourceById.find(id);
        if (it != resourceById.end()) return it->second;
        const content::LayoutResource* lr = nullptr;
        if (layoutRef)
            for (const auto& r : layoutRef->resources)
                if (r.id == id) { lr = &r; break; }
        const std::string stem = lr ? managerStemFromScript(lr->scriptPath) : std::string();
        ManagerInstance* mi = lr ? createManagerForScript(stem) : nullptr;
        if (!mi || !mi->obj) {
            WHBLogPrintf("[Mgr] resource %s (%s): no translated class — sentinel",
                         id.c_str(), stem.c_str());
            delete mi;
            resourceById[id] = bindSentinel;
            return bindSentinel;
        }
        Node* obj = mi->obj;
        delete mi;                       // lifecycle thunks unused for data Resources
        resourceObjects.emplace_back(obj);
        resourceById[id] = obj;          // insert BEFORE binding props (cycle-safe)
        Binder b;
        b.srcBinds = &lr->props;
        b.rt = this;
        b.sharedPlayerData = sharedPlayerData;
        b.sentinel = bindSentinel;
        bindManagerExports(stem, obj, b);
        return obj;
    }

    // Drop all per-scene state. MUST run before the scene tree is torn down /
    // replaced: swapped-in manager objects are OWNED by that tree and die with
    // it, so keeping instances would leave dangling thunks ticking every frame.
    // (Non-swapped objects, resource objects and engine speaker channels leak
    // per reload — small and bounded; reclaim when scene reload matters.)
    void reset() {
        scriptBridges.clear();
        signalBindings.clear();
        signalBindingsReady = true;
        for (ManagerInstance* m : instances) delete m;   // thunks only; objs owned by the tree
        instances.clear();
        tickList.clear();
        inputList.clear();
        unhandledInputList.clear();
        lifetimes.clear();
        prefabs.clear();
        materials.clear();
        resourceObjects.clear();
        detachedScripts.clear();
        displacedAnchors.clear();
        ownedAudioStreams.clear();
        ownedTextures.clear();
        ownedPackedScenes.clear();
        ownedLayout.reset();
        managerByPath.clear();
        if (g_audio) for (const auto& [path,handle] : speakerByPath) g_audio->stopSpeaker(handle);
        speakerByPath.clear();
        resourceById.clear();
        layoutRef = nullptr;
        sharedPlayerData = nullptr;
        playerScreenIndex = -1;
        audioRoutingChecked = false;
        tickPrunedTopo = 0;
    }

    void build(const content::SceneLayout& layout, Node* root, PlayerData* inheritedPlayerData = nullptr, ManagerRuntime* parentRuntime = nullptr) {
        reset();
        materialParent = parentRuntime;
        layoutRef = &layout;
        sceneRoot = root;
        if (!parentRuntime) {
            ProjectSettings::configure(layout.projectSettings);
            audio_server_properties::configure(layout.audioServerProperties);
        }
        std::vector<const content::LayoutManager*> lms;
        int skipped = 0;
        for (const auto& lm : layout.managers) {          // pass 1: instantiate + index
            const std::string stem = managerStemFromScript(lm.scriptPath);
            ManagerInstance* m = createManagerForScript(stem);
            if (!m) { ++skipped; continue; }              // no factory entry (hand-written/excluded)
            instances.push_back(m);
            lifetimes[m] = m->obj->lifetime;
            lms.push_back(&lm);
            managerByPath[lm.path] = m->obj;
        }
        // pass 1.5: Godot parity — the script instance IS a scene node. REPLACE the
        // placeholder tree node with the manager object: it takes the placeholder's
        // identity (name/transform/visibility/UI), adopts its children and its slot
        // in the parent, so child scans (CheckInteractionBranch, PickupIndicator
        // lookups) find the real typed objects and this->parent walks the real
        // tree. Managers whose path has no tree node just get parent wiring (the
        // sentinel when even that is missing — parent-> writes stay harmless).
        int swapped = 0;
        for (size_t i = 0; i < instances.size(); ++i) {
            const std::string& mpath = lms[i]->path;
            std::string parentPath;
            std::string leaf = mpath;
            if (auto s = mpath.find_last_of('/'); s != std::string::npos) {
                parentPath = mpath.substr(0, s);
                leaf = mpath.substr(s + 1);
            }
            Node* obj = instances[i]->obj;
            obj->name = leaf;
            Node* parentNode = nullptr;
            if (root) parentNode = parentPath.empty() ? root : root->getNode(parentPath);
            Node* placeholderNode = nullptr;
            if (parentNode)
                for (auto& c : parentNode->children)
                    if (c->name == leaf) { placeholderNode = c.get(); break; }
            // Swap ONLY plain "Node"-typed manager anchors. Managers that live on
            // SPECIAL runtime nodes (Camera3D -> CameraNode, MeshInstance3D ->
            // MeshNode, Label3D, …) must NOT replace them: the renderer/camera
            // paths hold typed pointers to those exact objects (deleting the real
            // CameraNode was a hard heap-corruption). Those managers get parent
            // wiring only.
            if (mpath == ".") placeholderNode = root;
            if (placeholderNode) {
                placeholderNode->scriptInstance = obj;
                placeholderNode->markPropertyTracked();
            }
            obj->markPropertyTracked();
            if (parentNode) parentNode->markPropertyTracked();
            const bool plainAnchor = (lms[i]->type == "Node");
            if (plainAnchor && placeholderNode && placeholderNode != obj) {
                obj->position = placeholderNode->position;
                obj->rotation = placeholderNode->rotation;
                obj->scale = placeholderNode->scale;
                obj->rotation_degrees = placeholderNode->rotation_degrees;
                obj->visible = placeholderNode->visible;
                obj->modulateColor = placeholderNode->modulateColor;
                obj->visibilityRangeEnd = placeholderNode->visibilityRangeEnd;
                obj->ui = placeholderNode->ui;
                obj->text = placeholderNode->text;
                obj->collision_layer = placeholderNode->collision_layer;
                obj->collision_mask = placeholderNode->collision_mask;
                obj->children = std::move(placeholderNode->children);
                for (auto& c : obj->children) c->parent = obj;
                obj->parent = parentNode;
                for (auto& slot : parentNode->children) {
                    if (slot.get() == placeholderNode) {
                        slot.release();
                        slot.reset(obj);   // the tree now owns the manager object
                        break;
                    }
                }
                // Retain anchors for existing within-scene observers, then
                // reclaim them on deferred scene teardown after timers/animations.
                placeholderNode->parent = nullptr;
                displacedAnchors.emplace_back(placeholderNode);
                ++swapped;
            } else {
                obj->parent = placeholderNode ? placeholderNode->parent : parentNode;
                obj->scriptHost = placeholderNode;
                if (placeholderNode) {
                    obj->ui = placeholderNode->ui;
                    obj->position = placeholderNode->getLocalPosition();
                    obj->rotation = placeholderNode->getLocalRotationQuaternion();
                    obj->scale = placeholderNode->getLocalScale();
                    obj->visible = placeholderNode->visible;
                    obj->text = placeholderNode->text;
                }
                if (placeholderNode) scriptBridges.emplace_back(obj, placeholderNode);
                detachedScripts.emplace_back(obj);
            }
        }
        WHBLogPrintf("[Mgr] tree swap: %d managers replaced their scene nodes", swapped);
        // Speakers: one audio-engine channel per AudioStreamPlayer node, with the
        // scene's exact stream/volume_db/pitch_scale, so AudioChannelHandle
        // @exports bind to real channels (created before pass 2 binds them).
        if (g_audio) {
            if (!g_audio->configureBuses(layout.audioBuses)) WHBLogPrint("[Audio] Invalid bus routing");
            else if (!layout.audioBuses.empty()) g_audio->configureLowPass(layout.audioLowPass);
            int withStream = 0;
            for (const auto& sp : layout.speakers) {
                const int h = g_audio->createSpeaker();
                if (!sp.streamPath.empty()) { g_audio->setStream(h, sp.streamPath); ++withStream; }
                g_audio->setVolume(h, sp.volumeDb);
                g_audio->setPitch(h, sp.pitchScale);
                g_audio->setSpeakerBus(h, sp.bus);
                g_audio->configureSpeakerPlayback(h, sp.looping, sp.maxPolyphony);
                speakerByPath[sp.path] = h;
            }
            WHBLogPrintf("[Mgr] speakers: %zu created (%d with streams)",
                         layout.speakers.size(), withStream);
        }
        // Physics picking: rebuild the collider set for this scene (translated
        // MouseRaycast/InteractionManager drive gd_intersect_ray through it).
        if (!inheritedPlayerData) g_scenePicking.build(layout, root);
        WHBLogPrintf("[Mgr] picking: %zu colliders", g_scenePicking.size());
        sharedPlayerData = inheritedPlayerData ? inheritedPlayerData : makeSharedPlayerDataFromGlobals();   // one instance for all PlayerData* @exports
        for (size_t i = 0; i < instances.size(); ++i) {   // pass 2: bind @exports
            Binder b; b.lm = lms[i]; b.srcBinds = &lms[i]->bindings; b.rt = this;
            b.root = root; b.byPath = &managerByPath;
            b.sharedPlayerData = sharedPlayerData;
            b.sentinel = bindSentinel;
            bindManagerExports(instances[i]->scriptStem, instances[i]->obj, b);
        }
        for (const auto& link : layout.materialLinks) {
            Node* node = root ? root->getNode(link.path) : nullptr;
            if (!node) continue;
            if (link.overrideAll) node->material_override = resolveMaterial(link.material);
            else node->authoredMaterial = resolveMaterial(link.material);
        }
        const auto resolveScript = [&](const std::string& path) -> Node* {
            const auto script = managerByPath.find(path);
            if (script != managerByPath.end()) return script->second;
            return root ? root->getNode(path) : nullptr;
        };
        signalBindingsReady = signalBindings.bind(
            layout.signalConnections,
            [&](const std::string& path, const std::string& signal) -> GodotSignal* {
                if (Node* script = resolveScript(path)) {
                    if (auto* declared = script->declaredSignal(signal)) return declared;
                }
                Node* engineNode = root ? root->getNode(path) : nullptr;
                return engineNode ? &engineNode->signal(signal) : nullptr;
            },
            resolveScript,
            [](const std::string& message) { WHBLogPrintf("[Scene signal] %s", message.c_str()); });
        // Pre-filter active tick/input dispatch tables so per-frame tick() and routeInput()
        // never walk 400+ inert managers or perform unordered_map / string-set lookups.
        tickList.clear();
        inputList.clear();
        unhandledInputList.clear();
        for (ManagerInstance* m : instances) {
            if (!m || !managerStemMigrated(m->scriptStem)) continue;
            const auto& life = lifetimes[m];
            if (m->update)           tickList.push_back({m, life});
            if (m->onInput)          inputList.push_back({m, life});
            if (m->onUnhandledInput) unhandledInputList.push_back({m, life});
        }
        WHBLogPrintf("[Mgr] built: %zu constructed (%d skipped, %zu tick, %zu input), bound; PlayerData @ %p "
                     "(hasSignedWaiver=%d batch=%d)",
                     instances.size(), skipped, tickList.size(), inputList.size(), (void*)sharedPlayerData,
                     (int)playerDataHasSignedWaiver(sharedPlayerData),
                     playerDataBatchIndex(sharedPlayerData));
    }
    void ready() {   // init() only the migrated (whitelisted) managers
        if (!signalBindingsReady) return;
        int ran = 0;
        std::vector<ManagerInstance*> readyOrder;
        std::unordered_map<Node*,ManagerInstance*> scripts;
        for(auto* instance:instances) scripts[instance->obj->scriptHost ? instance->obj->scriptHost : instance->obj] = instance;
        std::function<void(Node*)> walk = [&](Node* node) {
            if(!node) return;
            for(auto& child:node->children) walk(child.get());
            if(auto found=scripts.find(node); found!=scripts.end()) readyOrder.push_back(found->second);
        };
        walk(sceneRoot);
        std::unordered_map<Node*, size_t> bridgeByScript;
        bridgeByScript.reserve(scriptBridges.size());
        for (size_t i = 0; i < scriptBridges.size(); ++i) {
            bridgeByScript[scriptBridges[i].scriptNode()] = i;
        }
        for (ManagerInstance* m : readyOrder) {
            if (lifetimes[m].expired()) continue;
            if (!m->init || !managerStemMigrated(m->scriptStem)) continue;
            m->init();
            if (auto bit = bridgeByScript.find(m->obj); bit != bridgeByScript.end()) {
                scriptBridges[bit->second].synchronize();
            }
            ++ran;
        }
        synchronizeScripts();
        WHBLogPrintf("[Mgr] ready: %d migrated manager(s) init'd (of %zu constructed)",
                     ran, instances.size());
    }
    void applyViewPose(int viewer) {
        if(prefabAutoplay)prefabAutoplay->applyMirroredPose(playerScreenIndex>=0 && playerScreenIndex!=viewer);
        for(auto& scope:prefabs)if(!scope->prefabLifetime.expired())scope->applyViewPose(viewer);
    }
    void clearViewPose() {
        if(prefabAutoplay)prefabAutoplay->clearMirroredPose();
        for(auto& scope:prefabs)if(!scope->prefabLifetime.expired())scope->clearViewPose();
    }
    void synchronizeScripts() { for (auto& bridge : scriptBridges) bridge.synchronize(); }
    void resolvePlayerScreenAudioRouting() {
        if (playerScreenIndex >= 0 || audioRoutingChecked || !GlobalSteam.local_dual_screen) return;
        bool hasUserProps = false;
        for (ManagerInstance* m : instances) {
            if (m->scriptStem == "m_p__user_instance_properties" && m->obj) {
                hasUserProps = true;
                auto* p = static_cast<MP_UserInstanceProperties*>(m->obj);
                const int s = GlobalSteam.screen_index_for_user(p->user_id);
                if (s == 0 || s == 1) {
                    playerScreenIndex = s;
                    audioRoutingChecked = true;
                    if (g_audio) {
                        const AudioRoute personalRoute = (s == 0) ? AudioRoute::TVOnly : AudioRoute::DRCOnly;
                        int personalCount = 0;
                        for (const auto& kv : speakerByPath) {
                            if (mp_runtime::isPersonalPrefabSpeakerPath(kv.first)) {
                                g_audio->setSpeakerRoute(kv.second, personalRoute);
                                ++personalCount;
                            } else {
                                g_audio->setSpeakerRoute(kv.second, AudioRoute::Both);
                            }
                        }
                        WHBLogPrintf("[Audio] Routed player %d (%s): %d personal speaker(s) -> %s, %zu shared",
                                     s, p->user_name.c_str(), personalCount,
                                     s == 0 ? "TV" : "DRC",
                                     speakerByPath.size() - static_cast<size_t>(personalCount));
                    }
                }
                break;
            }
        }
        if (!hasUserProps) audioRoutingChecked = true;
    }
    void tick(float dt, bool isRootCall = true) {   // tick() only the migrated managers that define update()
        if (!signalBindingsReady) return;
        if (!attached) return;
        if (isRootCall) clearViewPose();
        resolvePlayerScreenAudioRouting();
        if (prefabAutoplay) prefabAutoplay->process(dt);
        if (!scriptBridges.empty()) synchronizeScripts();
        const uint32_t topo = Node::getTopologyVersion();
        if (tickPrunedTopo != topo) {
            tickPrunedTopo = topo;
            tickList.erase(std::remove_if(tickList.begin(), tickList.end(),
                [](const ActiveManagerSlot& s) { return s.life.expired(); }), tickList.end());
            for (const auto& slot : tickList) {
                if (!slot.life.expired()) slot.m->update(dt);
            }
        } else {
            for (const auto& slot : tickList) {
                slot.m->update(dt);
            }
        }
        if (!scriptBridges.empty()) synchronizeScripts();
        prefabs.erase(std::remove_if(prefabs.begin(), prefabs.end(),
            [](const auto& scope) { return scope->prefabLifetime.expired(); }), prefabs.end());
        // A manager can instantiate another prefab during its update.
        const size_t count = prefabs.size();
        for (size_t i = 0; i < count; ++i) { auto scope = prefabs[i]; scope->tick(dt, false); }
    }
    bool call(const std::string& path, const std::string& method) {
        if (!signalBindingsReady) return false;
        auto found = managerByPath.find(path);
        if (found == managerByPath.end()) return false;
        for (ManagerInstance* manager : instances)
            if (manager->obj == found->second && managerStemMigrated(manager->scriptStem))
                return invokeManagerMethod(manager->scriptStem, manager->obj, method);
        return false;
    }
    // Deliver one input event to the migrated managers: _input pass first, then
    // _unhandled_input (Godot's order; UI consumption between the passes is not
    // modelled — per-system flips will handle any double-consume conflicts).
    void routeInput(InputEvent* e) {
        if (!signalBindingsReady) return;
        resolvePlayerScreenAudioRouting();
        if (playerScreenIndex >= 0 && e && e->player_index >= 0 && e->player_index != playerScreenIndex) {
            return;
        }
        const bool routeToSceneInstances = (playerScreenIndex >= 0 || !e || e->player_index <= 0);
        if (routeToSceneInstances) {
            for (const auto& slot : inputList)
                if (!slot.life.expired()) slot.m->onInput(e);
            for (const auto& slot : unhandledInputList)
                if (!slot.life.expired()) slot.m->onUnhandledInput(e);
        }
        const size_t count = prefabs.size();
        for (size_t i = 0; i < count; ++i) {
            auto scope = prefabs[i];
            if (scope->attached && !scope->prefabLifetime.expired()) scope->routeInput(e);
        }
    }
};

static ManagerRuntime g_managerRuntime;
static const bool viewPoseHook=[](){mp_runtime::onViewPerspective=[](int viewer){g_managerRuntime.applyViewPose(viewer);};return true;}();
int lookupRuntimeSpeaker(const std::string& sourcePath) {
    std::string path = sourcePath;
    if (path.rfind("/root/", 0) == 0) {
        const size_t slash = path.find('/', 6);
        path = slash == std::string::npos ? "" : path.substr(slash + 1);
    }
    auto found = g_managerRuntime.speakerByPath.find(path);
    return found == g_managerRuntime.speakerByPath.end() ? 0 : found->second;
}

// Synthesizes Godot InputEvents from the port's per-frame InputState and feeds
// them to the translated managers. One event per edge, exactly like Godot:
//  - pointer motion  -> InputEventMouseMotion (position + relative)
//  - primary press   -> InputEventMouseButton LEFT pressed (GamePad A / touch)
//  - primary release -> InputEventMouseButton LEFT released
//  - touch begin/end -> InputEventScreenTouch pressed/released
//  - action edges    -> generic events carrying the Godot action name, so
//    event->is_action_pressed/released work (names the managers actually query).
static bool translatedControllerActive();

struct ManagerInputRouter {
    // Pointer (mouse/touch) events are delivered only while a flipped system
    // owns the pointer (currently: the SIGNATURE phase). Until the interaction/
    // intro systems migrate, unrestricted clicks would drive the translated
    // InteractionManager in parallel with the hand-written game (doors, shotgun).
    // Action-key events (ui_*, reset, …) always flow. Set from the main loop.
    bool pointerEnabled = false;
    bool prevPointerDown = false;
    bool prevTouchActive = false;
    bool prevPlayerPointerDown[2] = {false, false};
    bool prevPlayerSecondaryDown[2] = {false, false};
    Vec2 prevPlayerRightStick[2] = {{0.0f, 0.0f}, {0.0f, 0.0f}};

    static constexpr const char* kEventActions[] = {
        "ui_accept", "ui_cancel", "ui_left", "ui_right", "ui_up", "ui_down",
        "reset", "exit game", "free look toggle",
    };

    void dispatchDualPlayer(ManagerRuntime& rt, InputManager& im) {
        for (int p = 0; p < 2; ++p) {
            const InputState& s = im.getPlayerState(p);
            const Vec2 cursorGodot = {s.cursorPos.x * kPortToGodotPointer,
                                      s.cursorPos.y * kPortToGodotPointer};
            if (s.mouseMoved || s.cursorDelta.x != 0.0f || s.cursorDelta.y != 0.0f) {
                InputEventMouseMotion motion;
                motion.player_index = p;
                motion.position = cursorGodot;
                motion.relative = {s.cursorDelta.x * kPortToGodotPointer,
                                   s.cursorDelta.y * kPortToGodotPointer};
                rt.routeInput(&motion);
            }
            Vec2 lookStick = s.rightStick;
            if (s.hold[ACTION_FREE_LOOK_TOGGLE]
                    && std::fabs(lookStick.x) < 0.02f && std::fabs(lookStick.y) < 0.02f) {
                lookStick = s.leftStick;
            }
            if (std::fabs(lookStick.x - prevPlayerRightStick[p].x) > 0.005f
                    || std::fabs(lookStick.x) > 0.01f) {
                InputEventJoypadMotion joyX;
                joyX.player_index = p;
                joyX.axis = 0;
                joyX.axis_value = lookStick.x;
                rt.routeInput(&joyX);
            }
            if (std::fabs(lookStick.y - prevPlayerRightStick[p].y) > 0.005f
                    || std::fabs(lookStick.y) > 0.01f) {
                InputEventJoypadMotion joyY;
                joyY.player_index = p;
                joyY.axis = 1;
                joyY.axis_value = -lookStick.y;
                rt.routeInput(&joyY);
            }
            prevPlayerRightStick[p] = lookStick;
            const bool pDown = s.pointerPrimaryDown || s.isPressed(ACTION_CONFIRM);
            if (pDown && !prevPlayerPointerDown[p]) {
                // A fresh touch tap can jump to a new screen position and press on the
                // exact same frame. Refresh this player's raycast and interaction branch
                // at cursorGodot BEFORE delivering the click so it never clicks the old spot.
                if (MP_UserInstanceProperties* props = mp_runtime::localPlayerProps(p)) {
                    if (props->mouse_raycast) {
                        props->mouse_raycast->mouse = cursorGodot;
                        props->mouse_raycast->eventpos = cursorGodot;
                        if (props->mouse_raycast->getting_selection && !props->mouse_raycast->controller_overriding) {
                            props->mouse_raycast->get_selection();
                        }
                    }
                    if (props->interaction && props->is_active
                            && (!props->camera_look || !props->camera_look->looking_active)
                            && props->major_permission_enabled) {
                        props->interaction->CheckPickupLerp();
                        props->interaction->CheckInteractionBranch();
                        if (props->interaction->checking) props->interaction->CheckIfHovering();
                    }
                }
                InputEventMouseButton press;
                press.player_index = p;
                press.button_index = MOUSE_BUTTON_LEFT;
                press.pressed = true;
                press.position = cursorGodot;
                rt.routeInput(&press);
            } else if (!pDown && prevPlayerPointerDown[p]) {
                InputEventMouseButton rel;
                rel.player_index = p;
                rel.button_index = MOUSE_BUTTON_LEFT;
                rel.pressed = false;
                rel.position = cursorGodot;
                rt.routeInput(&rel);
            }
            prevPlayerPointerDown[p] = pDown;

            const bool secDown = s.pointerSecondaryDown;
            if (secDown && !prevPlayerSecondaryDown[p]) {
                InputEventMouseButton press;
                press.player_index = p;
                press.button_index = MOUSE_BUTTON_RIGHT;
                press.pressed = true;
                press.position = cursorGodot;
                rt.routeInput(&press);
            } else if (!secDown && prevPlayerSecondaryDown[p]) {
                InputEventMouseButton rel;
                rel.player_index = p;
                rel.button_index = MOUSE_BUTTON_RIGHT;
                rel.pressed = false;
                rel.position = cursorGodot;
                rt.routeInput(&rel);
            }
            prevPlayerSecondaryDown[p] = secDown;

            for (const char* action : kEventActions) {
                if (OpenBRGlobal.pointer_controls && (std::string(action)=="ui_accept" || std::string(action)=="ui_left" || std::string(action)=="ui_right" || std::string(action)=="ui_up" || std::string(action)=="ui_down")) continue;
                if (im.isPlayerActionJustPressed(p, action)) {
                    InputEventKey ev;
                    ev.player_index = p;
                    ev.pressed = true;
                    ev.actions.push_back(action);
                    rt.routeInput(&ev);
                } else if (im.isPlayerActionJustReleased(p, action)) {
                    InputEventKey ev;
                    ev.player_index = p;
                    ev.pressed = false;
                    ev.actions.push_back(action);
                    rt.routeInput(&ev);
                }
            }
        }
    }

    void dispatch(ManagerRuntime& rt, const InputState& s, InputManager& im) {
        // Pointer positions are delivered in GODOT viewport space (960x540) —
        // the translated managers' native coordinates (raycast unprojection,
        // mouseRaycastVector controller overrides, Control math).
        const Vec2 cursorGodot = {s.cursorPos.x * kPortToGodotPointer,
                                  s.cursorPos.y * kPortToGodotPointer};
        if (!pointerEnabled) {
            prevPointerDown = s.pointerPrimaryDown || (s.isPressed(ACTION_CONFIRM) && !translatedControllerActive());
            prevTouchActive = s.touchActive;
            dispatchActionKeys(rt, im);
            return;
        }
        if (s.mouseMoved || s.cursorDelta.x != 0.0f || s.cursorDelta.y != 0.0f) {
            InputEventMouseMotion motion;
            motion.position = cursorGodot;
            motion.relative = {s.cursorDelta.x * kPortToGodotPointer,
                               s.cursorDelta.y * kPortToGodotPointer};
            rt.routeInput(&motion);
        }
        // Primary click = SDL left mouse (Cemu) OR the confirm button (VPAD A —
        // pointerPrimary* is mouse-only, so on hardware A must click too; the
        // port's UX is stick-pointer + A, matching the original's mouse click).
        const bool pointerDown = s.pointerPrimaryDown || (s.isPressed(ACTION_CONFIRM) && !translatedControllerActive());
        if (pointerDown && !prevPointerDown) {
            // A fresh touch can move and press in one frame. Resolve the source
            // ray at the new coordinates before selecting its interaction branch.
            for(auto* manager:rt.instances) if(manager->scriptStem=="mouse_raycast")
                if(auto method=manager->obj->resolveScriptMethod("get_selection",0)) method({});
            for(auto* manager:rt.instances) if(manager->scriptStem=="interaction_manager") {
                auto* interaction=static_cast<InteractionManager*>(manager->obj);
                interaction->CheckPickupLerp(); interaction->CheckInteractionBranch();
            }
            InputEventMouseButton press;
            press.button_index = MOUSE_BUTTON_LEFT;
            press.pressed = true;
            press.position = cursorGodot;
            rt.routeInput(&press);
        } else if (!pointerDown && prevPointerDown) {
            InputEventMouseButton release;
            release.button_index = MOUSE_BUTTON_LEFT;
            release.pressed = false;
            release.position = cursorGodot;
            rt.routeInput(&release);
        }
        prevPointerDown = pointerDown;

        if (s.touchActive != prevTouchActive) {
            InputEventScreenTouch touch;
            touch.pressed = s.touchActive;
            const Vec2 base = s.touchActive ? s.touchPos : s.cursorPos;
            touch.position = {base.x * kPortToGodotPointer, base.y * kPortToGodotPointer};
            rt.routeInput(&touch);
        }
        prevTouchActive = s.touchActive;

        dispatchActionKeys(rt, im);
    }

    void dispatchActionKeys(ManagerRuntime& rt, InputManager& im) {
        for (const char* action : kEventActions) {
            if (OpenBRGlobal.pointer_controls && (std::string(action)=="ui_accept" || std::string(action)=="ui_left" || std::string(action)=="ui_right" || std::string(action)=="ui_up" || std::string(action)=="ui_down")) continue;
            if (im.isActionJustPressed(action)) {
                InputEventKey ev;
                ev.pressed = true;
                ev.actions.push_back(action);
                rt.routeInput(&ev);
            } else if (im.isActionJustReleased(action)) {
                InputEventKey ev;
                ev.pressed = false;
                ev.actions.push_back(action);
                rt.routeInput(&ev);
            }
        }
    }
};

static ManagerInputRouter g_managerInputRouter;

std::vector<int> ManagerRuntime::Binder::speakerArray(const std::string& field) {
    std::vector<int> result;
    if(!rt)return result;
    for(const auto& path:resolveManagerNodeArrayBinding(lm,field)) {
        const auto found=rt->speakerByPath.find(path);
        result.push_back(found==rt->speakerByPath.end() ? 0 : found->second);
    }
    return result;
}

int ManagerRuntime::Binder::speaker(const std::string& f) {
    if (!rt) return 0;
    const std::string abs = resolveManagerNodeBinding(lm, f, "");
    if (abs.empty()) return 0;
    auto it = rt->speakerByPath.find(abs);
    return it != rt->speakerByPath.end() ? it->second : 0;
}

Node* ManagerRuntime::Binder::node(const std::string& f) {
    // An unassigned optional multiplayer reference is null in the original
    // single-player scene. A non-null sentinel incorrectly enters MP health/RPC
    // branches and can leave the game waiting for a peer that does not exist.
    if (f == "mp" && !OpenBRGlobal.is_multiplayer) return nullptr;
    if (const auto* rb = find(f, "res"); rb && rt && !rb->stringValues.empty())
        return rt->resolveResource(rb->stringValues.front());
    Node* n = resolve(resolveManagerNodeBinding(lm, f, ""));
    if (n) n->markPropertyTracked();
    return n ? n : sentinel;
}

std::vector<Node*> ManagerRuntime::Binder::nodeArray(const std::string& f) {
    std::vector<Node*> out;
    if (const auto* rb = find(f, "res_array"); rb && rt) {
        out.reserve(rb->stringValues.size());
        for (const auto& id : rb->stringValues) out.push_back(rt->resolveResource(id));
        return out;
    }
    const auto paths = resolveManagerNodeArrayBinding(lm, f);
    out.reserve(paths.size());
    for (const auto& p : paths) {
        Node* n = p.empty() ? nullptr : resolve(p);
        if (n) n->markPropertyTracked();
        out.push_back(n);
    }
    return out;
}



// ── Signature-machine flip ───────────────────────────────────────────────────
// The waiver/signature phase runs on the TRANSLATED Signature manager (waiver
// pickup, 3D key clicks via picking, letters/LEDs/marker, GOD check, punch,
// put-away). The hand-written signature state machine stays INACTIVE; after the
// translated flow signs the waiver, main.cpp bridges back to the hand-written
// gameplay loop (gd_round_flow_migrated() keeps the translated round parked).
static constexpr bool kUseTranslatedSignature = true;

static Signature* translatedSignature() {
    auto it = g_managerRuntime.managerByPath.find("standalone managers/signature manager");
    return it != g_managerRuntime.managerByPath.end()
        ? static_cast<Signature*>(it->second) : nullptr;
}

// The original's cursor is the OS mouse cursor (CursorManager only toggles
// mouse mode / custom images — no-ops on Wii U). The port's drawn cursor is the
// platform cursor backend: render it whenever the translated CursorManager says
// the cursor is visible.
static bool translatedCursorVisible() {
    const auto it=g_managerRuntime.managerByPath.find("standalone managers/cursor manager");
    if(it==g_managerRuntime.managerByPath.end()) return false;
    if(auto* mp=dynamic_cast<MP_CursorManager*>(it->second)) return mp->cursor_visible && !mp->controller_active;
    if(auto* sp=dynamic_cast<CursorManager*>(it->second)) return sp->cursor_visible && !sp->controller_active;
    return false;
}

static bool translatedControllerActive() {
    const auto it=g_managerRuntime.managerByPath.find("standalone managers/cursor manager");
    if(it==g_managerRuntime.managerByPath.end()) return false;
    if(auto* mp=dynamic_cast<MP_CursorManager*>(it->second)) return mp->controller_active;
    if(auto* sp=dynamic_cast<CursorManager*>(it->second)) return sp->controller_active;
    return false;
}

#if OPENBR_AUTO_PLAY
// Test driver invokes the same source methods only when their authored
// interaction branch is enabled. Survey save data is isolated by AUTO_START.
static void advanceGameplaySurvey(float dt) {
    static int stage = 0;
    static float settle = 0;
    static float sceneTime = 0;
    static std::weak_ptr<int> previousScene;
    static std::string scenario = [] { std::ifstream file("/vol/content/survey-data/scenario.txt"); std::string value; std::getline(file,value); return value; }();
    struct OldItem { Node* node; std::weak_ptr<int> life; Vec3 position; };
    static std::vector<OldItem> oldItems;
    static bool requestedClear = false, observedClearMovement = false, clearPassed = false;

    if (g_managerRuntime.sceneRoot && previousScene.lock() != g_managerRuntime.sceneRoot->lifetime) {
        stage=0; settle=0; sceneTime=0; previousScene=g_managerRuntime.sceneRoot->lifetime;
    }
    // Survey enumeration must follow the same lifetime rules as input/tick slots.
    // Scene callbacks can free interaction nodes while manager thunks remain.
    auto liveInstances = g_managerRuntime.instances;
    std::erase_if(liveInstances, [](ManagerInstance* instance) {
        auto found = g_managerRuntime.lifetimes.find(instance);
        return found == g_managerRuntime.lifetimes.end() || found->second.expired();
    });
    settle += dt; sceneTime += dt;
    static float report = 0;
    report += dt;
    if (report > .5f) {
        report = 0;
        const int music=lookupRuntimeSpeaker("speaker parent/speaker_main music");
        const auto* effect=g_audio->getBusEffect(1,0);
        WHBLogPrintf("[Native audio] t=%.3f stage=%d volume=%.4f pitch=%.4f cutoff=%.4f bus=%d voices=%d path=%s",sceneTime,stage,
            g_audio->getVolume(music),g_audio->getPitch(music),effect ? effect->cutoff_hz : -1,
            g_audio->getSpeakerBus(music),g_audio->activeVoicesOnBus(g_audio->getSpeakerBus(music)),
            g_audio->getStreamPath(music).c_str());
        auto* sign = translatedSignature();
        if (sign && sign->roundManager) {
            auto* round = sign->roundManager;
            if (sceneTime>60 && sceneTime<61) for(const char* leaf : {"compartment user_briefcase","compartment user_briefcase/compartment user_briefcase2","compartment enemy_briefcase"}) {
                Node* node=g_managerRuntime.sceneRoot->getNode(std::string("tabletop parent/main tabletop/compartments parent/")+leaf);
                if (!node) continue;
                const Mat4 m=node->getGlobalTransform();
                WHBLogPrintf("[Compartment] %s world=(%.6f,%.6f,%.6f) basis=(%.4f,%.4f,%.4f;%.4f,%.4f,%.4f;%.4f,%.4f,%.4f)",leaf,m.m[12],m.m[13],m.m[14],m.m[0],m.m[1],m.m[2],m.m[4],m.m[5],m.m[6],m.m[8],m.m[9],m.m[10]);
            }
            WHBLogPrintf("[Survey] stage=%d batch=%d round=%d HP=%d/%d",stage,
                playerDataBatchIndex(g_managerRuntime.sharedPlayerData),round->currentRound,
                round->health_player,round->health_opponent);
        }
    }
    if (requestedClear && !clearPassed) {
        int alive = 0;
        for (const auto& item : oldItems) if (!item.life.expired()) {
            ++alive;
            const Vec3 position = item.node->globalPosition();
            if ((position-item.position).length() > 0.01f) observedClearMovement = true;
        }
        if (!alive) {
            clearPassed = true;
            WHBLogPrintf("[Survey] round clear animation and deletion %s", observedClearMovement ? "PASS" : "FAIL");
        }
    }
    if (settle < .5f) return;
    if (auto* ending=static_cast<EndingManager*>(OpenBRGlobal.ending_manager); ending && ending->waitingForInput) {
        WHBLogPrintf("[Survey] source ending ready; continue");
        OpenBRGlobal.interact_with("ending_finish"); settle=0; return;
    }
    const auto cursor = g_managerRuntime.managerByPath.find("standalone managers/cursor manager");
    if (cursor == g_managerRuntime.managerByPath.end() || !static_cast<CursorManager*>(cursor->second)->cursor_visible) return;
    auto usableBranch = [](InteractionBranch* branch) {
        if (!branch->interactionAllowed || branch->interactionInvalid) return false;
        Node* host=branch->scriptHost ? branch->scriptHost : branch;
        for(Node* node=host; node; node=node->parent) {
            if (!node->visible) return false;
            if (node->ui.typeName=="StaticBody3D" && (!node->collision_layer || node->disabled)) return false;
        }
        return true;
    };
    auto findBranch = [&](const std::string& alias) -> InteractionBranch* {
        for (auto* instance : liveInstances) {
            if (instance->scriptStem != "interaction_branch") continue;
            auto* branch = static_cast<InteractionBranch*>(instance->obj);
            if (branch->interactionAlias != alias || !usableBranch(branch)) continue;
            Node* host = branch->scriptHost ? branch->scriptHost : branch;
            if (host->ui.typeName == "StaticBody3D" && (host->collision_layer == 0 || host->disabled)) continue;
            bool visible = true;
            for (Node* node = host; node; node = node->parent) if (!node->visible) { visible = false; break; }
            if (visible) return branch;
        }
        return nullptr;
    };
    if(scenario=="native-input") {
        static bool sampled=false,verified=false; static Vec3 first;
        if(Node* dialogue=g_managerRuntime.sceneRoot->getNode("Camera/dialogue UI/main dialogue")) {
            if(!sampled) { first=dialogue->position; sampled=true; }
            if(!verified && (dialogue->position-first).length()>.1f) {
                Node* label=dialogue->getNode("dialogue text");
                const Vec2 offset=uiWorldOffset(label);
                WHBLogPrintf("[Presentation check] original TextShaker moved dialogue x=%.4f y=%.4f UI=%.4f,%.4f",
                    dialogue->position.x,dialogue->position.y,offset.x,offset.y);
                verified=true;
            }
        }
    }
    auto interact = [&](const char* alias) {
        if (!findBranch(alias)) return false;
        if (std::string(alias)=="text dealer" || std::string(alias)=="text you") {
            for(auto* instance:liveInstances) if(instance->scriptStem=="interaction_manager" && static_cast<InteractionManager*>(instance->obj)->fs_dec) return false;
        }
        for (auto* instance : liveInstances) {
            if (instance->scriptStem != "interaction_manager") continue;
            auto method = instance->obj->resolveScriptMethod("InteractWith", 1);
            if (!method) return false;
            static_cast<InteractionManager*>(instance->obj)->activeInteractionBranch=findBranch(alias);
            const std::array<Variant,1> args{Variant(alias)};
            WHBLogPrintf("[Survey] interaction: %s", alias);
            if (scenario=="native-input") {
                // Exercise the real player callback, including hover snapping
                // and the translated _input coroutine; direct InteractWith tests
                // bypass both of these paths.
                InputEventMouseButton press; press.button_index=MOUSE_BUTTON_LEFT; press.pressed=true;
                auto* interaction=static_cast<InteractionManager*>(instance->obj);
                auto* selectedBranch=interaction->activeInteractionBranch;
                interaction->activeParent=selectedBranch->parent;
                interaction->CheckInteractionBranch();
                WHBLogPrintf("[Input check] collider script resolved alias=%s matched=%d",alias,
                    interaction->activeInteractionBranch==selectedBranch);
                if(interaction->activeInteractionBranch!=selectedBranch) return false;
                g_managerRuntime.routeInput(&press);
                press.pressed=false;
                g_managerRuntime.routeInput(&press);
            } else method(args);
            settle = 0;
            return true;
        }
        return false;
    };
    static bool probed=false;
    if (scenario=="surface-probe" && sceneTime>55 && (probed || findBranch("shotgun") || findBranch("text dealer"))) {
        if (!probed) {
            probed=true;
            for(const char* leaf : {"compartment user_briefcase","compartment user_briefcase/compartment user_briefcase2","compartment enemy_briefcase"}) {
                Node* owner=g_managerRuntime.sceneRoot->getNode(std::string("tabletop parent/main tabletop/compartments parent/")+leaf);
                if (!owner) continue;
                for(Node* surface:owner->meshSurfaces) if(auto* mesh=dynamic_cast<MeshNode*>(surface)) {
                    mesh->renderShadingMode=0; mesh->markRuntimeDynamic();
                    WHBLogPrintf("[Surface probe] %s/%s visible=%d mask=%u texture=%s",leaf,mesh->name.c_str(),mesh->visible,mesh->renderLayerMask,mesh->mesh ? mesh->mesh->textureName.c_str() : "none");
                }
            }
        }
        return;
    }
    for(auto* instance:liveInstances) if(instance->scriptStem=="heaven_manager") {
        auto* heaven=static_cast<Heaven*>(instance->obj);
        if (stage<90 && heaven->btn_door && heaven->btn_door->visible && heaven->intbranch_heavendoor->interactionAllowed) {
            WHBLogPrintf("[Survey] source heaven door enabled; Fly");
            if(auto method=heaven->resolveScriptMethod("Fly",0)) method({});
            stage=90; settle=0; return;
        }
        if (stage==90 && settle>16) {
            if(auto method=instance->obj->resolveScriptMethod("Button_Retry",0)) {
                WHBLogPrintf("[Survey] heaven flight completed; source retry"); method({}); stage=91; settle=0;
            }
        }
        return;
    }
    if (scenario=="double-or-nothing" && stage==0) {
        if (interact("pill choice yes") || interact("pill bottle")) return;
    }
    if (scenario=="barrel-restore" && stage==4 && findBranch("shotgun")) {
        static bool started=false, fractional=false, reported=false;
        static float restoreTime=0;
        SegmentManager* segment=nullptr;
        for(auto* m:liveInstances) if(m->scriptStem=="segment_manager") segment=static_cast<SegmentManager*>(m->obj);
        auto* mesh=dynamic_cast<MeshNode*>(g_managerRuntime.sceneRoot->getNode(
            "tabletop parent/shotgun main parent/shotgun parent new/shotgun cut segment"));
        if(!segment || !mesh) return;
        if(!started) { segment->HideSegment(); co::detach(segment->GrowBarrel()); started=true; }
        restoreTime+=dt;
        const auto* material=mesh->activeMaterial();
        if(material && material->albedo_color.w>.05f && material->albedo_color.w<.95f) {
            if(!fractional) WHBLogPrintf("[Barrel check] fractional render alpha=%.4f linked=%d",material->albedo_color.w,material==segment->mat);
            fractional=true;
        }
        if(restoreTime>3.2f && !reported) {
            const bool passed=fractional && material==segment->mat && material->albedo_color.w>.99f;
            WHBLogPrintf("[Barrel check] source restore fade %s",passed ? "PASS" : "FAIL"); reported=true;
        }
        return;
    }
    if (stage == 0 && interact("bathroom door")) ++stage;
    else if (stage == 1 && interact("backroom door")) ++stage;
    else if (stage == 2 && playerDataHasSignedWaiver(g_managerRuntime.sharedPlayerData)) { stage=7; settle=0; }
    else if (stage == 2 && interact("release form on table")) ++stage;
    else if (stage == 3) {
        Signature* sign = translatedSignature();
        if (!sign || sign->intbranches.empty() || !sign->intbranches[0]->interactionAllowed) return;
        if (scenario=="native-input") {
            static unsigned keyIndex=0;
            static const char* keys[]={"p","o","r","t","enter"};
            for (auto* entry:liveInstances) if (entry->scriptStem=="interaction_branch") {
                auto* branch=static_cast<InteractionBranch*>(entry->obj);
                if (!usableBranch(branch) || branch->interactionAlias!="signature machine button") continue;
                if (branch->signatureButton_letterAlias!=keys[keyIndex] && branch->signatureButton_specialAlias!=keys[keyIndex]) continue;
                for (auto* manager:liveInstances) if (manager->scriptStem=="interaction_manager") {
                    static_cast<InteractionManager*>(manager->obj)->activeInteractionBranch=branch;
                    InputEventMouseButton press; press.button_index=MOUSE_BUTTON_LEFT; press.pressed=true;
                    WHBLogPrintf("[Input check] real key %s",keys[keyIndex]);
                    auto* interaction=static_cast<InteractionManager*>(manager->obj);
                    interaction->activeParent=branch->parent;
                    interaction->CheckInteractionBranch();
                    g_managerRuntime.routeInput(&press);
                    press.pressed=false;
                    g_managerRuntime.routeInput(&press);
                }
                ++keyIndex; settle=0;
                if (keyIndex<5) return;
                break;
            }
            if (keyIndex<5) return;
        } else {
            for (const char* letter : {"p", "o", "r", "t"}) sign->GetInput(letter, "");
            sign->GetInput("", "enter");
        }
        WHBLogPrintf("[Survey] signature submitted through source GetInput");
        ++stage; settle = 0;
    } else if (stage == 4 && interact("shotgun")) ++stage;
    else if (stage == 5 && interact("text dealer")) ++stage;
    else if (stage == 6 && settle > 12) {
        WHBLogPrintf("[Survey] first shot resolved; runtime alive");
        ++stage; settle = 0;
    } else if (stage == 7 && settle > 1) {
        if (requestedClear && !clearPassed) return;
        if (scenario == "round-clear" && !requestedClear && playerDataBatchIndex(g_managerRuntime.sharedPlayerData)==1) {
            auto* sign = translatedSignature();
            auto* round = sign ? sign->roundManager : nullptr;
            auto manager = g_managerRuntime.managerByPath.find("standalone managers/item manager");
            auto* items = manager == g_managerRuntime.managerByPath.end() ? nullptr : static_cast<ItemManager*>(manager->second);
            if (round && items && items->itemSpawnParent && round->currentRound > 0) {
                for (auto& child : items->itemSpawnParent->children) {
                    if (!child->children.empty() && godot_is_type<PickupIndicator>(child->get_child(0)))
                        oldItems.push_back({child.get(),child->lifetime,child->globalPosition()});
                }
                if (oldItems.size() >= 2) {
                    requestedClear = true;
                    WHBLogPrintf("[Survey] requesting source EndMainBatch with %zu table items", oldItems.size());
                    if (auto endBatch = round->resolveScriptMethod("EndMainBatch",0)) endBatch({});
                    settle=0; return;
                }
                oldItems.clear();
            }
        }

        for (auto* instance : liveInstances) {
            if (instance->scriptStem != "interaction_branch") continue;
            auto* branch = static_cast<InteractionBranch*>(instance->obj);
            if (!branch->isGrid || !usableBranch(branch)) continue;
            for (auto* manager : liveInstances) {
                if (manager->scriptStem != "interaction_manager") continue;
                auto method = manager->obj->resolveScriptMethod("InteractWithGrid",1);
                if (!method) continue;
                const std::array<Variant,1> args{Variant(branch->gridIndex)};
                WHBLogPrintf("[Survey] place held item in grid %d",branch->gridIndex);
                method(args); settle=0; return;
            }
        }
        const bool winning=scenario=="victory" || scenario=="double-or-nothing";
        auto* sign=translatedSignature(); auto* round=sign ? sign->roundManager : nullptr;
        if (winning && findBranch("shotgun")) {
            for(const char* wanted : {"cigarettes", "handcuffs", "handsaw"}) {
                InteractionBranch* selected=nullptr;
                for(auto* instance:liveInstances) {
                    if(instance->scriptStem!="interaction_branch") continue;
                    auto* branch=static_cast<InteractionBranch*>(instance->obj);
                    if(branch->interactionAlias=="item" && usableBranch(branch) && branch->itemName==wanted) { selected=branch; break; }
                }
                if (!selected) continue;
                for(auto* instance:liveInstances) if(instance->scriptStem=="interaction_manager") {
                    auto* interaction=static_cast<InteractionManager*>(instance->obj);
                    interaction->activeInteractionBranch=selected;
                    if(auto method=interaction->resolveScriptMethod("InteractWith",1)) {
                        WHBLogPrintf("[Survey] use source item %s",wanted);
                        const std::array<Variant,1> args{Variant("item")}; method(args); settle=0; return;
                    }
                }
            }
        }
        if (winning && round && round->shellSpawner && !round->shellSpawner->sequenceArray.empty()) {
            const bool live=round->shellSpawner->sequenceArray[0]=="live";
            if (interact(live ? "text dealer" : "text you")) return;
        }
        if (scenario=="defeat" && interact("text you")) return;
        if (scenario=="double-or-nothing" && round && !round->doubled && interact("double yes")) return;
        for (const char* alias : {"text dealer", "shotgun", "briefcase intake", "latch left", "latch right", "briefcase lid", "double no"}) {
            if (interact(alias)) break;
        }
        auto* ending = static_cast<EndingManager*>(OpenBRGlobal.ending_manager);
        if (ending && ending->waitingForInput) OpenBRGlobal.interact_with("ending_finish");
    }
}

// Pointer-driven regression: use real Control hit testing rather than calling Pipe.
static void advanceLobbyUiSurvey(float dt,const std::string& layout,MenuManager& menu) {
    static const std::string scenario=[]{std::ifstream f("/vol/content/survey-data/scenario.txt");std::string v;std::getline(f,v);return v;}();
    if(scenario!="mp-ui" && scenario!="mp-intro") return;
    static float elapsed=0,actionTime=0,report=0; static int step=0;
    static bool failed=false; static UiInputRouter pointer;
    elapsed+=dt; actionTime+=dt; report+=dt;
    if(layout=="menu.layout") {
        if(step==0 && elapsed>2 && menu.onStartMultiplayer) {menu.onStartMultiplayer();step=1;elapsed=0;}
        return;
    }
    if(layout!="mp_lobby.layout" || failed) return;
    auto* root=g_managerRuntime.sceneRoot;
    if(scenario=="mp-intro") {
        const float t=g_autoplay ? g_autoplay->currentAnimationTime("ui/animator_intro","intro1") : -1.f;
        static bool paused=false;
        if(t>=3.8f && !paused) {
            g_autoplay->pausePlayer("ui/animator_intro"); paused=true;
            Node* text=root->getNode("ui/intro parent/main text");
            WHBLogPrintf("[MP Intro] capture ready text_bytes=%u lines=%d visible=%d",text ? unsigned(text->text.size()):0,text ? text->max_lines_visible:0,text && text->visible);
        }
        return;
    }

    if(report>1) {
        report=0;
        Node* grain=root->getNode("ui/vhs grain/rect vhs grain");
        Node* text=root->getNode("ui/intro parent/main text");
        if(grain && text) WHBLogPrintf("[UI check] intro t=%.2f lines=%d VHS=(%.3f,%.3f,%.3f,%.3f)",
            elapsed,text->max_lines_visible,grain->vhsResolution.x,grain->vhsResolution.y,grain->vhsIntensity,grain->vhsTransparency);
    }
    if(elapsed<13 || actionTime<.7f || step>=12) return;
    static const char* actions[]={"customize match settings","number of rounds minus","starting health plus",
        "skip intro","item per player plus","number of blanks plus","editing round plus","revert to default","cancel changes","customize match settings","save changes and return"};
    const std::string wanted=actions[step-1];
    MP_MatchCustomization* customization=nullptr; MP_LobbyUI* lobby=nullptr;
    for(auto* entry:g_managerRuntime.instances) {
        if(entry->scriptStem=="m_p__match_customization") customization=static_cast<MP_MatchCustomization*>(entry->obj);
        if(entry->scriptStem=="m_p__lobby_u_i") lobby=static_cast<MP_LobbyUI*>(entry->obj);
    }
    if(!customization || !lobby) return;
    if(step==1 && lobby->ui_parent_match_customization->visible) { step=2; actionTime=0; return; }
    const auto before=customization->active_customization_dictionary.duplicate(true);
    const int previousRound=customization->editing_current_round;
    for(auto* entry:g_managerRuntime.instances) {
        if(entry->scriptStem!="m_p__button_class_main") continue;
        auto* b=static_cast<MP_ButtonClassMain*>(entry->obj);
        std::string alias=b->alias;
        if(b->is_related_to_customization && !b->children.empty()) alias=b->get_child(0)->alias;
        if(alias!=wanted || !b->parent) continue;
        bool visible=true; for(Node* n=b->parent;n;n=n->parent) if(!n->visible) visible=false;
        if(!visible) continue;
        const auto rect=uiWorldRect(b->parent); Vec2 pos{(rect.left+rect.right)*.5f,(rect.top+rect.bottom)*.5f};
        pointer.pointer(root,pos,true); pointer.pointer(root,pos,false);
        const bool changed= step==1 ? lobby->ui_parent_match_customization->visible :
            (step==9 || step==11) ? lobby->ui_parent_lobby_home->visible :
            step==10 ? lobby->ui_parent_match_customization->visible :
            step==7 ? customization->editing_current_round!=previousRound :
            customization->active_customization_dictionary!=before;
        WHBLogPrintf("[UI check] click '%s' changed=%d",wanted.c_str(),changed);
        failed=!changed; ++step; actionTime=0;
        if(step==12 && !failed) WHBLogPrint("[UI check] all customization pointer actions PASS");
        return;
    }
}

// End-to-end automated multiplayer bot starting from the Main Menu (scenario=="mp-full").
// Exercises: Menu account switch -> Multiplayer -> Lobby (profile switch, Match Customization,
// Back/B close, Start Game) -> mp_main dual-screen match (P0 TV + P1 GamePad spawn,
// audio routing, item grabbing/placing for BOTH players, pause menu isolation, item usage,
// shotgun pickup/aim/shoot opponent & self, death/greyscale/revive, round win & progression).
static void advanceMultiplayerSurvey(float dt, const std::string& activeLayoutName, MenuManager& menu) {
    static std::string scenario = [] {
        std::ifstream file("/vol/content/survey-data/scenario.txt");
        std::string value;
        std::getline(file, value);
        return value;
    }();
    if (scenario != "mp-full" && scenario != "mp-rounds" && scenario != "mp-match" && scenario != "mp-outro" && scenario != "mp-visuals") return;

    static float elapsed = 0.0f;
    static float actionCooldown = 0.0f;
    static float reportTimer = 0.0f;
    static int menuStep = 0;
    static int lobbyStep = 0;
    static bool loggedSpawn = false;
    static int grabbedCount[2] = {0, 0};
    static int placedCount[2] = {0, 0};
    static bool loggedGrabPass = false;
    static bool pauseTested = false;
    static bool pauseOpen = false;
    static int pauseOwner = -1;
    static int itemsUsedCount = 0;
    static int shotsFiredCount = 0;
    static bool deathObserved = false;
    static bool greyscaleObserved = false;
    static bool reviveObserved = false;
    static bool wasDead[2] = {false, false};
    static int lastRoundIndex = -1;
    static int roundsObserved = 0;
    static int shotsAtRoundStart = 0;
    static bool allPassedLogged = false;

    elapsed += dt;
    actionCooldown += dt;
    reportTimer += dt;

    // ── Stage 0: Main Menu ───────────────────────────────────────────────────
    if (activeLayoutName == "menu.layout") {
        if (menuStep == 0 && elapsed > 1.5f) {
            // Verify Wii U system account cycling on Menu
            const std::string before = WiiUAccountManager::get().activeSaveAccount().name;
            WiiUAccountManager::get().cycleActiveSaveAccount(+1);
            WiiUAccountManager::get().cycleActiveSaveAccount(-1);
            WHBLogPrintf("[MP Survey] Menu account check active='%s' count=%zu",
                         before.c_str(), WiiUAccountManager::get().accounts().size());
            menuStep = 1;
            actionCooldown = 0.0f;
        } else if (menuStep == 1 && actionCooldown > 0.6f) {
            if (menu.onStartMultiplayer) {
                WHBLogPrintf("[MP Survey] Clicking MULTIPLAYER from main menu");
                menu.onStartMultiplayer();
                menuStep = 2;
                actionCooldown = 0.0f;
            }
        }
        return;
    }

    // ── Stage 1: mp_lobby.layout ─────────────────────────────────────────────
    if (activeLayoutName == "mp_lobby.layout") {
        if(loggedSpawn && (scenario=="mp-match" || scenario=="mp-outro")) {
            if(!allPassedLogged) {
                allPassedLogged=true;
                WHBLogPrintf("[MP Survey] PASS match conclusion returned to lobby (shots=%d rounds=%d)",shotsFiredCount,roundsObserved);
            }
            return;
        }
        if (menuStep < 3) {
            WHBLogPrintf("[MP Survey] PASS menu -> mp_lobby (members=%zu)",
                         GlobalSteam.LOBBY_MEMBERS.size());
            menuStep = 3;
            lobbyStep = 0;
            actionCooldown = 0.0f;
        }
        MP_LobbyUI* lobbyUi = nullptr;
        LobbyManager* lobbyMgr = nullptr;
        for (ManagerInstance* m : g_managerRuntime.instances) {
            if (!m || !m->obj) continue;
            if (m->scriptStem == "m_p__lobby_u_i") lobbyUi = static_cast<MP_LobbyUI*>(m->obj);
            else if (m->scriptStem == "m_p__lobby_manager") lobbyMgr = static_cast<LobbyManager*>(m->obj);
        }
        if (!lobbyUi) return;

        if (lobbyStep == 0 && actionCooldown > 1.5f) {
            // Test TV (P0) & GamePad (P1) profile switching in lobby
            WiiUAccountManager::get().cycleMpPlayerAccount(0, +1);
            WiiUAccountManager::get().cycleMpPlayerAccount(0, -1);
            WiiUAccountManager::get().cycleMpPlayerAccount(1, +1);
            WiiUAccountManager::get().cycleMpPlayerAccount(1, -1);
            mp_runtime::syncOfflineLobbyFromAccounts();
            WHBLogPrintf("[MP Survey] Lobby profiles synced TV='%s' DRC='%s'",
                         WiiUAccountManager::get().mpPlayerAccount(0).name.c_str(),
                         WiiUAccountManager::get().mpPlayerAccount(1).name.c_str());
            lobbyStep = 1;
            actionCooldown = 0.0f;
        } else if (lobbyStep == 1 && actionCooldown > 0.8f) {
            // Test Match Customization open
            lobbyUi->EnterMatchCustomization();
            const bool custVisible = lobbyUi->ui_parent_match_customization && lobbyUi->ui_parent_match_customization->visible;
            WHBLogPrintf("[MP Survey] Lobby Match Customization opened=%d", custVisible ? 1 : 0);
            lobbyStep = 2;
            actionCooldown = 0.0f;
        } else if (lobbyStep == 2 && actionCooldown > 0.8f) {
            // Test Back/B close of Match Customization
            lobbyUi->ExitMatchCustomization();
            const bool homeVisible = lobbyUi->ui_parent_lobby_home && lobbyUi->ui_parent_lobby_home->visible;
            WHBLogPrintf("[MP Survey] Lobby Match Customization closed (home=%d)", homeVisible ? 1 : 0);
            lobbyStep = 3;
            actionCooldown = 0.0f;
        } else if (lobbyStep == 3 && actionCooldown > 0.8f) {
            // Trigger START GAME through LobbyManager::Pipe("start game") -> LobbyController::StartGame()
            if (lobbyMgr) {
                WHBLogPrintf("[MP Survey] PASS lobby customization + start -> triggering Pipe(\"start game\")");
                lobbyMgr->Pipe("start game");
                lobbyStep = 4;
                actionCooldown = 0.0f;
            }
        }
        return;
    }

    // ── Stage 2: mp_main.layout (Dual-Screen 2P Match) ───────────────────────
    if (activeLayoutName != "mp_main.layout") return;

    MP_UserInstanceProperties* p0 = mp_runtime::localPlayerProps(0);
    MP_UserInstanceProperties* p1 = mp_runtime::localPlayerProps(1);
    if (!p0 || !p1) return;

    if (!loggedSpawn) {
        loggedSpawn = true;
        WHBLogPrintf("[MP Survey] PASS both players spawned P0='%s'(sock=%d) P1='%s'(sock=%d)",
                     p0->user_name.c_str(), p0->socket_number,
                     p1->user_name.c_str(), p1->socket_number);
        for (int screen=0;screen<2;++screen) {
            auto* player=mp_runtime::localPlayerProps(screen);
            Node* defib=player->instance_root ? player->instance_root->getNode("camera main parent/camera secondary parent/camera sub parent/defibrillator parent") : nullptr;
            WHBLogPrintf("[MP Views] screen=%d initial_defibrillator_visible=%d",screen,defib && defib->visible ? 1 : 0);
        }
    }

    MP_RoundManager* roundMgr = p0->intermediary ? p0->intermediary->roundManager : nullptr;
    if (!roundMgr && p0->intermediary && p0->intermediary->game_state)
        roundMgr = p0->intermediary->game_state->round_manager;
    for (ManagerInstance* m : g_managerRuntime.instances) {
        if (!roundMgr && m && m->scriptStem == "m_p__round_manager" && m->obj) {
            roundMgr = static_cast<MP_RoundManager*>(m->obj);
            break;
        }
    }

    // The source stores the live round in GameStateManager. RoundManager's
    // similarly named legacy member remains -1 throughout the match.
    const int activeRoundIndex = roundMgr && roundMgr->game_state ? roundMgr->game_state->MAIN_active_round_index : -1;
    if(scenario=="mp-outro") {
        static bool triggered=false;
        static bool checkedAudio=false;
        static bool checkedResultsAudio=false;
        static float audioWait=0;
        if(!triggered && roundMgr && roundMgr->intro_finished && activeRoundIndex>=0) {
            triggered=true;
            roundMgr->game_state->MAIN_running_win_routine=true;
            WHBLogPrintf("[MP Survey] seeded conclusion boundary");
            // Enter the same audio boundary as CheckIfFinalShot, which a
            // conclusion-only fixture intentionally skips with combat.
            if (auto* music = p0->intermediary->music_manager) {
                music->EndTrack_FadeOut();
                music->FadeInOutroTrack();
                music->StopSpeakersAfterFinalShot();
            }
            roundMgr->GameConclusion_Packet();
        }
        if(triggered) audioWait += dt;
        if (triggered && !checkedAudio && audioWait > 2.4f) {
            checkedAudio=true;
            auto* music=p0->intermediary->music_manager;
            const bool stopped=music && !g_audio->isSpeakerPlaying(music->speaker_music);
            const bool resolve=music && g_audio->isSpeakerPlaying(music->speaker_music_resolve);
            int ambienceBound=0, ambiencePlaying=0;
            if(music) for(int handle:music->speakers_to_stop_after_final_death_3d) {
                if(handle) ++ambienceBound;
                if(g_audio->isSpeakerPlaying(handle)) ++ambiencePlaying;
            }
            WHBLogPrintf("[MP Audio] outro transition %s old_stopped=%d resolve_playing=%d ambience_bound=%d ambience_playing=%d",
                stopped && resolve && ambienceBound==5 && ambiencePlaying==0 ? "PASS" : "FAIL",stopped,resolve,ambienceBound,ambiencePlaying);
            if(music) {
                const int bus=g_audio->getSpeakerBus(music->speaker_music_resolve);
                WHBLogPrintf("[MP Audio] resolve source=%s volume_db=%.2f bus_db=%.2f muted=%d",
                    g_audio->getStreamPath(music->speaker_music_resolve).c_str(),g_audio->getVolume(music->speaker_music_resolve),
                    g_audio->getBusVolumeDb(bus),g_audio->isBusMuted(bus));
            }
        }
        if(triggered && !checkedResultsAudio && audioWait>24.0f) {
            checkedResultsAudio=true;
            for(ManagerInstance* m:g_managerRuntime.instances) if(m && m->scriptStem=="m_p__outro_manager" && m->obj) {
                auto* outro=static_cast<MP_OutroManager*>(m->obj);
                int fired=0;
                for(auto* text:outro->text_fire_array) if(text &&
                    g_audio->getStreamPath(text->speaker).find("multiplayer/audio/main audio/mp_gun fire")==0) ++fired;
                const auto shell=g_audio->getStreamPath(outro->speaker_shell_load);
                WHBLogPrintf("[MP Audio] results effects %s fired=%d expected=%d shell_source=%s",
                    fired==6 && outro->text_fire_array.size()==6 && !shell.empty() ? "PASS" : "FAIL",
                    fired,int(outro->text_fire_array.size()),shell.c_str());
            }
        }
        return;
    }
    if (activeRoundIndex != lastRoundIndex) {
        lastRoundIndex = activeRoundIndex;
        ++roundsObserved;
        shotsAtRoundStart = shotsFiredCount;
        WHBLogPrintf("[MP Survey] Round index=%d (sub=%d) HP: P0=%d P1=%d",
                     activeRoundIndex, roundMgr->game_state->MAIN_active_current_sub_round_index,
                     p0->health_current, p1->health_current);
    }

    // Observe death, per-screen greyscale, and revival
    MP_UserInstanceProperties* players[2] = {p0, p1};
    for (int s = 0; s < 2; ++s) {
        if (players[s]->health_current <= 0 && !wasDead[s]) {
            wasDead[s] = true;
            deathObserved = true;
            WHBLogPrintf("[MP Survey] Player %d died (HP=0, sat[0]=%.2f sat[1]=%.2f)",
                         s, GlobalSteam.screen_saturation[0], GlobalSteam.screen_saturation[1]);
        }
        if (GlobalSteam.screen_saturation[s] >= 0.0f && GlobalSteam.screen_saturation[s] < 0.05f && !greyscaleObserved) {
            greyscaleObserved = true;
            WHBLogPrintf("[MP Survey] PASS per-screen death greyscale isolated on screen %d (sat[0]=%.2f sat[1]=%.2f)",
                         s, GlobalSteam.screen_saturation[0], GlobalSteam.screen_saturation[1]);
        }
        if (wasDead[s] && players[s]->health_current > 0) {
            wasDead[s] = false;
            reviveObserved = true;
            WHBLogPrintf("[MP Survey] PASS player %d revived (HP=%d)", s, players[s]->health_current);
        }
    }

    if (reportTimer > 2.5f) {
        reportTimer = 0.0f;
        WHBLogPrintf("[MP Survey] state: P0(hp=%d turn=%d grab=%d hold=%d sg=%d) P1(hp=%d turn=%d grab=%d hold=%d sg=%d) items=%d shots=%d",
                     p0->health_current, p0->has_turn ? 1 : 0, p0->is_grabbing_items ? 1 : 0,
                     p0->is_holding_item_to_place ? 1 : 0, p0->is_holding_shotgun ? 1 : 0,
                     p1->health_current, p1->has_turn ? 1 : 0, p1->is_grabbing_items ? 1 : 0,
                     p1->is_holding_item_to_place ? 1 : 0, p1->is_holding_shotgun ? 1 : 0,
                     itemsUsedCount, shotsFiredCount);
    }

    // Emit completion marker once full gameplay cycle (menu->lobby->spawn->grab/place->pause->shot->death/round) passes
    if ((scenario=="mp-full" || scenario=="mp-rounds") && !allPassedLogged && loggedSpawn && loggedGrabPass && pauseTested && shotsFiredCount >= 2
            && (scenario=="mp-rounds" ? (activeRoundIndex>=1 && shotsFiredCount>shotsAtRoundStart && !p0->is_grabbing_items && !p1->is_grabbing_items) : (deathObserved || roundsObserved >= 2))) {
        allPassedLogged = true;
        WHBLogPrintf("[MP Survey] PASS full MP gameplay cycle verified (items=%d shots=%d death=%d grey=%d revive=%d rounds=%d)",
                     itemsUsedCount, shotsFiredCount, deathObserved ? 1 : 0,
                     greyscaleObserved ? 1 : 0, reviveObserved ? 1 : 0, roundsObserved);
    }

    if (actionCooldown < 0.65f) return;

    // Close pause menu if we opened it for isolation test
    if (pauseOpen) {
        if (pauseOwner >= 0 && pauseOwner < 2) {
            auto* ownerProps = players[pauseOwner];
            if (ownerProps->intermediary && ownerProps->intermediary->ingame_lobby_ui
                    && ownerProps->intermediary->ingame_lobby_ui->viewing_ui) {
                // Verify per-screen pause visibility isolation before closing
                mp_runtime::applyScreenPerspective(pauseOwner);
                const bool ownerSeesPause = ownerProps->intermediary->ingame_lobby_ui->ui_parent
                    && ownerProps->intermediary->ingame_lobby_ui->ui_parent->visible
                    && ownerProps->intermediary->ingame_lobby_ui->ui_parent->viewVisible;
                mp_runtime::applyScreenPerspective(1 - pauseOwner);
                const bool otherSeesPause = ownerProps->intermediary->ingame_lobby_ui->ui_parent
                    && ownerProps->intermediary->ingame_lobby_ui->ui_parent->visible
                    && ownerProps->intermediary->ingame_lobby_ui->ui_parent->viewVisible;
                mp_runtime::applyScreenPerspective(0);
                WHBLogPrintf("[MP Survey] %s pause menu isolation owner(P%d)=%d other(P%d)=%d",
                             ownerSeesPause && !otherSeesPause ? "PASS" : "FAIL",pauseOwner, ownerSeesPause ? 1 : 0, 1 - pauseOwner, otherSeesPause ? 1 : 0);
                ownerProps->intermediary->intermed_properties = ownerProps;
                if (ownerProps->mouse_raycast) ownerProps->mouse_raycast->SetMouseRaycast(true);
                ownerProps->intermediary->ingame_lobby_ui->ToggleUI();
                GlobalSteam.pause_owner_screen = -1;
            }
        }
        pauseOpen = false;
        pauseTested = true;
        actionCooldown = 0.0f;
        return;
    }

    // 1. Handle Item Grabbing & Placing for BOTH TV P0 and GamePad P1
    for (int s = 0; s < 2; ++s) {
        auto* p = players[s];
        if (!p->is_grabbing_items || !p->item_manager || !p->interaction) continue;
        if (!p->is_holding_item_to_place) {
            if (p->item_manager->intbranch_intake && p->item_manager->intbranch_intake->interactionAllowed) {
                const std::string alias = p->item_manager->intbranch_intake->interactionAlias.empty()
                    ? std::string("item briefcase intake")
                    : p->item_manager->intbranch_intake->interactionAlias;
                if(scenario=="mp-visuals" && p->intermediary && p->intermediary->game_state) {
                    // Deterministic source item distribution for inspecting FP/TP
                    // phone models and the authored dark jammer screen.
                    constexpr int ids[]={6,3,9};
                    for(auto* resource:p->intermediary->game_state->MAIN_item_resource_array) if(resource) {
                        resource->distribution_enabled=resource->id==ids[grabbedCount[s]%3];
                        resource->max_amount_on_table=8;
                        resource->max_amount_on_table_global=16;
                    }
                }
                p->interaction->InteractWith(alias, p->item_manager->intbranch_intake);
                ++grabbedCount[s];
                actionCooldown = 0.0f;
                return;
            }
        } else {
            for (MP_InteractionBranch* grid : p->item_manager->intbranch_grid_colliders) {
                if (grid && grid->interactionAllowed) {
                    p->interaction->InteractWith("item grid", grid);
                    ++placedCount[s];
                    if (!loggedGrabPass && placedCount[0] > 0 && placedCount[1] > 0) {
                        loggedGrabPass = true;
                        WHBLogPrintf("[MP Survey] PASS item grab & place for BOTH screens (P0=%d P1=%d)",
                                     placedCount[0], placedCount[1]);
                    }
                    actionCooldown = 0.0f;
                    return;
                }
            }
        }
    }

    // 2. Handle active player's turn (TV P0 or GamePad P1)
    for (int s = 0; s < 2; ++s) {
        auto* p = players[s];
        auto* opp = players[1 - s];
        if (!p->has_turn || !p->major_permission_enabled) continue;

        // One-time Pause Menu isolation test during first turn
        if (!pauseTested && p->intermediary && p->intermediary->ingame_lobby_ui
                && !p->is_holding_shotgun && !p->is_interacting_with_item) {
            GlobalSteam.pause_owner_screen = s;
            p->intermediary->intermed_properties = p;
            if (p->mouse_raycast) p->mouse_raycast->SetMouseRaycast(false);
            p->intermediary->ingame_lobby_ui->ToggleUI();
            pauseOpen = true;
            pauseOwner = s;
            actionCooldown = 0.0f;
            return;
        }

        // If jammer target selection is active, jam opponent ("forward" in 2P)!
        if (p->is_on_jammer_selection && p->jammer_manager) {
            p->jammer_manager->GetInput("forward");
            p->jammer_manager->GetInput("confirm");
            actionCooldown = 0.0f;
            return;
        }

        // If stealing an item via adrenaline, pick any opponent item!
        if (p->is_stealing_item && p->interaction) {
            for (Node* inst : opp->user_inventory_instance_array) {
                if (!inst || inst->children.size() < 2) continue;
                auto* branch = gd_script_cast<MP_InteractionBranch>(inst->get_child(1));
                if (branch && branch->interactionAllowed && !branch->interactionInvalid) {
                    WHBLogPrintf("[MP Survey] P%d steals opponent item id=%d", s, branch->item_id);
                    p->interaction->InteractWith("item", branch);
                    actionCooldown = 0.0f;
                    return;
                }
            }
        }

        // If holding shotgun and target selection is ready -> shoot opponent (or self on known blank once)
        if (p->is_holding_shotgun && p->shotgun && p->is_on_secondary_interaction
                && p->shotgun->bp_shotgun_target_selection && p->shotgun->bp_shotgun_target_selection->visible) {
            int targetSocket = opp->socket_number;
            // On shot #0 if shell is blank, shoot self once to test self-shot extra turn;
            // otherwise shoot opponent so rounds progress quickly toward death/revive/win.
            if (shotsFiredCount == 0 && p->intermediary && p->intermediary->game_state
                    && !p->intermediary->game_state->MAIN_active_sequence_dict.empty()) {
                auto seq = p->intermediary->game_state->MAIN_active_sequence_dict["sequence_in_shotgun"];
                if (seq.size() > 0 && seq[0].asString() == "blank") {
                    targetSocket = p->socket_number;
                }
            }
            if(opp->hover_pan && p->cam && p->cam->cam) {
                Vec3 point;
                if(g_scenePicking.colliderCenter(opp->hover_pan->collision_shape,point)) {
                    const Vec3 from=gd_camera_ray_origin_for(p->cam->cam,{});
                    const Vec3 to=from+(point-from)*2.f;
                    PhysicsRayQueryParameters3D query{from,to};
                    const Variant picked=gd_intersect_ray_for_player(&query,p->user_id);
                    Node* owner=picked.collider ? picked.collider->parent : nullptr;
                    WHBLogPrintf("[MP Picking] screen=%d opponent=%s hit=%s pass=%d",s,opp->hover_pan->mesh_instance->name.c_str(),owner ? owner->name.c_str() : "none",owner==opp->hover_pan->mesh_instance);
                }
            }
            WHBLogPrintf("[MP Survey] P%d shooting socket=%d (shot #%d)", s, targetSocket, shotsFiredCount + 1);
            p->shotgun->Shoot(nullptr, targetSocket);
            ++shotsFiredCount;
            actionCooldown = 0.0f;
            return;
        }

        // Before grabbing shotgun, try using 1 valid item if available
        if (!p->is_holding_shotgun && !p->is_interacting_with_item && itemsUsedCount < 4 && p->interaction) {
            for (Node* inst : p->user_inventory_instance_array) {
                if (!inst || inst->children.size() < 2) continue;
                auto* branch = gd_script_cast<MP_InteractionBranch>(inst->get_child(1));
                if (branch && branch->interactionAllowed && !branch->interactionInvalid) {
                    if(scenario=="mp-visuals") {
                        static bool checkedHover[2]{};
                        if(!checkedHover[s] && p->description && opp->description && p->mouse_raycast
                           && p->cursor && p->description->uiArray.size()>=2) {
                            const auto savedRay=p->mouse_raycast->result;
                            const bool savedCursor=p->cursor->cursor_visible;
                            Node collider; collider.parent=inst;
                            p->mouse_raycast->result.value=true;
                            p->mouse_raycast->result.collider=&collider;
                            p->cursor->cursor_visible=true;
                            opp->interaction->activeParent=nullptr;
                            opp->description->HideText();opp->description->started=false;
                            const auto otherText=opp->description->uiArray[0]->text;
                            p->interaction->CheckPickupLerp();
                            p->description->CheckInteraction();opp->description->CheckInteraction();
                            const bool owner=p->description->started && p->description->desc_visible
                                && !p->description->uiArray[0]->text.empty();
                            const bool other=opp->description->started || opp->description->desc_visible
                                || opp->description->uiArray[0]->text!=otherText;
                            p->mouse_raycast->result={};p->interaction->CheckPickupLerp();
                            const bool cleared=!p->description->started && !p->description->desc_visible;
                            WHBLogPrintf("[MP Visual] hover actor=%d owner=%d other=%d cleared=%d %s",s,owner,other,cleared,
                                owner && !other && cleared ? "PASS" : "FAIL");
                            p->mouse_raycast->result=savedRay;p->cursor->cursor_visible=savedCursor;
                            checkedHover[s]=true;
                        }
                    }
                    WHBLogPrintf("[MP Survey] P%d using item id=%d", s, branch->item_id);
                    p->interaction->InteractWith("item", branch);
                    ++itemsUsedCount;
                    actionCooldown = 0.0f;
                    return;
                }
            }
        }

        // Pick up shotgun
        if (!p->is_holding_shotgun && !p->is_interacting_with_item && p->intermediary
                && p->intermediary->intbranch_shotgun && p->intermediary->intbranch_shotgun->interactionAllowed
                && p->interaction) {
            WHBLogPrintf("[MP Survey] P%d picking up shotgun", s);
            p->interaction->InteractWith("shotgun", p->intermediary->intbranch_shotgun);
            actionCooldown = 0.0f;
            return;
        }
    }
}
#endif

#if OPENBR_AUTO_START
// Focused source-flow fixtures only: seed a completed combat boundary, then
// exercise the original ending actions. No gameplay bot is involved.
static void advanceEndingFixture(float dt) {
    static const std::string flow=[] { std::ifstream f("/vol/content/survey-data/flow-check.txt"); std::string s; std::getline(f,s); return s; }();
    if(flow.empty() || !OpenBRGlobal.round_manager) return;
    static float time=0; static int step=0; static int firstScore=0; time+=dt;
    auto invoke=[](const char* stem,const char* method,std::span<const Variant> args=std::span<const Variant>{}) {
        for(auto* instance:g_managerRuntime.instances) if(instance->scriptStem==stem) {
            runtime_owner::Guard owner(instance->obj->lifetime);
            if(auto fn=instance->obj->resolveScriptMethod(method,args.size())) { fn(args); return true; }
        }
        return false;
    };
    auto* round=OpenBRGlobal.round_manager;
    const bool don=flow!="victory";
    if(don && step==0) { invoke("don_unlock_manager","UnlockMode"); step=1; }
    if(don && step==1 && time>5) {
        const std::array<Variant,1> args{Variant("pill bottle")}; invoke("interaction_manager","InteractWith",args); step=2;
    }
    if(don && step==2 && time>8) {
        const std::array<Variant,1> args{Variant("pill choice yes")}; invoke("interaction_manager","InteractWith",args); step=3;
    }
    if(((don && step==3 && time>12 && round->endless) || (!don && step==0 && time>8))) {
        for(auto* instance:g_managerRuntime.instances) if(instance->scriptStem=="intro_manager") {
            auto* intro=static_cast<IntroManager*>(instance->obj);
            if(intro->animator_camera) intro->animator_camera->stop();
            if(intro->cursor) intro->cursor->SetCursor(false,false);
        }
        invoke("music_manager","EndTrack");
        if(flow=="don-death") {
            round->health_player=0;
            const std::array<Variant,1> args{Variant("player")}; invoke("round_manager","OutOfHealth",args);
        } else {
            round->playerData->currentBatchIndex=2; round->health_opponent=0;
            const std::array<Variant,1> args{Variant("dealer")}; invoke("round_manager","OutOfHealth",args);
        }
        WHBLogPrintf("[Ending check] original %s boundary started endless=%d",flow.c_str(),round->endless); step=4;
    }
    if(flow=="victory" && step==4 && FileAccess::file_exists("user://buckshotroulette_playerstats.shell")) {
        auto readCash=[] { auto file=FileAccess::open("user://buckshotroulette_playerstats.shell",FileAccess::READ); return file ? file->get_var().get("total_cash").asInt() : -1; };
        const int before=readCash();
        auto* ending=static_cast<EndingManager*>(OpenBRGlobal.ending_manager);
        invoke("ending_manager","LoadPlayerData");
        const bool restored=ending && ending->statPREV_total_cash==before;
        invoke("ending_manager","IncrementGlobalStats");
        const int after=readCash();
        WHBLogPrintf("[Ending check] stats save/read/accumulate before=%d after=%d %s",before,after,
            restored && after==before+ending->cash_gl ? "PASS" : "FAIL"); step=8;
    }
    if(don && step==4 && round->intbranch_yes && round->intbranch_yes->interactionAllowed) {
        firstScore=round->endscore;
        WHBLogPrintf("[Ending check] first payout=%d",firstScore);
        if(flow=="don-cashout") {
            round->intbranch_yes->interactionAllowed=false; round->intbranch_no->interactionAllowed=false;
            round->cursor->SetCursor(false,false); round->btnParent_doubleor->visible=false;
            invoke("round_manager","BeginScoreLerp"); step=5;
        } else step=6;
    }
    if(step==5 && round->intbranch_yes->interactionAllowed) {
        WHBLogPrintf("[Ending check] doubled payout=%d initial=%d %s",round->endscore,firstScore,
            round->doubled && round->endscore==firstScore*2 ? "PASS" : "FAIL");
        const std::array<Variant,1> args{Variant(false)};
        invoke("round_manager","Response",args); step=7;
        WHBLogPrintf("[Ending check] source cashout selected");
    }
    if(flow=="don-cashout" || flow=="victory") {
        for(auto* instance:g_managerRuntime.instances) if(instance->scriptStem=="briefcase_machine") {
            auto* brief=static_cast<BriefcaseMachine*>(instance->obj);
            for(const auto& option:std::array<std::pair<InteractionBranch*,const char*>,3>{{
                {brief->intbranch_L,"latch left"},{brief->intbranch_R,"latch right"},{brief->intbranch_lid,"briefcase lid"}}}) {
                if(option.first && option.first->interactionAllowed) {
                    const std::array<Variant,1> args{Variant(option.second)};
                    invoke("interaction_manager","InteractWith",args);
                }
            }
        }
        auto* ending=static_cast<EndingManager*>(OpenBRGlobal.ending_manager);
        if(ending && ending->waitingForInput) OpenBRGlobal.interact_with("ending_finish");
    }
    if(step==6 && round->doubling && round->playerData->currentBatchIndex==0) {
        WHBLogPrintf("[Ending check] double accepted; source batch restarted PASS"); step=7;
    }
}

#endif

void setResolvedNodeArrayVisible(Node& root, const std::vector<std::string>& paths, bool visible) {
    for (const auto& path : paths) {
        if (path.empty()) {
            continue;
        }
        if (Node* node = root.getNode(path)) {
            node->setVisible(visible);
        }
    }
}

void applyButtonManagerInitialState(const content::SceneLayout& layout, Node& root) {
    for (const auto& manager : layout.managers) {
        if (manager.scriptPath != "scripts/ButtonClass_Main.gd" &&
            manager.scriptPath != "scripts/ButtonClass.gd") {
            continue;
        }

        if (!resolveManagerBoolBinding(&manager, "isDynamic", false)) {
            continue;
        }

        const bool is3D = resolveManagerBoolBinding(&manager, "is3D", false);
        if (is3D) {
            const std::string ui3DPath = resolveManagerNodeBinding(&manager, "ui_3D", "");
            if (Node* node = root.getNode(ui3DPath)) {
                node->setVisible(false);
            }
            continue;
        }

        const std::string uiPath = resolveManagerNodeBinding(&manager, "ui", "");
        if (Node* node = root.getNode(uiPath)) {
            node->setModulateAlpha(resolveManagerFloatBinding(&manager, "ui_opacity_inactive", 1.0f));
        }
    }
}

void applyManagerTransparencyInitialState(const content::SceneLayout& layout, Node& root) {
    for (const auto& manager : layout.managers) {
        const float transparency = resolveManagerFloatBinding(&manager, "transparency", -1.0f);
        if (transparency < 0.0f) {
            continue;
        }
        if (Node* node = root.getNode(manager.path)) {
            node->setModulateAlpha(std::clamp(1.0f - transparency, 0.0f, 1.0f));
        }
    }
}

void applyPipelineManagerInitialState(
    const content::SceneLayout& layout,
    Node& root,
    SceneManager& sceneManager,
    TimerQueue& timerQueue
) {
    const content::LayoutManager* manager = findLayoutManagerByScript(layout, "scripts/PipelineManager.gd");
    if (!manager) {
        return;
    }

    GlobalVariables.using_gl = !is_instance_valid(RenderingServer.get_rendering_device());
    if (!GlobalVariables.using_gl) {
        return;
    }

    if (Node* overlay = root.getNode(resolveManagerNodeBinding(manager, "overlay", ""))) {
        overlay->setVisible(true);
    }

    const std::string sceneName = resolveManagerStringBinding(manager, "scene", "");
    if (sceneName != "main") {
        return;
    }

    setResolvedNodeArrayVisible(root, resolveManagerNodeArrayBinding(manager, "main_array_hide"), false);

    if (Node* mainLightTabletop = root.getNode(resolveManagerNodeBinding(manager, "main_light_tabletop", ""))) {
        mainLightTabletop->setVisible(false);
    }

    // main_array_toggle (tabletop parent, backroom main parent, light parent,
    // restroom_CLUB) is the original PipelineManager's GL-renderer hack: hide these
    // for a frame then show them, to force the OpenGL pipeline to rebuild. The GX2
    // renderer needs no such rebuild, and the deferred restore proved UNRELIABLE on
    // hardware — "backroom main parent" stayed hidden, which dragged its child
    // "Cube_120_CLUB" (the club blockout = the hall/corridor walls) invisible, so the
    // passage between the bathroom and the dealer room was an empty void with only the
    // distant club showing through the doorway. Skip the toggle entirely: leave these
    // nodes visible from load (matches the net end-state of the original hack, minus
    // the cosmetic one-frame flicker that the viewblocker covered anyway).
    const std::vector<std::string> togglePaths = resolveManagerNodeArrayBinding(manager, "main_array_toggle");
    (void)togglePaths;

    WHBLogPrintf(
        "PipelineManager init applied: scene=%s hide=%d toggle=%d",
        sceneName.c_str(),
        static_cast<int>(resolveManagerNodeArrayBinding(manager, "main_array_hide").size()),
        static_cast<int>(togglePaths.size())
    );
}

void applyMainSceneInitialVisibility(Node* node) {
    if (!node) return;
    // Mirrors main.gd::init_invisible_nodes() + init_invisible_nodes_android/low_perf.
    // These nodes are hidden at scene start per the original GDScript logic.
    static const std::vector<std::string> kHiddenNames = {
        // main.gd invisible_nodes
        "signature machine main parent",
        "health UI_dealer side",
        "health UI_player side",
        "LightsAndroid",
        "crt icon_top leaderboard",
        "crt icon_global overview",
        "crt icon_friends",
        "MeshInstance3D_EndingFinish",
        "MeshInstance3D_Bridge",
        "ColorRect_VeryLowPerfShader",
        "OmniLight3D_Extra",
        // NOTE: "bathroom wall main_crt hole" was hidden here too (mis-grouped with
        // the post-processing nodes). It is the bathroom sink wall (CRT + faucets +
        // broken mirror + 36 meshes) and MUST be visible during the bathroom intro.
        // hideClubBlockout() hides the whole restroom_CLUB during gameplay, so it is
        // not needed here. Removed so the starting room is no longer bare.
        // post-processing subtree — never rendered as plain ColorRect
        "posterization test",
        "opengl post processing",
        "color precision",
        "dithering",
        "test",
        // intro-only player leg — hidden until backroom door kick
        "player leg",
        // ending-only bridge mesh
        "Cube_107",
    };

    for (const auto& hidden : kHiddenNames) {
        if (nodeNameMatches(node->name, hidden)) {
            node->setVisible(false);
            if (node->name.find("backroom") != std::string::npos ||
                node->name.find("Cube_120") != std::string::npos) {
                debugLogPrintf("[HideDiag] applyMainSceneInitialVisibility hid '%s' (match='%s')",
                               node->name.c_str(), hidden.c_str());
            }
            break;
        }
    }

    for (auto& child : node->children) {
        applyMainSceneInitialVisibility(child.get());
    }
}

static uint32_t g_prefabLightGeneration = 1;

struct SceneLightingCache {
    const Node* root = nullptr;
    Node* environmentNode = nullptr;
    const content::SceneLayout* layout = nullptr;
    size_t lightCount = 0;
    uint32_t prefabLightGen = 0;
    struct Entry {
        const content::LayoutLight* def = nullptr;
        Node* node = nullptr;
        std::weak_ptr<int> lifetime;
        bool hasLifetime = false;
        bool skipNonMgr = false;
        bool negOverride = false;
        bool halfOverride = false;
        bool linearValid = false;
        float cachedSrgb[3] = {0.0f, 0.0f, 0.0f};
        float cachedLinearPi[3] = {0.0f, 0.0f, 0.0f};
    };
    std::vector<Entry> entries;
    std::vector<GX2Renderer::SceneLight> scratchLights;
    void invalidate() {
        root = nullptr;
        environmentNode = nullptr;
        layout = nullptr;
        lightCount = 0;
        prefabLightGen = 0;
        entries.clear();
    }
};
static SceneLightingCache g_sceneLightingCache;

#if OPENBR_AUTO_PLAY
// Pinpoint invalid script writes before the scene destructor obscures the
// receiver. This audit runs only in isolated survey builds.
static bool auditSurfaceStorage(Node* node) {
    if(!node)return true;
    std::uintptr_t words[3]{};
    static_assert(sizeof(node->meshSurfaces)==sizeof(words));
    std::memcpy(words,&node->meshSurfaces,sizeof(words));
    if(words[0]>words[1] || words[1]>words[2] || (words[0] && words[0]%alignof(Node*)) ||
       words[2]-words[0]>4096*sizeof(Node*)) {
        WHBLogPrintf("[Node storage] corrupt surfaces path=%s class=%s words=%08x,%08x,%08x",
            node->nodePathFor(".").c_str(),node->scriptClass ? node->scriptClass : node->ui.typeName.c_str(),
            unsigned(words[0]),unsigned(words[1]),unsigned(words[2]));
        return false;
    }
    for(auto& child:node->children)if(!auditSurfaceStorage(child.get()))return false;
    return true;
}
#endif

// Convert the layout's exported OmniLights into the renderer's world-space light set
// and hand them to the SceneManager (Phase D dynamic lighting). The menu scene has no
// lights → lighting disabled (fullbright), matching the original.
void applySceneLighting(SceneManager& sm, const content::SceneLayout& layout) {
    if (g_sceneLightingCache.root != sm.currentScene.get() ||
        g_sceneLightingCache.layout != &layout ||
        g_sceneLightingCache.lightCount != layout.lights.size() ||
        g_sceneLightingCache.prefabLightGen != g_prefabLightGeneration) {
        g_sceneLightingCache.root = sm.currentScene.get();
        g_sceneLightingCache.layout = &layout;
        g_sceneLightingCache.lightCount = layout.lights.size();
        g_sceneLightingCache.prefabLightGen = g_prefabLightGeneration;
        g_sceneLightingCache.environmentNode = nullptr;
        for(const auto& env:layout.environments) if(!env.path.starts_with("__environment_resources/")) {
            g_sceneLightingCache.environmentNode=sm.getNode(env.path);break;
        }
        g_sceneLightingCache.entries.clear();
        g_sceneLightingCache.entries.reserve(layout.lights.size() + 32u);
        for (const auto& L : layout.lights) {
            const size_t slash = L.path.find_last_of('/');
            const std::string name = (slash == std::string::npos) ? L.path : L.path.substr(slash + 1);
            SceneLightingCache::Entry e;
            e.def = &L;
            e.node = sm.getNode(L.path);
            e.skipNonMgr = (name == "light_tabletop interior LS");
            e.negOverride = (name == "OmniLight3D5 LS");
            e.halfOverride = (name == "OmniLight3D4 LS" || name == "OmniLight3D2 LS" || name == "OmniLight3D LS");
            g_sceneLightingCache.entries.push_back(e);
        }
        // Register lights authored inside live instantiated prefabs (e.g. MP player
        // first-person item backlights such as backlight_jammer, muzzle flash, zippo,
        // briefcase and defib lights).
        auto appendPrefabLights = [&](const auto& rec, const ManagerRuntime& rt) -> void {
            for (const auto& scope : rt.prefabs) {
                if (!scope || scope->prefabLifetime.expired() || !scope->sceneRoot || !scope->ownedLayout) continue;
                for (const auto& L : scope->ownedLayout->lights) {
                    std::string relPath = L.path;
                    if (relPath == "__prefab") relPath.clear();
                    else if (relPath.rfind("__prefab/", 0) == 0) relPath.erase(0, 9);
                    Node* lightNode = relPath.empty() ? scope->sceneRoot : scope->sceneRoot->getNode(relPath);
                    if (!lightNode) continue;
                    SceneLightingCache::Entry e;
                    e.def = &L;
                    e.node = lightNode;
                    e.lifetime = scope->prefabLifetime;
                    e.hasLifetime = true;
                    g_sceneLightingCache.entries.push_back(e);
                }
                rec(rec, *scope);
            }
        };
        appendPrefabLights(appendPrefabLights, g_managerRuntime);
    }

    auto& lights = g_sceneLightingCache.scratchLights;
    lights.clear();
    lights.reserve(g_sceneLightingCache.entries.size());
    const bool useLinearPi = kMigrateRoundFlow && !layout.environments.empty();
    for (auto& entry : g_sceneLightingCache.entries) {
        if (entry.hasLifetime && entry.lifetime.expired()) continue;
        const auto& L = *entry.def;
        Node* lightNode = entry.node;
        bool visible = L.visible;
        if (lightNode) {
            visible = true;
            for (Node* n = lightNode; n; n = n->parent) if (!n->isRenderVisible()) { visible = false; break; }
        }
        if (!visible) continue;
        // PipelineManager.AdjustSettings("main") GL-mode tweaks (1:1):
        if (!kEnableManagerRuntime && entry.skipNonMgr) {
            continue;                       // main_light_tabletop.visible = false
        }
        float energy = lightNode ? lightNode->light_energy : L.energy;
        if (!kEnableManagerRuntime && entry.negOverride) {
            energy = -3.54f;                // main_light_tabletop2.light_energy = -3.54 (subtractive)
        } else if (!kEnableManagerRuntime && entry.halfOverride) {
            energy *= 0.5f;                 // main_array_lights: energy /= 2
        }
        if (energy == 0.0f) {
            continue;
        }
        const float rangeValue = lightNode ? lightNode->omni_range : L.range;
        const float range = rangeValue > 0.001f ? rangeValue : 5.0f;
        GX2Renderer::SceneLight sl;
        const Mat4 world = lightNode ? lightNode->getGlobalTransformCached() : Mat4::identity();
        if (L.directional) {
            Vec3 direction = lightNode ? Vec3{world.m[8], world.m[9], world.m[10]}
                                       : Vec3{L.direction[0], L.direction[1], L.direction[2]};
            direction = direction.normalize();
            sl.position[0] = direction.x; sl.position[1] = direction.y; sl.position[2] = direction.z;
            sl.invRange = -1.0f;
            sl.range = 1e9f;
        } else {
            if (lightNode) {
                sl.position[0] = world.m[12]; sl.position[1] = world.m[13]; sl.position[2] = world.m[14];
            } else {
                sl.position[0] = L.position[0]; sl.position[1] = L.position[1]; sl.position[2] = L.position[2];
            }
            sl.invRange = 1.0f / range;
            sl.range = range;
        }
        const float cr = lightNode ? lightNode->light_color.x : L.color[0];
        const float cg = lightNode ? lightNode->light_color.y : L.color[1];
        const float cb = lightNode ? lightNode->light_color.z : L.color[2];
        if (useLinearPi) {
            // Godot's non-physical light mode multiplies energy by PI, and
            // transfers Light3D.color from sRGB to linear before the BRDF.
            if (!entry.linearValid ||
                entry.cachedSrgb[0] != cr || entry.cachedSrgb[1] != cg || entry.cachedSrgb[2] != cb) {
                const float srgb[3] = {cr, cg, cb};
                for (int channel = 0; channel < 3; ++channel) {
                    const float c = srgb[channel];
                    const float lin = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
                    entry.cachedSrgb[channel] = c;
                    entry.cachedLinearPi[channel] = lin * 3.14159265358979323846f;
                }
                entry.linearValid = true;
            }
            sl.color[0] = entry.cachedLinearPi[0] * energy;
            sl.color[1] = entry.cachedLinearPi[1] * energy;
            sl.color[2] = entry.cachedLinearPi[2] * energy;
        } else {
            sl.color[0] = cr * energy;
            sl.color[1] = cg * energy;
            sl.color[2] = cb * energy;
        }
        sl.attenuation = L.attenuation;
        sl.cullMask = L.cullMask;
        if (L.negative) for (float& component : sl.color) component = -component;
        lights.push_back(sl);
    }
    const bool hasLights = !lights.empty();
    // Keep the accepted native menu calibration; gameplay takes its ambient and
    // exposure from the source Environment instead of adding a synthetic fill.
    float aR = hasLights ? 0.07f : 0, aG = hasLights ? 0.048f : 0, aB = hasLights ? 0.030f : 0;
    float exposure = 2.3f;
    if (kMigrateRoundFlow && g_sceneLightingCache.environmentNode && g_sceneLightingCache.environmentNode->environment) {
        const auto& env = *g_sceneLightingCache.environmentNode->environment;
        aR = env.ambient_light_color.x * env.ambient_light_energy;
        aG = env.ambient_light_color.y * env.ambient_light_energy;
        aB = env.ambient_light_color.z * env.ambient_light_energy;
        exposure = env.tonemap_exposure;
    }
    sm.setLightData(lights, aR, aG, aB, exposure, hasLights || !layout.environments.empty(), kMigrateRoundFlow && !layout.environments.empty());
}

bool buildSceneFromLayout(
    SceneManager& sm,
    const std::string& layoutName,
    content::SceneLayout* outLayout,
    CameraNode** outCamera,
    std::string& error,
    std::unordered_map<std::string, std::shared_ptr<Mesh>>* reusableMeshes = nullptr,
    const content::SceneLayout* preparedLayout = nullptr,
    std::unordered_map<std::string, std::shared_ptr<content::SkinData>>* reusableSkins = nullptr
) {
    struct ScopedLookupTrackPause {
        bool prev;
        ScopedLookupTrackPause() : prev(Node::isPropertyLookupTracking()) { Node::setPropertyLookupTracking(false); }
        ~ScopedLookupTrackPause() { Node::setPropertyLookupTracking(prev); }
    } pauseLookupTracking;
    content::SceneLayout parsedLayout;
    if (!preparedLayout) {
        const std::string layoutPath=resolveLayoutPath(layoutName);
        if (layoutPath.empty()) { error=layoutName+" not found"; return false; }
        if (!content::loadSceneLayoutFromFile(layoutPath,parsedLayout,error)) return false;
    }
    const content::SceneLayout& layout=preparedLayout ? *preparedLayout : parsedLayout;

    auto root = std::make_unique<Node>();
    root->name = "Root";

    // Default camera transform from exported scene state.
    Mat4 initialCameraTransform = content::transform3DToMat4(layout.camera.transform);

    // For main.layout the saved Camera node transform is the last editor position
    // (often the ending/vehicle shot), NOT the bathroom intro position.
    // Instead, prefer the "restroom" camera socket which is the correct intro start.
    // Fall back to any socket containing "bathroom" in its name.
    // Only do this fallback for main.layout (menu and others use their own start).
    if (layoutName == "main.layout") {
        bool foundRestroom = false;
        for (const auto& sock : layout.cameraSockets) {
            if (sock.socketName == "restroom") {
                initialCameraTransform = cameraMatrixFromGodotEulerYXZ(sock.pos, sock.rotDegrees);
                WHBLogPrintf("Camera init: using restroom socket (%.1f %.1f %.1f)",
                    sock.pos.x, sock.pos.y, sock.pos.z);
                foundRestroom = true;
                break;
            }
        }
        if (!foundRestroom) {
            // Last resort: use camera_transform from layout (dealer table area is better than vehicle)
            WHBLogPrintf("Camera init: restroom socket not found, using camera_transform");
        }
    }
    // Whether the camera transform was explicitly overridden above (vs using layout's default).
    // The node3d "Camera" entry in the layout re-applies the exported scene transform; we must
    // skip that assignment whenever an override has been set so it doesn't get undone.
    // menu.layout now uses its authored +9.0 deg Godot camera transform so the top of the
    // frustum stays below the shell waterfall wrap seam (applyMenuTitlePresentation frames
    // the title plane relative to the active camera transform).
    const bool cameraTransformOverridden = false;

    auto camera = std::make_unique<CameraNode>();
    CameraNode* cameraRaw = camera.get();
    camera->name = "Camera";
    camera->setLocalTransformMatrix(initialCameraTransform);
    camera->fov = layout.camera.fovDegrees;
    camera->nearClip = layout.camera.nearClip;
    camera->farClip = layout.camera.farClip;
    camera->cullMask = layout.camera.cullMask;
    root->addChild(std::move(camera));

    std::unordered_map<std::string, Node*> pathMap;
    pathMap[""] = root.get();
    pathMap["Camera"] = cameraRaw;
    std::unordered_set<std::string> meshInstancePaths;
    meshInstancePaths.reserve(layout.instances.size());
    for (const auto& inst : layout.instances) {
        if (!inst.path.empty()) {
            meshInstancePaths.insert(inst.path);
        }
    }

    std::function<Node*(const std::string&)> ensureNodePath = [&](const std::string& path) -> Node* {
        if (path.empty()) {
            return root.get();
        }
        auto it = pathMap.find(path);
        if (it != pathMap.end()) {
            return it->second;
        }
        const std::string parentPath = pathParent(path);
        Node* parent = ensureNodePath(parentPath);

        auto node = std::make_unique<Node>();
        node->name = pathLeaf(path);
        Node* raw = node.get();
        parent->addChild(std::move(node));
        pathMap[path] = raw;
        return raw;
    };

    std::vector<content::LayoutNode> genericNodes = layout.genericNodes;
    std::sort(
        genericNodes.begin(),
        genericNodes.end(),
        [](const content::LayoutNode& a, const content::LayoutNode& b) {
            const int da = static_cast<int>(std::count(a.path.begin(), a.path.end(), '/'));
            const int db = static_cast<int>(std::count(b.path.begin(), b.path.end(), '/'));
            if (da != db) return da < db;
            return a.path < b.path;
        }
    );

    for (const auto& nodeDef : genericNodes) {
        if (nodeDef.path.empty()) continue;
        const std::string parentPath = pathParent(nodeDef.path);
        Node* parent = ensureNodePath(parentPath);

        auto itExisting = pathMap.find(nodeDef.path);
        if (itExisting != pathMap.end()) {
            Node* existing = itExisting->second;
            existing->setVisible(nodeDef.visible);
            continue;
        }

        if (nodeDef.path == "Camera") {
            cameraRaw->setVisible(nodeDef.visible);
            continue;
        }

        std::unique_ptr<Node> node;
        if (nodeDef.type == "ItemList") node = std::make_unique<ItemList>();
        else if (nodeDef.type == "TabContainer") node = std::make_unique<TabContainer>();
        else if (nodeDef.type == "TextEdit") node = std::make_unique<TextEdit>();
        else node = std::make_unique<Node>();
        node->name = pathLeaf(nodeDef.path);
        node->ui.typeName = nodeDef.type;
        node->setVisible(nodeDef.visible);
        Node* raw = node.get();
        parent->addChild(std::move(node));
        pathMap[nodeDef.path] = raw;
    }

    for(const auto& state:layout.physicsStates) {
        Node* node=ensureNodePath(state.path);
        node->collision_layer=state.layer; node->collision_mask=state.mask; node->disabled=state.disabled;
    }
    for (const auto& env : layout.environments) {
        Node* node = ensureNodePath(env.path);
        node->environment->adjustment_enabled = env.enabled;
        node->environment->adjustment_brightness = env.brightness;
        node->environment->adjustment_contrast = env.contrast;
        node->environment->adjustment_saturation = env.saturation;
        node->environment->fog_enabled=env.fogEnabled;
        node->environment->fog_density=env.fogDensity;
        node->environment->fog_light_color={env.fogColor[0],env.fogColor[1],env.fogColor[2],1};
        node->environment->fog_light_energy=env.fogEnergy;
        node->environment->fog_height=env.fogHeight;
        node->environment->fog_height_density=env.fogHeightDensity;
        node->environment->background_mode = env.backgroundMode;
        node->environment->background_color = {env.background[0],env.background[1],env.background[2],env.background[3]};
        node->environment->ambient_light_color = {env.ambientColor[0],env.ambientColor[1],env.ambientColor[2],1};
        node->environment->ambient_light_energy = env.ambientEnergy;
        node->environment->tonemap_exposure = env.exposure;
        node->environment->tonemap_mode = env.tonemapMode;
        node->environment->sky_texture = env.skyTexture;
        node->environment->sky_energy = env.skyEnergy;
        node->environment->sky_rotation = env.skyRotation;
    }
    std::vector<content::LayoutUiNode> uiNodes = layout.uiNodes;
    std::sort(
        uiNodes.begin(),
        uiNodes.end(),
        [](const content::LayoutUiNode& a, const content::LayoutUiNode& b) {
            const int da = static_cast<int>(std::count(a.path.begin(), a.path.end(), '/'));
            const int db = static_cast<int>(std::count(b.path.begin(), b.path.end(), '/'));
            if (da != db) return da < db;
            return a.path < b.path;
        }
    );

    for (const auto& nodeDef : uiNodes) {
        if (nodeDef.path.empty()) continue;
        Node* uiNode = ensureNodePath(nodeDef.path);
        uiNode->setVisible(nodeDef.visible);
        uiNode->setModulateColor(nodeDef.modulate);
        uiNode->ui.enabled = true;
        uiNode->markUiSubtree();
        if (nodeDef.type == "Label3D") uiNode->markLabel3DSubtree();
        uiNode->mouse_filter = nodeDef.mouseFilter;
        uiNode->focus_mode = nodeDef.focusMode;
        uiNode->disabled = nodeDef.disabled;
        uiNode->max_lines_visible = nodeDef.maxLinesVisible;
        uiNode->visible_characters = nodeDef.visibleCharacters;
        uiNode->visible_ratio = nodeDef.visibleRatio;
        uiNode->ui.patchMargins = nodeDef.patchMargins;
        uiNode->ui.patchScale = nodeDef.patchScale;
        uiNode->ui.patchDrawCenter = nodeDef.patchDrawCenter;
        uiNode->ui.typeName = nodeDef.type;
        uiNode->ui.authoredLayout=nodeDef.authoredLayout;
        uiNode->ui.anchors=nodeDef.anchors; uiNode->ui.offsets=nodeDef.offsets;
        uiNode->ui.growH=nodeDef.growH; uiNode->ui.growV=nodeDef.growV;
        uiNode->ui.minimumByLocale=nodeDef.minimumByLocale;
        uiNode->ui.left = nodeDef.left;
        uiNode->ui.top = nodeDef.top;
        uiNode->ui.right = nodeDef.right;
        uiNode->ui.bottom = nodeDef.bottom;
        uiNode->ui.basePosition2D = {nodeDef.left, nodeDef.top};
        uiNode->ui.animOffset2D = {0.0f, 0.0f};
        uiNode->ui.scale2D = nodeDef.scale;
        if (nodeDef.type != "Label3D") {
            uiNode->scale = {nodeDef.scale.x, nodeDef.scale.y, 1.0f};
            uiNode->propertySnapshot_.scale = uiNode->scale;
        }
        uiNode->ui.pivot = nodeDef.pivot;
        uiNode->ui.rotation = nodeDef.rotation;
        uiNode->ui.selfModulate = nodeDef.selfModulate;
        uiNode->ui.color = nodeDef.color;
        uiNode->ui.fontColor = nodeDef.fontColor;
        uiNode->ui.fontSize = nodeDef.fontSize;
        uiNode->ui.horizontalAlignment = nodeDef.horizontalAlignment;
        uiNode->ui.verticalAlignment = nodeDef.verticalAlignment;
        uiNode->ui.zIndex = nodeDef.zIndex;
        uiNode->ui.fontResourcePath = nodeDef.fontResourcePath;
        uiNode->ui.texturePath = nodeDef.texturePath;
        uiNode->ui.text = nodeDef.text;
        uiNode->text = nodeDef.text;
    }

    std::vector<content::LayoutNode3D> helperNodes = layout.nodes;
    std::sort(
        helperNodes.begin(),
        helperNodes.end(),
        [](const content::LayoutNode3D& a, const content::LayoutNode3D& b) {
            const int da = static_cast<int>(std::count(a.path.begin(), a.path.end(), '/'));
            const int db = static_cast<int>(std::count(b.path.begin(), b.path.end(), '/'));
            if (da != db) return da < db;
            return a.path < b.path;
        }
    );

    for (const auto& nodeDef : helperNodes) {
        if (nodeDef.path.empty()) continue;
        const std::string parentPath = pathParent(nodeDef.path);
        Node* parent = ensureNodePath(parentPath);

        auto itExisting = pathMap.find(nodeDef.path);
        if (itExisting != pathMap.end()) {
            Node* existing = itExisting->second;
            if (meshInstancePaths.find(nodeDef.path) != meshInstancePaths.end()
                && existing != cameraRaw
                && dynamic_cast<SharedMeshNode*>(existing) == nullptr) {
                if (Node* upgraded = upgradePlaceholderNodeToSharedMeshNode(existing)) {
                    existing = upgraded;
                    itExisting->second = upgraded;
                }
            }
            // Don't overwrite the camera transform when we've applied a manual override.
            if (!(cameraTransformOverridden && existing == cameraRaw)) {
                existing->setLocalTransformMatrix(content::transform3DToMat4(nodeDef.transform));
            }
            existing->setVisible(nodeDef.visible);
            if (nodeDef.type == "Label3D") {
                existing->ui.enabled = true;
                existing->markUiSubtree();
                existing->markLabel3DSubtree();
                existing->ui.typeName = "Label3D";
                existing->ui.text = nodeDef.text;
                existing->text = nodeDef.text;
                existing->ui.fontResourcePath = nodeDef.fontResourcePath;
                existing->ui.fontSize = nodeDef.fontSize;
                existing->ui.pixelSize = nodeDef.pixelSize;
                existing->ui.horizontalAlignment = nodeDef.horizontalAlignment;
                existing->ui.verticalAlignment = nodeDef.verticalAlignment;
                existing->ui.lineSpacing = nodeDef.lineSpacing;
                existing->ui.textShaded = nodeDef.shaded;
                existing->ui.textNoDepthTest = nodeDef.noDepthTest;
                existing->modulateColor = nodeDef.modulate;
                existing->ui.fontColor = nodeDef.fontColor;
                existing->transparency = nodeDef.transparency;
                existing->propertySnapshot_.transparency = nodeDef.transparency;
            }
            continue;
        }

        if (nodeDef.path == "Camera") {
            if (!cameraTransformOverridden) {
                cameraRaw->setLocalTransformMatrix(content::transform3DToMat4(nodeDef.transform));
            }
            cameraRaw->setVisible(nodeDef.visible);
            continue;
        }

        if (meshInstancePaths.find(nodeDef.path) != meshInstancePaths.end()) {
            auto node = std::make_unique<SharedMeshNode>();
            node->name = pathLeaf(nodeDef.path);
            node->setLocalTransformMatrix(content::transform3DToMat4(nodeDef.transform));
            node->setVisible(nodeDef.visible);
            Node* raw = node.get();
            parent->addChild(std::move(node));
            pathMap[nodeDef.path] = raw;
        } else {
            auto node = std::make_unique<Node>();
            node->name = pathLeaf(nodeDef.path);
            node->setLocalTransformMatrix(content::transform3DToMat4(nodeDef.transform));
            node->setVisible(nodeDef.visible);
            if (nodeDef.type == "Label3D") {
                node->ui.enabled = true;
                node->markUiSubtree();
                node->markLabel3DSubtree();
                node->ui.typeName = "Label3D";
                node->ui.text = nodeDef.text;
                node->text = nodeDef.text;
                node->ui.fontResourcePath = nodeDef.fontResourcePath;
                node->ui.fontSize = nodeDef.fontSize;
                node->ui.pixelSize = nodeDef.pixelSize;
                node->ui.horizontalAlignment = nodeDef.horizontalAlignment;
                node->ui.verticalAlignment = nodeDef.verticalAlignment;
                node->ui.lineSpacing = nodeDef.lineSpacing;
                node->ui.textShaded = nodeDef.shaded;
                node->ui.textNoDepthTest = nodeDef.noDepthTest;
                node->modulateColor = nodeDef.modulate;
                node->ui.fontColor = nodeDef.fontColor;
                node->transparency = nodeDef.transparency;
                node->propertySnapshot_.transparency = nodeDef.transparency;
            }
            Node* raw = node.get();
            parent->addChild(std::move(node));
            pathMap[nodeDef.path] = raw;
        }
    }

    std::unordered_map<std::string, std::shared_ptr<Mesh>> localMeshCache;
    auto& meshCache = reusableMeshes ? *reusableMeshes : localMeshCache;
    int loadedInstances = 0;

    std::vector<content::LayoutInstance> meshInstances = layout.instances;
    std::sort(
        meshInstances.begin(),
        meshInstances.end(),
        [](const content::LayoutInstance& a, const content::LayoutInstance& b) {
            const int da = static_cast<int>(std::count(a.path.begin(), a.path.end(), '/'));
            const int db = static_cast<int>(std::count(b.path.begin(), b.path.end(), '/'));
            if (da != db) return da < db;
            return a.path < b.path;
        }
    );

    if (content::AssetPackRegistry::instance().meshes.isOpen()) {
        const auto& meshPack = content::AssetPackRegistry::instance().meshes;
        std::vector<std::pair<uint64_t, std::string>> meshPreload;
        std::unordered_set<std::string> seenMeshes;
        meshPreload.reserve(meshInstances.size());
        seenMeshes.reserve(meshInstances.size());
        for (const auto& inst : meshInstances) {
            if (!inst.meshFile.empty() && meshCache.find(inst.meshFile) == meshCache.end() &&
                seenMeshes.insert(inst.meshFile).second) {
                meshPreload.emplace_back(
                    meshPack.offsetOf(content::AssetPack::basenameOf(inst.meshFile)),
                    inst.meshFile);
            }
        }
        std::sort(meshPreload.begin(), meshPreload.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& item : meshPreload) {
            const std::string meshPath = resolveMeshPath(item.second);
            if (meshPath.empty()) continue;
            std::unique_ptr<Mesh> loadedMesh;
            std::string loadError;
            if (content::loadMeshFromFile(meshPath, loadedMesh, loadError) && loadedMesh) {
                meshCache.emplace(item.second, std::shared_ptr<Mesh>(std::move(loadedMesh)));
            }
        }
    }

    for (const auto& inst : meshInstances) {
        const std::string instPath = inst.path;
        if (instPath.empty()) {
            continue;
        }
        const std::string parentPath = pathParent(instPath);
        Node* parent = ensureNodePath(parentPath);

        std::shared_ptr<Mesh> shared;
        auto it = meshCache.find(inst.meshFile);
        if (it != meshCache.end()) {
            shared = it->second;
        } else {
            const std::string meshPath = resolveMeshPath(inst.meshFile);
            if (meshPath.empty()) {
                WHBLogPrintf("Layout mesh missing: %s", inst.meshFile.c_str());
                continue;
            }

            std::unique_ptr<Mesh> loadedMesh;
            std::string loadError;
            if (!content::loadMeshFromFile(meshPath, loadedMesh, loadError) || !loadedMesh) {
                WHBLogPrintf("Layout mesh load failed (%s): %s", meshPath.c_str(), loadError.c_str());
                continue;
            }

            shared = std::shared_ptr<Mesh>(std::move(loadedMesh));
            meshCache.emplace(inst.meshFile, shared);
        }

        auto itExisting = pathMap.find(instPath);
        if (itExisting != pathMap.end()) {
            if (dynamic_cast<SharedMeshNode*>(itExisting->second) == nullptr) {
                if (Node* upgraded = upgradePlaceholderNodeToSharedMeshNode(itExisting->second)) {
                    itExisting->second = upgraded;
                }
            }
            if (auto* meshNode = dynamic_cast<SharedMeshNode*>(itExisting->second)) {
                meshNode->sharedMesh = shared;
                meshNode->mesh = meshNode->sharedMesh.get();
                meshNode->renderLayerMask = inst.layers;
                meshNode->blendMode = inst.blendMode;
                meshNode->setVisible(inst.visible);
                meshNode->visibilityRangeEnd = inst.visibilityRangeEnd;
                meshNode->overrideTexturePath = inst.overrideTexture;
                meshNode->setLocalTransformMatrix(content::transform3DToMat4(inst.transform));
                ++loadedInstances;
                continue;
            }
        }

        auto node = std::make_unique<SharedMeshNode>();
        node->name = pathLeaf(instPath);
        node->sharedMesh = shared;
        node->mesh = node->sharedMesh.get();
        node->renderLayerMask = inst.layers;
        node->blendMode = inst.blendMode;
        node->setVisible(inst.visible);
        node->visibilityRangeEnd = inst.visibilityRangeEnd;
        node->overrideTexturePath = inst.overrideTexture;
        node->setLocalTransformMatrix(content::transform3DToMat4(inst.transform));
        Node* raw = node.get();
        parent->addChild(std::move(node));
        pathMap[instPath] = raw;
        ++loadedInstances;
    }

    auto findPathNode = [&](const std::string& p) -> Node* {
        if (p.empty()) return root.get();
        auto it = pathMap.find(p);
        if (it != pathMap.end()) return it->second;
        return root->getNode(p);
    };

    // Index skeleton bones once per skeleton and flag every bone node so animated
    // skeleton updates skip costly Euler conversion and override-matrix recomposition.
    std::unordered_map<Node*, std::unordered_map<std::string, Node*>> skeletonBoneMaps;
    auto skeletonBone = [&](Node* skeleton, const std::string& name) -> Node* {
        if (!skeleton) return nullptr;
        auto itSkel = skeletonBoneMaps.find(skeleton);
        if (itSkel == skeletonBoneMaps.end()) {
            std::unordered_map<std::string, Node*> boneMap;
            if (Node* bonesRoot = skeleton->getNode("__bones")) {
                std::function<void(Node*)> indexBones = [&](Node* n) {
                    if (!n) return;
                    for (auto& c : n->children) {
                        c->isBoneNode = true;
                        boneMap.emplace(c->name, c.get());
                        indexBones(c.get());
                    }
                };
                indexBones(bonesRoot);
            }
            itSkel = skeletonBoneMaps.emplace(skeleton, std::move(boneMap)).first;
        }
        auto itBone = itSkel->second.find(name);
        if (itBone != itSkel->second.end()) return itBone->second;
        if (Node* fallback = skeleton->findChild(name)) {
            fallback->isBoneNode = true;
            itSkel->second.emplace(name, fallback);
            return fallback;
        }
        return nullptr;
    };

    for (const auto& pose : layout.bonePoses) {
        Node* skeleton = findPathNode(pose.skeleton);
        Node* bone = skeletonBone(skeleton, pose.bone);
        if (!bone) { error="Missing skeleton bone: "+pose.skeleton+":"+pose.bone; return false; }
        bone->setLocalTransformMatrix(content::transform3DToMat4(pose.transform));
    }
    for (const auto& attachment : layout.boneAttachments) {
        Node* target = findPathNode(attachment.path);
        Node* skeleton = findPathNode(attachment.skeleton);
        if (!target || !skeleton || !(target->followBone=skeletonBone(skeleton,attachment.bone))) {
            error="Missing bone attachment: "+attachment.path; return false;
        }
        target->setGlobalTransform(target->followBone->getGlobalTransform());
    }
    std::unordered_map<std::string, std::shared_ptr<content::SkinData>> localSkinCache;
    auto& skinCache = reusableSkins ? *reusableSkins : localSkinCache;
    if (content::AssetPackRegistry::instance().skins.isOpen() && !layout.skins.empty()) {
        const auto& skinPack = content::AssetPackRegistry::instance().skins;
        std::vector<std::pair<uint64_t, std::string>> skinPreload;
        std::unordered_set<std::string> seenSkins;
        for (const auto& skin : layout.skins) {
            if (!skin.file.empty() && skinCache.find(skin.file) == skinCache.end() &&
                seenSkins.insert(skin.file).second) {
                skinPreload.emplace_back(
                    skinPack.offsetOf(content::AssetPack::basenameOf(skin.file)),
                    skin.file);
            }
        }
        std::sort(skinPreload.begin(), skinPreload.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& item : skinPreload) {
            auto data = std::make_shared<content::SkinData>();
            std::string skinErr;
            if (content::loadSkinFromFile("/vol/content/assets/skins/" + item.second, *data, skinErr)) {
                skinCache.emplace(item.second, std::move(data));
            }
        }
    }
    for (const auto& skin : layout.skins) {
        auto* meshNode = dynamic_cast<MeshNode*>(findPathNode(skin.path));
        Node* skeleton = findPathNode(skin.skeleton);
        if (!meshNode || !skeleton) { error="Missing skin target: "+skin.path; return false; }
        std::shared_ptr<content::SkinData> data;
        auto itSkin = skinCache.find(skin.file);
        if (itSkin != skinCache.end()) {
            data = itSkin->second;
        } else {
            data = std::make_shared<content::SkinData>();
            if (!content::loadSkinFromFile("/vol/content/assets/skins/"+skin.file,*data,error)) return false;
            skinCache.emplace(skin.file, data);
        }
        if (!meshNode->mesh || data->vertices.size()!=meshNode->mesh->vertices.size()) {
            error="Skin vertex count mismatch: "+skin.path; return false;
        }
        meshNode->skinBones.reserve(skin.binds.size());
        meshNode->skinBindPoses.reserve(skin.binds.size());
        for (const auto& bind : skin.binds) {
            Node* bone = skeletonBone(skeleton,bind.bone);
            if (!bone) { error="Missing skin bone: "+bind.bone; return false; }
            meshNode->skinBones.push_back(bone);
            meshNode->skinBindPoses.push_back(content::transform3DToMat4(bind.transform));
        }
        meshNode->skinData=std::move(data);
        meshNode->markRuntimeDynamic();
    }
    WHBLogPrintf("[Skin] linked %zu surfaces and %zu bone attachments",layout.skins.size(),layout.boneAttachments.size());
    for (const auto& light : layout.lights) {
        Node* node = findPathNode(light.path);
        if (!node) continue;
        node->light_energy = light.energy;
        node->light_color = {light.color[0], light.color[1], light.color[2], 1};
        node->omni_range = light.range;
    }
    for (const auto& surface : layout.surfaces) {
        Node* owner = findPathNode(surface.owner);
        Node* part = findPathNode(surface.path);
        if (!owner || !part) continue;
        if (owner->meshSurfaces.size() <= static_cast<size_t>(surface.index))
            owner->meshSurfaces.resize(surface.index + 1, nullptr);
        owner->meshSurfaces[surface.index] = part;
        if (auto* mesh = dynamic_cast<MeshNode*>(part)) mesh->surfaceOwner = owner;
    }
    for (const auto& render : layout.meshRender) {
        if (auto* node=dynamic_cast<MeshNode*>(findPathNode(render.path))) {
            node->renderCullMode=render.cullMode; node->renderShadingMode=render.shadingMode; node->renderTextureFilter=render.textureFilter; node->transparency=render.transparency; node->renderMaterialTransparency=render.materialTransparency;
        }
    }
    for (const auto& order : layout.childOrders) {
        Node* parent = findPathNode(order.parent);
        if (!parent) continue;
        auto rank = [&](const std::string& name) {
            auto it = std::find(order.names.begin(), order.names.end(), name);
            return static_cast<size_t>(it - order.names.begin());
        };
        std::stable_sort(parent->children.begin(), parent->children.end(),
            [&](const auto& a, const auto& b) { return rank(a->name) < rank(b->name); });
    }

    if (loadedInstances == 0 && layout.uiNodes.empty() && layout.particles.empty()) {
        error = "layout loaded but produced zero renderable mesh instances";
        return false;
    }

    WHBLogPrintf("Scene layout loaded (%s): %d instances", layoutName.c_str(), loadedInstances);
    if (layoutName == "main.layout" && !kMigrateRoundFlow) {
        applyMainSceneInitialVisibility(root.get());
    } else if (layoutName == "menu.layout") {
        bindStaticAuthoredMaterials(*root,layout);
        applyMenuTitlePresentation(*root, *cameraRaw);
        prepareMenuWaterfallSeamlessLoop(*root);
    } else if (layoutName == "mp_lobby.layout") {
        if (Node* testLabel = root->getNode("ui/ui parent main/ui parent_lobby home/Label_Test")) {
            testLabel->setVisible(false);
        }
    }
    if (!kMigrateRoundFlow || layoutName == "menu.layout") {
        applyManagerTransparencyInitialState(layout, *root);
        applyButtonManagerInitialState(layout, *root);
    }
    if (outLayout) {
        *outLayout = preparedLayout ? *preparedLayout : std::move(parsedLayout);
    }
    if (outCamera) {
        *outCamera = cameraRaw;
    }
    // Free the old scene's GPU buffers before the unique_ptr swap below destroys
    // the old scene tree.  The pendingScene path in SceneManager::update() does
    // the same thing; buildSceneFromLayout bypasses that path so we must do it
    // explicitly here to avoid accumulating stale GPU buffer cache entries across
    // scene switches (menu→game→result→menu loops).
    sm.releaseGPUResourcesForSceneSwitch();

    sm.currentScene = std::move(root);
    return true;
}

void addFallbackSpinner(Node& root) {
    struct SpinnerMesh : public MeshNode {
        std::unique_ptr<Mesh> owned;
        float t = 0.0f;

        SpinnerMesh() {
            owned = std::make_unique<Mesh>();
            mesh = owned.get();
            mesh->vertices = {
                {{ 0.0f,  0.5f, 0.0f}, {0,0}, {0,0,1}, {220,  50,  50, 255}},
                {{-0.5f, -0.5f, 0.0f}, {0,0}, {0,0,1}, { 50, 220,  50, 255}},
                {{ 0.5f, -0.5f, 0.0f}, {0,0}, {0,0,1}, { 50,  50, 220, 255}},
            };
            mesh->indices = {0, 1, 2};
            name = "FallbackSpinner";
        }

        bool hasCustomProcess() const override { return true; }
        void process(float dt) override {
            t += dt;
            position.y = std::sin(t * 2.0f) * 0.3f;
            float a = t * 1.5f;
            rotation.z = std::sin(a * 0.5f);
            rotation.w = std::cos(a * 0.5f);
        }
    };

    auto spinner = std::make_unique<SpinnerMesh>();
    root.addChild(std::move(spinner));
}

} // namespace

int gd_get_speaker(const std::string& path) { return lookupRuntimeSpeaker(path); }

void buildFallbackTestScene(SceneManager& sm, CameraNode** outCamera) {
    auto root = std::make_unique<Node>();
    root->name = "Root";

    auto camera = std::make_unique<CameraNode>();
    CameraNode* cameraRaw = camera.get();
    camera->name    = "MainCamera";
    camera->position = {0, 0.35f, 3.2f};
    root->addChild(std::move(camera));

    const std::string meshName = ".assets__models__tabletop_interior1.mesh";
    const std::string meshPath = resolveMeshPath(meshName);

    std::unique_ptr<Mesh> loadedMesh;
    std::string loadError;
    if (!meshPath.empty() && content::loadMeshFromFile(meshPath, loadedMesh, loadError) && loadedMesh) {
        WHBLogPrintf("Loaded runtime mesh: %s", meshPath.c_str());
        auto node = std::make_unique<OwnedMeshNode>();
        node->name = "TabletopMesh";
        node->ownedMesh = std::move(loadedMesh);
        node->mesh = node->ownedMesh.get();
        fitMeshToView(*node);
        root->addChild(std::move(node));
    } else {
        if (meshPath.empty()) {
            WHBLogPrintf("Runtime mesh not found, fallback to spinner.");
        } else {
            WHBLogPrintf("Mesh load failed (%s): %s", meshPath.c_str(), loadError.c_str());
        }
        addFallbackSpinner(*root);
    }

    if (outCamera) {
        *outCamera = cameraRaw;
    }
    sm.releaseGPUResourcesForSceneSwitch();
    sm.currentScene = std::move(root);
}

#if OPENBR_HELLO_ONLY
// Self-contained openbr_gx2_hello replica. Runs inside the main binary with
// GX2Renderer/SDL/audio/scene all bypassed. WHBProcInit()/WHBLogCafeInit()/
// debugLogOpen() must already have run.
static int runHelloOnlyDiagnostic() {
    debugLogPrintf("HELLO-ONLY: begin (GX2Renderer/SDL/game bypassed)");

    if (!WHBGfxInit()) {
        debugLogPrintf("HELLO-ONLY: WHBGfxInit failed");
        return -1;
    }
    debugLogPrintf("HELLO-ONLY: WHBGfxInit OK");

    static constexpr const char* kVS = R"(
#version 400 core
layout(location = 0) in vec4 aColor;
layout(location = 1) in vec4 aPosition;
out vec4 vColor;
void main() { gl_Position = vec4(aPosition); vColor = aColor; }
)";
    static constexpr const char* kPS = R"(
#version 400 core
in vec4 vColor;
out vec4 FragColor;
void main() { FragColor = vColor; }
)";

    WHBGfxShaderGroup group{};
    bool ok = false;
    if (GLSL_Init()) {
        char err[1024] = {};
        GX2VertexShader* vs = GLSL_CompileVertexShader(kVS, err, sizeof(err), GLSL_COMPILER_FLAG_NONE);
        GX2PixelShader* ps = vs ? GLSL_CompilePixelShader(kPS, err, sizeof(err), GLSL_COMPILER_FLAG_NONE) : nullptr;
        if (vs && ps) {
            group.vertexShader = vs;
            group.pixelShader = ps;
            if (vs->program && vs->size) GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, vs->program, vs->size);
            if (ps->program && ps->size) GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, ps->program, ps->size);
            WHBGfxInitShaderAttribute(&group, "aPosition", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32);
            WHBGfxInitShaderAttribute(&group, "aColor",    1, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32);
            WHBGfxInitFetchShader(&group);
            if (group.fetchShader.program && group.fetchShader.size)
                GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, group.fetchShader.program, group.fetchShader.size);
            ok = true;
            debugLogPrintf("HELLO-ONLY: shader ready VS=%u PS=%u vsMode=%u",
                           vs->size, ps->size, static_cast<unsigned>(vs->mode));
        } else {
            debugLogPrintf("HELLO-ONLY: shader compile failed: %s", err);
        }
    } else {
        debugLogPrintf("HELLO-ONLY: GLSL_Init failed (glslcompiler.rpl missing?)");
    }

    GX2RBuffer pos{}, col{};
    if (ok) {
        const float positions[12] = { -0.78f,-0.72f,0.0f,1.0f,  0.0f,0.78f,0.0f,1.0f,  0.78f,-0.72f,0.0f,1.0f };
        const float colors[12]    = {  1.0f,0.10f,0.20f,1.0f,  0.10f,1.0f,0.35f,1.0f,  0.15f,0.35f,1.0f,1.0f };
        auto mk = [](GX2RBuffer& b, const float* src) -> bool {
            std::memset(&b, 0, sizeof(b));
            b.flags = GX2R_RESOURCE_BIND_VERTEX_BUFFER | GX2R_RESOURCE_USAGE_CPU_READ |
                      GX2R_RESOURCE_USAGE_CPU_WRITE | GX2R_RESOURCE_USAGE_GPU_READ;
            b.elemSize = 4u * sizeof(float);
            b.elemCount = 3u;
            if (!GX2RCreateBuffer(&b)) return false;
            void* d = GX2RLockBufferEx(&b, GX2R_RESOURCE_BIND_NONE);
            if (!d) return false;
            std::memcpy(d, src, 12u * sizeof(float));
            GX2RUnlockBufferEx(&b, GX2R_RESOURCE_BIND_NONE);
            return true;
        };
        ok = mk(pos, positions) && mk(col, colors);
        debugLogPrintf("HELLO-ONLY: buffers %s", ok ? "ready" : "FAILED");
    }

    uint32_t frame = 0;
    while (WHBProcIsRunning()) {
        WHBGfxBeginRender();
        WHBGfxBeginRenderTV();
        WHBGfxClearColor(0.0f, 0.0f, 1.0f, 1.0f);   // blue
        if (ok) {
            GX2SetFetchShader(&group.fetchShader);
            GX2SetVertexShader(group.vertexShader);
            GX2SetPixelShader(group.pixelShader);
            GX2RSetAttributeBuffer(&pos, 0, pos.elemSize, 0);
            GX2RSetAttributeBuffer(&col, 1, col.elemSize, 0);
            GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 3, 0, 1);
        }
        WHBGfxFinishRenderTV();
        WHBGfxBeginRenderDRC();
        WHBGfxClearColor(1.0f, 0.0f, 1.0f, 1.0f);   // magenta
        if (ok) {
            GX2SetFetchShader(&group.fetchShader);
            GX2SetVertexShader(group.vertexShader);
            GX2SetPixelShader(group.pixelShader);
            GX2RSetAttributeBuffer(&pos, 0, pos.elemSize, 0);
            GX2RSetAttributeBuffer(&col, 1, col.elemSize, 0);
            GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 3, 0, 1);
        }
        WHBGfxFinishRenderDRC();
        WHBGfxFinishRender();
        if (frame < 3 || (frame % 120u) == 0u) {
            debugLogPrintf("HELLO-ONLY: frame=%u ok=%d", frame, ok ? 1 : 0);
        }
        ++frame;
    }
    debugLogPrintf("HELLO-ONLY: loop end frame=%u", frame);
    return 0;
}

// Bisection step: run the FULL GX2Renderer::init() (compiles the 3 uniform-block
// shaders, depth buffer, uniform ring, UI quads, samplers, white texture), then
// draw the BARE hello triangle via gfx.drawHelloExactTriangle() in a plain
// WHBGfxBeginRenderTV pass — i.e. WITHOUT beginSceneTV()/setStateOpaque().
//   triangle visible  -> gfx.init() is harmless; the killer is the per-frame
//                        render state (setStateOpaque / depth clear / viewport).
//   nothing visible    -> gfx.init()'s GPU setup itself breaks later draws.
static int runHelloAfterInitDiagnostic() {
    debugLogPrintf("HELLO-AFTER-INIT: begin (full gfx.init, then BARE hello draw)");
    static const char* kDirs[] = {
        "/vol/content/shaders", "/vol/content/content/shaders",
        "content/shaders", "ports/wiiu/content/shaders",
    };
    const char* dir = nullptr;
    for (const char* d : kDirs) {
        if (fileExists(std::string(d) + "/mesh.gsh") && fileExists(std::string(d) + "/ui.gsh")) {
            dir = d;
            break;
        }
    }
    if (!dir) { debugLogPrintf("HELLO-AFTER-INIT: no shader dir found"); return -1; }

    GX2Renderer gfx;
    if (!gfx.init(dir)) {
        debugLogPrintf("HELLO-AFTER-INIT: gfx.init failed: %s", gfx.getLastInitError().c_str());
        return -1;
    }
    // v9 depth-fix validation: v8 proved the WHBGfx depth buffer is what kills
    // fragments. Now compare an OWN MEM2 depth buffer (TV) against the WHBGfx one
    // (GamePad), both with full depth bind + clear + LEQUAL test:
    //   TV  = render targets + depth(OWN) bind/clear/test   (bit 0x200 = own depth)
    //   DRC = render targets + depth(WHBGfx) bind/clear/test (the known-broken path)
    // TV triangle shows + GamePad blank -> own MEM2 depth buffer is the fix.
    // v12: v11 re-bind did not help; own depth buffers allocate fine. So it is
    // neither the clobber nor the buffer. Separate the depth-test MECHANISM from
    // the comparison/clear value: ALWAYS (passes regardless of depth) vs LEQUAL,
    // both with own depth bind+clear.
    //   TV  = own depth, bind+clear+test ALWAYS  (0x400)
    //   DRC = own depth, bind+clear+test LEQUAL
    // TV(ALWAYS) shows + DRC(LEQUAL) blank -> depth value/clear is wrong (test ok).
    // both blank -> enabling depth test+write itself breaks rendering here.
    constexpr uint32_t kDepthBits = 0x200u | 0x001u | 0x002u | 0x004u | 0x008u;
    constexpr uint32_t kTVMask  = kDepthBits | 0x400u;   // ALWAYS
    constexpr uint32_t kDRCMask = kDepthBits;            // LEQUAL
    debugLogPrintf("HELLO-AFTER-INIT: gfx.init OK; depth-compare TV(ALWAYS)=0x%03X DRC(LEQUAL)=0x%03X",
                   kTVMask, kDRCMask);

    uint32_t frame = 0;
    while (WHBProcIsRunning()) {
        WHBGfxBeginRender();
        WHBGfxBeginRenderTV();
        WHBGfxClearColor(0.0f, 0.0f, 1.0f, 1.0f);     // blue
        gfx.diagApplySceneState(kTVMask, false);      // depth test ALWAYS
        gfx.drawHelloExactTriangle();
        WHBGfxFinishRenderTV();
        WHBGfxBeginRenderDRC();
        WHBGfxClearColor(1.0f, 0.0f, 1.0f, 1.0f);     // magenta
        gfx.diagApplySceneState(kDRCMask, true);      // depth test LEQUAL
        gfx.drawHelloExactTriangle();
        WHBGfxFinishRenderDRC();
        WHBGfxFinishRender();
        if (frame == 1) {
            debugLogPrintf("HELLO-AFTER-INIT: own depth TV valid=%d size=%u | DRC valid=%d size=%u",
                           gfx.diagOwnDepthValid(false) ? 1 : 0, gfx.diagOwnDepthSize(false),
                           gfx.diagOwnDepthValid(true) ? 1 : 0, gfx.diagOwnDepthSize(true));
        }
        if (frame < 3 || (frame % 120u) == 0u) {
            debugLogPrintf("HELLO-AFTER-INIT: frame=%u", frame);
        }
        ++frame;
    }
    gfx.shutdown();
    debugLogPrintf("HELLO-AFTER-INIT: loop end frame=%u", frame);
    return 0;
}
#endif // OPENBR_HELLO_ONLY

// ─── main ────────────────────────────────────────────────
int main(int argc, char **argv) {
    // ── Init order is critical on Wii U ──────────────────────────────────────
    // WHBProcInit() → ProcUIInit() must be the very first OS call.
    // WHBLogConsoleInit() (OSScreen) is intentionally SKIPPED:
    //   OSScreenInit() allocates from the foreground heap (0xF4000000) which
    //   is only physically accessible AFTER the OS grants foreground via the
    //   first ProcUIProcessMessages() call. Calling it before that causes
    //   signal 10 (SIGBUS / data alignment fault) in Cemu and on real hardware.
    // Instead: WHBLogCafeInit() routes all WHBLogPrintf to OSReport (visible
    //   in the Cemu debug log) with zero foreground-heap dependency.
    WHBProcInit();
    WHBLogCafeInit(); // OSReport — safe before foreground acquire, no GX2 conflict
    // WUT's devoptab mounts SD at /vol/external01 before main. Capture ALL WHB
    // messages, including translated scripts/audio/scene errors, to the SD log.
    debugLogOpen();
    network_diagnostics::start();

    debugLogPrintf("Buckshot Roulette Wii U - startup");
    debugLogPrintf("Build mode: AUTO_START=%d AUTO_PLAY=%d FILE_LOG=%d",
                   OPENBR_AUTO_START, OPENBR_AUTO_PLAY, OPENBR_FILE_LOGGING);
    debugLogPrintf("Build IDs: shaders=%s content=%s",
                   OPENBR_WIIU_SHADER_BUILD_ID,
                   OPENBR_WIIU_CONTENT_BUILD_ID);
#if OPENBR_GX2_DIAG
    // Hardware bring-up isolation build v2. Coloured clears confirmed scan-out
    // works but NOTHING drawn was visible. This build draws the SAME GX2R
    // reference triangle twice per display:
    //   LEFT  triangle  = drawn in the scene pass BEFORE the 38 mesh draws
    //   RIGHT triangle  = drawn in the UI pass AFTER the mesh draws (+ corner rect)
    // v3 result: even the hello-exact triangle (top centre) produced no fragments,
    // so the cause is the binary ENVIRONMENT, not the render code. The only extra
    // library the main binary links is SDL2, and it was being initialised BEFORE
    // WHBGfxInit. v4 moves SDL_Init to AFTER gfx.init() (see below). If ANY of the
    // three triangles now render, SDL-before-GX2 was corrupting the GPU pipeline.
    debugLogPrintf("DIAG BUILD v5: EARLY render probe (bare binary) + SDL-after-GX2");
#endif

#if OPENBR_HELLO_ONLY
    // v6 result: HELLO-ONLY rendered the triangle in the main binary, so binary/
    // linkage are fine and the bug is inside GX2Renderer. v7 bisects gfx.init()
    // vs the per-frame render state: it runs the FULL gfx.init() and then draws
    // the BARE hello triangle (no beginSceneTV/setStateOpaque). See function notes.
    (void)&runHelloOnlyDiagnostic;   // kept for reference
    debugLogPrintf("DIAG BUILD v12: depth compare — TV=ALWAYS, GamePad=LEQUAL (own depth + clear both)");
    {
        const int rc = runHelloAfterInitDiagnostic();
        debugLogPrintf("HELLO-AFTER-INIT: exiting rc=%d", rc);
        debugLogClose();
        WHBProcShutdown();
        return rc;
    }
#endif

    // ── SDL2 is initialised AFTER the GX2 renderer (see below) ───────────────
    // On real Wii U, SDL2's subsystems pull in GX2Init/ProcUIInitEx. Bringing
    // SDL up before WHBGfxInit appears to leave the GPU shader pipeline in a
    // state where clears scan out but no draw produces fragments (works in Cemu,
    // black on hardware). Initialising WHBGfx/GX2 first and SDL second avoids the
    // ordering conflict while keeping full event/controller input.

    // ── GX2 hardware renderer — WHBGfx + depth buffer in MEM1 ────────────────
    // Heap-allocate large engine subsystems to keep Core 1 stack headroom ample
    // for CafeGLSL shader compilation and deep scene traversals.
    auto gfxOwner = std::make_unique<GX2Renderer>();
    GX2Renderer& gfx = *gfxOwner;
    // Resolve shader directory from multiple content roots (on-console vs Cemu)
    static const char* kShaderDirs[] = {
        "/vol/content/shaders",
        "/vol/content/content/shaders",
        "content/shaders",
        "ports/wiiu/content/shaders",
        "ports/wiiu/build/title/OpenBuckshotRoulette_WiiU/content/shaders",
    };

    const char* resolvedShaderDir = nullptr;
    for (const char* shaderDir : kShaderDirs) {
        const std::string meshShaderPath = std::string(shaderDir) + "/mesh.gsh";
        const std::string uiShaderPath = std::string(shaderDir) + "/ui.gsh";
        const bool meshExists = fileExists(meshShaderPath);
        const bool uiExists = fileExists(uiShaderPath);
        debugLogPrintf("Shader probe: dir=%s mesh=%d ui=%d",
                       shaderDir,
                       meshExists ? 1 : 0,
                       uiExists ? 1 : 0);
        if (meshExists && uiExists) {
            resolvedShaderDir = shaderDir;
            break;
        }
    }

    if (!resolvedShaderDir) {
        debugLogPrintf("GX2Renderer init failed — no shader directory contains both mesh.gsh and ui.gsh");
        debugLogClose();
        WHBProcShutdown();
        SDL_Quit();
        return -1;
    }

    debugLogPrintf("Shader dir selected: %s", resolvedShaderDir);
    if (!gfx.init(resolvedShaderDir)) {
        debugLogPrintf("GX2Renderer init failed in resolved shader dir: %s", resolvedShaderDir);
        if (!gfx.getLastInitError().empty()) {
            debugLogPrintf("GX2Renderer last error: %s", gfx.getLastInitError().c_str());
        }
        debugLogClose();
        WHBProcShutdown();
        SDL_Quit();
        return -1;
    }
    debugLogPrintf("GX2Renderer init OK");
    network_diagnostics::setGx2Active(true);

#if OPENBR_GX2_DIAG
    // ── EARLY RENDER PROBE ────────────────────────────────────────────────────
    // Draw the reference triangles in a bare frame loop for ~5s, BEFORE SDL,
    // audio, scene and texture init. This is the most minimal possible runtime
    // environment: WHBProcInit + WHBGfxInit + CafeGLSL shaders only.
    //   • triangle/rect visible here  -> rendering works in the bare binary; a
    //     later subsystem (SDL/audio/scene/textures) breaks GPU shader execution.
    //   • only the coloured clears    -> rendering is broken from the start, i.e.
    //     the renderer init or the binary/linkage itself.
    {
        debugLogPrintf("EARLY render probe: begin (~5s, bare binary, before SDL/audio/scene)");
        for (int f = 0; f < 300 && WHBProcIsRunning(); ++f) {
            gfx.beginFrame();
            gfx.beginSceneTV();
            gfx.drawHelloExactTriangle();          // top centre
            gfx.drawDiagnosticTriangle(0, -0.5f);  // left
            gfx.endSceneTV();
            gfx.beginUITV();
            gfx.drawUIFilledRect(32.0f, 32.0f, 160.0f, 160.0f, {1.0f, 0.0f, 0.35f, 1.0f});
            gfx.drawDiagnosticTriangle(1, 0.5f);   // right
            gfx.endUITV();
            gfx.beginSceneDRC();
            gfx.drawHelloExactTriangle();
            gfx.drawDiagnosticTriangle(0, -0.5f);
            gfx.endSceneDRC();
            gfx.beginUIDRC();
            gfx.drawUIFilledRect(32.0f, 32.0f, 160.0f, 160.0f, {0.0f, 1.0f, 0.45f, 1.0f});
            gfx.drawDiagnosticTriangle(1, 0.5f);
            gfx.endUIDRC();
            gfx.endFrame();
        }
        debugLogPrintf("EARLY render probe: end");
    }
#endif

    // ── SDL2: events + joystick only — NO video (GX2Renderer handles display) ──
    // Initialised AFTER WHBGfxInit/gfx.init() on purpose; see the note above.
    if (SDL_Init(SDL_INIT_EVENTS | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) < 0) {
        WHBLogPrintf("SDL_Init(events) failed: %s", SDL_GetError());
        debugLogClose();
        gfx.shutdown();
        WHBProcShutdown();
        return -1;
    }
    WHBLogPrintf("SDL_Init(events+joystick) OK");
    debugLogPrintf("SDL init AFTER GX2 (diag v4 ordering test)");

    debugLogPrintf("Shader backend: runtimeCafeGLSL=%u meshUBO=%u uiUBO=%u",
        gfx.getUsingCafeGLSLRuntimeShaders() ? 1u : 0u,
        gfx.getMeshUsesUniformBlocks() ? 1u : 0u,
        gfx.getUIUsesUniformBlocks() ? 1u : 0u);
    debugLogPrintf("Mesh uniforms: uMVP_off=%u uMod_off=%u sampler=%u fallback=%u",
        gfx.getMeshMVPOffset(),
        gfx.getMeshModOffset(),
        gfx.getMeshSamplerLoc(),
        gfx.getMeshUniformFallbackActive() ? 1u : 0u);
    debugLogPrintf("UI uniforms: uScreen_off=%u uMod_off=%u sampler=%u",
        gfx.getUIScreenOffset(),
        gfx.getUIModOffset(),
        gfx.getUISamplerLoc());
    debugLogPrintf("Shader invalidate: mesh_prog=%u ui_prog=%u mesh_fetch=%u ui_fetch=%u",
        gfx.getMeshShaderProgramInvalidated() ? 1u : 0u,
        gfx.getUIShaderProgramInvalidated() ? 1u : 0u,
        gfx.getMeshFetchShaderInvalidated() ? 1u : 0u,
        gfx.getUIFetchShaderInvalidated() ? 1u : 0u);
    debugLogPrintf("Solid UI shader: loaded=%u prog=%u fetch=%u",
        gfx.getUISolidShaderLoaded() ? 1u : 0u,
        gfx.getUISolidShaderProgramInvalidated() ? 1u : 0u,
        gfx.getUISolidFetchShaderInvalidated() ? 1u : 0u);
    debugLogPrintf("Shader files: mesh=%s (%u bytes) ui=%s (%u bytes)",
        gfx.getLoadedMeshShaderPath().c_str(),
        gfx.getLoadedMeshShaderBytes(),
        gfx.getLoadedUIShaderPath().c_str(),
        gfx.getLoadedUIShaderBytes());

    // Register texture search roots in the GX2 texture cache
    static const char* kTextureDirs[] = {
        "/vol/content/assets/textures",
        "/vol/content/content/assets/textures",
        "content/assets/textures",
        "ports/wiiu/content/assets/textures",
        "ports/wiiu/build/title/OpenBuckshotRoulette_WiiU/content/assets/textures",
        "/vol/content/assets/avatars",
        "/vol/content/content/assets/avatars",
        "content/assets/avatars",
        "ports/wiiu/content/assets/avatars",
        "ports/wiiu/build/title/OpenBuckshotRoulette_WiiU/content/assets/avatars",
        // Font atlas TGA files live in assets/fonts, not assets/textures.
        "/vol/content/assets/fonts",
        "/vol/content/content/assets/fonts",
        "content/assets/fonts",
        "ports/wiiu/content/assets/fonts",
        "ports/wiiu/build/title/OpenBuckshotRoulette_WiiU/content/assets/fonts",
    };
    for (const char* d : kTextureDirs) {
        gfx.textureCache.addSearchRoot(d);
    }

    // Mount indexed OBPK asset packs (meshes/skins/fonts/textures) so scene and
    // prefab loading avoids thousands of individual Wii U FSA open/stat syscalls.
    const std::string assetsRootDir = findFirstExistingDir({
        "/vol/content/assets",
        "/vol/content/content/assets",
        "content/assets",
        "ports/wiiu/content/assets",
        "ports/wiiu/build/title/OpenBuckshotRoulette_WiiU/content/assets",
    });
    if (!assetsRootDir.empty()) {
        content::AssetPackRegistry::instance().openFromAssetsDir(assetsRootDir);
        const auto& packs = content::AssetPackRegistry::instance();
        debugLogPrintf("[Packs] dir=%s meshes=%zu skins=%zu fonts=%zu textures=%zu",
                       assetsRootDir.c_str(),
                       packs.meshes.entryCount(), packs.skins.entryCount(),
                       packs.fonts.entryCount(), packs.textures.entryCount());
    }
    logMem2Usage("startup_after_gfx");
    debugLogCheckpoint(true);

    // ── Подсистемы ───────────────────────────────────────────
    // AXAudioEngine: hardware DSP via sndcore2.  API-compatible with AudioEngine.
    auto audioOwner = std::make_unique<AXAudioEngine>();
    AXAudioEngine& audio = *audioOwner;
    bool audioOk = audio.init();
    debugLogPrintf("AXAudioEngine init: %s", audioOk ? "OK" : "FAILED");

    extern void installGlobalScriptBridge();
    installGlobalScriptBridge();
    auto inputOwner = std::make_unique<InputManager>();
    InputManager& input = *inputOwner;
    input.init();
    g_input = &input;
    settings_bridge::bindingText = [&](const std::string& action) { return input.getBindingDisplayText(action); };

    NativeSaveFileManager saveManager;
    WiiUAccountManager::get().init();
    WiiUAccountManager::get().loadSelection(mp_runtime::profileConfigPath());
    std::string baseSaveRoot = "/vol/external01/save/openbr";
    const bool ownTitle = isInstalledOwnTitle();
    const std::initializer_list<const char*> saveCandidates = ownTitle
        ? std::initializer_list<const char*>{"/vol/save/common/openbr", "/vol/save/openbr", "/vol/external01/save/openbr", "save/openbr"}
        : std::initializer_list<const char*>{"/vol/external01/save/openbr", "/vol/external01/wiiu/apps/BuckshotRoulette/save", "save/openbr"};
    for (const char* candidate : saveCandidates) {
        if (godot_files::makeDirectories(candidate)) {
            baseSaveRoot = candidate;
            break;
        }
    }
    auto applyActiveAccountStorage = [&]() {
        const std::string userDir = WiiUAccountManager::get().saveDirForActiveAccount(baseSaveRoot);
        godot_files::makeDirectories(userDir);
        godot_files::userRoot = userDir;
#if OPENBR_AUTO_START
        saveManager.setStoragePath("/vol/content/survey-data/native.cfg");
        godot_files::makeDirectories("/vol/content/survey-data");
#else
        saveManager.setStoragePath(userDir + "/playerdata.cfg");
#endif
        GlobalVars& g = GlobalVars::get();
        resetPlayerProgress();
        g.playerName = WiiUAccountManager::get().activeSaveAccount().name;
        saveManager.loadFromDisk(g, &input);
        if (g.playerName.empty() || g.playerName == "DEALER" || g.playerName == "PLAYER") {
            g.playerName = WiiUAccountManager::get().activeSaveAccount().name;
        }
        mp_runtime::syncOfflineLobbyFromAccounts();
        debugLogPrintf("[Accounts] Active save user='%s' dir='%s'",
                       WiiUAccountManager::get().activeSaveAccount().name.c_str(),
                       userDir.c_str());
    };
    player_state_bridge::save = [&] { saveManager.saveToDisk(GlobalVars::get(), &input); };
    player_state_bridge::clear = [&] { resetPlayerProgress(); saveManager.saveToDisk(GlobalVars::get(), &input); };
    GlobalVars& globals = GlobalVars::get();
    for (const char* candidate : {"/vol/content/content", "/vol/content", "content"}) {
        if (godot_files::exists(candidate, true)) {
            godot_files::resourceRoot = candidate;
            break;
        }
    }
    applyActiveAccountStorage();
    debugLogPrintf("Storage: user://=%s", godot_files::userRoot.c_str());
    if (!localization::select(globals.language)) localization::select("EN");
    globals.language=localization::locale;
    debugLogPrintf("[Locale] active=%s entries=%u",localization::locale.c_str(),static_cast<unsigned>(localization::messages.size()));
    audio.setMasterVolume(globals.musicEnabled ? globals.volumeMusic : 0.0f);

    // NOTE: logo-music.wav is intentionally NOT played here. The launch jingle
    // belongs to the boot logo presentation, not the main menu; for a true
    // system boot sound it must be a bootSound.btsnd on an installable title
    // (see docs/PORT_COMPLETION_PLAN.md, S.2). Playing it in the menu was wrong.

    int musicMenuHandle = audio.loadMusic("content/assets/audio/music/music main_gate modded.wav");
    debugLogPrintf("Audio: musicMenu h=%d", musicMenuHandle);
    const int musicBatchFirstHandles[3] = {
        kMigrateRoundFlow ? -1 : audio.loadMusic("content/assets/audio/music/music main_techno techno.wav"),
        kMigrateRoundFlow ? -1 : audio.loadMusic("content/assets/audio/music/music main_error.wav"),
        kMigrateRoundFlow ? -1 : audio.loadMusic("content/assets/audio/music/music main_room.wav"),
    };
    debugLogPrintf("Audio: batch1 h=%d,%d,%d",
        musicBatchFirstHandles[0], musicBatchFirstHandles[1], musicBatchFirstHandles[2]);
    const int musicBatchSecondLoopHandles[3] = {
        kMigrateRoundFlow ? -1 : audio.loadMusic("content/assets/audio/music/music main second loop_techno techno.wav"),
        kMigrateRoundFlow ? -1 : audio.loadMusic("content/assets/audio/music/music main second loop_error.wav"),
        kMigrateRoundFlow ? -1 : audio.loadMusic("content/assets/audio/music/music main second loop_room.wav"),
    };
    const int ambienceRestroomHandle = audio.loadSFX("content/assets/audio/ambience_fluorescent light.wav");
    debugLogPrintf("Audio: ambience h=%d", ambienceRestroomHandle);
    int currentMusicHandle = -1;
    int ambienceRestroomChannel = -1;
    bool deathEntryTrackConsumed = false;
    struct RuntimeMusicTrackData {
        int batchIndex = 0;
        int mainHandle = -1;
        int secondLoopHandle = -1;
        float bpmIncrement = 0.0f;
        float defaultLowPassHz = 0.0f;
        std::string trackName;
    };
    std::vector<RuntimeMusicTrackData> runtimeMusicTracks;
    auto rebuildMusicTrackHandles = [&](const content::SceneLayout& layout) {
        runtimeMusicTracks.clear();
        if (kMigrateRoundFlow) return;
        runtimeMusicTracks.reserve(layout.musicTracks.size());
        for (const auto& track : layout.musicTracks) {
            RuntimeMusicTrackData runtimeTrack;
            runtimeTrack.batchIndex = track.batchIndex;
            runtimeTrack.bpmIncrement = track.bpmIncrement;
            runtimeTrack.defaultLowPassHz = track.defaultLowPassHz;
            runtimeTrack.trackName = track.trackName;
            if (!track.audioPath.empty()) {
                runtimeTrack.mainHandle = audio.loadMusic(track.audioPath);
            }
            if (!track.audioSecondLoopPath.empty()) {
                runtimeTrack.secondLoopHandle = audio.loadMusic(track.audioSecondLoopPath);
            }
            runtimeMusicTracks.push_back(std::move(runtimeTrack));
        }
    };
    auto findRuntimeMusicTrack = [&](int batchIndex) -> const RuntimeMusicTrackData* {
        for (const auto& track : runtimeMusicTracks) {
            if (track.batchIndex == batchIndex) {
                return &track;
            }
        }
        return nullptr;
    };
    auto switchMusic = [&](int handle, bool loop, int fadeMs) {
        if (!GlobalVars::get().musicEnabled || handle < 0) {
            audio.stopMusic(fadeMs);
            currentMusicHandle = -1;
            return;
        }
        if (currentMusicHandle == handle) {
            return;
        }
        audio.playMusic(handle, loop, fadeMs);
        currentMusicHandle = handle;
    };
    auto stopRestroomAmbience = [&](int fadeMs) {
        if (ambienceRestroomChannel >= 0) {
            audio.stopChannel(ambienceRestroomChannel, fadeMs);
            ambienceRestroomChannel = -1;
        }
    };
    auto loadMainTrackForCurrentBatch = [&](int fadeMs) {
        const int batchIndex = std::clamp(GlobalVars::get().currentBatchIndex, 0, 2);
        const RuntimeMusicTrackData* runtimeTrack = findRuntimeMusicTrack(batchIndex);
        int handle = runtimeTrack ? runtimeTrack->mainHandle : musicBatchFirstHandles[batchIndex];
        if (GlobalVars::get().playerEnteringFromDeath && !deathEntryTrackConsumed) {
            const int secondLoopHandle = runtimeTrack ? runtimeTrack->secondLoopHandle : musicBatchSecondLoopHandles[batchIndex];
            if (secondLoopHandle >= 0) {
                handle = secondLoopHandle;
            }
            deathEntryTrackConsumed = true;
        }
        switchMusic(handle, true, fadeMs);
    };
    switchMusic(musicMenuHandle, true, 400);

    // Wire generated-code global singletons
    g_audio = &audio;  // AXAudioEngine*

    TimerQueue timerQueue;
    g_timers = &timerQueue;
    // Coroutine runtime self-test. Verified passing on Cemu 2026-06-04 (the translated-
    // await runtime works after the -fno-exceptions / malloc frame allocator /
    // -fno-jump-tables / TimerQueue-reentrancy / free-based-destroy fixes). Kept, gated
    // off, as a one-flag diagnostic for any future coroutine regression.
    static constexpr bool kRunCoroutineSelfTest = false;
    if (kRunCoroutineSelfTest) runCoroutineSelfTest();

    AppController appController;
    appController.onQuit = [&]() { /* will set a quit flag below */ };
    g_app = &appController;

    auto uiRendOwner = std::make_unique<UIRenderer>();
    UIRenderer& uiRend = *uiRendOwner;
    // UIRenderer: font atlas + text draw via GX2 UI pass (drawUITexturedRect / drawUIFilledRect).
    // Passes the GX2Renderer and its texture cache — no SDL_Renderer needed.
    uiRend.init(&gfx, &gfx.textureCache);

    auto sceneManagerOwner = std::make_unique<SceneManager>(&gfx);
    SceneManager& sceneManager = *sceneManagerOwner;
    sceneManager.uiRenderer = &uiRend; // wire GX2-based font atlas rendering
    g_scene = &sceneManager;
    content::SceneLayout loadedLayout;
    CameraNode* runtimeCamera = nullptr;
    std::string activeLayoutName = "menu.layout";
    std::string sceneError;
    auto resolveTexPackOffset = [](const std::string& textureName) -> uint64_t {
        if (textureName.empty()) return std::numeric_limits<uint64_t>::max();
        const auto& packs = content::AssetPackRegistry::instance();
        std::string normalized = textureName;
        std::replace(normalized.begin(), normalized.end(), '\\', '/');
        const size_t slash = normalized.find_last_of('/');
        const std::string base = (slash == std::string::npos) ? normalized : normalized.substr(slash + 1);
        if (base.empty()) return std::numeric_limits<uint64_t>::max();
        const size_t dot = base.find_last_of('.');
        const std::string stem = (dot == std::string::npos) ? base : base.substr(0, dot);
        std::string ext = (dot == std::string::npos) ? std::string{} : base.substr(dot);
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext == ".r8") {
            return packs.fonts.isOpen() ? packs.fonts.offsetOf(base) : std::numeric_limits<uint64_t>::max();
        }
        if (!packs.textures.isOpen()) return std::numeric_limits<uint64_t>::max();
        const std::array<std::string, 4> candidates = {
            stem + ".gxt",
            base,
            stem + ".bmp",
            stem + ".tga",
        };
        for (const std::string& key : candidates) {
            if (!key.empty()) {
                const uint64_t off = packs.textures.offsetOf(key);
                if (off != std::numeric_limits<uint64_t>::max()) return off;
            }
        }
        return std::numeric_limits<uint64_t>::max();
    };

    auto isDeadFontSubtree = [](const Node* n) -> bool {
        for (const Node* cur = n; cur; cur = cur->parent) {
            if (cur->name == "debugging" || cur->name == "editor preview") return true;
        }
        return false;
    };
    auto mainLayoutPhaseForNode = [](const Node* n) -> uint8_t {
        const Node* top = n;
        while (top && top->parent && top->parent->parent) top = top->parent;
        if (!top) return 0u;
        const std::string& nm = top->name;
        if (nm == "restroom_CLUB" || nm == "intro parent" || nm == "Camera" ||
            nm == "WorldEnvironment" || nm == "main" || nm == "standalone managers" ||
            nm == "light parent" || nm == "bracket selection 3d_waiver") {
            return 0u;
        }
        if (nm == "backroom main parent" || nm == "backroom visual parent" ||
            nm == "backroom blockout6" || nm == "backroom upper cables1" ||
            nm == "smoking dude") {
            return 1u;
        }
        if (nm == "player vehicle parent" || nm == "player vehicle backdrop parent") {
            return 3u;
        }
        return 2u;
    };

    auto preloadSceneTextures = [&](const char* tag,
                                    std::vector<std::pair<uint8_t, std::string>>* deferredBgItems = nullptr) {
        if (!sceneManager.currentScene) {
            return;
        }

        const bool stagedMain = (deferredBgItems != nullptr && tag && std::strcmp(tag, "main.layout") == 0);
        const bool isLobbyTag = (tag && std::strcmp(tag, "mp_lobby.layout") == 0);
        const bool isMenuTag = (tag && std::strcmp(tag, "menu.layout") == 0);
        std::unordered_map<std::string, uint8_t> texMinPhase;
        std::unordered_map<std::string, std::tuple<uint8_t, std::string, int>> fontMinPhase;
        int meshRefs = 0;
        int uiRefs = 0;
        int loaded = 0;
        int missing = 0;

        auto requestTexture = [&](const std::string& textureName, bool isUi, uint8_t phase) {
            if (textureName.empty()) {
                return;
            }
            const uint8_t effPhase = stagedMain ? phase : 0u;
            auto it = texMinPhase.find(textureName);
            if (it == texMinPhase.end()) {
                texMinPhase.emplace(textureName, effPhase);
                if (isUi) ++uiRefs; else ++meshRefs;
            } else if (effPhase < it->second) {
                it->second = effPhase;
            }
        };

        auto requestFont = [&](const std::string& fontPath, int fontSize, uint8_t phase) {
            if (fontPath.empty() || fontSize <= 0) return;
            const std::string key = UIRenderer::fontPackKey(fontPath, fontSize);
            const uint8_t effPhase = stagedMain ? phase : 0u;
            auto it = fontMinPhase.find(key);
            if (it == fontMinPhase.end()) {
                fontMinPhase.emplace(key, std::make_tuple(effPhase, fontPath, fontSize));
            } else if (effPhase < std::get<0>(it->second)) {
                std::get<0>(it->second) = effPhase;
            }
        };

        std::function<void(Node*)> walk = [&](Node* node) {
            if (!node) {
                return;
            }
            const uint8_t phase = stagedMain ? mainLayoutPhaseForNode(node) : 0u;

            if (auto* meshNode = dynamic_cast<MeshNode*>(node)) {
                if (meshNode->mesh && (!isLobbyTag || meshNode->is_visible_in_tree())) {
                    const auto* material = meshNode->activeMaterial();
                    const std::string texName = material && !material->albedoTexturePath().empty()
                        ? material->albedoTexturePath()
                        : (meshNode->overrideTexturePath.empty()
                            ? meshNode->mesh->textureName : meshNode->overrideTexturePath);
                    requestTexture(texName, false, phase);
                }
            }

            if (node->ui.enabled && !node->ui.texturePath.empty()) {
                // Skip hidden Credits logos (15+ MB uncompressed BMPs) on menu load;
                // they load on demand if the user opens Credits.
                const bool skipHiddenMenuUi = isMenuTag && !node->is_visible_in_tree()
                    && node->ui.texturePath.find("ratchet") == std::string::npos;
                if (!skipHiddenMenuUi) {
                    requestTexture(node->ui.texturePath, true, phase);
                }
            }
            if ((node->ui.enabled || node->ui.typeName == "Label3D") && !isDeadFontSubtree(node)) {
                const bool emptyButton = (node->ui.typeName == "Button" && node->ui.text.empty() && node->text.empty());
                if (!emptyButton) {
                    requestFont(node->ui.fontResourcePath, node->ui.fontSize, phase);
                }
            }

            for (auto& child : node->children) {
                walk(child.get());
            }
        };

        walk(sceneManager.currentScene.get());
        // The VHS grain sampler is required on the very first lobby frame.
        // Loading it from applyLobbyEffects queues a deferred upload during drawing.
        if (tag && std::strcmp(tag, "mp_lobby.layout") == 0) {
            requestTexture("lobby-noise.bmp", true, 0u);
        }
        if (tag && std::strcmp(tag, "mp_main.layout") == 0) {
            requestTexture("mp_avatar_head_2.tga", true, 0u);
            requestTexture("mp_avatar_head_3.tga", true, 0u);
            requestTexture("mp_avatar_head_4.tga", true, 0u);
        }
        if (isMenuTag) {
            requestTexture("d0ec31301517502e.bmp", true, 0u);
            requestTexture("fbce695c6d225f67.bmp", true, 0u);
            requestTexture("misc/checkmark_active2.png", true, 0u);
            requestTexture("misc/checkmark_inactive.png", true, 0u);
        }
        // Always preload smoke particle texture in Phase 0 so it receives full hardware tiling + 9 mips
        // (avoids late-load LINEAR_ALIGNED BC3 hazard on Frame 1 of main.layout).
        if (tag && std::strcmp(tag, "main.layout") == 0) {
            requestTexture("364f98b678c386f0.gxt", false, 0u);
        }
        for (const auto& env : loadedLayout.environments)
            if (!env.skyTexture.empty() && env.skyTexture!="@source_mp_sky") requestTexture(env.skyTexture, false, 0u);
        for (const auto& mat : loadedLayout.materials)
            if (!mat.texture.empty()) requestTexture(mat.texture, false, 2u);
        for (const auto& mgr : loadedLayout.managers) {
            for (const auto& b : mgr.bindings) {
                if (b.kind == "texture" || b.kind == "texture_array") {
                    for (const auto& t : b.stringValues) requestTexture(t, false, 2u);
                }
            }
        }
        for(const auto& material:loadedLayout.materials) if(!material.texture.empty()) requestTexture(material.texture,false,2u);
        for (const auto& res : loadedLayout.resources) {
            for (const auto& b : res.props) {
                if (b.kind == "texture" || b.kind == "texture_array") {
                    for (const auto& t : b.stringValues) requestTexture(t, false, 2u);
                }
            }
        }

        std::vector<std::pair<uint64_t, std::string>> syncTexQueue;
        std::vector<std::tuple<uint8_t, uint64_t, std::string>> bgTexQueue;
        for (const auto& kv : texMinPhase) {
            const uint64_t off = resolveTexPackOffset(kv.first);
            if (kv.second == 0u || !deferredBgItems) {
                syncTexQueue.emplace_back(off, kv.first);
            } else {
                bgTexQueue.emplace_back(kv.second, off, kv.first);
            }
        }
        std::vector<std::tuple<uint64_t, std::string, int>> syncFontQueue;
        const auto& fontsPack = content::AssetPackRegistry::instance().fonts;
        for (const auto& kv : fontMinPhase) {
            const uint8_t ph = std::get<0>(kv.second);
            const std::string& fPath = std::get<1>(kv.second);
            const int fSize = std::get<2>(kv.second);
            if (ph == 0u || !deferredBgItems) {
                const uint64_t off = fontsPack.isOpen()
                    ? fontsPack.offsetOf(kv.first)
                    : std::numeric_limits<uint64_t>::max();
                syncFontQueue.emplace_back(off, fPath, fSize);
            } else {
                const std::string r8Key = UIRenderer::fontAtlasCacheKey(fPath, fSize) + ".r8";
                const uint64_t off = fontsPack.isOpen()
                    ? fontsPack.offsetOf(r8Key)
                    : std::numeric_limits<uint64_t>::max();
                bgTexQueue.emplace_back(ph, off, r8Key);
            }
        }

        std::sort(syncTexQueue.begin(), syncTexQueue.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        std::sort(syncFontQueue.begin(), syncFontQueue.end(),
                  [](const auto& a, const auto& b) { return std::get<0>(a) < std::get<0>(b); });
        std::sort(bgTexQueue.begin(), bgTexQueue.end(),
                  [](const auto& a, const auto& b) {
                      if (std::get<0>(a) != std::get<0>(b)) return std::get<0>(a) < std::get<0>(b);
                      return std::get<1>(a) < std::get<1>(b);
                  });

        gfx.textureCache.setHardwareTilingAllowed(true);
        for (const auto& item : syncTexQueue) gfx.textureCache.getOrLoad(item.second);
        for (const auto& f : syncFontQueue) {
            uiRend.preloadFont(std::get<1>(f), std::get<2>(f));
        }
        gfx.textureCache.flushHardwareTiling();
        gfx.textureCache.setHardwareTilingAllowed(false);
        // Tiled entries become valid only after their GPU copy completes.
        for (const auto& item:syncTexQueue) {
            auto* entry=gfx.textureCache.getCached(item.second);
            if(entry && entry->valid) ++loaded; else ++missing;
        }
        if (deferredBgItems) {
            for (const auto& item : bgTexQueue) {
                deferredBgItems->emplace_back(std::get<0>(item), std::get<2>(item));
            }
        }
        if (gfx.textureCache.updateStreaming()) {
            sceneManager.markStaticBatchesDirty();
        }
        debugLogPrintf("Texture preload[%s]: mesh=%d ui=%d unique=%d sync=%zu bg=%zu fonts_sync=%zu loaded=%d missing=%d",
            tag ? tag : "",
            meshRefs,
            uiRefs,
            static_cast<int>(texMinPhase.size()),
            syncTexQueue.size(),
            bgTexQueue.size(),
            syncFontQueue.size(),
            loaded,
            missing);
    };
    if (!buildSceneFromLayout(sceneManager, "menu.layout", &loadedLayout, &runtimeCamera, sceneError)) {
        debugLogPrintf("menu.layout load failed: %s", sceneError.c_str());
        activeLayoutName = "main.layout";
        if (!buildSceneFromLayout(sceneManager, "main.layout", &loadedLayout, &runtimeCamera, sceneError)) {
            debugLogPrintf("main.layout load failed, fallback scene enabled: %s", sceneError.c_str());
            activeLayoutName = "fallback";
            buildFallbackTestScene(sceneManager, &runtimeCamera);
        }
    }
    applySceneLighting(sceneManager, loadedLayout);
    // Wire camera immediately — loadRuntimeScene sets this for scene transitions,
    // but the initial scene build does not.  Without this, activeCamera == nullptr
    // and the render loop uses identity VP → all geometry clips out → black screen.
    sceneManager.activeCamera = runtimeCamera;
    if (runtimeCamera) {
        Mat4 camGT = runtimeCamera->getGlobalTransform();
        // col2 = local Z = back direction; forward = -col2
        debugLogPrintf("Camera: pos=(%.2f,%.2f,%.2f) fwd=(%.3f,%.3f,%.3f) fov=%.1f",
            camGT.m[12], camGT.m[13], camGT.m[14],
            -camGT.m[8], -camGT.m[9], -camGT.m[10],
            runtimeCamera->fov);
    }

    CameraManagerRuntime cameraManager;
    std::vector<std::string> cameraSocketNames;
    const int sfxCameraPan = audio.loadSFX("content/audio/camera pan test.wav");
    CameraShakerRuntime cameraShaker;
    ObjectShakerRuntime shotgunShaker;

    // Particle properties are resolved by Godot, including defaults absent from
    // .tscn (world coordinates, +X direction and disabled turbulence).
    auto configureParticleFromRecord = [&](const content::LayoutParticles& record, Node* emitter, ParticleSystem& system, bool* outInitialEmitting = nullptr) {
        const Variant data=JSON::parse_string(record.data);
        const auto vector3=[&](const char* field) { const auto v=data.get(field); return Vec3{v[0].asFloat(),v[1].asFloat(),v[2].asFloat()}; };
        const auto color4=[&](const char* field) { const auto v=data.get(field); return Vec4{v[0].asFloat(),v[1].asFloat(),v[2].asFloat(),v[3].asFloat()}; };
        ParticleConfig c;
        c.initialVelMin=data.get("initial_velocity_min").asFloat(); c.initialVelMax=data.get("initial_velocity_max").asFloat();
        c.emissionShape=data.get("emission_shape").asInt();
        if (data.get("emission_box_extents").array()) c.emissionBoxExtents=vector3("emission_box_extents");
        c.emissionSphereRadius=data.get("emission_sphere_radius").asFloat();
        c.direction=vector3("direction"); c.flatness=data.get("flatness").asFloat(); c.spreadDeg=data.get("spread").asFloat(); c.gravity=vector3("gravity");
        c.scaleMin=data.get("scale_min").asFloat(); c.scaleMax=data.get("scale_max").asFloat();
        c.color=color4("color"); const Vec4 albedo=color4("albedo");
        c.color.x*=albedo.x; c.color.y*=albedo.y; c.color.z*=albedo.z; c.baseAlpha=albedo.w;
        c.amount=data.get("amount").asInt(); c.lifetime=data.get("lifetime").asFloat();
        c.oneShot=data.get("one_shot").asBool(); c.localCoords=data.get("local_coords").asBool();
        c.shaded=data.get("shading_mode").asInt()!=0;
        c.turbulence=data.get("turbulence_enabled").asBool() ? data.get("turbulence_noise_strength").asFloat() : 0;
        c.quadHalf=data.get("quad_size")[0].asFloat()*.5f;
        c.texture=data.get("texture").asString();
        for (const auto& sample:data.get("scale_curve")) c.scaleSamples.push_back(sample.asFloat());
        if (outInitialEmitting) *outInitialEmitting = data.get("emitting").asBool();
        system.configure(c);
        if (emitter) system.setEmitterTransform(emitter->getGlobalTransform());
        WHBLogPrintf("[Particles] source %s amount=%d local=%d shaded=%d shape=%d oneShot=%d turbulence=%.1f",
            record.path.c_str(),c.amount,c.localCoords,c.shaded,c.emissionShape,c.oneShot?1:0,c.turbulence);
        return true;
    };
    auto configureSourceSmoke = [&](const std::string& path, ParticleSystem& system) {
        const auto record=std::find_if(loadedLayout.particles.begin(),loadedLayout.particles.end(),
            [&](const auto& entry){ return entry.path==path; });
        if (record==loadedLayout.particles.end()) { WHBLogPrintf("[Particles] missing source emitter: %s",path.c_str()); return false; }
        return configureParticleFromRecord(*record, sceneManager.getNode(path), system);
    };
    ParticleSystem cigaretteSmoke, muzzleSmoke, chamberSmoke;
    bool cigaretteSmokeConfigured=false, muzzleSmokeConfigured=false, chamberSmokeConfigured=false;
    struct AutoParticleEntry {
        std::string path;
        Node* node = nullptr;
        std::weak_ptr<int> lifetime;
        ParticleSystem sys;
        bool wasEmitting = false;
        bool oneShot = false;
        bool hadEmitted = false;
        Node* autoFreeRoot = nullptr;
        std::weak_ptr<int> autoFreeLifetime;
    };
    std::vector<std::unique_ptr<AutoParticleEntry>> autoSceneParticles;
    auto registerLayoutParticles = [&](const content::SceneLayout& layout, Node* rootNode, bool isPrefab, bool autoFreeWhenDone = false) {
        if (!rootNode) return;
        for (const auto& entry : layout.particles) {
            if (!isPrefab && (
                    entry.path == "smoking dude/particle_smoking dude" ||
                    entry.path == "tabletop parent/shotgun main parent/particle_smoke muzzle" ||
                    entry.path == "tabletop parent/shotgun main parent/particle_smoke chamber")) {
                continue;
            }
            Node* node = nullptr;
            if (isPrefab) {
                std::string rel = entry.path;
                if (rel == "__prefab") {
                    node = rootNode;
                } else if (rel.rfind("__prefab/", 0) == 0) {
                    node = rootNode->getNode(rel.substr(9));
                } else {
                    node = rootNode->getNode(rel);
                }
            } else {
                node = rootNode->getNode(entry.path);
            }
            if (!node) continue;
            auto ap = std::make_unique<AutoParticleEntry>();
            ap->path = entry.path;
            ap->node = node;
            ap->lifetime = node->lifetime;
            bool initialEmit = false;
            configureParticleFromRecord(entry, node, ap->sys, &initialEmit);
            const Variant pdata = JSON::parse_string(entry.data);
            ap->oneShot = pdata.get("one_shot").asBool();
            if (autoFreeWhenDone && ap->oneShot) {
                ap->autoFreeRoot = rootNode;
                ap->autoFreeLifetime = rootNode->lifetime;
            }
            node->emitting = initialEmit;
            AutoParticleEntry* rawAp = ap.get();
            std::weak_ptr<int> weakLife = node->lifetime;
            node->signal("restart").connect([rawAp, weakLife] {
                if (weakLife.expired() || !rawAp->node) return;
                rawAp->sys.setEmitterTransform(rawAp->node->getGlobalTransform());
                rawAp->sys.trigger();
                rawAp->wasEmitting = true;
                rawAp->hadEmitted = true;
            });
            if (initialEmit) {
                ap->sys.setEmitting(true);
                ap->sys.prewarm();
                ap->wasEmitting = true;
                ap->hadEmitted = true;
            }
            autoSceneParticles.push_back(std::move(ap));
        }
    };
    auto configureCigaretteSmoke=[&] { return configureSourceSmoke("smoking dude/particle_smoking dude",cigaretteSmoke); };
    auto configureMuzzleSmoke=[&] { return configureSourceSmoke("tabletop parent/shotgun main parent/particle_smoke muzzle",muzzleSmoke); };
    auto configureChamberSmoke=[&] { return configureSourceSmoke("tabletop parent/shotgun main parent/particle_smoke chamber",chamberSmoke); };

    // ── Blood splatter on dealer death (Phase 7) — screen-space blood layers + SFX ──────
    const int sfxBloodSplatter = audio.loadSFX("content/audio/splatter1.wav");
    struct { bool active = false; float t = 0.0f; } blood;
    int  prevDealerHP = -1;
    int  prevBatchIndex = -1;   // round/batch music change tracker

    // ── Dealer hit reaction (Phase 7) — exact DeathManager.Kill("dealer") sequence ──────
    // On every live hit (dealer HP decreases): play the "dealer fly away" knockback,
    // swap the dealer's head to the crushed/broken-jaw variant (DealerIntelligence
    // .SwapDealerMesh: render-layer toggle, once), and play the crash SFX 0.4s later.
    const int sfxDealerCrash = audio.loadSFX("dealer fly away crash.wav");
    bool dealerFaceSwapped = false;
    // The dealer head is split into per-surface SharedMeshNodes; toggle every surface.
    static const char* kDealerHeadNormal[3] = {
        "dealer model parent/dealer head rigged1/Armature/Skeleton3D/dealer head mesh",
        "dealer model parent/dealer head rigged1/Armature/Skeleton3D/dealer head mesh [2]",
        "dealer model parent/dealer head rigged1/Armature/Skeleton3D/dealer head mesh [3]",
    };
    static const char* kDealerHeadCrushed[3] = {
        "dealer model parent/dealer head rigged1/Armature/Skeleton3D/dealer head mesh/dealer head crushed",
        "dealer model parent/dealer head rigged1/Armature/Skeleton3D/dealer head mesh/dealer head crushed [2]",
        "dealer model parent/dealer head rigged1/Armature/Skeleton3D/dealer head mesh/dealer head crushed [3]",
    };
    auto swapDealerToCrushed = [&]() {
        if (dealerFaceSwapped || !sceneManager.currentScene) return;
        for (const char* p : kDealerHeadNormal) {
            if (auto* m = sceneManager.currentScene->getNodeAs<MeshNode>(p)) m->renderLayerMask = 0u;
        }
        for (const char* p : kDealerHeadCrushed) {
            if (auto* m = sceneManager.currentScene->getNodeAs<MeshNode>(p)) m->renderLayerMask = 1u;
        }
        dealerFaceSwapped = true;
        sceneManager.markStaticBatchesDirty(); // head surfaces may be baked into a static batch
    };
    GX2TextureEntry* bloodLayers[4] = {nullptr, nullptr, nullptr, nullptr};
    bool bloodLayersLoaded = false;
    auto renderBloodOverlay = [&]() {
        if (!blood.active) return;
        if (!bloodLayersLoaded) {
            bloodLayers[0] = gfx.textureCache.getOrLoad("layer0.png");
            bloodLayers[1] = gfx.textureCache.getOrLoad("layer1.png");
            bloodLayers[2] = gfx.textureCache.getOrLoad("layer2.png");
            bloodLayers[3] = gfx.textureCache.getOrLoad("layer3.png");
            bloodLayersLoaded = true;
        }
        // Layers reveal staggered (the original splatter buildup), then the whole thing fades.
        const float w = gfx.getUIScreenW(), h = gfx.getUIScreenH();
        const float fadeOut = (blood.t > 2.5f) ? std::max(0.0f, 1.0f - (blood.t - 2.5f) / 1.0f) : 1.0f;
        for (int i = 0; i < 4; ++i) {
            if (!bloodLayers[i]) continue;
            const float on = std::min(std::max((blood.t - i * 0.08f) / 0.12f, 0.0f), 1.0f);
            const float a = on * fadeOut;
            if (a > 0.001f) {
                gfx.drawUITexturedRect(0, 0, w, h, 0, 0, 1, 1, bloodLayers[i],
                                       {1.0f, 1.0f, 1.0f, a}, 0.0, /*bilinear=*/true);
            }
        }
    };
    struct {
        Vec3 basePos = {0.0f, 0.0f, 0.0f};
        Vec3 baseRot = {0.0f, 0.0f, 0.0f};
        float baseFov = 65.5f;
        float hOffset = 0.0f;
        float vOffset = 0.0f;
        bool hasBase = false;
    } cameraPoseState;

    auto applyComposedCameraPose = [&]() {
        if (!runtimeCamera || !cameraPoseState.hasBase) return;
        const Vec3 finalPos = applyCameraOffsets(
            cameraPoseState.basePos,
            cameraPoseState.baseRot,
            cameraPoseState.hOffset,
            cameraPoseState.vOffset
        );
        applyCameraPose(*runtimeCamera, finalPos, cameraPoseState.baseRot, cameraPoseState.baseFov);
    };

    auto configureCameraFromActiveLayout = [&]() {
        cameraSocketNames.clear();
        cameraManager.dur = loadedLayout.camera.lerpDuration;
        cameraManager.isPlayingSound = loadedLayout.camera.panSoundEnabled;

        std::vector<CameraSocketData> sockets;
        sockets.reserve(loadedLayout.cameraSockets.size());
        for (const auto& socket : loadedLayout.cameraSockets) {
            CameraSocketData data;
            data.socketName = socket.socketName;
            data.pos = socket.pos;
            data.rot = socket.rotDegrees;
            data.fov = socket.fovDegrees;
            sockets.push_back(data);
            cameraSocketNames.push_back(data.socketName);
        }
        cameraManager.setSockets(sockets);
        cameraManager.onApplyCamera = [&](const Vec3& pos, const Vec3& rotDeg, float fovDeg) {
            cameraPoseState.basePos = pos;
            cameraPoseState.baseRot = rotDeg;
            cameraPoseState.baseFov = fovDeg;
            cameraPoseState.hasBase = true;
            applyComposedCameraPose();
        };
        cameraManager.onPanSound = [&audio, sfxCameraPan](float /*pitch*/) {
            // REQUIRES: AudioEngine pitch control for exact CameraManager.gd pitch_scale parity.
            if (sfxCameraPan >= 0) {
                audio.playSFX(sfxCameraPan, 0.9f);
            }
        };

        cameraShaker.intensity = loadedLayout.shakers.cameraIntensity;
        cameraShaker.duration = loadedLayout.shakers.cameraDuration;
        cameraShaker.getHOffset = [&]() { return cameraPoseState.hOffset; };
        cameraShaker.getVOffset = [&]() { return cameraPoseState.vOffset; };
        cameraShaker.setOffsets = [&](float h, float v) {
            cameraPoseState.hOffset = h;
            cameraPoseState.vOffset = v;
            applyComposedCameraPose();
        };
        cameraShaker.ready();

        if (!runtimeCamera) return;
        if (!cameraSocketNames.empty()) {
            if (cameraManager.hasSocket("main lobby")) {
                cameraManager.applySocketPose("main lobby");
            } else if (!cameraManager.applySocketPose("home")) {
                cameraManager.applySocketPose(cameraSocketNames.front());
            }
        }
    };

    auto bindShotgunShakerTarget = [&]() {
        shotgunShaker.delay = loadedLayout.shakers.shotgunDelay;
        shotgunShaker.offset_1 = loadedLayout.shakers.shotgunOffset1;
        shotgunShaker.offset_2 = loadedLayout.shakers.shotgunOffset2;
        shotgunShaker.getPosition = nullptr;
        shotgunShaker.setPosition = nullptr;
        if (!sceneManager.currentScene) return;

        static const std::vector<std::string> kShotgunNodeCandidates = {
            "shotgun main parent",
            "shotgun parent new",
            "shotgun shells export1",
        };
        Node* shakerTarget = nullptr;
        for (const auto& candidate : kShotgunNodeCandidates) {
            shakerTarget = sceneManager.currentScene->findChild(candidate);
            if (shakerTarget) break;
        }
        if (shakerTarget) {
            shotgunShaker.getPosition = [shakerTarget]() { return shakerTarget->getLocalPosition(); };
            shotgunShaker.setPosition = [shakerTarget](const Vec3& p) { shakerTarget->setLocalPosition(p); };
        }
    };

    configureCameraFromActiveLayout();
    bindShotgunShakerTarget();

    GameState game;
    game.init(audio);
    game.onPlayerTurnBegin = [&]() {
        if (cameraManager.hasSocket("home")) {
            cameraManager.BeginLerp("home");
        }
    };
    game.onDealerTurnBegin = [&]() {
        if (cameraManager.hasSocket("enemy")) {
            cameraManager.BeginLerp("enemy");
        }
    };

    GameHUD hud;
    hud.init(&uiRend, &audio, &game);
    const auto renderTranslatedCursor = [&](Vec2 position, bool perScreen = false, int screenIdx = -1) {
        if (!perScreen && Input.mouse_mode != Input.MOUSE_MODE_VISIBLE && Input.mouse_mode != Input.MOUSE_MODE_CONFINED) return;
        const CompressedTexture2D* cursorTex = Input.custom_cursor ? &(*Input.custom_cursor) : nullptr;
        Vec2 hotspot = Input.cursor_hotspot;
        if (perScreen && screenIdx >= 0 && screenIdx < 2) {
            if (GlobalSteam.screen_cursor[screenIdx]) {
                cursorTex = GlobalSteam.screen_cursor[screenIdx];
                hotspot = GlobalSteam.screen_cursor_hotspot[screenIdx];
            } else if (auto* props = mp_runtime::localPlayerProps(screenIdx)) {
                if (props->cursor && props->cursor->cursor_point) {
                    cursorTex = props->cursor->cursor_point;
                    hotspot = {12.0f, 0.0f};
                }
            }
        }
        if (cursorTex) {
            auto* texture = gfx.textureCache.getOrLoad(cursorTex->sourcePath);
            if (texture && texture->valid) {
                constexpr float scale = 1280.f / 960.f;
                gfx.drawUITexturedRect(position.x - hotspot.x * scale,
                    position.y - hotspot.y * scale,
                    texture->texture.surface.width * scale, texture->texture.surface.height * scale,
                    0,0,1,1,texture,{1,1,1,1},0,false);
                return;
            }
        }
        hud.setCursorPos(position); hud.renderCursorPublic();
    };
    const auto renderMenuCursor = [&](Vec2 position, bool hovering) {
        const char* texKey = hovering ? "fbce695c6d225f67.bmp" : "d0ec31301517502e.bmp";
        if (auto* texture = gfx.textureCache.getOrLoad(texKey)) {
            if (texture->valid) {
                constexpr float scale = 1280.f / 960.f;
                gfx.drawUITexturedRect(position.x - 12.0f * scale, position.y,
                    texture->texture.surface.width * scale, texture->texture.surface.height * scale,
                    0,0,1,1,texture,{1,1,1,1},0,false);
                return;
            }
        }
        hud.setCursorPos(position); hud.renderCursorPublic();
    };

    TextShakerRuntime textShaker;
    textShaker.delay = loadedLayout.shakers.textDelay;
    textShaker.offset1 = loadedLayout.shakers.textOffset1;
    textShaker.offset2 = loadedLayout.shakers.textOffset2;
    textShaker.getPosition = [&]() { return hud.dialogue.rootPos; };
    textShaker.setPosition = [&](const Vec2& p) { hud.dialogue.rootPos = p; };
    textShaker.ready();

    AutoplayRuntime autoplayRuntime;
    g_autoplay = &autoplayRuntime;
    autoplayRuntime.onGradeProperty = [&](const std::string& property, float value) {
        if (property == "env_brightness") gfx.setEnvBrightness(value);
        else if (property == "env_contrast") gfx.setEnvContrast(value);
        else if (property == "vignette_brightness") gfx.setVignetteBrightness(value);
    };   // expose to translated AnimationPlayer refs
    content::AutoplaySet loadedAutoplay;
    std::unordered_map<std::string, int> autoplayAudioHandles;
    struct RepeatingAnimationLoop {
        bool active = false;
        float delay = 0.4f;
        float timer = 0.0f;
        std::string playerPath;
        std::string animationName;

        void stop() {
            active = false;
            timer = 0.0f;
        }

        void start(AutoplayRuntime& runtime, std::string player, std::string animation, float nextDelay) {
            playerPath = std::move(player);
            animationName = std::move(animation);
            delay = nextDelay;
            timer = delay;
            active = true;
            runtime.playAnimation(playerPath, animationName, true);
        }

        void update(AutoplayRuntime& runtime, float dt) {
            if (!active || playerPath.empty() || animationName.empty() || delay <= 0.0f) {
                return;
            }
            timer -= dt;
            while (timer <= 0.0f) {
                runtime.playAnimation(playerPath, animationName, true);
                timer += delay;
            }
        }
    } bpmLightLoop;

    // ── UI слои ──────────────────────────────────────────────
    MenuManager menu;
    menu.init(&uiRend, &audio, &saveManager, &autoplayRuntime, &input);
    menu.loadSFX(audio);
    settings_bridge::language = [&](const std::string& language) { menu.requestLanguage(language); };
    settings_bridge::rebind = [&](Node* parent) { menu.requestRebind(parent); };

    autoplayRuntime.onAudioCall = [&](const std::string& targetPath, const std::string& streamPath, float startOffset, float endOffset) {
        (void)targetPath;


        if (streamPath.empty()) {
            return;
        }

        const std::string resolvedPath = resolveAnimationAudioPath(streamPath);
        if (resolvedPath.empty()) {
            WHBLogPrintf("Autoplay audio unresolved: %s", streamPath.c_str());
            return;
        }

        int handle = -1;
        auto it = autoplayAudioHandles.find(resolvedPath);
        if (it != autoplayAudioHandles.end()) {
            handle = it->second;
        } else {
            handle = audio.loadSFX(resolvedPath);
            autoplayAudioHandles[resolvedPath] = handle;
        }

        if (handle >= 0) {
            audio.playSFX(handle, 1.0f, 0.0f, 1.0f, 0, startOffset, endOffset);
        }
    };

    auto autoplayNameFromLayout = [&](const std::string& layoutName) -> std::string {
        if (layoutName.size() < 7) return {};
        if (layoutName == "fallback") return {};
        if (layoutName.rfind(".layout") == layoutName.size() - 7) {
            return layoutName.substr(0, layoutName.size() - 7) + ".autoplay";
        }
        return {};
    };

    auto bindAutoplayForLayout = [&](const std::string& layoutName) {
        autoplayRuntime.clear();
        loadedAutoplay = content::AutoplaySet();
        if (!sceneManager.currentScene) {
            return;
        }
        const std::string autoplayName = autoplayNameFromLayout(layoutName);
        if (autoplayName.empty()) {
            return;
        }

        const std::string autoplayPath = resolveAutoplayPath(autoplayName);
        if (autoplayPath.empty()) {
            WHBLogPrintf("Autoplay file not found for %s", layoutName.c_str());
            return;
        }

        auto apSet = std::make_shared<content::AutoplaySet>();
        std::string err;
        if (!content::loadAutoplaySetFromFile(autoplayPath, *apSet, err)) {
            WHBLogPrintf("Autoplay load failed (%s): %s", autoplayPath.c_str(), err.c_str());
            return;
        }

        if (layoutName == "menu.layout") {
            // Retime the two shell waterfall Bone loops to a centered 1-segment period
            // (-1.258055 -> -3.774165 over 1.658335 s, preserving exact authored speed)
            // so segment1 enters offscreen above and segment3 exits offscreen below
            // with zero visible pop-in at the top of the screen on loop wrap.
            for (auto& anim : apSet->animations) {
                if ((anim.playerPath == "shell waterfall2/AnimationPlayer" ||
                     anim.playerPath == "shell waterfall4/AnimationPlayer") &&
                    anim.animationName == "main action") {
                    anim.length = 1.658335f;
                    anim.loop = true;
                    for (auto& track : anim.tracks) {
                        if (track.property == "position" && track.values.size() >= 6 && track.times.size() >= 2) {
                            track.times = {0.0f, 1.658335f};
                            track.values = {0.0f, -1.258055f, 0.0f, 0.0f, -3.774165f, 0.0f};
                        }
                    }
                }
            }
        } else if (layoutName == "main.layout") {
            // Without shadow maps, the shadow-casting club lights (OmniLight3D_ClubTop,
            // light main door2_CLUB LS, club light underside_CLUB US) reach through the
            // backroom walls to illuminate the hidden dealer parked at X=60.26 during the
            // 0.16s window between kicking open the backroom door (t=3.45s) and
            // Blockout.HideClub() (t=3.61s). Hide "dealer model parent" while parked at
            // X=60.26 (matching "hide hands") and reveal it on "dealer return to table".
            auto makeDealerVisTrack = [](std::vector<float> times, std::vector<float> vals, float clipLen) {
                content::AutoplayTrack t;
                t.type = "value";
                t.targetPath = "dealer model parent";
                t.property = "visible";
                t.valueWidth = 1;
                t.interpMode = 1;
                t.updateMode = 1;
                t.times = std::move(times);
                t.values = std::move(vals);
                t.transitions.assign(t.times.size(), 1.0f);
                t.loopWrap = false;
                t.clipLength = clipLen;
                content::finalizeTrackMeta(t);
                return t;
            };
            for (auto& anim : apSet->animations) {
                if (anim.playerPath != "dealer model parent/animator_dealer parent") continue;
                if (anim.animationName == "hide dealer") {
                    anim.tracks.push_back(makeDealerVisTrack({0.0f}, {0.0f}, anim.length));
                } else if (anim.animationName == "dealer return to table" || anim.animationName == "RESET") {
                    anim.tracks.push_back(makeDealerVisTrack({0.0f}, {1.0f}, anim.length));
                } else if (anim.animationName == "dealer fly away") {
                    anim.tracks.push_back(makeDealerVisTrack({0.0f, anim.length}, {1.0f, 0.0f}, anim.length));
                }
            }
        }

        autoplayRuntime.legacyResetBaseline = layoutName == "menu.layout";
        const int animCount = static_cast<int>(apSet->animations.size());
        autoplayRuntime.bind(sceneManager.currentScene.get(), std::move(apSet));
        WHBLogPrintf(
            "Autoplay bound: %s (animations=%d)",
            autoplayName.c_str(),
            animCount
        );
    };

    // Bind the initial menu scene's autoplay (vinyl rotate loop, text flickers,
    // etc.). The menu is built at startup BEFORE this lambda exists and is not
    // routed through loadRuntimeScene(), so its autoplay was never bound — that
    // is why the options vinyl never spun. Bind it now that the menu is current.
    if (activeLayoutName == "menu.layout" && sceneManager.currentScene) {
        bindAutoplayForLayout("menu.layout");
    }

    static constexpr const char* kIntroAnimatorPathDefault = "intro parent/animator_intro";
    static constexpr const char* kIntroUiRootPathDefault = "Camera/dialogue UI/bracket ui/intro restroom";
    static constexpr const char* kIntroBathroomButtonPathDefault = "Camera/dialogue UI/bracket ui/intro restroom/m button_bathroom door";
    static constexpr const char* kIntroBackroomButtonPathDefault = "Camera/dialogue UI/bracket ui/intro restroom/m button_backroom door";
    static constexpr const char* kIntroViewblockerParentPathDefault = "Camera/dialogue UI/viewblocker parent";
    static constexpr const char* kIntroViewblockerRectPathDefault = "Camera/dialogue UI/viewblocker parent/viewblcoker";
    static constexpr const char* kIntroHintAnimatorPathDefault = "Camera/dialogue UI/interact with mouse/anim_interact with";
    static constexpr const char* kMainRestroomRootPath = "restroom_CLUB";
    static constexpr const char* kSmokingDudeAnimatorPath = "smoking dude/AnimationPlayer";
    static constexpr const char* kClubBpmAnimatorPath = "backroom main parent/club light underside_CLUB US/animator_light hit";
    std::string introAnimatorPath = kIntroAnimatorPathDefault;
    std::string introUiRootPath = kIntroUiRootPathDefault;
    std::string introBathroomButtonPath = kIntroBathroomButtonPathDefault;
    std::string introBackroomButtonPath = kIntroBackroomButtonPathDefault;
    std::string introBathroomButton3dPath;
    std::string introBackroomButton3dPath;
    std::string introViewblockerParentPath = kIntroViewblockerParentPathDefault;
    std::string introViewblockerRectPath = kIntroViewblockerRectPathDefault;
    std::string introHintAnimatorPath = kIntroHintAnimatorPathDefault;

    std::unordered_map<std::string, std::shared_ptr<Mesh>> prefabMeshes;
    std::unordered_map<std::string, std::shared_ptr<content::SceneLayout>> prefabLayouts;
    std::unordered_map<std::string, std::shared_ptr<content::AutoplaySet>> prefabAutoplaySets;
    std::unordered_map<std::string, std::shared_ptr<content::SkinData>> prefabSkins;
    auto preloadPrefabAssets = [&](const std::string& targetLayout,
                                   std::vector<std::pair<uint8_t, std::string>>* deferredBgItems = nullptr,
                                   uint8_t bgPhase = 2u) {
        const OSTime started = OSGetTime();
        std::vector<const char*> aliases;
        if (targetLayout == "main.layout") {
            aliases = {
                "prefab_shell", "prefab_item_handsaw", "prefab_item_magnifying_glass",
                "prefab_item_beer_can", "prefab_item_cigarettes", "prefab_item_handcuffs",
                "prefab_item_expired_medicine", "prefab_item_burner_phone",
                "prefab_item_adrenaline", "prefab_item_inverter",
            };
        } else if (targetLayout == "mp_main.layout") {
            aliases = {
                "prefab_user_instance_main_1",
                "prefab_single_shell_instance",
                "prefab_blood_instance",
                "prefab_smoke_instance",
                "prefab_machine_item_remover",
                "prefab_main_hand_instance_scene",
                "prefab_mp_item_adrenaline",
                "prefab_mp_item_beer",
                "prefab_mp_item_burner_phone",
                "prefab_mp_item_cigarettes",
                "prefab_mp_item_expired_medicine",
                "prefab_mp_item_handcuffs",
                "prefab_mp_item_handsaw",
                "prefab_mp_item_indicator_remote",
                "prefab_mp_item_inverter",
                "prefab_mp_item_jammer",
                "prefab_mp_item_magnifying_glass",
            };
        } else {
            return;
        }

        std::unordered_set<std::string> requestedMeshes;
        std::vector<std::pair<uint64_t, std::string>> meshQueue;
        std::unordered_set<std::string> requestedSkins;
        std::vector<std::pair<uint64_t, std::string>> skinQueue;
        std::unordered_set<std::string> requestedTex;
        std::vector<std::pair<uint64_t, std::string>> texQueue;
        std::unordered_set<std::string> requestedFonts;
        std::vector<std::tuple<uint64_t, std::string, int>> fontQueue;

        const auto& packs = content::AssetPackRegistry::instance();
        auto enqueueTex = [&](const std::string& tex) {
            if (!tex.empty() && requestedTex.insert(tex).second) {
                texQueue.emplace_back(resolveTexPackOffset(tex), tex);
            }
        };
        auto enqueueFont = [&](const std::string& path, int size) {
            if (path.empty()) return;
            const std::string key = UIRenderer::fontPackKey(path, size);
            if (requestedFonts.insert(key).second) {
                const uint64_t off = packs.fonts.isOpen()
                    ? packs.fonts.offsetOf(key)
                    : std::numeric_limits<uint64_t>::max();
                fontQueue.emplace_back(off, path, size);
            }
        };

        for (const char* alias : aliases) {
            auto& cached = prefabLayouts[alias];
            if (!cached) {
                auto parsed = std::make_shared<content::SceneLayout>();
                std::string error;
                if (!content::loadSceneLayoutFromFile(resolveLayoutPath(std::string(alias) + ".layout"), *parsed, error)) {
                    WHBLogPrintf("[Prefab] preload %s: %s", alias, error.c_str());
                    prefabLayouts.erase(alias);
                    continue;
                }
                cached = std::move(parsed);
            }
            if (prefabAutoplaySets.find(alias) == prefabAutoplaySets.end()) {
                const std::string apPath = resolveLayoutPath(std::string(alias) + ".autoplay");
                auto apSet = std::make_shared<content::AutoplaySet>();
                if (!apPath.empty()) {
                    std::string apErr;
                    content::loadAutoplaySetFromFile(apPath, *apSet, apErr);
                }
                prefabAutoplaySets.emplace(alias, std::move(apSet));
            }
            for (const auto& instance : cached->instances) {
                if (!instance.meshFile.empty()) {
                    auto itMesh = prefabMeshes.find(instance.meshFile);
                    if (itMesh != prefabMeshes.end() && itMesh->second) {
                        if (!itMesh->second->textureName.empty()) enqueueTex(itMesh->second->textureName);
                    } else if (requestedMeshes.insert(instance.meshFile).second) {
                        const uint64_t off = packs.meshes.isOpen()
                            ? packs.meshes.offsetOf(content::AssetPack::basenameOf(instance.meshFile))
                            : std::numeric_limits<uint64_t>::max();
                        meshQueue.emplace_back(off, instance.meshFile);
                    }
                }
                if (!instance.overrideTexture.empty()) enqueueTex(instance.overrideTexture);
            }
            for (const auto& skin : cached->skins) {
                if (!skin.file.empty() && prefabSkins.find(skin.file) == prefabSkins.end() &&
                    requestedSkins.insert(skin.file).second) {
                    const uint64_t off = packs.skins.isOpen()
                        ? packs.skins.offsetOf(content::AssetPack::basenameOf(skin.file))
                        : std::numeric_limits<uint64_t>::max();
                    skinQueue.emplace_back(off, skin.file);
                }
            }
            for (const auto& mat : cached->materials) {
                if (!mat.texture.empty()) enqueueTex(mat.texture);
            }
            for (const auto& pt : cached->particles) {
                const Variant pdata = JSON::parse_string(pt.data);
                const std::string ptex = pdata.get("texture").asString();
                if (!ptex.empty()) enqueueTex(ptex);
            }
            for (const auto& ui : cached->uiNodes) {
                if (!ui.texturePath.empty()) enqueueTex(ui.texturePath);
                const bool deadPath = ui.path.find("debugging") != std::string::npos ||
                                      ui.path.find("editor preview") != std::string::npos;
                const bool emptyButton = (ui.type == "Button" && ui.text.empty());
                if (!deadPath && !emptyButton) {
                    enqueueFont(ui.fontResourcePath, ui.fontSize);
                }
            }
            for (const auto& n3d : cached->nodes) {
                if (n3d.type == "Label3D") {
                    const bool deadPath = n3d.path.find("debugging") != std::string::npos ||
                                          n3d.path.find("editor preview") != std::string::npos;
                    if (!deadPath) enqueueFont(n3d.fontResourcePath, n3d.fontSize);
                }
            }
            for (const auto& mgr : cached->managers) {
                for (const auto& b : mgr.bindings) {
                    if (b.kind == "texture" || b.kind == "texture_array") {
                        for (const auto& t : b.stringValues) enqueueTex(t);
                    }
                }
            }
            for (const auto& res : cached->resources) {
                for (const auto& b : res.props) {
                    if (b.kind == "texture" || b.kind == "texture_array") {
                        for (const auto& t : b.stringValues) enqueueTex(t);
                    }
                }
            }
        }

        std::sort(meshQueue.begin(), meshQueue.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& item : meshQueue) {
            std::unique_ptr<Mesh> loaded;
            std::string error;
            if (content::loadMeshFromFile(resolveMeshPath(item.second), loaded, error) && loaded) {
                if (!loaded->textureName.empty()) enqueueTex(loaded->textureName);
                prefabMeshes[item.second] = std::shared_ptr<Mesh>(std::move(loaded));
            } else {
                WHBLogPrintf("[Prefab] mesh preload: %s", error.c_str());
            }
        }

        std::sort(skinQueue.begin(), skinQueue.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& item : skinQueue) {
            auto loadedSkin = std::make_shared<content::SkinData>();
            std::string skinErr;
            if (content::loadSkinFromFile("/vol/content/assets/skins/" + item.second, *loadedSkin, skinErr)) {
                prefabSkins[item.second] = std::move(loadedSkin);
            } else {
                WHBLogPrintf("[Prefab] skin preload %s: %s", item.second.c_str(), skinErr.c_str());
            }
        }

        std::sort(texQueue.begin(), texQueue.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        std::sort(fontQueue.begin(), fontQueue.end(),
                  [](const auto& a, const auto& b) { return std::get<0>(a) < std::get<0>(b); });

        if (deferredBgItems) {
            for (const auto& item : texQueue) {
                if (!gfx.textureCache.getCached(item.second)) {
                    deferredBgItems->emplace_back(bgPhase, item.second);
                }
            }
            // Preload prefab font atlases synchronously during scene load so
            // newly spawned MP/SP UI labels never stall mid-gameplay (e.g.
            // 734 ms fake_receipt .r8 spike on frame 1664 of mp_main.layout).
            for (const auto& f : fontQueue) {
                uiRend.preloadFont(std::get<1>(f), std::get<2>(f));
            }
        } else {
            gfx.textureCache.setHardwareTilingAllowed(true);
            for (const auto& item : texQueue) {
                gfx.textureCache.getOrLoad(item.second);
            }
            for (const auto& f : fontQueue) {
                uiRend.preloadFont(std::get<1>(f), std::get<2>(f));
            }
            gfx.textureCache.flushHardwareTiling();
            gfx.textureCache.setHardwareTilingAllowed(false);
        }
        debugLogPrintf("[Load] prefabs[%s] templates=%u meshes=%u skins=%u tex=%u deferred=%d total=%.1f ms",
            targetLayout.c_str(),
            unsigned(prefabLayouts.size()),
            unsigned(prefabMeshes.size()),
            unsigned(prefabSkins.size()),
            unsigned(requestedTex.size()),
            deferredBgItems ? 1 : 0,
            double(OSTicksToMicroseconds(OSGetTime() - started)) / 1000.0);
    };
    prefab_runtime::instantiate = [&](const std::string& source) -> Node* {
        std::string path = source;
        if (path.rfind("res://", 0) == 0) path.erase(0, 6);
        static const std::vector<std::string> supported = {
            "instances/shell.tscn", "instances/item_handsaw.tscn", "instances/item_magnifying glass.tscn",
            "instances/item_beer can.tscn", "instances/item_cigarettes.tscn", "instances/item_handcuffs.tscn",
            "instances/item_expired medicine.tscn", "instances/item_burner phone.tscn",
            "instances/item_adrenaline.tscn", "instances/item_inverter.tscn",
            "multiplayer/instances/user_instance_main_1.tscn",
            "multiplayer/instances/single_shell_instance.tscn",
            "multiplayer/instances/blood_instance.tscn",
            "multiplayer/instances/smoke_instance.tscn",
            "multiplayer/instances/lobby_result.tscn",
            "multiplayer/instances/custom_item_variable_properties.tscn",
            "multiplayer/instances/custom_sequence_properties.tscn",
            "multiplayer/instances/machine_item remover.tscn",
            "multiplayer/instances/main hand instances/main_hand_instance_scene.tscn",
            "multiplayer/instances/item instances/mp_item_adrenaline.tscn",
            "multiplayer/instances/item instances/mp_item_beer.tscn",
            "multiplayer/instances/item instances/mp_item_burner phone.tscn",
            "multiplayer/instances/item instances/mp_item_cigarettes.tscn",
            "multiplayer/instances/item instances/mp_item_expired medicine.tscn",
            "multiplayer/instances/item instances/mp_item_handcuffs.tscn",
            "multiplayer/instances/item instances/mp_item_handsaw.tscn",
            "multiplayer/instances/item instances/mp_item_indicator remote.tscn",
            "multiplayer/instances/item instances/mp_item_inverter.tscn",
            "multiplayer/instances/item instances/mp_item_jammer.tscn",
            "multiplayer/instances/item instances/mp_item_magnifying glass.tscn",
        };
        if (std::find(supported.begin(), supported.end(), path) == supported.end()) {
            WHBLogPrintf("[Prefab] unsupported source: %s", path.c_str()); return nullptr;
        }
        const size_t slash = path.find_last_of('/');
        std::string alias = "prefab_" + path.substr(slash + 1, path.size() - slash - 6);
        for (char& c : alias) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) c = '_';
        SceneManager temporary(nullptr);
        CameraNode* ignoredCamera = nullptr;
        std::string error;
        auto foundLayout=prefabLayouts.find(alias);
        if (foundLayout==prefabLayouts.end()) {
            auto parsed=std::make_shared<content::SceneLayout>();
            if (!content::loadSceneLayoutFromFile(resolveLayoutPath(alias+".layout"),*parsed,error)) {
                WHBLogPrintf("[Prefab] %s: %s",path.c_str(),error.c_str()); return nullptr;
            }
            foundLayout=prefabLayouts.emplace(alias,std::move(parsed)).first;
        }
        const auto& layout=*foundLayout->second;
        if (!buildSceneFromLayout(temporary, alias + ".layout", nullptr, &ignoredCamera, error, &prefabMeshes, &layout, &prefabSkins)) {
            WHBLogPrintf("[Prefab] %s: %s", path.c_str(), error.c_str()); return nullptr;
        }
#if OPENBR_AUTO_PLAY
        if(!auditSurfaceStorage(temporary.currentScene.get()))WHBLogPrintf("[Node storage] stage=prefab scene build %s",alias.c_str());
#endif
        // Ultra-fast path for lightweight particle-only prefabs (MP muzzle smoke, blood splatter):
        // skip ManagerRuntime construction, picking collider append, and auto-free after one-shot ends.
        if (layout.instances.empty() && layout.managers.empty() && layout.colliders.empty() &&
            layout.lights.empty() && !layout.particles.empty()) {
            auto& children = temporary.currentScene->children;
            auto found = std::find_if(children.begin(), children.end(), [](const auto& node) { return node->name == "__prefab"; });
            if (found == children.end()) return nullptr;
            Node* result = found->release();
            children.erase(found);
            result->parent = nullptr;
            result->name = layout.prefabName;
            result->markPropertyTracked();
            for (auto& ch : result->children) ch->markPropertyTracked();
            registerLayoutParticles(layout, result, true, /*autoFreeWhenDone=*/true);
            return result;
        }
        auto scope = std::make_shared<ManagerRuntime>();
        // Attach a private AutoplayRuntime for prefabs with animations (cached per alias
        // so spawning multiple players/items only parses each .autoplay file once).
        auto apIt = prefabAutoplaySets.find(alias);
        if (apIt == prefabAutoplaySets.end()) {
            auto apSet = std::make_shared<content::AutoplaySet>();
            std::string autoplayErr;
            const std::string apPath = resolveLayoutPath(alias + ".autoplay");
            if (!apPath.empty()) {
                content::loadAutoplaySetFromFile(apPath, *apSet, autoplayErr);
            }
            apIt = prefabAutoplaySets.emplace(alias, std::move(apSet)).first;
        }
        if (apIt->second && !apIt->second->animations.empty()) {
            scope->prefabAutoplay = std::make_unique<AutoplayRuntime>();
            scope->prefabAutoplay->onAudioCall = autoplayRuntime.onAudioCall;
            scope->prefabAutoplay->onMethodCall = [weakScopePtr = std::weak_ptr<ManagerRuntime>(scope)](
                    const std::string& targetPath, const std::string& methodName, const std::string&) {
                if (auto sc = weakScopePtr.lock()) sc->call(targetPath, methodName);
            };
        }
        scope->build(layout, temporary.currentScene.get(), g_managerRuntime.sharedPlayerData, &g_managerRuntime);
#if OPENBR_AUTO_PLAY
        if(!auditSurfaceStorage(temporary.currentScene.get()))WHBLogPrintf("[Node storage] stage=prefab scripts bound %s",alias.c_str());
#endif
        scope->ownedLayout = foundLayout->second;
        scope->layoutRef = scope->ownedLayout.get();
        scope->attached = false;
        auto& children = temporary.currentScene->children;
        auto found = std::find_if(children.begin(), children.end(), [](const auto& node) { return node->name == "__prefab"; });
        if (found == children.end()) return nullptr;
        Node* result = found->release();
        children.erase(found);
        result->parent = nullptr;
        scope->sceneRoot = result;
        scope->prefabLifetime = result->lifetime;
        if (scope->prefabAutoplay) {
            scope->prefabAutoplay->bind(result, apIt->second);
            scope->prefabAutoplay->markAnimatedNodesDynamic();
        }
        std::weak_ptr<ManagerRuntime> weakScope = scope;
        result->onAttached = [weakScope, result] {
            auto scope = weakScope.lock();
            if (!scope) return;
            scope->attached = true;
            // Shape transforms were exported relative to the synthetic container.
            // Resolve them against the detached root before applying world placement.
            scope->ready();
#if OPENBR_AUTO_PLAY
            if(!auditSurfaceStorage(result))WHBLogPrintf("[Node storage] stage=prefab ready %s",result->name.c_str());
#endif
        };
        // Bind physics while the wrapper is still available; bodyLocal remains
        // invariant when the prefab is parented, moved or rotated later.
        auto wrapper = std::make_unique<Node>();
        result->parent = wrapper.get();
        wrapper->children.emplace_back(result);
        g_scenePicking.append(*scope->ownedLayout, wrapper.get());
        wrapper->children.front().release();
        wrapper->children.clear();
        result->parent = nullptr;
        result->name = scope->ownedLayout->prefabName;
        if (!scope->ownedLayout->particles.empty()) {
            registerLayoutParticles(*scope->ownedLayout, result, true);
        }
        if (!scope->ownedLayout->lights.empty()) {
            ++g_prefabLightGeneration;
        }
        g_managerRuntime.prefabs.push_back(std::move(scope));
        return result;
    };

    unsigned sceneLoadGeneration=0;
    auto loadRuntimeScene = [&](const std::string& layoutName) -> bool {
        const OSTime loadStarted = OSGetTime();
        // Scene teardown must not free buffers still referenced by queued draws.
        if(!gfx.retireSceneResources()) {debugLogCheckpoint(true);return false;}
        const OSTime tParseStart = OSGetTime();
        content::SceneLayout validation;
        std::string validationError;
        const std::string layoutPath = resolveLayoutPath(layoutName);
        if (layoutPath.empty() || !content::loadSceneLayoutFromFile(layoutPath, validation, validationError)) {
            WHBLogPrintf("Scene request rejected (%s): %s", layoutName.c_str(), validationError.c_str());
            return false;
        }
        const OSTime tParseEnd = OSGetTime();
        // Endless death does not save a revival state in the source. A freshly
        // loaded main scene gets fresh PlayerData, then loads its canonical save.
        const bool reloadingEndless=layoutName=="main.layout" && activeLayoutName=="main.layout" && OpenBRGlobal.round_manager && OpenBRGlobal.round_manager->endless;
        if (reloadingEndless) resetPlayerProgress();
        else if (g_managerRuntime.sharedPlayerData) copyPlayerDataToGlobals(g_managerRuntime.sharedPlayerData);
        OpenBRGlobal.round_manager = nullptr;
        OpenBRGlobal.main = nullptr;
        OpenBRGlobal.ending_manager = nullptr;
        GlobalSteam.local_player_props[0] = nullptr;
        GlobalSteam.local_player_props[1] = nullptr;
        timerQueue.clear();
        autoplayRuntime.clear();
        // The old tree owns the swapped-in translated managers — drop the
        // runtime's references BEFORE buildSceneFromLayout destroys it.
#if OPENBR_AUTO_PLAY
        {
            std::unordered_set<Node*> owners;
            std::function<void(Node*)> tree=[&](Node* n) {
                if(!n)return;
                if(!owners.insert(n).second) {WHBLogPrintf("[Node storage] duplicate owner name=%s class=%s",n->name.c_str(),n->scriptClass ? n->scriptClass : "Node");return;}
                for(auto& c:n->children)tree(c.get());
            };
            tree(sceneManager.currentScene.get());
            std::function<void(ManagerRuntime&)> scopes=[&](ManagerRuntime& rt) {
                for(auto& n:rt.displacedAnchors)tree(n.get());
                for(auto& n:rt.resourceObjects)tree(n.get());
                for(auto& n:rt.detachedScripts)tree(n.get());
                for(auto& s:rt.prefabs)scopes(*s);
            };
            scopes(g_managerRuntime);
        }
#endif
        if (kEnableManagerRuntime) {
            g_managerRuntime.reset();
            g_scenePicking.clear();
        }
        // Reclaim old scene MEM2 allocations (textures, audio, font atlases,
        // GPU buffers, and prefabs) BEFORE building the new scene so multi-scene
        // transitions (menu -> mp_lobby -> mp_main) never hit Wii U MEM2 OOM.
        const bool switchingDifferentScene = (layoutName != activeLayoutName);
        const bool preserveSharedMP = switchingDifferentScene &&
            ((activeLayoutName == "mp_lobby.layout" && layoutName == "mp_main.layout") ||
             (activeLayoutName == "mp_main.layout"  && layoutName == "mp_lobby.layout"));
        gfx.textureCache.cancelBackgroundPreload();
        sceneManager.releaseGPUResourcesForSceneSwitch();
        sceneManager.currentScene.reset();
        g_sceneLightingCache.invalidate();
        bloodLayersLoaded = false;
        for (auto*& bl : bloodLayers) bl = nullptr;
        audio.releaseSceneBuffers();
        autoplayAudioHandles.clear();
        currentMusicHandle = -1;
        ambienceRestroomChannel = -1;
        if (switchingDifferentScene && !preserveSharedMP) {
            prefabMeshes.clear();
            prefabLayouts.clear();
            prefabAutoplaySets.clear();
            prefabSkins.clear();
            uiRend.releaseSceneAtlases();
            gfx.textureCache.releaseSceneTextures();
        } else if (preserveSharedMP) {
            // Keep meshes/textures/fonts shared between mp_lobby and mp_main (66 shared textures = 97 MB!).
            std::unordered_set<std::string> keepMeshes;
            keepMeshes.reserve(validation.instances.size());
            for (const auto& inst : validation.instances) {
                if (!inst.meshFile.empty()) keepMeshes.insert(inst.meshFile);
            }
            for (auto it = prefabMeshes.begin(); it != prefabMeshes.end();) {
                if (keepMeshes.count(it->first) == 0u) it = prefabMeshes.erase(it);
                else ++it;
            }
            prefabLayouts.clear();
            prefabAutoplaySets.clear();
            prefabSkins.clear();
        }
        logMem2Usage("scene_after_teardown");

        CameraNode* nextCamera = nullptr;
        std::string err;
        std::string loadedLayoutName = layoutName;
        const OSTime tBuildStart = OSGetTime();
        if (!buildSceneFromLayout(sceneManager, layoutName, nullptr, &nextCamera, err, &prefabMeshes, &validation, &prefabSkins)) {
            WHBLogPrintf("Failed to load %s: %s", layoutName.c_str(), err.c_str());
            return false;
        }
        const OSTime tBuildEnd = OSGetTime();
        if (preserveSharedMP && sceneManager.currentScene) {
            std::unordered_set<std::string> keepTexKeys;
            std::unordered_set<std::string> keepFontAtlasKeys;
            std::function<void(Node*)> collectKeep = [&](Node* node) {
                if (!node) return;
                if (auto* mn = dynamic_cast<MeshNode*>(node)) {
                    if (mn->mesh) {
                        const std::string tn = mn->overrideTexturePath.empty() ? mn->mesh->textureName : mn->overrideTexturePath;
                        if (!tn.empty()) keepTexKeys.insert(tn);
                    }
                }
                if (node->ui.enabled && !node->ui.texturePath.empty()) keepTexKeys.insert(node->ui.texturePath);
                if ((node->ui.enabled || node->ui.typeName == "Label3D") && !node->ui.fontResourcePath.empty() && node->ui.fontSize > 0) {
                    const std::string fk = UIRenderer::fontAtlasCacheKey(node->ui.fontResourcePath, node->ui.fontSize);
                    keepFontAtlasKeys.insert(fk);
                    keepTexKeys.insert(fk + ".r8");
                }
                for (auto& ch : node->children) collectKeep(ch.get());
            };
            collectKeep(sceneManager.currentScene.get());
            keepTexKeys.insert("lobby-noise.bmp");
            for (const auto& env : validation.environments) if (!env.skyTexture.empty()) keepTexKeys.insert(env.skyTexture);
            for (const auto& mat : validation.materials) if (!mat.texture.empty()) keepTexKeys.insert(mat.texture);
            for (const auto& mgr : validation.managers)
                for (const auto& b : mgr.bindings)
                    if (b.kind == "texture" || b.kind == "texture_array")
                        for (const auto& t : b.stringValues) keepTexKeys.insert(t);
            for (const auto& res : validation.resources)
                for (const auto& b : res.props)
                    if (b.kind == "texture" || b.kind == "texture_array")
                        for (const auto& t : b.stringValues) keepTexKeys.insert(t);
            uiRend.releaseSceneAtlasesExcept(keepFontAtlasKeys);
            gfx.textureCache.releaseSceneTexturesExcept(keepTexKeys);
        }

        if (kMigrateRoundFlow) {
            muzzleSmoke.clear(); muzzleSmokeConfigured = false;
            chamberSmoke.clear(); chamberSmokeConfigured = false;
            cigaretteSmoke.clear(); cigaretteSmokeConfigured = false;
            if (Node* node = sceneManager.currentScene->getNode("tabletop parent/shotgun main parent/particle_smoke muzzle"))
                node->signal("restart").connect([&] {
                    if (!muzzleSmokeConfigured) { configureMuzzleSmoke(); muzzleSmokeConfigured = true; }
                    if (Node* emitter=sceneManager.getNode("tabletop parent/shotgun main parent/particle_smoke muzzle")) muzzleSmoke.setEmitterTransform(emitter->getGlobalTransform());
                    muzzleSmoke.trigger();
                });
            if (Node* node = sceneManager.currentScene->getNode("tabletop parent/shotgun main parent/particle_smoke chamber"))
                node->signal("restart").connect([&] {
                    if (!chamberSmokeConfigured) { configureChamberSmoke(); chamberSmokeConfigured = true; }
                    if (Node* emitter=sceneManager.getNode("tabletop parent/shotgun main parent/particle_smoke chamber")) chamberSmoke.setEmitterTransform(emitter->getGlobalTransform());
                    chamberSmoke.trigger();
                });
        }
        activeLayoutName = loadedLayoutName;
        OpenBRGlobal.pointer_controls=true;
        sceneManager.scriptTextEnabled = activeLayoutName != "menu.layout";
        loadedLayout = std::move(validation);
        runtimeCamera = nextCamera;
        sceneManager.activeCamera = runtimeCamera;
        applySceneLighting(sceneManager, loadedLayout);
        autoSceneParticles.clear();
        registerLayoutParticles(loadedLayout, sceneManager.currentScene.get(), false);
        rebuildMusicTrackHandles(loadedLayout);
        if (const content::LayoutManager* introManager = findLayoutManagerByScript(loadedLayout, "scripts/IntroManager.gd")) {
            introAnimatorPath = resolveManagerNodeBinding(introManager, "animator_camera", kIntroAnimatorPathDefault);
            introBathroomButtonPath = resolveManagerNodeBinding(introManager, "btn_bathroomdoor", kIntroBathroomButtonPathDefault);
            introBackroomButtonPath = resolveManagerNodeBinding(introManager, "btn_backroom", kIntroBackroomButtonPathDefault);
            introViewblockerRectPath = resolveManagerNodeBinding(introManager, "viewblocker", kIntroViewblockerRectPathDefault);
            introHintAnimatorPath = resolveManagerNodeBinding(introManager, "animator_hint", kIntroHintAnimatorPathDefault);
            introUiRootPath = pathParent(introBathroomButtonPath);
            introViewblockerParentPath = pathParent(introViewblockerRectPath);
            if (introUiRootPath.empty()) {
                introUiRootPath = kIntroUiRootPathDefault;
            }
            if (introViewblockerParentPath.empty()) {
                introViewblockerParentPath = kIntroViewblockerParentPathDefault;
            }
        } else {
            introAnimatorPath = kIntroAnimatorPathDefault;
            introUiRootPath = kIntroUiRootPathDefault;
            introBathroomButtonPath = kIntroBathroomButtonPathDefault;
            introBackroomButtonPath = kIntroBackroomButtonPathDefault;
            introViewblockerParentPath = kIntroViewblockerParentPathDefault;
            introViewblockerRectPath = kIntroViewblockerRectPathDefault;
            introHintAnimatorPath = kIntroHintAnimatorPathDefault;
        }
        introBathroomButton3dPath.clear();
        introBackroomButton3dPath.clear();
        if (const content::LayoutManager* bathroomButtonManager =
                findLayoutManagerByPath(loadedLayout, introBathroomButtonPath + "/m class_bathroom door")) {
            introBathroomButton3dPath = resolveManagerNodeBinding(bathroomButtonManager, "ui_3D", "");
        }
        if (const content::LayoutManager* backroomButtonManager =
                findLayoutManagerByPath(loadedLayout, introBackroomButtonPath + "/m class_bathroom door")) {
            introBackroomButton3dPath = resolveManagerNodeBinding(backroomButtonManager, "ui_3D", "");
        }
        WHBLogPrintf(
            "Runtime scene loaded: %s (instances=%d sockets=%d musicTracks=%d)",
            activeLayoutName.c_str(),
            static_cast<int>(loadedLayout.instances.size()),
            static_cast<int>(loadedLayout.cameraSockets.size()),
            static_cast<int>(loadedLayout.musicTracks.size())
        );

        cameraPoseState.hOffset = 0.0f;
        cameraPoseState.vOffset = 0.0f;
        cameraPoseState.hasBase = false;

        configureCameraFromActiveLayout();
        bindShotgunShakerTarget();
        if (sceneManager.currentScene && (!kMigrateRoundFlow || activeLayoutName == "menu.layout")) {
            applyPipelineManagerInitialState(loadedLayout, *sceneManager.currentScene, sceneManager, timerQueue);
        }
        // Phase 3 (guarded): bring up the translated-manager runtime BEFORE anything
        // caches Node* into this tree (autoplay bindings, menu.bindScene) — build()
        // REPLACES the manager placeholder nodes with the manager objects, so any
        // pointer cached earlier would dangle. Disabled by default — flip
        // kEnableManagerRuntime per migrated system + Cemu-test.
        // kValidateManagerConstruction is the step-0 HW check: construct + bind only.
        const OSTime tMgrStart = OSGetTime();
        if (activeLayoutName != "menu.layout"
                && (kEnableManagerRuntime || kValidateManagerConstruction)
                && sceneManager.currentScene
                && g_managerRuntime.instances.empty()) {   // build once (not on scene re-entry)
            WHBLogPrintf("[Mgr] === build start (%s) ===", activeLayoutName.c_str());
            g_managerRuntime.build(loadedLayout, sceneManager.currentScene.get());
        }
        const OSTime tAutoplayStart = OSGetTime();
        bindAutoplayForLayout(activeLayoutName);
        const OSTime tReadyStart = OSGetTime();
        // _ready can play/measure animations. Bind the actual library first.
        if (kEnableManagerRuntime && activeLayoutName != "menu.layout") g_managerRuntime.ready();
        const OSTime tReadyEnd = OSGetTime();
        menu.bindScene(sceneManager.currentScene.get(), activeLayoutName == "menu.layout");

        if (activeLayoutName == "main.layout" && !kMigrateRoundFlow) {
            static const std::vector<std::string> kMainReadyHiddenPaths = {
                "signature machine2/signature machine main parent",
                "tabletop parent/main tabletop/health counter/health counter ui parent/health UI_dealer side",
                "tabletop parent/main tabletop/health counter/health counter ui parent/health UI_player side",
                "light parent/LightsAndroid",
                "restroom_CLUB/bathroom wall main_crt hole/crt main parent/crt screen main/crt main icons/crt icon_top leaderboard",
                "restroom_CLUB/bathroom wall main_crt hole/crt main parent/crt screen main/crt main icons/crt icon_global overview",
                "restroom_CLUB/bathroom wall main_crt hole/crt main parent/crt screen main/crt main icons/crt icon_friends",
                "player vehicle parent/vehicle/car door1/MeshInstance3D_EndingFinish",
                "backroom main parent/Cube_120_CLUB/MeshInstance3D_Bridge",
                "Camera/post processing/ColorRect_VeryLowPerfShader",
                "Camera/blood splatter plane",
                "OmniLight3D_Extra",
                // NOTE: "restroom_CLUB/bathroom wall main_crt hole" itself is NOT
                // hidden — that node holds 36 meshes (the whole sink wall: CRT,
                // faucets, broken mirror) which MUST be visible during the bathroom
                // intro (you look at this wall, the CRT shows boot text).
                // BUT the MatchFixing monitor (a sub-node holding the custom-match
                // editor) must NOT be present at the start: in the original it only
                // appears AFTER the first victory (revealed through a broken window).
                // The editor itself is deferred (future 1:1 pass), so hide the whole
                // MeshInstance3D_MatchFixing subtree (mesh + StaticBody3D interaction
                // + MatchFixing/Control UI) at load. Re-show it post-win when the
                // match-fixing feature is implemented (see docs/TRANSLATION_PLAN.md).
                "restroom_CLUB/bathroom wall main_crt hole/MeshInstance3D_MatchFixing",
                "Camera/dialogue UI/Control_ReturnToTitle",
            };
            for (const auto& path : kMainReadyHiddenPaths) {
                if (Node* node = sceneManager.currentScene ? sceneManager.currentScene->getNode(path) : nullptr) {
                    node->setVisible(false);
                    if (path == "Camera/blood splatter plane") {
                        node->setModulateAlpha(0.0f);
                    }
                }
            }
            if (Node* vb = sceneManager.currentScene
                    ? sceneManager.currentScene->getNode(introViewblockerRectPath)
                    : nullptr) {
                vb->ui.color = {0.0f, 0.0f, 0.0f, 0.0f};
                WHBLogPrintf("main.layout: viewblocker cleared to transparent");
            }
            // (translated-manager runtime build moved ABOVE bindAutoplayForLayout —
            // the tree swap must precede any Node* caching.)
            if (const content::LayoutManager* endingManager = findLayoutManagerByScript(loadedLayout, "scripts/EndingManager.gd")) {
                for (const auto& path : resolveManagerNodeArrayBinding(endingManager, "blockout")) {
                    if (Node* node = sceneManager.currentScene ? sceneManager.currentScene->getNode(path) : nullptr) {
                        node->setVisible(false);
                    }
                }
            } else {
                static const std::vector<std::string> kEndingBlockoutFallback = {
                    "player vehicle backdrop parent",
                    "player vehicle parent",
                };
                for (const auto& path : kEndingBlockoutFallback) {
                    if (Node* node = sceneManager.currentScene ? sceneManager.currentScene->getNode(path) : nullptr) {
                        node->setVisible(false);
                    }
                }
            }
            autoplayRuntime.playAnimation("smoking dude/AnimationPlayer", "idle smoking", false);
            deathEntryTrackConsumed = false;
        } else {
            bpmLightLoop.stop();
            stopRestroomAmbience(0);
        }

        textShaker.delay = loadedLayout.shakers.textDelay;
        textShaker.offset1 = loadedLayout.shakers.textOffset1;
        textShaker.offset2 = loadedLayout.shakers.textOffset2;
        const OSTime tTexStart = OSGetTime();
        std::vector<std::pair<uint8_t, std::string>> bgPreloadItems;
        // Preload main.layout synchronously in one batched GPU tile pass during the black
        // loading screen so SP never stalls for 5s with per-frame GX2DrawDone() tile flushes
        // or a 346 ms post-preload static batch rebuild. Keep staged preload for mp_main.
        const bool useBgStaged = (activeLayoutName == "mp_main.layout");
        preloadSceneTextures(activeLayoutName.c_str(), useBgStaged ? &bgPreloadItems : nullptr);
        const OSTime tPrefStart = OSGetTime();
        if (activeLayoutName == "main.layout" || activeLayoutName == "mp_main.layout") {
            const uint8_t prefPhase = (activeLayoutName == "main.layout") ? 2u : 1u;
            preloadPrefabAssets(activeLayoutName, useBgStaged ? &bgPreloadItems : nullptr, prefPhase);
        }
        if (!bgPreloadItems.empty()) {
            gfx.textureCache.startBackgroundPreload(bgPreloadItems);
        }
        // Queue scene & prefab speaker, music track, resource & bound audio streams for
        // non-blocking Core 2 preload (short SFX into RAM, long WAVs >= 512 KB indexed as
        // streams) so first shot / door kick / round music never stalls Core 1 on SD/MLC I/O.
        {
            std::vector<std::string> audioPaths;
            auto enqueueAudio = [&](const std::string& p) {
                if (!p.empty()) audioPaths.push_back(p);
            };
            auto enqueueLayoutAudio = [&](const content::SceneLayout& lay) {
                for (const auto& sp : lay.speakers) enqueueAudio(sp.streamPath);
                for (const auto& mt : lay.musicTracks) {
                    enqueueAudio(mt.audioPath);
                    enqueueAudio(mt.audioSecondLoopPath);
                }
                for (const auto& res : lay.resources) {
                    for (const auto& prop : res.props) {
                        if (prop.kind == "audio" || prop.kind == "audio_array") {
                            for (const auto& s : prop.stringValues) enqueueAudio(s);
                        }
                    }
                }
                for (const auto& mgr : lay.managers) {
                    for (const auto& b : mgr.bindings) {
                        if (b.kind == "audio" || b.kind == "audio_array") {
                            for (const auto& s : b.stringValues) enqueueAudio(s);
                        }
                    }
                }
            };
            enqueueLayoutAudio(loadedLayout);
            for (const auto& kv : prefabLayouts) {
                if (kv.second) enqueueLayoutAudio(*kv.second);
            }
            if (!audioPaths.empty()) {
                audio.queueBackgroundPreload(audioPaths);
            }
        }
        const OSTime tBatchStart = OSGetTime();
        sceneManager.captureStaticSceneState();
        autoplayRuntime.markAnimatedNodesDynamic();
        // Pre-mark BlinkerBranch targets (112 material-blinking LEDs in main.layout) and
        // BoneAttachment3D nodes (cigarette, defib paddles following animated skeletons)
        // dynamic so they never trigger mid-gameplay static batch rebuilds at SP start.
        if (sceneManager.currentScene) {
            for (const auto& mgr : loadedLayout.managers) {
                if (mgr.scriptPath.find("BlinkerBranch.gd") != std::string::npos) {
                    const std::string parentPath = dirnameOf(mgr.path);
                    if (!parentPath.empty()) {
                        if (Node* n = sceneManager.currentScene->getNode(parentPath)) {
                            n->markRuntimeDynamic();
                        }
                    }
                }
            }
            for (const auto& ba : loadedLayout.boneAttachments) {
                if (!ba.path.empty()) {
                    if (Node* n = sceneManager.currentScene->getNode(ba.path)) {
                        n->markRuntimeDynamic();
                    }
                }
            }
        }
        // Pre-mark script-driven moving props dynamic so they never trigger a mid-match
        // static batch rebuild (~14 ms stall on match start).
        if (layoutName == "mp_main.layout" && sceneManager.currentScene) {
            if (Node* n = sceneManager.currentScene->getNode("interior environment main1/interior environment parent/device voltmeter/arrow subparent/voltmeter arrow parent")) {
                n->markRuntimeDynamic();
            }
            if (Node* n = sceneManager.currentScene->getNode("interior environment main1/interior environment parent/device audio")) {
                n->markRuntimeDynamic();
            }
            if (Node* n = sceneManager.currentScene->getNode("interior environment main1/interior environment parent/device combinator")) {
                n->markRuntimeDynamic();
            }
            if (Node* n = sceneManager.currentScene->getNode("tabletop blockout/tabletop main parent_001/tabletop main padding2/tabletop item remover port covers parent")) {
                n->markRuntimeDynamic();
            }
            if (Node* n = sceneManager.currentScene->getNode("main centerpiece pivot parent/shotgun main parent")) {
                n->markRuntimeDynamic();
            }
        }
        sceneManager.prepareStaticBatches();
        Node::setPropertyLookupTracking(true);
        const OSTime tLoadEnd = OSGetTime();
#if OPENBR_AUTO_START
        if(reloadingEndless) WHBLogPrintf("[Ending check] endless loss reloaded main %s",
            OpenBRGlobal.round_manager && !OpenBRGlobal.round_manager->endless && playerDataBatchIndex(g_managerRuntime.sharedPlayerData)==0 ? "PASS" : "FAIL");
#endif
        ++sceneLoadGeneration;
        auto toMs = [](OSTime dt) { return double(OSTicksToMicroseconds(dt)) / 1000.0; };
        debugLogPrintf("[Load] %s total=%.1f ms (parse=%.1f build=%.1f mgr=%.1f ap=%.1f ready=%.1f tex=%.1f pref=%.1f batch=%.1f)",
            layoutName.c_str(), toMs(tLoadEnd - loadStarted),
            toMs(tParseEnd - tParseStart), toMs(tBuildEnd - tBuildStart),
            toMs(tAutoplayStart - tMgrStart), toMs(tReadyStart - tAutoplayStart),
            toMs(tReadyEnd - tReadyStart), toMs(tPrefStart - tTexStart),
            toMs(tBatchStart - tPrefStart), toMs(tLoadEnd - tBatchStart));
        logMem2Usage("scene_after_load");
        debugLogCheckpoint(true);
        return true;
    };

    Node::setPropertyLookupTracking(true);
    bindAutoplayForLayout(activeLayoutName);
    menu.bindScene(sceneManager.currentScene.get(), activeLayoutName == "menu.layout");
    preloadSceneTextures(activeLayoutName.c_str());
    sceneManager.captureStaticSceneState();
    autoplayRuntime.markAnimatedNodesDynamic();
    debugLogPrintf("Scene ready: layout=%s instances=%d",
        activeLayoutName.c_str(),
        static_cast<int>(loadedLayout.instances.size()));

    game.shotgun.onPlayerPickUpShotgun = [&]() {
        shotgunShaker.StartShaking();
    };
    game.shotgun.onShotFired = [&](bool isLive, bool /*toSelf*/) {
        if (cameraManager.hasSocket("enemy")) {
            cameraManager.BeginLerp("enemy");
        }
        if (isLive) {
            cameraShaker.Shake();
        }
        // Muzzle + chamber smoke bursts (gameplay -> particle effect link).
        if (!muzzleSmokeConfigured)  { configureMuzzleSmoke();  muzzleSmokeConfigured = true; }
        if (!chamberSmokeConfigured) { configureChamberSmoke(); chamberSmokeConfigured = true; }
        if (sceneManager.currentScene) {
            if (Node* mz = sceneManager.currentScene->getNode(
                    "tabletop parent/shotgun main parent/particle_smoke muzzle")) {
                muzzleSmoke.setEmitterTransform(mz->getGlobalTransform());
                muzzleSmoke.trigger();
            }
            if (Node* ch = sceneManager.currentScene->getNode(
                    "tabletop parent/shotgun main parent/particle_smoke chamber")) {
                chamberSmoke.setEmitterTransform(ch->getGlobalTransform());
                chamberSmoke.trigger();
            }
        }
    };
    game.shotgun.onShotFinalized = [&](bool playerGoesAgain) {
        shotgunShaker.StopShaking();
        if (playerGoesAgain && cameraManager.hasSocket("home")) {
            cameraManager.BeginLerp("home");
        }
    };

    ResultScreen resultScreen;
    resultScreen.init(&uiRend, &audio);
    resultScreen.loadSFX(audio);

    // ── Фаза приложения ──────────────────────────────────────
    AppPhase phase = AppPhase::MENU;
    bool requestExit = false;
    UiInputRouter originalUiInput;
    std::string requestedScene;
    bool requestedStartIntro = false;
    appController.onQuit = [&] {
        // The desktop HeavenManager quits the process. On the console the
        // ending's Exit returns to our menu; only menu Quit exits to Wii U Menu.
        if (activeLayoutName == "heaven.layout") {
            requestedScene = "menu.layout";
            requestedStartIntro = false;
            debugLogPrintf("Ending Exit: heaven.layout -> menu.layout");
        } else {
            requestExit = true;
        }
    };
    appController.onSceneChange = [&](const std::string& source) {
        const std::string target = singlePlayerLayout(source, activeLayoutName);
        if (target.empty()) { WHBLogPrintf("Unsupported single-player scene: %s", source.c_str()); return; }
        requestedScene = target;
        requestedStartIntro = target == "main.layout";
    };
    Sequence introFlowSequence;

    enum class IntroPrompt {
        NONE,
        BATHROOM_DOOR,
        BACKROOM_DOOR,
    };

    IntroPrompt introPrompt = IntroPrompt::NONE;
    bool introControllerActive = globals.usingController;
    bool introPointerHovering = false;

    auto getSceneNode = [&](const std::string& path) -> Node* {
        return sceneManager.currentScene ? sceneManager.currentScene->getNode(path) : nullptr;
    };

    auto isUiNodeVisible = [&](Node* node) -> bool {
        if (!node || !node->visible) {
            return false;
        }
        for (Node* current = node->parent; current; current = current->parent) {
            if (!current->visible) {
                return false;
            }
        }
        return true;
    };

    auto setSceneNodeVisible = [&](const std::string& path, bool visible) {
        if (Node* node = getSceneNode(path)) {
            node->setVisible(visible);
        }
    };

    auto refreshIntroPrompt3d = [&]() {
        const bool showBathroom = introPrompt == IntroPrompt::BATHROOM_DOOR &&
            (introControllerActive || introPointerHovering);
        const bool showBackroom = introPrompt == IntroPrompt::BACKROOM_DOOR &&
            (introControllerActive || introPointerHovering);
        setSceneNodeVisible(introBathroomButton3dPath, showBathroom);
        setSceneNodeVisible(introBackroomButton3dPath, showBackroom);
    };

    auto applyMainSceneReadyVisibility = [&]() {
        static const std::vector<std::string> kMainReadyHiddenPaths = {
            "signature machine2/signature machine main parent",
            "tabletop parent/main tabletop/health counter/health counter ui parent/health UI_dealer side",
            "tabletop parent/main tabletop/health counter/health counter ui parent/health UI_player side",
            "light parent/LightsAndroid",
            "restroom_CLUB/bathroom wall main_crt hole/crt main parent/crt screen main/crt main icons/crt icon_top leaderboard",
            "restroom_CLUB/bathroom wall main_crt hole/crt main parent/crt screen main/crt main icons/crt icon_global overview",
            "restroom_CLUB/bathroom wall main_crt hole/crt main parent/crt screen main/crt main icons/crt icon_friends",
            "player vehicle parent/vehicle/car door1/MeshInstance3D_EndingFinish",
            "backroom main parent/Cube_120_CLUB/MeshInstance3D_Bridge",
            "Camera/post processing/ColorRect_VeryLowPerfShader",
            "Camera/blood splatter plane",
            "OmniLight3D_Extra",
            "restroom_CLUB/bathroom wall main_crt hole",
            "Camera/dialogue UI/Control_ReturnToTitle",
        };
        for (const auto& path : kMainReadyHiddenPaths) {
            setSceneNodeVisible(path, false);
        }
    };

    auto hideClubBlockout = [&]() {
        static const std::vector<std::string> kClubNodes = {
            "backroom main parent/Cube_120_CLUB",
            "backroom main parent/OmniLight3D_ClubTop",
            "backroom main parent/light main door2_CLUB LS",
            "backroom main parent/club light underside_CLUB US",
            "restroom_CLUB",
        };
        for (const auto& path : kClubNodes) {
            setSceneNodeVisible(path, false);
        }
    };

    auto introButtonContainsPoint = [&](const std::string& path, const Vec2& point) -> bool {
        Node* node = getSceneNode(path);
        if (!isUiNodeVisible(node)) {
            return false;
        }
        const UiWorldRect worldRect = uiWorldRect(node);
        const float left = std::min(worldRect.left, worldRect.right);
        const float right = std::max(worldRect.left, worldRect.right);
        const float top = std::min(worldRect.top, worldRect.bottom);
        const float bottom = std::max(worldRect.top, worldRect.bottom);
        if (right - left <= 0.0f || bottom - top <= 0.0f) {
            return false;
        }
        return point.x >= left && point.x <= right && point.y >= top && point.y <= bottom;
    };

    auto currentIntroButtonPath = [&]() -> const char* {
        switch (introPrompt) {
            case IntroPrompt::BATHROOM_DOOR: return introBathroomButtonPath.c_str();
            case IntroPrompt::BACKROOM_DOOR: return introBackroomButtonPath.c_str();
            case IntroPrompt::NONE: break;
        }
        return "";
    };

    auto applyIntroPrompt = [&](IntroPrompt prompt) {
        introPrompt = prompt;
        introPointerHovering = false;
        const bool hasPrompt = (prompt != IntroPrompt::NONE);
        setSceneNodeVisible(introUiRootPath, hasPrompt);
        setSceneNodeVisible(introBathroomButtonPath, prompt == IntroPrompt::BATHROOM_DOOR);
        setSceneNodeVisible(introBackroomButtonPath, prompt == IntroPrompt::BACKROOM_DOOR);
        refreshIntroPrompt3d();
        // Decisive trace for the "player can't progress after the bathroom door"
        // report: this logs EVERY prompt transition (incl. the 5s-delayed BACKROOM
        // one). If debug.txt shows "prompt -> 2" the backroom door IS being offered.
        debugLogPrintf("[Intro] prompt -> %d (uiRoot=%d ctrl=%d)",
            static_cast<int>(prompt), hasPrompt ? 1 : 0,
            GlobalVars::get().usingController ? 1 : 0);
    };

    bool settingsSavePending = false;
    float settingsSaveDelay = 0.0f;
    std::string lastLoggedMenuLocale = localization::locale;
    menu.onSettingsChanged = [&]() {
        if (localization::locale != lastLoggedMenuLocale) {
            lastLoggedMenuLocale = localization::locale;
            debugLogPrintf("[Locale] menu=%s START=%s",localization::locale.c_str(),localization::translate("START").c_str());
        }
        // Apply audio immediately, but debounce SD/MLC config writes so rapid
        // volume +/- clicks do not spam back-to-back FAT32 commits.
        settingsSavePending = true;
        settingsSaveDelay = 0.8f;
        if (!GlobalVars::get().musicEnabled) {
            audio.stopMusic(200);
            currentMusicHandle = -1;
            return;
        }
        if (phase == AppPhase::MENU || phase == AppPhase::HEAVEN || phase == AppPhase::DEATH) {
            switchMusic(musicMenuHandle, true, 200);
        } else {
            loadMainTrackForCurrentBatch(200);
        }
    };

    auto playIntroAnimation = [&](const std::string& animationName, bool restart) {
        autoplayRuntime.playAnimation(introAnimatorPath, animationName, restart);
    };

    auto stopIntroAnimations = [&]() {
        autoplayRuntime.stopPlayerAnimations(introAnimatorPath);
    };

    enum class SignaturePhase {
        INACTIVE,
        DEALER_WAIVER_LINE,
        AWAIT_WAIVER,
        PICKUP_ANIM,
        TYPING,
        PUNCHING,
        PUT_AWAY,
    };

    struct SignatureButtonRuntime {
        std::string alias;
        std::string buttonPath;
        std::string highlightPath;
        std::string branchPath;
        int row = 0;
        int col = 0;
    };

    SignaturePhase signaturePhase = SignaturePhase::INACTIVE;
    bool signatureFlipBridged = false;   // translated-signature -> gameplay handoff done
    Sequence signatureSequence;
    std::string signatureTyped;
    int signatureSelectedIndex = 0;
    bool signaturePointerMode = false;
    bool signatureMarkerVisible = true;
    float signatureMarkerBlinkT = 0.0f;
    bool signatureKeyboardPrimed = false;
    std::array<bool, SDL_NUM_SCANCODES> signaturePrevKeys = {};
    Vec3 signatureShotgunOrigPos = {0.0f, 0.0f, 0.0f};
    bool signatureHasShotgunOrigPos = false;
    int signatureBootChannel = -1;
    struct SignatureButtonPressAnim {
        std::string branchPath;
        float elapsed = 0.0f;
        int phase = 0;
    };
    std::vector<SignatureButtonPressAnim> signatureButtonPressAnims;

    const std::string sigWaiverPath = "signature machine2/release form on table";
    const std::string sigSeparateWaiverPath = "signature machine2/release form signed separate";
    const std::string sigMachinePath = "signature machine2/signature machine main parent";
    const std::string sigShotgunPath = "tabletop parent/shotgun main parent";
    const std::string sigAnimatorPath = "standalone managers/signature manager/animator_pickup waiver";
    const std::string sigWaiverUiPath = "Camera/dialogue UI/bracket ui/waiver pickup";
    const std::string sigWaiverButtonPath = "Camera/dialogue UI/bracket ui/waiver pickup/m button_waiver";
    const std::string sigWaiver3dPath = "bracket selection 3d_waiver";
    const std::string sigKeyboardUiPath = "Camera/dialogue UI/bracket ui/signature machine";
    const std::string sigMarkerPath = "signature machine2/signature machine main parent/baseplate main/screen parent/entry marker";
    const int sfxSignatureBoot = audio.loadSFX("signature machine bootup high pass.wav");
    const int sfxSignatureShutdown = audio.loadSFX("signature machine shutdown1.wav");
    const int sfxSignatureKeypress = audio.loadSFX("signature machine key press.wav");
    const int sfxSignaturePunch = audio.loadSFX("signature machine letter punch.wav");
    const int sfxSignatureGod = audio.loadSFX("god.wav");
    // Pin all startup/global SFX & menu music so scene switches reclaim only per-scene audio.
    audio.pinCurrentBuffers();
    logMem2Usage("startup_ready");
    debugLogCheckpoint(true);

    static constexpr Vec3 kSignatureMarkerPositions[6] = {
        {0.282f, 0.848f, 3.409f},
        {0.282f, 0.848f, 1.720f},
        {0.282f, 0.848f, 0.269f},
        {0.282f, 0.848f, -1.272f},
        {0.282f, 0.848f, -2.698f},
        {0.282f, 0.848f, -4.374f},
    };

    std::vector<SignatureButtonRuntime> signatureButtons = {
        {"a", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_A", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_A/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_a/signature button branch", 0, 0},
        {"b", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_B", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_B/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_b/signature button branch", 0, 1},
        {"backspace", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_BACKSPACE", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_BACKSPACE/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_backspace/signature button branch", 0, 2},
        {"c", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_C", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_C/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_c/signature button branch", 1, 0},
        {"d", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_D", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_D/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_d/signature button branch", 1, 1},
        {"e", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_E", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_E/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_e/signature button branch", 1, 2},
        {"f", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_F", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_F/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_f/signature button branch", 2, 0},
        {"g", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_G", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_G/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_g/signature button branch", 2, 1},
        {"enter", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_ENTER", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_ENTER/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_enter/signature button branch", 2, 2},
        {"h", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_H", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_H/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_h/signature button branch", 3, 0},
        {"i", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_I", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_I/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_i/signature button branch", 3, 1},
        {"j", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_J", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_J/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_j/signature button branch", 3, 2},
        {"k", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_K", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_K/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_k/signature button branch", 3, 3},
        {"l", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_L", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_L/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_l/signature button branch", 4, 0},
        {"m", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_M", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_M/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_m/signature button branch", 4, 1},
        {"n", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_N", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_N/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_n/signature button branch", 4, 2},
        {"o", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_O", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_O/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_o/signature button branch", 4, 3},
        {"p", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_P", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_P/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_p/signature button branch", 5, 0},
        {"q", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_Q", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_Q/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_q/signature button branch", 5, 1},
        {"r", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_R", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_R/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_r/signature button branch", 5, 2},
        {"s", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_S", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_S/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_s/signature button branch", 5, 3},
        {"t", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_T", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_T/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_t/signature button branch", 6, 0},
        {"u", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_U", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_U/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_u/signature button branch", 6, 1},
        {"v", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_V", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_V/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_v/signature button branch", 6, 2},
        {"w", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_W", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_W/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_w/signature button branch", 6, 3},
        {"x", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_X", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_X/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_x/signature button branch", 7, 0},
        {"y", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_Y", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_Y/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_y/signature button branch", 7, 1},
        {"z", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_Z", "Camera/dialogue UI/bracket ui/signature machine/m button_signature button_Z/TextureRect", "signature machine2/signature machine main parent/baseplate main/button colliders parent/button colliders sub-parent/button_z/signature button branch", 7, 2},
    };

    auto setSignatureText = [&](const std::string& path, const std::string& text) {
        if (Node* node = getSceneNode(path)) {
            node->ui.enabled = true;
            node->ui.typeName = "Label3D";
            node->ui.text = text;
            node->setVisible(!text.empty());
        }
    };

    auto signatureLetterPath = [](int i) {
        return "signature machine2/signature machine main parent/baseplate main/screen parent/letter_" + std::to_string(i);
    };
    auto signatureJoinedPath = [](int i) {
        return "signature machine2/signature machine main parent/baseplate main/release form1_003/letter_signed_joined_" + std::to_string(i);
    };
    auto signatureSeparatePath = [](int i) {
        return "signature machine2/release form signed separate/letter_signed_separate_" + std::to_string(i);
    };
    auto signatureLedPath = [](int i) {
        return "signature machine2/signature machine main parent/baseplate main/baseplate pivot/hinge lower part/main writer hinge/blinker_writer hinge_00" + std::to_string(i + 1);
    };

    auto resetSignatureLetters = [&]() {
        for (int i = 0; i < 6; ++i) {
            setSignatureText(signatureLetterPath(i), "");
            setSignatureText(signatureJoinedPath(i), "");
            setSignatureText(signatureSeparatePath(i), "");
            setSceneNodeVisible(signatureLedPath(i), false);
        }
    };

    auto updateSignatureDeviceText = [&]() {
        for (int i = 0; i < 6; ++i) {
            const bool has = i < static_cast<int>(signatureTyped.size());
            const char ch = has
                ? static_cast<char>(std::toupper(static_cast<unsigned char>(signatureTyped[static_cast<std::size_t>(i)])))
                : '\0';
            setSignatureText(signatureLetterPath(i), has ? std::string(1, ch) : "");
            setSceneNodeVisible(signatureLedPath(i), has);
        }
        if (Node* marker = getSceneNode(sigMarkerPath)) {
            const int idx = std::min(static_cast<int>(signatureTyped.size()), 5);
            marker->setLocalPosition(kSignatureMarkerPositions[idx]);
            marker->setVisible(signatureTyped.size() < 6);
        }
    };

    auto signatureButtonNode = [&](const SignatureButtonRuntime& button) -> Node* {
        Node* branch = getSceneNode(button.branchPath);
        return branch ? branch->parent : nullptr;
    };

    auto projectSignatureButtonCenter = [&](Node* buttonNode, Vec2& out) -> bool {
        if (!buttonNode || !sceneManager.activeCamera) return false;
        const Mat4 view = sceneManager.activeCamera->getViewMatrix();
        const Mat4 proj = sceneManager.activeCamera->getProjectionMatrix(GX2Renderer::kTVAspect);
        const Mat4 vp = mat4_multiply(proj, view);
        const Mat4 world = buttonNode->getGlobalTransform();
        const Vec4 clip = mat4_transformVec4(vp, {world.m[12], world.m[13], world.m[14], 1.0f});
        if (clip.w <= 0.0001f) return false;
        const float invW = 1.0f / clip.w;
        const float ndcX = clip.x * invW;
        const float ndcY = clip.y * invW;
        if (ndcX < -1.2f || ndcX > 1.2f || ndcY < -1.2f || ndcY > 1.2f) return false;
        out.x = (ndcX * 0.5f + 0.5f) * static_cast<float>(GX2Renderer::kTVWidth);
        out.y = (0.5f - ndcY * 0.5f) * static_cast<float>(GX2Renderer::kTVHeight);
        return true;
    };

    auto restoreSignatureButtonY = [&](const SignatureButtonRuntime& button) {
        if (Node* parent = signatureButtonNode(button)) {
            Vec3 pos = parent->getLocalPosition();
            pos.y = -1.228f;
            parent->setLocalPosition(pos);
        }
    };

    auto resetSignatureButtonPresses = [&]() {
        signatureButtonPressAnims.clear();
        for (const auto& button : signatureButtons) {
            restoreSignatureButtonY(button);
        }
    };

    auto setSignatureKeyboardHighlights = [&](int forcedIndex = -1) {
        (void)forcedIndex;
        setSceneNodeVisible(sigKeyboardUiPath, false);
        for (const auto& button : signatureButtons) {
            setSceneNodeVisible(button.buttonPath, false);
            if (Node* node = getSceneNode(button.highlightPath)) {
                node->setVisible(false);
                node->setModulateAlpha(0.0f);
            }
        }
    };

    auto signatureButtonContainsPoint = [&](const SignatureButtonRuntime& button, const Vec2& point) -> bool {
        Node* node = getSceneNode(button.buttonPath);
        if (!isUiNodeVisible(node)) return false;
        const UiWorldRect worldRect = uiWorldRect(node);
        const float left = std::min(worldRect.left, worldRect.right);
        const float right = std::max(worldRect.left, worldRect.right);
        const float top = std::min(worldRect.top, worldRect.bottom);
        const float bottom = std::max(worldRect.top, worldRect.bottom);
        return point.x >= left && point.x <= right && point.y >= top && point.y <= bottom;
    };

    auto playSignatureButtonPress = [&](const SignatureButtonRuntime& button) {
        signatureButtonPressAnims.erase(
            std::remove_if(signatureButtonPressAnims.begin(), signatureButtonPressAnims.end(),
                [&](const SignatureButtonPressAnim& anim) { return anim.branchPath == button.branchPath; }),
            signatureButtonPressAnims.end());
        restoreSignatureButtonY(button);
        signatureButtonPressAnims.push_back(SignatureButtonPressAnim{button.branchPath, 0.0f, 0});
    };

    auto updateSignatureButtonPresses = [&](float dt) {
        static constexpr float kUpY = -1.228f;
        static constexpr float kDownY = -1.958f;
        static constexpr float kDur = 0.06f;
        for (auto it = signatureButtonPressAnims.begin(); it != signatureButtonPressAnims.end();) {
            Node* branch = getSceneNode(it->branchPath);
            Node* parent = branch ? branch->parent : nullptr;
            if (!parent) {
                it = signatureButtonPressAnims.erase(it);
                continue;
            }

            it->elapsed += dt;
            const float c = std::clamp(it->elapsed / kDur, 0.0f, 1.0f);
            const float from = it->phase == 0 ? kUpY : kDownY;
            const float to = it->phase == 0 ? kDownY : kUpY;
            Vec3 pos = parent->getLocalPosition();
            pos.y = from + (to - from) * c;
            parent->setLocalPosition(pos);

            if (it->elapsed >= kDur) {
                if (it->phase == 0) {
                    it->phase = 1;
                    it->elapsed = 0.0f;
                    ++it;
                } else {
                    pos.y = kUpY;
                    parent->setLocalPosition(pos);
                    it = signatureButtonPressAnims.erase(it);
                }
            } else {
                ++it;
            }
        }
    };

    auto normalizeSignatureName = [](std::string value) {
        for (char& ch : value) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return value;
    };

    auto stopSignatureBootSound = [&]() {
        if (signatureBootChannel >= 0) {
            audio.stopChannel(signatureBootChannel, 0);
            signatureBootChannel = -1;
        }
    };

    auto beginGameplayLoop = [&](bool forceHomeLerp) {
        phase = AppPhase::GAME;
        signaturePhase = SignaturePhase::INACTIVE;
        signatureSequence = Sequence();
        stopSignatureBootSound();
        setSceneNodeVisible(sigWaiverUiPath, false);
        setSceneNodeVisible(sigWaiver3dPath, false);
        setSceneNodeVisible(sigKeyboardUiPath, false);
        setSceneNodeVisible(sigMachinePath, false);
        resetSignatureButtonPresses();
        setSignatureKeyboardHighlights(-1);
        introFlowSequence = Sequence();
        applyIntroPrompt(IntroPrompt::NONE);
        // Gameplay steady-state grade (env 1.49 / vignette 0.15); the intro fade-in
        // has completed by now, but assert it in case the player skipped quickly.
        gfx.resetPostBrightness();
        resultScreen.hide();
        shotgunShaker.StopShaking();
        game.startGame();
        if (forceHomeLerp && !cameraSocketNames.empty()) {
            if (cameraManager.hasSocket("home")) {
                cameraManager.BeginLerp("home");
            } else {
                cameraManager.BeginLerp(cameraSocketNames.front());
            }
        }
    };

    auto finishSignatureAndBeginGame = [&]() {
        GlobalVars::get().hasSignedWaiver = true;
        GlobalVars::get().playerName = signatureTyped.empty() ? "PLAYER" : (" " + signatureTyped);
        saveManager.saveToDisk(GlobalVars::get(), &input);
        beginGameplayLoop(false);
    };

    auto submitSignature = [&]() {
        if (signaturePhase != SignaturePhase::TYPING || signatureTyped.empty()) return;
        const std::string normalized = normalizeSignatureName(signatureTyped);
        if (normalized == "god" || normalized == "dealer") {
            if (sfxSignatureGod >= 0) audio.playSFX(sfxSignatureGod);
            return;
        }
        signaturePhase = SignaturePhase::PUNCHING;
        setSceneNodeVisible(sigKeyboardUiPath, false);
        setSignatureKeyboardHighlights(-1);
        signatureSequence = Sequence();
        signatureSequence.thenWait(0.25f);
        for (int i = 0; i < static_cast<int>(signatureTyped.size()); ++i) {
            signatureSequence.thenCall([&, i]() {
                const std::string ch(1, static_cast<char>(std::toupper(static_cast<unsigned char>(signatureTyped[static_cast<std::size_t>(i)]))));
                setSignatureText(signatureJoinedPath(i), ch);
                setSignatureText(signatureSeparatePath(i), ch);
                setSceneNodeVisible(signatureLedPath(i), false);
                if (sfxSignaturePunch >= 0) audio.playSFX(sfxSignaturePunch);
            });
            signatureSequence.thenWait(0.17f);
        }
        signatureSequence.thenWait(0.17f);
        signatureSequence.thenCall([&]() {
            signaturePhase = SignaturePhase::PUT_AWAY;
            if (Node* shotgun = getSceneNode(sigShotgunPath); shotgun && signatureHasShotgunOrigPos) {
                shotgun->setLocalPosition(signatureShotgunOrigPos);
            }
            autoplayRuntime.playAnimation(sigAnimatorPath, "put away waiver", true);
            stopSignatureBootSound();
            if (sfxSignatureShutdown >= 0) audio.playSFX(sfxSignatureShutdown);
        });
        signatureSequence.thenWait(1.72f);
        signatureSequence.thenCall([&]() {
            setSceneNodeVisible(sigMachinePath, false);
            setSceneNodeVisible(sigSeparateWaiverPath, false);
        });
        signatureSequence.thenWait(0.4f);
        signatureSequence.thenCall([&]() {
            setSceneNodeVisible(sigWaiverPath, false);
            finishSignatureAndBeginGame();
        });
        signatureSequence.start();
    };

    auto pressSignatureAlias = [&](const std::string& alias) {
        if (signaturePhase != SignaturePhase::TYPING) return;
        auto it = std::find_if(signatureButtons.begin(), signatureButtons.end(),
            [&](const SignatureButtonRuntime& b) { return b.alias == alias; });
        if (it != signatureButtons.end()) {
            playSignatureButtonPress(*it);
        }
        if (sfxSignatureKeypress >= 0) audio.playSFX(sfxSignatureKeypress);
        if (alias == "enter") {
            submitSignature();
        } else if (alias == "backspace") {
            if (!signatureTyped.empty()) {
                signatureTyped.pop_back();
                updateSignatureDeviceText();
            }
        } else if (signatureTyped.size() < 6 && alias.size() == 1) {
            signatureTyped.push_back(alias[0]);
            updateSignatureDeviceText();
        }
    };

    auto startSignatureTyping = [&]() {
        signaturePhase = SignaturePhase::TYPING;
        signatureSelectedIndex = 0;
        signaturePointerMode = false;
        signatureMarkerBlinkT = 0.0f;
        signatureKeyboardPrimed = false;
        resetSignatureButtonPresses();
        setSceneNodeVisible(sigKeyboardUiPath, false);
        setSignatureKeyboardHighlights(signatureSelectedIndex);
        updateSignatureDeviceText();
    };

    auto startSignatureWaiver = [&]() {
        phase = AppPhase::SIGNATURE;
        signaturePhase = SignaturePhase::DEALER_WAIVER_LINE;
        signatureSequence = Sequence();
        signatureTyped.clear();
        signatureHasShotgunOrigPos = false;
        if (Node* shotgun = getSceneNode(sigShotgunPath)) {
            signatureShotgunOrigPos = shotgun->getLocalPosition();
            signatureHasShotgunOrigPos = true;
            shotgun->setLocalPosition({-1.738f, -5.0f, -0.041f});
        }
        if (Node* waiver = getSceneNode(sigWaiverPath)) {
            waiver->setLocalPosition({-29.613f, -35.341f, -6.696f});
            waiver->setVisible(true);
        }
        setSceneNodeVisible(sigSeparateWaiverPath, false);
        setSceneNodeVisible(sigMachinePath, false);
        setSceneNodeVisible(sigKeyboardUiPath, false);
        setSceneNodeVisible(sigWaiverUiPath, false);
        setSceneNodeVisible(sigWaiver3dPath, false);
        resetSignatureLetters();
        resetSignatureButtonPresses();
        signatureFlipBridged = false;
        signatureSequence.thenWait(4.8f);
        signatureSequence.thenCall([&]() {
            stopIntroAnimations();
            if (cameraManager.hasSocket("enemy")) {
                cameraManager.applySocketPose("enemy");
            }
            if (cameraManager.hasSocket("home")) {
                cameraManager.BeginLerp("home");
                WHBLogPrintf("[Signature] WAIVER line complete; lerping camera to home");
            }
            // Signature-machine flip: hand the phase to the TRANSLATED Signature
            // manager (AwaitPickup waits its own 0.6 s, then enables the waiver
            // interaction; clicks flow through picking → InteractionManager →
            // PickUpWaiver/GetInput). The hand-written state machine stays
            // INACTIVE, so its input/update handlers are no-ops.
            if (kUseTranslatedSignature && kEnableManagerRuntime) {
                if (Signature* sig = translatedSignature()) {
                    co::detach(sig->AwaitPickup());
                    WHBLogPrintf("[SigFlip] translated AwaitPickup started");
                }
            }
        });
        if (!(kUseTranslatedSignature && kEnableManagerRuntime)) {
            signatureSequence.thenWait(0.6f);
            signatureSequence.thenCall([&]() {
                signaturePhase = SignaturePhase::AWAIT_WAIVER;
                setSceneNodeVisible(sigWaiverUiPath, true);
                setSceneNodeVisible(sigWaiverButtonPath, true);
                setSceneNodeVisible(sigWaiver3dPath, GlobalVars::get().usingController);
            });
        }
        signatureSequence.start();
        WHBLogPrintf("Phase transition: INTRO -> SIGNATURE");
    };

    auto beginDealerRoomEntry = [&]() {
        hideClubBlockout();
        bpmLightLoop.stop();
        if (GlobalVars::get().hasSignedWaiver) {
            beginGameplayLoop(false);
        } else {
            startSignatureWaiver();
        }
    };

    auto pickUpSignatureWaiver = [&]() {
        if (signaturePhase != SignaturePhase::AWAIT_WAIVER) return;
        signaturePhase = SignaturePhase::PICKUP_ANIM;
        setSceneNodeVisible(sigWaiverUiPath, false);
        setSceneNodeVisible(sigWaiver3dPath, false);
        setSceneNodeVisible(sigMachinePath, true);
        stopSignatureBootSound();
        if (sfxSignatureBoot >= 0) signatureBootChannel = audio.playLoopingSFX(sfxSignatureBoot, 1.0f);
        autoplayRuntime.playAnimation(sigAnimatorPath, "pickup waiver", true);
        resetSignatureLetters();
        signatureSequence = Sequence();
        signatureSequence.thenWait(2.77f);
        signatureSequence.thenCall([&]() { startSignatureTyping(); });
        signatureSequence.start();
    };

    auto moveSignatureSelection = [&](int dRow, int dCol) {
        if (signatureButtons.empty()) return;
        signaturePointerMode = false;
        const int current = std::clamp(signatureSelectedIndex, 0, static_cast<int>(signatureButtons.size()) - 1);
        const int targetRow = signatureButtons[static_cast<std::size_t>(current)].row + dRow;
        const int targetCol = signatureButtons[static_cast<std::size_t>(current)].col + dCol;
        int bestIndex = current;
        int bestScore = 1000000;
        for (int i = 0; i < static_cast<int>(signatureButtons.size()); ++i) {
            const auto& candidate = signatureButtons[static_cast<std::size_t>(i)];
            if (dRow < 0 && candidate.row >= signatureButtons[static_cast<std::size_t>(current)].row) continue;
            if (dRow > 0 && candidate.row <= signatureButtons[static_cast<std::size_t>(current)].row) continue;
            if (dCol < 0 && candidate.col >= signatureButtons[static_cast<std::size_t>(current)].col) continue;
            if (dCol > 0 && candidate.col <= signatureButtons[static_cast<std::size_t>(current)].col) continue;
            const int dr = candidate.row - targetRow;
            const int dc = candidate.col - targetCol;
            const int score = dr * dr * 100 + dc * dc;
            if (score < bestScore) {
                bestScore = score;
                bestIndex = i;
            }
        }
        signatureSelectedIndex = bestIndex;
        setSignatureKeyboardHighlights(signatureSelectedIndex);
    };

    auto updateSignaturePointerHover = [&](const Vec2& cursorPos) {
        if (signaturePhase != SignaturePhase::TYPING) return;
        const bool wasPointerMode = signaturePointerMode;
        int hoverIndex = -1;
        for (int i = 0; i < static_cast<int>(signatureButtons.size()); ++i) {
            if (signatureButtonContainsPoint(signatureButtons[static_cast<std::size_t>(i)], cursorPos)) {
                hoverIndex = i;
                break;
            }
        }
        signaturePointerMode = (hoverIndex >= 0);
        if (hoverIndex >= 0) {
            signatureSelectedIndex = hoverIndex;
            setSignatureKeyboardHighlights(hoverIndex);
        } else if (wasPointerMode) {
            setSignatureKeyboardHighlights(-1);
        }
    };

    auto handleSignatureKeyboard = [&]() {
        const Uint8* kb = SDL_GetKeyboardState(nullptr);
        if (!kb) return;
        if (!signatureKeyboardPrimed) {
            for (int i = 0; i < SDL_NUM_SCANCODES; ++i) {
                signaturePrevKeys[static_cast<std::size_t>(i)] = kb[i] != 0;
            }
            signatureKeyboardPrimed = true;
            return;
        }

        auto justPressed = [&](SDL_Scancode scancode) {
            const std::size_t idx = static_cast<std::size_t>(scancode);
            const bool nowDown = kb[idx] != 0;
            const bool wasDown = signaturePrevKeys[idx];
            return nowDown && !wasDown;
        };

        for (int sc = static_cast<int>(SDL_SCANCODE_A); sc <= static_cast<int>(SDL_SCANCODE_Z); ++sc) {
            const auto key = static_cast<SDL_Scancode>(sc);
            if (justPressed(key)) {
                const char ch = static_cast<char>('a' + (sc - static_cast<int>(SDL_SCANCODE_A)));
                pressSignatureAlias(std::string(1, ch));
            }
        }
        if (justPressed(SDL_SCANCODE_BACKSPACE)) {
            pressSignatureAlias("backspace");
        }
        if (justPressed(SDL_SCANCODE_RETURN) || justPressed(SDL_SCANCODE_KP_ENTER)) {
            pressSignatureAlias("enter");
        }

        for (int i = 0; i < SDL_NUM_SCANCODES; ++i) {
            signaturePrevKeys[static_cast<std::size_t>(i)] = kb[i] != 0;
        }
    };

    auto updateSignatureMarkerBlink = [&](float dt) {
        if (signaturePhase != SignaturePhase::TYPING) return;
        signatureMarkerBlinkT += dt;
        const bool visible = std::fmod(signatureMarkerBlinkT, 0.6f) < 0.3f;
        if (Node* marker = getSceneNode(sigMarkerPath)) {
            marker->setVisible(signatureTyped.size() < 6 && visible);
        }
    };

    auto handleSignatureInput = [&](const InputState& inp) {
        if (signaturePhase == SignaturePhase::AWAIT_WAIVER) {
            bool waiverHovering = false;
            if (inp.mouseMoved || inp.pointerPrimaryTriggered) {
                signaturePointerMode = true;
                waiverHovering = signatureButtonContainsPoint(
                    SignatureButtonRuntime{"waiver", sigWaiverButtonPath, "", "", 0, 0},
                    inp.cursorPos);
                setSceneNodeVisible(sigWaiver3dPath, waiverHovering || GlobalVars::get().usingController);
            } else {
                waiverHovering = GlobalVars::get().usingController;
            }
            if ((inp.pointerPrimaryTriggered && waiverHovering) ||
                (!inp.pointerPrimaryTriggered && inp.isJustPressed(ACTION_CONFIRM))) {
                pickUpSignatureWaiver();
            }
            return;
        }

        if (signaturePhase != SignaturePhase::TYPING) {
            return;
        }

        if (inp.mouseMoved || inp.pointerPrimaryTriggered) {
            updateSignaturePointerHover(inp.cursorPos);
        }

        if (inp.isJustPressed(ACTION_CURSOR_UP)) moveSignatureSelection(-1, 0);
        if (inp.isJustPressed(ACTION_CURSOR_DOWN)) moveSignatureSelection(1, 0);
        if (inp.isJustPressed(ACTION_CURSOR_LEFT)) moveSignatureSelection(0, -1);
        if (inp.isJustPressed(ACTION_CURSOR_RIGHT)) moveSignatureSelection(0, 1);

        if (inp.isJustPressed(ACTION_BACK)) {
            pressSignatureAlias("backspace");
        }
        if (inp.pointerPrimaryTriggered) {
            for (const auto& button : signatureButtons) {
                if (signatureButtonContainsPoint(button, inp.cursorPos)) {
                    pressSignatureAlias(button.alias);
                    break;
                }
            }
        } else if (inp.isJustPressed(ACTION_CONFIRM)) {
            if (!signatureButtons.empty()) {
                const int idx = std::clamp(signatureSelectedIndex, 0, static_cast<int>(signatureButtons.size()) - 1);
                pressSignatureAlias(signatureButtons[static_cast<std::size_t>(idx)].alias);
            }
        }

        handleSignatureKeyboard();
    };

    auto beginMainBathroomIntro = [&]() {
        phase = AppPhase::INTRO;
        introFlowSequence = Sequence();
        introControllerActive = GlobalVars::get().usingController;
        setSceneNodeVisible(introViewblockerParentPath, true);
        setSceneNodeVisible(introViewblockerRectPath, true);
        // Reveal dark, then fade up: env adjustment_brightness starts at 0.01 (matches
        // the original "brightness fade in" track) behind the black viewblocker.
        gfx.setEnvBrightness(0.01f);
        gfx.setVignetteBrightness(0.15f);
        setSceneNodeVisible(introHintAnimatorPath, true);
        autoplayRuntime.playAnimation(kSmokingDudeAnimatorPath, "idle smoking", false);
        stopIntroAnimations();
        playIntroAnimation("camera idle bathroom", true);
        applyIntroPrompt(IntroPrompt::NONE);
        bpmLightLoop.stop();
        stopRestroomAmbience(0);

        introFlowSequence.thenWait(0.5f);
        introFlowSequence.thenCall([&]() {
            setSceneNodeVisible(introViewblockerRectPath, false);
            // "brightness fade in": env adjustment_brightness 0.01 -> 1.49 over 2s.
            gfx.animateEnvBrightness(0.01f, 1.49f, 2.0f);
            loadMainTrackForCurrentBatch(250);
            if (ambienceRestroomHandle >= 0) {
                ambienceRestroomChannel = audio.playLoopingSFX(ambienceRestroomHandle, 1.0f, 0.0f);
            }
            float bpmDelay = 0.41f;
            if (const RuntimeMusicTrackData* runtimeTrack = findRuntimeMusicTrack(std::clamp(GlobalVars::get().currentBatchIndex, 0, 2))) {
                if (runtimeTrack->bpmIncrement > 0.0f) {
                    bpmDelay = runtimeTrack->bpmIncrement;
                }
            }
            bpmLightLoop.start(autoplayRuntime, kClubBpmAnimatorPath, "hit", bpmDelay);
        });
        introFlowSequence.thenWait(3.0f);
        introFlowSequence.thenCall([&]() {
            introControllerActive = GlobalVars::get().usingController;
            applyIntroPrompt(IntroPrompt::BATHROOM_DOOR);
        });
        introFlowSequence.thenWait(1.0f);
        introFlowSequence.thenCall([&]() {
            autoplayRuntime.playAnimation(introHintAnimatorPath, "show", true);
        });
        introFlowSequence.start();
    };

    auto triggerBathroomDoor = [&]() {
        if (phase != AppPhase::INTRO || introPrompt != IntroPrompt::BATHROOM_DOOR) {
            return;
        }
        applyIntroPrompt(IntroPrompt::NONE);
        stopIntroAnimations();
        playIntroAnimation("camera exit bathroom", true);
        debugLogPrintf("[Door] triggerBathroomDoor -> camera exit bathroom");
        debugLogCheckpoint(true);
        introFlowSequence = Sequence();
        introFlowSequence.thenWait(5.0f);
        introFlowSequence.thenCall([&]() {
            introControllerActive = GlobalVars::get().usingController;
            applyIntroPrompt(IntroPrompt::BACKROOM_DOOR);
        });
        introFlowSequence.start();
    };

    auto triggerBackroomDoor = [&]() {
        if (phase != AppPhase::INTRO || introPrompt != IntroPrompt::BACKROOM_DOOR) {
            return;
        }
        applyIntroPrompt(IntroPrompt::NONE);
        stopIntroAnimations();
        playIntroAnimation("camera enter backroom", true);
    };

    auto handleIntroInput = [&](const InputState& inp) {
        if (phase != AppPhase::INTRO || introPrompt == IntroPrompt::NONE) {
            return;
        }

        const bool navigationTriggered =
            inp.isJustPressed(ACTION_CURSOR_UP) ||
            inp.isJustPressed(ACTION_CURSOR_DOWN) ||
            inp.isJustPressed(ACTION_CURSOR_LEFT) ||
            inp.isJustPressed(ACTION_CURSOR_RIGHT);

        if (inp.mouseMoved || inp.pointerPrimaryTriggered) {
            introControllerActive = false;
            introPointerHovering = introButtonContainsPoint(currentIntroButtonPath(), inp.cursorPos);
            refreshIntroPrompt3d();
        }
        if (navigationTriggered) {
            introControllerActive = true;
            introPointerHovering = false;
            refreshIntroPrompt3d();
        }

        if (!introControllerActive && inp.pointerPrimaryTriggered && !introPointerHovering) {
            return;
        }

        if (inp.isJustPressed(ACTION_CONFIRM) || (!introControllerActive && inp.pointerPrimaryTriggered && introPointerHovering)) {
            if (introPrompt == IntroPrompt::BATHROOM_DOOR) {
                triggerBathroomDoor();
            } else if (introPrompt == IntroPrompt::BACKROOM_DOOR) {
                triggerBackroomDoor();
            }
        }
    };

    autoplayRuntime.resolveMethodTarget = [&](const std::string& path) -> Node* {
        if (!g_managerRuntime.signalBindingsReady) return nullptr;
        const auto manager = g_managerRuntime.managerByPath.find(path);
        return manager == g_managerRuntime.managerByPath.end() ? nullptr : manager->second;
    };
    autoplayRuntime.onMethodError = [](const std::string& message) {
        WHBLogPrintf("[Animation method] %s", message.c_str());
    };
    autoplayRuntime.onMethodDispatched = [&](const std::string& targetPath, const std::string& methodName) {
        if (methodName == "KickDoorLobby" || methodName == "KickDoorBackroom" || methodName == "BeginPan" ||
            methodName == "StartLowPass" || methodName == "BeginGame" || methodName == "SwapCamera") {
            debugLogPrintf("[Transition] dispatch target=%s method=%s frame=%u",
                           targetPath.c_str(), methodName.c_str(), gfx.getFrameCount());
            debugLogCheckpoint(true);
        }
    };
    autoplayRuntime.onMethodCall = [&](const std::string& targetPath, const std::string& methodName, const std::string& argsRaw) {
        if (methodName == "KickDoorLobby" || methodName == "KickDoorBackroom" || methodName == "BeginPan" ||
            methodName == "StartLowPass" || methodName == "BeginGame") {
            debugLogPrintf("[Transition] method target=%s method=%s frame=%u",
                           targetPath.c_str(), methodName.c_str(), gfx.getFrameCount());
            debugLogCheckpoint(true);
        }
        if ((kMigrateRoundFlow || (activeLayoutName != "main.layout" && activeLayoutName != "menu.layout"))
                && argsRaw == "[]" && g_managerRuntime.call(targetPath, methodName)) return;
        (void)argsRaw;
        if (menu.handleMethodCall(targetPath, methodName, argsRaw)) {
            return;
        }

        if (targetPath == "standalone managers/camera manager") {
            if (methodName == "BeginLerpCutSegment") {
                cameraManager.BeginLerpCutSegment();
                return;
            }
            if (methodName == "BeginLerpEnemy") {
                cameraManager.BeginLerpEnemy();
                return;
            }
        }

        if (targetPath == "standalone managers/pipeline manager" && methodName == "Toggle") {
            if (Node* restroom = getSceneNode(kMainRestroomRootPath)) {
                restroom->setVisible(false);
                restroom->setVisible(true);
            } else {
                // REQUIRES: exact PipelineManager.gd scene bindings for GL-specific visibility toggles.
            }
            return;
        }

        if (targetPath == "standalone managers/intro manager") {
            if (methodName == "BeginGame") {
                beginDealerRoomEntry();
                return;
            }
            if (methodName == "PanFilter") {
                // REQUIRES: low-pass bus effect parity equivalent to FilterController.gd::BeginPan().
                return;
            }
            if (methodName == "KickDoorBackroom") {
                return;
            }
            if (methodName == "KickDoorLobby") {
                // KickDoorLobby fires at t=1.48 DURING "camera exit bathroom", which is
                // the very animation triggerBathroomDoor() started right after arming
                // introFlowSequence with the 5s -> BACKROOM_DOOR prompt. Using
                // introFlowSequence here would CLOBBER that pending prompt and strand
                // the player in the empty hallway forever (observed on HW). Schedule the
                // delayed ambience stop on the independent timerQueue instead so both
                // survive.
                timerQueue.createOneShot(0.25f, [&]() {
                    stopRestroomAmbience(0);
                    // REQUIRES: low-pass bus effect parity equivalent to FilterController.gd::BeginPan().
                });
                return;
            }
        }

        WHBLogPrintf(
            "Autoplay method call: target=%s method=%s args=%s",
            targetPath.c_str(),
            methodName.c_str(),
            argsRaw.c_str()
        );
    };

    menu.onStartRequested = [&]() {
        // MenuManager now drives the actual menu animations; keep this callback only
        // for music and a fresh run while persistent unlocks/statistics survive.
        currentMusicHandle = -1;
        if (player_state_bridge::clear) player_state_bridge::clear();
        DirAccess::remove_absolute("user://buckshotroulette_main_12.shell");
    };

    menu.onStartGame = [&]() {
        OpenBRGlobal.is_multiplayer = false;
        requestedScene = "main.layout";
        requestedStartIntro = true;
    };
    menu.onStartMultiplayer = [&]() {
        // Entering from the main menu is a fresh lobby visit. A prior rematch
        // may leave the source return-to-lobby flag set in this shared process.
        GlobalVariables.running_short_intro_in_lobby_scene=false;
        OpenBRGlobal.is_multiplayer = true;
        mp_runtime::syncOfflineLobbyFromAccounts();
        requestedScene = "mp_lobby.layout";
        requestedStartIntro = false;
    };
    menu.onQuit = [&]() {
        debugLogPrintf("Exit requested: menu.onQuit at frame=%u", gfx.getFrameCount());
        saveManager.saveToDisk(GlobalVars::get(), &input);
        requestExit = true;
    };

    game.onGameOver = [&](bool win) {
        phase = win ? AppPhase::HEAVEN : AppPhase::DEATH;
        WHBLogPrintf("Phase transition: GAME -> %s", win ? "HEAVEN" : "DEATH");
        resultScreen.show(win);
        audio.stopMusic(350);
        currentMusicHandle = -1;
        shotgunShaker.StopShaking();
        if (!cameraSocketNames.empty()) {
            if (win && cameraManager.hasSocket("main lobby")) {
                cameraManager.BeginLerp("main lobby");
            } else if (!win && cameraManager.hasSocket("enemy")) {
                cameraManager.BeginLerp("enemy");
            }
        }
        saveManager.saveToDisk(GlobalVars::get(), &input);
    };

    resultScreen.onContinue = [&]() {
        requestedScene = "menu.layout";
        requestedStartIntro = false;
    };

    // ── Главный цикл ─────────────────────────────────────────
    bool isRunning = true;
    SDL_Event event;
    OSTime lastTicks = OSGetTime();
    OSTime fpsLogTicks = lastTicks;
    int fpsLogFrames = 0;
    double perfUpdate=0,perfWait=0,perfRender=0,perfPresent=0;
    std::array<double,7> perfScene{};
    std::array<double,5> perfUpdSplit{}; // mgrTick, sceneUpd, autoplay, syncTree, input+other
    unsigned perfFrames=0,perfMaxDraws=0,perfMissedFrames=0;
    double perfWorstFrame=0,perfWorstUpdate=0,perfWorstRender=0;
    OSTime lastSlowFrameLog=0;
    RenderQuality renderQuality;
    bool userConfiguredRenderQuality = false;
    {
        std::ifstream config("/vol/external01/openbr_render.cfg");
        std::string mode; std::getline(config,mode);
#if OPENBR_AUTO_START
        std::ifstream fixture("/vol/content/survey-data/render-profile.txt");
        if (fixture) fixture>>mode;
#endif
        userConfiguredRenderQuality = !mode.empty() && mode != "auto";
        if (mode.empty()) mode="720";
        renderQuality.configure(mode);
        debugLogPrintf("[Render] profile=%s initial=%ux%u fallback_min=1280x720 CAS=AMD_FP32",
            mode.empty() ? "auto" : mode.c_str(),renderQuality.width(),renderQuality.height());
    }

    const bool gpuProfileConfigDefault=[] {std::ifstream f("/vol/external01/openbr_gpu_profile.cfg");int enabled=0;f>>enabled;return enabled==1;}();
    const bool gpuProbeConfigDefault=[] {
        std::ifstream f("/vol/external01/openbr_gpu_trace.cfg");
        int value=0; f>>value;
#if OPENBR_AUTO_START
        std::ifstream fixture("/vol/content/survey-data/gpu-trace.txt");
        if(fixture) fixture>>value;
#endif
        return value==1;
    }();
    debugLogPrintf("[GPU validation] sampled draw probes=%d (first single-player frame and four kick key poses)",gpuProbeConfigDefault);
    unsigned gpuProbedGeneration=~0u;
    int gpuProbedKick=-1;
    float canvasShaderTime = 0.f;
    WiiUSwkbd mpNameKeyboard;
    float swkbdPostCloseCooldown = 0.0f;
    int hoveredLobbyPlayerSlot = -1;
    gfx.onOverlayTV = [&]() { mpNameKeyboard.drawTV(); };
    gfx.onOverlayDRC = [&]() { mpNameKeyboard.drawDRC(); };
    bool whbRunning = true;
    while (isRunning && !requestExit && (whbRunning = (WHBProcIsRunning() != 0))) {
        // Pace before CPU profiling/input/simulation. Idle time is not CPU load.
        // Run at 60 Hz while nn::swkbd is active so system keyboard touch/buttons feel native.
        const OSTime targetFrameTicks = OSMicrosecondsToTicks(mpNameKeyboard.isActive() ? 16667 : 33333);
        const OSTime beforePacing = OSGetTime();
        if(beforePacing-lastTicks < targetFrameTicks)
            OSSleepTicks(targetFrameTicks-(beforePacing-lastTicks));
        const OSTime perfBegin=OSGetTime();
        network_diagnostics::checkpoint(network_diagnostics::Update,gfx.getFrameCount(),"frame_begin");
        auto& netCtl = network_diagnostics::state().control;
        if (netCtl.exitRequested.exchange(false, std::memory_order_relaxed)) {
            debugLogPrintf("[Network] remote EXIT requested at frame=%u", gfx.getFrameCount());
            requestExit = true;
            break;
        }
        if (netCtl.memDumpRequested.exchange(false, std::memory_order_relaxed)) {
            logMem2Usage("cmd");
        }
        const int profOvr = netCtl.gpuProfileOverride.load(std::memory_order_relaxed);
        const int traceOvr = netCtl.gpuTraceOverride.load(std::memory_order_relaxed);
        const bool gpuProfileEnabled = (profOvr >= 0) ? (profOvr != 0) : gpuProfileConfigDefault;
        const bool gpuProbeEnabled = (traceOvr >= 0) ? (traceOvr != 0) : gpuProbeConfigDefault;
        const bool gpuProfileOnce = netCtl.profileOnceRequested.exchange(false, std::memory_order_relaxed);
        const unsigned loadGenerationBefore=sceneLoadGeneration;
        const float doorTraceTime=activeLayoutName=="main.layout" ? autoplayRuntime.currentAnimationTime(introAnimatorPath,"camera exit bathroom") : -1.f;
        static int doorTraceStep=-1;
        if(doorTraceTime<0.f) doorTraceStep=-1;
        const int reachedDoorStep=doorTraceTime>=1.8f ? 2 : (doorTraceTime>=1.5f ? 1 : (doorTraceTime>=1.35f ? 0 : -1));
        const bool doorTrace=reachedDoorStep>doorTraceStep;
        if(doorTrace) doorTraceStep=reachedDoorStep;
        // Three sampled frames retain useful hang breadcrumbs without flushing
        // dozens of SD writes on every animation frame.
        auto traceDoor=[&](const char* stage) {if(doorTrace) {debugLogPrintf("[Door checkpoint] t=%.3f frame=%u %s",doorTraceTime,gfx.getFrameCount(),stage);}};
        // --- События ---
        // While Wii U system software keyboard (nn::swkbd) is open, let it own raw
        // VPAD/KPAD input exclusively so SDL2 does not consume trigger/touch bits.
        if (!mpNameKeyboard.isActive()) {
            while (SDL_PollEvent(&event)) {
                input.handleEvent(event);
                if (event.type == SDL_QUIT) {
                    debugLogPrintf("Exit requested: SDL_QUIT at frame=%u", gfx.getFrameCount());
                    isRunning = false;
                }
            }
        }

        if (!requestedScene.empty()) {
            network_diagnostics::checkpoint(network_diagnostics::Boot, gfx.getFrameCount(), "scene_load");
            const std::string target = std::exchange(requestedScene, {});
            const bool startIntro = std::exchange(requestedStartIntro, false);
            originalUiInput.reset();
            focus_runtime::reset();
            mp_runtime::resetPerScreenOverrides();
            audio.resetDeviceGains();
            introFlowSequence = Sequence{};
            signatureSequence = Sequence{};
            shotgunShaker.StopShaking();
            audio.stopMusic(0);
            currentMusicHandle = -1;
            if (target == "mp_lobby.layout" || (target == "mp_main.layout" && GlobalSteam.LOBBY_MEMBERS.empty())) {
                mp_runtime::syncOfflineLobbyFromAccounts();
            }
            if (loadRuntimeScene(target)) {
                OpenBRGlobal.is_multiplayer = isMultiplayerLayout(target);
                if (target == "mp_lobby.layout") {
                    phase = AppPhase::GAME;
                } else if (target == "mp_main.layout") {
                    phase = AppPhase::GAME;
                } else if (target == "main.layout" && kMigrateRoundFlow) phase = AppPhase::GAME;
                else if (target == "main.layout" && startIntro) beginMainBathroomIntro();
                else if (target == "menu.layout") {
                    phase = AppPhase::MENU; menu.resetToMain(true);
                    gfx.resetPostBrightness();
                    gfx.setEnvContrast(.8f); gfx.setEnvSaturation(.26f);
                    gfx.setSceneClearColor({0,0,0,1});
                    gfx.setSceneFog(false,{0,0,0,1},1,0,0,0,{});
                    switchMusic(musicMenuHandle, true, 400);
                } else phase = target == "heaven.layout" ? AppPhase::HEAVEN : AppPhase::DEATH;
                saveManager.saveToDisk(GlobalVars::get(), &input);
                settingsSavePending = false;
                settingsSaveDelay = 0.0f;
            }
            lastTicks = OSGetTime();
        }

        // --- Дельта времени (кап 1/15) ---
        const OSTime now = OSGetTime();
        float dt = static_cast<float>(OSTicksToMicroseconds(now - lastTicks)) / 1000000.0f;
        if (dt > 1.0f / 15.0f) dt = 1.0f / 15.0f;
        lastTicks = now;

        frame_clock::begin(dt, g_app ? g_app->getTimeScale() : 1.0f);
        dt = frame_clock::process_delta;
        canvasShaderTime += frame_clock::real_delta;
        if (settingsSavePending) {
            settingsSaveDelay -= frame_clock::real_delta;
            if (settingsSaveDelay <= 0.0f) {
                settingsSavePending = false;
                settingsSaveDelay = 0.0f;
                saveManager.saveToDisk(GlobalVars::get(), &input);
            }
        }

        // Input remains responsive during the final-shot slow-motion effect.
        input.setPointerControls(true);
        input.setDualPlayerMode(activeLayoutName == "mp_main.layout");
        const bool swkbdWasActive = mpNameKeyboard.isActive();
        if (swkbdWasActive) {
            std::string renamedText;
            int renamedSlot = -1;
            if (mpNameKeyboard.update(renamedText, renamedSlot) && (renamedSlot == 0 || renamedSlot == 1)) {
                WiiUAccountManager::get().setMpPlayerCustomName(renamedSlot, renamedText);
                mp_runtime::syncOfflineLobbyFromAccounts();
                for (ManagerInstance* m : g_managerRuntime.instances) {
                    if (m && m->scriptStem == "m_p__lobby_u_i" && m->obj) {
                        static_cast<MP_LobbyUI*>(m->obj)->UpdatePlayerList();
                    }
                }
            }
            if (!mpNameKeyboard.isActive()) {
                swkbdPostCloseCooldown = 0.28f;
                originalUiInput.reset();
                // Drain stale SDL events from before/during swkbd
                SDL_Event drain{};
                while (SDL_PollEvent(&drain)) {}
            }
        } else {
            input.update(frame_clock::real_delta);
            if (swkbdPostCloseCooldown > 0.0f) {
                swkbdPostCloseCooldown = std::max(0.0f, swkbdPostCloseCooldown - frame_clock::real_delta);
            }
        }
        const bool swkbdBlocksInput = mpNameKeyboard.isActive() || swkbdWasActive || swkbdPostCloseCooldown > 0.0f;
        const InputState& inp = input.getState();

        // Wii U System User / Save Profile Switching (L/R in Menu; L=TV P1, R=GamePad P2 in MP Lobby)
        if (activeLayoutName == "menu.layout" && phase == AppPhase::MENU
                && !menu.isInputLocked() && !menu.isViewingIntro()
                && WiiUAccountManager::get().count() > 1) {
            int delta = 0;
            if (inp.isJustPressed(ACTION_SHOOT_SELF)) delta = -1;
            else if (inp.isJustPressed(ACTION_SHOOT_DEALER)) delta = 1;
            if (delta != 0) {
                saveManager.saveToDisk(GlobalVars::get(), &input);
                WiiUAccountManager::get().cycleActiveSaveAccount(delta);
                WiiUAccountManager::get().saveSelection(mp_runtime::profileConfigPath());
                applyActiveAccountStorage();
                menu.resetToMain();
            }
        } else if (activeLayoutName == "mp_lobby.layout" && !swkbdBlocksInput && !mpNameKeyboard.isActive() && WiiUAccountManager::get().count() > 1) {
            bool changed = false;
            if (inp.isJustPressed(ACTION_SHOOT_SELF)) {
                WiiUAccountManager::get().cycleMpPlayerAccount(0, 1);
                changed = true;
            }
            if (inp.isJustPressed(ACTION_SHOOT_DEALER)) {
                WiiUAccountManager::get().cycleMpPlayerAccount(1, 1);
                changed = true;
            }
            if (changed) {
                WiiUAccountManager::get().saveSelection(mp_runtime::profileConfigPath());
                mp_runtime::syncOfflineLobbyFromAccounts();
                for (ManagerInstance* m : g_managerRuntime.instances) {
                    if (m && m->scriptStem == "m_p__lobby_u_i" && m->obj) {
                        static_cast<MP_LobbyUI*>(m->obj)->UpdatePlayerList();
                    }
                }
            }
        }

        // Debug: auto-enter main.layout from the menu after a short settle, so the
        // translated-manager init survey runs on Cemu without manual input. Same
        // path as pressing START (menu.onStartGame). Ship with this flag OFF.
        static constexpr bool kAutoStartMainScene = OPENBR_AUTO_START != 0;   // flip true for Cemu init-survey runs
        if (kAutoStartMainScene) {
            static float autoStartCountdown = 4;
            const bool autoStartReady = autoStartCountdown>0 && (autoStartCountdown-=frame_clock::real_delta)<=0;
            if (phase == AppPhase::MENU && autoStartReady) {
                WHBLogPrintf("[AutoStart] entering main.layout (debug survey)");
                std::ifstream surveyScene("/vol/content/survey-data/scene.txt");
                std::string target;
                std::getline(surveyScene,target);
                if (target == "menu.layout") {} // isolated menu presentation fixture
                else if (target == "heaven.layout" || target == "death.layout" || target == "win.layout"
                         || target == "mp_lobby.layout" || target == "mp_main.layout") requestedScene=target;
                else if (menu.onStartGame) menu.onStartGame();
            }
        }

#if OPENBR_AUTO_START
        // Exercise the actual menu language action against every shipped catalog.
        // This runs only in an isolated survey title, never in the console build.
        static const std::string presentationScenario=[] { std::ifstream f("/vol/content/survey-data/scenario.txt"); std::string v; std::getline(f,v); return v; }();
        if(activeLayoutName=="menu.layout" && presentationScenario=="languages") {
            static float elapsed=0; static unsigned index=0; elapsed+=dt;
            static const char* locales[]={"BR","DE","EE","EN","ES LATAM","ES","FR","IT","JA","KO","PL","PT","RU","TR","UA","ZHS","ZHT"};
            if(index<17 && elapsed>2.f+index*1.5f) {
                menu.requestLanguage(locales[index]);
                WHBLogPrintf("[Locale check] %u/17 requested=%s active=%s",index+1,locales[index],localization::locale.c_str());
                ++index;
            } else if(index==17 && elapsed>28) {
                menu.requestLanguage("RU");
                WHBLogPrintf("[Locale check] all 17 menu catalogs selected; Russian restored"); ++index;
            }
        }
#endif

        // Pure mouse/pointer controls in MP (matching single-player):
        // Stick / Touch moves cursor, Tap / A clicks, B = Back, + = Escape.
        if (OpenBRGlobal.pointer_controls && !isMultiplayerLayout(activeLayoutName)) {
            GlobalVariables.controllerEnabled = false;
        }
        if (activeLayoutName == "mp_lobby.layout") {
            GlobalVariables.controllerEnabled = false;
            MP_LobbyUI* lobbyUiPtr = nullptr;
            for (ManagerInstance* m : g_managerRuntime.instances) {
                if (m && m->scriptStem == "m_p__lobby_u_i" && m->obj) {
                    lobbyUiPtr = static_cast<MP_LobbyUI*>(m->obj);
                    break;
                }
            }
            if (lobbyUiPtr && !swkbdBlocksInput) {
                const bool homeInteractive =
                    lobbyUiPtr->ui_parent_lobby_home && lobbyUiPtr->ui_parent_lobby_home->visible &&
                    !(lobbyUiPtr->ui_parent_popup_window && lobbyUiPtr->ui_parent_popup_window->visible) &&
                    !(lobbyUiPtr->ui_parent_match_customization && lobbyUiPtr->ui_parent_match_customization->visible) &&
                    !(lobbyUiPtr->parent_lobby_search && lobbyUiPtr->parent_lobby_search->visible) &&
                    lobbyUiPtr->cursor && lobbyUiPtr->cursor->cursor_visible;
                int newHoverSlot = -1;
                if (homeInteractive) {
                    for (int i = 0; i < 2 && i < static_cast<int>(lobbyUiPtr->array_members.size()); ++i) {
                        Node* lbl = lobbyUiPtr->array_members[i];
                        if (!lbl || !lbl->visible || lbl->text.empty()) continue;
                        auto r = uiWorldRect(lbl);
                        if (r.right - r.left < 200.0f) r.right = r.left + 260.0f;
                        if (inp.cursorPos.x >= r.left - 8.0f && inp.cursorPos.x <= r.right + 8.0f &&
                            inp.cursorPos.y >= r.top && inp.cursorPos.y <= r.bottom) {
                            newHoverSlot = i;
                            break;
                        }
                    }
                }
                if (newHoverSlot != hoveredLobbyPlayerSlot) {
                    if (hoveredLobbyPlayerSlot >= 0 && hoveredLobbyPlayerSlot < static_cast<int>(lobbyUiPtr->array_members.size())) {
                        if (Node* prev = lobbyUiPtr->array_members[hoveredLobbyPlayerSlot]) {
                            prev->ui.fontColor = {0.0f, 1.0f, 0.0f, 1.0f};
                        }
                    }
                    hoveredLobbyPlayerSlot = newHoverSlot;
                    if (hoveredLobbyPlayerSlot >= 0 && hoveredLobbyPlayerSlot < static_cast<int>(lobbyUiPtr->array_members.size())) {
                        if (Node* cur = lobbyUiPtr->array_members[hoveredLobbyPlayerSlot]) {
                            cur->ui.fontColor = {0.85f, 1.0f, 0.85f, 1.0f};
                        }
                        if (lobbyUiPtr->cursor) lobbyUiPtr->cursor->SetCursorImage("hover");
                        if (lobbyUiPtr->speaker_button_hover) g_audio->playChannel(lobbyUiPtr->speaker_button_hover);
                    } else if (lobbyUiPtr->cursor) {
                        lobbyUiPtr->cursor->SetCursorImage("point");
                    }
                } else if (hoveredLobbyPlayerSlot >= 0 && lobbyUiPtr->cursor) {
                    lobbyUiPtr->cursor->SetCursorImage("hover");
                }
                if (hoveredLobbyPlayerSlot >= 0 && (inp.pointerPrimaryTriggered || inp.isJustPressed(ACTION_CONFIRM))) {
                    if (lobbyUiPtr->speaker_button_press) g_audio->playChannel(lobbyUiPtr->speaker_button_press);
                    const int slotToEdit = hoveredLobbyPlayerSlot;
                    if (Node* cur = lobbyUiPtr->array_members[slotToEdit]) {
                        cur->ui.fontColor = {0.0f, 1.0f, 0.0f, 1.0f};
                    }
                    hoveredLobbyPlayerSlot = -1;
                    if (lobbyUiPtr->cursor) lobbyUiPtr->cursor->SetCursorImage("point");
                    mpNameKeyboard.open(
                        slotToEdit,
                        WiiUAccountManager::get().mpPlayerEditInitialName(slotToEdit),
                        slotToEdit == 0 ? "Player 1 (TV)" : "Player 2 (PAD)",
                        WiiUSwkbd::kMaxPlayerNameChars,
                        localization::locale);
                }
            } else if (hoveredLobbyPlayerSlot >= 0) {
                if (lobbyUiPtr && hoveredLobbyPlayerSlot < static_cast<int>(lobbyUiPtr->array_members.size())) {
                    if (Node* prev = lobbyUiPtr->array_members[hoveredLobbyPlayerSlot]) {
                        prev->ui.fontColor = {0.0f, 1.0f, 0.0f, 1.0f};
                    }
                }
                hoveredLobbyPlayerSlot = -1;
            }
            if (!swkbdBlocksInput && !mpNameKeyboard.isActive() && (inp.isJustPressed(ACTION_BACK) || inp.isJustPressed(ACTION_EXIT_GAME))) {
                if (lobbyUiPtr) {
                    auto* ui = lobbyUiPtr;
                    if (ui->ui_parent_popup_window && ui->ui_parent_popup_window->visible) {
                        co::detach(ui->ClosePopupWindow());
                    } else if (ui->ui_parent_match_customization && ui->ui_parent_match_customization->visible) {
                        ui->ExitMatchCustomization();
                    } else if (ui->parent_lobby_search && ui->parent_lobby_search->visible) {
                        ui->ExitLobbySearch();
                    } else {
                        co::detach(ui->ExitToMainMenu());
                    }
                }
            }
#if OPENBR_AUTO_PLAY
            {
                static const std::string swkbdScenario = [] {
                    std::ifstream f("/vol/content/survey-data/scenario.txt");
                    std::string s;
                    std::getline(f, s);
                    return s;
                }();
                if (swkbdScenario == "mp-swkbd" && lobbyUiPtr) {
                    static int swStep = 0;
                    static int swFrames = 0;
                    ++swFrames;
                    if (swStep == 0 && lobbyUiPtr->ui_parent_lobby_home && lobbyUiPtr->ui_parent_lobby_home->visible
                            && lobbyUiPtr->cursor && lobbyUiPtr->cursor->cursor_visible && swFrames > 20) {
                        const bool opened = mpNameKeyboard.open(
                            0, WiiUAccountManager::get().mpPlayerDisplayName(0), "Player 1", 24, localization::locale);
                        WHBLogPrintf("[SWKBD check] open=%d", opened ? 1 : 0);
                        swStep = opened ? 1 : 99;
                        swFrames = 0;
                    } else if (swStep == 1 && swFrames == 35) {
                        WHBLogPrintf("[SWKBD check] visible frames rendered");
#ifdef __WIIU__
                        nn::swkbd::SetInputFormString(u"\u0418\u0433\u0440\u043e\u043a 1");
                        const char16_t* s16 = nn::swkbd::GetInputFormString();
                        const std::string readBack = s16 ? "ok" : "null";
                        WHBLogPrintf("[SWKBD check] set string readBack=%s", readBack.c_str());
#endif
                        mpNameKeyboard.shutdown();
                        WiiUAccountManager::get().setMpPlayerCustomName(0, "\xD0\x98\xD0\xB3\xD1\x80\xD0\xBE\xD0\xBA 1");
                        WiiUAccountManager::get().setMpPlayerCustomName(1, "\xD0\x98\xD0\xB3\xD1\x80\xD0\xBE\xD0\xBA 1");
                        mp_runtime::syncOfflineLobbyFromAccounts();
                        lobbyUiPtr->UpdatePlayerList();
                        swStep = 2;
                        swFrames = 0;
                    } else if (swStep == 2 && swFrames == 25) {
                        const std::string n0 = lobbyUiPtr->array_members.size() > 0 && lobbyUiPtr->array_members[0] ? lobbyUiPtr->array_members[0]->text : "";
                        const std::string n1 = lobbyUiPtr->array_members.size() > 1 && lobbyUiPtr->array_members[1] ? lobbyUiPtr->array_members[1]->text : "";
                        const bool ok = (n0 == "\xD0\x98\xD0\xB3\xD1\x80\xD0\xBE\xD0\xBA 1" && n1 == "\xD0\x98\xD0\xB3\xD1\x80\xD0\xBE\xD0\xBA 1");
                        WHBLogPrintf("[SWKBD check] PASS=%d n0='%s' n1='%s'", ok ? 1 : 0, n0.c_str(), n1.c_str());
                        swStep = 3;
                    }
                }
            }
#endif
        } else {
            hoveredLobbyPlayerSlot = -1;
        }
        if (activeLayoutName == "mp_main.layout") {
            GlobalVariables.controllerEnabled = false;
            // B closes the in-game pause menu on the screen of the player who opened it.
            if (GlobalSteam.pause_owner_screen >= 0
                    && input.getPlayerState(GlobalSteam.pause_owner_screen).isJustPressed(ACTION_BACK)) {
                if (auto* ownerProps = mp_runtime::localPlayerProps(GlobalSteam.pause_owner_screen)) {
                    if (ownerProps->intermediary && ownerProps->intermediary->ingame_lobby_ui
                            && ownerProps->intermediary->ingame_lobby_ui->viewing_ui) {
                        ownerProps->intermediary->intermed_properties = ownerProps;
                        if (ownerProps->mouse_raycast) ownerProps->mouse_raycast->SetMouseRaycast(true);
                        ownerProps->intermediary->ingame_lobby_ui->ToggleUI();
                        GlobalSteam.pause_owner_screen = -1;
                    }
                }
            }
        }

        if (!swkbdBlocksInput && !mpNameKeyboard.isActive()) {
            if (activeLayoutName == "heaven.layout" || activeLayoutName == "mp_lobby.layout"
                    || (kMigrateRoundFlow && activeLayoutName == "main.layout")) {
                originalUiInput.pointer(sceneManager.currentScene.get(), inp.cursorPos, inp.pointerPrimaryDown || (inp.isPressed(ACTION_CONFIRM) && !translatedControllerActive()));
                if (!OpenBRGlobal.pointer_controls) for (const char* action : {"ui_left", "ui_right", "ui_up", "ui_down"})
                    if (input.isActionJustPressed(action)) originalUiInput.action(sceneManager.currentScene.get(), action);
            } else if (activeLayoutName == "mp_main.layout") {
                static bool wasMpPauseOpen = false;
                if (GlobalSteam.pause_owner_screen >= 0) {
                    const int owner = GlobalSteam.pause_owner_screen;
                    const InputState& ownerInp = input.getPlayerState(owner);
                    originalUiInput.pointer(sceneManager.currentScene.get(), ownerInp.cursorPos,
                                            ownerInp.pointerPrimaryDown || ownerInp.isPressed(ACTION_CONFIRM));
                    wasMpPauseOpen = true;
                } else if (wasMpPauseOpen) {
                    originalUiInput.reset();
                    wasMpPauseOpen = false;
                }
            }
        }
        // Phase 3 (guarded): input events + _process for the translated managers.
        if (kEnableManagerRuntime) {
            g_managerInputRouter.pointerEnabled =
                !swkbdBlocksInput && !mpNameKeyboard.isActive() && (
                (kUseTranslatedSignature && phase == AppPhase::SIGNATURE)
                || activeLayoutName == "heaven.layout"
                || activeLayoutName == "mp_lobby.layout"
                || activeLayoutName == "mp_main.layout"
                || (kMigrateRoundFlow && activeLayoutName == "main.layout"));
            if (!swkbdBlocksInput && !mpNameKeyboard.isActive()) {
                if (mp_runtime::isDualScreenMatchActive(activeLayoutName)) {
                    g_managerInputRouter.dispatchDualPlayer(g_managerRuntime, input);
                } else {
                    g_managerInputRouter.dispatch(g_managerRuntime, inp, input);
                }
                if ((activeLayoutName == "main.layout" || activeLayoutName == "heaven.layout" || activeLayoutName == "mp_lobby.layout")
                        && translatedControllerActive() && input.isActionJustPressed("ui_accept"))
                    originalUiInput.action(sceneManager.currentScene.get(), "ui_accept");
            }
            frame_events::process.emit();
            deferred_calls::flush();
            const OSTime tMgr0 = OSGetTime();
            g_managerRuntime.tick(dt);
            perfUpdSplit[0] += double(OSTicksToMicroseconds(OSGetTime() - tMgr0)) / 1000.0;
#if OPENBR_AUTO_START
            if (activeLayoutName=="main.layout") advanceEndingFixture(dt);
#endif
#if OPENBR_AUTO_PLAY
            if (activeLayoutName == "main.layout" || activeLayoutName == "heaven.layout") advanceGameplaySurvey(dt);
            advanceLobbyUiSurvey(dt, activeLayoutName, menu);
            advanceMultiplayerSurvey(dt, activeLayoutName, menu);
#endif
        }

        // Signature-flip bridge: the translated machine sets hasSignedWaiver on the
        // shared PlayerData at put-away start. Sync globals, let the put-away
        // animation finish (~2.1 s), then resume the hand-written gameplay loop
        // (the translated round continuation is parked by gd_round_flow_migrated()).
        if (!kMigrateRoundFlow && kUseTranslatedSignature && kEnableManagerRuntime
                && phase == AppPhase::SIGNATURE && !signatureFlipBridged
                && g_managerRuntime.sharedPlayerData
                && playerDataHasSignedWaiver(g_managerRuntime.sharedPlayerData)) {
            signatureFlipBridged = true;
            Signature* sig = translatedSignature();
            const std::string typedName = sig ? sig->fullstring : std::string();
            GlobalVars::get().hasSignedWaiver = true;
            GlobalVars::get().playerName = typedName.empty() ? "PLAYER" : (" " + typedName);
            saveManager.saveToDisk(GlobalVars::get(), &input);
            WHBLogPrintf("[SigFlip] waiver signed as '%s' — bridging to gameplay in 2.6 s",
                         typedName.c_str());
            timerQueue.createOneShot(2.6f, [&]() {
                WHBLogPrintf("[SigFlip] handing off to hand-written gameplay loop");
                beginGameplayLoop(false);
            });
        }
        fpsLogFrames += 1;
        if (OSTicksToMilliseconds(now - fpsLogTicks) >= 2000) {
            const float sec = static_cast<float>(OSTicksToMicroseconds(now - fpsLogTicks)) / 1000000.0f;
            const float fps = (sec > 0.0f) ? (fpsLogFrames / sec) : 0.0f;
            WHBLogPrintf("Runtime FPS: %.2f (phase=%d, sceneInstances=%d)", fps, static_cast<int>(phase), static_cast<int>(loadedLayout.instances.size()));
            if (perfFrames) WHBLogPrintf("[Perf] ms update=%.2f page_wait=%.2f render=%.2f present=%.2f max_draws=%u",
                perfUpdate/perfFrames,perfWait/perfFrames,perfRender/perfFrames,perfPresent/perfFrames,perfMaxDraws);
            if (perfFrames) WHBLogPrintf("[Render CPU] ms refresh=%.2f batch=%.2f collect=%.2f draw=%.2f labels=%.2f uiTV=%.2f drc=%.2f",
                perfScene[0]/perfFrames,perfScene[1]/perfFrames,perfScene[2]/perfFrames,perfScene[3]/perfFrames,
                perfScene[4]/perfFrames,perfScene[5]/perfFrames,perfScene[6]/perfFrames);
            if (perfFrames) WHBLogPrintf("[Update CPU] ms mgr=%.2f scene=%.2f ap=%.2f sync=%.2f",
                perfUpdSplit[0]/perfFrames,perfUpdSplit[1]/perfFrames,perfUpdSplit[2]/perfFrames,perfUpdSplit[3]/perfFrames);
            if (perfFrames) WHBLogPrintf("[Frame budget] target_fps=30 frames=%u missed_35_5ms=%u worst_ms=%.2f update_max=%.2f render_max=%.2f",
                perfFrames,perfMissedFrames,perfWorstFrame,perfWorstUpdate,perfWorstRender);
            perfMissedFrames=0; perfWorstFrame=perfWorstUpdate=perfWorstRender=0;
            perfScene.fill(0); perfUpdSplit.fill(0);
            perfUpdate=perfWait=perfRender=perfPresent=0; perfFrames=perfMaxDraws=0;
            debugLogCheckpoint();
            fpsLogTicks = now;
            fpsLogFrames = 0;
        }
        if (!kMigrateRoundFlow || activeLayoutName == "menu.layout") {
            cameraManager.process(dt);
            cameraShaker.process(dt);
            shotgunShaker.process(dt);
            textShaker.process(dt);
            bpmLightLoop.update(autoplayRuntime, dt);
        }

        // --- Апдейт ---
        const OSTime tScn0 = OSGetTime();
        switch (phase) {
            case AppPhase::MENU:
                menu.process(dt);
                menu.handleInput(inp);
                sceneManager.update(dt);
                break;
            case AppPhase::INTRO:
                introFlowSequence.update(dt);
                handleIntroInput(inp);
                sceneManager.update(dt);
                break;
            case AppPhase::SIGNATURE:
                signatureSequence.update(dt);
                updateSignatureButtonPresses(dt);
                handleSignatureInput(inp);
                updateSignatureMarkerBlink(dt);
                sceneManager.update(dt);
                break;
            case AppPhase::GAME:
                if (!kMigrateRoundFlow) {
                    game.update(dt);
                    game.handleInput(inp);
                    hud.setCursorPos(inp.cursorPos);
                    hud.process(dt);
                }
                sceneManager.update(dt);
                break;
            case AppPhase::HEAVEN:
            case AppPhase::DEATH:
                if (activeLayoutName == "main.layout") {
                    resultScreen.process(dt);
                    resultScreen.handleInput(inp);
                }
                sceneManager.update(dt);
                break;
        }
        const OSTime tAp0 = OSGetTime();
        perfUpdSplit[1] += double(OSTicksToMicroseconds(tAp0 - tScn0)) / 1000.0;
        traceDoor("before animation");
        autoplayRuntime.process(dt);
        traceDoor("after animation");
        perfUpdSplit[2] += double(OSTicksToMicroseconds(OSGetTime() - tAp0)) / 1000.0;
        // Phase 2 diagnostic (POST-autoplay = the pose actually rendered). If pos
        // matches the animation key (idle≈-171.6,7.32,6.41) the camera animation IS
        // applied; if it stays at the socket base (≈-117.5,7.32,0.02) it is NOT.
        if (phase == AppPhase::INTRO && sceneManager.activeCamera) {
            static uint32_t introLogN = 0;
            if ((introLogN++ % 30u) == 0u) {
                const Mat4 cw = sceneManager.activeCamera->getGlobalTransform();
                const char* anim = "none";
                if (autoplayRuntime.isPlaying(introAnimatorPath, "camera idle bathroom")) anim = "idle";
                else if (autoplayRuntime.isPlaying(introAnimatorPath, "camera exit bathroom")) anim = "exit";
                else if (autoplayRuntime.isPlaying(introAnimatorPath, "camera enter backroom")) anim = "enter";
                debugLogPrintf("[IntroCam2] pos=(%.2f %.2f %.2f) fwd=(%.2f %.2f %.2f) prompt=%d anim=%s",
                    cw.m[12], cw.m[13], cw.m[14],
                    -cw.m[8], -cw.m[9], -cw.m[10],
                    static_cast<int>(introPrompt), anim);
            }
        }
        audio.update();
        deferred_calls::flush();
        timerQueue.update(dt, frame_clock::real_delta, [] { return g_app && g_app->isPaused(); });
        co::drainDeferredDestroy();
        traceDoor("after timers");
        const OSTime tSync0 = OSGetTime();
        g_managerRuntime.synchronizeScripts();
        sceneManager.synchronizeAllProperties();
#if OPENBR_AUTO_PLAY
        static unsigned storageAuditFrames=0;
        static bool storageAuditFailed=false;
        if(!storageAuditFailed && ++storageAuditFrames%60==0 && !auditSurfaceStorage(sceneManager.currentScene.get())) {
            storageAuditFailed=true;debugLogCheckpoint(true);
        }
#endif
        perfUpdSplit[3] += double(OSTicksToMicroseconds(OSGetTime() - tSync0)) / 1000.0;
        // Advance the screen-grade brightness tweens (Phase C reveal/revival fades).
        gfx.updatePostAnimations(dt);
        // Blood splatter on dealer death (HP charges depleted that round).
        if (phase == AppPhase::GAME && !kMigrateRoundFlow) {
            const int dHP = game.dealerHP();
            // Dealer took a live hit (HP decreased): DeathManager.Kill("dealer") cinematic —
            // knockback + crushed face + crash SFX. (Blood only when charges hit 0, below.)
            if (prevDealerHP > 0 && dHP < prevDealerHP) {
                autoplayRuntime.playAnimation(
                    "dealer model parent/animator_dealer parent", "dealer fly away", true);
                swapDealerToCrushed();
                if (sfxDealerCrash >= 0) {
                    timerQueue.createOneShot(0.4f, [&]() { audio.playSFX(sfxDealerCrash); });
                }
            }
            if (prevDealerHP > 0 && dHP == 0 && !blood.active) {
                blood.active = true; blood.t = 0.0f;
                if (sfxBloodSplatter >= 0) audio.playSFX(sfxBloodSplatter);
            }
            prevDealerHP = dHP;
            // Round/batch music change (each batch = its own track; crossfade on advance).
            const int bi = game.round.currentBatchIndex;
            if (bi != prevBatchIndex) {
                GlobalVars::get().currentBatchIndex = std::clamp(bi, 0, 2);
                loadMainTrackForCurrentBatch(800);
                prevBatchIndex = bi;
            }
        }
        if (blood.active) { blood.t += dt; if (blood.t > 3.6f) blood.active = false; }
        // Promote async-loaded texture pixel buffers into GX2Textures.
        // Must run on main thread (GX2 API is not thread-safe).
        // If any textures were promoted, mark static batches dirty so the next
        // renderTV() rebuilds them to replace placeholder draws with real textures.
        if (gfx.textureCache.updateStreaming()) {
            sceneManager.markStaticBatchesDirty();
        }

        // Godot visibility_range_end (HLOD distance cull) is now applied PER MESH in the
        // renderer (SceneManager::collectMeshes) from each node's visibilityRangeEnd
        // (exported per mesh_instance). That correctly hides the backroom/club — and the
        // tilted Cube_120_CLUB blockout — during the bathroom intro by EACH mesh's own
        // camera distance, instead of the coarse room-root test that wrongly kept the
        // far-but-near-its-parent blockout visible.

        static unsigned cachedFrameNodesGen = ~0u;
        static std::vector<Node*> cachedEnvNodes;
        static Node* cachedOpenglPostNode = nullptr;
        static Node* cachedPosterNode = nullptr;
        static Node* cachedCigSmokeNode = nullptr;
        static Node* cachedMuzzleSmokeNode = nullptr;
        static Node* cachedChamberSmokeNode = nullptr;
        static Node* cachedLobbyGrainNode = nullptr;
        static Node* cachedLobbyBleedNode = nullptr;
        if (cachedFrameNodesGen != sceneLoadGeneration) {
            cachedFrameNodesGen = sceneLoadGeneration;
            cachedEnvNodes.clear();
            for (const auto& entry : loadedLayout.environments) {
                if(entry.path.starts_with("__environment_resources/"))continue;
                cachedEnvNodes.push_back(sceneManager.getNode(entry.path));
            }
            cachedOpenglPostNode = sceneManager.getNode("Camera/post processing/opengl post processing");
            cachedPosterNode = sceneManager.getNode("Camera/post processing/posterization test");
            if (!cachedPosterNode) cachedPosterNode = sceneManager.getNode("post processing/posterization");
            cachedCigSmokeNode = sceneManager.currentScene ? sceneManager.currentScene->getNode("smoking dude/particle_smoking dude") : nullptr;
            cachedMuzzleSmokeNode = sceneManager.currentScene ? sceneManager.currentScene->getNode("tabletop parent/shotgun main parent/particle_smoke muzzle") : nullptr;
            cachedChamberSmokeNode = sceneManager.currentScene ? sceneManager.currentScene->getNode("tabletop parent/shotgun main parent/particle_smoke chamber") : nullptr;
            cachedLobbyGrainNode = sceneManager.currentScene ? sceneManager.currentScene->getNode("ui/vhs grain/rect vhs grain") : nullptr;
            cachedLobbyBleedNode = sceneManager.currentScene ? sceneManager.currentScene->getNode("ui/vhs bleed/rect vhs bleed") : nullptr;
        }
        static unsigned loggedDoorExitGen = ~0u;
        static uint8_t loggedDoorStage = 0u;
        if (loggedDoorExitGen != sceneLoadGeneration) {
            loggedDoorStage = 0u;
        }
        if (activeLayoutName == "main.layout") {
            const float exitT = autoplayRuntime.currentAnimationTime(introAnimatorPath, "camera exit bathroom");
            if (exitT >= 0.0f) {
                if (loggedDoorExitGen != sceneLoadGeneration) {
                    loggedDoorExitGen = sceneLoadGeneration;
                    loggedDoorStage = 1u;
                    debugLogPrintf("[Door] autoplay -> camera exit bathroom frame=%u", gfx.getFrameCount());
                } else if (loggedDoorStage == 1u && exitT >= 1.35f) {
                    loggedDoorStage = 2u;
                    debugLogPrintf("[Door] exit t=%.2f frame=%u draws=%u", exitT, gfx.getFrameCount(), gfx.getDrawCallCount());
                } else if (loggedDoorStage == 2u && exitT >= 1.50f) {
                    loggedDoorStage = 3u;
                    debugLogPrintf("[Door] exit t=%.2f (post-kick) frame=%u", exitT, gfx.getFrameCount());
                } else if (loggedDoorStage == 3u && exitT >= 1.80f) {
                    loggedDoorStage = 4u;
                    debugLogPrintf("[Door] exit t=%.2f (post-lpf) frame=%u", exitT, gfx.getFrameCount());
                }
            } else if (loggedDoorExitGen == sceneLoadGeneration && loggedDoorStage > 0u && loggedDoorStage < 5u) {
                loggedDoorStage = 5u;
                debugLogPrintf("[Door] exit bathroom finished frame=%u", gfx.getFrameCount());
            }
        }

        if (activeLayoutName != "menu.layout") for (Node* node : cachedEnvNodes) {
            if (node && node->environment) {
                const auto& environment = *node->environment;
                gfx.setEnvBrightness(environment.adjustment_enabled ? environment.adjustment_brightness : 1);
                gfx.setEnvContrast(environment.adjustment_enabled ? environment.adjustment_contrast : 1);
                gfx.setEnvSaturation(environment.adjustment_enabled ? environment.adjustment_saturation : 1);
                gfx.setSceneClearColor(environment.background_color);
                gfx.setSceneFog(environment.fog_enabled, environment.fog_light_color,
                    environment.fog_light_energy, environment.fog_density, environment.fog_height,
                    environment.fog_height_density, sceneManager.activeCamera ? sceneManager.activeCamera->globalPosition() : Vec3{});
            }
        }
        // --- Рендер (GX2 hardware path) ---
        // Compute camera matrices from active camera each frame.
        Mat4 viewMat  = Mat4::identity();
        Mat4 projMat  = Mat4::identity();
        if (sceneManager.activeCamera) {
            viewMat = sceneManager.activeCamera->getViewMatrix();
            projMat = sceneManager.activeCamera->getProjectionMatrix(GX2Renderer::kTVAspect);
        }

        // First-frame diagnostics: log render target sizes, viewport, and projection.
        if (gfx.getFrameCount() == 0) {
            gfx.logFirstFrameDiagnostics(g_debugLog);

            // Log camera and projection values so we can verify the view setup.
            if (sceneManager.activeCamera) {
                // Camera world position from its global transform column-3.
                const Mat4 camWorld = sceneManager.activeCamera->getGlobalTransform();
                debugLogPrintf("[Cam] world pos=(%.3f %.3f %.3f) fov=%.2f near=%.3f far=%.1f",
                    camWorld.m[12], camWorld.m[13], camWorld.m[14],
                    sceneManager.activeCamera->fov,
                    sceneManager.activeCamera->nearClip,
                    sceneManager.activeCamera->farClip);
                // Projection: m[0]=x-scale, m[5]=y-scale, m[11]=-1 (perspective w),
                //             m[14]=depth-bias.  Expected: m[5]≈1.963 for FOV=54°.
                debugLogPrintf("[Proj] m[0]=%.4f m[5]=%.4f m[10]=%.4f m[11]=%.4f m[14]=%.4f",
                    projMat.m[0], projMat.m[5], projMat.m[10],
                    projMat.m[11], projMat.m[14]);
                // View matrix translation (encodes camera-to-world inverse).
                debugLogPrintf("[View] tx=%.3f ty=%.3f tz=%.3f",
                    viewMat.m[12], viewMat.m[13], viewMat.m[14]);
            }
        }

        const auto visibleInTree = [](Node* node) {
            if (!node) return false;
            for (; node; node=node->parent) if (!node->visible) return false;
            return true;
        };
        const bool sourceGrade = kMigrateRoundFlow && activeLayoutName != "menu.layout";
        gfx.setSourceEnvironmentGrade(sourceGrade && !GlobalVariables.using_gl);
        gfx.setVignetteEnabled(!sourceGrade || visibleInTree(cachedOpenglPostNode));
        if (sourceGrade) {
            gfx.setPosterizeEnabled(visibleInTree(cachedPosterNode));
        } else gfx.setPosterizeEnabled(true);

        // Screen-space post-processing (grade + posterization) is active in EVERY GL
        // scene — PipelineManager makes the "opengl post processing" overlay visible for
        // the menu too, so the menu is graded as well (matching the original).
        gfx.setPostEnabled(true);
        // Use full configured 3D render resolution (default 1280x720 TV + 854x480 DRC;
        // overrideable via SD:/openbr_render.cfg) in both SP and dual-screen MP.
        gfx.setSceneViewportSize(renderQuality.width(), renderQuality.height());
        gfx.setDrcViewportSize(GX2Renderer::kDRCWidth, GX2Renderer::kDRCHeight);

        const OSTime perfUpdateEnd=OSGetTime();
        const float kickProbeTime=activeLayoutName=="main.layout" ? autoplayRuntime.currentAnimationTime(introAnimatorPath,"camera exit bathroom") : -1.f;
        const bool probeInitial=gpuProbeEnabled && activeLayoutName=="main.layout" && gpuProbedGeneration!=sceneLoadGeneration;
        if(probeInitial) {gpuProbedGeneration=sceneLoadGeneration;gpuProbedKick=-1;}
        const int kickProbeStep=kickProbeTime>=1.78f ? 3 : (kickProbeTime>=1.65f ? 2 : (kickProbeTime>=1.48f ? 1 : (kickProbeTime>=1.4f ? 0 : -1)));
        const bool probeKick=gpuProbeEnabled && activeLayoutName=="main.layout" && kickProbeStep>gpuProbedKick;
        if(probeKick) gpuProbedKick=kickProbeStep;
        gfx.setGpuValidation(probeInitial || probeKick);
        if(probeInitial || probeKick) {debugLogPrintf("[GPU validation] begin frame=%u initial=%d kick=%.3f",gfx.getFrameCount(),probeInitial,kickProbeTime);debugLogCheckpoint(true);}
        traceDoor("before GPU wait");
        network_diagnostics::checkpoint(network_diagnostics::WaitGPU,gfx.getFrameCount(),"gx2_begin");
        gfx.beginFrame();
        if(gfx.gpuFaulted()) {debugLogCheckpoint(true);gfx.resetFaultedGpuForExit();break;}
        traceDoor("after GPU wait");
        network_diagnostics::setDetail("tex_promote");
        if (gfx.textureCache.prepareDrawRequests()) sceneManager.markStaticBatchesDirty();
        // Promote at most 1 Core-2 background-decoded texture (<= 1 MB) per frame
        // right after beginFrame() to avoid 100+ ms GPU drain stalls during intro.
        if (gfx.textureCache.promoteBackgroundTextures(gfx.resourceFrameSlot(), 1, 1024u * 1024u)) {
            sceneManager.markStaticBatchesDirty();
        }
        if(gfx.textureCache.hasTransferFailure()) {
            debugLogPrintf("[GPU fault] texture promotion failed; exiting before drawing incomplete resources");
            debugLogCheckpoint(true);gfx.resetFaultedGpuForExit();break;
        }
        if(!gfx.validateGpuStage("frame start / texture uploads")) {debugLogCheckpoint(true);gfx.resetFaultedGpuForExit();break;}
        const OSTime perfRenderBegin=OSGetTime();
        // Rare, explicitly enabled hardware measurements. Complete each submitted
        // stage before sampling; ordinary frames retain the fully pipelined path.
        const bool profileGpu=(gpuProfileOnce || (gpuProfileEnabled && gfx.getFrameCount()%480==240)) && !probeInitial && !probeKick;
        OSTime gpuStageStart=OSGetTime();
        auto measureGpuStage=[&](const char* name) {
            if(!profileGpu)return;
            const bool retired=gx2DrainCompleted();const auto now=OSGetTime();
            debugLogPrintf("[GPU stage] scene=%s stage=%s wall_ms=%.3f retired=%d",activeLayoutName.c_str(),name,
                double(OSTicksToMicroseconds(now-gpuStageStart))/1000.0,retired);
            gpuStageStart=OSGetTime();
        };
        if(profileGpu){gx2DrainCompleted();gpuStageStart=OSGetTime();}

        // ── TV 3D scene ──────────────────────────────────────────────────────
        const bool dualScreenMP = mp_runtime::isDualScreenMatchActive(activeLayoutName);
        Mat4 tvViewMat = viewMat;
        Mat4 tvProjMat = projMat;
        if (dualScreenMP) {
            mp_runtime::applyScreenPerspective(0);
            if (Node* tvCam = mp_runtime::resolveScreenCamera(sceneManager.currentScene.get(), 0)) {
                mp_runtime::buildCameraMatrices(tvCam, GX2Renderer::kTVAspect, tvViewMat, tvProjMat);
            }
        }
        applySceneLighting(sceneManager, loadedLayout);
        static const OSTime shaderTimeOrigin=OSGetTime();
        auto drawSceneSky = [&](const Mat4& view, const Mat4& projection) {
            // Inside the enclosed MP club room (once the exterior street intro ends and
            // before outro), walls/ceiling cover 100% of both seated cameras; skip the
            // 29.9 KB procedural sky shader & GX2Invalidate stalls completely indoors.
            if (dualScreenMP && activeCinematicCamera(sceneManager.currentScene.get()) == nullptr) {
                return;
            }
            for (Node* node : cachedEnvNodes) if(node && node->environment) {
                const auto& env=*node->environment;
                if(env.background_mode == 2 && env.sky_texture=="@source_mp_sky") {
                    if(Node* sun=sceneManager.currentScene->getNode("light parent/light_exterior sun")) {
                        const auto pose=sun->getGlobalTransformCached();
                        // Godot SkyRD supplies the light basis +Z, not the light-ray -Z.
                        const Vec3 direction=Vec3{pose.m[8],pose.m[9],pose.m[10]}.normalize();
                        static bool loggedSky=false;
                        if(!loggedSky) { loggedSky=true; WHBLogPrintf("[MP Sky] source shader energy=%.3f sun=(%.3f,%.3f,%.3f) camera_forward=(%.3f,%.3f,%.3f)",env.sky_energy,direction.x,direction.y,direction.z,-view.m[2],-view.m[6],-view.m[10]); }
                        gfx.drawProceduralSky(view,projection,env.sky_energy,env.tonemap_exposure,env.sky_rotation,
                            direction,float(OSTicksToMilliseconds(OSGetTime()-shaderTimeOrigin))*.001f);
                    }
                } else if (env.background_mode == 2 && !env.sky_texture.empty())
                    gfx.drawSky(gfx.textureCache.getOrLoad(env.sky_texture),view,projection,env.sky_energy,env.tonemap_exposure,env.sky_rotation);
            }
        };
        sceneManager.drawSkyBackground=drawSceneSky;
        network_diagnostics::checkpoint(network_diagnostics::TV3D,gfx.getFrameCount());
        gfx.beginSceneTV();
        if (!gfx.isHwDepthActive()) drawSceneSky(tvViewMat,tvProjMat);
        Node* tvCamera = dualScreenMP ? mp_runtime::resolveScreenCamera(sceneManager.currentScene.get(),0) : nullptr;
        sceneManager.renderTV(tvViewMat, tvProjMat, tvCamera ? tvCamera->fov : -1.0f,
                              tvCamera ? 0.05f : 0.0f, tvCamera ? 4000.0f : 0.0f);
        if(!gfx.validateGpuStage("TV 3D and labels")) {debugLogCheckpoint(true);gfx.resetFaultedGpuForExit();break;}

        // Particles (SP cigarette/lighter/muzzle/chamber smoke, Heaven particles, MP muzzle
        // smoke & blood splatters): update simulation ONCE per frame, then render into TV
        // and (in dual-screen MP) DRC offscreen buffers so post grading applies to both.
        auto updateAllParticles = [&]() {
            if (phase == AppPhase::MENU || !sceneManager.currentScene) return;
            if (Node* smokeNode = cachedCigSmokeNode) {
                if (smokeNode->visible && smokeNode->emitting) {
                    if (!cigaretteSmokeConfigured) {
                        configureCigaretteSmoke();
                        cigaretteSmoke.setEmitting(true);
                        cigaretteSmokeConfigured = true;
                    }
                    cigaretteSmoke.setEmitterTransform(smokeNode->getGlobalTransformCached());
                    cigaretteSmoke.update(dt);
                } else if (cigaretteSmokeConfigured && !cigaretteSmoke.empty()) {
                    cigaretteSmoke.setEmitting(false);
                    cigaretteSmoke.update(dt);
                }
            }
            if (muzzleSmokeConfigured && !muzzleSmoke.empty()) {
                if (Node* mz = cachedMuzzleSmokeNode) muzzleSmoke.setEmitterTransform(mz->getGlobalTransformCached());
                muzzleSmoke.update(dt);
            }
            if (chamberSmokeConfigured && !chamberSmoke.empty()) {
                if (Node* ch = cachedChamberSmokeNode) chamberSmoke.setEmitterTransform(ch->getGlobalTransformCached());
                chamberSmoke.update(dt);
            }
            for (auto& ap : autoSceneParticles) {
                if (!ap) continue;
                const bool alive = !ap->lifetime.expired() && ap->node != nullptr;
                if (alive) {
                    const bool nodeVis = visibleInTree(ap->node);
                    const bool wantEmit = nodeVis && ap->node->emitting;
                    if (wantEmit && !ap->wasEmitting) {
                        ap->sys.setEmitterTransform(ap->node->getGlobalTransformCached());
                        ap->sys.setEmitting(true);
                        ap->hadEmitted = true;
                    } else if (!wantEmit && ap->wasEmitting) {
                        ap->sys.setEmitting(false);
                    }
                    ap->wasEmitting = wantEmit;
                    if (wantEmit || !ap->sys.empty()) {
                        ap->sys.setEmitterTransform(ap->node->getGlobalTransformCached());
                        ap->sys.update(dt);
                    }
                    if (ap->oneShot && ap->hadEmitted && ap->sys.empty() &&
                        ap->autoFreeRoot && !ap->autoFreeLifetime.expired()) {
                        ap->autoFreeRoot->queueFree();
                        ap->autoFreeRoot = nullptr;
                    }
                } else if (!ap->sys.empty()) {
                    ap->sys.setEmitting(false);
                    ap->wasEmitting = false;
                    ap->sys.update(dt);
                }
            }
            autoSceneParticles.erase(std::remove_if(autoSceneParticles.begin(), autoSceneParticles.end(),
                [](const std::unique_ptr<AutoParticleEntry>& ap) {
                    return !ap || (ap->lifetime.expired() && ap->sys.empty());
                }), autoSceneParticles.end());
        };
        auto renderAllParticles = [&](const Mat4& view, const Mat4& proj, int viewIdx) {
            if (phase == AppPhase::MENU || !sceneManager.currentScene) return;
            const Mat4 vp = mat4_multiply(proj, view);
            const Vec3 camR = {view.m[0], view.m[4], view.m[8]};
            const Vec3 camU = {view.m[1], view.m[5], view.m[9]};
            auto evalParticleLit = [&](const Vec3& pos, const Vec3& norm, const Vec3& albedo) {
                return sceneManager.evaluatePointLighting(pos, norm, albedo, 0xFFFFFFFFu);
            };
            if (cachedCigSmokeNode && cigaretteSmokeConfigured && !cigaretteSmoke.empty()) {
                cigaretteSmoke.render(gfx, view, vp, camR, camU, viewIdx, evalParticleLit);
            }
            if (muzzleSmokeConfigured && !muzzleSmoke.empty()) {
                muzzleSmoke.render(gfx, view, vp, camR, camU, viewIdx, evalParticleLit);
            }
            if (chamberSmokeConfigured && !chamberSmoke.empty()) {
                chamberSmoke.render(gfx, view, vp, camR, camU, viewIdx, evalParticleLit);
            }
            for (auto& ap : autoSceneParticles) {
                if (!ap || ap->sys.empty()) continue;
                const bool alive = !ap->lifetime.expired() && ap->node != nullptr;
                if (alive && !ap->node->isRenderVisible()) continue;
                ap->sys.render(gfx, view, vp, camR, camU, viewIdx, evalParticleLit);
            }
        };
        updateAllParticles();
        renderAllParticles(tvViewMat, tvProjMat, 0);

        gfx.endSceneTV();
        measureGpuStage("TV 3D");

        // In mp_lobby, snapshot the ungraded TV 3D offscreen target into postColor_[1]
        // BEFORE applyLobbyCanvas(0) reuses postColor_[0] as scratch, so DRC never
        // re-renders the 3D lobby scene.
        if (activeLayoutName == "mp_lobby.layout" && gfx.postActive()) {
            gfx.snapshotPostTVToDRC();
        }

        // Grade the offscreen scene into the TV scan buffer before the UI draws on top.
        const float baseEnvSat = gfx.envSaturation();
        if (dualScreenMP && GlobalSteam.screen_saturation[0] >= 0.0f) {
            gfx.setEnvSaturation(GlobalSteam.screen_saturation[0]);
        }
        network_diagnostics::checkpoint(network_diagnostics::TVPost,gfx.getFrameCount());
        gfx.setLightCas(dualScreenMP);
        gfx.resolvePostTV();
        gfx.setLightCas(false);
        measureGpuStage("TV post/CAS");
        if (dualScreenMP) gfx.setEnvSaturation(baseEnvSat);

        // ── TV UI overlay ────────────────────────────────────────────────────
        const OSTime perfUiBegin=OSGetTime();
        network_diagnostics::checkpoint(network_diagnostics::TVUI,gfx.getFrameCount());
        gfx.beginUITV();
        sceneManager.renderUiTV();
        // Per-phase HUD/menu overlays drawn into UI pass
        switch (phase) {
            case AppPhase::MENU:
                menu.render();   // REQUIRES: menu.render() uses gfx.drawUI* calls
                break;
            case AppPhase::INTRO:
                break;
            case AppPhase::SIGNATURE:
                break;
            case AppPhase::GAME:
                if (!kMigrateRoundFlow) hud.render();
                break;
            case AppPhase::HEAVEN:
            case AppPhase::DEATH:
                if (activeLayoutName == "main.layout") resultScreen.render();
                break;
        }
        renderBloodOverlay();   // dealer-death blood splatter over the HUD


        auto applyLobbyCanvas = [&](int display) {
            if (activeLayoutName != "mp_lobby.layout" || !sceneManager.currentScene) return;
            Node* grain = cachedLobbyGrainNode;
            Node* bleed = cachedLobbyBleedNode;
            if (grain) gfx.applyLobbyEffects(display,canvasShaderTime,grain->vhsResolution,
                grain->vhsIntensity,grain->vhsTransparency,
                bleed && bleed->visible && bleed->parent && bleed->parent->visible,
                grain->visible && grain->parent && grain->parent->visible);
        };
        applyLobbyCanvas(0);
        if (dualScreenMP) {
            if (mp_runtime::isPlayerCursorVisible(0)) renderTranslatedCursor(input.getPlayerState(0).cursorPos, true, 0);
        } else if (activeLayoutName == "menu.layout" && phase == AppPhase::MENU
                && !menu.isViewingIntro() && !menu.isInputLocked()) {
            renderMenuCursor(inp.cursorPos, menu.isPointerHovering());
        } else if (kEnableManagerRuntime && activeLayoutName != "menu.layout"
                && !mpNameKeyboard.isActive()
                && translatedCursorVisible()
                && (kMigrateRoundFlow || phase == AppPhase::HEAVEN || phase == AppPhase::SIGNATURE || isMultiplayerLayout(activeLayoutName))) {
            renderTranslatedCursor(inp.cursorPos,isMultiplayerLayout(activeLayoutName));
        }
        gfx.endUITV();
        if (dualScreenMP) {
            // Kick Latte GPU on TV 3D+CAS+UI immediately so it overlaps in parallel
            // while Espresso Core 1 collects and submits the GamePad DRC pass.
            gfx.flush();
        }
        measureGpuStage("TV UI");

        const OSTime perfDrcBegin=OSGetTime();
        network_diagnostics::checkpoint(network_diagnostics::DRC3D,gfx.getFrameCount());

        // ── DRC (GamePad) ────────────────────────────────────────────────────
        if (dualScreenMP) {
            // Dual-screen local multiplayer: GamePad renders Player 2's OWN camera
            // & perspective independently at 854x480 with its own post-process resolve.
            // During the shared street intro (strictly before the cellar hatch split)
            // and outro, both displays view identical world poses, so DRC reuses TV's
            // already-rendered 3D scene buffer without a redundant second 3D pass.
            mp_runtime::applyScreenPerspective(1);
            Mat4 drcViewMat = viewMat;
            Mat4 drcProjMat = projMat;
            float drcFov = sceneManager.activeCamera ? sceneManager.activeCamera->fov : 60.0f;
            float drcNear = 0.05f;
            float drcFar = 4000.0f;
            uint32_t drcMask = sceneManager.activeCamera ? sceneManager.activeCamera->cullMask : 0xFFFFFFFFu;
            Node* drcCam = mp_runtime::resolveScreenCamera(sceneManager.currentScene.get(), 1);
            if (drcCam) {
                mp_runtime::buildCameraMatrices(drcCam, GX2Renderer::kDRCAspect, drcViewMat, drcProjMat);
                if (drcCam->fov > 1.0f) drcFov = drcCam->fov;
                if (auto* camNode = dynamic_cast<CameraNode*>(drcCam)) {
                    drcNear = camNode->nearClip;
                    drcFar = camNode->farClip;
                    drcMask = camNode->cullMask;
                }
            }
            bool reuseTvCinematic = false;
            if (gfx.postActive() && tvCamera && drcCam && activeCinematicCamera(sceneManager.currentScene.get()) != nullptr) {
                const float tvFovVal = (tvCamera->fov > 1.0f) ? tvCamera->fov : 60.0f;
                const float posDiff = std::fabs(tvViewMat.m[12] - drcViewMat.m[12])
                                    + std::fabs(tvViewMat.m[13] - drcViewMat.m[13])
                                    + std::fabs(tvViewMat.m[14] - drcViewMat.m[14]);
                const float rotDiff = std::fabs(tvViewMat.m[0] - drcViewMat.m[0])
                                    + std::fabs(tvViewMat.m[5] - drcViewMat.m[5])
                                    + std::fabs(tvViewMat.m[10] - drcViewMat.m[10])
                                    + std::fabs(tvViewMat.m[8] - drcViewMat.m[8])
                                    + std::fabs(tvViewMat.m[2] - drcViewMat.m[2]);
                reuseTvCinematic = (posDiff < 0.005f && rotDiff < 0.005f && std::fabs(tvFovVal - drcFov) < 0.05f);
            }
            if (reuseTvCinematic) {
                if (GlobalSteam.screen_saturation[1] >= 0.0f) {
                    gfx.setEnvSaturation(GlobalSteam.screen_saturation[1]);
                }
                gfx.beginDRCPass();
                gfx.resolvePostDRC();
                gfx.setEnvSaturation(baseEnvSat);
            } else {
                // Re-evaluate scene lights under P1's perspective so P1's FP item
                // lights (e.g. backlight_jammer, zippo, muzzle) illuminate DRC only.
                applySceneLighting(sceneManager, loadedLayout);
                gfx.beginSceneDRC();
                if (!gfx.isHwDepthActive()) drawSceneSky(drcViewMat,drcProjMat);
                sceneManager.renderDRCIndependent(drcViewMat, drcProjMat, drcFov, drcNear, drcFar, drcMask);
                renderAllParticles(drcViewMat, drcProjMat, 1);
                gfx.endSceneDRC();
                measureGpuStage("DRC 3D");
                if (gfx.postActive()) {
                    if (GlobalSteam.screen_saturation[1] >= 0.0f) {
                        gfx.setEnvSaturation(GlobalSteam.screen_saturation[1]);
                    }
                    gfx.resolvePostDRCIndependent();
                    gfx.setEnvSaturation(baseEnvSat);
                }
            }
        } else if (activeLayoutName == "mp_lobby.layout" && gfx.postActive()) {
            // Reuses the ungraded TV 3D snapshot in postColor_[1] (taken before
            // TV lobby VHS passes) — identical pixels without re-rendering 3D.
            gfx.beginDRCPass();
            gfx.resolvePostDRCIndependent();
        } else if (gfx.postActive()) {
            // Single-player / menu: GamePad reuses the TV's already-rendered 3D scene.
            gfx.beginDRCPass();
            gfx.resolvePostDRC();
        } else {
            gfx.beginSceneDRC();
            sceneManager.renderDRC(viewMat, projMat);
            gfx.endSceneDRC();
        }

        network_diagnostics::checkpoint(network_diagnostics::DRCPostUI,gfx.getFrameCount());
        gfx.beginUIDRC();
        sceneManager.renderUiDRC();
        // Mirror the same per-phase overlays as the TV pass so the GamePad
        // shows identical UI (buttons, HUD, result screen).
        switch (phase) {
            case AppPhase::MENU:
                menu.render();
                break;
            case AppPhase::INTRO:
                break;
            case AppPhase::SIGNATURE:
                break;
            case AppPhase::GAME:
                if (!kMigrateRoundFlow) hud.render();
                break;
            case AppPhase::HEAVEN:
            case AppPhase::DEATH:
                if (activeLayoutName == "main.layout") resultScreen.render();
                break;
        }
        renderBloodOverlay();

        applyLobbyCanvas(1);
        if (dualScreenMP) {
            if (mp_runtime::isPlayerCursorVisible(1)) renderTranslatedCursor(input.getPlayerState(1).cursorPos, true, 1);
            mp_runtime::applyScreenPerspective(0, /*applyViewPoses=*/false); // restore P0 default visibility without thrashing view poses right before clearViewPose()
        } else if (activeLayoutName == "menu.layout" && phase == AppPhase::MENU
                && !menu.isViewingIntro() && !menu.isInputLocked()) {
            renderMenuCursor(inp.cursorPos, menu.isPointerHovering());
        } else if (kEnableManagerRuntime && activeLayoutName != "menu.layout"
                && !mpNameKeyboard.isActive()
                && translatedCursorVisible()
                && (kMigrateRoundFlow || phase == AppPhase::HEAVEN || phase == AppPhase::SIGNATURE || isMultiplayerLayout(activeLayoutName))) {
            renderTranslatedCursor(inp.cursorPos,isMultiplayerLayout(activeLayoutName));
        }
        gfx.endUIDRC();
        measureGpuStage("DRC post/UI");
        g_managerRuntime.clearViewPose();

        const OSTime perfPresentBegin=OSGetTime();
        if(!gfx.validateGpuStage("post / UI before swap")) {debugLogCheckpoint(true);gfx.resetFaultedGpuForExit();break;}
        if(probeInitial || probeKick) {debugLogPrintf("[GPU validation] PASS sampled frame=%u draws=%u",gfx.getFrameCount(),gfx.getDrawCallCount());debugLogCheckpoint(true);}
        network_diagnostics::checkpoint(network_diagnostics::Present,gfx.getFrameCount(),"swap");
        gfx.endFrame();  // queued swap, flush and retirement timestamp
        network_diagnostics::recordGpuStatus();
        const OSTime perfEnd=OSGetTime();
        auto milliseconds=[](OSTime ticks){return double(OSTicksToMicroseconds(ticks))/1000.;};
        perfUpdate+=milliseconds(perfUpdateEnd-perfBegin);
        perfWait+=milliseconds(perfRenderBegin-perfUpdateEnd);
        perfRender+=milliseconds(perfPresentBegin-perfRenderBegin);
        perfPresent+=milliseconds(perfEnd-perfPresentBegin);
        for(unsigned i=0;i<5;++i) perfScene[i]+=sceneManager.renderCpuMS[i];
        perfScene[5]+=milliseconds(perfDrcBegin-perfUiBegin);
        perfScene[6]+=milliseconds(perfPresentBegin-perfDrcBegin);
        const double frameMS=milliseconds(perfEnd-perfBegin);
        if(network_diagnostics::state().started) {
            static OSTime lastTelemetry=0,lastMemory=0;static double peak=0;peak=std::max(peak,frameMS);
            if(OSTicksToMilliseconds(perfEnd-lastTelemetry)>=250) {
                const auto& ns = network_diagnostics::state();
                const uint32_t pending = ns.gpuPending.load(std::memory_order_relaxed);
                const auto pmc = network_diagnostics::sampleCore1Pmc();
                if (pmc.valid) {
                    const double ipc = pmc.cycles > 0 ? double(pmc.instructions) / double(pmc.cycles) : 0.0;
                    debugLogPrintf("[Telemetry] frame=%u scene=%s frame_ms=%.3f peak_ms=%.3f update_ms=%.3f wait_ms=%.3f render_ms=%.3f present_ms=%.3f refresh_ms=%.3f collect_ms=%.3f draw_ms=%.3f drc_ms=%.3f draws=%u ui=%u gpu_pending=%u swaps=%u flips=%u pmc_mode=%d cycles=%u inst=%u ipc=%.3f pmc3=%u pmc4=%u dropped=%u",
                        gfx.getFrameCount(),activeLayoutName.c_str(),frameMS,peak,milliseconds(perfUpdateEnd-perfBegin),milliseconds(perfRenderBegin-perfUpdateEnd),
                        milliseconds(perfPresentBegin-perfRenderBegin),milliseconds(perfEnd-perfPresentBegin),
                        sceneManager.renderCpuMS[0],sceneManager.renderCpuMS[2],sceneManager.renderCpuMS[3],milliseconds(perfPresentBegin-perfDrcBegin),
                        gfx.getDrawCallCount(),gfx.getUIDrawCallCount(),pending,
                        ns.swapCount.load(std::memory_order_relaxed),ns.flipCount.load(std::memory_order_relaxed),
                        pmc.mode,pmc.cycles,pmc.instructions,ipc,pmc.pmc3,pmc.pmc4,ns.dropped.load(std::memory_order_relaxed));
                } else {
                    debugLogPrintf("[Telemetry] frame=%u scene=%s frame_ms=%.3f peak_ms=%.3f update_ms=%.3f wait_ms=%.3f render_ms=%.3f present_ms=%.3f refresh_ms=%.3f collect_ms=%.3f draw_ms=%.3f drc_ms=%.3f draws=%u ui=%u gpu_pending=%u swaps=%u flips=%u dropped=%u",
                        gfx.getFrameCount(),activeLayoutName.c_str(),frameMS,peak,milliseconds(perfUpdateEnd-perfBegin),milliseconds(perfRenderBegin-perfUpdateEnd),
                        milliseconds(perfPresentBegin-perfRenderBegin),milliseconds(perfEnd-perfPresentBegin),
                        sceneManager.renderCpuMS[0],sceneManager.renderCpuMS[2],sceneManager.renderCpuMS[3],milliseconds(perfPresentBegin-perfDrcBegin),
                        gfx.getDrawCallCount(),gfx.getUIDrawCallCount(),pending,
                        ns.swapCount.load(std::memory_order_relaxed),ns.flipCount.load(std::memory_order_relaxed),
                        ns.dropped.load(std::memory_order_relaxed));
                }
                peak=0;lastTelemetry=perfEnd;
            }
            if(OSTicksToMilliseconds(perfEnd-lastMemory)>=2000) {logMem2Usage("live");lastMemory=perfEnd;}
        }
        perfWorstFrame=std::max(perfWorstFrame,frameMS);
        perfWorstUpdate=std::max(perfWorstUpdate,milliseconds(perfUpdateEnd-perfBegin));
        perfWorstRender=std::max(perfWorstRender,milliseconds(perfPresentBegin-perfRenderBegin));
        if (frameMS>35.5) ++perfMissedFrames;
        if (frameMS>40 && OSTicksToMilliseconds(perfEnd-lastSlowFrameLog)>1000) {
            debugLogPrintf("[Slow frame] scene=%s frame=%u total_ms=%.2f update=%.2f wait=%.2f render=%.2f present=%.2f draws=%u ui=%u",
                activeLayoutName.c_str(),gfx.getFrameCount(),frameMS,
                milliseconds(perfUpdateEnd-perfBegin),milliseconds(perfRenderBegin-perfUpdateEnd),
                milliseconds(perfPresentBegin-perfRenderBegin),milliseconds(perfEnd-perfPresentBegin),
                gfx.getDrawCallCount(),gfx.getUIDrawCallCount());
            lastSlowFrameLog=perfEnd;
        }
        ++perfFrames; perfMaxDraws=std::max(perfMaxDraws,gfx.getDrawCallCount());
        (void)loadGenerationBefore;

        if (gfx.getFrameCount() <= 3) {
            debugLogPrintf("[Draw] frame=%u scene=%u ui=%u phase=%d",
                gfx.getFrameCount(),
                gfx.getDrawCallCount(),
                gfx.getUIDrawCallCount(),
                static_cast<int>(phase));
        }

    }

    // ── Return to the Wii U Menu ──────────────────────────────────────────────
    // CRITICAL WUT/ProcUI contract: the FIRST time WHBProcIsRunning() observes
    // PROCUI_STATUS_EXITING, it immediately calls ProcUIShutdown() and returns
    // FALSE. Never call WHBProcIsRunning() again after it returns FALSE, or
    // ProcUIProcessMessages(TRUE) blocks forever on a shut-down ProcUI and leaves
    // the Wii U Menu loading screen spinning indefinitely!
    //
    // If the loop ended because of an in-app quit (SDL_QUIT / menu Exit) while
    // whbRunning is still true (ProcUI still active in foreground), flush saves
    // first, explicitly request the Wii U Menu via SYSLaunchMenu(), and pump
    // WHBProcIsRunning() until it transitions through RELEASE_FOREGROUND ->
    // EXITING and calls ProcUIShutdown().
    mpNameKeyboard.shutdown();
    gfx.onOverlayTV = nullptr;
    gfx.onOverlayDRC = nullptr;
    if (whbRunning) {
        saveManager.saveToDisk(GlobalVars::get(), &input);
        deferred_files::flush();
        debugLogPrintf("Exit: in-app quit -> SYSLaunchMenu(); draining ProcUI");
        debugLogCheckpoint(true);
        SYSLaunchMenu();
        while ((whbRunning = (WHBProcIsRunning() != 0))) {
            // Let ProcUI drive the foreground-release / exit transition to the menu.
        }
        debugLogPrintf("Exit: ProcUI drained, OS granted exit");
    }

    // ── Завершение ───────────────────────────────────────────
    debugLogPrintf("Shutdown begin: frame=%u isRunning=%u requestExit=%u whbRunningNow=%u",
        gfx.getFrameCount(),
        isRunning ? 1u : 0u,
        requestExit ? 1u : 0u,
        whbRunning ? 1u : 0u);
    // Tear down scene/managers BEFORE GX2/WHBProc shutdown so no destructors touch
    // GPU/scene/OS state after main() returns. Note: foreground has already been
    // released by ProcUI, so gfx.shutdown() must NOT call GX2DrawDone() or touch MEM1.
    timerQueue.clear();
    autoplayRuntime.clear();
    if (kEnableManagerRuntime) {
        g_managerRuntime.reset();
        g_scenePicking.clear();
    }
    sceneManager.releaseGPUResourcesForSceneSwitch();
    sceneManager.currentScene.reset();
    prefabMeshes.clear();
    prefabLayouts.clear();
    prefabAutoplaySets.clear();
    prefabSkins.clear();
    debugLogPrintf("Shutdown: scene/managers done");

    uiRend.shutdown();
    debugLogPrintf("Shutdown: uiRend done");
    audio.shutdown();   // stop Core 2 worker + AXQuit() + free all PCM buffers
    debugLogPrintf("Shutdown: audio done");
    network_diagnostics::setGx2Active(false);
    gfx.shutdown();     // stop texture workers + WHBGfxShutdown() (no GX2DrawDone after release)
    debugLogPrintf("Shutdown: gfx (WHBGfx) done");
    // Close all OBPK AssetPack FILE* handles before __fini_wut_devoptab unmounts FS.
    content::AssetPackRegistry::instance().closeAll();
    saveManager.saveToDisk(GlobalVars::get(), &input);
    debugLogPrintf("Shutdown: deferred saves %s", deferred_files::shutdown() ? "committed" : "FAILED");
    SDL_Quit();
    debugLogPrintf("Shutdown: SDL_Quit done; calling WHBProcShutdown next");
    network_diagnostics::checkpoint(network_diagnostics::Shutdown, gfx.getFrameCount());
    network_diagnostics::shutdown();
    debugLogClose();
    WHBLogCafeDeinit();
    WHBProcShutdown();  // finalise ProcUI last
    return 0;
}
