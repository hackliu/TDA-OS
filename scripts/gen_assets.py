#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Generate runtime assets for the TDA guard image.

Inputs are passed explicitly (downloaded pinyin/frequency data is treated as
untrusted data).  Outputs:
  charset.txt   characters included in the subset font / Chinese IME
  pinyin.bin    compact pinyin -> candidate table used by the UI
  logo.png      default warning logo (512x512, transparent)
  build-info.txt
"""
import argparse
import os
import re
import struct
import sys

from PIL import Image, ImageDraw

TONE_MAP = str.maketrans({
    'ā': 'a', 'á': 'a', 'ǎ': 'a', 'à': 'a',
    'ē': 'e', 'é': 'e', 'ě': 'e', 'è': 'e',
    'ī': 'i', 'í': 'i', 'ǐ': 'i', 'ì': 'i',
    'ō': 'o', 'ó': 'o', 'ǒ': 'o', 'ò': 'o',
    'ū': 'u', 'ú': 'u', 'ǔ': 'u', 'ù': 'u',
    'ǖ': 'v', 'ǘ': 'v', 'ǚ': 'v', 'ǜ': 'v', 'ü': 'v',
    'ń': 'n', 'ň': 'n', 'ǹ': 'n', 'ḿ': 'm',
})


def gbk_charset():
    chars = set()
    for b1 in range(0x81, 0xFF):
        for b2 in range(0x40, 0xFF):
            if b2 == 0x7F:
                continue
            try:
                ch = bytes((b1, b2)).decode('gbk')
            except UnicodeDecodeError:
                continue
            if len(ch) == 1:
                chars.add(ch)
    return chars


def gb2312_level(ch):
    try:
        b = ch.encode('gb2312')
    except UnicodeEncodeError:
        return 3
    if len(b) != 2:
        return 3
    code = (b[0] << 8) | b[1]
    if 0xB0A1 <= code <= 0xD7FE:
        return 1
    if 0xD8A1 <= code <= 0xF7FE:
        return 2
    return 3


def load_frequency(path):
    freq = {}
    if not path:
        return freq
    rx = re.compile(r'^U\+([0-9A-Fa-f]+)\s+([0-9]+)\s*$')
    with open(path, 'r', encoding='utf-8', errors='replace') as fh:
        for line in fh:
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            m = rx.match(line)
            if not m:
                continue
            freq[int(m.group(1), 16)] = int(m.group(2))
    return freq


def normalize_syllable(reading):
    syl = reading.strip().translate(TONE_MAP).lower()
    return re.sub(r'[^a-z]', '', syl)


def parse_pinyin(path, allowed):
    # syllable -> codepoint -> primary reading flag
    table = {}
    rx = re.compile(r'^U\+([0-9A-Fa-f]+):\s*([^#]*?)\s*(?:#.*)?$')
    with open(path, 'r', encoding='utf-8', errors='replace') as fh:
        for line in fh:
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            m = rx.match(line)
            if not m:
                continue
            cp = int(m.group(1), 16)
            if cp < 0x4E00 or cp > 0x9FFF:
                continue
            if chr(cp) not in allowed:
                continue
            seen = []
            for reading in m.group(2).split(','):
                syl = normalize_syllable(reading)
                if syl and len(syl) <= 16 and syl not in seen:
                    seen.append(syl)
            for idx, syl in enumerate(seen):
                slot = table.setdefault(syl, {})
                # Keep the primary flag if the character is seen twice.
                slot[cp] = slot.get(cp, False) or (idx == 0)
    return table


def sort_key(cp, primary, freq):
    ch = chr(cp)
    lvl = gb2312_level(ch)
    try:
        enc = ch.encode('gbk')
        code = (enc[0] << 8) | enc[1] if len(enc) == 2 else cp
    except UnicodeEncodeError:
        code = cp
    return (0 if primary else 1, freq.get(cp, 6), lvl, code)


def write_pinyin_bin(table, freq, path):
    syllables = sorted(table)
    total = 0
    with open(path, 'wb') as fh:
        fh.write(b'PY01')
        fh.write(struct.pack('<I', len(syllables)))
        for syl in syllables:
            items = [(cp, prim) for cp, prim in table[syl].items()]
            items.sort(key=lambda it: sort_key(it[0], it[1], freq))
            cps = [it[0] for it in items]
            total += len(cps)
            raw = syl.encode('ascii')
            fh.write(struct.pack('<B', len(raw)))
            fh.write(raw)
            fh.write(struct.pack('<H', len(cps)))
            fh.write(struct.pack('<%dI' % len(cps), *cps))
    return len(syllables), total


def make_logo(path):
    S = 1024
    img = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    red = (226, 59, 78, 255)
    navy = (22, 30, 46, 255)
    white = (244, 247, 252, 255)
    shield = [(512, 74), (846, 186), (846, 520), (806, 690),
              (700, 810), (512, 938), (324, 810), (218, 690),
              (178, 520), (178, 186)]
    d.polygon(shield, fill=navy, outline=red, width=30)
    inner = [(512, 140), (782, 228), (782, 516), (748, 662),
             (666, 758), (512, 852), (358, 758), (276, 662),
             (242, 516), (242, 228)]
    d.line(inner + [inner[0]], fill=(70, 43, 60, 255), width=6, joint='curve')
    d.arc((382, 318, 642, 570), 180, 360, fill=white, width=44)
    d.rectangle((382, 430, 426, 512), fill=white)
    d.rectangle((598, 430, 642, 512), fill=white)
    d.rounded_rectangle((340, 500, 684, 790), radius=44, fill=white)
    d.ellipse((472, 584, 552, 664), fill=red)
    d.rounded_rectangle((494, 620, 530, 710), radius=10, fill=red)
    img = img.resize((512, 512), Image.LANCZOS)
    img.save(path, 'PNG', optimize=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--pinyin', required=True)
    ap.add_argument('--freq', default='')
    ap.add_argument('--outdir', required=True)
    args = ap.parse_args()

    os.makedirs(args.outdir, exist_ok=True)
    chars = gbk_charset()
    extras = '0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ' \
             '!"#$%&\'()*+,-./:;<=>?@[\\]^_`{|}~ \t' \
             '“”‘’—–…·•°×÷±≤≥≠→←↑↓℃№€¥£§¶©®™√✓✔✕✖■□●○◆◇★☆'
    for ch in extras:
        chars.add(ch)
    chars = sorted(chars)
    with open(os.path.join(args.outdir, 'charset.txt'), 'w',
              encoding='utf-8') as fh:
        fh.write(''.join(chars))

    allowed = set(chars)
    freq = load_frequency(args.freq)
    table = parse_pinyin(args.pinyin, allowed)
    nsyl, nchar = write_pinyin_bin(table, freq,
                                   os.path.join(args.outdir, 'pinyin.bin'))
    make_logo(os.path.join(args.outdir, 'logo.png'))

    with open(os.path.join(args.outdir, 'build-info.txt'), 'w',
              encoding='utf-8') as fh:
        fh.write('charset=%d\n' % len(chars))
        fh.write('syllables=%d\n' % nsyl)
        fh.write('pinyin-entries=%d\n' % nchar)
        fh.write('frequency-entries=%d\n' % len(freq))
    print('charset: %d chars, pinyin: %d syllables / %d entries, frequency: %d'
          % (len(chars), nsyl, nchar, len(freq)))


if __name__ == '__main__':
    sys.exit(main())
