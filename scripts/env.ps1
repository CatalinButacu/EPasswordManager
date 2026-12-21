$vsInstaller = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer'
$vswhere = Join-Path $vsInstaller 'vswhere.exe'
if ($env:PATH -notlike "*$vsInstaller*") { $env:PATH = "$vsInstaller;$env:PATH" }
$vsVersion = if ($env:EPM_VS_VERSION) { $env:EPM_VS_VERSION } else { '[18.0,19.0)' }
$vsPath = & $vswhere -products * -version $vsVersion `
  -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath |
  Select-Object -First 1
if (-not $vsPath) { throw "Visual Studio $vsVersion with C++ tools not found." }

Import-Module (Join-Path $vsPath 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vsPath -SkipAutomaticLocation -Arch amd64 -HostArch amd64 | Out-Null

if (-not $env:EPM_QT_DESKTOP) {
  $env:EPM_QT_DESKTOP = if ($env:QT_ROOT_DIR) { $env:QT_ROOT_DIR } else { 'C:\dev\qt\6.8.0\6.8.0\msvc2022_64' }
}
if (-not (Test-Path (Join-Path $env:EPM_QT_DESKTOP 'lib\cmake\Qt6\Qt6Config.cmake'))) {
  throw "Qt kit not found at $env:EPM_QT_DESKTOP"
}
$env:PATH = (Join-Path $env:EPM_QT_DESKTOP 'bin') + ';' + $env:PATH

$llvmBin = & $vswhere -products * -find 'VC\Tools\Llvm\bin\clang-format.exe' | Select-Object -First 1
if ($llvmBin) { $env:PATH = (Split-Path -Parent $llvmBin) + ';' + $env:PATH }

$projectRoot = Split-Path -Parent $PSScriptRoot
if (-not $env:VCPKG_ROOT -and $env:VCPKG_INSTALLATION_ROOT) {
  $env:VCPKG_ROOT = $env:VCPKG_INSTALLATION_ROOT
}
$env:VCPKG_DEFAULT_BINARY_CACHE = Join-Path $projectRoot 'tools\vcpkg\cache'
$env:VCPKG_DOWNLOADS = Join-Path $projectRoot 'tools\vcpkg\downloads'
New-Item -ItemType Directory -Force $env:VCPKG_DEFAULT_BINARY_CACHE, $env:VCPKG_DOWNLOADS | Out-Null

Write-Host "EPM environment ready"
Write-Host "  VS    : $vsPath"
Write-Host "  Qt    : $env:EPM_QT_DESKTOP"
Write-Host "  vcpkg : $env:VCPKG_ROOT"
