# v2.96 agent bridge probe report

- ISO: `/home/user/wt/integ/kernel_v25/catos.iso`
- time: 2026-12-26 11:26:55
- result: **46/46 PASS**

| # | check | result | detail |
|---|---|---|---|
| 1 | shell prompt | PASS |  |
| 2 | desktop up | PASS | IB:desktop-up=True |
| 3 | ping | PASS | {'id': 1, 'result': {'pong': 1, 'version': '2.96.0', 'enabled': 1}} |
| 4 | version >= 2.96.0 | PASS | 2.96.0 |
| 5 | bridge.status enabled=1 | PASS | {'id': 2, 'result': {'enabled': 1, 'version': '2.96.0', 'audit_count': 1}} |
| 6 | window.list has settings | PASS | {"screen": {"w": 1280, "h": 1024}, "focused": 1, "count": 1, "windows": [{"id": 1, "kind": "settings", "title": "\u8bbe\u7f6e", "x": 240, "y": 16, "w": 800, "h": 600, "z": 1, "visible": 1, "focused": 1}]} |
| 7 | screen size sane | PASS | 1280x1024 |
| 8 | screen.capture region | PASS | 800x600 rle=58768B 0.27s colors=763 |
| 9 | capture cursor info | PASS | {"x": 0, "y": 0, "shape": 0, "name": "arrow"} |
| 10 | screen.capture full | PASS | 1280x1024 rle=75720B 0.39s |
| 11 | input.mouse drag accepted | PASS | {'id': 6, 'result': {'ok': True, 'action': 'drag', 'x': 300, 'y': 28}} |
| 12 | drag moved settings window | PASS | dx=100 dy=50 rect={'id': 1, 'kind': 'settings', 'title': '设置', 'x': 340, 'y': 66, 'w': 800, 'h': 600, 'z': 1, 'visible': 1, 'focused': 1} |
| 13 | capture after drag | PASS | 800x600 |
| 14 | app.launch notepad | PASS | {'id': 10, 'result': {'ok': True, 'name': 'notepad'}} |
| 15 | notepad opened + focused | PASS | focused=2 nwin={'id': 2, 'kind': 'notepad', 'title': '记事本', 'x': 140, 'y': 64, 'w': 520, 'h': 328, 'z': 3, 'visible': 1, 'focused': 1} count=2 |
| 16 | input.key type accepted | PASS | {'id': 20, 'result': {'ok': True, 'action': 'type', 'n': 11}} |
| 17 | typing changed notepad pixels | PASS | diff=262 |
| 18 | input.key hotkey accepted | PASS | {'id': 22, 'result': {'ok': True, 'action': 'hotkey', 'mods': 'ctrl', 'key': 'a'}} |
| 19 | ctrl+a changed notepad pixels (selection) | PASS | diff=582 |
| 20 | input.key press enter | PASS | {'id': 24, 'result': {'ok': True, 'action': 'press', 'key': 'enter'}} |
| 21 | enter+type line2 changed pixels | PASS | diff=607 |
| 22 | input.mouse click accepted | PASS | {'id': 30, 'result': {'ok': True, 'action': 'click', 'x': 348, 'y': 516}} |
| 23 | click focused settings (hit-test + z-order) | PASS | focused=1 settings=1 click=(348,516) |
| 24 | click focused notepad again | PASS | focused=2 notepad=2 click=(180,368) |
| 25 | input.mouse scroll accepted | PASS | {'id': 36, 'result': {'ok': True, 'action': 'scroll', 'x': 400, 'y': 228}} |
| 26 | unknown method -> -32601 | PASS | {'id': 40, 'error': {'code': -32601, 'message': 'method not found'}} |
| 27 | bad mouse action -> -32602 | PASS | {'id': 41, 'error': {'code': -32602, 'message': 'unknown mouse action'}} |
| 28 | unknown app -> error | PASS | {'id': 42, 'error': {'code': -32602, 'message': 'unknown app name'}} |
| 29 | coords clamped to screen | PASS | {'ok': True, 'action': 'move', 'x': 1279, 'y': 0} |
| 30 | unknown key -> -32602 | PASS | {'id': 44, 'error': {'code': -32602, 'message': 'unknown key'}} |
| 31 | malformed JSON -> -32600 | PASS | {'id': 0, 'error': {'code': -32600, 'message': 'missing method'}} |
| 32 | bridge.disable | PASS | {'id': 50, 'result': {'enabled': 0}} |
| 33 | disabled -> -32001 | PASS | {'id': 51, 'error': {'code': -32001, 'message': 'bridge disabled (estop or bridge.disable)'}} |
| 34 | ping still served while disabled | PASS | {'id': 52, 'result': {'pong': 1, 'version': '2.96.0', 'enabled': 0}} |
| 35 | bridge.enable | PASS | {'id': 53, 'result': {'enabled': 1}} |
| 36 | re-enabled move ok | PASS | {'id': 54, 'result': {'ok': True, 'action': 'move', 'x': 30, 'y': 30}} |
| 37 | estop hotkey Ctrl+Alt+X | PASS | serial=True status={'id': 62, 'result': {'enabled': 0, 'version': '2.96.0', 'audit_count': 44}} |
| 38 | estop blocks input.key -> -32001 | PASS | {'id': 63, 'error': {'code': -32001, 'message': 'bridge disabled (estop or bridge.disable)'}} |
| 39 | bridge.enable after estop | PASS | {'id': 64, 'result': {'enabled': 1}} |
| 40 | audit ring has synth-tagged entries | PASS | n=16 [{'seq': 42, 'method': 'input.key', 'ok': 1, 'synth': 1}, {'seq': 43, 'method': 'bridge.estop', 'ok': 1, 'synth': 0}, {'seq': 44, 'method': 'wait', 'ok': 0, 'synth': 0}, {'seq': 45, 'method': 'bridge.status', 'ok': 1, 'synth': 0}, {'se |
| 41 | wait 500ms | PASS | 0.53s |
| 42 | full screen changed after actions | PASS | diff=443389 |
| 43 | serial SYNTH:mouse markers | PASS | n=20 |
| 44 | serial SYNTH:key markers | PASS | n=18 |
| 45 | no crash/fault markers | PASS | [] |
| 46 | all @@RPC lines parsed as JSON | PASS | [] |
