# Monocypher 4.0.2（第三方）

- 上游：https://monocypher.org/ （`https://monocypher.org/download/monocypher-4.0.2.tar.gz`）
- 版本：4.0.2（上游压缩包里的 `src/monocypher.h`、`src/monocypher.c`、`LICENCE.md`；本目录里对应为 `monocypher.h`、`monocypher.c`、`LICENSE.md`，上游把许可文件拼作 `LICENCE.md`，这里存为 `LICENSE.md`）
- 许可：BSD-2-Clause OR CC0-1.0 双许可（`LICENSE.md`）
- 用途：在界面端提供零外部依赖的 Argon2id 口令派生与 XChaCha20-Poly1305 AEAD 端到端加密原语（`ui/e2ee_crypto.cpp`）。
- 引入方式：直接将未修改的上游单文件源码 `monocypher.c` / `monocypher.h` 静态编入 `ashdesk_crypto`，以 `SYSTEM` 头文件路径链接到 `ashdesk_widgets`，免受项目 `-Wconversion` 严格警告拦截。
