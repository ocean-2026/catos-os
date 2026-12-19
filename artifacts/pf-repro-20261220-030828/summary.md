# PF repro summary — terminal

- ISO: `/home/user/Doubao/chats/38453665424926722/CatOs/kernel_v25/catos.iso` sha256 `a952d01c3309dcfe`
- 参数: trajectory=hscan step=20 interval=0.2s cycles=6 jitter=0 clicks=0 duration=25.0s min_frames=120 vga=vmware
- **触发率: 1/3 = 33.3%**（invalid 0 次未计入）

| run | verdict | frames | eip | esp | pde | eip_class |
|---|---|---|---|---|---|---|
| 1 | no-crash | 4651 | None | None | None | - |
| 2 | no-crash | 4681 | None | None | None | - |
| 3 | CRASH | 2521 | 0x2612210c | 0x011f8d94 | 152 | other-pde152 |
