import os
from pathlib import Path
import subprocess
import sys
import unittest

from device import BINARY, TOKEN, Device

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "sync.py"


class Sync(unittest.TestCase):
    def setUp(self):
        self.device = Device()
        self.addCleanup(self.device.close)
        self.remote = self.device.root
        self.repo = self.remote.parent / "writing"
        self.drafts = self.repo / "drafts"
        self.env = {**os.environ, "WRITER_TOKEN": TOKEN}

    def sync(self, *args, code=0):
        result = subprocess.run(
            [sys.executable, str(SCRIPT), "--url", self.device.url, "--repo", str(self.repo), *args],
            capture_output=True, text=True, env=self.env, timeout=15,
        )
        self.assertEqual(code, result.returncode, result.stdout + result.stderr)
        self.assertNotIn(TOKEN, result.stdout + result.stderr)
        return result.stdout + result.stderr

    def git(self, *args):
        return subprocess.check_output(["git", "-C", str(self.repo), *args])

    def test_editor_to_git_to_editor(self):
        replay = [BINARY, "--root", str(self.remote)]
        subprocess.run([*replay, "--keys", "inihao ,shijie !<Esc>:w<Enter>"], check=True)
        self.sync("--dry-run")
        self.assertFalse(self.repo.exists())
        self.sync()
        self.assertEqual(self.git("show", "HEAD:drafts/draft.txt"), "你好，世界！".encode())
        self.assertEqual(b"", self.git("remote"))
        local = self.drafts / "draft.txt"
        local.write_text("从电脑回写", encoding="utf-8")
        self.sync()
        self.assertEqual("你好，世界！", (self.remote / "draft.txt").read_text(encoding="utf-8"))
        self.sync("--two-way", "--dry-run")
        self.assertEqual("你好，世界！", (self.remote / "draft.txt").read_text(encoding="utf-8"))
        self.sync("--two-way")
        subprocess.run([*replay, "--keys", "A!<Esc>:w<Enter>"], check=True)
        self.sync()
        self.assertEqual("从电脑回写！", local.read_text(encoding="utf-8"))
        self.sync("--two-way")
        self.assertEqual(b"3\n", self.git("rev-list", "--count", "HEAD"))
        self.assertEqual(b"", self.git("status", "--porcelain"))

    def test_roundtrip_original_bytes_file_names_and_missing_peer(self):
        name = "-[a] 1 & '中文' #1 +%.md"
        original = b"\xef\xbb\xbf" + b"line\r\n" * 1000
        (self.remote / name).write_bytes(original)
        self.sync()
        self.assertEqual(original, self.git("show", "HEAD:drafts/" + name))
        empty = self.drafts / "empty.txt"
        empty.write_bytes(b"")
        self.sync()
        self.assertFalse((self.remote / empty.name).exists())
        self.sync("--two-way")
        self.assertEqual(b"", (self.remote / empty.name).read_bytes())
        (self.remote / name).unlink()
        self.sync("--two-way")
        self.assertFalse((self.remote / name).exists())
        self.assertEqual(original, (self.drafts / name).read_bytes())
        empty.unlink()
        self.sync("--two-way")
        self.assertEqual(b"", empty.read_bytes())
        self.assertEqual(b"", self.git("status", "--porcelain"))

    def test_three_way_conflict_then_merge_with_fresh_etag(self):
        name = "day.txt"
        device, local = self.remote / name, self.drafts / name
        device.write_text("base")
        self.sync()
        device.write_text("device")
        local.write_text("laptop")
        self.sync("--two-way", code=2)
        copies = list((self.repo / "conflicts").glob("*/day.txt"))
        self.assertEqual(1, len(copies))
        self.assertEqual("device", copies[0].read_text())
        self.assertEqual("laptop", local.read_text())
        self.assertEqual("device", device.read_text())
        self.assertEqual(b"base", self.git("show", "HEAD:drafts/day.txt"))
        self.sync(code=2)
        self.assertEqual(b"2\n", self.git("rev-list", "--count", "HEAD"))
        device.write_text("device again")
        self.sync("--two-way", "--resolve", name, code=1)
        self.assertEqual("device again", device.read_text())
        self.sync(code=2)
        local.write_text("merged")
        self.sync("--two-way", "--resolve", name)
        self.assertEqual("merged", device.read_text())
        self.assertEqual(b"merged", self.git("show", "HEAD:drafts/day.txt"))
        self.assertEqual(b"", self.git("status", "--porcelain"))

    def test_new_name_collision_and_validation(self):
        self.sync()
        local = self.drafts / "new.txt"
        local.write_text("pc")
        device = self.remote / "new.txt"
        device.write_text("x4")
        self.sync("--two-way", code=2)
        self.assertEqual("pc", local.read_text())
        self.assertEqual("x4", device.read_text())
        local.write_bytes(device.read_bytes())
        self.sync()
        self.assertEqual(b"x4", self.git("show", "HEAD:drafts/new.txt"))
        local.write_bytes(b"\xff")
        self.sync("--two-way", code=1)
        self.assertEqual("x4", device.read_text())

    def test_foreign_entries_on_card_do_not_hide_good_drafts_or_allow_overwrite(self):
        bad = {"long.txt": b"z" * 6145, "binary.txt": b"\xff", "book.md": b"a" * 30000}
        (self.remote / "ok.txt").write_text("first")
        self.sync()
        for name, data in bad.items():
            (self.remote / name).write_bytes(data)
            (self.drafts / name).write_bytes(b"keep")
        (self.remote / "ok.txt").write_text("second")
        result = self.sync("--two-way", code=3)
        self.assertEqual(b"second", self.git("show", "HEAD:drafts/ok.txt"))
        for name, data in bad.items():
            self.assertIn(name, result)
            self.assertEqual(data, (self.remote / name).read_bytes())
            self.assertEqual(b"keep", (self.drafts / name).read_bytes())
        self.sync("--two-way", "--resolve", "binary.txt", code=1)
        self.assertEqual(b"\xff", (self.remote / "binary.txt").read_bytes())
        (self.remote / "long.txt").write_bytes(b"shorter")
        self.sync("--two-way", code=2)
        self.assertEqual(b"shorter", (self.remote / "long.txt").read_bytes())
        self.assertEqual(b"keep", (self.drafts / "long.txt").read_bytes())

    def test_reject_wrong_repo_and_local_symlinks(self):
        (self.remote / "test.txt").write_text("device")
        self.repo.mkdir()
        (self.repo / "work").write_text("unrelated")
        self.sync(code=1)
        self.assertFalse((self.repo / ".git").exists())
        (self.repo / "work").unlink()
        self.sync()
        original = self.repo.parent / "do-not-touch"
        original.write_text("unrelated")
        local = self.drafts / "test.txt"
        local.unlink()
        local.symlink_to(original)
        self.sync("--two-way", code=1)
        self.assertEqual("unrelated", original.read_text())
        self.assertEqual("device", (self.remote / "test.txt").read_text())

    def test_no_other_staged_or_working_files(self):
        (self.remote / "test.txt").write_text("first")
        self.sync()
        (self.repo / "other").write_text("unrelated")
        self.git("add", "other")
        (self.remote / "test.txt").write_text("second")
        self.sync(code=1)
        self.assertEqual("first", (self.drafts / "test.txt").read_text())
        self.assertEqual(b"other\n", self.git("diff", "--cached", "--name-only"))
        self.git("reset", "--quiet", "--", "other")
        self.sync()
        self.assertEqual(b"?? other\n", self.git("status", "--porcelain"))
        self.assertEqual(b"second", self.git("show", "HEAD:drafts/test.txt"))

    def test_no_repository_created_on_bad_authentication(self):
        self.env["WRITER_TOKEN"] = "WRONG"
        self.sync(code=1)
        self.assertFalse(self.repo.exists())


if __name__ == "__main__":
    unittest.main()
