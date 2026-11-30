<#
.SYNOPSIS
Idempotent setup and health audit script for the Windows x64 REA toolchain.

.DESCRIPTION
Mirrors the verified C:\tools REA layout on Windows 10/11 without clobbering
existing working installations:
  - Portable Node.js 24.22.3 (kept separate from older system Node installs)
  - Eclipse Adoptium JDK 21+ / Android SDK adb.exe discovery
  - C:\tools\rea-engines\jadx-headless-mcp-0.7.1-all.jar (SHA-256 verified)
  - C:\tools\rea-engines\apktool.jar (2.12.1) + apktool.bat wrapper
  - C:\tools\ghidra_12.1.4_PUBLIC
  - C:\tools\rea-mcp (rea-agents@6.9.0)
  - User environment variables (GHIDRA_MAXMEM=8G, NODE_OPTIONS=--max-old-space-size=8192,
    REA_MCP_INPUT_SCHEMA_PROFILE=compact, etc.)
  - Final `rea doctor --json` health verification

.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File .\env\setup-rea-windows.ps1
#>
[CmdletBinding()]
param(
    [string]$ToolsRoot = "C:\tools",
    [string]$ReaVersion = "6.9.0",
    [string]$NodeVersion = "24.22.3",
    [string]$GhidraVersion = "12.1.4",
    [string]$GhidraBuildDate = "20260921",
    [string]$ApktoolVersion = "2.12.1",
    [switch]$Force,
    [switch]$RegisterMcp,
    [switch]$SkipDownloads
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$JadxMcpVersion = "0.7.1"
$JadxMcpSha256  = "6E5EACF500B64292BFB73C49797C1958F6EE44646E43E868039AE7FEB573FF75"
$JadxMcpUrl     = "https://github.com/1013503897/jadx-headless-mcp/releases/download/v$JadxMcpVersion/jadx-headless-mcp-$JadxMcpVersion-all.jar"

$Apktool2121Sha256 = "66CF4524A4A45A7F56567D08B2C9B6EC237BCDD78CEE69FD4A59C8A0243AEAFA"
$ApktoolUrl        = "https://github.com/iBotPeaches/Apktool/releases/download/v$ApktoolVersion/apktool_$ApktoolVersion.jar"
$GhidraUrl         = "https://github.com/NationalSecurityAgency/ghidra/releases/download/Ghidra_${GhidraVersion}_build/ghidra_${GhidraVersion}_PUBLIC_${GhidraBuildDate}.zip"
$PortableNodeUrl   = "https://nodejs.org/dist/v$NodeVersion/node-v$NodeVersion-win-x64.zip"

function Write-Stage([string]$Title) {
    Write-Host "`n=== $Title ===" -ForegroundColor Cyan
}

function Test-NodeSupported([string]$ExePath) {
    if (-not (Test-Path -LiteralPath $ExePath)) { return $false }
    try {
        $verText = (& $ExePath -v 2>$null).Trim().TrimStart("v")
        $parts = $verText.Split(".")
        if ($parts.Count -lt 3) { return $false }
        $maj = [int]$parts[0]; $min = [int]$parts[1]; $pat = [int]$parts[2]
        return (
            ($maj -eq 22 -and ($min -gt 23 -or ($min -eq 23 -and $pat -ge 4))) -or
            ($maj -eq 24 -and ($min -gt 22 -or ($min -eq 22 -and $pat -ge 1))) -or
            ($maj -eq 26 -and ($min -gt 12 -or ($min -eq 12 -and $pat -ge 1))) -or
            ($maj -gt 26)
        )
    } catch {
        return $false
    }
}

function Ensure-Directory([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) {
        New-Item -ItemType Directory -Path $Path -Force | Out-Null
    }
}

function Set-UserEnvIfChanged([string]$Name, [string]$Value) {
    if ([string]::IsNullOrWhiteSpace($Value)) { return }
    $cur = [Environment]::GetEnvironmentVariable($Name, "User")
    if ($cur -ne $Value) {
        [Environment]::SetEnvironmentVariable($Name, $Value, "User")
        Write-Host "[set] User env $Name = $Value" -ForegroundColor Green
    } else {
        Write-Host "[ok]  User env $Name already matches" -ForegroundColor DarkGray
    }
    [Environment]::SetEnvironmentVariable($Name, $Value, "Process")
}

# 1. Audit / provision supported Node.js without touching older system Node
Write-Stage "[1/7] Auditing Node.js, Java JDK, and ADB"

$portableNodeDir = Join-Path $ToolsRoot "node-v$NodeVersion-win-x64"
$portableNodeExe = Join-Path $portableNodeDir "node.exe"
$nodeExe = $null

if (Test-NodeSupported $portableNodeExe) {
    $nodeExe = $portableNodeExe
    Write-Host "[ok]  Portable Node.js ready: $nodeExe ($(& $nodeExe -v))" -ForegroundColor Green
} else {
    $sysNode = Get-Command node -ErrorAction SilentlyContinue
    if ($sysNode -and (Test-NodeSupported $sysNode.Source)) {
        $nodeExe = $sysNode.Source
        Write-Host "[ok]  System Node.js supported: $nodeExe ($(& $nodeExe -v))" -ForegroundColor Green
    } else {
        if ($sysNode) {
            Write-Host "[!]   System Node.js at $($sysNode.Source) is $(& $sysNode.Source -v), below REA $ReaVersion floor (>=22.23.4 / >=24.22.1 / >=26.12.1)." -ForegroundColor Yellow
        }
        if ($SkipDownloads) {
            throw "No supported Node.js found and -SkipDownloads was passed."
        }
        Ensure-Directory $ToolsRoot
        $nodeZip = Join-Path $ToolsRoot "node-v$NodeVersion-win-x64.zip"
        Write-Host "[*]   Downloading portable Node.js $NodeVersion to $portableNodeDir ..."
        Invoke-WebRequest -Uri $PortableNodeUrl -OutFile $nodeZip -UseBasicParsing
        Expand-Archive -Path $nodeZip -DestinationPath $ToolsRoot -Force
        Remove-Item -LiteralPath $nodeZip -Force
        if (-not (Test-NodeSupported $portableNodeExe)) {
            throw "Portable Node.js verification failed at $portableNodeExe"
        }
        $nodeExe = $portableNodeExe
        Write-Host "[ok]  Portable Node.js provisioned: $nodeExe ($(& $nodeExe -v))" -ForegroundColor Green
    }
}

$nodeBinDir = Split-Path -Parent $nodeExe
$npmCmd = Join-Path $nodeBinDir "npm.cmd"
if (-not (Test-Path -LiteralPath $npmCmd)) {
    $npmCmdObj = Get-Command npm.cmd -ErrorAction SilentlyContinue
    if ($npmCmdObj) { $npmCmd = $npmCmdObj.Source }
}

# Java JDK 21+ (full JDK with javac.exe required by Ghidra & JADX)
$javaHome = $env:JAVA_HOME
if ([string]::IsNullOrWhiteSpace($javaHome) -or -not (Test-Path -LiteralPath (Join-Path $javaHome "bin\javac.exe"))) {
    $adoptiumDirs = Get-ChildItem -Path "$env:ProgramFiles\Eclipse Adoptium" -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -like "jdk-2*" } |
        Sort-Object Name -Descending
    foreach ($d in $adoptiumDirs) {
        if (Test-Path -LiteralPath (Join-Path $d.FullName "bin\javac.exe")) {
            $javaHome = $d.FullName
            break
        }
    }
}
if ([string]::IsNullOrWhiteSpace($javaHome) -or -not (Test-Path -LiteralPath (Join-Path $javaHome "bin\javac.exe"))) {
    $javacCmd = Get-Command javac -ErrorAction SilentlyContinue
    if ($javacCmd) {
        $javaHome = Split-Path -Parent (Split-Path -Parent $javacCmd.Source)
    }
}
if ([string]::IsNullOrWhiteSpace($javaHome) -or -not (Test-Path -LiteralPath (Join-Path $javaHome "bin\javac.exe"))) {
    throw "Full JDK 21+ (with javac.exe) not found. Install Eclipse Adoptium Temurin 21 LTS."
}
Write-Host "[ok]  JAVA_HOME: $javaHome" -ForegroundColor Green

