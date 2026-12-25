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
  # The pinned aqtinstall source archive has no Git history to take its version from.
  $env:SETUPTOOLS_SCM_PRETEND_VERSION = '3.3.1.dev0'
  Invoke-Native 'Python tools: pip install' {
    & $python -m pip install --disable-pip-version-check --only-binary=:all: --require-hashes -r scripts\ci-requirements.txt
  }
}

# ftp.icm.edu.pl answers aqt with "403 Forbidden", so add it to the blocked mirrors.
# Checksums still come from download.qt.io.
function New-AqtSettings {
  $source = '.\tools\ci-venv\Lib\site-packages\aqt\settings.ini'
  $target = 'tools\aqt.ini'
  (Get-Content -LiteralPath $source) -replace '^(blacklist\s*:.*)$', "`$1`n    https://ftp.icm.edu.pl" |
    Set-Content -LiteralPath $target -Encoding ascii
  return $target
}

function Initialize-Qt {
  param([string]$Path)

  Write-Host '== Qt =='
  if (-not $Path) {
    $Path = 'tools\qt\6.12.1\msvc2022_64'
    $done = 'tools\qt\installed-6.12.1.txt'
    for ($attempt = 1; -not (Test-Path -LiteralPath $done -PathType Leaf); $attempt++) {
      # Remove only this kit: tools\qt also holds the Android kits.
      if (Test-Path -LiteralPath $Path) { Remove-Item -LiteralPath $Path -Recurse -Force }
      try {
        Invoke-Native "Qt: aqt install-qt (attempt $attempt)" {
          & .\tools\ci-venv\Scripts\aqt.exe -c (New-AqtSettings) install-qt windows desktop 6.12.1 win64_msvc2022_64 `
            --outputdir tools\qt --timeout 60
        }
        Set-Content -LiteralPath $done -Value 'Qt 6.12.1 win64_msvc2022_64' -Encoding ascii
      } catch {
        if ($attempt -ge 3) { throw }
        Write-Host $_.Exception.Message
      }
    }
  }
  $env:EPM_QT_DESKTOP = (Resolve-Path -LiteralPath $Path).ProviderPath
}

# Inno Setup builds the Windows installer. It is installed in portable mode: no registry entry, no admin rights.
function Initialize-InnoSetup {
  Write-Host '== Inno Setup =='
  if (Test-Path -LiteralPath 'tools\innosetup\ISCC.exe' -PathType Leaf) { return }
  $download = Join-Path ([System.IO.Path]::GetTempPath()) ([System.Guid]::NewGuid())
  New-Item -ItemType Directory -Path $download | Out-Null
  $setup = Join-Path $download 'innosetup-7.1.1-x64.exe'
  Invoke-WebRequest -UseBasicParsing -OutFile $setup `
    -Uri 'https://github.com/jrsoftware/issrc/releases/download/is-7_1_1/innosetup-7.1.1-x64.exe'
  $hash = (Get-FileHash -LiteralPath $setup -Algorithm SHA256).Hash.ToLowerInvariant()
  if ($hash -ne '8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0') {
    throw "Inno Setup download has the wrong SHA-256: $hash"
  }
  $target = Join-Path (Get-Location).Path 'tools\innosetup'
  $process = Start-Process -FilePath $setup -Wait -PassThru -ArgumentList '/PORTABLE=1', '/VERYSILENT',
    '/SUPPRESSMSGBOXES', '/CURRENTUSER', '/NORESTART', "/DIR=`"$target`""
  if ($process.ExitCode -ne 0) { throw "Inno Setup failed (exit $($process.ExitCode))." }
  Remove-Item -LiteralPath $download -Recurse -Force
}

function Write-Checksums {
  Write-Host '== SHA-256 =='
  $packageDir = 'out\package'
  if (-not (Test-Path -LiteralPath $packageDir -PathType Container)) {
    throw 'No package found in out/package.'
  }
  $packages = Get-ChildItem -LiteralPath $packageDir -File | Where-Object Extension -in '.zip', '.exe' |
    Sort-Object Name
  if (@($packages | Where-Object Extension -eq '.exe').Count -ne 1) { throw 'Expected one installer in out/package.' }
  $sums = foreach ($zip in $packages) {
    $hash = (Get-FileHash -LiteralPath $zip.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $($zip.Name)"
  }
  $sums | Set-Content -LiteralPath (Join-Path $packageDir 'SHA256SUMS.txt') -Encoding ascii
  $sums | Write-Output
}

Write-Host '== Project root =='
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
  Write-Host '== C++ style =='
  Invoke-Native 'C++ style' { python scripts\check-style.py }

  Initialize-PythonTools
  Initialize-Qt -Path $QtDir
  Initialize-InnoSetup

  Write-Host '== Environment =='
  . .\scripts\env.ps1

  Write-Host '== Build and test =='
  # A tagged build is a release. Without the key it could never update itself.
  if ($env:GITHUB_REF_TYPE -eq 'tag' -and [string]::IsNullOrWhiteSpace($env:EPM_UPDATE_PUBLIC_KEY)) {
    throw 'A tagged build needs EPM_UPDATE_PUBLIC_KEY (repository variable).'
  }
  if ($env:GITHUB_REF_TYPE -eq 'tag' -and [string]::IsNullOrWhiteSpace($env:EPM_SYNC_BASE_URL)) {
    throw 'A tagged build needs EPM_SYNC_BASE_URL (repository variable).'
  }
  Invoke-Native 'Build and test' { cmake --workflow --preset windows-release }

  Write-Host '== Package =='
  Invoke-Native 'Package' { cpack --config build\windows\Release\CPackConfig.cmake -B out\package }

  Write-Checksums
} finally {
  Pop-Location
}
