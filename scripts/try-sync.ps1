param(
  [switch]$LiveTest,
  [ValidatePattern('^https://')]
  [string]$Url,
  [string]$Invite,
  [ValidateRange(1, 65535)]
  [int]$Port = 8765
)

$ErrorActionPreference = 'Stop'
if ($Url -and $LiveTest -and -not $Invite) { throw 'With -Url, -LiveTest also needs -Invite <code>.' }
$root = Split-Path -Parent $PSScriptRoot
$build = 'build\windows\TestProfile'
$proxy = $null
$originalPath = $env:PATH
$originalData = $env:EPM_DATA_DIR
$originalSync = $env:EPM_SYNC_BASE_URL
$originalTestUrl = $env:EPM_LIVE_SYNC_URL
$originalTestInvite = $env:EPM_LIVE_SYNC_INVITE

function Test-ProxyPort {
  $socket = [Net.Sockets.TcpClient]::new()
  try {
    $socket.Connect('127.0.0.1', $Port)
    return $true
  }
  catch [Net.Sockets.SocketException] {
    return $false
  }
  finally {
    $socket.Dispose()
  }
}

function Get-FunctionHost {
  $lines = @(& curl.exe --silent --show-error --noproxy '*' --max-time 5 `
    --aws-sigv4 'aws:amz:us-east-1:lambda' --user 'test:test' `
    --write-out '\n%{http_code}' 'http://127.0.0.1:4566/2021-10-31/functions/epm-sync/url')
  if ($LASTEXITCODE -ne 0 -or $lines.Count -eq 0) {
    throw 'Cannot reach floci at 127.0.0.1:4566. Start the local emulator first.'
  }
  if ($lines[-1] -eq '404') {
    throw 'The epm-sync function URL is missing. Run scripts\sync-server.ps1 deploy-local first.'
  }
  if ($lines[-1] -ne '200') {
    throw "Local floci returned HTTP $($lines[-1]) when looking up the epm-sync function URL."
  }
  $config = ($lines[0..($lines.Count - 2)] -join "`n") | ConvertFrom-Json
  $url = [Uri]$config.FunctionUrl
  if (-not $url.IsAbsoluteUri -or -not $url.Authority) {
    throw 'Local floci did not return a valid epm-sync function URL.'
  }
  return $url.Authority
}

Push-Location $root
try {
  if (-not $env:DevEnvDir -or -not $env:EPM_QT_DESKTOP -or -not $env:VCPKG_ROOT) {
    . "$PSScriptRoot\env.ps1"
  }
  $env:PATH = "$(Join-Path $env:EPM_QT_DESKTOP 'bin');$env:PATH"
  & cmake --preset windows-debug -B $build -DEPM_TEST_PROFILE=ON
  if ($LASTEXITCODE -ne 0) { throw 'Could not configure the test profile.' }
  & cmake --build $build
  if ($LASTEXITCODE -ne 0) { throw 'Could not build the test profile.' }

  if ($Url) {
    $env:EPM_SYNC_BASE_URL = $Url.TrimEnd('/')
    $inviteCode = $Invite
  }
  else {
    $functionHost = Get-FunctionHost
    if (Test-ProxyPort) { throw "Proxy port $Port is in use; choose a different -Port." }
    $python = (Get-Command python -CommandType Application | Select-Object -First 1).Source
    $proxy = Start-Process -FilePath $python -ArgumentList "`"$PSScriptRoot\sync-proxy.py`" $Port $functionHost" `
      -NoNewWindow -PassThru
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    while (-not (Test-ProxyPort)) {
      if ($proxy.HasExited -or $deadline.Elapsed.TotalSeconds -gt 5) {
        throw "The local sync proxy did not start on port $Port."
      }
      Start-Sleep -Milliseconds 100
    }
    if ($proxy.HasExited) { throw 'The local sync proxy exited during startup.' }

    $env:EPM_SYNC_BASE_URL = "http://127.0.0.1:$Port"
    $inviteCode = & "$PSScriptRoot\sync-server.ps1" invite
    if ($LASTEXITCODE -ne 0 -or -not $inviteCode) { throw 'Could not get a local sync invite.' }
  }

  if ($LiveTest) {
    $env:EPM_LIVE_SYNC_URL = $env:EPM_SYNC_BASE_URL
    $env:EPM_LIVE_SYNC_INVITE = $inviteCode
    & ctest --test-dir $build -R '^app\.live two-device sync$' --no-tests=error --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw 'The live two-device sync test failed.' }
    return
  }

  $run = [Guid]::NewGuid().ToString('N')
  $app = Join-Path $root "$build\apps\epm\EPasswordManager.exe"
  $env:EPM_DATA_DIR = Join-Path $root "build\try-sync\a\$run"
  Write-Host "Window A profile: $env:EPM_DATA_DIR"
  $first = Start-Process -FilePath $app -PassThru
  $env:EPM_DATA_DIR = Join-Path $root "build\try-sync\b\$run"
  Write-Host "Window B profile: $env:EPM_DATA_DIR"
  $second = Start-Process -FilePath $app -PassThru
  if ($Url) {
    Write-Host 'Make an invite in AWS CloudShell: bash aws-deploy.sh invite 1'
  }
  else {
    Write-Host "Local single-use invite: $inviteCode"
  }
  Write-Host 'In A: Create a vault, open Sync, create a sync account with the invite, and set up the authenticator.'
  Write-Host 'Save the recovery code, add an entry, then use Sync now and Add a device to get a pairing code.'
  Write-Host 'In B: Choose Add this device to my account. Enter the pairing code and a fresh authenticator code.'
  Write-Host 'Unlock with the same master password. Edit entries in both windows, then use Sync now in each.'
  Write-Host 'In A: Remove B, try Sync now in B, then Delete sync account in A. Close both windows to stop the proxy.'
  $first.WaitForExit()
  $second.WaitForExit()
}
finally {
  if ($proxy -and -not $proxy.HasExited) { Stop-Process -Id $proxy.Id }
  $env:PATH = $originalPath
  $env:EPM_DATA_DIR = $originalData
  $env:EPM_SYNC_BASE_URL = $originalSync
  $env:EPM_LIVE_SYNC_URL = $originalTestUrl
  $env:EPM_LIVE_SYNC_INVITE = $originalTestInvite
  Pop-Location
}
