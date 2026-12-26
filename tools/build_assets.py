#!/usr/bin/env python3
"""Converts the sprite sheets and audio into on-demand NitroFS assets (run by the Makefile; standard library only).

  build_assets.py <grit>   writes build/nitrogen/{gfx,audio}/ (added to NitroFS) and build/gen/audio_banks.hpp

Sprites (gfx_nitro/*.png) share one 256-colour palette:
  gfx/sprites.pal  512 B BGR555
  gfx/common.bin   every sprites_all cell except the enemies (16x16 8bpp, 256 B per cell, in cell order)
  gfx/enemies.bin  the enemy cells (2 per enemy), loaded into VRAM per floor
  gfx/bosses.bin   32x32 8bpp boss frames, 1024 B each
  gfx/splash.*     title background (grit)

Audio: one SDAT per context (common, menu, game, floor banks), each with an online "_lo" variant that is IMA-ADPCM at a
quarter of the sample rate. SFX are a SWAR, music is stored as STRMs.
"""
import array
import math
import operator
import os
import re
import struct
import subprocess
import sys
import wave
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'build', 'nitrogen')
GEN = os.path.join(ROOT, 'build', 'gen')
GFX_SRC = os.path.join(ROOT, 'gfx_nitro')
SFX_SRC = os.path.join(ROOT, 'audio')
BGM_SRC = os.path.join(ROOT, 'audio_bgm')

# Bank contents: SfxId names (audio.hpp) with their source file, and MusicTrack names with their source file.
BANKS = [
    ('common', [(n, 'tone_' + f) for n, f in (
        ('swing', 'swing'), ('shoot', 'shoot'), ('enemy_shoot', 'enemyshoot'), ('hit', 'hit'), ('player_hurt', 'playerhurt'),
        ('dodge', 'dodge'), ('pickup', 'pickup'), ('break_item', 'break'), ('unlock', 'unlock'), ('heal', 'heal'),
        ('enemy_spawn', 'enemyspawn'))], []),
    ('menu', [], [('menu', 'menutheme'), ('credits', 'credittheme')]),
    ('game', [
        ('stab', 'weaponstab'), ('heavy_slam', 'heavyslam'), ('floor_slam', 'weaponfloorslam'), ('whip', 'weaponwhip'),
        ('bow_draw', 'bowdraw'), ('arrow_hit', 'arrowhit'), ('magic_shoot', 'magicshoot'), ('explosion', 'explosion'),
        ('bubble_pop', 'bubblepop'), ('slime_jump', 'slimejump'), ('spore_poof', 'sporepoof'), ('stomp', 'stomp'),
        ('meteor_crash', 'meteorcrash'), ('lightning', 'lightningelectric'), ('necromancy', 'necromancysummon'),
        ('puzzle_success', 'puzzlesuccess'), ('merchant_buy', 'merchantpurchase'), ('grapple_hit', 'grapplehit'),
        ('grapple_reel', 'grapplereel'), ('boss_awaken', 'bossawaken'), ('boss_spawn', 'bossspawn'), ('boss_dead', 'bossdead'),
        ('laser_powerup', 'laserpowerup'), ('flamethrower', 'flamethrowerloop'), ('laser_loop', 'laserloop'),
        ('cicada_loop', 'cicadaloop'), ('slash', 'weaponslash'),
    ], [('normal', 'lakeshrine'), ('boss', 'suspicious'), ('darkcave', 'darkcave'), ('nyar_boss', 'bossmusic')]),
    ('floor0', [('rain_loop', 'rainloop')], []),
    ('floor1', [('wind_gust', 'windgust')], []),
    ('floor5', [('acid_rain_loop', 'acidrainloop')], []),
    ('floor6', [('boss_laugh', 'bossevillaugh')], []),
]

ADPCM_INDEX = [-1, -1, -1, -1, 2, 4, 6, 8]
ADPCM_STEP = [
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130,
    143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282,
    1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630,
    9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]
