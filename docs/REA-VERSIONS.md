# REA Stack — Verified Cross-Platform Version Audit

This project uses **REA (`rea-agents` `6.9.0`, 196 CLI commands / 255 MCP tools / 6 prompts)** across two primary desktop hosts (**Windows x64** and **Fedora 44 Linux x86_64**) plus an optional **Android phone container bridge (`rea-phone` / `rea-hub`)**. Pinning exact versions here prevents silent engine drift, SHA-256 lock failures, and Node/JVM compatibility issues across machines.

---

## 1. Fedora Linux (Fedora 44 x86_64)

Verified on Fedora 44 (`~/.local`, setup script: [env/setup-rea.sh](../env/setup-rea.sh), MCP template: [env/mcp_config.linux.template.json](../env/mcp_config.linux.template.json)):

| Component | Version | Path | SHA-256 / Notes |
|---|---|---|---|
| `rea-agents` | `6.9.0` | `~/.local/lib/node_modules/rea-agents` (`~/.local/bin/rea`) | 196 CLI / 255 MCP / SDK `2.3.1` / skill v`62` |
| Node.js | `22.23.4` | `/usr/bin/node` (Fedora package) | Satisfies `^22.23.4`; `sqlite` tools need Node `>=24.15` or `26+` |
| Ghidra | `12.2 PUBLIC` | `~/.local/share/rea/ghidra/ghidra_12.2_PUBLIC` | Zip `2c2cd776db3c1f6a097ba418922378ac3649cadd5e844a6f5f088ae628a7be67` |
| JDK (for Ghidra/JADX) | OpenJDK `25.0.4.1` | `/usr/lib/jvm/java-25-openjdk` | Full JDK (with `javac`) |
| JADX headless MCP | `0.7.1` | `~/.local/share/rea/android/jadx-headless-mcp-0.7.1-all.jar` | `6e5eacf500b64292bfb73c49797c1958f6ee44646e43e868039ae7feb573ff75` |
| Apktool | `3.0.3` | `~/.local/share/rea/android/apktool_3.0.3.jar` + `~/.local/bin/apktool` | `dbf930b076c6b9be08d57c449cacefc3bdd6b71ebd59b3066fc0e1f5b14f9423` |
| Rizin | `0.9.1` (static x86_64) | `~/.local/share/rea/rizin/bin/rizin` (`~/.local/bin/rizin`) | `9102249a9f0b6319c5334a2e5cf8d9cc3f2035e1d3def027c41f6a90f647e8cf` |
| Kuna | `1.998` | `~/.local/share/rea/kuna/kuna-v1.998-linux-x86_64/kuna` | `99b29bc66adda12073e18eaceebf0f51d61a104eafec750726e6af682f878639` (REA verified `1.990`) |
| WABT | `1.0.42` | `~/.local/share/rea/wabt/wabt-1.0.42/bin` | Upstream `.sha256` verified (`wasm2wat`, `wasm-validate`, `wasm-objdump`) |
| Frida (Node / CLI) | `17.23.2` (Node) / CLI via `pipx` | `rea-agents` optionalDep + `~/.local/share/pipx/venvs/frida-tools` | `frida-tools` installed via `pipx` |

---

## 2. Windows 10/11 (x64)

Verified on Windows x64 (`C:\tools`, setup script: [env/setup-rea-windows.ps1](../env/setup-rea-windows.ps1), MCP template: [env/mcp_config.windows.template.json](../env/mcp_config.windows.template.json)):

| Component | Version | Path | SHA-256 / Notes |
|---|---|---|---|
| `rea-agents` | `6.9.0` | `C:\tools\rea-mcp\node_modules\rea-agents` | Same catalog (`255` MCP / `196` CLI) |
| Node.js (REA runtime) | `24.22.3` (portable) | `C:\tools\node-v24.22.3-win-x64\node.exe` | **Required**: system `C:\Program Files\nodejs\node.exe` is `24.19.0`, below `6.9.0`'s `>=24.22.1` floor |
| Ghidra | `12.1.4 PUBLIC` | `C:\tools\ghidra_12.1.4_PUBLIC` | Build date `2026-09-21`; REA's baseline verified Ghidra build |
| JDK (for Ghidra/JADX) | Temurin OpenJDK `21.0.10+7-LTS` | `C:\Program Files\Eclipse Adoptium\jdk-21.0.10.7-hotspot` | Full 64-bit JDK 21 |
| JADX headless MCP | `0.7.1` | `C:\tools\rea-engines\jadx-headless-mcp-0.7.1-all.jar` | `6e5eacf500b64292bfb73c49797c1958f6ee44646e43e868039ae7feb573ff75` |
| Apktool | `2.12.1` | `C:\tools\rea-engines\apktool.jar` + `C:\tools\rea-engines\apktool.bat` | `66cf4524a4a45a7f56567d08b2c9b6ec237bcdd78cee69fd4a59c8a0243aeafa` |
| Android Platform-Tools | ADB `1.0.41` (`37.0.1-15733141`) | `%LOCALAPPDATA%\Android\Sdk\platform-tools\adb.exe` | Device pull/push, logcat, screencap |
| Frida (Node / Python) | Node `17.23.2` / Python `17.7.3` (`frida-tools 14.6.0`) | `rea-agents\node_modules\frida` + Python `pip` | Note: `npm` may block `allowScripts`; run `node scripts/install.js` inside `frida` if missing |

