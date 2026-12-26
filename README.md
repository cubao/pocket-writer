# Pocket Writer · 口袋写字机

把**阅星曈 X4 原版**做成一台离线写字机。用 BLE 键盘在 szvim 里写中文和英文，墨水屏显示纯文本，文稿直接保存在 microSD 卡。需要交换文件时，开一个临时 Wi-Fi 热点，在浏览器里收发文稿，或用电脑端脚本存进独立的本地 Git 仓库。

**进度**　主机编辑、模拟器、HTTP、Git 同步和内存盘测试已通过。原版 X4 已通过 CrossPoint 2.1.0 装入 Pocket Writer。实机已用 [Pocket Keys](macos/README.md) 连接 Mac，在 Dvorak (Mod) 下输入英文和自然码双拼。新版布局与拼音选择页、万象词库、光标旁候选和换行处的插入光标已通过主机回放，仍待真机验证。持续快打和重启后文稿核对仍待验证。见[上机记录](docs/bringup.md)。

**升级风险**　实测旧构建 `81a5eab` 在一台无 USB 串口的 X4 上提示「无法切换系统」。写字机仍可用，但无法从它直接安装卡上的新包。若没有独立恢复途径，请先保留 CrossPoint。详见[这次切换失败的记录](docs/bringup.md#旧版无法切换系统)。

![Dvorak (Mod) 布局下，自然码候选窗在第六行的插入点下方展开](docs/images/editor.png)

图中用自然码输入了 `nihkuijx`，对应美式键帽 `;fvrgfcb`。按空格后，[「你好世界」落在引号里，下面的正文重新露出](docs/images/editor-commit.png)。两张图都来自主机回放，使用固件的 800×480 单色绘制代码。

## 先在电脑试写

macOS 或 Linux 需要 C++17 编译器、CMake 3.18+、Make、Git 和 Python 3.9+。Linux 另需 OpenSSL 开发包。交互窗口可选，使用 SDL2 开发包。

```sh
make test
make sim
```

`make sim` 会构建、测试并打开模拟器。默认使用 **Dvorak (Mod)**。按美式键帽位置敲 `f;fvas`、空格、`Ctrl+S` 可输入并保存「你好」。按 `Esc` 回到普通模式。用 `:sync` 打开本机传输页，把窗口里显示的地址和同步码交给浏览器，传完按 `Esc`。窗口复用固件的按键解析、编辑器、绘制、保存和模式切换。蓝牙、屏幕波形和无线电由主机代替。

- 试写目录为 `build/sim/Writer`，清理构建目录会丢掉其中的稿件。要保留试稿可用 `make sim DRAFTS="$HOME/PocketWriter-Preview"` 指向专用目录。
- 用 `F3` 到 `F10` 依次模拟返回、确认、左、右、上、下、菜单、保存并休眠。模拟器休眠会关闭窗口。关闭前会检查正文和未上屏的拼音。
- 没有 SDL2 也能回放按键。命令行回放从 QWERTY 布局开始，执行 `:layout` 后按新布局解释后续键帽。以下命令在一个新目录里写出「你好，世界！」并导出黑白画面。回放没有等待自动保存，需显式 `:w`。

```sh
mkdir -p build
demo=$(mktemp -d "$PWD/build/demo.XXXXXX")
build/host/pocket-writer --root "$demo" \
  --keys 'inihao ,shijie !<Esc>:w<Enter>' --frame build/example.pbm
cat "$demo/draft.txt"
build/host/pocket-writer --root "$demo" --serve 8080
```

最后一条命令只监听 `http://127.0.0.1:8080`，终端显示一次本次使用的同步码。另开终端可[试跑 Git 同步](docs/sync.md)。`--root` 直接指向文稿目录，可用 `--open 文件名` 选择文稿。同一目录一次交给一个写入者。

## 用 X4 写作

也可以把 Mac 当蓝牙键盘。运行 [Pocket Keys](macos/README.md)，让 SANWA 等原有键盘继续连着 Mac，在应用窗口内向 X4 发送物理按键。构建用 `make mac`。输入法、Vim 和保存仍在 X4 上运行。

1. 使用 FAT32 或 exFAT 的 microSD 卡。启动时创建 `/Writer`，优先打开上次文稿，其次打开按文件名排序的第一篇。空目录自动生成 `draft.txt`。
2. 键盘进入 BLE 配对模式。在正文页按机身**右键**或从菜单选择「蓝牙键盘」。用上下键选择，确认连接。看到六位码时，在键盘上输入这六位数字并按回车。已配对的键盘会尝试自动重连。
3. 按 `i` 进入插入模式（默认 Dvorak (Mod) 对应美式键帽 `F`）。`F2` 切中英文。默认全拼，用双拼时先[选择拼音方案](#选择拼音方案)。`Esc` 先取消未选的拼音，再按一次回普通模式。`Ctrl+S` 保存已上屏的正文。
4. 长按电源约 2 秒后松手，或按机身确认，选菜单最后一项「保存并休眠」。也可用 `:sleep`。看到「文稿已保存。按电源键继续写作。」并等刷新结束，表示已正常休眠。墨水屏会保留这句话。下次按电源唤醒时恢复文稿和光标，回到普通模式。要升级固件，按[切回另一套系统的步骤](docs/bringup.md#切回另一套已安装的系统)开机。

只接入一把支持认证配对的 **BLE HID 键盘**，最多记住 4 台。请看规格中的 **Bluetooth Low Energy** 或 **HOGP** 和配对方式。蓝牙版本号不足以判断协议。[ESP32-C3](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-guides/bt-architecture/overview.html) 无法连接经典蓝牙键盘。无认证配对或专用 NKRO 报告的键盘也可能无法使用。扫描结果中右键重扫，左键可忘记已配对的键盘，返回键取消。X4 Pro、X4 Classic 和 X3 不在构建范围内。

### 选择键盘布局

X4 默认使用 **Dvorak (Mod)**，Pocket Keys 保持**原始键位**。从早期固件升级时，原先的 QWERTY 默认值会改为 Dvorak (Mod)，已选的其他布局会保留。之后明确切换到 QWERTY 也能保留。

在正文页按机身**确认**，进入 **键盘布局**，用上下键预览 **QWERTY、Dvorak、Dvorak (Mod)、Colemak**。右上角显示正在用的布局。按确认应用，按返回取消。无需连接键盘，正文和未上屏的拼音都会保留。X4 会把确认后的布局存入 NVS。模拟器可用 `F4` 确认、`F7 / F8` 上下选择、`F3` 返回。

![模拟器显示的 Dvorak 修改版键位预览，当前仍使用 QWERTY](docs/images/layout.png)

**Dvorak (Mod)** 沿用手自笔录的 `dvorak4tzx`。在默认全拼下，按美式 QWERTY 键帽位置敲 `f;fvas` 再按空格，相当于按 `i` 进入插入模式、输入 `nihao` 并选出「你好」。按 `Esc` 后，依次按 `Shift+Q`、逗号、回车执行 `:w`。Ctrl 组合键保留物理位置，仍可按原来的 `Ctrl+S` 保存。

早期固件 `81a5eab` 没有选择页。底栏显示 `qwerty` 时，Mac 保持「原始键位」，在正文按 `Esc`，输入 `:layout dvorak-mod` 并回车。看到 `dvorak4tzx` 后等 5 秒或正常保存并休眠，让设置写入 NVS。以后 Mac 仍用原始键位。新版也接受 `:layout dvorak(mod)`，单独输入 `:layout` 查看当前布局。

### 选择拼音方案

**键盘布局**决定按键对应哪个字母，**拼音方案**决定如何把这些字母转成汉字。全拼和双拼都可以搭配任一布局。下面以 X4 选择 **Dvorak (Mod)**、Pocket Keys 保持「原始键位」为例。

在正文按机身**确认**或 `F1`，打开 **拼音方案**。上下选择时，底栏用「你好」预览编码和当前布局对应的美式键帽。按返回取消，按确认应用。已输入的拼音和光标会保留，换方案后立即重新查词。拼音行右侧显示当前方案。方案选择会存入 X4 的 NVS。最近 16 次选词学习只留在内存里，手选过的多字词也会参与整句排序，切换拼音方案或重启后清空。

![全拼切到自然码双拼前的预览，底栏显示 nihk 和美式键帽位置](docs/images/pinyin.png)

**没有「拼音方案」菜单的旧版**也能切换。在 `NORMAL` 输入下表的命令并回车。已用 Dvorak (Mod) 时，按美式键帽 `Shift+Q` 打出冒号，松开 Shift 后按表中剩余按键，保留中间的空格。底栏出现对应的方案名后，等 5 秒或正常保存并休眠。

| 方案 | Vim 命令 | 冒号后的美式键帽 | 「你好」编码 | 插入模式下的美式键帽 |
| --- | --- | --- | --- | --- |
| 自然码双拼 | `:ime ziranma` | `fmd pfja;ma` | `nihk` | `;fvr` |
| 全拼 | `:ime full` | `fmd ygoo` | `nihao` | `;fvas` |

想试按又不改稿，在 `NORMAL` 按 `/` 进入搜索，确认右上角为「中」。自然码下输入 `nihk` 或 `vswf`，按空格应分别选出「你好」或「中文」，再按 `Esc` 退出。若用美式键帽位置，分别按 `;fvr` 或 `.l,y`。全拼下输入 `vswf` 没有候选。需要核对方案时，按 `Esc` 回到 `NORMAL`，输入 `:ime` 并回车。

还支持小鹤、微软、搜狗、智能 ABC、拼音加加、紫光、国标、首道双拼。命令名分别是 `xiaohe`、`microsoft`、`sogou`、`smartabc`、`jiajia`、`ziguang`、`guobiao`、`shoudao`，例如 `:ime xiaohe`。

### 光标旁选词

正文、搜索和文件名输入框各自跟随插入点显示候选。下方空间不足时向上展开，靠近右边时整个框左移。按空格选当前页反白的第一项，`1–9` 直接选词。实线标出首选会用掉的拼音，虚线标出选词后会留下的部分。长候选保留开头和结尾，底栏会展开首选预览。按 `Esc` 取消后可继续写。

切到自然码后，`nihk` 是「你好」。如果只输入了一个键，底栏会提示双拼每字两键，并按当前布局列出示例键帽。比如 Dvorak (Mod) 的美式键帽是 `;fvr`。若要保留英文字母，按回车。

中文模式里，输入以小写字母开头的连字符英文词（如 `time-to-go`、`utf-8`、`x-API`），候选框会标「原文」。左右键逐字移动，空格或回车确认，`Esc` 取消。按 `F2` 切换语言也会保留这段原文。普通拼音仍按原来的规则切换。

### 操作速查

| 场景 | 按键或命令 |
| --- | --- |
| 机身按键 | 正文页确认或短按电源打开菜单，返回相当于 `Esc`。无键盘时左键看文稿，右键配对，上下翻页。已连接时左右翻页，上下移行 |
| 菜单和刷新 | `F1` 菜单，`:ble` 键盘，`:sync` 同步，`:refresh` 全刷 |
| 写作 | `i a I A o O` 插入，`h j k l` 移动，`w b e` 词间移动，`0 ^ $ gg G` 定位，`PageUp / PageDown` 按屏翻页 |
| 修改 | `x dd cc ciw yy p P`，`u` 撤销，`.` 重复，`v / V / Ctrl+V` 选字、选行或选块，`gv` 恢复选择 |
| 英文改词 | 在 `one blue sky` 的 `blue` 上按 `ciw`，竖线的短横指向即将插入的格子。输入 `red`，按 `Esc` 后方块停在 `d`，按 `u` 恢复原词 |
| 搜索 | `/` 向后，`?` 向前，`n / N` 下一个或上一个。搜索框也可输入拼音 |
| 输入法 | 插入或搜索时 `F2`、`Ctrl+Space` 或单独轻按 Shift / Ctrl 切换中英文。空格选首项，`1–9` 选词，`, .`、`[ ]` 或翻页键换页。左右移到音节边界，回车保留字母 |
| 文稿列表 | `Ctrl+O`、`:Te`、`:Le`、`:files`。`j / k` 或方向键选择，回车打开，`n` 新建，`r` 改名，`d` 后按 `y` 移入回收站，`u` 恢复本次最近一篇 |
| 打开与切换 | `:new` 弹出文件名输入框，`F2` 可输入中文。`:new note`、`:e note`，`gt / gT` 或 `:next / :prev` 切换文稿 |
| 保存和退出 | `:w` 保存，`:w copy` 另存并切到新稿，`:wq` 或 `:x` 保存后返回列表。`:q` 拒绝丢弃改动，`:q!` 只放弃**最近一次保存之后**的修改 |
| 设置 | `:set nu`、`:set nonu`、`:set et`、`:set noet`。制表宽度为 4 列 |

### 本地保存与容量

- 只管理 `/Writer` 顶层的 UTF-8 `.txt` 和 `.md`。Markdown 按原文显示。保留原有 BOM 及 LF 或 CRLF，拒绝混合换行、非法 UTF-8 和不支持的控制字符。
- 最多 64 篇，文件名含扩展名不超过 80 个 UTF-8 字节，支持中文。名称不含路径、隐藏前缀、FAT 保留名或 `~`，没有扩展名时补 `.txt`。正文每篇最多 **6,144 个 Unicode 码点**，换行按一个计，原始字节最多 24,579。超限拒绝打开或写入，不截断。
- 标题前 `*` 表示有改动，`!` 表示保存失败。停笔 2 秒或连续修改 15 秒自动保存。切稿、同步和休眠前先保存。失败时留在原稿，可重试或用 `:w rescue` 另存。先处理尚未上屏的拼音。
- 新建先写 `.pw-add`，替换先写 `.pw-new`。关闭并逐段读回比对后，才将旧稿转为 `.pw-old` 并换入新稿。下次访问会处理残留文件。回收站使用 `.pw-trash` 后缀，另可用 `:restore note.txt` 恢复。改名、移入回收站和恢复都会先校验独立副本，卡上要留一份文稿的空间。中断后可能多出一份完整副本。保留这些文件直至确认恢复，重要文稿另做备份。
- ESP32-C3 无 PSRAM，单次复制、删除或替换涉及的原文上限为 1,536 个码点。块编辑限 32 行、端点列 256，超限请分批。撤销最多 16 组，点重复最多记录 512 个插入字符。只保留当前编辑会话的撤销历史。
- 设备内置 24 像素字库和 504,942 条[万象 Lite 拼音记录](docs/assets.md)与 77,448 条万象 LTS 三字搭配。单次预编辑最多 48 键、显示最多 45 个候选。字库未覆盖的字符用方框显示，保存仍保留原文。词频和拼句结果会与桌面版手自笔录有差别。

## 无线交换与 Git

在 X4 输入 `:sync` 或用菜单打开「Wi-Fi 同步」。设备保存当前文稿、停止 BLE，显示临时热点名称、密码、网址和独立同步码。手机或电脑连接该热点，保持无互联网连接，按屏幕网址打开网页。可预览、下载原文、上传新稿或确认替换。传输完成后按机身返回键，设备关闭热点、重读文稿并尝试重连键盘。10 分钟无认证请求会自动退出。

电脑也可以直接拉取。以下命令假定屏幕网址是 `http://192.168.4.1/`，其他地址请用 `--url` 指定。首次传入一个新建或空的专用目录。脚本会提示输入同步码。

```sh
python3 scripts/sync.py --repo "$HOME/Writing-X4" --dry-run
python3 scripts/sync.py --repo "$HOME/Writing-X4"
git -C "$HOME/Writing-X4" log --oneline
```

默认只拉取并在电脑提交。`--two-way` 显式开启上传，发生冲突时保留两端与设备快照。删除不会跨端传播，也不会执行 `git push`。详见[同步流程、冲突处理与接口](docs/sync.md)。

## 构建固件

常规构建使用仓库中的驱动及只读资源，无需另外检出上游。首次安装 PlatformIO、平台、工具链和库需要网络。下面的命令只构建和检查本地文件。

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
make test
make sanitize
make firmware
make card-test
```

`make firmware` 构建 `x4`，随后检查 ESP32-C3、16 MiB DIO、分区、镜像校验、链接符号和内嵌资源。产物在 `.pio/build/x4/`。`firmware.bin` 是应用镜像，`firmware.factory.bin` 还包含引导程序、分区表和启动数据。二者用途不同。`make image-check` 可单独复核已有构建。`make card-test` 在内存盘跑固件同版 SdFat，需要先构建一次固件。

已经运行 CrossPoint 2.1.0 的原版 X4 可用 `make sd-image` 在本机生成 `build/sd/PocketWriter-X4.bin`。该命令不访问存储卡。升级前请阅读[卡刷和首次启动](docs/bringup.md#从-crosspoint-升级)，特别留意 USB 不可用时的恢复限制。

X4 开机并通过数据线连接电脑后，运行 `make usb-check` 检查候选串口。需要在启动时观察可运行 `make usb-check USB_WAIT=30`。命令只查询操作系统的设备列表。识别、备份和恢复条件见[上机清单](docs/bringup.md#usb-连接)。

[开发约定与可选测试](AGENTS.md) · [字库和词表生成](docs/assets.md) · [上机清单](docs/bringup.md) · [上游版本及署名](NOTICE.md) · [GPL-3.0](LICENSE)
