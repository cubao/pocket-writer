# 来源和版本

| 参考项目 | 固定版本 | 复用范围 |
| --- | --- | --- |
| [手自笔录](https://github.com/cubao/shouzibilu) | `f45769d060e8218a5cfb79ee39a45f14a94344d5` | `editor/` 模态编辑器和终端操作习惯。[GPL-3.0](LICENSE)，[上游署名](licenses/shouzibilu-NOTICE.md) |
| [手自笔录 · 万象适配](https://github.com/cubao/shouzibilu/tree/7fbc6c304523a6e30f85902e7fbd786b18df811d) | `7fbc6c304523a6e30f85902e7fbd786b18df811d` | 万象 Lite v3 词典、万象 LTS 搭配、全拼拼写规则、双拼表和键盘布局。数据及代码署名见下文 |
| [CrossMux](https://github.com/0x1abin/crossmux) | `c2d4ad1f0a60657401ee77e64ed993562eaa3f44` | X4 构建参数、分区、面板探测、BLE 配置和无线切换顺序。[MIT](licenses/CrossMux-MIT.txt) |
| [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader) | `1967e86bb4657f63480e3e515c780d2afc1e6c01` | 参照 `CrossPointWebServerActivity` 按需启停 Wi-Fi 热点。[MIT](licenses/CrossPoint-Reader-MIT.txt) |

手自笔录的上游署名描述完整桌面发行版。本项目未打包其第三方桌面库、终端程序或完整搭配模型。

## X4 硬件

`lib/` 中的硬件库来自 CrossMux 固定的 [FreeInk SDK](https://github.com/0x1abin/freeink-sdk)
`c77ef90da4ffaa5e5ce35a238e572cc023260d5e`。驱动按 `scripts/import_freeink.py` 裁剪。蓝牙主机是在本仓库维护的移植版，保留扫描、连接、配对存储和重连，移除遥控器和翻页器处理。新增键盘报告过滤、短按修饰键、连发、队列溢出提示和随机配对码。重新导入脚本只更新蓝牙库的上游 `HidKeymap.*`。
保留 [MIT](licenses/FreeInk-LICENSE)、[Open X4 等上游署名](licenses/FreeInk-NOTICE) 和 [附加署名](licenses/FreeInk-NOTICE.md)。
SSD1677 驱动在单缓冲异步刷新结束后重建控制器的黑白和红色平面基线，变更由导入脚本重复应用。
分区表和 NimBLE 宏来自 CrossMux。使用其 C3 主机配置，采用 Arduino 预编译核心，未混入自定义核心的控制器链接脚本。
SD 应用包按 [CrossPoint 2.1.0](https://github.com/crosspoint-reader/crosspoint-reader/tree/67cd59b8ee37008f0d766fd36ee4be4cebf0fb50) 中的 `FirmwareBoardTag` 约定标注 X4 机型。使用 `SdFirmwareUpdateActivity` 对应的升级入口，只提供应用镜像，未引入其烧录器或分区写入代码。
开机恢复沿用同版 FreeInk SDK 的 `RecoveryBoot` 返回键与上翻键组合。本仓库增加了长按和松手检测，使用 ESP-IDF 校验并选择另一个已有应用，省去卡刷和直接改写启动记录的代码。

## 嵌入式资源

- `assets/pinyin.bin` 和索引使用 amzxyz 及 [rime-wanxiang-data 贡献者](https://github.com/amzxyz/rime-wanxiang-data/tree/20836e9d4fad502e2804e0a6b91c1072312b2bdc/dicts) 的万象 Lite 数据，按 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) 提供。手自笔录在 `e568bec469a8a691eeb2378392e15c843f71f4f7` 归并七张简体表，去声调、去重并转换词频，见[原始署名和修改说明](licenses/shouzibilu-NOTICE.md)。Pocket Writer 从其 `data/naive_pinyin.dict.txt` 筛选字库能显示的 1–6 字词，根据词长、分数、LTS 搭配及设备用语裁剪，合并音节与汉字编号，量化多字词分数并建立只读索引。详见[资源格式](docs/assets.md)。
- 同一资源还包含 amzxyz 及 [rime-wanxiang-data 贡献者](https://github.com/amzxyz/rime-wanxiang-data/releases/tag/LTS) 的万象简体 LTS 搭配模型子集，按 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) 提供。手自笔录将 2026-12-22 的 `wanxiang-lts-zh-hans.gram`（资源 920606382）转换为 `wanxiang.gram.bin`。Pocket Writer 从中筛选高分三字搭配、重新编号并统一加分。未打包其余长度或句尾记录。
- 双拼键表由手自笔录的 `naive_pinyin/src/shuangpin.cc` 和 `syllable.cc` 生成，源自水杉 [msime](https://github.com/metasequoiaime/msime) `48939e0bf2341ceb47064ec1306c98088ca91ad8`。键盘布局从手自笔录的 `data/keyboard-layouts.json` 转换。详见 [GPL-3.0 署名](licenses/shouzibilu-NOTICE.md)。
- Pocket Keys 通过 `macos/Tools/layout.py` 从上述布局表生成 Dvorak (Mod) 的 HID 键码映射，沿用同一许可。Mac 按键位置参考手自笔录同版 `macos/Sources/Keyboard.mm` 和 Apple SDK 的虚拟键常量，在本仓用 Swift 将按键转换为 HID 报告。
- `assets/font.bin` 是 Writer Mono 24px 单色点阵，从 Adobe [Source Han Mono SC Regular](https://github.com/adobe-fonts/source-han-mono) `4f24ea1fe8cfd63479ce64b318c78926d194e811` 的 `Regular/OTC/SourceHanMonoSC-Regular.otf` 取子集，拉伸窄字符并量化成一位像素。衍生字体按 [SIL OFL 1.1](licenses/Writer-Mono-OFL.md) 分发。

## 编辑器

`core/editor/`（除设备版 `engine.*` 外）改编自手自笔录 `editor/`。保留 GPL-3.0。移除 WASM 入口，使用无异常 UTF-8 校验和确定的列宽。预编辑保留原来的分流和选词动作，词表查找采用设备版定长表、固定上限的拼句路径和会话内选词记录。词典分数、词长和句尾语气词的加减分参考手自笔录 `7fbc6c3` 的 `naive_pinyin/src/lattice.cc` 和 `lattice_options.h`，设备版使用整数运算、最多五条路径，音节切分歧义优先比较相邻词频。连字符英文词处理和相应用例移植自 `7fbc6c3` 的 `editor/input_keys.h`、`editor/input.cc` 和 `tests/editor_test.cc`，设备版保留原来的翻页键与 48 键上限，切换中英文时确认连字符词。主机回归测试中的 `editor_test.cpp`、`test_framework.h`、`test_main.cpp` 改编自其 `tests/`，跳过浏览器桥接，候选断言使用实际词表。

## 构建依赖

- [SdFat 2.3.1](https://github.com/greiman/SdFat) 使用 [MIT 许可](licenses/SdFat-MIT.md)。`scripts/patch_sdfat.py` 和补丁 1–3 取自上述 CrossMux 版本，保留失败读失效、独立 FAT 缓存和先刷 FAT 再刷数据的改动。补丁 4–7 修正目录缓存读的空指针运算、exFAT 文件名与目录校验的中间值溢出、未对齐字段访问和小端 64 位读取。补丁 6、8–12 调整目录项写入和簇链释放顺序，处理重命名中断留下的重复引用和长文件名。脚本只处理本项目 `.pio/libdeps` 下校验匹配的副本。断电仍可能留下待文件系统检查回收的簇。
- [NimBLE-Arduino 2.5.1](https://github.com/h2zero/NimBLE-Arduino) 保留 [Apache-2.0 许可](licenses/NimBLE-Arduino-Apache-2.0.txt) 和 [上游署名](licenses/NimBLE-Arduino-NOTICE)。Arduino 框架和 ESP-IDF 由 PlatformIO 平台提供，详见各依赖随附的许可。
