#requires -Version 5.1
<#
    Builds the Starline client DLL and the standalone injector on Windows.

    Usage:
        .\build.ps1              build client + injector + local injector
        .\build.ps1 -Clean       remove the build directories first
        .\build.ps1 -Client      client DLL only
        .\build.ps1 -Injector    GUI injector only (no client DLL needed)
        .\build.ps1 -Local       local injector only (no client DLL needed)
        .\build.ps1 -Jobs 8      parallelism (default: all cores)

    Client DLL toolchain (only needed for -Client):
        LLVM (clang-cl, lld-link, llvm-rc, llvm-mt), CMake 3.20+, Ninja
        Set $env:STARLINE_LLVM_MINGW or $env:LLVM_DIR if they are not found automatically.

    Injector toolchain:
        clang++ from llvm-mingw (winget install MartinStorsjo.LLVM-MinGW.UCRT).
        MSVC is not required.
#>
[CmdletBinding()]
param(
    [switch]$Clean,
    [switch]$Client,
    [switch]$Injector,
    [switch]$Local,
    [int]$Jobs = 0
)

$ErrorActionPreference = 'Stop'
$Root = $PSScriptRoot
$BuildClient   = Join-Path $Root 'build\cmake'
$BuildInjector = Join-Path $Root 'build\injector'
$Dist          = Join-Path $Root 'dist'

function Write-Step([string]$Text) {
    Write-Host ''
    Write-Host "==> $Text" -ForegroundColor Cyan
}
function Write-Ok([string]$Text)  { Write-Host "    $Text" -ForegroundColor Green }
function Write-Bad([string]$Text) { Write-Host "    $Text" -ForegroundColor Red }

