# 来源和版本

| 参考项目 | 固定版本 | 复用范围 |
| --- | --- | --- |
| [手自笔录](https://github.com/cubao/shouzibilu) | `f45769d060e8218a5cfb79ee39a45f14a94344d5` | `editor/` 模态编辑器、拼音词表和终端操作习惯。[GPL-3.0](LICENSE)，[上游署名](licenses/shouzibilu-NOTICE.md) |
| [CrossMux](https://github.com/0x1abin/crossmux) | `c2d4ad1f0a60657401ee77e64ed993562eaa3f44` | X4 构建参数、分区、面板探测、BLE 配置和无线切换顺序。[MIT](licenses/CrossMux-MIT.txt) |
| [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader) | `1967e86bb4657f63480e3e515c780d2afc1e6c01` | 参照 `CrossPointWebServerActivity` 按需启停 Wi-Fi 热点。[MIT](licenses/CrossPoint-Reader-MIT.txt) |

手自笔录的上游署名描述完整桌面发行版。本项目未打包其第三方桌面库、终端程序或维基百科语言模型。

## X4 硬件

`lib/` 中的硬件库来自 CrossMux 固定的 [FreeInk SDK](https://github.com/0x1abin/freeink-sdk)
`c77ef90da4ffaa5e5ce35a238e572cc023260d5e`。仅取 `scripts/import_freeink.py` 列出的文件。
保留 [MIT](licenses/FreeInk-LICENSE)、[Open X4 等上游署名](licenses/FreeInk-NOTICE) 和 [附加署名](licenses/FreeInk-NOTICE.md)。
分区表和 NimBLE 宏来自 CrossMux。使用其 C3 主机配置，采用 Arduino 预编译核心，未混入自定义核心的控制器链接脚本。
