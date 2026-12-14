$projectRoot = Split-Path -Parent $PSScriptRoot
$clangFormat = (Get-Command clang-format -ErrorAction SilentlyContinue).Source
if (-not $clangFormat) { throw 'clang-format not found. Run scripts\env.ps1 first.' }

Push-Location $projectRoot
try {
  $files = git ls-files --cached --others --exclude-standard -- '*.hpp' '*.cpp' '*.cppm'
  if ($files) { & $clangFormat -i --style=file $files }
  Write-Host "Formatted $(@($files).Count) files with $(& $clangFormat --version)"
}
finally {
  Pop-Location
}
