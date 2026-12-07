# QR Code generator library（第三方）

- 上游：https://github.com/nayuki/QR-Code-generator（C++ 实现 `cpp/qrcodegen.hpp`、`cpp/qrcodegen.cpp`）
- 版本：v1.8.0 之后上游 `master` 提交 `9a217d443937f60cc56c1458c39a211d7f2d3af5`（2026-11-03）
- 许可：MIT License（`LICENSE`）
- 用途：在「高级设置 → 安全 → 二次验证密钥」弹窗中离线生成 `otpauth://` 二维码，零外部依赖、不联网。
- 引入方式：直接将未修改的上游单文件源码 `qrcodegen.hpp` / `qrcodegen.cpp` 静态编入 `ashdesk_qrcodegen`，链接到 `ashdesk_widgets`。
