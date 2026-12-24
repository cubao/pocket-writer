"""Watch the OS serial inventory without opening or resetting a device."""
import argparse
import sys
import time


def find_port(samples):
    """Require the same single native USB Serial/JTAG port on consecutive polls."""
    last = None
    seen = False
    for devices in samples:
        matches = {p.device for p in devices if (p.vid, p.pid) == (0x303A, 0x1001)}
        if len(matches) > 1:
            raise ValueError("发现多个 Espressif 串口，请只连接目标 X4 后重试。")
        current = next(iter(matches), None)
        if current and current == last:
            return current
        seen |= current is not None
        last = current
    if seen:
        raise ValueError("Espressif 串口只短暂出现，尚未建立稳定连接。")
    raise ValueError("未检测到 Espressif USB 串口 (303a:1001)。请确认 X4 已开机并使用数据线连接。")


def inventory(wait):
    from serial.tools.list_ports import comports

    deadline = time.monotonic() + wait
    yield comports()
    while True:
        time.sleep(0.2)
        yield comports()
        if time.monotonic() >= deadline:
            return


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wait", type=int, default=0, help="seconds to watch for a USB connection")
    args = parser.parse_args()
    if args.wait < 0:
        parser.error("--wait must be non-negative")
    try:
        port = find_port(inventory(args.wait))
    except ImportError:
        sys.exit("需要 pyserial，请先在项目虚拟环境中安装 requirements.txt。")
    except (ValueError, OSError) as error:
        sys.exit(str(error))
    print(f"Espressif USB Serial/JTAG (303a:1001)  {port}")
    print("仅列出候选端口。尚未打开串口或确认 X4 型号、芯片与分区。")
