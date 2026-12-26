# v2.98 Northstar 逐字文件抬出 — 评审报告（§3.3 P1）

- 工作树：`/home/user/wt/northstar`，分支 `feat/v298-northstar`，基线 `1ac961ce`
- 上游仓库：`github.com/nordstjernen-web/northstar-web-browser`（GPL-3.0-or-later，1.0.35-dev 系列）
- 上游 HEAD（depth-1 clone）：`5902bb125bdcdd967755aad3cf45a8f93f2afc9e`
- 管线：宿主 cc 编译单 TU（glib-lite v2 定义 + 共享 extras + shim stub + 逐字上游 .c + 自测 driver），
  `python3 tests/ce_sim.py` 跑模拟；driver 成功退出码 `42`，失败退出码 `91+`。不起 QEMU，不跑 build.sh，不 push。
- 许可红线：上游 GPL 逐字源码与含逐字段落的 combined TU 一律只在 `/tmp/northstar-lift/<mod>/`，
  **不入库**；仓库内只提交 harness/shim 代码、编译/运行日志、sha256 与改法清单、可复跑脚本。

## 回归基线（真跑）

| 检查 | 结果 |
| --- | --- |
| `sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh` | rc=91（地基未回退），`TIER0 PASS: rc=91` |
| `python3 tests/cc_conformance/run.py` | cases=410 PASS=410 FAIL=0 |
| `sh tests/cc_std/run_std_tests.sh` | cases PASS=10 FAIL=0；headers PASS=22 FAIL=0 |

## 总览

| # | 模块 | 上游 .c 行数 | 上游 .h 行数 | 结果 | 模拟退出码 | 核心断言 |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | media_types | 248 | 40 | FAIL | 编译失败（无镜像） | 未跑 |
| 2 | css_syntax | 518 | 48 | **PASS** | 42 | 91,92,93,94,95,96,97,98,99,100 |
| 3 | download_name | 109 | 29 | **PASS** | 42 | 91,92,93,94,95 |
| 4 | netutil | 349 | — | FAIL | 未编译 | 依赖缺口 |
| 5 | encoding | 1580 | 50 | FAIL | 未编译 | 外部 lexbor 依赖 |
| 6 | config | 563 | 90 | FAIL | 未编译 | 线程/文件 API 缺口 |
| 7 | css_calc | 804 | — | FAIL | 未编译 | 全局字符串表缺口 |

> 顺序按待办 §3.3：media_types → css_syntax → download_name → netutil → encoding → config → css_calc。
> 本线只改 `include/cc_std/**`（只加不改语义）、`tests/northstar/**`、本报告目录；`kernel_v25/extapp/cc.c`、
> 内核 src/、`build.sh` 未触碰。

## 已落定的 cc 语言面缺口（本线不改 cc.c，只能在 shim / 生成 TU 层适配）

1. **全局结构体花括号初始器不接受字符串字面量或跨全局引用**：`cexpr_primary` 只认
   TK_NUM / TK_CHR / 枚举常量 / sizeof，TK_STR 与变量引用报 `bad constant expression`。
   这是 media_types、css_calc 的阻塞根因。cc 自身既定规避模式是运行时 `init_tables()`。
2. **符号名截断**：`sym_t::name[28]`（注册截到 27），`const_t::name[24]`（枚举成员截到 23）。
   超长函数名 / 枚举常量名注册后按全名查不到。
3. **枚举尾逗号 bug**：`typedef enum { A, B, } name;` 末成员后尾逗号让解析器把 `}` 误读成新成员。
   仅对生成 TU 副本归一化，provenance 逐字原件保留。
4. **typedef 别名表 24 项近满**；**宏表 48 项**；嵌套头展开缓冲 16 KiB。extras 已用对象宏
   代替 gsize/gssize/guchar/gchar 等 typedef，省别名槽。
