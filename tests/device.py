"""A private loopback instance of the same server as the X4."""
import hashlib
import http.client
import os
from pathlib import Path
import subprocess
import tempfile
from urllib.parse import quote, urlsplit

TOKEN = "TEST-CODE"
BINARY = os.environ.get("WRITER_EXE", "build/host/pocket-writer")
AUTH = {"X-Writer-Token": TOKEN}
CREATE = {"If-None-Match": "*"}


def file_url(name):
    return "/api/file?name=" + quote(name, safe="")


def tag(content):
    return '"' + hashlib.sha256(content).hexdigest() + '"'


class Device:
    def __init__(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name) / "Writer"
        self.process = subprocess.Popen(
            [BINARY, "--root", str(self.root), "--serve", "0"],
            env={**os.environ, "WRITER_TOKEN": TOKEN}, stdout=subprocess.PIPE, text=True,
        )
        self.url = self.process.stdout.readline().strip()
        if not self.url.startswith("http://127.0.0.1:"):
            self.close()
            raise RuntimeError("server failed to start")
        self.port = urlsplit(self.url).port

    def close(self):
        self.process.terminate()
        self.process.wait(timeout=5)
        self.process.stdout.close()
        self.temp.cleanup()

    def request(self, method, path, data=None, headers=None, auth=True):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        try:
            conn.request(method, path, body=data, headers={**(AUTH if auth else {}), **(headers or {})})
            response = conn.getresponse()
            return response.status, response.read(), response.headers
        finally:
            conn.close()
