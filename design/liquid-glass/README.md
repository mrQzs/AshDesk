# AshDesk 液态玻璃界面设计稿

这是 2026-12-02 定稿的第二版界面设计，从设计画布导出（画布第 25 版）。第一版原型在 `design/prototype/`。

- 还没实现的部分：[`docs/设计稿未实现与未完成清单.md`](../../docs/设计稿未实现与未完成清单.md)
- 各功能该参考哪个产品：[`docs/功能体验参考清单.md`](../../docs/功能体验参考清单.md)

## 目录

```
design/liquid-glass/
├── README.md
├── screenshots/
│   ├── light/<画板>.webp      浅色 · 液态玻璃
│   ├── dark/<画板>.webp       深色 · 液态玻璃
│   └── materials-main.webp    主页的四档材质对照
└── src/
    ├── canvas.json            画板清单：分页、位置、尺寸
    ├── glass.css              全部样式：颜色、材质、组件
    ├── store.js               主页和设备列表共用的演示数据
    └── <画板>.dc.html         每个画板一个文件
```

## 怎么看

- **截图**：直接看 `screenshots/`。
  - 截图由 Chromium 渲染，1 倍像素，存成 WebP（质量 90）。
  - 主窗口画板是 1120×740，会话和被控端画板是 1280×800，托盘是 440×600。
- **交互版**：在设计画布里打开。画布默认是私有的，需要所有者分享后别人才能看。
- **`src/`**：设计源文件，**不能直接用浏览器打开**。每个文件第一行引用的 `support.js` 是设计画布自带的运行时，它不属于本仓库，也不随仓库分发。
  - `src/` 的用途是给实现提供准确的数值：颜色、尺寸、间距、文案、状态规则。
  - 颜色和材质的数值都在 `glass.css` 文件开头的变量里，和 `design/prototype/styles.css`、`ui/main_window.cpp` 用的是同一套值。

## 画板一览

| 分页 | 画板 | 源文件 | 浅色 | 深色 |
|---|---|---|---|---|
| 主页 | 主页 | `Main.dc.html` | [截图](screenshots/light/Main.webp) | [截图](screenshots/dark/Main.webp) |
| 主页 | 来访请求 | `HostRequest.dc.html` | [截图](screenshots/light/HostRequest.webp) | [截图](screenshots/dark/HostRequest.webp) |
| 主页 | 被控中 | `HostActive.dc.html` | [截图](screenshots/light/HostActive.webp) | [截图](screenshots/dark/HostActive.webp) |
| 主页 | 托盘菜单 | `Tray.dc.html` | [截图](screenshots/light/Tray.webp) | [截图](screenshots/dark/Tray.webp) |
| 设备列表 | 设备列表 | `Devices.dc.html` | [截图](screenshots/light/Devices.webp) | [截图](screenshots/dark/Devices.webp) |
| 设备列表 | 配对 | `Pairing.dc.html` | [截图](screenshots/light/Pairing.webp) | [截图](screenshots/dark/Pairing.webp) |
| 基础设置 | 基础设置 | `Settings.dc.html` | [截图](screenshots/light/Settings.webp) | [截图](screenshots/dark/Settings.webp) |
| 高级设置 | 高级设置 | `AdvancedSettings.dc.html` | [截图](screenshots/light/AdvancedSettings.webp) | [截图](screenshots/dark/AdvancedSettings.webp) |
| 账号 | 未登录 | `Account.dc.html` | [截图](screenshots/light/Account.webp) | [截图](screenshots/dark/Account.webp) |
| 账号 | 配置同步 | `AccountSync.dc.html` | [截图](screenshots/light/AccountSync.webp) | [截图](screenshots/dark/AccountSync.webp) |
| 会话 | 窗口模式 | `Session.dc.html` | [截图](screenshots/light/Session.webp) | [截图](screenshots/dark/Session.webp) |
| 会话 | 全屏 | `SessionFullscreen.dc.html` | [截图](screenshots/light/SessionFullscreen.webp) | [截图](screenshots/dark/SessionFullscreen.webp) |
| 会话 | 连接中断 | `SessionReconnect.dc.html` | [截图](screenshots/light/SessionReconnect.webp) | [截图](screenshots/dark/SessionReconnect.webp) |

截图只拍了每个画板的**默认状态**。菜单、弹窗、各种切换状态，要看源文件里的 `sc-if` 条件，或者在画布里点开。

### 主页
![主页](screenshots/light/Main.webp)

### 设备列表
![设备列表](screenshots/light/Devices.webp)

### 会话 · 窗口模式
![会话](screenshots/light/Session.webp)

### 来访请求
![来访请求](screenshots/light/HostRequest.webp)

### 四档材质（主页）
![材质](screenshots/materials-main.webp)

## 已经定下的设计决定

实现时以这些为准。它们和现有代码的差异，在未实现清单里逐条列出。

1. **主菜单**：主页 / 设备列表 / 基础设置 / 高级设置，菜单栏底部是账号，再往下是连接状态。每个菜单项都是图标加文字。会话窗口没有主菜单。
2. **叫法**：设备代码、临时密码、固定密码（不再叫「号码」「连接密码」）。
3. **快捷键**：

   | 快捷键 | 作用 | 发给对方吗 |
   |---|---|---|
   | 右 Ctrl | 切换按键发给对方还是留在本机 | 不发 |
   | Ctrl+Alt+F | 全屏 | 不发 |
   | Ctrl+Alt+H | 隐藏工具栏 | 不发 |
   | Ctrl+Alt+1…9 | 切换显示器 | 不发 |
   | Ctrl+Alt+End | 发送 Ctrl+Alt+Del | 发 Ctrl+Alt+Del |
4. **材质**：实色 / 磨砂 / 液态玻璃 / 色散四档。会话界面压在视频上，玻璃要更不透明：浅色 84–90%，深色 82–90%。
5. **会话窗口（窗口模式）**：只有一行界面，会话标签和工具都在标题栏里，不压画面。
6. **会话窗口（全屏）**：一条居中的小工具栏，可以收起、展开、固定、隐藏，隐藏后屏幕顶端留一个小把手。
7. **断开**：只有在文件还在传输时才弹确认，其他时候直接断开。
8. **移除设备**：从列表移除一台已配对的设备，会一并撤销配对；撤销配对和移除都要二次确认。
9. **来访请求**：
   - 弹窗用不透明底，不用玻璃；
   - 带防骗提示；
   - 第一次连接的设备，默认不给文件权限。
10. **虚拟屏**：
    - 被控端默认用虚拟屏；接着显示器时用真实屏幕；
    - 控制方可以强制改用虚拟屏；
    - 被控端可以设置是否允许对方强制。
11. **文字无损清晰**：默认开启。
