param([switch]$Fix, [switch]$Audit)

$projectRoot = Split-Path -Parent $PSScriptRoot
$cmake = Join-Path $projectRoot '.venv\Scripts\cmake.exe'
$clangTidy = Join-Path $projectRoot 'tools\llvm\bin\clang-tidy.exe'
if (-not (Test-Path $cmake)) { throw 'CMake 4.5 not found. Run: .venv\Scripts\python -m pip install cmake==4.5.1' }
if (-not (Test-Path $clangTidy)) { throw 'LLVM not found. Unpack LLVM 22.1.8 into tools\llvm' }

Push-Location $projectRoot
try {
  & $cmake --preset checks | Out-Null
  if ($LASTEXITCODE -ne 0) { throw 'configure of the checks build failed' }
  & $cmake --build --preset checks | Out-Null
  if ($LASTEXITCODE -ne 0) { throw 'build of the checks build failed' }

  $arguments = @('scripts\check-style.py', '--clang-tidy', $clangTidy)
  if ($Audit) { $arguments += '--audit' }
  if ($Fix) { $arguments += '--fix' }
  & python @arguments
  $result = $LASTEXITCODE
}
finally {
  Pop-Location
}
exit $result
