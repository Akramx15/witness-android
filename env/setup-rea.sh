#!/usr/bin/env bash
# Rebuild the reverse-engineering environment (REA + Ghidra + JADX + apktool +
# Rizin + Kuna + WABT + Frida) on a fresh Fedora install and register it as an
# MCP server with every detected agent on the box. Idempotent: safe to re-run.
#
#   bash env/setup-rea.sh
#
# Pinned versions across Fedora Linux and Windows are tracked in docs/REA-VERSIONS.md.
set -euo pipefail

REA_VERSION="${REA_VERSION:-6.9.0}"
REA_FORCE="${REA_FORCE:-0}"
JADX_MCP_VERSION="${JADX_MCP_VERSION:-0.7.1}"
JADX_MCP_SHA256="6e5eacf500b64292bfb73c49797c1958f6ee44646e43e868039ae7feb573ff75"
JADX_MCP_URL="https://github.com/1013503897/jadx-headless-mcp/releases/download/v${JADX_MCP_VERSION}/jadx-headless-mcp-${JADX_MCP_VERSION}-all.jar"

PREFIX="${PREFIX:-$HOME/.local}"
SHARE="$PREFIX/share/rea"
CONF_DIR="$HOME/.config/environment.d"
CONF_FILE="$CONF_DIR/rea.conf"

export PATH="$PREFIX/bin:$PATH"
export REA_MCP_INPUT_SCHEMA_PROFILE="${REA_MCP_INPUT_SCHEMA_PROFILE:-compact}"
export GHIDRA_MAXMEM="${GHIDRA_MAXMEM:-8G}"
export GHIDRA_HEADLESS_MAXMEM="${GHIDRA_HEADLESS_MAXMEM:-$GHIDRA_MAXMEM}"
export REA_GHIDRA_STARTUP_TIMEOUT_MS="${REA_GHIDRA_STARTUP_TIMEOUT_MS:-900000}"
export NODE_OPTIONS="${NODE_OPTIONS:---max-old-space-size=8192}"

say() { printf '\n== %s\n' "$*"; }

