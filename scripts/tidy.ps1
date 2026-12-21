param([switch]$Fix)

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

  $commands = Get-Content 'build\checks\compile_commands.json' -Raw | ConvertFrom-Json
  $compiled = $commands | ForEach-Object { $_ } | ForEach-Object { [System.IO.Path]::GetFullPath($_.file) }
  $files = git ls-files --cached --others --exclude-standard -- '*.cpp' '*.cppm' |
    Where-Object { $compiled -contains [System.IO.Path]::GetFullPath((Join-Path $projectRoot $_)) }
  if (-not $files) { throw 'no compiled source files found for clang-tidy' }
  $arguments = @('-p', 'build\checks', '--quiet')
  if ($Fix) { $arguments += '--fix-errors' }
  & $clangTidy @arguments $files
  $result = $LASTEXITCODE
}
finally {
  Pop-Location
}
exit $result
