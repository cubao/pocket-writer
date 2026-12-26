"""Build read-only word tables and Writer Mono. Only needed to regenerate assets."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory

OUT = Path(__file__).resolve().parents[1] / "assets"
# Wanxiang v3 uses separate frequency distributions for different lengths.
MIN_SCORE = (0, 0, 0, 360, 340, 200, 200)
# Keep lower-frequency phrases when the separate LTS model also contains them.
LTS_MIN_SCORE = (0, 0, 0, 200, 250, 200, 200)
# Preserve upstream spellings and weights for terms used on the device.
WRITING_TERMS = frozenset("""
写字机 候选词 候选字 键盘布局 蓝牙键盘 上传下载 手写板 文本编辑器 无线键盘 写作软件
智能输入法 自然码 输入法 双拼 电子纸 墨水屏 电子书 读卡器 存储卡 快捷键 状态栏 文件夹
输入框 纯文本 万象拼音
""".split())
HAN = (0x4E00, 0x9FFF)
# Table order also determines the offsets in the bitmap file.
RANGES = [(32, 126), (160, 255), (0x2000, 0x206F), (0x3000, 0x30FF), HAN,
          (0xFF01, 0xFF60), (0xFFE0, 0xFFE6), (0x25A1, 0x25A1)]


def verify(path, sha):
    if hashlib.sha256(path.read_bytes()).hexdigest() != sha:
        raise SystemExit(f"Unexpected version of {path}. Check NOTICE.md.")


def double_pinyin(root):
    """Use the original scheme generator, but never construct its maps on X4."""
    with TemporaryDirectory() as tmp:
        source = root / "naive_pinyin/src"
        exe = Path(tmp) / "export"
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-I", source,
                        source / "shuangpin.cc", source / "syllable.cc", "-x", "c++",
                        "-", "-o", exe], input=b"""
#include "shuangpin.h"
#include <cstdio>
int main() {
  for (auto& scheme : naive_pinyin::ShuangpinSchemes())
    for (auto& [k, v] : naive_pinyin::ShuangpinMap(scheme.name))
      printf("%s %s %s\\n", scheme.name.c_str(), k.c_str(), v.c_str());
}
""", check=True)
        schemes = {}
        for line in subprocess.check_output([exe], text=True).splitlines():
            name, code, syllable = line.split()
            schemes.setdefault(name, {})[code] = syllable
        return schemes


def wanxiang(path, phrases):
    """Return complete single-character readings and printable phrases."""
    verify(path, "e39fc9c2097ac34eb4b42b0fa59c8b1b5d1a9829c5064c22fcd784bd9c55189a")
    singles = {}
    words = [[] for _ in MIN_SCORE]
    with path.open(encoding="utf-8") as source:
        for line in source:
            if line.startswith("#"):
                continue
            key, entries = line.strip().split("\t")
            keys = tuple(key.split())
            n = len(keys)
            if not 1 <= n < len(MIN_SCORE):
                continue
            for entry in entries.split(","):
                word, raw = entry.rsplit(":", 1)
                score = int(raw)
                threshold = LTS_MIN_SCORE[n] if word in phrases else MIN_SCORE[n]
                if n != len(word) or (score < threshold and word not in WRITING_TERMS):
                    continue
                if any(not HAN[0] <= ord(c) <= HAN[1] for c in word):
                    continue
                if n == 1:
                    singles.setdefault(key, {})[word] = score
                else:
                    words[n].append((keys, score, word))
    return singles, words


def pack_dictionary(singles, words):
    # A slot identifies both a character and a reading. A few readings occur
    # only in compounds, so append them outside the selectable single list.
    ids = {s: i + 1 for i, s in enumerate(sorted(singles))}
    extra = {s: set() for s in ids}
    for rows in words:
        # A syllable without a printable single cannot complete a path alone.
        rows[:] = [r for r in rows if all(key in ids for key in r[0])]
        for keys, _, word in rows:
            for key, ch in zip(keys, word):
                if ch not in singles[key]:
                    extra[key].add(ch)

    tables = bytearray()
    readings = [(0, 0)]
    slots = {}
    for key in ids:
        chars = singles[key]
        readings.append((len(slots), len(chars)))
        for ch in sorted(chars, key=chars.get, reverse=True) + sorted(extra[key]):
            slots[key, ch] = len(slots)
            tables.extend(struct.pack("<HH", ord(ch), chars.get(ch, 0)))
    if len(slots) > 32768:
        raise ValueError("reading slots exceed 15 bits")
    readings.append((len(slots), 0))

    # Byte offsets delimit each length/initial-syllable slice. Keep exact
    # ranking, including ties, before quantizing scores for sentence search.
    offsets = []
    for n, rows in enumerate(words[2:], 2):
        start = [len(tables)]
        rows.sort(key=lambda r: (r[0], -r[1]))
        record = struct.Struct(f"<BB{n - 1}H")
        for keys, score, word in rows:
            while len(start) <= ids[keys[0]]:
                start.append(len(tables))
            tokens = [slots[pair] for pair in zip(keys, word)]
            # The index already provides the first reading. Its local ordinal
            # takes nine bits, with the ninth in the spare bit of token two.
            rank = tokens[0] - readings[ids[keys[0]]][0]
            if not 0 <= rank < 512:
                raise ValueError("first character rank exceeds 9 bits")
            tokens[1] |= (rank >> 8) << 15
            tables.extend(record.pack(rank & 255, (score + 2) // 4, *tokens[1:]))
        start.extend([len(tables)] * (len(readings) - len(start)))
        offsets.append(start)
    return ids, tables, readings, offsets


def collocations(path):
    """Read the two useful lengths of shouzibilu's WXGRAM1 on the build host."""
    verify(path, "278d98e78725b2e30cc837fcd18de863a6877619ac6c4130c6d0e0a48689d249")
    data = path.read_bytes()
    if data[:8] != b"WXGRAM1\0":
        raise ValueError("unexpected grammar format")
    # Each length has 32-bit row counts by first glyph, then big-endian
    # suffix characters followed by a one-byte score in eighths of a log unit.
    counts = struct.Struct("<24576I")
    pos = 8 + counts.size + 3 * sum(counts.unpack_from(data, 8))  # skip pairs
    phrases = set()
    triples = []
    for n in (3, 4):
        heads = counts.unpack_from(data, pos)
        pos += counts.size
        record = struct.Struct(f">{n - 1}HB")
        for first, count in enumerate(heads, 0x4000):
            for _ in range(count):
                row = record.unpack_from(data, pos)
                pos += record.size
                glyphs = (first, *row[:-1])
                if min(glyphs) < HAN[0] or max(glyphs) > HAN[1]:
                    continue
                phrases.add("".join(map(chr, glyphs)))
                if n == 3 and row[-1] >= 60:
                    triples.append(glyphs)
    return phrases, triples


