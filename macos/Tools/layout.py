"""Turn the firmware's character map into a physical US HID usage permutation."""
import json
from pathlib import Path

root = Path(__file__).resolve().parents[2]
lines = (root / "assets/layouts.inc").read_text(encoding="utf-8").splitlines()
layouts = dict(json.loads("[" + line.strip()[1:-2] + "]")
               for line in lines if line.lstrip().startswith("{"))
src = layouts["dvorak4tzx"]
# Printable US keys with a nontrivial mapping. Require a single physical key
# for both Shift states; never introduce synthetic modifier transitions.
lo = "abcdefghijklmnopqrstuvwxyz1234567890-=[]\\;'\x60,./"
hi = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()_+{}|:"~<>?'
usages = [*range(4, 40), *range(45, 50), *range(51, 57)]
assert len(src) == 95 and src[0] == " " and len(lo) == len(hi) == len(usages)
table = list(range(0x39))
for i, code in enumerate(usages):
    key = lo.index(src[ord(lo[i]) - 32])
    assert src[ord(hi[i]) - 32] == hi[key], "Layout requires synthetic modifiers"
    table[code] = usages[key]
assert sorted(table) == list(range(len(table)))
print("// Generated from assets/layouts.inc (shouzibilu, GPL-3.0).")
print("let dvorakMod: [UInt8] =", table)
