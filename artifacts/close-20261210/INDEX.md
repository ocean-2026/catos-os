# 2026-12-10 收束截图与证据索引

本目录只放本轮收束要引用的关键帧副本，原始证据留在各自取证目录。

## 1. 关闭钮失效（T-16）

- `closebtn-before.png`：filemgr 窗口，右上三色圆点（红=关）在标题栏最右，窗口仍开着。
- `closebtn-after.png`：同一位置真实鼠标点击后，窗口消失、桌面干净。
- 串口：`artifacts/closebtn-20261210/serial-files.log` → `FM:close idx=0`；
  `serial-browser.log` → `BROWSER:close idx=0`。
- 探针：`tests/closebtn_probe.py`（按红点像素定位，不依赖几何假设）。

## 2. 跨窗穿透 + 聚焦错乱（T-17 / T-18）

- `stackclick.png`：先开图片窗（z=1）再开设置窗（z=4），在相交区真实注入点击后，设置窗为活跃态。
- 串口：`artifacts/stackclick-20261210/serial.log` →
  `STK:before st z=4 im z=1` / `STK:hit=41 hit_is_settings=1 active_kind=6 (im=5 st=6) active_root=st=1 result=1`。
- 探针：`gui stackclick`（内核内建，`chrome.c`）+ `tests/stackclick_probe.py`。

## 3. 图片「不支持此文件类型」（T-19）

- 原图在应用线分支：`catos-apps/artifacts/apps-overnight/20261210/` 的
  `img-bmp24.png`、`img-bmp32.png`、`img-png8.png`，反例 `img-gif.png`（应报"格式不支持"）。
- 真根因是 `/samples` 从未生成，不是位深/压缩。

## 4. 门禁

- `artifacts/gate/CLOSE-20261210/`（载荷 = `bada984` 构建出的 `kernel.pe`，`sha.txt` 为首行基准）。

## 5. 历史对照（勿混用）

- `artifacts/gate/TZ-20261210/`：早间 T-01 时区修复那版载荷（`ab92b73f`），不是本轮。
