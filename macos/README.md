# Pocket Keys

Mac 充当蓝牙低功耗键盘，X4 负责编辑、输入法、屏幕和存储。可用 Mac 自带键盘，也可让 SANWA 等键盘正常连在 Mac 上。Mac 需要在旁边运行 Pocket Keys。无需给 X4 开热点，应用不读取文稿。

![Pocket Keys 的 Dvorak 修改版键位和本机试按入口](../docs/images/pocket-keys.png)

## 配对和试写

1. 打开 **Pocket Keys**。想先看键位可以选「本机试按」，按下的键会高亮。试按期间不启动蓝牙。
2. 选「开始广播」，首次使用时允许 macOS 蓝牙权限。只在自己的接收端准备好后广播。
3. 在 X4 正文页按机身右键，等约六秒。选择 **Pocket Keys**，有些系统使用 Mac 的设备名称。按确认连接。如果出现配对提示，按两边的系统提示操作，只在系统配对框中输入配对码。
4. 同时核对 X4 的连接状态和 Mac 的「已连接」。只有确认是自己的 X4 后才点「开始输入」。如果旁边其他设备抢先连接，点「断开连接」后重试。
5. 保持这个窗口获得焦点。在全拼、普通模式下输入逻辑键序列 `i`、`nihao`、空格、`Ctrl+S`，在 X4 上检查是否出现并保存「你好」。也可以点窗口中的 Esc、F1、F2 等键。Mac 上的功能键可能需要同时按 fn。
6. 切换窗口、锁屏或休眠会暂停转发。回到窗口后点「继续输入」。用完选「断开连接」或退出应用，下次使用再开启广播。

## 布局只映射一次

| Pocket Keys 发送布局 | X4 布局 | 效果 |
| --- | --- | --- |
| 原始键位 | QWERTY | 按键位直传，适合标准键盘 |
| 原始键位 | Dvorak (Mod) | X4 转换，适合已在 X4 设好布局的用户 |
| Dvorak (Mod) | QWERTY | Mac 转换，适合尚无布局选择页的旧固件 |

Mac 默认使用「原始键位」。切换布局会暂停输入，重新打开应用时只恢复布局选择，广播和转发仍默认关闭。两种 Dvorak (Mod) 组合都使用手自笔录的同一份数据。按美式键帽位置敲 `f;fvas` 对应插入命令和全拼 nihao，按空格选词。Ctrl 组合键保留原物理位置。系统输入源不参与映射。键盘自身若已重编程为 Dvorak，请保持两端均不转换。

## 如何判断卡在哪一步

- **需要权限**　到「系统设置 → 隐私与安全性 → 蓝牙」允许 Pocket Keys。应用不需要辅助功能、输入监控或完全磁盘访问权限。
- **启动失败**　看窗口中的系统错误。macOS 是否接受 HID 服务由系统决定，注册失败时不会发布空广播。
- **广播中**　系统已经接受服务和广告请求。X4 请从扫描列表重扫，留意带 HID 标识的条目。此时尚未订阅按键。
- **看到设备但配对失败**　核对两端提示和已有配对记录。X4 要求蓝牙连接经过认证和加密，程序不会代替用户批准配对。记录错误文字即可，不要传递配对码或设备地址。
- **已连接**　接收端已订阅输入通知。尚需在 Mac 上主动开始输入。订阅并不能证明接收端已把按键写入文稿。
- **已暂停**　重新检查焦点和接收端。如遇蓝牙发送超时或同时按键过多，请先在 X4 上核对文稿。未发送的积压按键会被清除。

## 本地构建与测试

使用 macOS 13 或更新版本、Xcode 命令行工具、Python 3.9+。在仓库根目录执行以下命令。主机接收端测试另外需要 CMake。

~~~sh
make mac
make mac-test
make mac-preview
open "build/mac/Pocket Keys.app"
~~~

应用按当前 Mac 架构生成并本机临时签名，未做 Apple 公证。可将应用拷贝到用户的「应用程序」目录，不要覆盖正在运行的版本。重编译后系统可能再次要求蓝牙授权。构建、离线测试及截图均不会申请蓝牙权限。只运行程序时默认关闭广播。联调可显式使用 `--advertise --trace-states` 启动。后者只在标准输出写入状态名，不输出按键、配对码或设备标识。

- `Sources/Input.swift` 只接收当前应用窗口的按键。Command 快捷键由 Mac 处理，忽略 Mac 自动连发，由接收端处理长按。不会把已上屏的文字或剪贴板内容作为按键发送。
- `Sources/Keyboard.swift` 生成八字节 HID 状态报告，最多六个普通键和修饰键。应用只保留当前按下状态和短暂的发送队列。发送受阻时等待系统通知，超时或失焦会清空积压并尝试发送全松开状态。
- `Sources/HIDProfile.swift` 和 `Sources/Peripheral.swift` 使用 [Core Bluetooth 外设接口](https://developer.apple.com/documentation/corebluetooth/cbperipheralmanager) 发布 [HID over GATT](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/hogp-v1-1_1755558551/HOGP_v1.1/out/en/index-en.html)。服务采用[蓝牙基础 UUID 的完整形式](https://developer.apple.com/documentation/corebluetooth/cbuuid)，广播使用 0x1812。报告引用描述符包含报告 ID。报告和引导协议按接收端订阅发送，通知要求加密且仅指定一个接收端。实际配对由 macOS 和接收端决定。
- 离线测试将 Swift 生成的虚构报告直接喂给固件的 KeyboardReports、szvim 和临时文稿目录，覆盖两种布局、拼音、英文、Ctrl+S 和 Vim 保存。测试不模拟无线链路成功。
