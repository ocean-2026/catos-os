# A7.3 已闭环（commit d41fd40，文档 205aa65，均已 push main）

## 状态：完成，门禁全绿
- 探针 `gui scaled`：`tl=1 tr=1 bl=1 br=1 inv=1 frame_us=5582 result=1`（≤8ms）。
- PPM 实机四角（块 640×480 @0,0）：TL (255,0,0) 红、TR (0,255,0) 绿、BL (0,0,255) 蓝、BR (255,255,0) 黄 = 源四角。
- 门禁：strict RC=0、E3 2/2、像素 6/6 PASS、vprobe 10/10、drag 2/2。

## 本轮定位到的两个真实根因（旧 WIP 快照已被正式提交取代）
1. **调用点参数顺序错位**：`gui_blit24_scaled` 签名为 `(dx,dy,dw,dh,src,sw,sh,mode)`，两处 body 调用误把源指针放首参，导致 `dw=0` 守卫早退、循环零像素。已改为坐标在前、源在后。
2. **探针后端未激活**：文本 shell 上下文 gfx24 `active=0`，lfb 影子读回全 0；探针须先 `con_request_mode(CON_MODE_VBE24,0)`。实机像素以 QEMU screendump PPM 为准，不用内核 getpx 做唯一证据。

## 性能
- 首版逐像素 `gfx24_putpx`/put3 每像素调用 + 通道分支，307200 像素 ≈ 22ms 超 8ms。
- 修复：packed4（SVGA stride4）走 lfb/pitch/stride 一次取出的 u32 直写快速路径；stride3 回退 `clip_putpx`。复测 5582µs。

## 红线遵守
CE ABI 未改；fit 为内部字段；未回退 a7fea69/955b385/264d441/c903a7f/64b26ba；artifacts/ISO/bin 未入库；临时调试计数/回环打印已清。