def pack_trigrams(triples, tables):
    # Renumber the participating glyphs in Unicode order. A pair of 12-bit
    # codes fits in three bytes and remains sorted within its first glyph.
    chars = sorted({ch for triple in triples for ch in triple})
    if len(chars) >= 4096:
        raise ValueError("trigram codes exceed 12 bits")
    ids = {ch: i + 1 for i, ch in enumerate(chars)}
    codes = len(tables)
    for ch in range(HAN[0], HAN[1] + 1):
        tables.extend(struct.pack("<H", ids.get(ch, 0)))

    index = len(tables)
    start = [0] * (len(ids) + 2)
    tables.extend(bytes(len(start) * 3))
    head = 0
    for first, second, third in triples:
        while head < ids[first]:
            head += 1
            start[head] = len(tables)
        pair = ids[second] << 12 | ids[third]
        tables.extend(pair.to_bytes(3, "little"))
    for i in range(head + 1, len(start)):
        start[i] = len(tables)
    for i, address in enumerate(start):
        tables[index + i * 3:index + i * 3 + 3] = address.to_bytes(3, "little")
    print(len(triples), "trigrams,", len(chars), "characters,", len(tables) - codes, "bytes")
    return codes, index


def dictionary(root):
    for name, digest in (
        ("data/keyboard-layouts.json", "701ba8a88e3502c141bef893bfc38b2e9bf05d82f4dae6ba4a85bf4c7e44c792"),
        ("naive_pinyin/src/shuangpin.cc", "338323dc299a4b78e6e5ca1f5240429e7e30a125cc789940a7c7499db16e95c1"),
        ("naive_pinyin/src/shuangpin.h", "b73bd86e788e8b0c65c8a57f59ce72f99c62017621315856ad95753ebcd7fff1"),
        ("naive_pinyin/src/syllable.cc", "72ec66ed99bc4f1d523c5c4ce5bedd7facd268e187adbc1368d9ee9e184ba90a"),
        ("naive_pinyin/src/syllable.h", "37ebfe7bf2deb630c14ee49e6aa8301747b7dfed172cf9fd0d7b3cd557283665"),
    ):
        verify(root / name, digest)
    phrases, triples = collocations(root / "data/wanxiang.gram.bin")
    singles, words = wanxiang(root / "data/naive_pinyin.dict.txt", phrases)
    del phrases
    ids, tables, readings, offsets = pack_dictionary(singles, words)
    codes, index = pack_trigrams(triples, tables)
    schemes = double_pinyin(root)
    with (OUT / "pinyin.inc").open("w", encoding="utf-8") as header:
        header.write("// Generated by scripts/build_assets.py. Wanxiang Lite and LTS (CC BY 4.0), see NOTICE.md.\n")
        header.write(f"constexpr uint32_t gramCodes = {codes}, gramIndex = {index};\n")
        header.write("constexpr char syllables[][7] = {\n")
        for s in ["", *ids]:
            header.write(f'  "{s}",\n')
        header.write("};\nconstexpr Reading readings[] = {\n")
        for base, count in readings:
            header.write(f"  {{{base}, {count}}},\n")
        header.write("};\nconstexpr uint32_t offsets[][std::size(readings)] = {\n")
        for start in offsets:
            header.write("  {\n")
            for i in range(0, len(start), 10):
                header.write("    " + ", ".join(map(str, start[i:i + 10])) + ",\n")
            header.write("  },\n")
        header.write("};\nconstexpr Scheme schemes[] = {\n")
        for name, codes in schemes.items():
            header.write(f'  {{"{name}", {{\n')
            for a in "abcdefghijklmnopqrstuvwxyz":
                nums = [str(ids.get(codes.get(a + b), 0)) for b in "abcdefghijklmnopqrstuvwxyz;"]
                header.write("    " + ", ".join(nums) + ",\n")
            header.write("  }},\n")
        header.write("};\n")
    (OUT / "pinyin.bin").write_bytes(tables)
    entries = sum(map(len, singles.values())) + sum(map(len, words))
    print(len(ids), "syllables,", entries, "entries,", len(tables), "bytes")

    layouts = json.loads((root / "data/keyboard-layouts.json").read_text(encoding="utf-8"))
    with (OUT / "layouts.inc").open("w", encoding="utf-8") as out:
        out.write("// Generated from shouzibilu data/keyboard-layouts.json (GPL-3.0).\n")
        for name, keys in layouts.items():
            remap = dict(zip(range(32, 127), map(chr, range(32, 127))))
            for code, pair in layouts["qwerty"].items():
                for char, replacement in zip(pair, keys[code]):
                    remap[ord(char)] = replacement
            chars = "".join(remap.values())
            assert len(chars) == 95 and chars.isascii()
            out.write(f'  {{"{name}", {json.dumps(chars)}}},\n')


