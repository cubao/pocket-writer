"""
PlatformIO post script adapted from CrossMux. The first three patches come
from CrossPoint. Patches 4–12 cover portable byte access and interrupted directory updates.

The patches in `scripts/sdfat_patches/` make USE_SEPARATE_FAT_CACHE
overridable, invalidate the sector cache after a failed read, and write the
FAT cache before the data cache on sync (see the file headers). They target
SdFat 2.3.1 only.

SdFat is a registry dependency. Only patch the copy that this environment builds:
  * the target must live under this project's `.pio/libdeps/<env>/`
  * `library.properties` must say version 2.3.1
  * each target file must hash to the reviewed upstream or patched bytes
Any mismatch fails the build instead of compiling an unreviewed cache.
Upgrading SdFat therefore requires re-reviewing the patches and hashes.

All patches are checked before any file is changed, and already-patched
files are left untouched so incremental builds do not recompile SdFat.
"""

import hashlib
import os
from pathlib import Path
import subprocess


# Reviewed upstream and patched bytes. A dependency upgrade requires re-review.
PATCHES = (
    ("0001-invalidate-failed-cache-fill.patch", "src/common/FsCache.cpp",
     "ba4f99dd660c7c6a747b20abcf11354379aa689115d1ee1ad1cf9577706a67bb",
     "f46a551f97c674ab00c9c25385af7c370a776725f17e14502fcc357858f583da"),
    ("0002-allow-separate-fat-cache-override.patch", "src/SdFatConfig.h",
     "7889975cad262158e1623c873730210c41c55c2198830d668952b82e588ff7cc",
     "32104db82acc857b70c7fe20740afbffa9f7dee0a7c685c106febfa989fdbe77"),
    ("0003-sync-fat-before-data-cache.patch", "src/FatLib/FatPartition.h",
     "fb91c81beac2779a0d4b08e886a5fefdf8062b8ad422ccec4e178ae4e88b72e5",
     "10d66a5d2424ed9c6919a9dc65305ebd5854170bdeea29f4b7c70f57bee929af"),
    ("0004-FatFile.patch", "src/FatLib/FatFile.cpp",
     "c1757a57ea134df2aab650d2db109b7d731f66cf309e5a070a9b50667c258948",
     "3024b9c67c7530c8155c71a937b9839280814d0ed46d96f611acf066d24d8ede"),
    ("0005-ExFatName.patch", "src/ExFatLib/ExFatName.cpp",
     "65b68473f51e97820fa6fd477addc14c247810902e3b77b5a4fe69849a6988a8",
     "80f89b536023c02da63ed659d275a657d2b7297685dc066a48dcde5659b46759"),
    ("0006-ExFatFileWrite.patch", "src/ExFatLib/ExFatFileWrite.cpp",
     "439e1fe566bc04c8e53962eeb8bdd91c89d5358cfff20bcf8be90c742e683ea4",
     "a1ba49809556b5a2564b370967c8edeaf8057010c844cac2e3e2f069f003858c"),
    ("0007-FsStructs.patch", "src/common/FsStructs.h",
     "e7f2f85ce6dfdc915fdb7cf558b6a404c20437d0475bc4a9f9f56d263011d1e4",
     "4e9aa51c92c8c5c8d5d802841b5ff723b1cd10b8300bdbfecdf141e93d2f9918"),
    ("0008-FatFileLFN.patch", "src/FatLib/FatFileLFN.cpp",
     "e7a13328625505c5f2c18279087a36d90b308bc7c97513371a6ce14884026be2",
     "55eb1c9309e29d7d252c732c04ef81d82c09ea72091a2fc24fb4ba056e73d8d2"),
    ("0009-FatFile-header.patch", "src/FatLib/FatFile.h",
     "42355cd5bf5dc6e37b13931922e029a7c2a64bc409e7b3e56b632021ee925644",
     "d57c394bdf9b189a558b1c7b10770dfbbd033d34d50cc276b39724187ca19ae2"),
    ("0010-ExFatFile-header.patch", "src/ExFatLib/ExFatFile.h",
     "a0863afa1035a8dd799e8d17899a62369f9b50b3916a197ce99504ba3cb8ab13",
     "110d2959e518906bf57172672823a3354000a3050d0852091fc2119b6a5f82ac"),
    ("0011-FsFile-header.patch", "src/FsLib/FsFile.h",
     "4c77e48772c707876f56c48ab71dbfb0b66f4de12375ead237c8d929d7755126",
     "5fb20e23f32c07afa5d82062413196f8d49b7cd5f9f1a7248de24a9165a218b5"),
    ("0012-ExFatFile.patch", "src/ExFatLib/ExFatFile.cpp",
     "ebcdb4c15e9200caf15a93095a37428d987e96da0f85733104550373ce6f0aa0",
     "9f2030b0a412f177384da79a5a7476bac9a3c933fdf909bd9841b54adb48c657"),
)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def is_within(path, root):
    return path.is_relative_to(root)


