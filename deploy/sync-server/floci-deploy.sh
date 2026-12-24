# Deploys the sync server zip to the local floci emulator (never to real AWS: the endpoint is fixed to floci).
set -e
aws() { command aws --endpoint-url http://127.0.0.1:4566 --region us-east-1 "$@"; }
if table_status=$(aws dynamodb create-table --table-name epm-sync \
  --attribute-definitions AttributeName=pk,AttributeType=S AttributeName=sk,AttributeType=S \
  --key-schema AttributeName=pk,KeyType=HASH AttributeName=sk,KeyType=RANGE \
  --billing-mode PROVISIONED --provisioned-throughput ReadCapacityUnits=25,WriteCapacityUnits=25 \
  --query TableDescription.TableStatus --output text 2>&1); then
  printf '%s\n' "$table_status"
else
  case "$table_status" in
    *ResourceInUseException*) echo "table exists" ;;
    *) printf '%s\n' "$table_status" >&2; exit 1 ;;
  esac
fi
aws lambda delete-function --function-name epm-sync >/dev/null 2>&1 || true
aws lambda create-function --function-name epm-sync --runtime provided.al2023 --handler bootstrap \
  --role arn:aws:iam::000000000000:role/epm-sync --memory-size 128 --timeout 10 \
  --environment "Variables={EPM_TABLE=epm-sync}" \
  --zip-file fileb:///src/build/linux-sync-server/apps/epm-sync-server/epm-sync-server.zip \
  --query State --output text
aws lambda wait function-active-v2 --function-name epm-sync || true
aws lambda create-function-url-config --function-name epm-sync --auth-type NONE --query FunctionUrl --output text
