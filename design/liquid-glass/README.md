# AshDesk 液态玻璃界面设计稿

这是 2026-12-04 的第二版界面设计，从设计画布导出（画布第 48 版，54 个画板）。第一版原型在 `design/prototype/`。

- 还没实现的部分：[`docs/设计稿未实现与未完成清单.md`](../../docs/设计稿未实现与未完成清单.md)
- 各功能该参考哪个产品：[`docs/功能体验参考清单.md`](../../docs/功能体验参考清单.md)

## 目录

```
design/liquid-glass/
├── README.md
├── screenshots/
│   ├── light/<画板>.webp           浅色 · 液态玻璃，默认状态
│   ├── light/<画板>-<状态>.webp    浅色 · 其他状态（设置的各个标签等）
│   ├── dark/…                      深色，文件名和 light/ 一一对应
│   ├── connection-states.webp      连接相关四个画板的全部状态（只有浅色）
│   └── materials-main.webp         主页的四档材质对照
└── src/
    ├── canvas.json                 画板清单：分页、位置、尺寸、每个画板旁的说明
    ├── glass.css                   全部样式：颜色、材质、组件
    ├── store.js                    主页和设备列表共用的演示数据
    └── <画板>.dc.html              每个画板一个文件
```

## 怎么看

- **截图**：直接看 `screenshots/`。
  - 截图由 Chromium 渲染，1 倍像素，存成 WebP（质量 90）。
  - 主窗口画板是 1120×740，会话和被控端画板是 1280×800，托盘是 440×600，最小窗口是 640×480。名字里带「状态」「弹窗」的画板把多个状态排在一张大图里。
  - 文案表只有源文件，没有截图。
- **说明**：每个画板旁边的说明在 `src/canvas.json` 的 `notes` 里，写了什么时候出现、各按钮做什么、数值和边界情况。
- **交互版**：在设计画布里打开。画布默认是私有的，需要所有者分享后别人才能看。
- **`src/`**：设计源文件，**不能直接用浏览器打开**。每个文件第一行引用的 `support.js` 是设计画布自带的运行时，它不属于本仓库，也不随仓库分发。
  - `src/` 的用途是给实现提供准确的数值：颜色、尺寸、间距、文案、状态规则。
  - 颜色和材质的数值都在 `glass.css` 文件开头的变量里，和 `design/prototype/styles.css`、`ui/main_window.cpp` 用的是同一套值。
  - 画板里的快捷键一律画默认键；程序里显示用户自己设的键。
  - 设备名、设备代码、IP、邮箱都是演示数据。

## 画板一览

