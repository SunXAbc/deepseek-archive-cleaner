# build.ps1 - Build DSHArchiveManager (Qt 6 + MSVC) and optionally the cliaudit tool.
#
# Usage:
#   .\build.ps1                         # auto-detect Qt and MSVC
#   .\build.ps1 -SkipDeploy -SkipCli    # only rebuild the main EXE
#
# Environment variables:
#   QTDIR        Qt 6 MSVC 64-bit directory (e.g. C:\Qt\6.8.3\msvc2022_64)
#   MSVC_TOOLS   portable MSVC root containing VC\ and Windows Kits\10
#                (when not using Visual Studio Build Tools installed normally)
#   DSH_NODE     explicit node.exe to bundle (needs zlib.zstdDecompressSync, Node 22.15+)
param(
  [string]$QtDir = $env:QTDIR,
  [string]$MsvcTools = $env:MSVC_TOOLS,
  [switch]$SkipDeploy,
  [switch]$SkipCli
)
$ErrorActionPreference = "Stop"
$Here = Split-Path -Parent $MyInvocation.MyCommand.Path

function Fail($msg) { Write-Host "BUILD ERROR: $msg" -ForegroundColor Red; exit 1 }

function Resolve-QtDir([string]$given) {
  $cands = @()
  if ($given) { $cands += $given }
  $cands += (Join-Path $env:USERPROFILE ".qt\6.8.3\msvc2022_64")
  foreach ($base in @("C:\Qt", "D:\Qt")) {
    if (Test-Path $base) {
      Get-ChildItem $base -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending |
        ForEach-Object {
          $kit = Join-Path $_.FullName "msvc2022_64"
          if (Test-Path $kit) { $cands += $kit }
        }
    }
  }
  $q = Get-Command qmake.exe -ErrorAction SilentlyContinue
  if ($q) { $cands += (Split-Path (Split-Path $q.Source -Parent) -Parent) }
  foreach ($c in $cands) {
    if ((Test-Path (Join-Path $c "bin\qmake.exe")) -and (Test-Path (Join-Path $c "bin\windeployqt.exe"))) {
      return (Resolve-Path $c).Path
    }
  }
  return $null
}

