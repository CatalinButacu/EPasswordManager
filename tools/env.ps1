# Set up the build environment for this PowerShell session only.
# Usage (from the project root):  . .\tools\env.ps1
#
# It does three things:
#   1. Finds VS Build Tools 2026 (version 18.x) and enters its 64-bit dev shell.
#      This puts MSVC (cl), CMake, CTest, CPack and Ninja on PATH.
#   2. Sets EPM_QT_DESKTOP to the Qt kit for Windows (read by CMakePresets.json).
#   3. Puts the Qt bin folder on PATH, so built apps find the Qt DLLs.
#
# Override a path before you run it, for example:
#   $env:EPM_QT_DESKTOP = 'D:\other\qt\6.8.0\msvc2022_64'

# 1. VS Build Tools 2026 dev shell (x64 target, x64 host)
$vsInstaller = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer'
$vswhere = Join-Path $vsInstaller 'vswhere.exe'
if ($env:PATH -notlike "*$vsInstaller*") { $env:PATH = "$vsInstaller;$env:PATH" }  # the dev shell calls vswhere
$vsPath = & $vswhere -products * -version '[18.0,19.0)' `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath |
    Select-Object -First 1
if (-not $vsPath) { throw 'VS Build Tools 2026 (version 18) with C++ tools not found.' }

Import-Module (Join-Path $vsPath 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vsPath -SkipAutomaticLocation -Arch amd64 -HostArch amd64 | Out-Null

# 2. Qt kit for Windows
if (-not $env:EPM_QT_DESKTOP) { $env:EPM_QT_DESKTOP = 'C:\dev\qt\6.8.0\6.8.0\msvc2022_64' }
if (-not (Test-Path (Join-Path $env:EPM_QT_DESKTOP 'lib\cmake\Qt6\Qt6Config.cmake'))) {
    throw "Qt kit not found at $env:EPM_QT_DESKTOP"
}

# 3. Qt DLLs for running from the build folder
$env:PATH = (Join-Path $env:EPM_QT_DESKTOP 'bin') + ';' + $env:PATH

Write-Host "EPM environment ready"
Write-Host "  VS    : $vsPath"
Write-Host "  Qt    : $env:EPM_QT_DESKTOP"