| 分页 | 画板 | 源文件 | 浅色 | 深色 |
|---|---|---|---|---|
| 主页 | 主页 | `Main.dc.html` | [浅色](screenshots/light/Main.webp) | [深色](screenshots/dark/Main.webp) |
| 主页 | 主页 · 来访请求 | `HostRequest.dc.html` | [浅色](screenshots/light/HostRequest.webp) | [深色](screenshots/dark/HostRequest.webp) |
| 主页 | 主页 · 被控中 | `HostActive.dc.html` | [浅色](screenshots/light/HostActive.webp) | [深色](screenshots/dark/HostActive.webp) |
| 主页 | 托盘菜单 | `Tray.dc.html` | [浅色](screenshots/light/Tray.webp) | [深色](screenshots/dark/Tray.webp) |
| 主页 | 主页 · 侧栏连接状态 | `RailStatus.dc.html` | [浅色](screenshots/light/RailStatus.webp) | [深色](screenshots/dark/RailStatus.webp) |
| 主页 | 主页 · 输入校验与历史 | `MainConnectInput.dc.html` | [浅色](screenshots/light/MainConnectInput.webp) | [深色](screenshots/dark/MainConnectInput.webp) |
| 主页 | 主页 · 连接中 | `MainConnecting.dc.html` | [浅色](screenshots/light/MainConnecting.webp) | [深色](screenshots/dark/MainConnecting.webp) |
| 主页 | 主页 · 输入密码 | `MainPassword.dc.html` | [浅色](screenshots/light/MainPassword.webp) | [深色](screenshots/dark/MainPassword.webp) |
| 主页 | 主页 · 连接失败 | `MainConnectFailed.dc.html` | [浅色](screenshots/light/MainConnectFailed.webp) | [深色](screenshots/dark/MainConnectFailed.webp) |
| 主页 | 主页 · 最小窗口 | `MainMin.dc.html` | [浅色](screenshots/light/MainMin.webp) | [深色](screenshots/dark/MainMin.webp) |
| 主页 | 主页 · 新版本 | `UpdateStates.dc.html` | [浅色](screenshots/light/UpdateStates.webp) | [深色](screenshots/dark/UpdateStates.webp) |
| 主页 | 主页 · 本设备卡片 | `MainCard.dc.html` | [浅色](screenshots/light/MainCard.webp) | [深色](screenshots/dark/MainCard.webp) |
| 主页 | 主页 · 最近列表的状态 | `MainList.dc.html` | [浅色](screenshots/light/MainList.webp) | [深色](screenshots/dark/MainList.webp) |
| 主页 | 主页 · 来访请求 · 状态 | `HostRequestStates.dc.html` | [浅色](screenshots/light/HostRequestStates.webp) | [深色](screenshots/dark/HostRequestStates.webp) |
| 主页 | 主页 · 被控中 · 状态 | `HostActiveStates.dc.html` | [浅色](screenshots/light/HostActiveStates.webp) | [深色](screenshots/dark/HostActiveStates.webp) |
| 设备列表 | 设备列表 | `Devices.dc.html` | [浅色](screenshots/light/Devices.webp) | [深色](screenshots/dark/Devices.webp) |
| 设备列表 | 设备列表 · 配对 | `Pairing.dc.html` | [浅色](screenshots/light/Pairing.webp) | [深色](screenshots/dark/Pairing.webp) |
| 设备列表 | 设备列表 · 配对结果与信任 | `PairingStates.dc.html` | [浅色](screenshots/light/PairingStates.webp) | [深色](screenshots/dark/PairingStates.webp) |
| 设备列表 | 设备列表 · 权限 | `DevicesPerms.dc.html` | [浅色](screenshots/light/DevicesPerms.webp) | [深色](screenshots/dark/DevicesPerms.webp) |
| 设备列表 | 设备列表 · 已配对 | `DevicesTrusted.dc.html` | [浅色](screenshots/light/DevicesTrusted.webp) | [深色](screenshots/dark/DevicesTrusted.webp) |
| 设备列表 | 设备列表 · 最小窗口 | `DevicesMin.dc.html` | [浅色](screenshots/light/DevicesMin.webp) | [深色](screenshots/dark/DevicesMin.webp) |
| 设备列表 | 设备列表 · 分组管理 | `DevicesGroups.dc.html` | [浅色](screenshots/light/DevicesGroups.webp) | [深色](screenshots/dark/DevicesGroups.webp) |
| 设备列表 | 设备列表 · 局域网 | `DevicesLan.dc.html` | [浅色](screenshots/light/DevicesLan.webp) | [深色](screenshots/dark/DevicesLan.webp) |
| 设备列表 | 设备列表 · 网络唤醒 | `DevicesWake.dc.html` | [浅色](screenshots/light/DevicesWake.webp) | [深色](screenshots/dark/DevicesWake.webp) |
| 设备列表 | 设备列表 · 添加设备 | `DevicesAdd.dc.html` | [浅色](screenshots/light/DevicesAdd.webp) | [深色](screenshots/dark/DevicesAdd.webp) |
| 基础设置 | 基础设置 | `Settings.dc.html` | [浅色](screenshots/light/Settings.webp) | [深色](screenshots/dark/Settings.webp) |
| 基础设置 | 基础设置 · 画面来源 | `SettingsVirtual.dc.html` | [浅色](screenshots/light/SettingsVirtual.webp) | [深色](screenshots/dark/SettingsVirtual.webp) |
| 基础设置 | 基础设置 · 快捷键 | `SettingsKeys.dc.html` | [浅色](screenshots/light/SettingsKeys.webp) | [深色](screenshots/dark/SettingsKeys.webp) |
| 高级设置 | 高级设置 | `AdvancedSettings.dc.html` | [浅色](screenshots/light/AdvancedSettings.webp) | [深色](screenshots/dark/AdvancedSettings.webp) |
| 高级设置 | 高级设置 · 状态与弹窗 | `AdvancedStates.dc.html` | [浅色](screenshots/light/AdvancedStates.webp) | [深色](screenshots/dark/AdvancedStates.webp) |
| 高级设置 | 高级设置 · 网络 | `AdvancedNetwork.dc.html` | [浅色](screenshots/light/AdvancedNetwork.webp) | [深色](screenshots/dark/AdvancedNetwork.webp) |
| 账号 | 账号 · 未登录 | `Account.dc.html` | [浅色](screenshots/light/Account.webp) | [深色](screenshots/dark/Account.webp) |
| 账号 | 账号 · 配置同步 | `AccountSync.dc.html` | [浅色](screenshots/light/AccountSync.webp) | [深色](screenshots/dark/AccountSync.webp) |
| 账号 | 账号 · 状态与弹窗 | `AccountStates.dc.html` | [浅色](screenshots/light/AccountStates.webp) | [深色](screenshots/dark/AccountStates.webp) |
| 会话 | 会话 · 窗口 | `Session.dc.html` | [浅色](screenshots/light/Session.webp) | [深色](screenshots/dark/Session.webp) |
| 会话 | 会话 · 全屏 | `SessionFullscreen.dc.html` | [浅色](screenshots/light/SessionFullscreen.webp) | [深色](screenshots/dark/SessionFullscreen.webp) |
| 会话 | 会话 · 连接中断 | `SessionReconnect.dc.html` | [浅色](screenshots/light/SessionReconnect.webp) | [深色](screenshots/dark/SessionReconnect.webp) |
| 会话 | 会话 · 重启确认 | `SessionRestart.dc.html` | [浅色](screenshots/light/SessionRestart.webp) | [深色](screenshots/dark/SessionRestart.webp) |
| 会话 | 会话 · 输入菜单 | `SessionInput.dc.html` | [浅色](screenshots/light/SessionInput.webp) | [深色](screenshots/dark/SessionInput.webp) |
| 会话 | 会话 · 最小窗口 | `SessionMin.dc.html` | [浅色](screenshots/light/SessionMin.webp) | [深色](screenshots/dark/SessionMin.webp) |
| 会话 | 会话 · 连接质量 | `SessionQuality.dc.html` | [浅色](screenshots/light/SessionQuality.webp) | [深色](screenshots/dark/SessionQuality.webp) |
| 会话 | 会话 · 显示菜单 | `SessionDisplay.dc.html` | [浅色](screenshots/light/SessionDisplay.webp) | [深色](screenshots/dark/SessionDisplay.webp) |
| 会话 | 会话 · 操作菜单（没有权限） | `SessionActionsMenu.dc.html` | [浅色](screenshots/light/SessionActionsMenu.webp) | [深色](screenshots/dark/SessionActionsMenu.webp) |
| 会话 | 会话 · 虚拟屏 | `SessionVirtual.dc.html` | [浅色](screenshots/light/SessionVirtual.webp) | [深色](screenshots/dark/SessionVirtual.webp) |
| 会话 | 会话 · 全屏工具栏 | `SessionToolbar.dc.html` | [浅色](screenshots/light/SessionToolbar.webp) | [深色](screenshots/dark/SessionToolbar.webp) |
| 会话 | 会话 · 申请权限 | `SessionPerm.dc.html` | [浅色](screenshots/light/SessionPerm.webp) | [深色](screenshots/dark/SessionPerm.webp) |
| 会话 | 会话 · 操作菜单 · 状态 | `SessionActions.dc.html` | [浅色](screenshots/light/SessionActions.webp) | [深色](screenshots/dark/SessionActions.webp) |
| 会话 | 会话 · 聊天与语音 | `SessionChat.dc.html` | [浅色](screenshots/light/SessionChat.webp) | [深色](screenshots/dark/SessionChat.webp) |
| 会话 | 会话 · 标签页 | `SessionTabs.dc.html` | [浅色](screenshots/light/SessionTabs.webp) | [深色](screenshots/dark/SessionTabs.webp) |
| 会话 | 会话 · 文件面板 | `SessionFiles.dc.html` | [浅色](screenshots/light/SessionFiles.webp) | [深色](screenshots/dark/SessionFiles.webp) |
| 文案表 | 文案表 · 第一轮 | `CopyTable.dc.html` | — | — |
| 文案表 | 文案表 · 第二轮 | `CopyTable2.dc.html` | — | — |
| 文案表 | 文案表 · 第三轮 | `CopyTable3.dc.html` | — | — |
| 文案表 | 文案表 · 第四轮 | `CopyTable4.dc.html` | — | — |

