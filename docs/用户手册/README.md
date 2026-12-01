# CatOS 用户手册

> 面向“把 CatOS 跑起来、用起来”的读者。开发/改内核请回 `../developer/README.md`。
> 本目录只收当前仍适用的用户文档；旧版本说明放 `../历史版本变更/`。

| 文档 | 内容 |
|---|---|
| [快捷键](快捷键.md) | 控制台、分页器、图形桌面常用键；以当前 shell 实际支持为准 |
| [图形模式能力说明](CatOS-图形模式能力说明.md) | VGA Mode 13h 时代的图形能力边界；块化桌面请看 developer/93 |
| [桌面自启动说明](桌面自启动-说明.md) | `GUI_AUTOSTART` 与 `/etc/autostart` 的用法与排错 |

## 使用顺序

1. 先用 ISO 启动，确认能进 shell / 桌面。
2. 查快捷键与图形模式边界。
3. 要让桌面开机自启，按 `桌面自启动-说明.md` 改 `/etc/autostart`。
4. 需要装应用/改系统，回到 `developer/01-getting-started.md` 的命令清单。

## 不在本目录

- 系统内测试指南、门禁、QEMU 取证：属于开发者文档，见 `../developer/93-设计规格/README.md`。
- 版本变更：见 `../历史版本变更/README.md`。