def font(path):
    import freetype as ft
    verify(path, "cecd1a14b948b8468389af021e1304d00a660d9e9c6b971aa322908d00edfe7a")
    face = ft.Face(str(path))
    bits = bytearray()
    with (OUT / "font.inc").open("w", encoding="utf-8") as ranges:
        ranges.write("// Writer Mono, generated by scripts/build_assets.py (OFL-1.1).\n")
        for first, last in RANGES:
            wide = first >= 0x3000 or first == 0x25A1
            width = 24 if wide else 12
            pitch = (width + 7) // 8
            ranges.write(f"  {{{first}, {last}, {len(bits)}, {pitch}}},\n")
            face.set_pixel_sizes(23 if wide else 17, 23)
            for code in range(first, last + 1):
                face.load_char(code, ft.FT_LOAD_RENDER | ft.FT_LOAD_TARGET_LIGHT)
                glyph = face.glyph
                bmp = glyph.bitmap
                pixels = bytes(bmp.buffer)
                # Preserve the typeface's baseline and punctuation bearings.
                left = glyph.bitmap_left + (width - round(glyph.advance.x / 64)) // 2
                top = 20 - glyph.bitmap_top
                cell = bytearray(24 * pitch)
                for y in range(bmp.rows):
                    if not 0 <= top + y < 24:
                        continue
                    for x in range(bmp.width):
                        col = left + x
                        if 0 <= col < width and pixels[y * bmp.pitch + x] >= 100:
                            cell[(top + y) * pitch + col // 8] |= 128 >> (col % 8)
                bits.extend(cell)
    (OUT / "font.bin").write_bytes(bits)
    print("FreeType", ft.version(), "Writer Mono,", len(bits), "bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--shouzibilu", type=Path)
    parser.add_argument("--font", type=Path)
    args = parser.parse_args()
    if not (args.shouzibilu or args.font):
        parser.error("specify --shouzibilu and/or --font")
    if args.shouzibilu:
        dictionary(args.shouzibilu)
    if args.font:
        font(args.font)
