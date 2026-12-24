param(
  [Parameter(Mandatory = $true, Position = 0)]
  [ValidateSet('image', 'build', 'test', 'deploy-local', 'e2e')]
  [string]$Action
)

$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $PSScriptRoot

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
    'e2e' {
      $url = podman run --rm --network container:floci -e AWS_ACCESS_KEY_ID=test -e AWS_SECRET_ACCESS_KEY=test `
        docker.io/amazon/aws-cli:latest --endpoint-url http://127.0.0.1:4566 --region us-east-1 `
        lambda get-function-url-config --function-name epm-sync --query FunctionUrl --output text
      $hostName = ([Uri]$url.Trim()).Authority
      podman run --rm --network container:floci -v "${root}:/src" -e "URL_HOST=$hostName" `
        docker.io/library/python:3.13-slim sh -c 'pip install -q pynacl && python /src/deploy/sync-server/e2e_test.py'
    }
  }
  exit $LASTEXITCODE
}
finally {
  Pop-Location
}
