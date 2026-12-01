# CatOS 文档总索引

> **本项目是官方版 CatOS 的发行版。** 官方版本（上游）是 <https://github.com/Nothing-Left2024/CatOS-Next>（分支 `master`，Apache-2.0）；本仓库 `ocean-2026/catos-os` 在官方内核之上提供块化 GUI、CE 应用集、14 道门禁、安装/设置与交付流程。
> 与官方版的二进制兼容目标、已核实的差距与代价，见 [`developer/93-设计规格/kernel/官方版兼容层.md`](developer/93-设计规格/kernel/官方版兼容层.md)。

> 2026-12-01 重构。`docs/` 只保留四类文档，不再在根目录新增散装 Markdown。
> 单一入口：**开发者看 `developer/README.md`，用户看 `用户手册/README.md`，查历史看 `历史版本变更/README.md`，找旧稿看 `临时废弃/README.md`。**

## 30 秒路由

| 我想…… | 去读 |
|---|---|
| 第一次接手、跑起来、改第一行 | `developer/01-getting-started.md` |
| 查架构、代码地图、GUI 契约、构建、门禁 | `developer/README.md` |
| 看现在还有什么没做 | `developer/90-待办/全局待办总表.md` |
| 学官方上游、查设备特定结论 | `developer/91-上游学习/README.md` |
| 查以前踩过的坑、可复用经验、缺陷编号 | `developer/92-经验与判例/README.md` |
| 找设计规格（GUI/ABI/网络/包/测试） | `developer/93-设计规格/README.md` |
| 快捷键、图形模式、桌面自启动 | `用户手册/README.md` |
| 某个版本改了什么 | `历史版本变更/README.md` |
| 找已废弃报告、旧交接、重复稿 | `临时废弃/README.md` |
| 代理开工红线与协作纪律 | 仓库根 `AGENTS.md` |

## 目录

```text
docs/
  README.md                  # 本页：四类总入口（根目录唯一 Markdown）
  developer/                 # 开发者文档（唯一开发入口）
    00-14                    # 架构/上手/代码地图/GUI/ABI/构建/门禁/调试/规范/路线
    90-待办/                 # 待办总表（非 bug 需求 + 承诺回填）
    91-上游学习/             # 官方 CatOS-Next 学习笔记、全量清单、声卡/驱动
    92-经验与判例/           # history（易错点）、experience（经验）、内核问题清单
    93-设计规格/             # 设计规格：gui/ kernel/ net-pkg/ test-build/ + gui-contracts/
  用户手册/                  # 面向使用者：快捷键、图形模式、桌面自启动
  历史版本变更/              # 版本说明、全版本精华萃取、v2.82 专项
  临时废弃/                  # 临时稿/废弃稿/旧交接/重复报告；不是当前事实
```

> 2026-12-01 收口完成：原先散在 `docs/` 根的 32 份规格已全部迁入 `developer/93-设计规格/` 的四个子目录，根目录只剩本 README 与一份需求输入表（`CatOS_用户反馈分析.xlsx`）。分类明细见 [`developer/93-设计规格/README.md`](developer/93-设计规格/README.md)，迁移记录见文末。

## 文档生命周期（强制）

1. **新文档先入 `临时废弃/`**：文件名带日期，如 `临时废弃/2026-12-01-主题.md`。不要在 `docs/` 根新建 Markdown。
2. **用完提炼**：把结论并入 `developer/` 对应页、`历史版本变更/` 或 `92-经验与判例/`；原稿保留在 `临时废弃/` 或删除，不两头维护。
3. **合并优先**：同一主题只留一个 canonical 文档；旧稿只保留“为什么被取代”的一句话和链接。
4. **过时内容取精华**：版本相关的进 `历史版本变更/`，可复用教训进 `92-经验与判例/`，一次性过程稿进 `临时废弃/`。
5. **不在 docs 根新增**：`docs/` 根只允许本 README；活跃设计文档一律进 `developer/93-设计规格/` 对应子目录并登记。

## 当前 canonical 文档

- 代理总则：仓库根 `AGENTS.md`（开发者入口索引 `developer/00-代理总则.md`）
- 开发者入口：`developer/README.md`
- 待办：`developer/90-待办/全局待办总表.md`
- 上游学习：`developer/91-上游学习/upstream-notes.md`、`CatOS-上游Next-全部可学清单-2026-12-01.md`
- 经验/判例：`developer/92-经验与判例/history.md`、`experience.md`、`CatOS-内核问题清单.md`
- 兼容与扩展：`developer/93-设计规格/kernel/官方版兼容层.md`、`应用API注册.md`
- 历史总览：`历史版本变更/00-全版本精华萃取-2026-12-01.md`
- 废弃说明：`临时废弃/README.md`

## 迁移记录

**2026-12-01（本页收口）**：`docs/` 根 32 份 Markdown 按四类归位，全仓 127 处引用同步改写（含 5 个 C/Python/shell 源文件注释）。

| 去向 | 份数 | 内容 |
|---|---|---|
| `developer/93-设计规格/gui/` | 13 | 块化 GUI 三份规格 + 后续规划、CDE、HTML 转换规范与原型规范、渲染层、桌面美学两份、声明式桌面、浏览器、GUI 路线图、IME |
| `developer/93-设计规格/kernel/` | 8 | 线程、动态链接、缓冲归属、locale、PE 动态链接、离线重定位、panic 分级、安全模式 |
| `developer/93-设计规格/net-pkg/` | 3 | 包仓库、交叉编译、cc 编译器 |
| `developer/93-设计规格/test-build/` | 4 | 系统内测试指南/文档、开机打点、回归端口 |
| `临时废弃/` | 4 | PLAN、ROADMAP、块化 GUI 进度表、2026-11-18 测试轮次 |

迁移前全量备份：`_archive/docs-snapshot-20261201.zip`。校验：`docs/` 与仓库根共 128 条 Markdown 相对链接全部可达；`docs/` 根残留 0 份规格。

**仍留在 `docs/` 根的非 Markdown**：`CatOS_用户反馈分析.xlsx`（需求输入，历史决策明确保留）、`sequence-diagram.mermaid`（他人未跟踪产物）。
