# v2.89 bootlogin 门禁证据（第 21 门）

- 时间：2026-12-19 12:00 (CST)
- 载荷：kernel_v25/catos.iso（build.sh iso，v2.89 视觉精修）
- 命令：python3 tests/boot_login_gate.py（经 qemu_window.sh 闸门 v289）

## 结果

BOOT-LOGIN bootanim-run     PASS | frames=84 pct=0..100 a=1..255 busy_last=0 mono=1/1 | GUI:bootanim done frames=84 pct=100 a=255 busy=0 reduced=0
BOOT-LOGIN bootanim-reduced PASS | GUI:bootanim reduced=1 f=0 ms=0 pct=100 a=255 busy=0 | GUI:bootanim done frames=1 pct=100 a=255 busy=0 reduced=1
BOOT-LOGIN login-run        PASS | all 6 cases PASS
BOOT-LOGIN login-reduced    PASS | GUI:login probe PASS reduced=1 | GUI:login-case wrong-pw PASS status=0 tries=1 err=1 cleared=1 shake=0 reduced=1
BOOT-LOGIN e2e-bare-gui     PASS | boot=1/1 ready=GUI:login ready user=root users=2 pwset=0 reduced=0 ok=GUI:login ok user=root typed=0 pwset=0 desk=1
BOOT-LOGIN e2e-esc-console  PASS | prompt=1
BOOT-LOGIN probe-passthrough PASS | leaked=0 anim=1
BOOT-LOGIN SUMMARY: 7/7 PASS

## 串口日志
见同目录 serial.log（artifacts/boot-login/serial.log 副本）
