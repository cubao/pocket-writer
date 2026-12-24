"""Keep the FreeInk central and NimBLE on the same, single-peer C3 settings."""
from pathlib import Path

Import("env")  # noqa: F821

config = str(Path(env.subst("$PROJECT_DIR")) / "scripts" / "NimbleC3Config.h")


def configure(build_env, node):
    flags = build_env.get("CCFLAGS", []) + ["-include", config]
    obj = build_env.Object(node, CCFLAGS=flags)[0]
    build_env.Depends(obj, config)
    return obj


env.AddBuildMiddleware(configure, "*/NimBLE-Arduino/src/*")
env.AddBuildMiddleware(configure, "*/BleKeyboardHost/src/BleKeyboardHost.cpp")

# .incbin inputs are invisible to SCons' normal header dependency scanner.
env.Depends("$BUILD_DIR/src/core/assets.S.o", ["$PROJECT_DIR/assets/pinyin.bin", "$PROJECT_DIR/assets/font.bin", "$PROJECT_DIR/web/index.html"])