### 其他状态的截图

浅色和深色各一份，在 `light/`、`dark/` 下同名。

| 画板 | 文件 |
|---|---|
| 高级设置的 7 个标签 | `AdvancedSettings-net`、`-xport`、`-fwd`、`-sec`、`-perm`、`-log`、`-diag` |
| 基础设置的 5 个标签 | `Settings-quality`、`-audio`、`-look`、`-keys`、`-about` |
| 会话 · 全屏，工具栏展开 | `SessionFullscreen-expanded` |
| 托盘菜单，被控时 | `Tray-controlled` |

主页 · 连接中、主页 · 输入密码、主页 · 连接失败、会话 · 连接中断的每一种状态，缩小排在 [`connection-states.webp`](screenshots/connection-states.webp) 里，每张图下面写着对应的调节项取值。

### 主页
![主页](screenshots/light/Main.webp)

### 设备列表
![设备列表](screenshots/light/Devices.webp)

### 会话 · 窗口模式
![会话](screenshots/light/Session.webp)

### 来访请求
![来访请求](screenshots/light/HostRequest.webp)

### 基础设置 · 快捷键
![快捷键](screenshots/light/SettingsKeys.webp)

### 四档材质（主页）
![材质](screenshots/materials-main.webp)

## 已经定下的设计决定

