"""Copy just the X4 dependencies from the SDK pinned by CrossMux."""
from pathlib import Path
import shutil
import subprocess
import sys

REV = "c77ef90da4ffaa5e5ce35a238e572cc023260d5e"
ROOT = Path(__file__).resolve().parents[1]
FILES = {
    "hardware/BoardConfig": "include/BoardConfig.h include/MurphyM4Batch.h",
    "hardware/SDCardManager": "include/*.h src/SDCardManager.cpp src/SdmmcBlockDevice.h inject_build_flags.py",
    "hardware/PowerManager": "include/*.h src/*.cpp",
    "hardware/XteinkDetect": "include/*.h src/*.cpp",
    "hardware/InputManager": "include/InputManager.h src/*.cpp src/MultiTouchGestureMath.h",
    "display/FreeInkDisplay": """
        include/FreeInkDisplay.h include/GrayscaleCapabilities.h include/RefreshContext.h
        src/FreeInkDisplay.cpp src/bus/* src/driver/PanelDriver.h src/driver/X4ProTextAa.h
        src/driver/Ssd1677Driver.* src/driver/Uc8179Driver.* src/driver/Uc8279X4Driver.*
        src/lut/Ssd1677Luts.h src/lut/UltraChipDirectGrayLuts.h src/lut/Uc8279X3Luts.h src/lut/X4Pro*.h
    """,
    # BleKeyboardHost itself is a keyboard-only local port. Keep our host & report queue.
    "network/BleKeyboardHost": "src/HidKeymap.cpp src/HidKeymap.h",
}


def copy(src, dest):
    dest.parent.mkdir(exist_ok=True, parents=True)
    shutil.copyfile(src, dest)


def main(sdk):
    if subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=sdk, text=True).strip() != REV:
        sys.exit(f"Expected FreeInk SDK {REV}")
    if subprocess.check_output(["git", "status", "--porcelain"], cwd=sdk):
        sys.exit("Expected an unmodified FreeInk SDK")
    for filename in ("LICENSE", "NOTICE", "NOTICE.md"):
        copy(sdk / filename, ROOT / "licenses" / ("FreeInk-" + filename))
    for lib, patterns in FILES.items():
        base = sdk / "libs" / lib
        metadata = [] if base.name == "BleKeyboardHost" else ["library.json"]
        for pattern in [*metadata, *patterns.split()]:
            sources = sorted(base.glob(pattern))
            if not sources:
                sys.exit(f"Missing {base / pattern}")
            for src in sources:
                copy(src, ROOT / "lib" / base.name / src.relative_to(base))

    # The writer updates the screen with triggerDisplay() and retains its only
    # framebuffer through displayFinish(). Seed both SSD1677 planes at finish.
    driver = ROOT / "lib/FreeInkDisplay/src/driver/Ssd1677Driver.cpp"
    source = driver.read_text()
    stock = "_pendingFrameSync = _cfg.blackPulseClean && async;"
    if source.count(stock) != 1:
        sys.exit("Unexpected SSD1677 baseline logic")
    driver.write_text(source.replace(stock, """// Pocket Writer keeps the single buffer intact until displayFinish().
  _pendingFrameSync = async && (_cfg.blackPulseClean || prev == nullptr);"""))


if __name__ == "__main__":
    main(Path(sys.argv[1]))