STRM_BLOCK = 512  # ADPCM STRM block size including its 4-byte header
STRM_SPB = (STRM_BLOCK - 4) * 2

PCM16, ADPCM = 1, 2


def align(b, n):
    return b + bytes((-len(b)) % n)


# ---- audio ----

def read_wav(path):
    with wave.open(path, 'rb') as w:
        if w.getnchannels() != 1 or w.getsampwidth() != 2:
            raise ValueError(f'{path}: expected 16-bit mono')
        data = array.array('h', w.readframes(w.getnframes()))
        if sys.byteorder == 'big':
            data.byteswap()
        return data, w.getframerate()


def decimate4(samples):
    """Windowed-sinc low-pass, then keep every 4th sample."""
    half = 16
    cutoff = 0.5 / 4 * 0.9
    taps = []
    for i in range(-half, half + 1):
        s = 2 * cutoff if i == 0 else math.sin(2 * math.pi * cutoff * i) / (math.pi * i)
        taps.append(s * (0.54 + 0.46 * math.cos(math.pi * i / half)))
    total = sum(taps)
    taps = [t / total for t in taps]
    padded = [0] * half + list(samples) + [0] * (half + 4)
    n = 2 * half + 1
    mul = operator.mul
    return array.array('h', (max(-32768, min(32767, int(sum(map(mul, taps, padded[i:i + n])))))
                             for i in range(0, len(samples), 4)))


