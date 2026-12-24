#!/usr/bin/env python3
"""把 X4 文稿同步到专用本地 Git 仓库。默认只拉取，不调用 git push。"""
from __future__ import annotations

import argparse
import fcntl
import getpass
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile
import unicodedata
from urllib.parse import quote, urlsplit

MAX_FILES, MAX_CHARS, MAX_NAME = 64, 6144, 80
MAX_BYTES = MAX_CHARS * 4 + 3
STATE = "pocket-writer.json"


class SyncError(Exception):
    pass


class UnsupportedDraft(SyncError):
    """An existing entry on the SD card that the firmware refuses to open."""


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def valid_name(name):
    if not isinstance(name, str) or not name.lower().endswith((".md", ".txt")):
        return False
    if name.startswith((".", " ")) or ".." in name or name.rsplit(".", 1)[0].endswith(" "):
        return False
    if re.fullmatch(r"con|aux|nul|prn|(?:com|lpt)[0-9]", name.split(".")[0], re.I):
        return False
    if re.search(r'[/\\:*?"<>|~\x00-\x1f\x7f-\x9f\u2028-\u202e\u2066-\u2069\ufeff]', name):
        return False
    if any(ord(c) > 0xFFFF or 0xD800 <= ord(c) <= 0xDFFF for c in name):
        return False
    return len(name.encode()) <= MAX_NAME


def validate(data, name):
    if len(data) > MAX_BYTES:
        raise SyncError(f"{name} 超出 {MAX_BYTES} 字节")
    try:
        text = data.decode("utf-8-sig")
    except UnicodeDecodeError:
        raise SyncError(f"{name} 需要 UTF-8 纯文本") from None
    if "\r\n" in text and "\n" in text.replace("\r\n", ""):
        raise SyncError(f"{name} 混用了 CRLF 和 LF")
    text = text.replace("\r\n", "\n")
    if re.search(r"[\x00-\x08\x0b-\x1f\x7f-\x9f]", text):
        raise SyncError(f"{name} 含有不支持的控制字符")
    if len(text) > MAX_CHARS:
        raise SyncError(f"{name} 超出 {MAX_CHARS} 字符")


def check_aliases(names):
    seen = {}
    for name in names:
        key = unicodedata.normalize("NFC", name).casefold()
        if key in seen and seen[key] != name:
            raise SyncError(f"文件名可能冲突，请先改名 {seen[key]!r} 和 {name!r}")
        seen[key] = name


class Device:
    def __init__(self, url, token):
        parsed = urlsplit(url)
        if (parsed.scheme != "http" or not parsed.hostname or parsed.username is not None
                or parsed.query or parsed.fragment or parsed.path not in ("", "/")):
            raise SyncError("请提供设备的 HTTP 根地址")
        if not token or not token.isascii() or not token.isprintable():
            raise SyncError("请输入屏幕上的同步码")
        self.host, self.port = parsed.hostname, parsed.port or 80
        self.token = token

    def request(self, method, path, data=None, **headers):
        # Connect directly. Never forward the code through a proxy or redirect.
        conn = http.client.HTTPConnection(self.host, self.port, timeout=12)
        try:
            conn.request(method, path, data, {"X-Writer-Token": self.token, **headers})
            response = conn.getresponse()
            if response.status == 412:
                raise SyncError("设备文稿已变化，请重新同步")
            if response.status == 401:
                raise SyncError("同步码错误或已失效")
            if method == "GET" and path.startswith("/api/file?") and response.status in (400, 413):
                raise UnsupportedDraft("需要 UTF-8 纯文本和统一换行符" if response.status == 400
                                       else f"超过 {MAX_CHARS} 字符")
            if response.status not in (200, 201):
                raise SyncError(f"设备返回 HTTP {response.status}，请求路径 {path}")
            payload = response.read(MAX_BYTES + 1)
            if response.getheader("Content-Length") != str(len(payload)) or len(payload) > MAX_BYTES:
                raise SyncError("响应长度不符")
            return payload, response.getheader("ETag")
        finally:
            conn.close()

    @staticmethod
    def path(name):
        return "/api/file?name=" + quote(name, safe="")

    def fetch(self):
        listing = json.loads(self.request("GET", "/api/files")[0])
        if not isinstance(listing, dict) or listing.get("api") != 1:
            raise SyncError("不支持的设备接口")
        files = listing.get("files")
        if not isinstance(files, list) or len(files) > MAX_FILES:
            raise SyncError("设备文稿列表无效")
        result = {}
        for entry in files:
            name = entry.get("name") if isinstance(entry, dict) else None
            if not valid_name(name) or name in result:
                raise SyncError(f"设备文稿名无效或重复 {name!r}")
            size = entry.get("size")
            if type(size) is not int or size < 0:
                raise SyncError(f"设备文稿大小无效 {name!r}")
            result[name] = size
        check_aliases(result)
        for name, length in result.items():
            try:
                if length > MAX_BYTES:
                    raise UnsupportedDraft(f"超过 {MAX_BYTES} 字节")
                data, tag = self.request("GET", self.path(name))
            except UnsupportedDraft as error:
                # Keep the name occupied even without bytes. --two-way must
                # never treat this as a missing file and try to publish over it.
                result[name] = None
                print(f"跳过设备文稿 {name}，{error}。请在卡上检查原文件。")
                continue
            if len(data) != length or tag != '"' + sha(data) + '"':
                raise SyncError(f"{name} 传输校验失败或内容已变，请重试")
            validate(data, name)
            result[name] = data
        return result

    def upload(self, name, data, base):
        headers = {"If-Match": '"' + base + '"'} if base else {"If-None-Match": "*"}
        _, tag = self.request("PUT", self.path(name), data, **headers)
        if tag != '"' + sha(data) + '"':
            raise SyncError(f"{name} 上传校验失败，请重新同步")