实现时以这些为准。它们和现有代码的差异，在未实现清单里逐条列出。

1. **主菜单**：主页 / 设备列表 / 基础设置 / 高级设置，菜单栏底部是账号，再往下是连接状态。每个菜单项都是图标加文字。会话窗口没有主菜单。
2. **叫法**：设备代码、临时密码、固定密码（不再叫「号码」「连接密码」）。权限叫法用程序的：传文件、隐私幕布。
3. **快捷键**：下面是默认键，用户可以在 基础设置 → 快捷键 里改（见第 18 条）。

   | 默认键 | 作用 | 发给对方吗 |
   |---|---|---|
   | 右 Ctrl | 切换按键发给对方还是留在本机 | 不发 |
   | Ctrl+Alt+F | 全屏 | 不发 |
   | Ctrl+Alt+H | 全屏时隐藏或找回工具栏 | 不发 |
   | Ctrl+Alt+1…9 | 切到对方第 N 块显示器 | 不发 |
   | Ctrl+Alt+D | 换到对方的下一块显示器 | 不发 |
   | Ctrl+Alt+S / T / M | 统计浮层 / 焦点移到工具栏 / 省流 | 不发 |
   | Ctrl+Alt+Shift+1 / 2 / 3 | 画质：清晰 / 均衡 / 流畅 | 不发 |
   | Ctrl+Alt+滚轮 / 按下滚轮 | 放大或缩小画面 / 恢复原来的大小 | 不发 |
   | Ctrl+Alt+PageUp / PageDown | 上一个 / 下一个标签 | 不发 |
   | Ctrl+Alt+Shift+M / V | 游戏模式下放开或锁回鼠标 / 麦克风静音 | 不发 |
   | Ctrl+Alt+End | 发送 Ctrl+Alt+Del | 发 Ctrl+Alt+Del |

   被控时只认本机键盘：Ctrl+Alt+F12 立即断开对方，Ctrl+Alt+P 开关隐私幕布，Ctrl+Alt+F4 恢复真实屏幕。本机是 Mac 时用同一组物理键（⌃⌥ 加同一个键，切换按键去向是右 ⌘），Mac 上没有被控时的键。
