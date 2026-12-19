# v2.91.1 C 项：ES1370 / AC97 真声卡 + QEMU `-audiodev wav` 捕获证据（2026-12-20）

命令：`python3 tests/audio_matrix.py --device es1370 --quick --out artifacts/audio-v291/es1370`（ac97 同，ISO=kernel_v25/catos.iso 载荷 069095b1…）
结果（audio_fft 实测捕获 WAV 的基频/幅度/串扰）：
- ES1370：**8/8 PASS**（440Hz/1k 各 1ch/2ch、8000/22050/48000 采样率，误差 ≤0.05%，左右声道串扰用例 PASS）→ `artifacts/audio-v291/es1370/matrix.json` + 8 个 wav
- AC97：**8/8 PASS**（同上 8 用例）→ `artifacts/audio-v291/ac97/matrix.json` + 8 个 wav
- 说明：QEMU 6.2 只提供 `ES1370` 与 `AC97` 两种 Creative/Intel 声卡模型，**无 ES1371 设备模型**；本环境也只有 QEMU（无 VMware），VMware 路径的 ES1371/AC97 只能以同驱动栈（AC97 codec 由 es1371.c 共用）间接覆盖，真机待用户侧验证。
