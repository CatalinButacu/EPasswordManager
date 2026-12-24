# Build, test, and package the Windows release.
param(
  [ValidateNotNullOrEmpty()]
  [string]$QtDir
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3
$PSNativeCommandUseErrorActionPreference = $false

function Invoke-Native {
  param([string]$Step, [scriptblock]$Command)

  $previous = $ErrorActionPreference
  $ErrorActionPreference = 'Continue'
  try {
    & $Command 2>&1 | ForEach-Object { "$_" }
  } finally {
    $ErrorActionPreference = $previous
  }
  if ($LASTEXITCODE -ne 0) { throw "${Step} failed (exit $LASTEXITCODE)." }
}

function Initialize-PythonTools {
  Write-Host '== Python tools =='
  $python = '.\tools\ci-venv\Scripts\python.exe'
  if (-not (Test-Path -LiteralPath $python -PathType Leaf)) {
    Invoke-Native 'Python tools: venv' { python -m venv tools\ci-venv }
  }
  Invoke-Native 'Python tools: pip install' {
    & $python -m pip install --disable-pip-version-check --only-binary=:all: --require-hashes -r scripts\ci-requirements.txt
  }
}

function Initialize-Qt {
  param([string]$Path)

  Write-Host '== Qt =='
  if (-not $Path) {
    $Path = 'tools\qt\6.8.0\msvc2022_64'
    $done = 'tools\qt\installed-6.8.0.txt'
    for ($attempt = 1; -not (Test-Path -LiteralPath $done -PathType Leaf); $attempt++) {
      if (Test-Path -LiteralPath 'tools\qt') { Remove-Item -LiteralPath 'tools\qt' -Recurse -Force }
      try {
        Invoke-Native "Qt: aqt install-qt (attempt $attempt)" {
          & .\tools\ci-venv\Scripts\aqt.exe install-qt windows desktop 6.8.0 win64_msvc2022_64 `
            --outputdir tools\qt --base https://download.qt.io/ --timeout 60
        }
        Set-Content -LiteralPath $done -Value 'Qt 6.8.0 win64_msvc2022_64' -Encoding ascii
      } catch {
        if ($attempt -ge 3) { throw }
        Write-Host $_.Exception.Message
      }
    }
  }
  $env:EPM_QT_DESKTOP = (Resolve-Path -LiteralPath $Path).ProviderPath
}

function Write-Checksums {
  Write-Host '== SHA-256 =='
  $packageDir = 'out\package'
  if (-not (Test-Path -LiteralPath $packageDir -PathType Container)) {
    throw 'No ZIP found in out/package.'
  }
  $zips = Get-ChildItem -LiteralPath $packageDir -Filter '*.zip' -File | Sort-Object Name
  if (-not $zips) { throw 'No ZIP found in out/package.' }
  $sums = foreach ($zip in $zips) {
    $hash = (Get-FileHash -LiteralPath $zip.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $($zip.Name)"
  }
  $sums | Set-Content -LiteralPath (Join-Path $packageDir 'SHA256SUMS.txt') -Encoding ascii
  $sums | Write-Output
}

Write-Host '== Project root =='
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
  Initialize-PythonTools
  Initialize-Qt -Path $QtDir

  Write-Host '== Environment =='
  . .\scripts\env.ps1

  Write-Host '== Build and test =='
  Invoke-Native 'Build and test' { cmake --workflow --preset windows-release }

  Write-Host '== Package =='
  Invoke-Native 'Package' { cpack --config build\windows\Release\CPackConfig.cmake -B out\package }

  Write-Checksums
} finally {
  Pop-Location
}
