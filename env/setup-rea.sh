#!/usr/bin/env bash
# Rebuild the reverse-engineering environment (REA + Ghidra + JADX + apktool +
# Rizin + Kuna + WABT + Frida) on a fresh Fedora install and register it as an
# MCP server with every agent on the box. Idempotent: safe to re-run.
#
#   bash env/setup-rea.sh
#
# This is what Antigravity built by hand on 2026-11-14; the exact versions it
# pinned are in docs/REA-VERSIONS.md.
set -euo pipefail

REA_VERSION="${REA_VERSION:-6.9.0}"
PREFIX="$HOME/.local"
SHARE="$PREFIX/share/rea"

say() { printf '\n== %s\n' "$*"; }

# 1. prerequisites REA does not install itself
say "prerequisites"
need=()
command -v node  >/dev/null || need+=(nodejs)
command -v javac >/dev/null || need+=(java-25-openjdk-headless)
command -v adb   >/dev/null || need+=(android-tools)
if [ ${#need[@]} -gt 0 ]; then
  echo "installing: ${need[*]}"
  sudo dnf install -y "${need[@]}"
fi
node -v

# 2. REA itself
say "rea-agents $REA_VERSION"
npm install --global --prefix "$PREFIX" "rea-agents@$REA_VERSION"
"$PREFIX/bin/rea" --version

# 3. frida: REA drives it but does not ship it
say "frida-tools"
if command -v pipx >/dev/null; then pipx install frida-tools --force >/dev/null
else python3 -m pip install --user --upgrade frida-tools >/dev/null; fi
"$PREFIX/bin/frida" --version

# 4. let REA install its providers (Ghidra, JADX-MCP, apktool, Rizin, Kuna, WABT)
say "rea setup"
mkdir -p "$SHARE"
"$PREFIX/bin/rea" doctor --json || true
"$PREFIX/bin/rea" setup --all-detected --yes --json

# 5. persist the paths the providers need. REA resolves its own tooling, but
#    Ghidra's headless analyser and JAVA_HOME have to come from the environment.
say "environment"
emit() { local p; p=$(compgen -G "$2" 2>/dev/null | head -1) || true
         if [ -n "${p:-}" ]; then echo "$1=$p"; fi; return 0; }
mkdir -p "$HOME/.config/environment.d"
{
  emit GHIDRA_INSTALL_DIR    "$SHARE/ghidra/ghidra_*_PUBLIC"
  if command -v javac >/dev/null; then
    echo "JAVA_HOME=$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")"
  fi
  emit REA_JADX_MCP_JAR       "$SHARE/android/jadx-headless-mcp-*-all.jar"
  emit REA_KUNA_COMMAND       "$SHARE/kuna/kuna-*/kuna"
  emit REA_RIZIN_COMMAND      "$SHARE/rizin/bin/rizin"
  emit REA_WABT_BIN_DIRECTORY "$SHARE/wabt/wabt-*/bin"
  echo "REA_APKTOOL_COMMAND=$PREFIX/bin/apktool"
  echo "REA_ADB_PATH=$(command -v adb)"
  echo "REA_GDB_COMMAND=$(command -v gdb || echo /usr/bin/gdb)"
  echo "REA_OBJDUMP_COMMAND=$(command -v objdump || echo /usr/bin/objdump)"
} > "$HOME/.config/environment.d/rea.conf"
cat "$HOME/.config/environment.d/rea.conf"

for rc in "$HOME/.bashrc" "$HOME/.zshrc"; do
  [ -f "$rc" ] || continue
  grep -q 'REA (Reverse Engineer Anything)' "$rc" && continue
  { echo; echo '# >>> REA (Reverse Engineer Anything) >>>'
    cat "$HOME/.config/environment.d/rea.conf"
    echo 'export PATH="$HOME/.local/bin:$PATH"'
    echo '# <<< REA (Reverse Engineer Anything) <<<'; } >> "$rc"
done

say "done — restart the agent (Antigravity / Claude Code / Codex / Gemini CLI), then: rea doctor"