4. **材质**：实色 / 磨砂 / 液态玻璃 / 色散四档。会话界面压在视频上，玻璃要更不透明：浅色 84–90%，深色 82–90%。
5. **原生窗口**：会话窗口、来访请求、被控提示条和它弹出的面板、托盘菜单都由程序原生绘制，只用系统提供的背景模糊，不用折射和色散。
6. **会话窗口（窗口模式）**：只有一行界面，会话标签和工具都在标题栏里，不压画面。会话多了用标签页，可以拖出成单独的窗口。
7. **会话窗口（全屏）**：一条小工具栏，可以收起、展开、固定、隐藏，能停到屏幕四条边；隐藏后留一个小把手。两边都有两块以上的屏幕时，「显示」菜单多一项「铺满本机所有显示器」，把对方的几块屏分别铺到本机的几块屏上。
8. **断开**：只有在文件还在传输时才弹确认，其他时候直接断开。
9. **移除设备**：从列表移除一台已配对的设备，会一并撤销配对；撤销配对和移除都要二次确认。
10. **设备权限**：8 项（控制、传文件、剪贴板、声音、麦克风、隐私幕布、端口转发、重启），预设「完全访问 / 仅看画面 / 自定义」。
11. **来访请求**：
    - 弹窗用不透明底，不用玻璃；
    - 带防骗提示；
    - 先给预设，点「展开 8 项」才出现勾选；第一次连接的设备按「新设备的默认权限」勾选，默认不含传文件；
    - 第一次连接时「接受」先锁几秒并倒数，30 秒没人点自动拒绝；
    - 键盘焦点默认在「拒绝」，对方的键盘鼠标点不到这个窗口里的按钮；
    - 同一时间只有一个控制会话，已被控时又来请求，写明会断开谁。
12. **被控中**：提示条上的锁打开这次会话的权限面板，随时开关、马上生效。托盘菜单被控时只有四项：查看会话、信任这台设备…、收回权限…、断开当前会话。
13. **临时密码**：纯数字，默认 8 位、四位一组；长度可在高级设置里选。
14. **信任设备**：可以设信任期限，到期后再连要输密码；已信任的设备有上限。
15. **虚拟屏**：
    - 被控端默认用虚拟屏；接着显示器时用真实屏幕；
    - 控制方可以强制改用虚拟屏；
    - 被控端可以设置是否允许对方强制。
16. **文字无损清晰**：默认开启。
17. **账号同步**：密码与密钥先用同步口令在本机加密再上传，服务器读不了。
18. **快捷键可以改**（DS-41）：基础设置的「快捷键」标签，分「控制别人时」「被控时」两组。
    - 点键位，按下新组合键就保存，马上生效；可以清空、恢复默认、全部恢复默认。
    - 「立即断开对方」「恢复真实屏幕」能改不能清空。
    - 不能用的键当场说原因，不保存：没带 Ctrl 或 Alt、系统留着的键、已经用在别的动作上（可以「改用到这里」）。
    - 账号同步时 Windows 和 Mac 的快捷键分开存。

