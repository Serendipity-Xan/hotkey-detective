# Hotkey Detective Plus - One-click x64 + x86 dual-architecture MSVC build script
param(
    [ValidateSet("Release", "Debug")]
    [string]$Config = "Release",
    [switch]$Clean,
    [switch]$SkipDetective,
    [switch]$SkipTester,
    [switch]$Installer,
    [string]$Version = "2.0.0"
)

$ErrorActionPreference = "Stop"
$ProjectRoot = $PSScriptRoot

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "vswhere.exe not found. Please install Visual Studio with Desktop C++ workload."
}

$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) {
    $vsPath = & $vswhere -latest -products * -property installationPath
}
if (-not $vsPath) {
    throw "No Visual Studio installation found."
}

$cmake = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$ninja = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
$vcvars64 = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
$vcvars32 = Join-Path $vsPath "VC\Auxiliary\Build\vcvarsamd64_x86.bat"
if (-not (Test-Path $vcvars32)) {
    $vcvars32 = Join-Path $vsPath "VC\Auxiliary\Build\vcvars32.bat"
}

foreach ($req in @($cmake, $ninja, $vcvars64, $vcvars32)) {
    if (-not (Test-Path $req)) {
        throw "Required build tool missing: $req"
    }
}

$buildRoot = Join-Path $ProjectRoot "build"
$distRoot = Join-Path $ProjectRoot "dist"
$distTest = Join-Path $distRoot "test"

if ($Clean) {
    if (Test-Path $buildRoot) { Remove-Item -Recurse -Force $buildRoot }
    if (Test-Path $distRoot) { Remove-Item -Recurse -Force $distRoot }
}

$detFlag = if ($SkipDetective) { "OFF" } else { "ON" }
$testFlag = if ($SkipTester) { "OFF" } else { "ON" }

function Invoke-ArchBuild {
    param(
        [string]$Arch,
        [string]$VcVarsBat
    )
    $archBuildDir = Join-Path $buildRoot "$Arch-$Config"
    Write-Host "=== Building $Arch ($Config) ===" -ForegroundColor Cyan

    $cmdLine = "chcp 65001 >nul && call `"$VcVarsBat`" >nul && `"$cmake`" -S `"$ProjectRoot`" -B `"$archBuildDir`" -G Ninja -DCMAKE_MAKE_PROGRAM=`"$ninja`" -DCMAKE_BUILD_TYPE=$Config -DHKD_BUILD_DETECTIVE=$detFlag -DHKD_BUILD_TESTER=$testFlag && `"$cmake`" --build `"$archBuildDir`""
    & cmd.exe /c $cmdLine
    if ($LASTEXITCODE -ne 0) {
        throw "$Arch build failed with exit code $LASTEXITCODE"
    }
}

Invoke-ArchBuild -Arch "x64" -VcVarsBat $vcvars64
Invoke-ArchBuild -Arch "x86" -VcVarsBat $vcvars32

New-Item -ItemType Directory -Force -Path $distRoot | Out-Null
New-Item -ItemType Directory -Force -Path $distTest | Out-Null

$x64Dir = Join-Path $buildRoot "x64-$Config"
$x86Dir = Join-Path $buildRoot "x86-$Config"

$mainArtifacts = @(
    (Join-Path $x64Dir "detective\HotkeyDetectivePlus.exe"),
    (Join-Path $x64Dir "hook\hkd_hook_x64.dll"),
    (Join-Path $x86Dir "helper_x86\hkd_helper_x86.exe"),
    (Join-Path $x86Dir "hook\hkd_hook_x86.dll"),
    (Join-Path $ProjectRoot "LICENSE")
)

foreach ($f in $mainArtifacts) {
    if (Test-Path $f) {
        Copy-Item -Force $f $distRoot
        Write-Host "Staged -> $distRoot\$(Split-Path -Leaf $f)" -ForegroundColor Green
    }
}

$testArtifacts = @(
    (Join-Path $x64Dir "tester\hkd_tester_x64.exe"),
    (Join-Path $x86Dir "tester\hkd_tester_x86.exe")
)

foreach ($f in $testArtifacts) {
    if (Test-Path $f) {
        Copy-Item -Force $f $distTest
        Write-Host "Staged -> $distTest\$(Split-Path -Leaf $f)" -ForegroundColor Green
    }
}

if ($Installer) {
    $iscc = (Get-Command iscc -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source)
    if (-not $iscc) {
        foreach ($candidate in @(
            (Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe"),
            "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
            "${env:ProgramFiles}\Inno Setup 6\ISCC.exe"
        )) {
            if (Test-Path $candidate) {
                $iscc = $candidate
                break
            }
        }
    }
    if (-not $iscc) {
        throw "Inno Setup 6 (ISCC.exe) not found. Install via: winget install JRSoftware.InnoSetup"
    }
    $issPath = Join-Path $ProjectRoot "installer\HotkeyDetectivePlus.iss"
    Write-Host "=== Building Windows Installer (v$Version) ===" -ForegroundColor Cyan
    & $iscc "/DMyAppVersion=$Version" $issPath
    if ($LASTEXITCODE -ne 0) {
        throw "Inno Setup build failed with exit code $LASTEXITCODE"
    }
}

Write-Host "=== Build complete ($Config) ===" -ForegroundColor Cyan
Get-ChildItem $distRoot -File | Select-Object Name, Length | Format-Table -AutoSize