function Resolve-Msvc([string]$given) {
  $roots = @()
  if ($given) { $roots += $given }
  $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
  if (Test-Path $vswhere) {
    $inst = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($inst) { $roots += $inst.Trim() }
  }
  foreach ($r in $roots) {
    $vcBase = Join-Path $r "VC\Tools\MSVC"
    if (-not (Test-Path $vcBase)) { continue }
    $vc = Get-ChildItem $vcBase -Directory | Sort-Object Name -Descending | Select-Object -First 1
    if (-not $vc) { continue }
    $kitCands = @(
      (Join-Path $r "Windows Kits\10"),
      (Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10")
    )
    foreach ($kit in $kitCands) {
      if (Test-Path (Join-Path $kit "Include")) {
        return @{ VC = $vc.FullName; Kit = $kit }
      }
    }
  }
  return $null
}

function Resolve-Node([string]$root) {
  $cands = @()
  if ($env:DSH_NODE) { $cands += $env:DSH_NODE }
  if ($env:DSH_HOME) {
    $cands += (Join-Path $env:DSH_HOME "dsh-runtimes\dsh-primary-runtime\dependencies\node\bin\node.exe")
  }
  if ($env:LOCALAPPDATA) {
    $cands += (Join-Path $env:LOCALAPPDATA "Programs\DeepSeek Harness\resources\runtime\primary-runtime\dependencies\node\bin\node.exe")
    $cands += (Join-Path $env:LOCALAPPDATA "Programs\DeepSeek Harness\resources\runtime\node\bin\node.exe")
  }
  $onPath = Get-Command node.exe -ErrorAction SilentlyContinue
  if ($onPath) { $cands += $onPath.Source }
  $cands += "C:\Program Files\nodejs\node.exe"
  $cands += (Join-Path $root "node\node.exe")
  foreach ($c in $cands) {
    if ($c -and (Test-Path $c)) {
      return (Resolve-Path $c).Path
    }
  }
  return $null
}

$QtDir = Resolve-QtDir $QtDir
if (-not $QtDir) { Fail "Qt 6 MSVC kit not found. Set QTDIR (or -QtDir) to e.g. C:\Qt\6.8.3\msvc2022_64" }

$tc = Resolve-Msvc $MsvcTools
if (-not $tc) { Fail "MSVC toolchain not found. Install Visual Studio Build Tools (C++ workload) or set MSVC_TOOLS to a portable toolchain root." }
$vc = $tc.VC
$kit = $tc.Kit
$sdkVer = Get-ChildItem (Join-Path $kit "Include") -Directory | Sort-Object Name -Descending | Select-Object -First 1
if (-not $sdkVer) { Fail "Windows SDK include dir not found under $kit\Include" }
$sdk = $sdkVer.Name
$rcDir = Join-Path $kit "bin\$sdk\x64"

$env:INCLUDE = "$vc\include;$kit\Include\$sdk\ucrt;$kit\Include\$sdk\shared;$kit\Include\$sdk\um"
$env:LIB = "$vc\lib\x64;$kit\Lib\$sdk\ucrt\x64;$kit\Lib\$sdk\um\x64"
$env:PATH = "$vc\bin\Hostx64\x64;$rcDir;$QtDir\bin;$env:PATH"

$qmake = Join-Path $QtDir "bin\qmake.exe"
$nmake = Join-Path $vc "bin\Hostx64\x64\nmake.exe"
if (-not (Test-Path $qmake)) { Fail "qmake not found: $qmake" }

Push-Location $Here
try {
  if (-not $SkipCli) {
    Write-Host "== Building cliaudit ==" -ForegroundColor Cyan
    Push-Location (Join-Path $Here "cli")
    try {
      & $qmake "cliaudit.pro"
      if ($LASTEXITCODE -ne 0) { Fail "cli qmake failed" }
      & $nmake
      if ($LASTEXITCODE -ne 0) { Fail "cli nmake failed" }
    } finally { Pop-Location }
  }

  Write-Host "== Building DSHArchiveManager ==" -ForegroundColor Cyan
  & $qmake "DSHArchiveManager.pro"
  if ($LASTEXITCODE -ne 0) { Fail "qmake failed" }
  & $nmake
  if ($LASTEXITCODE -ne 0) { Fail "nmake failed" }

  $exe = Join-Path $Here "build\DSHArchiveManager.exe"
  if (-not (Test-Path $exe)) { Fail "build finished but $exe missing" }

  if (-not $SkipDeploy) {
    Write-Host "== Deploying ==" -ForegroundColor Cyan
    $dist = Join-Path $Here "dist"
    if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
    New-Item -ItemType Directory -Force -Path (Join-Path $dist "helper") | Out-Null
    Copy-Item $exe (Join-Path $dist "DSHArchiveManager.exe")
    Copy-Item (Join-Path $Here "src\helper\dsh_inspect.js") (Join-Path $dist "helper\dsh_inspect.js")
    Copy-Item (Join-Path $Here "app.ico") (Join-Path $dist "app.ico")

    # Bundle a private Node.js runtime so log decoding (zstd) works without
    # depending on the machine's PATH.
    $nodeSrc = Resolve-Node $Here
    if ($nodeSrc) {
      $nodeOut = Join-Path $dist "node"
      New-Item -ItemType Directory -Force -Path $nodeOut | Out-Null
      Copy-Item $nodeSrc (Join-Path $nodeOut "node.exe")
      Write-Host "Bundled Node.js: $nodeSrc"
    } else {
      Write-Host "WARN: no Node.js runtime found to bundle; scan will rely on system Node" -ForegroundColor Yellow
    }

    $deploy = Join-Path $QtDir "bin\windeployqt.exe"
    if (-not (Test-Path $deploy)) { Fail "windeployqt not found: $deploy" }
    & $deploy --release --no-translations --no-system-d3d-compiler --no-opengl-sw (Join-Path $dist "DSHArchiveManager.exe")
    if ($LASTEXITCODE -ne 0) { Fail "windeployqt failed" }
    if (-not (Test-Path (Join-Path $dist "Qt6Widgets.dll"))) { Fail "deployment missing Qt6Widgets.dll" }
    Write-Host "DEPLOYED: $dist" -ForegroundColor Green
  }

  Write-Host "BUILD OK: $exe" -ForegroundColor Green
} finally {
  Pop-Location
}
