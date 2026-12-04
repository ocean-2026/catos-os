# 开发者文档 · 设计规格

> 这里回答“应该怎么做”。进度、一次性报告、失败记录不进来：进度进 `../90-待办/`，历史进 `../../历史版本变更/`，旧稿进 `../../临时废弃/`。
> **2026-12-01 收口**：原先散在 `docs/` 根的 32 份规格已全部迁入本目录（`gui/ kernel/ net-pkg/ test-build/` 四个子目录），`docs/` 根不再保留任何规格 Markdown。新增规格直接放对应子目录并在本页登记。

## 目录结构

```text
93-设计规格/
  gui/          块树、几何、层叠、渲染、桌面、IME、HTML 转换（13 份）
  kernel/       线程、动态链接、缓冲归属、locale、重定位、panic、安全模式（8 份）
  net-pkg/      包仓库、交叉编译、cc 编译器（3 份）
  test-build/   系统内测试指南/文档、开机打点、回归端口（4 份）
  gui-contracts/ 四份具有约束力的 GUI 契约 + 唯一写者审计 + P4/P5 任务
```

## GUI / 桌面 / 渲染

| 文档 | 内容 |
|---|---|
| [块化 GUI 设计规格](gui/块化GUI-设计规格.md) | 内核级块树、几何/层叠/命中/脏位/实例注册 |
| [块化 GUI v2 规格](gui/块化GUI-v2-规格.md) | 任意矩形排版、溢出三态、拖拽/缩放、画布子矩形脏区 |
| [画布通道 ABI](gui/块化GUI-画布通道ABI.md) | v2.81 隔离式画布通道 |
| [块化 GUI 后续规划](gui/块化GUI-后续规划.md) | v1.x → v2 → v3 的能力边界 |
| [CDE 模块化设计](gui/CDE-模块化设计.md) | 可拆卸/可安装的图形桌面扩展 |
| [HTML → 块树转换规范](gui/HTML-块树-转换规范.md) | HTML/CSS 到 block 树的映射 |
| [HTML 原型开发规范 v3](gui/HTML原型-开发规范-v3.html) | 原型稿的写法与可转换边界（HTML 原文） |
| [UI 原型工坊使用指南](gui/CatOS-UI原型工坊-使用指南.md) | 块树渲染器：JSON 树怎么写成能上屏的界面，字段表、17 kind、导出与边界 |
| [渲染层前后端分离](gui/CatOS-渲染层前后端分离设计.md) | v2.7/v2.8 渲染边界 |
| [桌面美学 G2 规格](gui/桌面美学-苹果G2规格.md)、[改造清单](gui/桌面美学-改造清单.md) | 连续曲率、8pt 网格、双层阴影 |
| [声明式桌面适配评估](gui/声明式桌面-适配评估.md) | 外部方案能否映射到当前块树 |
| [浏览器可行性](gui/浏览器-可行性.md) | v0 零件选型与边界 |
| [browser.json 可行性评估](gui/浏览器-browser.json可行性评估-2026-12-03.md) | 设计稿逐条对照内核契约，A/B/C 三档落地方案 |
| [GUI 进阶路线图](gui/GUI-进阶-路线图-v1.md) | 后续视觉/交互能力 |
| [中文输入法规划](gui/ime-plan.md) | IME 三阶段设计、候选条与词表预算 |

## 内核 / ABI / 内存 / 并发

| 文档 | 内容 |
|---|---|
| [用户态多线程](kernel/threading.md) | process/thread 分层、TLS、抢占 |
| [动态链接](kernel/dynamic-linking.md) | CSO1 共享库、文件映射、ld.so |
| [内核静态缓冲归属](kernel/hosted-buffers.md) | Stage 3C 缓冲归属 |
| [Locale 最小可用](kernel/locale.md) | setlocale/LC_* 骨架 |
| [PE 动态链接设计](kernel/pe-dynamic-linking-design.md) | PE/EXE 可行性 |
| [离线重定位设计](kernel/offline-relocation-design.md) | 路线 1 详细设计 |
| [异常/崩溃分级](kernel/panic-tiers.md) | panic 分级与处置 |
| [安全模式规格](kernel/安全模式-规格.md) | SAK 安全模式 |
| [官方版兼容层](kernel/官方版兼容层.md) | 上游 185 槽 / 我们 99 槽的差距台账、L1–L4 分级、双表并存方案 |
| [应用 API 注册](kernel/应用API注册.md) | 应用注册自己的 ABI，别人像调系统接口一样调；槽 100..104（槽 99 已由 `locale_ctype` 占用） |
| [触摸板/触屏支持设计](kernel/触摸板触屏支持设计-2026-12-04.md) | PS/2 触控板 / USB-HID / I2C-HID 探测回退、事件归一、手势边界、与现有 PS/2 路径共存；只出规格，不改 ABI/kind |

## 网络 / 包 / 工具链

| 文档 | 内容 |
|---|---|
| [包管理器与仓库链路](net-pkg/pkg-repo-design.md) | 本地/远程仓库、签名包 |
| [交叉编译上游源码](net-pkg/p2-f5-cross-compile-design.md) | pkg fetch 交叉编译设计 |
| [cc 微型 C 编译器](net-pkg/cc-design.md) | cc.ce 目标与边界 |
| [汉化待办](../90-待办/help-中文汉化待办.md) | help 63 项清单（历史执行清单，当前状态以总表 B 线为准） |

## 测试 / 诊断 / 构建

| 文档 | 内容 |
|---|---|
| [系统内测试指南](test-build/CatOS-系统内测试指南.md) | 系统内测试套件与用法 |
| [系统内测试文档](test-build/CatOS-系统内测试文档.md) | 测试项说明 |
| [开机耗时打点](test-build/boot-timing.md) | 启动阶段计时与基线 |
| [回归端口分配](test-build/regression-ports.md) | 端口/基线豁免登记（`tests/run_full_regress.sh` 引用） |

## GUI 契约专档

[gui-contracts/](gui-contracts/)：矩形权威、层叠/透明度、脏标记、焦点/实例、唯一写者审计、P4/P5 任务与门禁预算。入口见 [MAPPING](gui-contracts/MAPPING.md)。

## 已迁出的旧稿

以下文档不再属于“当前规格”，已移入 `../../临时废弃/`，只作追溯；**当前口径以 `../11-roadmap.md` 与 `../90-待办/全局待办总表.md` 为准**：

| 文档 | 为什么不在本目录 |
|---|---|
| [PLAN-通用操作系统](../../临时废弃/PLAN-通用操作系统.md) | 2026-11-16 的通用化执行计划，批次真相源已被 `../11-roadmap.md` 取代 |
| [ROADMAP-通用操作系统](../../临时废弃/ROADMAP-通用操作系统.md) | 2026-11-10 行动纲领，同样被 `11-roadmap` 取代 |
| [块化 GUI 进度表](../../临时废弃/块化GUI-进度.md) | 通宵推进的过程台账（截止 2026-11-24），进度类不进规格 |
| [2026-11-18 测试轮次](../../临时废弃/系统内测试文档-2026-11-18.md) | 一次性测试记录，用例已被 `test-build/` 两份测试文档吸收 |
