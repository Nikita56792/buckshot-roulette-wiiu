# Wii U Offline Dual-Screen Multiplayer Port

## Overview
Local dual-screen adaptation of OpenBuckshotRoulette's original multiplayer mode (`mp_lobby.tscn`, `mp_main.tscn`, all 92 MP GDScript managers, 160 MP audio assets, textures, prefabs, and fonts) adapted for **single-console offline 2-player local play on Wii U**:

- **Player 1 (TV — native 1920×1080 by default; optional 720p + AMD CAS)**: plays on the TV with a **Wii U Pro Controller**, **Wii Classic Controller / Classic Controller Pro**, or **Wii Remote + Nunchuk** via WUT `KPAD` (`WPADEnableURCC(1)`), with secondary SDL controller fallback for Cemu.
- **Player 2 (Wii U GamePad / DRC — 854×480)**: plays on the Wii U GamePad with its **own independent 3D camera, post-processing pass, FP/TP perspective, HUD, cursor, and touchscreen/VPAD controls**.

## Wii U System Users & Per-User Saves
- Enumerates Wii U system Mii profiles via `nn::act` (`ports/wiiu/src/core/wiiu_accounts.h`), adding a `Guest` profile fallback when only one console account exists.
- **Main Menu**: shows the active Wii U user/saves bar at bottom-left; press `L` / `R` to switch console user (automatically saves current profile and reloads saves from `/vol/external01/save/openbr[/u_<pid>]`).
- **MP Lobby (`mp_lobby.layout`)**: Steam/network-only controls are hidden; TV shows Player 1's status panel (`L` cycles TV user) and GamePad shows Player 2's status panel (`R` cycles GamePad user). Selection persists in `profile.cfg`.

## Independent Dual-Screen Runtime Architecture
- **Shared authoritative table + 2 independent `user_instance_main_1` player instances**:
  - In-process host validation & packet delivery (`MP_PacketManager`, `MP_MemberChecker`) replaces Steam P2P with zero network latency or desync.
  - Each player's `user_instance_main_1` prefab owns a private `AutoplayRuntime` so FP/TP hands, shotgun, briefcase, and item animations never collide.
  - Per-screen visibility (`mp_dual_screen_runtime.h::applyScreenPerspective`): TV renders P1 first-person + P2 third-person; GamePad renders P2 first-person + P1 third-person.
  - Parallel FP+TP animations trigger for shotgun pickup/shoot/drop/recoil, briefcase/items, item usage, death fall, and win briefcase so both displays see accurate perspectives.
  - **Per-device audio routing (`AXAudioEngine` / `AXSetVoiceDeviceMix`)**:
    - Music, room ambience, gunshots, and third-person world sounds route to **both TV and GamePad** (`AudioRoute::Both`).
    - Personal first-person sounds (FP item/shotgun foley, Burner Phone, defib, death glimpse, UI clicks) route exclusively to **TV** for Player 1 (`AudioRoute::TVOnly`) and **GamePad** for Player 2 (`AudioRoute::DRCOnly`).
    - Death audio mute and revive fade (`setDeviceGain`) apply only to the affected player's audio output.
  - **Per-screen death & pause isolation**: spectator greyscale (`screen_saturation[0/1]`) applies only to the dead player's display; in-game pause menu (`MP_IngameLobbyUI`) renders and accepts input only on the screen of the player who opened it (`pause_owner_screen`).
  - **UI Scaling**: MP scenes & prefabs are exported with `--scale-from-960` so Godot's 960×540 canvas UI (including viewblockers, lobby UI, match customization, and HUD) scales 4/3 uniformly to fill 1280×720 TV and 854×480 GamePad edge-to-edge.

## November 21 audit and corrections

- Resolve the authored `global camera` while the street-to-basement cinematic is current. Use its actual view for light selection and keep the exterior within the far clip.
- Export directional Moon/Sun nodes and the original 1500×1500 star panorama, including source energy and rotation. Render the sky behind opaque geometry using depth testing.
- Preserve exported Color values. The hit viewblocker was defaulting to opaque white because its exported black/transparent limits were not bound.
- Keep per-screen visibility separate from source `visible` state. The perspective switch no longer forces nested first-person defibrillators to appear before damage. Player UI is selected per display.
- Mirror first/third-person animation poses while executing shared gameplay method/audio events once. Both source shooting clips called the damage/ammo callback; this consumed two shells and skipped the empty-magazine boundary. Distinct secondary visual events remain active.
- Precompile all eight renderer and lobby shader pairs with pinned CafeGLSL 1.0.0-rc1 on the host. Runtime compilation with the old bundled compiler crashed during the native postprocess shader; verified GFDs avoid this path.
- Preserve exact weighted skinning for nearly rigid vertices. Transform-only skin pose versions avoid reskinning after visibility/material changes.
- Submit frames without WHB's unconditional final GX2DrawDone. Keep three-page timestamp fences and explicit scene teardown/resource retirement fences.

## Verification and limits

`completion/resume-mp-audit/` in the external working directory contains source captures, Cemu logs and regression reports. `final-mp` passed the menu/lobby/intro/gameplay test at forced native 1080p. Both players spawned with their initial defibrillator hidden; shell counts reached `3 → 2 → 1 → 0` and then the next shotgun load. This test validates event ordering and continued frames, not every item or match ending.

The host suite passed transpiler semantics, ASan/UBSan runtime checks, mirrored-animation callbacks, camera/lighting/Color exports, 153 skin surfaces (513,514 vertices), 2,786 mesh surfaces, 693 source curve samples and all 17 localization catalogs.

Steady portions of the Cemu MP run were approximately 60 FPS, with remaining loading/intro spikes. No real-console 60 FPS or five-second load guarantee is established by these emulator results. The captured SD performance log belongs to the older single-player Build 76 and must not be treated as a measurement of this multiplayer candidate.

Physical controller pairing, separate TV/GamePad audio, complete matches, all item combinations and sustained hardware frame pacing require console testing. Preserve the local multiplayer adapters in generated MP classes when regenerating source translations; they include offline routing and mirrored animation calls that are not present in the original network game.

## Build 78: lobby input and source effects

Pointer input retains source mouse filters without activating controller-only focus. Dynamic button aliases share Node storage. NinePatchRect/container geometry now feeds both rendering and hit testing; match customization clicks, round selection, save and return passed in Cemu. Source typewriter tracks and both lobby canvas shaders are translated, including animated VHS uniforms and the original noise image. Added controller/profile instruction panels were removed from both displays. See [the detailed verification report](PORT_UI_FIXES_2026_11_21.md).
