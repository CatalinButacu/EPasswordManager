# Builds the Android test APK: arm64, test profile, signed with a key that is thrown away.
# It installs beside the release app, uses its own vault and does not update itself.
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3
$PSNativeCommandUseErrorActionPreference = $false
. (Join-Path $PSScriptRoot 'ci-common.ps1')

Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
  Initialize-PythonTools
  Initialize-DesktopQt
  Install-QtKit -Path 'tools\qt\6.12.1\android_arm64_v8a' `
    -Marker 'tools\qt\installed-6.12.1-android_arm64_v8a.txt' `
    -Kit 'all_os', 'android', '6.12.1', 'android_arm64_v8a'

  Write-Host '== Android SDK and NDK =='
  & .\scripts\android-setup.ps1 -BuildOnly

  Write-Host '== Environment =='
  # The Android scripts read unset variables, which strict mode refuses.
  Set-StrictMode -Off
  . .\scripts\env-android.ps1 -Abi arm64_v8a

  Write-Host '== Build =='
  $build = 'build\android-test'
  Invoke-Native 'Configure' {
    cmake --preset android-release -B $build -DEPM_TEST_PROFILE=ON -DQT_ANDROID_DEPLOYMENT_TYPE=Release `
      '-DEPM_UPDATE_PUBLIC_KEY=' "-DEPM_SYNC_BASE_URL=$env:EPM_SYNC_BASE_URL"
  }
  Invoke-Native 'Build' { cmake --build $build --target apk --parallel }

  Write-Host '== Sign =='
  $unsigned = (Resolve-Path -LiteralPath "$build\apps\epm\android-build\epm_app.apk").Path
  $buildTools = Join-Path $env:ANDROID_SDK_ROOT 'build-tools\37.0.0'
  $badging = & (Join-Path $buildTools 'aapt2.exe') dump badging $unsigned
  if ($LASTEXITCODE -ne 0) { throw 'Could not read APK metadata.' }
  $package = $badging |
    Select-String "^package: name='org\.epasswordmanager\.app\.test'.*versionName='(\d+\.\d+\.\d+)'"
  if (-not $package) { throw 'Expected the test package.' }
  $version = $package.Matches[0].Groups[1].Value

  $output = 'out\android-test'
  if (Test-Path -LiteralPath $output) { Remove-Item -LiteralPath $output -Recurse -Force }
  New-Item -ItemType Directory -Path $output | Out-Null
  $apk = Join-Path $output "EPasswordManager-$version-android-arm64-test.apk"

  # A new key on every run: an installed test app must be removed before a newer one.
  $keys = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid())
  New-Item -ItemType Directory -Path $keys | Out-Null
  try {
    $store = Join-Path $keys 'debug.keystore'
    Invoke-Native 'Test key' {
      & (Join-Path $env:JAVA_HOME 'bin\keytool.exe') -genkeypair -keystore $store -storepass android `
        -alias androiddebugkey -keyalg RSA -keysize 3072 -validity 365 -dname 'CN=Android Debug,O=Android,C=US'
    }
    $signer = Join-Path $buildTools 'apksigner.bat'
    Invoke-Native 'Signing' {
      & $signer sign --ks $store --ks-pass pass:android --v4-signing-enabled false --out $apk $unsigned
    }
    Invoke-Native 'Signature check' { & $signer verify $apk }
  } finally {
    Remove-Item -LiteralPath $keys -Recurse -Force
  }
  Write-Host "Test APK: $apk"
  Write-Host "SHA-256: $((Get-FileHash -LiteralPath $apk -Algorithm SHA256).Hash.ToLowerInvariant())"
} finally {
  Pop-Location
}