5. **sizeof 只接类型**，不接表达式（`sizeof(arr)` / `sizeof(arr[0])` 不行）。
6. **局部结构体花括号初始器 RHS 仅常量**，不能引用形参 / 变量；非字段必须显式零初始化。
7. 单 TU、无链接器；cc 不支持 `extern`；`g_autofree`（cleanup 属性）在 cc 方言中为空宏。

---

## 1. media_types — FAIL（编译失败，未跑出断言）

- 上游 provenance：
  - `media_types.c` sha256 `2fae4caa664807ed2da69984b91bca68114dd69e4423c29eda6f510f28f57501`，248 行
  - `media_types.h` sha256 `5c191c0081595ca109a7e3f9ba16202448808e9cbf8c1aa75fd1a8c8ea041ce5`，40 行
- 仓库内 shim（我们自己的代码）：
  - `tests/northstar/media_types/shim/dom.h`：扁平 `ns_node`（attr_src/attr_type 字段）、
    `NS_NODE_ELEMENT`、`NS_TAG_AUDIO`、`NS_TAG_SOURCE`；
  - `shim/mse.h`：`ns_mse_type_supported` 桩返回 0；
  - `shim/audio/mp3.h`：`ns_mp3_available` 桩返回 0；
  - `dom_shim.c`：DOM 后端桩实现。
- 编译证据（`logs/media_types.compile.log`）：
  ```
  source: /tmp/northstar-lift/media_types/combined.c
    26603 bytes, 9865 tokens
  cc: line 1283: too many typedefs [token: punct ;]
  ```
- **剩余缺口（cc 侧还差什么）**：
  1. typedef 别名表已满（24 项），shim 头与上游头的类型别名把槽位耗尽；需要 cc 侧扩大别名表，
     或本线把 shim 类型也改成对象宏（但下一条缺口仍在）。
  2. 文件级 `mpeg_audio_codecs[]` / `mpeg_system_audio_codecs[]` / `ogg_codecs[]` /
     `opus_codecs[]` / `mpeg1_video_codecs[]` 字符串数组，以及 `media_types[]` 13 行 row 表
     含 mime 字符串字面量与跨全局 codecs 指针引用，命中缺口 1，全局花括号初始器无法构造。
     需要 cc 侧允许全局初始器引用字符串与已注册全局，或把表改为运行时 `init_tables()` 构造
     （大改上游文件布局，本线语言面不支持）。
- 后端 MP3 / MSE 桩均返回 0，无真实解码器栈；断言计划见 `driver.c`（audio/mpeg CANNOT、
  video/mpeg MAYBE、`video/mpeg; codecs="mp1v"` PROBABLY、video/mp4 MAYBE、answer_string 映射、
  select_source 跳过不可用 source），待语言面放开后可直接复跑。

## 2. css_syntax — PASS（rc=42）

- 上游 provenance：
  - `css_syntax.c` sha256 `0e5df3fbf5f7f0ba93400f550bd6194ef6a03df738ae1cfbe2baeb5c8d71f256`，518 行
  - `css_syntax.h` sha256 `6ac69c43e3ec41d21745f94bc72f24d139f830c7171dec88b035588bdee08cef`，48 行
- 仓库内 shim：`shim/dom.h`（仅 `ns_is_ascii_ws`）、`dom_shim.c`。
- 编译证据（`logs/css_syntax.compile.log`）：
  `34422 bytes, 11512 tokens` / `code 44599 B, data 112 B` / `image 44735 bytes` / `OK -> .../combined.ce`
- 模拟证据（`logs/css_syntax.sim.log`）：`[ce_sim] steps=24573 rc=42`。
- 断言（driver 退出码 42，全部通过）：
  - 91 `color: red` 合法；92 游离 `)` 非法；93 平衡块自包含；94 未平衡块非自包含；
  - 95 `12px` 解析 valid；96 单组件；97 类型 DIMENSION；98 数值 12；99 注释剥离无 `*`；100 scan 停在 `;`。
