"""Optional browser test. Uses a new headless Chromium profile, no external network."""
import os
from pathlib import Path

from playwright.sync_api import expect, sync_playwright

from device import TOKEN, Device


def snapshot(page, name):
    if directory := os.getenv("WRITER_SCREENSHOTS"):
        Path(directory).mkdir(parents=True, exist_ok=True)
        page.screenshot(path=Path(directory, name + ".png"), full_page=True)


def exercise(page, device):
    original = b"\xef\xbb\xbf" + (
        "早上六点，我在江边等第一班渡轮。\r\n\r\n"
        "卖早点的阿姨掀开竹笼，白汽遮住了半条街。两位老人在下棋，棋盘就摆在一辆旧自行车的后座上。\r\n\r\n"
        "“往北走，过了桥就是码头。”她把豆浆递到我手里。\r\n\r\n"
        "我坐在石阶上，打开键盘，写下今天的第一句话。"
    ).encode()
    name = "01 江边的清晨.txt"
    draft = device.root / name
    draft.write_bytes(original)
    (device.root / "02 渡口笔记.md").write_text("# 渡口\n\n码头上的旅人。", encoding="utf-8")
    (device.root / "03 沿岸的灯.txt").write_text("一盏接着一盏，在雾里亮了起来。", encoding="utf-8")
    page.set_default_timeout(5000)
    page.goto(device.url)
    node = lambda selector: page.locator("#" + selector)
    snapshot(page, "join")
    node("code").fill("incorrect")
    node("code").press("Enter")
    expect(node("loginError")).to_contain_text("同步码")
    node("code").fill(TOKEN)
    node("code").press("Enter")
    expect(node("name")).to_have_text(name)
    expect(node("preview")).to_contain_text("第一班渡轮")
    expect(node("total")).to_have_text("3 / 64")
    snapshot(page, "desk")
    page.set_viewport_size({"width": 360, "height": 780})
    assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
    snapshot(page, "mobile")
    with page.expect_download() as download:
        node("download").click()
    assert download.value.suggested_filename == name
    assert download.value.path().read_bytes() == original
    (device.root / "03 'a' & 结束.txt").write_bytes(b"<b>raw text</b>")

    def select(action, filename, data):
        with page.expect_file_chooser() as picker:
            node(action).click()
        picker.value.set_files({"name": filename, "mimeType": "text/plain", "buffer": data})
        expect(node("confirm")).to_be_visible()

    select("replace", "rev.txt", b"cancelled")
    node("cancel").click()
    expect(node("confirm")).not_to_be_visible()
    assert draft.read_bytes() == original
    draft.write_bytes(b"new revision")
    select("replace", "rev.txt", b"local replacement")
    node("send").click()
    expect(node("feedback")).to_contain_text("已经改变")
    assert draft.read_bytes() == b"new revision"
    node("refresh").click()
    expect(node("preview")).to_have_text("new revision")
    select("replace", "rev.txt", b"local replacement")
    node("send").click()
    expect(node("preview")).to_have_text("local replacement")
    assert draft.read_bytes() == b"local replacement"
    select("upload", "书信.md", original)
    node("send").click()
    expect(node("name")).to_have_text("书信.md")
    assert (device.root / "书信.md").read_bytes() == original
    select("upload", "书信.md", b"do not overwrite")
    node("send").click()
    expect(node("feedback")).to_contain_text("同名文稿")
    assert (device.root / "书信.md").read_bytes() == original
    node("list").get_by_text("03 'a' & 结束.txt").click()
    expect(node("preview")).to_have_text("<b>raw text</b>")
    assert not node("preview").locator("b").count()
    node("disconnect").click()
    expect(node("code")).to_be_visible()
    expect(node("code")).to_have_value("")
    assert not page.evaluate("localStorage.length || sessionStorage.length")


if __name__ == "__main__":
    device = Device()
    try:
        with sync_playwright() as playwright:
            browser = playwright.chromium.launch(executable_path=os.getenv("CHROMIUM"))
            page = browser.new_page(viewport={"width": 1200, "height": 820})
            errors = []
            page.on("pageerror", lambda error: errors.append(str(error)))
            page.route("**/*", lambda route: route.continue_() if route.request.url.startswith(
                device.url + "/") else route.abort())
            exercise(page, device)
            assert not errors, errors
            browser.close()
        print("Browser upload, preview, download and stale-write tests passed.")
    finally:
        device.close()
