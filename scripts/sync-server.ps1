param(
  [Parameter(Mandatory = $true, Position = 0)]
  [ValidateSet('image', 'build', 'test', 'deploy-local', 'e2e', 'invite', 'load')]
  [string]$Action,

  [ValidateRange(1, 2147483647)]
  [int]$Count = $(if ($Action -eq 'load') { 1000 } else { 1 })
)

$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $PSScriptRoot

function New-LocalInvite([int]$Amount) {
  $alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567'
  $random = [Security.Cryptography.RandomNumberGenerator]::Create()
  $sha = [Security.Cryptography.SHA256]::Create()
  try {
    for ($i = 0; $i -lt $Amount; $i++) {
      $bytes = New-Object byte[] 16
      $random.GetBytes($bytes)
      $code = New-Object Text.StringBuilder
      $bits = 0
      $buffer = 0
      foreach ($byte in $bytes) {
        $buffer = ($buffer -shl 8) -bor $byte
        $bits += 8
        while ($bits -ge 5) {
          $bits -= 5
          [void]$code.Append($alphabet[($buffer -shr $bits) -band 31])
        }
        $buffer = $buffer -band ((1 -shl $bits) - 1)
      }
      if ($bits -gt 0) {
        [void]$code.Append($alphabet[$buffer -shl (5 - $bits)])
      }

      $normalized = $code.ToString()
      $digest = $sha.ComputeHash([Text.Encoding]::ASCII.GetBytes($normalized))
      $hash = [BitConverter]::ToString($digest).Replace('-', '').ToLowerInvariant()
      podman run --rm --pull=never --network container:floci -e AWS_ACCESS_KEY_ID=test -e AWS_SECRET_ACCESS_KEY=test `
        -e AWS_EC2_METADATA_DISABLED=true docker.io/amazon/aws-cli:latest `
        --endpoint-url http://127.0.0.1:4566 --region us-east-1 dynamodb put-item --table-name epm-sync `
        --item "pk={S=invite#$hash},sk={S=invite}" --condition-expression 'attribute_not_exists(pk)' | Out-Null
      if ($LASTEXITCODE -ne 0) {
        throw 'Failed to store an invite in the local floci table.'
      }
      $normalized -replace '(.{4})(?=.)', '$1-'
    }
  }
  finally {
    $sha.Dispose()
    $random.Dispose()
  }
}

function Get-LocalFunctionHost {
  $url = podman run --rm --network container:floci -e AWS_ACCESS_KEY_ID=test -e AWS_SECRET_ACCESS_KEY=test `
    docker.io/amazon/aws-cli:latest --endpoint-url http://127.0.0.1:4566 --region us-east-1 `
    lambda get-function-url-config --function-name epm-sync --query FunctionUrl --output text
  if ($LASTEXITCODE -ne 0 -or -not $url) {
    throw 'Failed to read the function URL from local floci.'
  }
  ([Uri]$url.Trim()).Authority
}

Push-Location $root
try {
  switch ($Action) {
    'image' {
      podman build -t epm-sync-build -f deploy\sync-server\Containerfile deploy\sync-server
    }
    'build' {
      $cache = Join-Path $root 'tools\vcpkg\cache-linux'
      New-Item -ItemType Directory -Force -Path $cache | Out-Null
      podman run --rm -v "${root}:/src" -v "${cache}:/cache" -e VCPKG_DEFAULT_BINARY_CACHE=/cache `
        -w /src epm-sync-build sh -c 'cmake --preset linux-sync-server && cmake --build --preset linux-sync-server'
    }
    'test' {
      podman run --rm --network container:floci -v "${root}:/src" -w /src `
        -e EPM_DYNAMODB_ENDPOINT=http://127.0.0.1:4566 -e AWS_ACCESS_KEY_ID=test `
        -e AWS_SECRET_ACCESS_KEY=test -e AWS_REGION=us-east-1 `
        epm-sync-build ctest --preset linux-sync-server --output-on-failure
    }
    'deploy-local' {
      podman run --rm --network container:floci -v "${root}:/src" -e AWS_ACCESS_KEY_ID=test `
        -e AWS_SECRET_ACCESS_KEY=test --entrypoint sh docker.io/amazon/aws-cli:latest /src/deploy/sync-server/floci-deploy.sh
    }
    'invite' {
      New-LocalInvite $Count
    }
    'e2e' {
      $hostName = Get-LocalFunctionHost
      $invites = @(New-LocalInvite 1) -join ','
      podman run --rm --network container:floci -v "${root}:/src" -e "URL_HOST=$hostName" `
        -e "EPM_INVITES=$invites" `
        docker.io/library/python:3.13-slim sh -c 'pip install -q pynacl && python -B /src/deploy/sync-server/e2e_test.py'
    }
    'load' {
      $hostName = Get-LocalFunctionHost
      podman run --rm --network container:floci -v "${root}:/src" -e "URL_HOST=$hostName" `
        docker.io/library/python:3.13-slim sh -c `
        'pip install -q pynacl boto3 && python -B /src/deploy/sync-server/load_test.py --accounts "$1"' load $Count
    }
  }
  exit $LASTEXITCODE
}
finally {
  Pop-Location
}
