# Installs the Android SDK, NDK and one emulator into tools\android.
# Run it yourself: installing means that you accept the Android SDK terms.
# -BuildOnly leaves out the emulator, for a machine that only builds the APK.
param([switch]$BuildOnly)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$root = Split-Path -Parent $PSScriptRoot
$android = Join-Path $root 'tools\android'
$sdk = Join-Path $android 'sdk'
. (Join-Path $PSScriptRoot 'java-home.ps1')

$env:JAVA_HOME = Get-JavaHome
$env:ANDROID_HOME = $sdk
$env:ANDROID_SDK_ROOT = $sdk
$env:ANDROID_USER_HOME = Join-Path $android 'home'
$env:ANDROID_AVD_HOME = Join-Path $env:ANDROID_USER_HOME 'avd'
New-Item -ItemType Directory -Force $sdk, $env:ANDROID_AVD_HOME | Out-Null

$sdkmanager = Join-Path $sdk 'cmdline-tools\latest\bin\sdkmanager.bat'
if (-not (Test-Path $sdkmanager)) {
  $base = 'https://dl.google.com/android/repository/'
  [xml]$repository = (Invoke-WebRequest -UseBasicParsing ($base + 'repository2-3.xml')).Content
  $package = $repository.SelectSingleNode("//remotePackage[@path='cmdline-tools;latest']")
  $archive = $package.archives.archive | Where-Object { $_.'host-os' -eq 'windows' }
  $zip = Join-Path $android 'cmdline-tools.zip'
  Invoke-WebRequest -UseBasicParsing ($base + $archive.complete.url) -OutFile $zip
  $expected = $archive.complete.checksum
  if ($expected -isnot [string]) { $expected = $expected.InnerText }
  if ((Get-FileHash $zip -Algorithm SHA1).Hash -ne $expected) { throw 'Checksum of the Android tools is wrong.' }
  $unpacked = Join-Path $android 'unpacked'
  Expand-Archive $zip $unpacked -Force
  New-Item -ItemType Directory -Force (Join-Path $sdk 'cmdline-tools') | Out-Null
  Move-Item (Join-Path $unpacked 'cmdline-tools') (Join-Path $sdk 'cmdline-tools\latest')
  Remove-Item $zip, $unpacked -Recurse -Force
}

# Versions for Qt 6.12 (doc.qt.io, "Android configure dev environment").
# Installing means that you accept https://developer.android.com/studio/terms
$packages = 'platform-tools', 'platforms/android-37.0', 'build-tools/37.0.0', 'ndk/30.0.16248370'
$folders = 'platform-tools', 'platforms\android-37.0', 'build-tools\37.0.0', 'ndk\30.0.16248370'
if (-not $BuildOnly) {
  $packages += 'emulator', 'system-images/android-37.0/google_apis/x86_64'
  $folders += 'emulator', 'system-images\android-37.0\google_apis\x86_64'
}
$android_cli = Join-Path $sdk 'cmdline-tools\latest\bin\android.exe'
& $android_cli --no-metrics "--sdk=$sdk" sdk install @packages
if ($LASTEXITCODE -ne 0) { throw 'The Android packages were not installed.' }
foreach ($folder in $folders) {
  if (-not (Test-Path (Join-Path $sdk $folder))) { throw "Missing after install: $folder" }
}
if ($BuildOnly) { return }

# The inner quotes stop avdmanager.bat from splitting the name at each ';'.
$avdmanager = Join-Path $sdk 'cmdline-tools\latest\bin\avdmanager.bat'
'no' | & $avdmanager create avd --force --name epm `
  --package '"system-images;android-37.0;google_apis;x86_64"' --device pixel_6
if ($LASTEXITCODE -ne 0) { throw 'The emulator could not be created.' }
& (Join-Path $sdk 'emulator\emulator.exe') -accel-check