- 生成 TU 适配点（provenance 逐字不变；映射清单落 `build.sh` 注释）：
  | 上游标识 | 生成 TU 短名 | 原因 |
  | --- | --- | --- |
  | `NS_CSS_COMPONENT_*` | `NCC_*` | 枚举成员全名 23–27 字符，const 名截到 23（缺口 2） |
  | `ns_css_component_values_parse` | `ns_css_values_parse`（21） | 原名 29 字符 > 27（缺口 2） |
  | `ns_css_component_value_valid` | `ns_css_value_valid`（18） | 原名 28 字符（缺口 2） |
  | `ns_css_syntax_is_self_contained` | `ns_css_self_contained`（20） | 原名 31 字符（缺口 2） |
  | `g_ptr_array_new_with_free_func` | `g_ptr_array_new_freefunc`（25） | 原 extras 名 30 字符（缺口 2） |
  | `G_N_ELEMENTS(stack)` | 字面量 `128` | sizeof 表达式不支持（缺口 5） |
  - 解析器结构体指定初始化器 `.input/.length/.valid` 改为先声明后赋值，`offset`、`depth` 显式置 0
    （缺口 6：局部结构体初始器 RHS 不能引用形参，且其余字段不会自动零初始化）。
  - 枚举尾逗号归一化（缺口 3）。
- **剩余缺口**：无阻塞性缺口。非 ASCII 折叠按 ASCII 字节处理（glib-lite UTF-8 极简实现）；
  复杂转义 / 非法转义分支未在本 driver 覆盖。

## 3. download_name — PASS（rc=42）

- 上游 provenance：
  - `download_name.c` sha256 `e0217af9f5d5cbf30b6e076d9f5a2ec8c104c370858ec9f94f794058d5d51466`，109 行
  - `download_name.h` sha256 `a5b457151dc3b9a1f13fc8f655f453c23009a3406504439446c50b41dc92bd9d`，29 行
- 仓库内 shim：无 DOM / 后端 stub；依赖全部走 glib-lite + 共享 extras。
- 编译证据（`logs/download_name.compile.log`）：
  `20441 bytes, 8736 tokens` / `code 31883 B, data 112 B` / `image 32019 bytes` / `OK -> .../combined.ce`
- 模拟证据（`logs/download_name.sim.log`）：`[ce_sim] steps=42539 rc=42`。
- 断言（driver 退出码 42，全部通过）：
  - 91 普通名 `report.pdf` 原样通过；92 路径分隔符 / 保留字符转 `_` 无残留；
  - 93 Windows 设备名 `CON.txt` 前缀 `_` → `_CON.txt`；94 首尾点 / 空格裁剪 → `evil.exe`；
  - 95 前导点隐藏名 `.hidden` 返回 NULL。
- 共享 extras 补件（`common/ns_extras.{h,c}`，我们自己的代码）：
  `g_utf8_make_valid`（桩 = g_strdup）、`g_utf8_get_char`（ASCII 字节）、
  `g_string_append_unichar`（=append_c）、`g_string_erase`、`g_string_prepend_c`、
  `g_autofree` 空宏、`G_UNICODE_FORMAT` 常量；`g_new0`/`G_N_ELEMENTS` 宏。
- cc_std 语义修正（`include/cc_std/cc_glib.c`、`glib.h`）：`g_string_free` 按 GLib 契约
  返回字符串段（原 lite 版返回 void，上游 `return g_string_free(out, FALSE)` 取不到段）。
- **剩余缺口**：无阻塞性缺口。非 ASCII / 组合字符按 ASCII 字节清洗；`g_utf8_make_valid` 未做
  真实 UTF-8 修复，仅透传。

## 4. netutil — FAIL（未编译）

