import json
import socket
import unittest

from device import CREATE, TOKEN, Device, file_url, tag


class Api(unittest.TestCase):
    def setUp(self):
        self.device = Device()
        self.addCleanup(self.device.close)
        self.root = self.device.root
        self.request = self.device.request

    def test_index_is_embedded_offline_and_requires_a_code_for_data(self):
        status, page, headers = self.request("GET", "/", auth=False)
        self.assertEqual(200, status)
        self.assertEqual("text/html", headers.get_content_type())
        self.assertIn(b"X-Writer-Token", page)
        self.assertNotIn(TOKEN.encode(), page)
        self.assertNotIn(b"https://", page)
        self.assertIn("frame-ancestors 'none'", headers["Content-Security-Policy"])

    def test_authentication_and_scope(self):
        (self.root / "draft.txt").write_bytes(b"private")
        (self.root / "other.jpg").write_bytes(b"binary")
        for path in ("/api/status", "/api/files", file_url("draft.txt"), "/api/files?token=" + TOKEN):
            status, body, headers = self.request("GET", path, auth=False)
            self.assertEqual(401, status)
            self.assertNotIn(b"private", body)
            self.assertNotIn("Access-Control-Allow-Origin", headers)
            self.assertEqual("no-store", headers["Cache-Control"])
        self.assertEqual(401, self.request("PUT", file_url("new.txt"), b"x", CREATE, False)[0])
        self.assertEqual(405, self.request("DELETE", file_url("draft.txt"))[0])
        self.assertEqual(404, self.request("GET", "/api/other")[0])
        status = json.loads(self.request("GET", "/api/status")[1])
        self.assertEqual(1, status["count"])
        self.assertEqual(6144, status["maxChars"])
        self.assertEqual("sync", status["mode"])
        self.assertEqual([{"name": "draft.txt", "size": 7}], json.loads(
            self.request("GET", "/api/files")[1])["files"])

    def test_roundtrip_and_compare_before_replace(self):
        name = "第一稿 + 50% #1 & 后记.md"
        path = file_url(name)
        original = b"\xef\xbb\xbf" + "中文\r\n".encode() * 700
        self.assertEqual(404, self.request("GET", path)[0])
        status, _, headers = self.request("PUT", path, original, CREATE)
        self.assertEqual(201, status)
        self.assertEqual(tag(original), headers["ETag"])
        status, body, headers = self.request("GET", path)
        self.assertEqual((200, original, tag(original)), (status, body, headers["ETag"]))
        self.assertEqual(412, self.request("PUT", path, b"", CREATE)[0])
        self.assertEqual(428, self.request("PUT", path, b"")[0])
        self.assertEqual(412, self.request("PUT", path, b"", {"If-Match": tag(b"old")})[0])
        self.assertEqual(original, (self.root / name).read_bytes())
        self.assertEqual(200, self.request("PUT", path, b"", {"If-Match": tag(original)})[0])
        self.assertEqual(b"", (self.root / name).read_bytes())
        self.assertEqual(0, json.loads(self.request("GET", "/api/files")[1])["files"][0]["size"])

    def test_reject_non_drafts_and_invalid_text(self):
        for name in ("../secret.txt", "/etc.txt", "sub/note.txt", r"a\b.txt", "x.txt.pw-old",
                     ".hidden.txt", "x.html", "not\x00a.txt", "COM1.md", "a" * 78 + ".txt"):
            self.assertEqual(400, self.request("PUT", file_url(name), b"hi", CREATE)[0])
        for data in (b"\x00bin", b"abc\xff", b"one\r\ntwo\n", b"\xed\xa0\x80"):
            self.assertEqual(400, self.request("PUT", file_url("bad.txt"), data, CREATE)[0])
        self.assertEqual(413, self.request("PUT", file_url("big.txt"), b"a" * 6145, CREATE)[0])
        self.assertFalse(list(self.root.iterdir()))
        data = "𠮷".encode() * 6144
        self.assertEqual(201, self.request("PUT", file_url("max.txt"), data, CREATE)[0])
        self.assertEqual(data, self.request("GET", file_url("max.txt"))[1])

    def raw(self, header, body=b""):
        with socket.create_connection(("127.0.0.1", self.device.port), timeout=4) as sock:
            sock.sendall(f"PUT /api/file?name=raw.txt HTTP/1.1\r\nX-Writer-Token: {TOKEN}\r\n"
                         f"If-None-Match: *\r\n{header}\r\n\r\n".encode() + body)
            return int(sock.recv(512).split()[1])

    def test_bad_lengths_conflicting_conditions_and_partial_body(self):
        self.assertEqual(411, self.raw("Accept: */*"))
        self.assertEqual(400, self.raw("Content-Length: 0\r\nContent-Length: 1"))
        self.assertEqual(400, self.raw("Transfer-Encoding: chunked"))
        self.assertEqual(400, self.raw("Content-Length: 0\r\nIf-Match: " + tag(b"")))
        self.assertEqual(413, self.raw("Content-Length: " + "9" * 60))
        self.assertEqual(431, self.raw("Long: " + "x" * 3072))
        with socket.create_connection(("127.0.0.1", self.device.port), timeout=4) as sock:
            sock.sendall(f"PUT /api/file?name=raw.txt HTTP/1.1\r\nX-Writer-Token: {TOKEN}\r\n"
                         "If-None-Match: *\r\nContent-Length: 20\r\n\r\nshort".encode())
        self.assertEqual(404, self.request("GET", file_url("raw.txt"))[0])
        self.assertEqual(201, self.raw("Content-Length: 4", b"done"))
        self.assertEqual(b"done", (self.root / "raw.txt").read_bytes())


if __name__ == "__main__":
    unittest.main()
