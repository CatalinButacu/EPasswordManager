param([switch]$Fix)

$projectRoot = Split-Path -Parent $PSScriptRoot
$clangTidy = (Get-Command clang-tidy -ErrorAction SilentlyContinue).Source
if (-not $clangTidy) { throw 'clang-tidy not found. Run scripts\env.ps1 first.' }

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