# Adds a directory to PATH for this process if it exists and is not there yet.
function Add-PathEntry([string]$Dir) {
    if (-not $Dir) { return }
    if (-not (Test-Path -LiteralPath $Dir)) { return }
    $full = (Resolve-Path -LiteralPath $Dir).Path
    $parts = $env:Path -split ';' | Where-Object { $_ }
    foreach ($p in $parts) {
        if ($p.TrimEnd('\') -ieq $full.TrimEnd('\')) { return }
    }
    $env:Path = $full + ';' + $env:Path
}

# Finds a tool on PATH, else the first existing fallback.
function Find-Tool([string]$Name, [string[]]$Fallbacks) {
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    foreach ($f in $Fallbacks) {
        if ($f -and (Test-Path -LiteralPath $f)) { return $f }
    }
    return $null
}

# First directory matching a winget package id prefix, e.g. MartinStorsjo.LLVM-MinGW.UCRT_*
function Find-WingetPackage([string]$IdPrefix) {
    $base = Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages'
    if (-not (Test-Path -LiteralPath $base)) { return $null }
    Get-ChildItem -LiteralPath $base -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -like "$IdPrefix*" } |
        Select-Object -First 1 -ExpandProperty FullName
}

# llvm-mingw ships clang/clang++/lld; the DLL build additionally needs clang-cl + lld-link + llvm-mt.
function Get-LLVMMingwRoot {
    $candidates = @()
    if ($env:STARLINE_LLVM_MINGW) { $candidates += $env:STARLINE_LLVM_MINGW }
    foreach ($pkg in @('MartinStorsjo.LLVM-MinGW.UCRT', 'MartinStorsjo.LLVM-MinGW.MSVCRT')) {
        $p = Find-WingetPackage $pkg
        if ($p) { $candidates += (Get-ChildItem -LiteralPath $p -Directory -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName) }
    }
    $candidates += 'C:\Program Files\LLVM'
    foreach ($c in $candidates) {
        if ($c -and (Test-Path -LiteralPath (Join-Path $c 'bin\clang.exe'))) { return $c }
    }
    return $null
}

function Get-NinjaPath {
    $c = Get-Command ninja -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    foreach ($p in @(
        (Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Links\ninja.exe'),
        'C:\Program Files\CMake\bin\ninja.exe',
        'C:\Strawberry\c\bin\ninja.exe',
        'C:\ProgramData\chocolatey\bin\ninja.exe')) {
        if (Test-Path -LiteralPath $p) { return $p }
    }
    $pkg = Find-WingetPackage 'Ninja-build.Ninja'
    if ($pkg) {
        $hit = Get-ChildItem -LiteralPath $pkg -Recurse -Filter ninja.exe -File -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($hit) { return $hit.FullName }
    }
    return $null
}

function Get-CMakePath {
    $c = Get-Command cmake -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    foreach ($p in @(
        'C:\Program Files\CMake\bin\cmake.exe',
        'C:\Program Files (x86)\CMake\bin\cmake.exe')) {
        if (Test-Path -LiteralPath $p) { return $p }
    }
    return $null
}

$threads = if ($Jobs -gt 0) { $Jobs } else { [Environment]::ProcessorCount }

if ($Clean) {
    Write-Step 'Cleaning'
    foreach ($d in @($BuildClient, $BuildInjector)) {
        if (Test-Path -LiteralPath $d) {
            Remove-Item -LiteralPath $d -Recurse -Force
            Write-Ok "removed $d"
        }
    }
}

$anyTarget  = $Client -or $Injector -or $Local
$doClient   = $Client   -or (-not $anyTarget)
$doInjector = $Injector -or (-not $anyTarget)
$doLocal    = $Local    -or (-not $anyTarget)

# ---------------------------------------------------------------------------
if ($doClient) {
    Write-Step 'Building the client DLL'

    $cmake = Get-CMakePath
    $ninja = Get-NinjaPath
    $llvm  = Get-LLVMMingwRoot
    if (-not $cmake) { Write-Bad 'cmake not found. Install CMake 3.20+ (winget install Kitware.CMake).'; exit 1 }
    if (-not $llvm)  { Write-Bad 'LLVM not found. Install it or set $env:STARLINE_LLVM_MINGW.'; exit 1 }
    Add-PathEntry (Join-Path $llvm 'bin')   # real clang/llvm-dlltool first (keeps clang's resource dir)
    $clangCl = Join-Path $llvm 'bin\clang-cl.exe'
    if (-not (Test-Path -LiteralPath $clangCl)) {
        # llvm-mingw ships clang/ld.lld but no clang-cl.exe/lld-link.exe. Both drivers pick their mode
        # from the executable name, so wrap clang and copy ld.lld under the MSVC-style names.
        $clangExe = Join-Path $llvm 'bin\clang.exe'
        $ldLld    = Join-Path $llvm 'bin\ld.lld.exe'
        if (-not (Test-Path -LiteralPath $clangExe) -or -not (Test-Path -LiteralPath $ldLld)) {
            Write-Bad "clang-cl.exe is missing from $llvm\bin and cannot be shimmed (clang.exe/ld.lld.exe not found)."
            exit 1
        }
        Write-Host '    creating a clang-cl / lld-link shim (llvm-mingw has no clang-cl)'
        $shimBin = Join-Path $Root 'build\llvm-shim\bin'
        New-Item -ItemType Directory -Force -Path $shimBin | Out-Null
        Set-Content -Path (Join-Path $shimBin 'clang-cl.cmd') -Encoding ascii `
            -Value ("@echo off`r`n`"$clangExe`" --driver-mode=cl %*")
        Copy-Item -LiteralPath $ldLld -Destination (Join-Path $shimBin 'lld-link.exe') -Force
        foreach ($t in @('llvm-lib.exe', 'llvm-rc.exe', 'llvm-dlltool.exe')) {
            $srcT = Join-Path (Join-Path $llvm 'bin') $t
            if (Test-Path -LiteralPath $srcT) { Copy-Item -LiteralPath $srcT -Destination (Join-Path $shimBin $t) -Force }
        }
        $llvm = (Join-Path $Root 'build\llvm-shim').Replace('\', '/')
        $clangCl = Join-Path $llvm 'bin\clang-cl.cmd'
    }
    Add-PathEntry (Join-Path $llvm 'bin')
    # try_compile sub-projects inherit the environment, not -D cache entries
    $env:STARLINE_LLVM_MINGW = $llvm
    if ($ninja) { Add-PathEntry (Split-Path $ninja) }

    Write-Ok "cmake     $cmake"
    Write-Ok "LLVM      $llvm"
    if ($ninja) { Write-Ok "ninja     $ninja" }

    $toolchain = Join-Path $Root 'cmake\toolchain-windows-clang-cl.cmake'
    if (-not (Test-Path -LiteralPath $toolchain)) { Write-Bad "toolchain file missing: $toolchain"; exit 1 }

    $configure = @('-S', $Root, '-B', $BuildClient, '-G', 'Ninja',
                   "-DCMAKE_TOOLCHAIN_FILE=$toolchain",
                   '-DCMAKE_BUILD_TYPE=Release',
                   "-DSTARLINE_LLVM_MINGW=$llvm")
    if ($ninja) { $configure += "-DCMAKE_MAKE_PROGRAM=$($ninja.Replace('\', '/'))" }

    & $cmake @configure
    if ($LASTEXITCODE -ne 0) { Write-Bad 'cmake configure failed'; exit $LASTEXITCODE }

    & $cmake --build $BuildClient --parallel $threads
    if ($LASTEXITCODE -ne 0) { Write-Bad 'client build failed'; exit $LASTEXITCODE }

    $dll = Join-Path $BuildClient 'StarlineNative.dll'
    if (-not (Test-Path -LiteralPath $dll)) { Write-Bad "client build produced no DLL at $dll"; exit 1 }
    Write-Ok ("StarlineNative.dll  {0:N0} bytes" -f (Get-Item -LiteralPath $dll).Length)
}

# ---------------------------------------------------------------------------
if ($doInjector) {
    Write-Step 'Building the standalone ImGui injector'

    $bat = Join-Path $Root 'injector_imgui\build_imgui.bat'
    & cmd.exe /c "`"$bat`""
    if ($LASTEXITCODE -ne 0) { Write-Bad 'injector build failed'; exit $LASTEXITCODE }

    $out = Join-Path $Dist 'Starline.exe'
    if (Test-Path -LiteralPath $out) {
        Write-Ok ("Starline.exe  {0:N0} bytes" -f (Get-Item -LiteralPath $out).Length)
    }
}

# ---------------------------------------------------------------------------
if ($doLocal) {
    Write-Step 'Building the local injector'

    $bat = Join-Path $Root 'injector_local\build_local.bat'
    & cmd.exe /c "`"$bat`""
    if ($LASTEXITCODE -ne 0) { Write-Bad 'local injector build failed'; exit $LASTEXITCODE }

    $out = Join-Path $Dist 'StarlineLocal.exe'
    if (Test-Path -LiteralPath $out) {
        Write-Ok ("StarlineLocal.exe  {0:N0} bytes" -f (Get-Item -LiteralPath $out).Length)
    }
}

# ---------------------------------------------------------------------------
Write-Step 'Done'

$exe = Join-Path $Dist 'Starline.exe'
if (Test-Path -LiteralPath $exe) {
    Write-Ok ("dist\Starline.exe  " + (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash)
}
$localExe = Join-Path $Dist 'StarlineLocal.exe'
if (Test-Path -LiteralPath $localExe) {
    Write-Ok ("dist\StarlineLocal.exe  " + (Get-FileHash -LiteralPath $localExe -Algorithm SHA256).Hash)
}
$dll = Join-Path $BuildClient 'StarlineNative.dll'
if (Test-Path -LiteralPath $dll) {
    Write-Ok ("build\cmake\StarlineNative.dll  " + (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash)
}
