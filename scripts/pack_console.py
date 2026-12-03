#!/usr/bin/env python3
"""Validate, pack and independently decrypt/verify a Wii U install package.

Follows int.md and the local NUSPacker source. Console keys never enter logs.
Requires Pillow, numpy/scipy (title generator) and cryptography (verification).
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import xml.etree.ElementTree as ET

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes


def require(condition, message):
    if not condition:
        raise ValueError(message)


def validate_console_xml(title):
    """Validate the complete console schema, not just XML syntax and hashes.

    Templates are frozen copies of the user's console-tested Subnautica XMLs.
    A file can be packaged byte-perfectly and still be rejected by Cafe OS.
    """
    templates = Path(__file__).resolve().parents[2] / 'ports/wiiu/packaging'
    dynamic = {
        'app': {'title_id', 'title_version', 'os_mask'},
        'cos': {'argstr'},
        'meta': {'title_id', 'title_version', 'product_code', 'common_save_size',
                 'account_save_size'} |
                {f'{prefix}_{lang}' for prefix in ('longname','shortname','publisher')
                 for lang in ('ja','en','fr','de','it','es','zhs','ko','nl','pt','ru','zht')},
    }
    roots = {}
    for name, relative in (('app','code/app.xml'),('cos','code/cos.xml'),('meta','meta/meta.xml')):
        expected = ET.parse(templates / f'{name}.xml.in').getroot()
        actual = ET.parse(title / relative).getroot()
        def check_node(ref, node, path, mutable=False):
            require(node.tag == ref.tag and node.attrib == ref.attrib,
                    f'{relative}:{path}: console schema/type/length mismatch')
            require([child.tag for child in node] == [child.tag for child in ref],
                    f'{relative}:{path}: missing, duplicate or reordered console fields')
            kind = node.get('type')
            value = node.text.strip() if node.text else ''
            if kind == 'hexBinary':
                require(re.fullmatch('[0-9A-Fa-f]+', value) is not None and
                        len(value) == 2 * int(node.get('length')), f'{relative}:{path}: invalid hex')
            elif kind == 'unsignedInt':
                require(value.isascii() and value.isdecimal() and
                        0 <= int(value) < 2 ** (8 * int(node.get('length'))),
                        f'{relative}:{path}: invalid unsigned integer')
            elif kind == 'string':
                require(len((node.text or '').encode('utf-8')) < int(node.get('length')),
                        f'{relative}:{path}: oversized string')
            require(mutable or len(node) > 0 or value == (ref.text or '').strip(),
                    f'{relative}:{path}: unexpected change from console-tested defaults')
            for a, b in zip(ref, node):
                check_node(a, b, f'{path}/{a.tag}', a.tag in dynamic[name] and node is actual)
        check_node(expected, actual, actual.tag)
        roots[name] = actual
    require(int(roots['app'].findtext('title_version'),16) == int(roots['meta'].findtext('title_version')),
            'Application and menu title versions differ')
    return roots


def validate_title(title):
    roots = validate_console_xml(title)
    app, meta, cos = (roots[name] for name in ('app','meta','cos'))
    title_id = app.findtext('title_id')
    require(re.fullmatch(r'00050000[0-9A-Fa-f]{8}', title_id or ''), 'Invalid application Title ID')
    require(meta.findtext('title_id') == title_id, 'Title IDs differ')
    require((title / 'code' / cos.findtext('argstr')).is_file(), 'RPX in cos.xml missing')
    for root in (app, meta, cos):
        for node in root.iter():
            if node.get('type') == 'hexBinary':
                require(re.fullmatch('[0-9A-Fa-f]+', node.text or '') is not None and
                        len(node.text) == 2 * int(node.get('length')), f'Invalid hex field {node.tag}')
    require(app.findtext('group_id') == meta.findtext('group_id'), 'Group IDs differ')
    require(len(app.findtext('os_mask')) == 64, 'Invalid os_mask')
    require(int(meta.findtext('common_save_size'), 16) >= 0x800000, 'Missing save quota')
    fs = [p for p in cos.findall('permissions/*') if p.findtext('group').strip() == '11']
    require(fs and int(fs[0].findtext('mask'), 16) & 0x200000, 'Missing FS SD permission')
    specs = {'iconTex.tga': (128,128,32), 'bootTvTex.tga': (1280,720,24),
             'bootDrcTex.tga': (854,480,24), 'bootLogoTex.tga': (170,42,32)}
    for name, (w,h,bpp) in specs.items():
        data = (title / 'meta' / name).read_bytes()
        require(data[0:3] == bytes([0,0,2]), f'{name}: compressed/indexed TGA')
        require(struct.unpack_from('<HHB', data, 12) == (w,h,bpp), f'{name}: invalid geometry/depth')
        require(data[17] == (8 if bpp == 32 else 0), f'{name}: invalid TGA orientation/alpha')
        require(len(data) == 18 + w*h*bpp//8 + 26, f'{name}: invalid length')
        require(data[-18:] == b'TRUEVISION-XFILE.\0', f'{name}: missing TGA 2 footer')
    sound = (title / 'meta/bootSound.btsnd').read_bytes()
    require(struct.unpack_from('>II', sound) == (2,0), 'Invalid BTSND header')
    frames, rem = divmod(len(sound)-8, 4)
    require(rem == 0 and 0 < frames <= 960000, 'Invalid BTSND sample count')
    require(any(sound[8:]), 'Boot sound is silent')
    require((title / 'meta/bootMovie.h264').stat().st_size > 0, 'Boot movie missing')
    require(not (title / 'content/survey-data').exists(), 'Test save/scene overrides in release')
    for path in title.rglob('*'):
        require(not path.is_symlink(), f'Symlink in title: {path.name}')
        if path.is_file():
            require(path.name != '.DS_Store' and not path.name.startswith('._'), 'macOS sidecar in title')
    return title_id


def decrypt(key, iv, data):
    ctx = Cipher(algorithms.AES(key), modes.CBC(iv)).decryptor()
    return ctx.update(data) + ctx.finalize()


def sha_file(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def verify_package(package, title, common_key, temporary_root):
    for name in ('title.tik', 'title.tmd', 'title.cert'):
        require((package / name).stat().st_size > 0, f'Missing {name}')
    ticket = (package / 'title.tik').read_bytes()
    tmd = (package / 'title.tmd').read_bytes()
    title_id = ticket[0x1DC:0x1E4]
    require(title_id == tmd[0x18C:0x194] == bytes.fromhex(validate_title(title)), 'Ticket/TMD Title ID differs')
    app = ET.parse(title / 'code/app.xml').getroot()
    require(struct.unpack_from('>H',tmd,0x1DC)[0] == int(app.findtext('title_version'),16),
            'TMD/application title version differs')
    key = decrypt(common_key, title_id + bytes(8), ticket[0x1BF:0x1CF])
    count = struct.unpack_from('>H', tmd, 0x1DE)[0]
    require(hashlib.sha256(tmd[0x204:0xB04]).digest() == tmd[0x1E4:0x204], 'TMD content info hash mismatch')
    records = tmd[0xB04:0xB04 + count * 48]
    require(len(records) == count * 48, 'Truncated TMD')
    for pos in range(0x204, 0xB04, 36):
        start, number = struct.unpack_from('>HH', tmd, pos)
        if number:
            require(hashlib.sha256(records[start*48:(start+number)*48]).digest() == tmd[pos+4:pos+36], 'TMD record hash mismatch')
    verified = []
    with tempfile.TemporaryDirectory(prefix='openbr-verify-', dir=temporary_root) as tmp:
        tmp = Path(tmp)
        for pos in range(0, len(records), 48):
            cid, index, flags, size = struct.unpack_from('>IHHQ', records, pos)
            expected = records[pos+16:pos+36]
            source = package / f'{cid:08x}.app'
            require(source.stat().st_size == size and 0 < size < 2**32, f'Invalid content size {cid}')
            plain = tmp / str(cid)
            iv = struct.pack('>H', index) + bytes(14)
            with source.open('rb') as src, plain.open('wb') as dst:
                if flags & 2:
                    h3 = (package / f'{cid:08x}.h3').read_bytes()
                    require(hashlib.sha1(h3).digest() == expected, f'H3 hash mismatch {cid}')
                    require(size % 0x10000 == 0, f'Hashed content alignment {cid}')
                    for block in range(size // 0x10000):
                        encrypted = src.read(0x10000)
                        hashes = bytearray(decrypt(key, iv, encrypted[:0x400]))
                        hashes[1] ^= index & 255
                        h0pos = block % 16 * 20
                        data = decrypt(key, bytes(hashes[h0pos:h0pos+16]), encrypted[0x400:])
                        require(hashlib.sha1(data).digest() == hashes[h0pos:h0pos+20], f'H0 mismatch {cid}:{block}')
                        h1pos = 0x140 + block//16 % 16 * 20
                        h2pos = 0x280 + block//256 % 16 * 20
                        h3pos = block//4096 * 20
                        require(hashlib.sha1(hashes[:0x140]).digest() == hashes[h1pos:h1pos+20], f'H1 mismatch {cid}:{block}')
                        require(hashlib.sha1(hashes[0x140:0x280]).digest() == hashes[h2pos:h2pos+20], f'H2 mismatch {cid}:{block}')
                        require(hashlib.sha1(hashes[0x280:0x3C0]).digest() == h3[h3pos:h3pos+20], f'H3 tree mismatch {cid}:{block}')
                        dst.write(data)
                else:
                    ctx = Cipher(algorithms.AES(key), modes.CBC(iv)).decryptor()
                    digest = hashlib.sha1()
                    while chunk := src.read(1024*1024):
                        data = ctx.update(chunk)
                        dst.write(data); digest.update(data)
                    dst.write(ctx.finalize())
                    require(digest.digest() == expected, f'Content hash mismatch {cid}')
            verified.append({'file':source.name, 'bytes':size, 'sha256':sha_file(source)})
        # Parse decrypted FST, then byte-compare EVERY packaged file against the title.
        fst = (tmp / '0').read_bytes()
        require(fst[:4] == b'FST\0', 'Invalid decrypted FST')
        sections = struct.unpack_from('>I', fst, 8)[0]
        base = 0x20 + sections * 0x20
        entries = struct.unpack_from('>I', fst, base + 8)[0]
        strings = base + entries * 16
        stack = [(entries, Path())]
        seen = set()
        for i in range(1, entries):
            while i >= stack[-1][0]: stack.pop()
            off = base + i*16
            kind, location, length, _, cid = struct.unpack_from('>IIIHH', fst, off)
            name_off = kind & 0xFFFFFF
            kind >>= 24
            end = fst.index(0, strings + name_off)
            name = fst[strings + name_off:end].decode()
            require(name not in ('', '.', '..') and '/' not in name, 'Unsafe FST filename')
            path = stack[-1][1] / name
            if kind & 1:
                stack.append((length, path)); continue
            source = title / path
            require(source.is_file() and source.stat().st_size == length, f'FST file missing/size: {path}')
            with (tmp / str(cid)).open('rb') as packed, source.open('rb') as original:
                packed.seek(location << 5)
                remain = length
                while remain:
                    amount = min(remain, 1024*1024)
                    require(packed.read(amount) == original.read(amount), f'Packaged bytes differ: {path}')
                    remain -= amount
            seen.add(path.as_posix())
        require(seen == {p.relative_to(title).as_posix() for p in title.rglob('*') if p.is_file()}, 'FST file set differs')
    return {'title_id':title_id.hex(), 'files_verified':len(seen), 'contents_verified':verified,
            'verification':'AES decrypt, TMD, H0/H1/H2/H3, complete FST and every source byte PASS'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--title', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--otp', type=Path, required=True)
    parser.add_argument('--jar', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--verify-only', action='store_true')
    args = parser.parse_args()
    title = args.title.resolve()
    title_id = validate_title(title)
    native_manifest = title/'content/shaders/native-shaders.json'
    if native_manifest.exists():
        shaders = json.loads(native_manifest.read_text())
        require(shaders.get('uniform_mode') == 'block', 'Incorrect native shader uniform mode')
        require(set(shaders['shaders']) == {'mesh','mesh-unshaded','mesh-lit-pow8','mesh-lit-fast','mesh-lit-pow4','mesh-lit-fast2','mesh-lit-pow2','mesh-lit-att1-8','mesh-lit-att1-5','mesh-lit-att1-4','mesh-lit-att1-2','mesh-lit-att1-1','mesh-lit-dir1','mesh-lit-0','ui','ui-solid','post-native','post-native-envonly','post-cas','post-cas-light','post-cas-light-envonly','sky','procedural-sky','sky-copy','lobby-bleed','lobby-grain'},
                'Incomplete precompiled renderer shader set')
        for name, record in shaders['shaders'].items():
            payload = (native_manifest.parent/f'native-{name}.gsh').read_bytes()
            require(payload[:4] == b'Gfx2' and len(payload) == record['bytes'] and
                    hashlib.sha256(payload).hexdigest() == record['sha256'],
                    f'Precompiled shader differs from the build manifest: {name}')
            if name.startswith('mesh') or name.startswith('post-'):
                require(record.get('ps_stack') == 0, f'Shader must have zero R700 PS stack: {name}')
    cache = title.parent.parent / 'CMakeCache.txt'
    if cache.is_file():
        configuration = cache.read_text()
        for flag in ('OPENBR_AUTO_START', 'OPENBR_AUTO_PLAY'):
            require(re.search(rf'^{flag}:[^=]+=OFF$', configuration, re.M), f'{flag} must be OFF in a console release')
    otp = args.otp.read_bytes()
    require(len(otp) == 1024, 'Invalid otp.bin size')
    common_key = otp[0xE0:0xF0]
    args.work.mkdir(parents=True, exist_ok=True)
    if not args.verify_only:
        require(not args.out.exists(), 'Output exists: choose a new package folder')
        args.out.parent.mkdir(parents=True, exist_ok=True)
        payload_bytes = sum(p.stat().st_size for p in title.rglob('*') if p.is_file())
        # NUSPacker writes encrypted output and an additional temporary content
        # copy. Reject insufficient space before creating a partial installer.
        required_space = payload_bytes * 2 + 256 * 1024 * 1024
        for directory in (args.work, args.out.parent):
            require(shutil.disk_usage(directory).free >= required_space,
                    'Insufficient free space for installer and temporary contents')
        # Private working directory avoids NUSPacker shared tmp collisions with other projects.
        with tempfile.TemporaryDirectory(prefix='openbr-nus-', dir=args.work) as tmp:
            proc = subprocess.run(['java','-Xmx2g','-jar', str(args.jar.resolve()),
                '-in',str(title),'-out',str(args.out.resolve()),'-tID',title_id,
                '-encryptKeyWith',common_key.hex().upper()], cwd=tmp, capture_output=True, text=True)
        log = proc.stdout + '\n' + proc.stderr
        log = re.sub(r'(?i)((?:encrypt(?:ion)? key(?: with)?|decrypted key)\s*:\s*)[^\r\n]+', r'\1<REDACTED>', log)
        for secret in (common_key.hex().upper(), common_key.hex()): log = log.replace(secret, '<REDACTED>')
        (args.work/'nuspacker.log').write_text(log)
        require(proc.returncode == 0 and (args.out/'title.tik').is_file(), 'NUSPacker failed; see redacted nuspacker.log')
    for p in args.out.iterdir():
        if p.name.startswith('._') or p.name == '.DS_Store': p.unlink()
    report = verify_package(args.out, title, common_key, args.work)
    report['output'] = str(args.out.resolve())
    report['total_bytes'] = sum(p.stat().st_size for p in args.out.iterdir() if p.is_file())
    (args.work/'package-verification.json').write_text(json.dumps(report, indent=2))
    subprocess.run(['sync'], check=True)
    print(f"PASS: {report['files_verified']} files verified; {len(report['contents_verified'])} contents; {report['total_bytes']} bytes; {args.out}")


if __name__ == '__main__': main()
