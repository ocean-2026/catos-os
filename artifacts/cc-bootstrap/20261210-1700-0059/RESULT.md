# #57 落库 + 宿主复验（2026-12-10 17:0x，feat/cc-bootstrap2，未占 QEMU）

## source HEAD
```
64b0c72 fix(cc): #57 空 case 体按组共享 body，修复多标签 case 只剩最后一个标签
64b0c727e9bb6b59b38f24f93e2179632105a6f9
?? artifacts/cc-bootstrap/20261210-1700-0059/
```

## 构建/验证命令（宿主层，全部实跑）
```
# 宿主编译器（gcc，CC_HOST 分支）
gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c \
    kernel_v25/extapp/cc.c -Wl,--allow-multiple-definition -o host_57          # 0 errors
# CC2 镜像
./host_57 kernel_v25/extapp/cc.c cc2_57.ce                                    # 208,790 B / 2f5a0ac9…
# 运行时语义（32 位原生产运行器，ce_native32 的 back_to_host 改为回传 eax）
/tmp/ce_rc SW.ce            # 期望 199 -> 实测 199
# 7 例回归
ce_native32 cc2_57.ce /SRC/Cn.C /BIN/Cn.CE --file c7/Cn.c /SRC/Cn.C --root .
```

## 结果
| 项 | 结果 |
|---|---|
| gcc 编译 cc.c | 0 errors |
| switch 运行时语义（`pick(1)+pick(2)+pick(3)+pick(4)+pick(6)+pick(9)`） | **199**（未修版 357，低 8 位 101） |
| 7 例（C1/C1B/C2/C3/C4/C5/C6） | 与落 #57 之前**逐字一致**（6 例 `no ce_main`，C6 `unsupported type…api_t`）⇒ 无回归 |
| CC2 自编译 cc.c | 停在 **line 437 `no such member`**（= #58，未修）；#57 没有把它推得更远，符合预期 |
| 镜像尺寸 | 207,558 B（#56）→ **208,790 B**（#56+#57）/ md5 `2f5a0ac99bfc6dcdeec7921494443f81` |

`check_link_layout.py --strict` + 全量 14 门 + `verify_bootstrap.sh` 真实模式：**未跑**（今日窗口归主线 `artifacts/gate/CLOSE-20261210`），明天窗口执行。

## 纪律
- 只落 #57；#58 未落（按指示排在其后、不与其同构建）。
- 未 push；未起 QEMU。
