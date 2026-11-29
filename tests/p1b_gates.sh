#!/bin/bash
# P1b 五门禁汇总跑批（一次性，留日志到 artifacts/gui-p1b/）。
set -u
cd /home/user/Doubao/chats/38453665424926722/CatOs
export PATH=/home/user/bin:$PATH
ART=artifacts/gui-p1b
mkdir -p "$ART"

echo "=== 1/5 link_layout strict ==="
( cd kernel_v25 && python3 tools/check_link_layout.py build/kernel.pe --strict ) > "$ART/gate-link.log" 2>&1
echo "LINK_RC=$?" | tee -a "$ART/gate-link.log"

echo "=== 2/5 e3_regress ==="
python3 tests/e3_regress.py kernel_v25/catos.iso > "$ART/gate-e3.log" 2>&1
echo "E3_RC=$?" | tee -a "$ART/gate-e3.log"

echo "=== 3/5 vprobe_regress ==="
python3 tests/vprobe_regress.py kernel_v25/catos.iso > "$ART/gate-vprobe.log" 2>&1
echo "VPROBE_RC=$?" | tee -a "$ART/gate-vprobe.log"

echo "=== 4/5 gui_pixel_regress ==="
python3 tests/gui_pixel_regress.py kernel_v25/catos.iso > "$ART/gate-pixel.log" 2>&1
echo "PIXEL_RC=$?" | tee -a "$ART/gate-pixel.log"

echo "=== 5/5 gui_drag_probe ==="
python3 tests/gui_drag_probe.py > "$ART/gate-drag.log" 2>&1
echo "DRAG_RC=$?" | tee -a "$ART/gate-drag.log"

echo "=== loose extra acceptance ==="
python3 tests/gui_loose_probe.py > "$ART/gate-loose.log" 2>&1
echo "LOOSE_RC=$?" | tee -a "$ART/gate-loose.log"
