# PF repro summary — terminal

- ISO: `/home/user/Doubao/chats/38453665424926722/CatOs/kernel_v25/catos.iso` sha256 `49125c171ae55bce`
- 参数: trajectory=hscan step=20 interval=0.2s cycles=6 jitter=0 clicks=0 duration=25.0s min_frames=120 vga=vmware
- **触发率: 1/4 = 25.0%**（invalid 0 次未计入）

| run | verdict | frames | eip | esp | pde | eip_class |
|---|---|---|---|---|---|---|
| 1 | no-crash | 4711 | None | None | None | - |
| 2 | no-crash | 4741 | None | None | None | - |
| 3 | no-crash | 4741 | None | None | None | - |
| 4 | CRASH | 1471 | 0x2612120c | 0x011fed34 | 152 | other-pde152 |
