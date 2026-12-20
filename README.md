# buckshot-roulette-wiiu

Nintendo Wii U port integration layer for **Buckshot Roulette** (reference baseline: **Build 116**, Title ID `000500001337B001`).

This repository contains the game-specific C++20 glue, `CMakeLists.txt`, Wii U XML packaging templates, host verification/packaging scripts, and engineering notes. It combines with two companion repositories:

- **Transpiler & offline asset/shader pipeline**: [`gd2cpp-wiiu`](https://github.com/Nikita56792/gd2cpp-wiiu)
- **Native Wii U C++20 runtime engine**: [`cafe-gd-runtime`](https://github.com/Nikita56792/cafe-gd-runtime)
- **Gameplay Video**: [Buckshot Roulette Wii U port (YouTube)](https://www.youtube.com/watch?v=1WbnEluv--U)

## Gameplay Video

[![Buckshot Roulette Wii U port](https://img.youtube.com/vi/1WbnEluv--U/maxresdefault.jpg)](https://www.youtube.com/watch?v=1WbnEluv--U)

Watch on YouTube: [https://www.youtube.com/watch?v=1WbnEluv--U](https://www.youtube.com/watch?v=1WbnEluv--U)

## Architecture Overview

- **Target Hardware**: Nintendo Wii U (Cafe OS / devkitPro `devkitPPC` + `wut`, GX2 + AX DSP).
- **Title Metadata**: Application Title ID `000500001337B001` (custom homebrew application slot, configurable via `scripts/package_title.py`), packaging templates in `packaging/{app,cos,meta}.xml.in`.
- **Single-Player & Transpiled Logic**: Original Godot 4 scripts are transpiled via `gd2cpp-wiiu` into `src/generated/` (C++20 coroutines) and wired to the native scene tree in `src/main.cpp` alongside hand-written runtime helpers in `src/gameplay/`.
- **Local 1v1 TV + GamePad Mode**:
  - **TV (Display 0 / Player 1)** and **GamePad DRC (Display 1 / Player 2)** render independent camera perspectives (`mp_dual_screen_runtime.h` / `mp_view_visibility.h` in `cafe-gd-runtime`): each player sees their own first-person view and the opponent's third-person rig without leaking private UI or pause overlays across screens.
  - **Split Hardware Audio**: AX DSP routes shared room/world audio to `AudioRoute::Both`, Player 1 personal first-person / Burner Phone / UI cues to `AudioRoute::TVOnly`, and Player 2 personal cues to `AudioRoute::DRCOnly`.
  - **Split Input**: Supports GamePad (`VPAD` + touchscreen) for Player 2 and Wii Remote IR / Pro Controller / Classic Controller (`WPAD`/`KPAD`) for Player 1, plus `nn::swkbd` Unicode name entry.
- **Asset Packaging**: Offline build steps compile `.layout`/`.autoplay` scenes into big-endian `OBL1`/`OBA1` binaries, transcode audio to 4-bit IMA-ADPCM WAV (`0x0011`), compile 28 GX2 `.gsh` shader pairs via CafeGLSL `1.0.0-rc1`, and group assets into LZ4-compressed `OBPK` v2 packs to fit FAT32 (< 4 GiB per `.app` chunk) and minimize Wii U FSA syscall overhead.

## Repository Layout

```text
.
├── CMakeLists.txt                   # Wii U devkitPPC/WUT CMake build definition
├── src/
│   ├── main.cpp                     # Application entry point, ProcUI loop, scene/manager wiring
│   └── gameplay/                    # Hand-written C++ runtime helpers (dealer AI, shells, items, rounds, camera)
├── packaging/
│   ├── app.xml.in                   # Wii U code/app.xml template
│   ├── cos.xml.in                   # Wii U code/cos.xml template
│   └── meta.xml.in                  # Wii U meta/meta.xml template
├── scripts/
│   ├── build_local.sh               # Reproducible Ninja/CMake Wii U release build script
│   ├── check_host.sh                # Host-side C++20 and Python verification suite runner
│   ├── fix_local_mp_hover.py        # Post-fix utility for local dual-screen hover/focus bindings
│   ├── package_title.py             # Assembles code/content/meta Wii U title layout + OBPK packs
│   └── pack_console.py              # Validates title metadata and prepares console install output
└── docs/
    ├── MULTIPLAYER_WIIU.md          # Dual-screen local multiplayer design and per-display visibility notes
    ├── WIIU_PROCUI_EXIT_SOLUTION.md # Root-cause analysis for clean HOME Menu / EXIT shutdown
    └── wii_U-tech-specs.md          # Wii U Espresso/Latte/MEM1/MEM2 porting constraints reference
```

## Building From User-Supplied Game Assets

No game assets, transpiled scripts (`src/generated/`), boot media (`bootLogoTex.tga`, `bootMovie.h264`, icons, banners), or compiled binaries are distributed here. To build a playable `.rpx` / `.wuhb` / WUP-installable title from your own legal copy of Buckshot Roulette:

### 1. Prerequisites
- **devkitPro** with `devkitPPC`, `wut`, and `wuhbtool` (`DEVKITPRO=/opt/devkitpro`)
- **CMake >= 3.13**, **Ninja**, and a host C++20 compiler (`clang++` or `g++`)
- **Python 3.11+** with `Pillow` and `numpy`
- **FFmpeg** (for WAV / IMA-ADPCM audio conversion)
- **Godot 4** (headless binary for running `export_*.gd` scripts against your extracted Godot project)
- **CafeGLSL `1.0.0-rc1`** host compiler binary (`glslcompiler`)

### 2. Assemble the Workspace
Combine this repository with `cafe-gd-runtime`, `gd2cpp-wiiu`, and your extracted Buckshot Roulette Godot project root:

```text
workspace/
├── <user-supplied Buckshot Roulette Godot project: scripts/, scenes/, audio/, textures/, fonts/, ...>
├── tools/wiiu_port/           # contents of gd2cpp-wiiu + scripts/ from this repo
└── ports/wiiu/
    ├── CMakeLists.txt         # from this repo
    ├── packaging/             # *.xml.in from this repo + user-supplied bootLogoTex.tga / bootMovie.h264
    └── src/
        ├── main.cpp           # from this repo
        ├── gameplay/          # from this repo
        ├── audio/             # from cafe-gd-runtime
        ├── content/           # from cafe-gd-runtime
        ├── core/              # from cafe-gd-runtime
        ├── gfx/               # from cafe-gd-runtime
        ├── input/             # from cafe-gd-runtime
        ├── math/              # from cafe-gd-runtime
        ├── scene/             # from cafe-gd-runtime
        └── ui/                # from cafe-gd-runtime
```

### 3. Transpile Scripts and Convert Assets
Using `gd2cpp-wiiu` from the workspace root:

```bash
# 1. Transpile GDScript files into ports/wiiu/src/generated/ and generate manager_factory.{h,cpp}
python3 tools/wiiu_port/gd_to_cpp_transpiler.py --batch scripts/ --outdir ports/wiiu/src/generated/
bash tools/wiiu_port/postfix_generated.sh
python3 tools/wiiu_port/gen_manager_factory.py

# 2. Extract scenes, animations, localization, meshes, textures, fonts, and audio
python3 tools/wiiu_port/extract_main_layout.py
python3 tools/wiiu_port/extract_autoplay_animations.py
python3 tools/wiiu_port/export_localization.py
python3 tools/wiiu_port/convert_meshes.py
python3 tools/wiiu_port/convert_textures.py
python3 tools/wiiu_port/convert_audio.py
python3 tools/wiiu_port/build_font_atlases.py
python3 tools/wiiu_port/generate_bitmap_font.py --font path/to/font.ttf --output ports/wiiu/content/ui/font.bmp
# (Convert font.bmp to ports/wiiu/src/ui/font_embedded.cpp as kEmbeddedFontBmp / kEmbeddedFontBmp_len)

# 3. Compile binary scenes (OBL1 / OBA1) and precompile 28 GX2 shaders (.gsh)
python3 tools/wiiu_port/build_binary_scenes.py --scenes-dir ports/wiiu/content/scenes
python3 tools/wiiu_port/compile_cafeglsl.py \
    --compiler /path/to/cafeglsl/bin/glslcompiler \
    --source ports/wiiu/src/gfx/runtime_shader_sources.h \
    --cas-header ports/wiiu/src/gfx/runtime_post_source.h \
    --output ports/wiiu/content/shaders
```

### 4. Run Host Verification and Build Wii U Binary

```bash
# Run host unit/parity checks (transpiler, OBL1/OBA1, OBPK, IMA-ADPCM, GPU math parity)
bash tools/wiiu_port/check_host.sh

# Build Release .rpx and package Wii U title layout (code/content/meta + OBPK packs)
bash tools/wiiu_port/build_local.sh

# Validate console metadata before installing via NUSspli / WUP Installer GX2 or running in Cemu
python3 tools/wiiu_port/pack_console.py --help
```

## Known Limitations

- **No Online Multiplayer**: Steamworks / online lobby networking is intentionally stripped; multiplayer is strictly **local 1v1 dual-screen (TV + GamePad)** on a single Wii U console.
- **No Included Assets**: Boot logos, splash video (`bootLogoTex.tga`, `bootMovie.h264`), title icons, fonts, meshes, textures, audio, and game scripts must be provided from a legal copy of the game.
- **Third-Party Wii U Packing**: Generating encrypted `.app`/`.h3`/`.tik`/`.tmd` WUP install packages requires an external NUSPacker tool and your own Wii U common key; neither is included in this repository.

## Parhelio Links & Support

- **Website:** [parhelio.ru](https://parhelio.ru) (RU/CIS) · [global.parhelio.ru](https://global.parhelio.ru) (Global)
- **Gameplay Video:** [YouTube — Buckshot Roulette Wii U port](https://www.youtube.com/watch?v=1WbnEluv--U)
- **Documentation:** [Buckshot Roulette on Wii U (RU)](https://parhelio.ru/docs/games/buckshot-roulette/) · [EN](https://parhelio.ru/docs/en/games/buckshot-roulette/)
- **Parhelio Launcher (All-in-One BYOA):** [parhelio.ru/#launcher](https://parhelio.ru/#launcher) · [GitHub](https://github.com/Nikita56792/parhelio-launcher)
- **Standalone Wii U Builder (GUI & CLI):** [Nikita56792/parhelio-builders](https://github.com/Nikita56792/parhelio-builders)
- **Support / Donate:** [Boosty](https://boosty.to/parhelios/donate) · [ЮMoney](https://yoomoney.ru/to/4100119696403242)
- **Contact:** [help@parhelio.ru](mailto:help@parhelio.ru)

Independent project, not affiliated with Nintendo or original rights holders.

## Legal Notice

Buckshot Roulette is copyright Mike Klubnika / CRITICAL REFLEX. Nintendo Wii U is a trademark of Nintendo Co., Ltd. This project is an independent, unofficial technical port integration layer containing no copyrighted game assets, scripts, or proprietary Nintendo SDK files.

## License

Released under the **MIT License** — see [LICENSE](LICENSE).

This software is provided **"AS IS"**, without warranty of any kind, express or implied. In no event shall the authors or copyright holders be liable for any claim, damages, or other liability arising from its use.
