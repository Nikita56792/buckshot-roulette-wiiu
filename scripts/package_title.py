#!/usr/bin/env python3
"""Create Wii U title layout (code/content/meta) for Cemu/Wii U."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
import shutil
import struct
import subprocess
import time
import wave
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.signal import resample_poly
from math import gcd
import xml.etree.ElementTree as ET


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Package Buckshot Roulette Wii U title layout")
    parser.add_argument("--build-dir", default="ports/wiiu/build", help="CMake build directory")
    parser.add_argument("--target", default="openbr_wiiu", help="RPX target basename")
    parser.add_argument("--title-name", default="OpenBuckshotRoulette_WiiU", help="Title folder name")
    parser.add_argument("--title-id", default="000500001337B001", help="16 hex digit Wii U title id")
    parser.add_argument("--product-code", default="WUP-P-OBR0", help="meta.xml product code")
    parser.add_argument("--long-name", default="Buckshot Roulette", help="meta.xml long title name")
    parser.add_argument("--short-name", default="Buckshot Roulette", help="meta.xml short title name")
    parser.add_argument("--assets-dir", default="ports/wiiu/content/assets", help="Runtime assets directory")
    parser.add_argument("--scenes-dir", default="ports/wiiu/content/scenes", help="Runtime scenes/layout directory")
    parser.add_argument("--shaders-dir", default="ports/wiiu/content/shaders", help="Compiled GX2 shader directory")
    parser.add_argument("--fonts-dir", default="fonts", help="Original Godot font resource directory")
    parser.add_argument("--bundle", default="ports/wiiu/content/wiiu_content_bundle.txt", help="Bundle file path")
    parser.add_argument("--font", default="content/ui/font.bmp", help="Bitmap UI font path")
    parser.add_argument("--icon-image", default="title-logo.jpg", help="Source image for meta/iconTex.tga")
    parser.add_argument("--boot-image", default="wall.png", help="Source image for meta/bootTvTex.tga and meta/bootDrcTex.tga")
    parser.add_argument("--boot-sound", default="logo-music.WAV", help="WAV file to convert to meta/bootSound.btsnd (stereo PCM16 BE 48 kHz)")
    parser.add_argument("--boot-seconds", type=float, default=20.0, help="Boot jingle duration, at most 20 seconds")
    return parser.parse_args()


def ensure_bundle(bundle_path: Path, assets_dir: Path, project_root: Path) -> None:
    bundle_path.parent.mkdir(parents=True, exist_ok=True)
    if bundle_path.exists():
        return

    mesh_files = sorted((assets_dir / "meshes").glob("*.mesh")) if (assets_dir / "meshes").exists() else []
    tex_files = sorted((assets_dir / "textures").glob("*.png")) if (assets_dir / "textures").exists() else []
    audio_files = sorted((assets_dir / "audio").rglob("*.wav")) if (assets_dir / "audio").exists() else []

    payload = {
        "version": 2,
        "generated_at_unix": int(time.time()),
        "stats": {
            "meshes": len(mesh_files),
            "textures": len(tex_files),
            "audio": len(audio_files),
        },
        "assets_root": assets_dir.relative_to(project_root).as_posix(),
    }
    bundle_path.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")


PACKAGING = Path(__file__).resolve().parents[2] / "ports/wiiu/packaging"
TITLE_VERSION = 48


def render_console_xml(template: str, path: Path, values: dict[str, str]) -> None:
    """Preserve the complete schema from the console-tested Subnautica template."""
    root = ET.parse(PACKAGING / template).getroot()
    for name, value in values.items():
        field = root.find(name)
        if field is None:
            raise ValueError(f"Console XML template is missing {name}")
        field.text = value
    ET.indent(root, space="  ")
    ET.ElementTree(root).write(path, encoding="utf-8", xml_declaration=True)
    with path.open("ab") as output:
        output.write(b"\n")


def write_app_xml(path: Path, title_id: str) -> None:
    render_console_xml("app.xml.in", path, {
        "title_id": title_id,
        "title_version": f"{TITLE_VERSION:04X}",
        "os_mask": "0" * 64,
    })


def write_cos_xml(path: Path, rpx_name: str = "game.rpx") -> None:
    render_console_xml("cos.xml.in", path, {"argstr": rpx_name})


def write_meta_xml(path: Path, title_id: str, product_code: str, long_name: str, short_name: str) -> None:
    values = {
        "title_id": title_id,
        "title_version": str(TITLE_VERSION),
        "product_code": product_code,
        "common_save_size": "0000000000800000",
        "account_save_size": "0000000000800000",
    }
    for language in ("ja", "en", "fr", "de", "it", "es", "zhs", "ko", "nl", "pt", "ru", "zht"):
        values[f"longname_{language}"] = long_name
        values[f"shortname_{language}"] = short_name
        values[f"publisher_{language}"] = "Open Source"
    render_console_xml("meta.xml.in", path, values)


def resize_cover(image: Image.Image, width: int, height: int) -> Image.Image:
    src_w, src_h = image.size
    src_aspect = src_w / src_h
    dst_aspect = width / height

    if src_aspect > dst_aspect:
        crop_w = round(src_h * dst_aspect)
        crop_h = src_h
        left = (src_w - crop_w) // 2
        top = 0
    else:
        crop_w = src_w
        crop_h = round(src_w / dst_aspect)
        left = 0
        top = (src_h - crop_h) // 2

    cropped = image.crop((left, top, left + crop_w, top + crop_h))
    return cropped.resize((width, height), Image.Resampling.LANCZOS)


def resize_contain(image: Image.Image, width: int, height: int) -> Image.Image:
    contained = image.copy()
    contained.thumbnail((width, height), Image.Resampling.LANCZOS)
    canvas = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    left = (width - contained.width) // 2
    top = (height - contained.height) // 2
    canvas.paste(contained, (left, top))
    return canvas


def write_tga_from_source(source_path: Path, output_path: Path, width: int, height: int, *, mode: str = "cover", alpha: bool = True) -> None:
    with Image.open(source_path) as source:
        converted = source.convert("RGBA")
        if mode == "contain":
            resized = resize_contain(converted, width, height)
        else:
            resized = resize_cover(converted, width, height)
        # Uncompressed TGA 2.0, bottom-left origin. TV/DRC are RGB24;
        # icon/corner logo are BGRA32 (matching the working console package).
        resized = resized.convert("RGBA" if alpha else "RGB")
        header = struct.pack("<BBBHHBHHHHBB", 0, 0, 2, 0, 0, 0, 0, 0,
                             width, height, 32 if alpha else 24, 8 if alpha else 0)
        pixels = resized.tobytes("raw", "BGRA" if alpha else "BGR", 0, -1)
        output_path.write_bytes(header + pixels + b"\0" * 8 + b"TRUEVISION-XFILE.\0")


def convert_wav_to_btsnd(wav_path: Path, btsnd_path: Path, seconds: float = 8.0) -> None:
    """Convert a WAV file to Wii U bootSound.btsnd format.

    Eight-byte BE version/loop header + interleaved PCM16BE stereo @ 48000 Hz.
    Same version=2, loop_start=0 format as the working Subnautica package.
    Reference decoder: https://github.com/vgmstream/vgmstream/blob/master/src/meta/btsnd.c
    """
    TARGET_RATE = 48000
    if not 0 < seconds <= 20: raise ValueError("BTSND must contain 0 < duration <= 20 seconds")

    with wave.open(str(wav_path), "rb") as wf:
        n_ch    = wf.getnchannels()
        sw      = wf.getsampwidth()
        in_rate = wf.getframerate()
        n_frm   = wf.getnframes()
        raw     = wf.readframes(min(n_frm, round(seconds * in_rate)))

    if sw != 2:
        raise SystemExit(f"[btsnd] {wav_path.name}: expected 16-bit PCM, got {sw*8}-bit")
    if n_ch not in (1, 2): raise ValueError("Boot WAV must be mono or stereo")

    # Decode to float32 numpy array, shape (n_frames, n_channels)
    samples = np.frombuffer(raw, dtype="<i2").astype(np.float32)
    samples = samples.reshape(-1, n_ch)

    # Upmix mono → stereo
    if n_ch == 1:
        samples = np.column_stack([samples, samples])
        n_ch = 2

    # Resample to TARGET_RATE using polyphase filter (best quality)
    if in_rate != TARGET_RATE:
        g   = gcd(in_rate, TARGET_RATE)
        up  = TARGET_RATE // g
        down = in_rate   // g
        left  = resample_poly(samples[:, 0], up, down)
        right = resample_poly(samples[:, 1], up, down)
        samples = np.column_stack([left, right])

    # Short fades prevent a click at the boundaries of the selected intro.
    samples = samples[:round(seconds * TARGET_RATE)]
    fade = min(round(.25 * TARGET_RATE), len(samples) // 2)
    if fade:
        samples[:fade] *= np.linspace(0, 1, fade)[:, None]
        samples[-fade:] *= np.linspace(1, 0, fade)[:, None]
    # Clip and convert to int16, then to big-endian bytes
    samples = np.clip(samples, -32768, 32767).astype(np.int16)
    # samples layout: (n_frames, 2) interleaved L/R
    interleaved = samples.flatten()            # L0 R0 L1 R1 …
    be_bytes     = interleaved.astype(">i2").tobytes()

    btsnd_path.parent.mkdir(parents=True, exist_ok=True)
    btsnd_path.write_bytes(struct.pack(">II", 2, 0) + be_bytes)

    duration = len(interleaved) // 2 / TARGET_RATE
    print(f"[btsnd] {wav_path.name} ({in_rate} Hz) → {btsnd_path.name}  "
          f"{duration:.2f}s  {len(interleaved)//2} frames @ {TARGET_RATE} Hz")


def copy_tree(src: Path, dst: Path) -> None:
    if not src.exists():
        return
    shutil.copytree(src, dst, dirs_exist_ok=True, ignore=shutil.ignore_patterns('.DS_Store', '._*', '__pycache__'))


def copy_scenes(src: Path, dst: Path) -> None:
    """Copy runtime scenes, omitting ASCII .layout/.autoplay when binary siblings exist."""
    if not src.exists():
        return
    dst.mkdir(parents=True, exist_ok=True)
    for item in sorted(src.iterdir()):
        if item.name in ('.DS_Store', '__pycache__') or item.name.startswith('._'):
            continue
        if item.is_dir():
            copy_tree(item, dst / item.name)
            continue
        suf = item.suffix.lower()
        if suf == ".layout" and item.with_suffix(".blayout").is_file():
            continue
        if suf == ".autoplay" and item.with_suffix(".bautoplay").is_file():
            continue
        shutil.copy2(item, dst / item.name)


def collect_referenced_audio_corpus(project_root: Path, scenes_dir: Path) -> str:
    """Build lowercased corpus of all scripts, scenes, resources, and Wii U C++ sources."""
    chunks: list[str] = []
    skip_parts = {".git", "releases", "build", "build_local", "__pycache__"}

    def add_file(p: Path) -> None:
        try:
            chunks.append(p.read_text(encoding="utf-8", errors="ignore").lower())
        except OSError:
            pass

    for ext in ("*.gd", "*.tscn", "*.tres"):
        for p in project_root.rglob(ext):
            if any(part in skip_parts or part.startswith("build") for part in p.relative_to(project_root).parts[:-1]):
                continue
            add_file(p)

    if scenes_dir.is_dir():
        for ext in ("*.layout", "*.autoplay"):
            for p in scenes_dir.glob(ext):
                add_file(p)
    res_dir = scenes_dir.parent / "resources"
    if res_dir.is_dir():
        for p in res_dir.rglob("*"):
            if p.is_file() and p.suffix.lower() not in (".bin", ".dat", ".gxt", ".r8"):
                add_file(p)
    src_dir = project_root / "ports/wiiu/src"
    if src_dir.is_dir():
        for ext in ("*.h", "*.cpp"):
            for p in src_dir.rglob(ext):
                add_file(p)
    return "\n".join(chunks)


def copy_compressed_audio(src_audio: Path, dst_audio: Path, project_root: Path, scenes_dir: Path) -> None:
    """Prune zero-reference WAVs and encode kept WAVs to 4-bit IMA-ADPCM with persistent host cache."""
    if not src_audio.is_dir():
        return
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        print("[package_title] WARNING: ffmpeg not found, copying uncompressed WAVs")
        copy_tree(src_audio, dst_audio)
        return

    corpus = collect_referenced_audio_corpus(project_root, scenes_dir)
    cache_dir = project_root / "tools/wiiu_port/build/audio_adpcm_cache"
    cache_dir.mkdir(parents=True, exist_ok=True)
    meta_path = cache_dir / "cache_index.json"
    cache_index: dict[str, list[int]] = {}
    if meta_path.is_file():
        try:
            cache_index = json.loads(meta_path.read_text(encoding="utf-8"))
        except Exception:
            cache_index = {}

    wav_files = sorted(p for p in src_audio.rglob("*") if p.is_file() and p.suffix.lower() == ".wav")
    kept: list[tuple[Path, Path]] = []
    skipped = 0
    for wav in wav_files:
        rel = wav.relative_to(src_audio)
        stem = wav.stem.lower()
        variants = {stem, stem.replace(" ", "_"), stem.replace("_", " ")}
        if any(v in corpus for v in variants):
            kept.append((wav, rel))
        else:
            skipped += 1

    to_encode: list[tuple[Path, Path, str, list[int]]] = []
    for wav, rel in kept:
        rel_key = rel.as_posix()
        st = wav.stat()
        sig = [int(st.st_size), int(st.st_mtime_ns)]
        cached = cache_dir / rel
        if not cached.is_file() or cache_index.get(rel_key) != sig:
            to_encode.append((wav, cached, rel_key, sig))

    def encode_one(job: tuple[Path, Path, str, list[int]]) -> tuple[str, list[int]]:
        src_p, dst_p, rel_key, sig = job
        dst_p.parent.mkdir(parents=True, exist_ok=True)
        tmp_p = dst_p.with_suffix(".ima.tmp.wav")
        subprocess.run(
            [ffmpeg, "-y", "-v", "error", "-i", str(src_p), "-c:a", "adpcm_ima_wav", str(tmp_p)],
            check=True,
        )
        # Keep original PCM16 for tiny <2 KB SFX where ADPCM block padding is slightly larger.
        if tmp_p.stat().st_size < src_p.stat().st_size:
            tmp_p.replace(dst_p)
        else:
            tmp_p.unlink(missing_ok=True)
            shutil.copy2(src_p, dst_p)
        return rel_key, sig

    if to_encode:
        print(f"[package_title] encoding {len(to_encode)} audio files to 4-bit IMA-ADPCM...", flush=True)
        with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 4)) as pool:
            for rel_key, sig in pool.map(encode_one, to_encode):
                cache_index[rel_key] = sig
        meta_path.write_text(json.dumps(cache_index, indent=2), encoding="utf-8")

    raw_bytes = 0
    out_bytes = 0
    for wav, rel in kept:
        cached = cache_dir / rel
        out_p = dst_audio / rel
        out_p.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(cached, out_p)
        raw_bytes += wav.stat().st_size
        out_bytes += out_p.stat().st_size

    # Copy any non-WAV files if present
    for other in sorted(p for p in src_audio.rglob("*") if p.is_file() and p.suffix.lower() != ".wav"):
        if other.name == ".DS_Store" or other.name.startswith("._"):
            continue
        rel = other.relative_to(src_audio)
        out_p = dst_audio / rel
        out_p.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(other, out_p)

    print(
        f"[package_title] audio: kept={len(kept)} pruned={skipped} "
        f"({raw_bytes / 1048576.0:.2f} MB -> {out_bytes / 1048576.0:.2f} MB IMA-ADPCM)",
        flush=True,
    )


def ensure_pruned_release_packs(project_root: Path, assets_dir: Path, scenes_dir: Path) -> Path:
    """Build or reuse cached pruned meshes.pack & textures.pack for lean Wii U title packaging."""
    import sys
    tools_dir = str(Path(__file__).resolve().parent)
    if tools_dir not in sys.path:
        sys.path.insert(0, tools_dir)
    import build_asset_packs

    cache_dir = project_root / "tools/wiiu_port/build/release_packs"
    cache_dir.mkdir(parents=True, exist_ok=True)
    sig_file = cache_dir / "signature.json"

    h = hashlib.sha256()
    for p in (
        project_root / "tools/wiiu_port/lz4_pack_helper.cpp",
        project_root / "tools/wiiu_port/build_asset_packs.py",
        assets_dir / "meshes.pack",
        assets_dir / "textures.pack",
    ):
        if p.is_file():
            st = p.stat()
            h.update(f"{p.name}:{st.st_size}:{st.st_mtime_ns}\n".encode())
    for p in sorted(scenes_dir.glob("*.layout")) + sorted(scenes_dir.glob("*.autoplay")):
        st = p.stat()
        h.update(f"{p.name}:{st.st_size}:{st.st_mtime_ns}\n".encode())
    for p in sorted((project_root / "ports/wiiu/src").rglob("*.h")) + sorted((project_root / "ports/wiiu/src").rglob("*.cpp")):
        st = p.stat()
        h.update(f"{p.relative_to(project_root)}:{st.st_size}:{st.st_mtime_ns}\n".encode())
    sig = h.hexdigest()

    need_build = True
    if sig_file.is_file() and (cache_dir / "meshes.pack").is_file() and (cache_dir / "textures.pack").is_file():
        try:
            if json.loads(sig_file.read_text(encoding="utf-8")).get("sha256") == sig:
                need_build = False
        except Exception:
            need_build = True

    if need_build:
        build_asset_packs.build_packs(
            assets_dir,
            scenes_dir,
            out_dir=cache_dir,
            prune_unreferenced=True,
            project_root=project_root,
            only_prunable=True,
        )
        sig_file.write_text(json.dumps({"sha256": sig}, indent=2), encoding="utf-8")
    return cache_dir


def copy_assets(src: Path, dst: Path, project_root: Path, scenes_dir: Path) -> None:
    """Copy runtime assets, using pruned release OBPK packs and IMA-ADPCM audio."""
    if not src.exists():
        return
    has_meshes_pack = (src / "meshes.pack").is_file()
    has_skins_pack = (src / "skins.pack").is_file()
    has_fonts_pack = (src / "fonts.pack").is_file()
    has_textures_pack = (src / "textures.pack").is_file()
    pruned_dir = (
        ensure_pruned_release_packs(project_root, src, scenes_dir)
        if (has_meshes_pack and has_textures_pack and (src / "meshes").is_dir() and (src / "textures").is_dir())
        else None
    )
    dst.mkdir(parents=True, exist_ok=True)
    for item in sorted(src.iterdir()):
        if item.name in ('.DS_Store', '__pycache__') or item.name.startswith('._'):
            continue
        target = dst / item.name
        if item.is_file():
            if pruned_dir and item.name in ("meshes.pack", "textures.pack") and (pruned_dir / item.name).is_file():
                shutil.copy2(pruned_dir / item.name, target)
            else:
                shutil.copy2(item, target)
            continue
        if item.name == "meshes" and has_meshes_pack:
            continue
        if item.name == "skins" and has_skins_pack:
            continue
        if item.name == "fonts":
            if has_fonts_pack:
                continue
            # Even without fonts.pack, omit unused 725 MB .tga font sheets (runtime uses .r8 + .fontatlas).
            shutil.copytree(item, target, dirs_exist_ok=True,
                            ignore=shutil.ignore_patterns('.DS_Store', '._*', '*.tga'))
            continue
        if item.name == "textures":
            if has_textures_pack:
                continue
            shutil.copytree(item, target, dirs_exist_ok=True,
                            ignore=shutil.ignore_patterns('.DS_Store', '._*', '*.png', '*.import'))
            continue
        if item.name == "audio":
            copy_compressed_audio(item, target, project_root, scenes_dir)
            continue
        copy_tree(item, target)


def copy_fonts(src: Path, dst: Path) -> None:
    if not src.exists():
        return

    allowed_suffixes = {".ttf", ".otf"}
    for font_path in src.rglob("*"):
        if not font_path.is_file():
            continue
        if font_path.suffix.lower() not in allowed_suffixes:
            continue
        relative_path = font_path.relative_to(src)
        target_path = dst / relative_path
        target_path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(font_path, target_path)


def main() -> None:
    args = parse_args()
    project_root = Path(__file__).resolve().parents[2]

    build_dir = (project_root / args.build_dir).resolve()
    assets_dir = (project_root / args.assets_dir).resolve()
    scenes_dir = (project_root / args.scenes_dir).resolve()
    shaders_dir = (project_root / args.shaders_dir).resolve()
    fonts_dir = (project_root / args.fonts_dir).resolve()
    bundle_path = (project_root / args.bundle).resolve()
    font_path = (project_root / args.font).resolve()
    icon_image_path = (project_root / args.icon_image).resolve()
    boot_image_path = (project_root / args.boot_image).resolve()
    boot_sound_path = (project_root / args.boot_sound).resolve()

    rpx_src = build_dir / f"{args.target}.rpx"
    if not rpx_src.exists():
        raise SystemExit(f"RPX not found: {rpx_src}")
    if not icon_image_path.exists():
        raise SystemExit(f"Icon source image not found: {icon_image_path}")
    if not boot_image_path.exists():
        raise SystemExit(f"Boot background image not found: {boot_image_path}")
    if not boot_sound_path.exists():
        raise SystemExit(f"Boot sound WAV not found: {boot_sound_path}")

    ensure_bundle(bundle_path, assets_dir, project_root)

    title_root = build_dir / "title" / args.title_name
    code_dir = title_root / "code"
    content_dir = title_root / "content"
    meta_dir = title_root / "meta"
    # Clean stale code/content files from previous builds (e.g., old RPX/RPL, removed duplicate audio/loose packs).
    if code_dir.exists():
        shutil.rmtree(code_dir)
    if content_dir.exists():
        shutil.rmtree(content_dir)
    code_dir.mkdir(parents=True, exist_ok=True)
    content_dir.mkdir(parents=True, exist_ok=True)
    meta_dir.mkdir(parents=True, exist_ok=True)

    title_id = args.title_id.upper()
    if len(title_id) != 16 or any(c not in '0123456789ABCDEF' for c in title_id):
        raise SystemExit("Title ID must contain exactly 16 hex digits")
    shutil.copy2(rpx_src, code_dir / "game.rpx")
    write_app_xml(code_dir / "app.xml", title_id)
    write_cos_xml(code_dir / "cos.xml", "game.rpx")

    copy_assets(assets_dir, content_dir / "assets", project_root, scenes_dir)
    copy_scenes(scenes_dir, content_dir / "scenes")
    copy_tree(scenes_dir.parent / "resources", content_dir / "resources")
    copy_tree(scenes_dir.parent / "localization", content_dir / "localization")
    copy_tree(shaders_dir, content_dir / "shaders")
    # Runtime uses pre-rasterized fonts.pack (.r8 + .fontatlas) and ui/font.bmp; raw .ttf/.otf (57.8 MB) are unused.
    shutil.copy2(bundle_path, content_dir / "wiiu_content_bundle.txt")

    # Omit glslcompiler.rpl (3.64 MB x 2) when all 26 offline precompiled native shaders are present.
    glslcompiler_rpl = shaders_dir.parent / "glslcompiler.rpl"
    has_native_shaders = (shaders_dir / "native-shaders.json").is_file()
    if glslcompiler_rpl.exists() and not has_native_shaders:
        shutil.copy2(glslcompiler_rpl, content_dir / "glslcompiler.rpl")
        shutil.copy2(glslcompiler_rpl, code_dir / "glslcompiler.rpl")

    if font_path.exists():
        (content_dir / "ui").mkdir(parents=True, exist_ok=True)
        shutil.copy2(font_path, content_dir / "ui" / "font.bmp")

    write_meta_xml(meta_dir / "meta.xml",
                   title_id,
                   args.product_code,
                   args.long_name,
                   args.short_name)
    write_tga_from_source(icon_image_path, meta_dir / "iconTex.tga", 128, 128)
    write_tga_from_source(boot_image_path, meta_dir / "bootTvTex.tga", 1280, 720, alpha=False)
    write_tga_from_source(boot_image_path, meta_dir / "bootDrcTex.tga", 854, 480, alpha=False)
    for filename in ("bootLogoTex.tga", "bootMovie.h264"):
        shutil.copy2(project_root / "ports/wiiu/packaging" / filename, meta_dir / filename)
    convert_wav_to_btsnd(boot_sound_path, meta_dir / "bootSound.btsnd", args.boot_seconds)

    # NUSPacker can exit successfully even when a macOS sidecar has no content rule.
    for junk in title_root.rglob('*'):
        if junk.is_file() and (junk.name == '.DS_Store' or junk.name.startswith('._')):
            junk.unlink()

    print(f"[package_title] title={title_root}")
    print(f"[package_title] rpx={code_dir / 'game.rpx'}")
    print(f"[package_title] bundle={content_dir / 'wiiu_content_bundle.txt'}")


if __name__ == "__main__":
    main()
