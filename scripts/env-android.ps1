# Environment for an Android cross build. Dot-source it: . .\scripts\env-android.ps1 -Abi x86_64
param(
  [ValidateSet('x86_64', 'arm64_v8a')]
  [string]$Abi = 'x86_64'
)

. (Join-Path $PSScriptRoot 'env.ps1')
. (Join-Path $PSScriptRoot 'java-home.ps1')

$tools = Join-Path (Split-Path -Parent $PSScriptRoot) 'tools'
$env:EPM_QT_ANDROID = Join-Path $tools "qt\6.12.1\android_$Abi"
$env:ANDROID_SDK_ROOT = Join-Path $tools 'android\sdk'
$env:ANDROID_HOME = $env:ANDROID_SDK_ROOT
$env:ANDROID_NDK_ROOT = Join-Path $env:ANDROID_SDK_ROOT 'ndk\30.0.16248370'
$env:ANDROID_NDK_HOME = $env:ANDROID_NDK_ROOT
$env:ANDROID_USER_HOME = Join-Path $tools 'android\home'
$env:ANDROID_AVD_HOME = Join-Path $env:ANDROID_USER_HOME 'avd'
$env:GRADLE_USER_HOME = Join-Path $tools 'android\gradle'
$env:GRADLE_OPTS = '-Dorg.gradle.daemon=false'
$env:JAVA_HOME = Get-JavaHome
# CMake reads backslashes in these paths as escape characters.
$env:EPM_QT_DESKTOP = $env:EPM_QT_DESKTOP.Replace('\', '/')
$env:EPM_QT_ANDROID = $env:EPM_QT_ANDROID.Replace('\', '/')
foreach ($path in $env:EPM_QT_ANDROID, $env:ANDROID_NDK_ROOT, $env:JAVA_HOME) {
  if (-not $path -or -not (Test-Path $path)) { throw "Android tool not found: $path" }
}
$env:PATH = (Join-Path $env:ANDROID_SDK_ROOT 'platform-tools') + ';' + $env:PATH
# CMake 4.5 takes the C++ standard library module from any g++ on PATH, also in a cross build.
$env:PATH = ($env:PATH -split ';' |
    Where-Object { $_ -and -not (Test-Path -LiteralPath (Join-Path $_ 'g++.exe') -ErrorAction SilentlyContinue) }) -join ';'
