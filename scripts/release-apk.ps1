[CmdletBinding()]
param(
  [Parameter(Mandatory)]
  [string]$Keystore,
  [string]$PackageDir = (Join-Path $PSScriptRoot '..\out\package')
)

$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($env:EPM_UPDATE_PUBLIC_KEY)) {
  throw 'Set EPM_UPDATE_PUBLIC_KEY before building a release APK.'
}
if ($env:EPM_SYNC_BASE_URL -cnotmatch '^https://') {
  throw 'Set EPM_SYNC_BASE_URL to the https address of the sync server before building a release APK.'
}

$store = Get-Item -LiteralPath $Keystore
if ($store -isnot [IO.FileInfo] -or $store.Name -ieq 'debug.keystore') {
  throw 'Pass a release keystore, not the Android debug keystore.'
}

Push-Location (Split-Path -Parent $PSScriptRoot)
try {
  . (Join-Path $PSScriptRoot 'env-android.ps1') -Abi arm64_v8a
  $buildTools = Get-ChildItem (Join-Path $env:ANDROID_SDK_ROOT 'build-tools') -Directory |
    Where-Object { $_.Name -match '^\d+\.\d+\.\d+$' } |
    Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
  if (-not $buildTools) { throw 'Android SDK Build Tools not found.' }
  $signer = Join-Path $buildTools.FullName 'apksigner.bat'
  $aapt2 = Join-Path $buildTools.FullName 'aapt2.exe'

  cmake --preset android-release -DEPM_TEST_PROFILE=OFF -DQT_ANDROID_DEPLOYMENT_TYPE=Release `
    "-DEPM_UPDATE_PUBLIC_KEY=$env:EPM_UPDATE_PUBLIC_KEY" "-DEPM_SYNC_BASE_URL=$env:EPM_SYNC_BASE_URL"
  if ($LASTEXITCODE -ne 0) { throw 'Android Release configure failed.' }
  cmake --build --preset android-release --target apk
  if ($LASTEXITCODE -ne 0) { throw 'Android Release APK build failed.' }

  $unsigned = (Resolve-Path -LiteralPath 'build\android\Release\apps\epm\android-build\epm_app.apk').Path
  $badging = & $aapt2 dump badging $unsigned
  if ($LASTEXITCODE -ne 0) { throw 'Could not read APK metadata.' }
  $package = $badging | Select-String "^package: name='org\.epasswordmanager\.app'.*versionName='(\d+\.\d+\.\d+)'"
  if (-not $package -or $badging -notcontains "native-code: 'arm64-v8a'") {
    throw 'Expected an arm64-only production APK with a major.minor.patch version.'
  }
  $version = $package.Matches[0].Groups[1].Value

  $output = New-Item -ItemType Directory -Path $PackageDir -Force
  $apk = Join-Path $output.FullName "EPasswordManager-$version-android-arm64.apk"
  $temporary = Join-Path $output.FullName "$([guid]::NewGuid()).apk"
  try {
    & $signer sign --ks $store.FullName --v4-signing-enabled false --out $temporary $unsigned
    if ($LASTEXITCODE -ne 0) { throw 'APK signing failed.' }
    $certs = & $signer verify --verbose --print-certs $temporary
    if ($LASTEXITCODE -ne 0) { throw 'APK signature verification failed.' }
    if ($certs -match 'certificate DN:.*\bCN\s*=\s*Android Debug(?:,|\s*$)') {
      throw 'The Android debug certificate cannot sign a release APK.'
    }
    Move-Item -LiteralPath $temporary -Destination $apk -Force
  } finally {
    if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary }
  }

  $manifestScript = Join-Path $PSScriptRoot 'make-manifest.ps1'
  Write-Host "Signed and verified: $apk"
  Write-Host "& '$($manifestScript.Replace("'", "''"))' -Version $version -PackageDir '$($output.FullName.Replace("'", "''"))' -Apk '$($apk.Replace("'", "''"))'"
} finally {
  Pop-Location
}