# ADB discovery
$adbCandidates = @(
    $env:REA_ADB_PATH,
    (Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe"),
    "C:\platform-tools\adb.exe"
)
$adbPath = $null
foreach ($cand in $adbCandidates) {
    if (-not [string]::IsNullOrWhiteSpace($cand) -and (Test-Path -LiteralPath $cand)) {
        $adbPath = $cand
        break
    }
}
if (-not $adbPath) {
    $adbCmd = Get-Command adb -ErrorAction SilentlyContinue
    if ($adbCmd) { $adbPath = $adbCmd.Source }
}
if ($adbPath) {
    Write-Host "[ok]  ADB: $adbPath" -ForegroundColor Green
} else {
    Write-Host "[!]   adb.exe not found; device tools will stay unavailable until Android platform-tools are installed." -ForegroundColor Yellow
}

# 2. Engines directory
Write-Stage "[2/7] Preparing C:\tools\rea-engines (JADX MCP & Apktool)"
$reaEnginesDir = Join-Path $ToolsRoot "rea-engines"
Ensure-Directory $ToolsRoot
Ensure-Directory $reaEnginesDir

$jadxJar = Join-Path $reaEnginesDir "jadx-headless-mcp-$JadxMcpVersion-all.jar"
if (-not (Test-Path -LiteralPath $jadxJar)) {
    if ($SkipDownloads) { throw "Missing $jadxJar and -SkipDownloads was passed." }
    Write-Host "[*]   Downloading $JadxMcpUrl ..."
    Invoke-WebRequest -Uri $JadxMcpUrl -OutFile $jadxJar -UseBasicParsing
}
$actualJadxHash = (Get-FileHash -LiteralPath $jadxJar -Algorithm SHA256).Hash.ToUpperInvariant()
if ($actualJadxHash -ne $JadxMcpSha256) {
    throw "SHA-256 mismatch on $jadxJar! Expected $JadxMcpSha256, got $actualJadxHash"
}
Write-Host "[ok]  JADX MCP $JadxMcpVersion SHA-256 verified: $actualJadxHash" -ForegroundColor Green

$apktoolJar = Join-Path $reaEnginesDir "apktool.jar"
if (-not (Test-Path -LiteralPath $apktoolJar)) {
    if ($SkipDownloads) { throw "Missing $apktoolJar and -SkipDownloads was passed." }
    Write-Host "[*]   Downloading $ApktoolUrl ..."
    Invoke-WebRequest -Uri $ApktoolUrl -OutFile $apktoolJar -UseBasicParsing
    if ($ApktoolVersion -eq "2.12.1") {
        $apkHash = (Get-FileHash -LiteralPath $apktoolJar -Algorithm SHA256).Hash.ToUpperInvariant()
        if ($apkHash -ne $Apktool2121Sha256) {
            throw "SHA-256 mismatch on $apktoolJar! Expected $Apktool2121Sha256, got $apkHash"
        }
    }
} else {
    Write-Host "[ok]  Apktool JAR exists at $apktoolJar (preserved)" -ForegroundColor Green
}

$apktoolBat = Join-Path $reaEnginesDir "apktool.bat"
if (-not (Test-Path -LiteralPath $apktoolBat) -or $Force) {
    $batContent = "@echo off`r`nsetlocal`r`nset SCRIPT_DIR=%~dp0`r`njava -jar `"%SCRIPT_DIR%apktool.jar`" %*`r`n"
    [System.IO.File]::WriteAllText($apktoolBat, $batContent, [System.Text.Encoding]::ASCII)
    Write-Host "[set] Wrote $apktoolBat" -ForegroundColor Green
} else {
    Write-Host "[ok]  Apktool wrapper exists at $apktoolBat" -ForegroundColor DarkGray
}

# 3. Ghidra 12.1.4 PUBLIC
Write-Stage "[3/7] Checking Ghidra $GhidraVersion PUBLIC"
$ghidraDir = Join-Path $ToolsRoot "ghidra_${GhidraVersion}_PUBLIC"
$ghidraProps = Join-Path $ghidraDir "Ghidra\application.properties"
$ghidraHeadless = Join-Path $ghidraDir "support\analyzeHeadless.bat"
if ((Test-Path -LiteralPath $ghidraProps) -and (Test-Path -LiteralPath $ghidraHeadless)) {
    Write-Host "[ok]  Ghidra $GhidraVersion ready at $ghidraDir (preserved)" -ForegroundColor Green
} else {
    if ($SkipDownloads) { throw "Missing Ghidra at $ghidraDir and -SkipDownloads was passed." }
    $ghidraZip = Join-Path $ToolsRoot "ghidra_${GhidraVersion}_PUBLIC_${GhidraBuildDate}.zip"
    Write-Host "[*]   Downloading $GhidraUrl ..."
    Invoke-WebRequest -Uri $GhidraUrl -OutFile $ghidraZip -UseBasicParsing
    Write-Host "[*]   Extracting Ghidra to $ToolsRoot ..."
    Expand-Archive -Path $ghidraZip -DestinationPath $ToolsRoot -Force
    Remove-Item -LiteralPath $ghidraZip -Force
    if (-not (Test-Path -LiteralPath $ghidraHeadless)) {
        throw "Ghidra extraction did not produce $ghidraHeadless"
    }
    Write-Host "[ok]  Ghidra $GhidraVersion installed at $ghidraDir" -ForegroundColor Green
}

# 4. rea-agents in C:\tools\rea-mcp
Write-Stage "[4/7] Checking rea-agents@$ReaVersion in $ToolsRoot\rea-mcp"
$reaMcpDir = Join-Path $ToolsRoot "rea-mcp"
$reaPkgJson = Join-Path $reaMcpDir "node_modules\rea-agents\package.json"
$reaMjs = Join-Path $reaMcpDir "node_modules\rea-agents\scripts\rea.mjs"
$installedReaVer = $null
if (Test-Path -LiteralPath $reaPkgJson) {
    $installedReaVer = (Get-Content -LiteralPath $reaPkgJson -Raw | ConvertFrom-Json).version
}

if ($Force -or ($installedReaVer -ne $ReaVersion)) {
    if ($SkipDownloads) {
        throw "rea-agents@$ReaVersion missing or mismatched (found '$installedReaVer') and -SkipDownloads was passed."
    }
    Ensure-Directory $reaMcpDir
    $rootPkg = Join-Path $reaMcpDir "package.json"
    if (-not (Test-Path -LiteralPath $rootPkg)) {
        [System.IO.File]::WriteAllText($rootPkg, "{`n  `"private`": true`n}`n", [System.Text.Encoding]::ASCII)
    }
    Write-Host "[*]   Installing rea-agents@$ReaVersion into $reaMcpDir ..."
    $oldPath = $env:PATH
    $env:PATH = "$nodeBinDir;$oldPath"
    try {
        & $npmCmd install --prefix $reaMcpDir --no-audit --no-fund "rea-agents@$ReaVersion"
    } finally {
        $env:PATH = $oldPath
    }
    $fridaInstall = Join-Path $reaMcpDir "node_modules\rea-agents\node_modules\frida\scripts\install.js"
    $fridaBinding = Join-Path $reaMcpDir "node_modules\rea-agents\node_modules\frida\build\frida_binding.node"
    if ((Test-Path -LiteralPath $fridaInstall) -and -not (Test-Path -LiteralPath $fridaBinding)) {
        Write-Host "[*]   Completing optional frida native binding install..."
        Push-Location (Join-Path $reaMcpDir "node_modules\rea-agents\node_modules\frida")
        try { & $nodeExe "scripts\install.js" } catch { Write-Host "[!]   frida install script failed (optional): $_" -ForegroundColor Yellow } finally { Pop-Location }
    }
} else {
    Write-Host "[ok]  rea-agents@$installedReaVer already installed at $reaMcpDir (preserved)" -ForegroundColor Green
}