# 1. Prerequisites REA does not install itself
say "prerequisites"
need=()
command -v node  >/dev/null || need+=(nodejs)
command -v javac >/dev/null || need+=(java-25-openjdk-headless)
command -v adb   >/dev/null || need+=(android-tools)
command -v curl  >/dev/null || need+=(curl)
command -v unzip >/dev/null || need+=(unzip)
if [ ${#need[@]} -gt 0 ]; then
  echo "installing: ${need[*]}"
  sudo dnf install -y "${need[@]}"
fi
node -v

# Enforce REA's supported Node.js floor (22.x >=22.23.4, 24.x >=24.22.1, >=26.12.1)
node -e '
const [maj, min, pat] = process.versions.node.split(".").map(Number);
const ok =
  (maj === 22 && (min > 23 || (min === 23 && pat >= 4))) ||
  (maj === 24 && (min > 22 || (min === 22 && pat >= 1))) ||
  (maj === 26 && (min > 12 || (min === 12 && pat >= 1))) ||
  maj > 26;
if (!ok) {
  console.error("ERROR: REA " + process.env.REA_VERSION + " requires Node >=22.23.4, >=24.22.1, or >=26.12.1; found " + process.versions.node);
  process.exit(1);
}
'

# 2. REA itself (idempotent version check)
say "rea-agents $REA_VERSION"
cur_rea_ver=""
if [ -x "$PREFIX/bin/rea" ]; then
  cur_rea_ver=$("$PREFIX/bin/rea" --version 2>/dev/null | tr -d '[:space:]' || true)
fi
if [ "$REA_FORCE" = "1" ] || [ "$cur_rea_ver" != "$REA_VERSION" ]; then
  npm install --global --prefix "$PREFIX" "rea-agents@$REA_VERSION"
else
  echo "rea-agents@$REA_VERSION already installed at $PREFIX/bin/rea"
fi
"$PREFIX/bin/rea" --version

# 3. Frida CLI tools (REA ships Node frida optionalDependency; CLI is via pipx/pip)
say "frida-tools"
if [ "$REA_FORCE" = "1" ] || ! command -v frida >/dev/null 2>&1; then
  if command -v pipx >/dev/null; then
    pipx install frida-tools --force >/dev/null
  else
    python3 -m pip install --user --upgrade frida-tools >/dev/null
  fi
fi
command -v frida >/dev/null 2>&1 && frida --version || echo "WARN: frida CLI not on PATH"

# 4. Ensure pinned JADX headless MCP JAR is present and SHA-256 verified
say "jadx-headless-mcp $JADX_MCP_VERSION"
mkdir -p "$SHARE/android" "$SHARE/ghidra" "$SHARE/kuna" "$SHARE/rizin" "$SHARE/wabt"
JADX_JAR="$SHARE/android/jadx-headless-mcp-${JADX_MCP_VERSION}-all.jar"
if [ ! -f "$JADX_JAR" ]; then
  echo "downloading $JADX_MCP_URL"
  curl -fsSL -o "$JADX_JAR" "$JADX_MCP_URL"
fi
if command -v sha256sum >/dev/null 2>&1; then
  echo "$JADX_MCP_SHA256  $JADX_JAR" | sha256sum -c -
fi

# 5. Persist environment configuration BEFORE running `rea setup` so detected
#    paths, memory limits, and compact schema profile are propagated to MCP configs.
say "environment ($CONF_FILE)"
emit() {
  local p
  p=$(compgen -G "$2" 2>/dev/null | head -1) || true
  if [ -n "${p:-}" ]; then echo "$1=$p"; fi
  return 0
}
mkdir -p "$CONF_DIR"
{
  emit GHIDRA_INSTALL_DIR    "$SHARE/ghidra/ghidra_*_PUBLIC"
  echo "GHIDRA_MAXMEM=$GHIDRA_MAXMEM"
  echo "GHIDRA_HEADLESS_MAXMEM=$GHIDRA_HEADLESS_MAXMEM"
  echo "REA_GHIDRA_STARTUP_TIMEOUT_MS=$REA_GHIDRA_STARTUP_TIMEOUT_MS"
  echo "NODE_OPTIONS=$NODE_OPTIONS"
  echo "REA_MCP_INPUT_SCHEMA_PROFILE=$REA_MCP_INPUT_SCHEMA_PROFILE"
  if command -v javac >/dev/null; then
    echo "JAVA_HOME=$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")"
  fi
  emit REA_JADX_MCP_JAR       "$SHARE/android/jadx-headless-mcp-*-all.jar"
  emit REA_KUNA_COMMAND       "$SHARE/kuna/kuna-*/kuna"
  emit REA_RIZIN_COMMAND      "$SHARE/rizin/bin/rizin"
  emit REA_WABT_BIN_DIRECTORY "$SHARE/wabt/wabt-*/bin"
  if [ -x "$PREFIX/bin/apktool" ]; then
    echo "REA_APKTOOL_COMMAND=$PREFIX/bin/apktool"
  elif command -v apktool >/dev/null 2>&1; then
    echo "REA_APKTOOL_COMMAND=$(command -v apktool)"
  fi
  echo "REA_ADB_PATH=$(command -v adb)"
  echo "REA_GDB_COMMAND=$(command -v gdb || echo /usr/bin/gdb)"
  echo "REA_OBJDUMP_COMMAND=$(command -v objdump || echo /usr/bin/objdump)"
} > "$CONF_FILE"
cat "$CONF_FILE"

set -a
# shellcheck disable=SC1090
. "$CONF_FILE"
set +a

if [ -z "${GHIDRA_INSTALL_DIR:-}" ]; then
  echo "NOTE: Ghidra not found under $SHARE/ghidra/ghidra_*_PUBLIC."
  echo "      Install Ghidra 12.2 PUBLIC there (see docs/REA-VERSIONS.md) before native ELF analysis."
fi

for rc in "$HOME/.bashrc" "$HOME/.zshrc"; do
  [ -f "$rc" ] || continue
  python3 - "$rc" "$CONF_FILE" <<'PY'
import pathlib, re, sys
rc_path = pathlib.Path(sys.argv[1])
conf_path = sys.argv[2]
text = rc_path.read_text(encoding="utf-8")
block = (
    "# >>> REA (Reverse Engineer Anything) >>>\n"
    'export PATH="$HOME/.local/bin:$PATH"\n'
    f'if [ -f "{conf_path}" ]; then set -a; . "{conf_path}"; set +a; fi\n'
    "# <<< REA (Reverse Engineer Anything) <<<"
)
pattern = re.compile(r"# >>> REA \(Reverse Engineer Anything\) >>>.*?# <<< REA \(Reverse Engineer Anything\) <<<", re.S)
if pattern.search(text):
    new_text = pattern.sub(block, text, count=1)
else:
    sep = "\n" if text.endswith("\n") or not text else "\n\n"
    new_text = text + sep + block + "\n"
if new_text != text:
    rc_path.write_text(new_text, encoding="utf-8")
PY
done

# 6. Register REA MCP server and skill with all detected agents
say "rea setup"
"$PREFIX/bin/rea" setup --all-detected --yes --json

# 7. Final deterministic health verification
say "rea doctor --json"
doctor_json=$("$PREFIX/bin/rea" doctor --json || true)
printf '%s\n' "$doctor_json"
printf '%s\n' "$doctor_json" | node -e '
const fs = require("fs");
const raw = fs.readFileSync(0, "utf8").trim();
if (!raw) { console.error("ERROR: empty output from rea doctor --json"); process.exit(1); }
const d = JSON.parse(raw);
console.log("Summary: healthy=" + d.healthy + " environment_healthy=" + d.environment_healthy);
for (const r of (d.registrations || [])) {
  console.log("  client " + r.client + ": state=" + r.state + " (" + r.config_path + ")");
}
if (!d.environment_healthy) {
  console.warn("WARN: environment_healthy=false; review checks above (e.g. missing Ghidra or optional providers).");
}
'

say "done - restart your agent client (Antigravity / Claude Code / Codex / Gemini CLI), then run: rea doctor --json"
