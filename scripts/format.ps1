$projectRoot = Split-Path -Parent $PSScriptRoot
$clangFormat = (Get-Command clang-format -ErrorAction SilentlyContinue).Source
if (-not $clangFormat) { throw 'clang-format not found. Run scripts\env.ps1 first.' }

Push-Location $projectRoot
try {
  $files = git ls-files --cached --others --exclude-standard -- '*.hpp' '*.cpp' '*.cppm'
  if ($LASTEXITCODE -ne 0) { throw 'could not list C++ files' }
  $todo = Get-Content scripts\style-todo.txt -ErrorAction Stop
  $files = $files | Where-Object { $_ -notin $todo -and (Test-Path -LiteralPath $_ -PathType Leaf) }
  if ($files) {
    & $clangFormat -i --style=file $files
    if ($LASTEXITCODE -ne 0) { throw 'clang-format failed' }
  }
  Write-Host "Formatted $(@($files).Count) files with $(& $clangFormat --version)"
}
finally {
  Pop-Location
}