# 5. Optional multi-target bridges (read-only audit)
Write-Stage "[5/7] Auditing optional rea-hub / rea-phone bridges"
$hubEntry = Join-Path $ToolsRoot "rea-hub\index.mjs"
$phoneEntry = Join-Path $ToolsRoot "rea-phone\rea-phone.ps1"
if (Test-Path -LiteralPath $hubEntry) {
    Write-Host "[ok]  rea-hub detected at $hubEntry" -ForegroundColor Green
} else {
    Write-Host "[info] rea-hub not installed (optional multi-target router)" -ForegroundColor DarkGray
}
if (Test-Path -LiteralPath $phoneEntry) {
    Write-Host "[ok]  rea-phone detected at $phoneEntry" -ForegroundColor Green
} else {
    Write-Host "[info] rea-phone not installed (optional S23 Ultra SSH bridge)" -ForegroundColor DarkGray
}

# 6. User environment variables + PATH
Write-Stage "[6/7] Configuring User Environment Variables"
Set-UserEnvIfChanged "GHIDRA_INSTALL_DIR"            $ghidraDir
Set-UserEnvIfChanged "GHIDRA_MAXMEM"                 "8G"
Set-UserEnvIfChanged "GHIDRA_HEADLESS_MAXMEM"        "8G"
Set-UserEnvIfChanged "REA_GHIDRA_STARTUP_TIMEOUT_MS" "900000"
Set-UserEnvIfChanged "NODE_OPTIONS"                  "--max-old-space-size=8192"
Set-UserEnvIfChanged "REA_JADX_MCP_JAR"              $jadxJar
Set-UserEnvIfChanged "REA_APKTOOL_COMMAND"           $apktoolBat
Set-UserEnvIfChanged "REA_MCP_INPUT_SCHEMA_PROFILE"  "compact"
if ($adbPath) {
    Set-UserEnvIfChanged "REA_ADB_PATH"              $adbPath
}
if ([string]::IsNullOrWhiteSpace([Environment]::GetEnvironmentVariable("JAVA_HOME", "User"))) {
    Set-UserEnvIfChanged "JAVA_HOME"                 $javaHome
} else {
    [Environment]::SetEnvironmentVariable("JAVA_HOME", $javaHome, "Process")
}

