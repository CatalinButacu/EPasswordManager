# The JDK in tools\jdk, or the Java 21 of a GitHub runner.
function Get-JavaHome {
  $local = Join-Path (Split-Path -Parent $PSScriptRoot) 'tools\jdk'
  if (Test-Path -LiteralPath $local -PathType Container) {
    $jdk = Get-ChildItem -LiteralPath $local -Directory -Filter 'jdk-21*' | Select-Object -First 1
    if ($jdk) { return $jdk.FullName }
  }
  if ($env:JAVA_HOME_21_X64) { return $env:JAVA_HOME_21_X64 }
  throw 'Java 21 is missing in tools\jdk.'
}
