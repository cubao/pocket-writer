import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from check_usb import find_port


def port(name, vid=0x303A, pid=0x1001):
    return SimpleNamespace(device=name, vid=vid, pid=pid)


class UsbTest(unittest.TestCase):
    def test_ignores_unrelated_serial_devices(self):
        devices = [port("console", None, None), port("modem", 1), port("other", pid=2)]
        with self.assertRaisesRegex(ValueError, "未检测到"):
            find_port([devices, devices])

    def test_reconnect_requires_repeat(self):
        a, b = port("a"), port("b")
        with self.assertRaisesRegex(ValueError, "短暂"):
            find_port([[a], [], [a], [b]])
        self.assertEqual(find_port([[], [a], [], [b], [b, port("console", None, None)]]), "b")

    def test_does_not_choose_between_boards(self):
        with self.assertRaisesRegex(ValueError, "多个"):
            find_port([[port("a")], [port("a"), port("b")]])


if __name__ == "__main__":
    unittest.main()