def apply_patches(project_dir, dependency_dir):
    project = Path(project_dir).resolve()
    dependency = Path(dependency_dir).resolve()
    local_root = project / ".pio" / "libdeps"
    if not is_within(dependency, local_root):
        raise RuntimeError("SdFat must be inside this project's .pio/libdeps")
    properties = dependency / "library.properties"
    targets = [properties] + [dependency / patch[1] for patch in PATCHES]
    for target in targets:
        if not is_within(target.resolve(), dependency) or not target.is_file():
            raise RuntimeError("Missing or escaping SdFat patch target: " + target.name)
    if "version=2.3.1" not in properties.read_text().splitlines():
        raise RuntimeError("SdFat patches require version 2.3.1")

    # Archive dependencies must not discover the enclosing application Git repo.
    process_env = {key: os.environ[key] for key in ("HOME", "PATH", "TMPDIR", "LANG") if key in os.environ}
    process_env.update(GIT_CEILING_DIRECTORIES=str(dependency.parent),
                       GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1")
    pending = []
    for name, relative, upstream, patched in PATCHES:
        target = dependency / relative
        current = digest(target)
        if current not in (upstream, patched):
            raise RuntimeError("Unrecognized SdFat source: " + relative)
        patch = project / "scripts" / "sdfat_patches" / name
        # Validate the entire set before changing any dependency files.
        command = ["git", "apply", "--check"]
        if current == patched:
            command.append("--reverse")
        result = subprocess.run(command + [str(patch)], cwd=dependency,
                                env=process_env, capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError("SdFat patch does not apply: " + name + "\n" + result.stderr)
        if current == upstream:
            pending.append((patch, target, patched))
    for patch, target, expected in pending:
        subprocess.run(["git", "apply", str(patch)], cwd=dependency, env=process_env, check=True)
        if digest(target) != expected:
            raise RuntimeError("Unexpected patched SdFat source: " + target.name)
        print("Applied SdFat patch: " + patch.name)


def patch_selected_dependency(env):
    # PioArduino's SDK-only pass clears lib_deps; the later app pass resolves them.
    if env.get("ARDUINO_LIB_COMPILE_FLAG") == "Build":
        return
    # A post: script sees the resolved library builders on the first build too.
    selected = [builder for builder in env.GetLibBuilders()
                if builder.name == "SdFat" and builder.is_dependent]
    if len(selected) != 1:
        raise RuntimeError("Expected exactly one selected SdFat dependency")
    dependency = Path(selected[0].path).resolve()
    environment_root = Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env["PIOENV"]
    if not is_within(dependency, environment_root.resolve()):
        raise RuntimeError("SdFat is outside the selected environment's dependencies")
    apply_patches(env["PROJECT_DIR"], dependency)


if "Import" in globals():
    Import("env")  # noqa: F821 -- supplied by SCons
    patch_selected_dependency(env)  # noqa: F821

elif __name__ == "__main__":
    root = Path(__file__).resolve().parents[1]
    apply_patches(root, root / ".pio/libdeps/x4/SdFat")
