# Pocket Writer 开发约定

## 目标与边界

- 产品只有一条主线。阅星曈 X4 原版（ESP32-C3、无 PSRAM）接 BLE 键盘，用 szvim 离线写 UTF-8 纯文本，在 microSD 卡保存，再按需交给浏览器或本地 Git。避免引入电子书渲染、联网账号、阅读书架、插件运行时和常驻服务。
- 本仓库是开发目标。`../crossmux`、`../crosspoint-reader`、`~/git/shouzibilu` 用于追溯和对照。日常构建不依赖它们。移植时记录提交、来源、许可及本地修改，见 [NOTICE.md](NOTICE.md)。
- 用户要求分步提交。按功能或独立修复提交，先查看已有修改，保留用户的工作。构建产物、个人文稿、网络凭据、设备备份及本机路径配置不要入库。提交不包含远程推送。
- 按[上机清单](docs/bringup.md)区分主机测试、USB 识别、设备备份、写卡校验、设备刷写和实机启动。`make usb-check` 只查询串口列表。当前设备已改用 USB 读卡器和 CrossPoint 的 SD 升级入口。`make sd-image` 只在本机打包。保留卡上的原有文件，用单独命名的应用包，安全卸载并重新挂载核对哈希。备份和串口日志留在仓库外。

## 代码入口

| 位置 | 职责 |
| --- | --- |
| `core/editor/` | 手自笔录 szvim 移植、输入法、UTF-8 与列宽。文件命令经回调交给工作区 |
| `core/workspace.*`、`storage.*` | 一次一份文稿、自动保存、列表、文件名校验、版本检查、临时文件与恢复 |
| `core/keyboard.*`、`layout.*`、`screen.*` | 键盘映射、软换行、光标与 800×480 单色画面 |
| `src/main.cpp`、`boot_recovery.*`、`device.*` | X4 启动、双槽恢复、NVS、按键、电源与写作、同步、休眠之间的状态切换 |
| `src/sd_files.*`、`x4_panel.*`、`keyboard_panel.*`、`hotspot.*` | SD、共享 SPI、蓝牙配对界面与临时热点 |
| `lib/` | 从 FreeInk SDK 导入的硬件库。`BleKeyboardHost` 在本仓维护，`KeyboardReports` 处理 HID 报告 |
| `core/sync_server.*`、`web/index.html`、`scripts/sync.py` | 固件和主机共用的 HTTP 接口、离线单页、电脑端三方比较和本地 Git |
| `host/`、`tests/` | 回放、回环服务、SDL2 模拟器、无线替身及内存盘。不会编入固件 |
| `macos/` | 独立的 Pocket Keys 蓝牙键盘。只接收已启用且获得焦点的应用窗口事件。复用 `assets/layouts.inc`，独立构建，不编入 X4 |
| `assets/`、`core/assets.S` | 两个只读二进制资源、索引、布局与网页的链接入口。见[重建说明](docs/assets.md) |

## 需要保持的行为

- 固件禁用 C++ 异常。估算栈、峰值堆和最大连续分配，尤其注意 UTF-32 副本、撤销、块选区和 BLE 与 Wi-Fi 的生命周期。保持单帧缓冲。屏幕刷新未结束时不得改写缓冲或并发读写共享 SPI 上的 SD。
- `Workspace` 在 `Editor::Key` 返回后处理换稿。任何保存失败保留内存原文和可恢复的磁盘数据。离开编辑前处理预编辑和保存结果，停止 BLE 后再开热点。退出同步后先关 Wi-Fi，再重读稿件并启动 BLE。
- 提交新稿和替换都要关闭、回读并比较字节。不能直接截断旧稿。恢复时注意 FAT 重命名产生的空占位或两个目录项指向同一簇链。改动存储流程需同时跑主机故障测试和 `make card-test`。
- 文件名、内容、键盘报告、上传和响应均按外部输入检查。更改容量时同步 `core/` 的常量、`scripts/sync.py`、接口测试和 README。网页按纯文本显示，禁止把文稿插入 HTML。新建要求不存在，替换要求读到的版本相同。
- 同步只触及文稿目录。默认拉取，不传播删除或静默处理冲突。Git 仓库独立于固件。测试只使用临时目录、回环地址和模拟卡。不要向日志写入正文、拼音、同步码或热点密码。主机试验服务需在本地终端展示一次生成的同步码。

## 验证与维护

```sh
make test
make sanitize
make simulator
make firmware
make card-test
git diff --check
```

- `make test` 编译主机程序并运行 C++、HTTP、Git 和确定性按键压力测试。`make sanitize` 开启 ASan 和 UBSan。可运行 `build/sanitize/editor_stress 400 10000` 做 400 万次按键回归。若失败，第三个参数为起始种子。
- `make simulator` 需要 SDL2。只构建和无窗口测试，`make sim` 才打开窗口。命令行回放和本机同步示例见 [README](README.md)。
- 修改 Pocket Keys 时在 macOS 上运行 `make mac-test`、`make mac` 和 `make mac-preview`。测试使用合成按键和固件实际解码器。实机验证要区分服务注册、广播、订阅及 X4 显示结果。保持通知加密、单接收端和失焦释放。不要记录键值或全局监听键盘。详见 [Pocket Keys](macos/README.md)。
- `make web-test` 是可选真实浏览器测试。在虚拟环境中执行 `python -m pip install playwright==1.63.0` 和 `python -m playwright install chromium --only-shell`，或用 `CHROMIUM` 指向兼容的本机 Chromium 可执行文件。`WRITER_SCREENSHOTS=build/web make web-test` 可生成截图。测试使用虚构文稿。
- `make firmware` 使用 `requirements.txt` 中固定的 PlatformIO，随后执行 `make image-check`。`make card-test` 使用这次构建安装的 SdFat 2.3.1，在进程内模拟 FAT32 和 exFAT，不访问实际存储设备。
- `scripts/patch_sdfat.py` 校验来源与结果哈希，只补丁本项目 `.pio/libdeps/x4/SdFat`。更新依赖需一起复核补丁、哈希、干净安装和重复执行。改动 `.incbin` 资源时保持 CMake 和 `scripts/nimble.py` 的依赖一致。
- 仅在有意更新驱动时运行 `python3 scripts/import_freeink.py ../crossmux/freeink-sdk`。脚本会覆盖列出的上游文件并重做 SSD1677 单缓冲修正，先检查本地差异。修改编辑器时保留上游测试并新增设备边界用例。