def read_file(path, limit=MAX_BYTES):
    if path.is_symlink():
        raise SyncError(f"拒绝符号链接 {path}")
    if not path.exists():
        return None
    with os.fdopen(os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), "rb") as file:
        if not stat.S_ISREG(os.fstat(file.fileno()).st_mode):
            raise SyncError(f"需要普通文件 {path}")
        data = file.read(limit + 1)
    if len(data) > limit:
        raise SyncError(f"文件过大 {path}")
    return data


def write_file(path, data, previous):
    """Publish complete bytes and refuse a changed working copy."""
    if previous == data:
        return
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as file:
        tmp = Path(file.name)
        try:
            file.write(data)
            file.flush()
            os.fsync(file.fileno())
            if previous is None:
                os.link(tmp, path)
            else:
                if read_file(path, max(MAX_BYTES, len(previous))) != previous:
                    raise SyncError(f"{path} 同步时发生变化，请重试")
                os.replace(tmp, path)
        finally:
            tmp.unlink(missing_ok=True)


def check_dir(path):
    if path.is_symlink() or (path.exists() and not path.is_dir()):
        raise SyncError(f"需要真实目录 {path}")


class Repository:
    def __init__(self, root, dry_run):
        self.root = root.expanduser().absolute()
        self.drafts = self.root / "drafts"
        self.conflicts = self.root / "conflicts"
        self.gitdir = self.root / ".git"
        self.state = self.gitdir / STATE
        self.dry_run = dry_run
        self.lock = None
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_") and k != "WRITER_TOKEN"}

    def git(self, *args, diff=False):
        result = subprocess.run(
            ["git", "--literal-pathspecs", "-c", "core.autocrlf=false", "-c", "core.safecrlf=false",
             "-c", "core.hooksPath=/dev/null", "-c", "core.attributesFile=/dev/null",
             "-c", "commit.gpgSign=false", "-c", "user.name=Pocket Writer",
             "-c", "user.email=pocket-writer@localhost", *args],
            cwd=self.root, env=self.env, capture_output=True, text=True,
        )
        if result.returncode == 1 and diff:
            return True
        if result.returncode:
            raise SyncError(result.stderr.strip() or "Git 操作失败")
        return False if diff else result.stdout.strip()

    def __enter__(self):
        for folder in (self.root, self.gitdir, self.drafts, self.conflicts):
            check_dir(folder)
        self.old = None
        if not self.root.exists() or not any(self.root.iterdir()):
            if self.dry_run:
                return self
            self.root.mkdir(parents=True, exist_ok=True)
            self.git("init", "-q", "--template=")
            write_file(self.state, b'{"version":1,"base":{},"pending":{}}\n', None)
        elif not self.gitdir.is_dir() or not self.state.is_file():
            raise SyncError("请指定新的空目录或由本工具初始化的文稿仓库")
        if not self.dry_run:
            fd = os.open(self.gitdir / "pocket-writer.lock", os.O_RDWR | os.O_CREAT | os.O_NOFOLLOW, 0o600)
            self.lock = os.fdopen(fd, "rb+")
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                self.lock.close()
                raise SyncError("该文稿仓库正在同步") from None
        try:
            if Path(self.git("rev-parse", "--show-toplevel")).resolve() != self.root.resolve():
                raise SyncError("Git 工作目录与文稿仓库不一致")
            if self.git("diff", "--cached", "--quiet", "--", diff=True):
                raise SyncError("文稿仓库已有暂存修改，请先处理")
            self.old = read_file(self.state, 1024 * 1024)
            if not self.dry_run:
                self.drafts.mkdir(exist_ok=True)
            return self
        except Exception:
            self.__exit__()
            raise

    def __exit__(self, *_):
        if self.lock:
            self.lock.close()

    def load(self):
        if self.old is None and self.dry_run:
            return {"version": 1, "base": {}, "pending": {}}
        state = json.loads(self.old or b"{}")
        if not isinstance(state, dict) or state.get("version") != 1:
            raise SyncError("同步记录版本不匹配")
        for field in ("base", "pending"):
            if not isinstance(state.get(field), dict):
                raise SyncError("同步记录无效")
            for name, value in state[field].items():
                if not valid_name(name) or not isinstance(value, str) or not re.fullmatch("[0-9a-f]{64}", value):
                    raise SyncError("同步记录无效")
        return state

    def local(self):
        result = {}
        if self.drafts.is_dir():
            for path in self.drafts.iterdir():
                if path.is_symlink():
                    raise SyncError(f"拒绝符号链接 {path}")
                if not path.name.lower().endswith((".md", ".txt")):
                    continue
                if not valid_name(path.name):
                    raise SyncError(f"请先修改不支持的文件名 {path.name!r}")
                data = read_file(path)
                if data is None:
                    raise SyncError(f"读取时文件消失 {path}")
                validate(data, path.name)
                result[path.name] = data
        return result

    def snapshot(self, name, data, *, required=False):
        directory = self.conflicts / sha(data)
        check_dir(directory)
        path = directory / name
        saved = read_file(path)
        if saved is not None and saved != data:
            raise SyncError(f"冲突快照被修改 {path}")
        if required and saved is None:
            raise SyncError(f"请先同步并核对设备版本 {name}")
        if not self.dry_run and not required:
            directory.mkdir(parents=True, exist_ok=True)
            write_file(path, data, saved)
        return path

    def finish(self, state, expected):
        if self.dry_run:
            return
        # Never use git add . or include a user's other work in the commit.
        paths = []
        for path, data in expected.items():
            if read_file(path) != data:
                raise SyncError(f"提交前文件发生变化 {path}")
            paths.append(str(path.relative_to(self.root)))
        if paths:
            self.git("add", "-f", "--", *paths)
            if self.git("diff", "--cached", "--quiet", "--", *paths, diff=True):
                self.git("commit", "-q", "--only", "-m", "同步 X4 文稿", "--", *paths)
                print("本地提交", self.git("rev-parse", "--short", "HEAD"))
        encoded = (json.dumps(state, ensure_ascii=False, sort_keys=True, indent=2) + "\n").encode()
        write_file(self.state, encoded, self.old)