$userPath = [Environment]::GetEnvironmentVariable("PATH", "User")
$pathParts = @()
if ($userPath) { $pathParts = $userPath -split ";" | Where-Object { $_ } }
if ($pathParts -notcontains $reaEnginesDir) {
    $newPath = (@($pathParts) + @($reaEnginesDir)) -join ";"
    [Environment]::SetEnvironmentVariable("PATH", $newPath, "User")
    Write-Host "[set] Added $reaEnginesDir to User PATH" -ForegroundColor Green
} else {
    Write-Host "[ok]  User PATH already contains $reaEnginesDir" -ForegroundColor DarkGray
}

# Optional MCP client registration (never clobber custom foreign registrations unless -RegisterMcp)
$antigravityCfg = Join-Path $env:USERPROFILE ".gemini\config\mcp_config.json"
if ($RegisterMcp) {
    Write-Host "[*]   Running rea setup --client antigravity --yes ..."
    & $nodeExe $reaMjs setup --client antigravity --yes
} elseif (Test-Path -LiteralPath $antigravityCfg) {
    Write-Host "[info] Existing $antigravityCfg preserved (pass -RegisterMcp or merge env/mcp_config.windows.template.json manually)." -ForegroundColor Yellow
}

# 7. Verification via `rea doctor --json`
Write-Stage "[7/7] Running rea doctor --json"
if (-not (Test-Path -LiteralPath $reaMjs)) {
    throw "Cannot find $reaMjs"
}
$doctorRaw = (& $nodeExe $reaMjs doctor --json 2>$null) -join "`n"
if ([string]::IsNullOrWhiteSpace($doctorRaw)) {
    throw "rea doctor --json returned empty output."
}
$doctor = $doctorRaw | ConvertFrom-Json
Write-Host ("REA CLI: {0} | Node: {1} | healthy={2} | environment_healthy={3}" -f `
    $doctor.identity.cli_package_version, `
    ($doctor.checks | Where-Object { $_.name -eq "node" }).detail, `
    $doctor.healthy, `
    $doctor.environment_healthy) -ForegroundColor Green

foreach ($chkName in @("ghidra", "ghidra-version", "ghidra-java", "jadx", "skill:identity", "registration:antigravity")) {
    $c = $doctor.checks | Where-Object { $_.name -eq $chkName } | Select-Object -First 1
    if ($c) {
        $color = if ($c.ok) { "Green" } else { "Yellow" }
        Write-Host ("  [{0}] {1}: {2}" -f ($(if ($c.ok) { "OK" } else { "WARN" }), $c.name, $c.detail)) -ForegroundColor $color
    }
}

Write-Host "`nDone. See env\mcp_config.windows.template.json and docs\REA-VERSIONS.md for reference." -ForegroundColor Cyan
