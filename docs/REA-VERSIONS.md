# REA stack — versions installed on 2026-11-14

Installed by Antigravity (Gemini 4 Hydrogen) on Fedora 44, `/home/akram`. Kept here
because `rea setup` on a new machine pulls whatever is current, and these are the
versions this project's `.so` analysis was verified against.

| component | version | path |
|---|---|---|
| `rea-agents` | 6.9.0 | `~/.local/lib/node_modules/rea-agents`, bin at `~/.local/bin/rea` |
| Ghidra | 12.2 PUBLIC | `~/.local/share/rea/ghidra/ghidra_12.2_PUBLIC` |
| JDK (for Ghidra) | OpenJDK 25.0.4.1 | `/usr/lib/jvm/java-25-openjdk` |
| JADX headless MCP | 0.7.1 | `~/.local/share/rea/android/jadx-headless-mcp-0.7.1-all.jar` |
| apktool | 3.0.3 | `~/.local/share/rea/android/apktool_3.0.3.jar` + wrapper `~/.local/bin/apktool` |
| Rizin | 0.9.1 (static x86_64) | `~/.local/share/rea/rizin/bin/rizin` |
| Kuna | 1.998 | `~/.local/share/rea/kuna/kuna-v1.998-linux-x86_64/kuna` |
| WABT | 1.0.42 | `~/.local/share/rea/wabt/wabt-1.0.42/bin` |
| Frida tools | 17.23.2 | pipx venv `~/.local/share/pipx/venvs/frida-tools` |
| Node | 22.23.4 | Fedora package |

Notes worth keeping:

- **JADX-MCP is version-locked**: rea@6.9.0 checks that jar's SHA-256 and refuses any other build. Do not "upgrade" it alone.
- `sqlite` capabilities are off on Node 22 (`inspect_sqlite_database` needs Node ≥ 24.15 or 26).
- Not installed on purpose: Hopper, IDA (`ida-registration`), `tshark`, `binwalk`, `unblob`, `mitmdump`, `pwntools/unicorn`. Add them only when a task needs them.
- MCP registration it wrote: `~/.gemini/config/mcp_config.json` → server `rea` → `/usr/bin/node /home/akram/.local/bin/rea mcp`. Restart the agent after changing it.
- `rea doctor --json` is the single health check; `environment_healthy: true` means the whole chain resolved.