def sync(device, repo, remote, two_way, resolved):
    state = repo.load()
    base, pending = state["base"], state["pending"]
    local = repo.local()
    check_aliases(set(local) | set(remote))
    for name in resolved:
        if name not in local or remote.get(name) is None or pending.get(name) != sha(remote[name]):
            raise SyncError(f"缺少当前设备版本的冲突记录，请先同步并核对 {name!r}")
        repo.snapshot(name, remote[name], required=True)

    expected = {}
    conflicts = 0
    skipped = 0
    for name in sorted(set(local) | set(remote)):
        src, dst = remote.get(name), local.get(name)
        if name in remote and src is None:
            skipped += 1
            continue
        old = base.get(name)
        source = sha(src) if src is not None else None
        target = sha(dst) if dst is not None else None
        path = repo.drafts / name
        if src is None and old is not None:
            # A trash/rename on the X4 must not resurrect the old name.
            print("设备已无此稿，保留本地", name)
            continue
        if source == target:
            pass
        elif dst is None or target == old:
            print("拉取", name)
            if not repo.dry_run:
                write_file(path, src, dst)
            dst = src
        elif source == old or name in resolved:
            if not two_way:
                print("仅本地修改，暂不上传", name)
                continue
            print("上传", name)
            if not repo.dry_run:
                if read_file(path) != dst:
                    raise SyncError(f"上传前文件发生变化 {path}")
                device.upload(name, dst, source)
        else:
            snapshot = repo.snapshot(name, src)
            print("冲突，保留本地和设备原稿，设备快照", snapshot)
            expected[snapshot] = src
            pending[name] = source
            conflicts += 1
            continue
        base[name] = sha(dst)
        pending.pop(name, None)
        expected[path] = dst
    repo.finish(state, expected)
    if conflicts:
        print(f"{conflicts} 处冲突，合并后可用 --two-way --resolve 文件名")
        return 2
    return 3 if skipped else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", required=True, type=Path, help="专用文稿目录，首次使用空目录")
    parser.add_argument("--url", default="http://192.168.4.1", help="设备的 HTTP 根地址")
    parser.add_argument("--two-way", action="store_true", help="将本地新稿和单端修改上传至 X4")
    parser.add_argument("--resolve", action="append", default=[], metavar="NAME", help="以本地合并稿解决指定冲突")
    parser.add_argument("--dry-run", action="store_true", help="只比较，不写文件、上传或提交")
    args = parser.parse_args()
    if args.resolve and not args.two_way:
        parser.error("--resolve 需要 --two-way")
    if args.dry_run:
        print("预演模式，不修改两端")
    device = Device(args.url, os.environ.get("WRITER_TOKEN") or getpass.getpass("X4 同步码：").strip())
    remote = device.fetch()
    with Repository(args.repo, args.dry_run) as repo:
        return sync(device, repo, remote, args.two_way, set(args.resolve))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (SyncError, OSError, http.client.HTTPException, ValueError) as error:
        sys.exit(f"同步未完成，{error}")
