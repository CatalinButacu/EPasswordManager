param([switch]$Fix)

$projectRoot = Split-Path -Parent $PSScriptRoot
$clangTidy = Join-Path $projectRoot '.venv\Scripts\clang-tidy.exe'
if (-not (Test-Path $clangTidy)) { throw 'clang-tidy not found. Run: .venv\Scripts\python -m pip install clang-tidy==22.1.8' }

$buildDir = Join-Path $projectRoot 'build\windows\Debug'
if (-not (Test-Path (Join-Path $buildDir 'compile_commands.json'))) {
  throw 'compile_commands.json not found. Run: cmake --preset windows-debug'
}

Push-Location $projectRoot
try {
  $files = git ls-files --cached --others --exclude-standard -- '*.cpp'
  $arguments = @('-p', $buildDir, '--quiet')
  if ($Fix) { $arguments += '--fix-errors' }
  & $clangTidy @arguments $files
  $result = $LASTEXITCODE
}
finally {
  Pop-Location
}
exit $result
