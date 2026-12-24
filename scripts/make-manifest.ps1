[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidatePattern('\A(0|[1-9][0-9]{0,3})\.(0|[1-9][0-9]{0,3})\.(0|[1-9][0-9]{0,3})\z')]
    [string]$Version,
    [string]$BaseUrl = "https://github.com/CatalinButacu/EPasswordManager/releases/download/v$Version",
    [string]$PackageDir = (Join-Path $PSScriptRoot '..\out\package'),
    [string]$Apk
)

$ErrorActionPreference = 'Stop'
$BaseUrl = $BaseUrl.TrimEnd('/')
$uri = $null
if ($BaseUrl -cmatch '[^!-~]' -or
    -not [Uri]::TryCreate($BaseUrl, [UriKind]::Absolute, [ref]$uri) -or
    $uri.Query -or $uri.Fragment -or
    ($BaseUrl -cnotmatch '^https://' -and
        ($BaseUrl -cnotmatch '^http://127\.0\.0\.1:[0-9]+(?:/|$)' -or $uri.Port -lt 1))) {
    throw 'BaseUrl must be an HTTPS base URL or an HTTP loopback URL with a port, without a query or fragment.'
}

function Get-PackageLines([string]$Platform, [System.IO.FileInfo]$File) {
    if ($File.Length -lt 1 -or $File.Length -gt 536870912) {
        throw "Package size out of range: $($File.FullName)"
    }

    $name = [Uri]::EscapeDataString($File.Name)
    $hash = (Get-FileHash -LiteralPath $File.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    "$Platform-url=$BaseUrl/$name"
    "$Platform-sha256=$hash"
    "$Platform-size=$($File.Length.ToString([Globalization.CultureInfo]::InvariantCulture))"
}

$directory = Get-Item -LiteralPath $PackageDir
$installers = @(Get-ChildItem -LiteralPath $directory.FullName -File -Filter '*.exe' |
    Where-Object Extension -EQ '.exe')
if ($installers.Count -ne 1) {
    throw "Expected exactly one Windows installer in $($directory.FullName); found $($installers.Count)."
}

$lines = @('product=EPasswordManager', "version=$Version")
$lines += Get-PackageLines 'windows' $installers[0]
if ($Apk) {
    $file = Get-Item -LiteralPath $Apk
    if ($file -isnot [System.IO.FileInfo] -or $file.Extension -ne '.apk') {
        throw "Expected an APK file: $Apk"
    }
    $lines += Get-PackageLines 'android' $file
}

$manifest = ($lines -join "`n") + "`n"
if ($manifest.Length -gt 4096) {
    throw 'The manifest exceeds 4096 bytes.'
}
[IO.File]::WriteAllText((Join-Path $directory.FullName 'manifest'), $manifest, [Text.UTF8Encoding]::new($false))