## 还没定的

下面这些画板和说明里标着「待定」。画板先按「暂用」一栏画，实现时可以先照做，定下来再改。

| 画板 | 还没定什么 | 暂用 |
|---|---|---|
| 主页 · 本设备卡片 | 复制后的提示多久消失 | 2 秒 |
| 主页 · 本设备卡片 | 临时密码默认明文还是隐藏（待确认） | 明文显示 |
| 主页 · 最近列表的状态 | 列表里要不要写直连、中转 | 先不写，只写在线 / 正在被控 / 离线 / 状态未知 |
| 主页 · 连接中 | 连上后弹窗多久消失 | 约 0.5 秒 |
| 主页 · 来访请求 · 状态 | 第一次连接时「接受」锁几秒 | 5 秒 |
| 主页 · 被控中 · 状态 | 「多久再确认一次」的档位 | 不确认 / 30 分钟 / 1 小时，画板用 30 分钟 |
| 主页 · 被控中 · 状态 | 定时确认多久不答就断开 | 60 秒 |
| 主页 · 被控中 | 对方强制用虚拟屏时，提示条要不要标「对方在虚拟屏上操作」（见未实现清单 C2） | 没有画 |
| 主页 · 新版本 | 「已更新到…」提示多久消失 | 8 秒 |
| 设备列表 · 配对 | 每个配对码有效多久 | 10 分钟 |
| 设备列表 · 配对结果与信任 | 已信任设备的上限 | 64 台 |
| 设备列表 · 已配对 | 信任期限的档位 | 30 天 / 90 天 / 1 年 / 永不过期，默认 90 天 |
| 设备列表 · 已配对 | 多少天以内标「N 天后到期」 | 7 天 |
| 设备列表 · 权限 | 「设备权限已更新」提示多久消失 | 4 秒 |
| 设备列表 · 分组管理 | 分组名最长几个字 | 20 个字 |
| 设备列表 · 网络唤醒 | 等设备上线多久算超时 | 2 分钟 |
| 基础设置 · 画面来源 | 对方强制用虚拟屏、本机显示器没人用时是否直接切换 | 直接切换 |
| 高级设置 | 「临时密码长度」的档位 | 6 / 8 / 10 位，默认 8 位 |
| 高级设置 | 连接记录滚到底一次再加载几条 | 50 条 |
| 会话 · 输入菜单 | 「按键发给」的三档 | 本机 / 对方 / 仅全屏时给对方 |
| 会话 · 连接中断 | 重连的等待秒数和次数 | 8 秒、3 秒后、共 5 次（示例） |
| 会话 · 重启确认 | 能不能重启到安全模式（看各平台） | 画了这一项，不支持的平台不显示 |
| 会话 · 全屏工具栏 | 离边多少像素吸附 | 未画数值 |
| 会话 · 全屏工具栏 | 第一次全屏的提示按设备还是全局只提示一次 | 未定 |
| 会话 · 虚拟屏 | 对方显示器没人用时是否直接切换 | 直接切换 |
| 会话 · 申请权限 | 控制端等对方同意多久算超时 | 30 秒 |
| 会话 · 申请权限 | 管理员权限：对方多久没点算超时 | 2 分钟 |
| 会话 · 申请权限 | 另一种提权方式：控制端输入对方的管理员账号密码 | 画了简版 |
| 会话 · 聊天与语音 | 新消息提示条多久收起 | 5 秒 |
| 会话 · 文件面板 | 取文件时对方能看到哪些位置 | 桌面、文档、下载 |
| 账号 · 状态与弹窗 | 找回密码时验证码能输错几次 | 界面只写还剩几次 |
| 账号 · 状态与弹窗 | 用户协议和隐私政策的地址 | 跟随「账号服务器」 |
