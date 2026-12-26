# X4 首次上机清单

## 本次上机记录

- 2026-12-25，原版 X4 直连 Mac 和接 USB 集线器时都未能分配 USB 地址。读卡器正常。尚未通过串口读取芯片、活动分区、原厂闪存或 NVS，无法确认是否有出厂 USB 限制。
- 已备份原卡的 22 个文件。按[上游说明](https://crosspointreader.com/unlock)准备的 `update.bin` 与 [CrossPoint 2.1.0](https://github.com/crosspoint-reader/crosspoint-reader/releases/tag/2.1.0) 的 X3/X4 发布包摘要一致。首次写卡在重新挂载后发现 128 KiB 不一致，分块重新写入并多次校验通过。用户确认 CrossPoint 正常启动可用。这一步不会开通 USB 刷写。
- 再次备份包括 `update.bin` 和 CrossPoint 配置在内的 24 个文件。写入 `PocketWriter-X4.bin` 后，只读复挂与 FAT 检查通过，原有文件逐个校验不变。使用 CrossPoint 2.1.0 的镜像校验代码，在电脑上用文件和模拟的 X4 分区信息检查了卡上应用包。
- 2026-12-26，用户确认 Pocket Writer 正常启动，可查看菜单。蓝牙扫描能列出附近设备，未发现 `SANWA KBD BT30`。改用下文的 Mac 键盘后，用户确认真机能连接并输入。

该次写字机应用构建来自 `81a5eab`，大小 5,050,368 字节，SHA-256 为 `739d7a60f39ee4d1fbdd5ef0c23a09cdf35937e6a7e26eb53b716f31636fe863`。重新链接后的摘要可能不同，使用对应构建报告核对。

### Dvorak (Mod) 默认布局升级

2026-12-26，升级前备份卡上的 26 个文件（含一份文稿），只读复挂后逐个复核。原来的 `PocketWriter-X4.bin` 和 `update.bin` 均保留。新增的 **`PW-Dvorak-Mod.bin`** 来自 `3d4b0e3`，大小 5,052,736 字节，SHA-256 为 `668e93dce38713eb7aa3bb104b0de39ee54de8575a5ec247bb7a991d79dd1c25`。两次只读复挂均通过摘要、旧文件比对和 CrossPoint 2.1.0 主机镜像校验。FAT 检查通过，已安全弹出。

只有在机身可以启动 CrossPoint 且已另行落实恢复途径时，才可按[卡刷步骤](#从-crosspoint-升级)选择 **`PW-Dvorak-Mod.bin`**。该构建使用新的 `layoutV2` 设置项，旧的 `layout` 留给旧版固件。旧版的非 QWERTY 选择会沿用，缺失或无效的布局回退到 Dvorak (Mod)。

### 旧版无法切换系统

2026-12-26，用户确认机身菜单没有「键盘布局」，返回和侧边上翻分别可用。「保存并休眠」后组合键开机曾直接回到正文。复位后使用组合键，用户看到了「无法切换系统」。Mac 再次收到了蓝牙键盘订阅。**卡上的新包已校验，尚未通过 CrossPoint 写入机身。**

`81a5eab` 在检查按键后、挂载卡之前调用 ESP-IDF 选择启动槽。提示可能来自启动槽与运行槽不一致、备用槽状态不符合要求、选择失败或回读失败。首次启动的回退设置也共用该提示。没有串口或分区备份时，不能区分这些原因。上游 [CrossPoint 2.1.0 的实现说明](https://github.com/crosspoint-reader/crosspoint-reader/blob/2.1.0/src/network/OtaBootSwitch.h)提到某些 X4 镜像会被运行时校验拒绝，本机原因尚未证实。

看到此提示就停止反复重启。改卡上文件名或换包不会影响这个分支。旧构建只提供纯文本同步，没有通过 Wi-Fi 或 SD 直接升级自己的入口。如果 USB 也不能用，应保留可用的写字机与文稿备份，不要假定组合键一定能提供恢复途径。要使用修改版布局，可先按[旧版设置步骤](../README.md#选择键盘布局)配置。已用旧构建的主机解码器回放 Pocket Keys 的合成报告，验证命令不改变正文，重新加载该布局后能输入和保存测试短句。

在写字机正文页再次直连机身时，macOS 记录到 USB 地址分配和枚举失败，仍无 Espressif 串口。卡上已有经过校验的 CrossPoint 2.1.0 `update.bin`。按照[上游安装页](https://crosspointreader.com/unlock)接 USB 供电并用「上翻＋电源」开机，本次实测回到了旧写字机。不能依赖此前在原厂系统下奏效的入口。[上游恢复项目的说明](https://github.com/crosspoint-reader/escape-hatch/blob/203242fa3e78f94b1ab1da45cfee28de91813e1f/README.md#recovery-combo-boot-back-into-escape-hatch)也指出，启动固件本身需要实现按键检测。卡上的 `3d4b0e3` 沿用旧版切换逻辑，没有修复此限制。

## 键盘能连电脑，X4 却搜不到

1. 先断开电脑上的连接，让键盘进入配对模式。蓝灯闪烁时在 X4 重新扫描。键盘的系统快捷键和字母布局不参与设备发现。
2. 查键盘能否用 [HID over GATT（HOGP）](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/hogp-v1-1_1755558551/HOGP_v1.1/out/en/index-en.html)。[ESP32-C3 只支持 BLE](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-guides/bt-architecture/overview.html)，无法通过更换软件栈获得经典蓝牙 BR/EDR。双模键盘需要切到 BLE 档。
3. 在 Mac 上重新连接键盘，运行 `hidutil list`，查看该键盘所在行的 `Transport`。系统把经典蓝牙和低功耗蓝牙分别标为 `Bluetooth` 与 `BluetoothLowEnergy`。这里只能判断本次连接采用的协议。不要公开包含其他设备的完整清单。

本次 [SANWA GSKBBT30BK 说明书](https://manuals.plus/sanwa/gskbbt30bk-folding-bluetooth-keyboard-manual) 标注蓝牙 5.1，Fn+Q/W/E 切换系统快捷键，未列出 BLE 档。实际连接 Mac 时，`SANWA KBD BT30` 的 HID 传输为 `Bluetooth`，连接事件来自 `CBClassicSession`，对应经典蓝牙。该模式不能与原版 X4 直连。

## Mac 蓝牙键盘联调

2026-12-26，在 Apple Silicon Mac、macOS 27.3 上，用 [Pocket Keys](../macos/README.md) 0.1.0 发布 BLE HID 键盘。Mac 确认服务注册和广播成功，随后收到了接收端读取报告描述及订阅输入的回调。用户确认可以在 X4 上打字。没有向日志写入按键。长时间输入及重开文稿后的内容需独立核对。

用户反馈离开窗口后「继续输入」消失。Mac 侧观察到暂停和恢复后，订阅曾结束并重新广播，无法据此判断断开的原因。0.2.0 区分焦点暂停与等待重连，断开时保留禁用的「继续输入」，重新订阅后才允许继续。离线窗口回归已通过。更新应用后，Mac 实测在同一次订阅中经历「发送中 → 已暂停 → 发送中」。用户确认旧版 X4 正文底栏已经显示 `dvorak4tzx`，此时 Mac 用「原始键位」。

0.2.0 的断开重连实测中，Mac 依次收到订阅结束、重新广播、读取报告描述和重新订阅事件。重新订阅后保持暂停，随后再次进入发送状态。实测记录只含连接和窗口状态。

2026-12-26，用户确认旧版 X4 选择 `dvorak4tzx` 和 `ziranma` 后能显示候选并输入中文。使用[自然码设置命令](../README.md#选择拼音方案)即可，无需重新刷写。旧版和卡上已有的 `3d4b0e3` 都没有「拼音方案」菜单。新版的菜单和切换时重新查词的行为仍待真机验证。

主机上用 `make mac-test` 将两种布局组合的合成报告交给固件的键盘解码器。已验证美式键盘的全部 95 个可打印 ASCII 字符、左右 Shift、全拼、自然码双拼、搜索选词、英文、普通模式和保存。实际测试时让任一端使用 Dvorak (Mod)，另一端使用原始键位或 QWERTY。

## 电脑上先做

```sh
git status --short --branch
git rev-parse HEAD
make test
make sanitize
make simulator
make web-test
make firmware
make card-test
make image-check
```

其中 SDL2 和 Playwright 为可选主机测试依赖，见 [AGENTS.md](../AGENTS.md)。保留构建提交、`firmware.bin` 的 SHA-256 及对应的 `firmware.elf` 和 `firmware.map`。以后排查崩溃地址要使用同次链接的 ELF。构建报告的静态 RAM 占用不包含运行中分配的帧缓冲、文稿、协议栈和任务。

| 产物 | 核对项 |
| --- | --- |
| `.pio/build/x4/bootloader.bin` | ESP32-C3，DIO，16 MiB |
| `.pio/build/x4/partitions.bin` | 对应 [partitions.csv](../partitions.csv)。表位于 `0x8000`，两个应用槽各 `0x640000` |
| `.pio/build/x4/firmware.bin` | 应用镜像，首槽 `0x10000`，次槽 `0x650000`。先确认当前分区与启动槽 |
| `.pio/build/x4/firmware.factory.bin` | 合并镜像包含引导程序、分区、启动数据和应用。覆盖范围内可能有设备原有的 NVS 等数据 |

`make image-check` 验证本地镜像互相匹配、校验值正确、核心符号已链接、字库和网页等资源与工作树一致。它无法读取设备分区或证明能启动。

## USB 连接

用支持数据传输的线直连已开机的原版 X4。在 Mac 上如有配件连接提示，允许本次连接。需要区分普通唤醒与重启时，在原系统已保存且空闲时轻按一下机身 RESET，松开后长按电源键开机。可参考[官方 X4 手册](https://www.xteink.com/pages/user-guide)和 [Mac 配件连接说明](https://support.apple.com/zh-cn/102282)。

```sh
make usb-check
make usb-check USB_WAIT=30
```

第一条检查当前串口，第二条可在接线前启动。只查询系统串口列表，不打开串口、复位或写入设备。连续两次看见同一个 Espressif USB Serial/JTAG 端口（`303a:1001`）才报告候选。端口闪现、缺失或有多个候选时返回非零。其他芯片也使用这个标识，仍要确认是原版 X4 和 ESP32-C3。X4 Pro、X4 Classic 等 S3 设备不能刷此镜像。

macOS 下可用 `ioreg -p IOUSB -w0` 对照 USB 总线。若系统无法给设备分配地址，串口工具无法接管，调整波特率无效。用同线同口的另一台设备验证数据通路，再换线、换电脑或尝试 USB 2.0 集线器，区分主机兼容性与设备侧问题。部分 X4 出厂限制了 USB 刷写，见 [CrossPoint 说明](https://github.com/crosspoint-reader/crosspoint-reader#usb-locked-devices-xteink-unlocker)。不要在未确认恢复方式时直接将应用镜像改名卡刷。[厂商说明](https://xtcloud.xteink.com/zh-cn/firmware)指出刷入第三方固件会影响官方质保。

## 真机准备

- [ ] 确认机型为阅星曈 X4 原版。记录硬件批次、原系统版本、芯片、闪存容量、分区表、活动槽、面板型号、键盘型号和可用 BLE 模式。如果芯片、闪存或分区与预期不同，先核对对应构建配置。
- [ ] 单独备份原固件、原有 NVS、整片闪存及 microSD 内容，验证备份可读，确认可用的恢复方式。备份和日志留在仓库外。使用有备份的测试卡和虚构文稿。
- [ ] 区分整片闪存与卡上文件的备份。仅有卡上文件时无法据此恢复原厂系统。记录当前上机方式、镜像覆盖范围和实际启动结果。

## 从 CrossPoint 升级

仅针对已正常运行 CrossPoint 2.1.0 的**原版 X4**。CrossPoint 的机型标签把 X3 和 X4 归为同类，写字机只适配 X4。若设备没有 USB 烧录能力，应用在进入恢复代码前崩溃可能需要硬件救援。参见[上游的风险说明](https://github.com/crosspoint-reader/crosspoint-reader#usb-locked-devices-xteink-unlocker)。

1. 执行 `make sd-image`。把生成的 `build/sd/PocketWriter-X4.bin` 单独放入卡根目录。保留原有 `update.bin`。不要选用 `firmware.factory.bin`。
2. 卸载后重新挂载存储卡，核对卡上文件与本次构建的 SHA-256。首次拷贝后立即读取可能只读到了系统缓存。校验不一致时停止升级。
3. 安全弹出，关机插卡，保持供电，正常进入 CrossPoint。依次打开 **Settings → System → SD Card Firmware Update**，选择 **PocketWriter-X4.bin**。升级过程不要断电或拔卡。[2.1.0 升级入口](https://github.com/crosspoint-reader/crosspoint-reader/blob/2.1.0/src/activities/settings/SdFirmwareUpdateActivity.cpp)会校验文件，再写入另一个应用槽，可能覆盖更早的原厂应用。
4. 看到「首次启动」页时，先松开所有键，按机身确认键保留写字机，或按返回键重启到 CrossPoint。仅在这页出现时，写字机已通过 ESP-IDF 选择 CrossPoint 作为下次启动系统并核对选择结果。若直接进入正文或显示无法切换，不能假定重启会自动回退。
5. 保留后应进入文稿，按机身右键配对 BLE 键盘。先试写一份无隐私的短稿，保存并重新打开，再试休眠和唤醒。

启动确认按构建记录在 NVS。已确认的同一构建通常会跳过确认页。该页依赖另一应用槽可用，且固件描述中项目名为 `crosspoint-reader`。主机测试用替身验证分区选择、回读失败和按键行为，不能验证设备引导程序或物理按键。

## 切回另一套已安装的系统

仅适用于已经运行 Pocket Writer 的 X4。先核对另一应用槽中确实保留了适配这台设备、可启动的系统。正常开机时不用按组合键。

1. 处理未上屏的拼音和文件操作。在正文按确认，选菜单最后一项「保存并休眠」，或按住电源约 2 秒再松开。若提示保存失败，先解决保存问题。看到「文稿已保存。按电源键继续写作。」后等屏幕刷新结束。墨水屏会保留这句话，此时可以按组合键开机。
2. 先按住正面的「返回」和侧边的「上翻」，再按电源开机。按[原版 X4 机身图](https://cdn.shopify.com/s/files/1/0759/9344/8689/files/X4_User_Guide.pdf?v=1783668551#page=3)，竖屏正面朝自己，是底边最左的 ⑧ 和右侧靠近电源的 ②。底边的上一页 ⑪ 与返回共用同一组模拟输入，无法识别这组同时按键。约 2 秒后松开电源，保持另外两键到总计约 4–5 秒再一起松开。等待系统切换。检测在屏幕刷新前就开始，松手后才会重启。
3. 若直接回正文，先在菜单中核对能退出的返回键和能向上移动选项的侧键，再正常休眠重试。若看到「无法切换系统，继续启动写字机」，请记录提示并检查备用系统。不要在保存或刷写过程中强制复位。

[开机恢复](../src/boot_recovery.cpp)在屏幕、SD 和无线初始化前检查两个独立按键组，要求连续按住约 1.5 秒、在约 8 秒内松手。它只在 `ota_0` 和 `ota_1` 之间切换。ESP-IDF 校验目标应用并成功设置启动分区后才重启。没有可用目标或校验失败会继续启动写字机。不会读取卡上的升级文件或覆盖两个应用镜像。

这个入口无法修复引导程序损坏、到达 `setup()` 前崩溃或没有备用系统的情况。镜像校验也无法判断另一套固件是否适配本机屏幕和按键。切换后如何返回取决于另一套固件及 USB 是否可用。实机验证时要分别记录两个槽的启动结果和切换后文稿是否完好。

## 开机后逐项验收

| 项目 | 操作 | 预期与记录 |
| --- | --- | --- |
| 启动 | 先用空测试卡，分别从 USB 和电池启动 | 115200 串口显示 `[X4] display=…`，面板识别正确，进入 `draft.txt`。记录冷启动时间和 `panel`、`writing` 内存 |
| 存储卡 | 分别试 FAT32、exFAT 和无卡开机 | 空卡创建 `/Writer`，无卡提示重试。卡可用后按确认键能继续，保留其他目录 |
| 面板与按键 | 输入中英文、翻页、按 `:refresh`，看行号与光标旁的候选框 | 横屏 800×480，方向和黑白极性正确，检查残影、局刷后重影、按键映射和翻页响应 |
| 键盘布局 | 无键盘时从正文按确认，打开「键盘布局」，核对默认 Dvorak (Mod)。预览其他布局后取消，再次进入并切到 QWERTY，休眠唤醒后切回 Dvorak (Mod) | 取消保留原布局，确认后菜单和状态栏显示选中的布局，唤醒后保持。配对后试用[物理键位示例](../README.md#选择键盘布局) |
| 拼音方案 | 全拼下在中文插入模式输入逻辑键 `vswf`，按确认进入「拼音方案」，预览自然码后取消，再次进入并确认切换。空格选词，保存并休眠 | 取消保留原拼音，确认后同一串字母出现「中文」候选。唤醒后仍用自然码，`nihk` 首选「你好」 |
| 光标与候选 | 在 `one blue sky` 的 `blue` 上按 `ciw`，再试行号开启时前面恰好有 59 列的行尾词。在正文右下角、搜索框和文件名框输入拼音、翻页、取消 | 英文插入点在原词首字母处，软换行开头的插入点不回跳。候选框不盖当前输入行，选词或取消后被遮住的文字恢复，检查局刷残影 |
| BLE 键盘 | 机身右键扫描，确认目标，在键盘上输入屏幕六位码并回车。测试取消、错误码、正确码、断开、重启、忘记、重新配对 | 只在认证完成并订阅键盘报告后显示已连接。记录连接时间、键盘报告兼容性和 `linked` 内存 |
| 持续打字 | `i` 后输入 `nihao`、空格、`,`、`shijie`、空格、`!`。再试 F2、短按 Shift、组合键、双拼、选词翻页、`Esc`、`u` | 得到「你好，世界！」。记录快打时屏幕延迟、漏键、重复键和刷新后光标位置。出现队列溢出提示时用已知原文逐字核对 |
| 写入与恢复 | 停笔 2 秒、持续修改 15 秒、`:w`、换稿、中文文件名、改名、回收站、`u` 恢复 | 在电脑核对 UTF-8、BOM、CRLF、文件长度和内容。正常结束后无未清理的暂存文件 |
| 写入失败 | 用可丢弃的已满测试卡试保存，再尝试换稿、同步或休眠 | 保留内存改动和旧稿，标题出现 `!`，不会直接切换。备份测试卡后再检查 `.pw-*` 文件 |
| 网页与 Git | `:sync`，连接临时热点。预览、上传、替换、下载、预演、拉取和制造同名冲突 | 一次只连一台终端，认证码失效后不可读。冲突流程见[同步说明](sync.md)。返回后打开最新稿件并重连键盘 |
| 无线切换 | 重复写作、进入同步、返回至少 10 次。一次连接中途取消，另一次等待 10 分钟无请求 | 记录每轮 `linked`、`unlinked`、`transition` 与 `wifi` 内存值，观察空闲堆和最大连续块是否持续下降 |
| 休眠唤醒 | 拼音未选时先长按电源，选词后再长按。分别在写作与热点界面测试 | 未上屏时显示提醒。成功保存后显示休眠画面，按电源唤醒，应回到原文附近。核对电池供电时的保持、关断和待机电流 |

## 排查入口

- 硬件配置见 [BoardConfig.h](../lib/BoardConfig/include/BoardConfig.h) 的 `XTEINK_X4`。当前配置共享 SPI，SCLK 为 GPIO8，MOSI 为 GPIO10，SD MISO 为 GPIO7。面板和 SD 片选分别为 GPIO21、GPIO12，面板 DC、RST、BUSY 对应 GPIO4、5、6。GPIO13 用于电池供电保持。以实际批次复核。
- [主循环](../src/main.cpp) 输出 `heap`、`largest`、`minimum` 和 `stack`，分别跟踪可用堆、最大连续块、最小剩余堆和主循环栈水位。先看最差值，尤其是配对、最大文稿、长候选和多轮无线切换后。
- [面板适配](../src/x4_panel.cpp) 在复用单帧缓冲和 SD 访问前等待上一轮刷新。若写入伴随重影、卡顿或 SD 错误，联合查看 BUSY 与共享 SPI 时序。
- [按扇区恢复测试](../tests/card/card_test.cpp) 在内存中逐次截断已完成的 512 字节写入序列，再挂载、读回、写入其他稿件并重存原稿。它覆盖目录项和簇链中间状态。实际卡的半扇区写入、内部缓存重排、坏块和控制器故障仍待验证。断电可能遗留需文件系统检查回收的空间。
- 遇到恢复异常，先复制整张卡，保留同名正文、`.pw-new`、`.pw-old`、`.pw-add` 和 `.pw-trash`。避免在唯一原件上反复启动自动恢复。问题记录应去掉配对码、热点凭据、设备地址和私人文稿。