class AdpcmState:
    def __init__(self, samples):
        self.pred = samples[0] if len(samples) else 0
        # Starting step index that tracks the opening samples best (index 0 cannot follow a sharp attack)
        head = samples[:32]
        head = head[:len(head) // 2 * 2]
        start = self.pred

        def error(index):
            self.pred, self.index = start, index
            self.encode(head)
            return self.error

        best = min(range(0, 89, 4), key=error)
        self.pred, self.index, self.error = start, best, 0

    def header(self):
        return struct.pack('<hBB', self.pred, self.index, 0)

    def encode(self, samples):
        """IMA-ADPCM nibbles, low nibble first. len(samples) must be even. Sets self.error (squared)."""
        pred, index = self.pred, self.index
        steps, idx_adj = ADPCM_STEP, ADPCM_INDEX
        out = bytearray(len(samples) // 2)
        error = 0
        for i, s in enumerate(samples):
            step = steps[index]
            diff = s - pred
            code = 0
            if diff < 0:
                code = 8
                diff = -diff
            delta = step >> 3
            if diff >= step:
                code |= 4
                diff -= step
                delta += step
            if diff >= step >> 1:
                code |= 2
                diff -= step >> 1
                delta += step >> 1
            if diff >= step >> 2:
                code |= 1
                delta += step >> 2
            pred = pred - delta if code & 8 else pred + delta
            pred = -32767 if pred < -32767 else 32767 if pred > 32767 else pred
            index += idx_adj[code & 7]
            index = 0 if index < 0 else 88 if index > 88 else index
            out[i >> 1] |= code << ((i & 1) * 4)
            error += (s - pred) * (s - pred)
        self.pred, self.index, self.error = pred, index, error
        return bytes(out)


def swav(samples, rate, fmt):
    if fmt == ADPCM:
        padded = array.array('h', samples)
        padded.extend([padded[-1] if padded else 0] * ((-len(padded)) % 8))
        st = AdpcmState(padded)
        data = st.header() + st.encode(padded)
    else:
        data = align(samples.tobytes(), 4)
    info = struct.pack('<BBHHHI', fmt, 0, rate, (16756991 // rate) & 0xFFFF, 0, len(data) // 4)
    return info + data


def swar(waves):
    header_size = 16 + 8 + 32 + 4 + 4 * len(waves)
    offsets, body = [], b''
    for w in waves:
        offsets.append(header_size + len(body))
        body += align(w, 4)
    data = bytes(32) + struct.pack('<I', len(waves)) + struct.pack(f'<{len(offsets)}I', *offsets) + body
    return (b'SWAR' + struct.pack('<HHIHH', 0xFEFF, 0x0100, 16 + 8 + len(data), 16, 1)
            + b'DATA' + struct.pack('<I', 8 + len(data)) + data)


def strm(samples, rate, fmt):
    n = len(samples)
    if fmt == PCM16:
        data = align(samples.tobytes(), 4)
        num_blocks, block_size, spb, last_size, last_samples = 1, len(data), n, len(data), n
    else:
        padded = array.array('h', samples)
        padded.extend([0] * ((-n) % 8))
        st = AdpcmState(padded)
        blocks = []
        for i in range(0, len(padded), STRM_SPB):
            chunk = padded[i:i + STRM_SPB]
            blocks.append(st.header() + st.encode(chunk))
        data = b''.join(blocks)
        num_blocks, block_size, spb = len(blocks), STRM_BLOCK, STRM_SPB
        last_size, last_samples = len(blocks[-1]), n - (num_blocks - 1) * STRM_SPB
    head = struct.pack('<BBBBHHIIIIIIII32x', fmt, 1, 1, 0, rate, (16756991 // rate) & 0xFFFF, 0, n, 0x68, num_blocks,
                       block_size, spb, last_size, last_samples)
    head = b'HEAD' + struct.pack('<I', 8 + len(head)) + head
    body = b'DATA' + struct.pack('<I', 8 + len(data)) + data
    size = 16 + len(head) + len(body)
    out = b'STRM' + struct.pack('<HHIHH', 0xFEFF, 0x0100, size, 16, 2) + head + body
    assert len(out) - len(data) == 0x68
    return out


def sdat(files, wavearcs, strms):
    """files: list of blobs; wavearcs / strms: FAT file ids."""
    header_size = 0x40

    def table(entries, base):
        offs, body = [], b''
        start = base + 4 + 4 * len(entries)
        for e in entries:
            offs.append(start + len(body))
            body += align(e, 4)
        return struct.pack('<I', len(entries)) + struct.pack(f'<{len(offs)}I', *offs) + body

    records = {3: [struct.pack('<I', f) for f in wavearcs],
               7: [struct.pack('<HHBBB5x', f, 0, 127, 64, 0) for f in strms]}
    rec_offsets, tables = [], b''
    base = 8 + 8 * 4 + 24
    for r in range(8):
        t = table(records.get(r, []), base + len(tables))
        rec_offsets.append(base + len(tables))
        tables += t
    info_body = struct.pack('<8I', *rec_offsets) + bytes(24) + tables
    info = align(b'INFO' + struct.pack('<I', 8 + len(info_body)) + info_body, 4)

    fat_size = 12 + 16 * len(files)
    info_off = header_size
    fat_off = info_off + len(info)
    file_off = fat_off + fat_size
    # File data is aligned to 0x20 from the start of the SDAT
    file_header = 16
    data = b''
    fat_entries = []
    data_start = file_off + file_header
    for f in files:
        pad = (-(data_start + len(data))) % 0x20
        data += bytes(pad)
        fat_entries.append((data_start + len(data), len(f)))
        data += f
    fat = b'FAT ' + struct.pack('<II', fat_size, len(files))
    for off, size in fat_entries:
        fat += struct.pack('<IIII', off, size, 0, 0)
    file_block = b'FILE' + struct.pack('<III', file_header + len(data), len(files), 0) + data
    total = file_off + len(file_block)
    head = (b'SDAT' + struct.pack('<HHIHH', 0xFEFF, 0x0100, total, header_size, 3)
            + struct.pack('<IIIIIIII', 0, 0, info_off, len(info), fat_off, fat_size, file_off, len(file_block)))
    head += bytes(header_size - len(head))
    return head + info + fat + file_block


def build_audio():
    os.makedirs(os.path.join(OUT, 'audio'), exist_ok=True)
    for bank, sfx, music in BANKS:
        for lo in (False, True):
            fmt = ADPCM if lo else PCM16

            def load(path):
                samples, rate = read_wav(path)
                return (decimate4(samples), rate // 4) if lo else (samples, rate)

            files = []
            wavearcs, strms = [], []
            if sfx:
                files.append(swar([swav(*load(os.path.join(SFX_SRC, f + '.wav')), fmt) for _, f in sfx]))
                wavearcs.append(0)
            for _, f in music:
                strms.append(len(files))
                files.append(strm(*load(os.path.join(BGM_SRC, f + '.wav')), fmt))
            name = bank + ('_lo' if lo else '') + '.sdat'
            with open(os.path.join(OUT, 'audio', name), 'wb') as out:
                out.write(sdat(files, wavearcs, strms))
            print(f'  SDAT    {name}')


def write_header():
    os.makedirs(GEN, exist_ok=True)
    lines = ['// Generated by tools/build_assets.py - do not edit.', '#pragma once', '#include "core/audio.hpp"', '',
             'namespace AudioBanks {', '',
             'enum Bank : uint8_t { ' + ', '.join(b.upper() for b, _, _ in BANKS) + ', COUNT, NONE = 255 };', '',
             'struct BankDef {', '    const char* name;', '    const SfxId* sfx; // SWAR wave order',
             '    int sfxCount;', '    const MusicTrack* music; // STRM record order', '    int musicCount;', '};', '']
    for bank, sfx, music in BANKS:
        if sfx:
            lines.append(f'inline constexpr SfxId {bank.upper()}_SFX[] = {{ ' + ', '.join(f'SfxId::{n}' for n, _ in sfx) + ' };')
        if music:
            lines.append(f'inline constexpr MusicTrack {bank.upper()}_MUSIC[] = {{ '
                         + ', '.join(f'MusicTrack::{n}' for n, _ in music) + ' };')
    lines += ['', 'inline constexpr BankDef BANKS[COUNT] = {']
    for bank, sfx, music in BANKS:
        u = bank.upper()
        lines.append(f'    {{ "{bank}", {u + "_SFX" if sfx else "nullptr"}, {len(sfx)}, '
                     f'{u + "_MUSIC" if music else "nullptr"}, {len(music)} }},')
    lines += ['};', '', '} // namespace AudioBanks', '']
    write_if_changed(os.path.join(GEN, 'audio_banks.hpp'), '\n'.join(lines).encode())


# ---- graphics ----

def read_png(path):
    """Non-interlaced 8-bit RGB / RGBA PNG -> (width, height, list of (r, g, b, a))."""
    with open(path, 'rb') as f:
        buf = f.read()
    assert buf[:8] == b'\x89PNG\r\n\x1a\n', path
    pos, idat, w, h, ctype = 8, b'', 0, 0, 0
    while pos < len(buf):
        length, tag = struct.unpack('>I4s', buf[pos:pos + 8])
        chunk = buf[pos + 8:pos + 8 + length]
        if tag == b'IHDR':
            w, h, depth, ctype, _, _, interlace = struct.unpack('>IIBBBBB', chunk)
            assert depth == 8 and ctype in (2, 6) and interlace == 0, f'{path}: unsupported PNG'
        elif tag == b'IDAT':
            idat += chunk
        pos += 12 + length
    raw = zlib.decompress(idat)
    bpp = 4 if ctype == 6 else 3
    stride = w * bpp
    prev = bytearray(stride)
    pixels = []
    for y in range(h):
        ft = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if ft == 1:
                line[i] = (line[i] + a) & 255
            elif ft == 2:
                line[i] = (line[i] + b) & 255
            elif ft == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif ft == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        for x in range(w):
            px = line[x * bpp:x * bpp + bpp]
            pixels.append((px[0], px[1], px[2], px[3] if bpp == 4 else 255))
    return w, h, pixels


class Sheet:
    def __init__(self, name, palette):
        self.w, self.h, pixels = read_png(os.path.join(GFX_SRC, name))
        self.idx = bytearray(self.w * self.h)
        for i, (r, g, b, a) in enumerate(pixels):
            if a == 0 or (r, g, b) == (0, 0, 0):
                continue
            c = (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)
            if c not in palette:
                palette[c] = len(palette) + 1
                if len(palette) > 255:
                    raise ValueError('sprite sheets exceed the shared 255-colour palette')
            self.idx[i] = palette[c]

    def tiles(self, x0, y0, size):
        """size x size block at (x0, y0) as row-major 8x8 8bpp tiles."""
        out = bytearray()
        for ty in range(0, size, 8):
            for tx in range(0, size, 8):
                for py in range(8):
                    row = (y0 + ty + py) * self.w + x0 + tx
                    out += self.idx[row:row + 8]
        return bytes(out)


def atlas_constants():
    text = open(os.path.join(ROOT, 'source', 'gfx', 'asset_ids.hpp'), encoding='utf-8').read()
    return {k: int(re.search(rf'\b{k} = (\d+);', text).group(1)) for k in ('ENEMY_BASE', 'ENEMY_COUNT', 'ATLAS_CELLS', 'BOSS_COUNT')}


def write_file(rel, data):
    with open(os.path.join(OUT, rel), 'wb') as f:
        f.write(data)


def build_gfx(grit):
    os.makedirs(os.path.join(OUT, 'gfx'), exist_ok=True)
    k = atlas_constants()
    palette = {}
    atlas = Sheet('sprites_all.png', palette)
    bosses = Sheet('sprites_bosses.png', palette)
    cell = lambda i: atlas.tiles((i % 16) * 16, (i // 16) * 16, 16)
    enemy_end = k['ENEMY_BASE'] + 2 * k['ENEMY_COUNT']
    write_file('gfx/common.bin', b''.join(cell(i) for i in range(k['ATLAS_CELLS']) if not k['ENEMY_BASE'] <= i < enemy_end))
    write_file('gfx/enemies.bin', b''.join(cell(i) for i in range(k['ENEMY_BASE'], enemy_end)))
    write_file('gfx/bosses.bin', b''.join(bosses.tiles(0, f * 32, 32) for f in range(2 * k['BOSS_COUNT'])))
    pal = [0] * 256
    for colour, i in palette.items():
        pal[i] = colour
    write_file('gfx/sprites.pal', struct.pack('<256H', *pal))
    subprocess.run([grit, os.path.join(GFX_SRC, 'splash.png'), '-ftb', '-fh!', '-gt', '-gB8', '-mRtf', '-mLs', '-p', '-W1',
                    '-o' + os.path.join(OUT, 'gfx', 'splash')], check=True)
    print(f'  SPRITES {len(palette)} shared colours')


def write_if_changed(path, data):
    if os.path.exists(path):
        with open(path, 'rb') as f:
            if f.read() == data:
                return
    with open(path, 'wb') as f:
        f.write(data)


def stale(outputs, inputs):
    if not all(os.path.exists(o) for o in outputs):
        return True
    return max(map(os.path.getmtime, inputs)) > min(map(os.path.getmtime, outputs))


def main():
    grit = sys.argv[1]
    script = os.path.abspath(__file__)
    gfx_in = [script, os.path.join(ROOT, 'source', 'gfx', 'asset_ids.hpp')] + [
        os.path.join(GFX_SRC, f) for f in os.listdir(GFX_SRC)]
    gfx_out = [os.path.join(OUT, 'gfx', f) for f in
               ('common.bin', 'enemies.bin', 'bosses.bin', 'sprites.pal', 'splash.img.bin', 'splash.map.bin', 'splash.pal.bin')]
    if stale(gfx_out, gfx_in):
        build_gfx(grit)
    audio_in = [script] + [os.path.join(d, f) for d in (SFX_SRC, BGM_SRC) for f in os.listdir(d)]
    audio_out = [os.path.join(OUT, 'audio', b + s + '.sdat') for b, _, _ in BANKS for s in ('', '_lo')]
    if stale(audio_out, audio_in):
        build_audio()
    write_header()


if __name__ == '__main__':
    main()
