# Shared by ci.ps1 and ci-android.ps1. Dot-source it from the project root.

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

# The marker file is written last, so a kit without it is incomplete and is installed again.
function Install-QtKit {
  param([string]$Path, [string]$Marker, [string[]]$Kit)

  for ($attempt = 1; -not (Test-Path -LiteralPath $Marker -PathType Leaf); $attempt++) {
    # Remove only this kit: tools\qt also holds the other kits.
    if (Test-Path -LiteralPath $Path) { Remove-Item -LiteralPath $Path -Recurse -Force }
    try {
      Invoke-Native "Qt: aqt install-qt (attempt $attempt)" {
        & .\tools\ci-venv\Scripts\aqt.exe -c (New-AqtSettings) install-qt @Kit --outputdir tools\qt --timeout 60
      }
      Set-Content -LiteralPath $Marker -Value ($Kit -join ' ') -Encoding ascii
    } catch {
      if ($attempt -ge 3) { throw }
      Write-Host $_.Exception.Message
    }
  }
}

function Initialize-DesktopQt {
  param([string]$Path)

  Write-Host '== Qt =='
  if (-not $Path) {
    $Path = 'tools\qt\6.12.1\msvc2022_64'
    Install-QtKit -Path $Path -Marker 'tools\qt\installed-6.12.1.txt' `
      -Kit 'windows', 'desktop', '6.12.1', 'win64_msvc2022_64'
  }
  $env:EPM_QT_DESKTOP = (Resolve-Path -LiteralPath $Path).ProviderPath
}