- 上游 `netutil.c` sha256 `854e49126786ee864b3a3f6b974393e9027e0fa1679e012990784a5eb9740a95`，349 行（无独立 .h）。
- **剩余缺口**：
  - 未覆盖 glib API：`g_get_language_names`、`g_file_test`、`g_canonicalize_filename`、
    `g_uri_escape_string`、`g_filename_to_uri`、`g_path_get_dirname`、`g_strconcat`、
    `g_file_read_link`、`g_str_has_prefix`、`g_str_has_suffix`、`g_hash_table_add/contains`、
    `g_hash_table_new_full`、`g_str_equal`、`g_str_hash`、`g_strfreev`、`g_renew`、`g_strsplit`。
  - 平台头 `windows.h`、`mach-o/dyld.h` 与 `net.h` / `config.h` 依赖；CC 方言无平台条件编译。
  - 需先补一整层文件系统 / URI / 路径 glib 镜像，并在 cc 侧放开平台条件编译。

## 5. encoding — FAIL（未编译）

- 上游 provenance：
  - `encoding.c` sha256 `27f9e18a83ba7512bb24489ecd3a32615a62e927f6114f64ae77ef09fa95f4d2`，1580 行
  - `encoding.h` sha256 `c13e3dafe75e6613fe1137f916f072fc382f9cf07df43612fb41f63b3e72b187`，50 行
- **剩余缺口**：
  - 外部 C 库依赖 `<lexbor/encoding/encoding.h>`、`multi.h`、`range.h`、`single.h`（编码查表），
    本仓库禁止引入外部 C 源；需在 CC 方言内自带编码表镜像，工作量与本线范围不符。
  - `g_once_init_enter/leave`、`g_utf8`/`g_unichar_to_utf8` 系列、1580 行多字节 / 单字节编码表；
    全局字符集表同样命中缺口 1（字符串 / 跨全局引用）。

## 6. config — FAIL（未编译）

- 上游 provenance：
  - `config.c` sha256 `f8312d590360800c166edfde7f40e421ff1f51b85d000c53129936ec7a8da1af`，563 行
  - `config.h` sha256 `ab0e601225c6920077ab2dcf3f2ebd9e0277474c17a0f00694d0a22f9f6f6c32`，90 行
- **剩余缺口**：
  - 互斥锁 `g_mutex_lock/unlock`（CC 方言无线程 / 锁对象）；
  - 文件 API `g_file_get_contents`、`g_file_set_contents`、`g_mkdir_with_parents`、
    `g_get_user_config_dir`、`g_build_filename`、`g_chmod`、`g_getenv`、`g_strerror`；
  - `security.h`、`net.h` 内部依赖；`g_set_error` / `g_clear_error` / `g_error_matches` 错误传播链路。

## 7. css_calc — FAIL（未编译）

- 上游 `css_calc.c` sha256 `c6d021b9ad35b83c6c042cd53a47618907b19c02233548800d53a450ef58f08f`，804 行（无独立 .h）。
- **剩余缺口**：
  - 文件级 `calc_units[]` 结构体表、`calc_relative_units[]`、`calc_math_functions[]` 字符串数组
    命中缺口 1（全局花括号初始器字符串 / 跨全局引用）。
  - 未覆盖 glib：`g_ascii_formatd`、`g_ascii_strcasecmp`、`g_new`、
    `g_ptr_array_insert`、`g_ptr_array_remove_index`、`g_ptr_array_set_free_func`、`g_ptr_array_index`。

## 复跑方式

```sh
# 任一 PASS 模块（自动 clone / lift / 编译 / 模拟，断言 rc=42）
sh tests/northstar/css_syntax/build.sh
sh tests/northstar/download_name/build.sh

# 回归基线
sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh   # 期望 rc=91
python3 tests/cc_conformance/run.py                            # 期望 410/410
sh tests/cc_std/run_std_tests.sh
```

## 未决 / 遗留

- media_types 的运行时表初始化方案（缺口 1 放开后的落点）登记为后续语言面议题：cc 全局初始器
  需允许字符串字面量与已注册全局引用，或提供 `init_tables()` 注册钩子。
- css_syntax / download_name 的非 ASCII 路径仅做 ASCII 字节近似，待 glib-lite UTF-8 补齐后复核。
- netutil / encoding / config / css_calc 未生成 harness 脚本；待对应 glib 镜像层与语言面缺口放开后按
  本报告各节清单补建。