---

## 3. Optional Multi-Target Bridges (Windows Host ↔ WSL ↔ S23 Ultra)

| Component | Version / Stack | Path | Role |
|---|---|---|---|
| `rea-hub` | `1.0.0` | `C:\tools\rea-hub\index.mjs` + `targets.json` | Single stdio MCP router exposing `core` (15 tools in `targets.json`, code default 19) or `all` across `win`, `linux`, `phone`. Delete `schemas.json` after upgrading `rea-agents` so cached `207` tools refresh to `255`. |
| `linux` target (WSL) | Ubuntu 24.04 x86_64, `rea-agents 6.9.0`, Node `24.22.3`, Ghidra `12.1.4`, JADX `1.5.1` + JAR `0.7.1`, apktool `2.7.0`, ADB `37`, JDK `21` | `wsl.exe -d Ubuntu-24.04 -u root bash /root/rea-mcp-run.sh` | Runs ELF64 Ghidra analysis when working from Windows |
| `phone` target (`rea-phone`) | Droidspaces Ubuntu 24.04 arm64 (`rea24`), `rea-agents 6.9.0`, Node `24.22.3`, Ghidra `12.1.4`, JADX `0.7.1`, ADB `34`, JDK `21` | `C:\tools\rea-phone\rea-phone.ps1` → SSH `2222` → `/usr/local/bin/rea-phone-mcp.sh` | On-device APK/DEX, ADB (`127.0.0.1:5555`), Frida, fast single-function ELF queries |
| Android host SSH (`VD-Dropbear`) | `v1.08` (KernelSU module) | Port `2223` + `/data/adb/service.d/99-rea-adb.sh` | Root Android shell for `/data/misc/adb/adb_keys`, `adbd` TCP `5555`, container lifecycle |

---

## 4. Critical Cross-Platform Constraints & Notes

1. **Windows Ghidra P0 accepts native PE, DOS MZ, and raw 6502 only:**
   - Verified in `rea-agents@6.9.0` (`GhidraProvider.js`): opening an Android ELF `.so` (such as `libwitness_android64F.so`) through Windows Ghidra fails with `target_format_unsupported` (and Windows P0 does not admit database mutations).
   - Use **Fedora Linux**, **WSL (`target="linux"`)**, or the **Droidspaces arm64 container (`target="phone"`)** for Ghidra ELF decompilation. Windows REA natively handles **JADX (`classes.dex`), Apktool, ADB, offline ELF layout (`inspect_binary_layout`), Frida, and Windows PE analysis**.
2. **Node.js minimum floor (`rea-agents 6.9.0`):**
   - Requires Node `22.x >= 22.23.4`, `24.x >= 24.22.1`, or `>= 26.12.1`.
   - On Windows, if system Node is older (e.g., `24.19.0`), point Antigravity `mcp_config.json` and `rea-hub/targets.json` directly to `C:\tools\node-v24.22.3-win-x64\node.exe`.
   - On Fedora with Node `22.23.4`, `inspect_sqlite_database` stays unavailable because `DatabaseSync.limits` requires Node `24.x >= 24.15` or `26+`.
3. **JADX-MCP `0.7.1` is SHA-256 locked:**
   - `rea@6.9.0` validates `jadx-headless-mcp-0.7.1-all.jar` against `6e5eacf500b64292bfb73c49797c1958f6ee44646e43e868039ae7feb573ff75`. Do not swap in `0.8.0` or another build independently.
4. **Required runtime environment tuning:**
   - `REA_MCP_INPUT_SCHEMA_PROFILE=compact` (reduces MCP input schema token footprint dramatically)
   - `GHIDRA_MAXMEM=8G` / `GHIDRA_HEADLESS_MAXMEM=8G` (on desktop hosts; use `2G`–`3G` inside the 4 GiB-capped phone container)
   - `REA_GHIDRA_STARTUP_TIMEOUT_MS=900000` (prevents timeout on large C++ binaries like `libwitness_android64F.so`)
   - `NODE_OPTIONS=--max-old-space-size=8192` (with `--max-old-space-size=8192` in MCP `args`)
5. **Intentionally not installed by default:**
   - Commercial / specialized tools (`hopper`, `ida-registration`, `tshark`, `binwalk`, `unblob`, `sigrok-cli`, `mitmdump`, `wakaru`, `pwntools`/`unicorn`) are omitted until explicitly needed.
6. **Health check:**
   - Run `rea doctor --json` (using the configured Node binary and environment) and confirm `environment_healthy: true`, `ghidra`, `jadx`, and target client registrations (`~/.gemini/config/mcp_config.json`). Always restart the agent client after updating MCP configuration.
