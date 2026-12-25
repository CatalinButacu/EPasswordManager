#!/usr/bin/env bash
# Deploys the sync server to real AWS. The owner runs it in AWS CloudShell, next to the server zip.
#   bash aws-deploy.sh            create or update the server
#   bash aws-deploy.sh invite 3   make 3 sign-up invites
set -euo pipefail

name=epm-sync
free_units=25
zip="$(dirname "$0")/epm-sync-server.zip"
region="${AWS_REGION:?run this in AWS CloudShell, or set AWS_REGION}"
export AWS_PAGER=""

# ------------------------------------------------------------------------------------------------

make_invites() {
  local count="$1" code hash
  for _ in $(seq "$count"); do
    code=$(head -c 16 /dev/urandom | base32 | tr -d '=')
    hash=$(printf '%s' "$code" | sha256sum | cut -d' ' -f1)
    aws dynamodb put-item --table-name "$name" \
      --item "{\"pk\":{\"S\":\"invite#$hash\"},\"sk\":{\"S\":\"invite\"}}" \
      --condition-expression 'attribute_not_exists(pk)'
    printf '%s\n' "$code" | sed -E 's/(.{4})/\1-/g; s/-$//'
  done
}

# ------------------------------------------------------------------------------------------------

# Prints the free capacity that the other provisioned tables of this region leave.
spare_units() {
  local reads=0 writes=0 table used read write
  for table in $(aws dynamodb list-tables --query 'TableNames[]' --output text); do
    [ "$table" = "$name" ] && continue
    used=$(aws dynamodb describe-table --table-name "$table" --output text --query \
      '[sum([Table.ProvisionedThroughput.ReadCapacityUnits, sum(Table.GlobalSecondaryIndexes[].ProvisionedThroughput.ReadCapacityUnits || `[0]`)]),
        sum([Table.ProvisionedThroughput.WriteCapacityUnits, sum(Table.GlobalSecondaryIndexes[].ProvisionedThroughput.WriteCapacityUnits || `[0]`)])]')
    read -r read write <<<"$used"
    reads=$((reads + ${read%.*}))
    writes=$((writes + ${write%.*}))
  done
  local spare=$((free_units - (reads > writes ? reads : writes)))
  printf '%s\n' "$spare"
}

# ------------------------------------------------------------------------------------------------

create_table() {
  if aws dynamodb describe-table --table-name "$name" >/dev/null 2>&1; then
    return
  fi
  local units
  units=$(spare_units)
  if [ "$units" -lt 5 ]; then
    echo "Stop: the other tables leave only $units free capacity units." >&2
    exit 1
  fi
  echo "Creating the table with $units read and $units write units."
  aws dynamodb create-table --table-name "$name" \
    --attribute-definitions AttributeName=pk,AttributeType=S AttributeName=sk,AttributeType=S \
    --key-schema AttributeName=pk,KeyType=HASH AttributeName=sk,KeyType=RANGE \
    --billing-mode PROVISIONED \
    --provisioned-throughput "ReadCapacityUnits=$units,WriteCapacityUnits=$units" >/dev/null
  aws dynamodb wait table-exists --table-name "$name"
  aws dynamodb update-time-to-live --table-name "$name" \
    --time-to-live-specification Enabled=true,AttributeName=ttl >/dev/null
}

# ------------------------------------------------------------------------------------------------

# The role may touch this one table and write to this one log group, nothing else.
create_role() {
  local account="$1" table_arn log_arn
  table_arn="arn:aws:dynamodb:$region:$account:table/$name"
  log_arn="arn:aws:logs:$region:$account:log-group:/aws/lambda/$name:*"
  if ! aws iam get-role --role-name "$name-$region" >/dev/null 2>&1; then
    aws iam create-role --role-name "$name-$region" --assume-role-policy-document \
      '{"Version":"2012-10-17","Statement":[{"Effect":"Allow","Principal":{"Service":"lambda.amazonaws.com"},"Action":"sts:AssumeRole"}]}' >/dev/null
    sleep 15
  fi
  aws iam put-role-policy --role-name "$name-$region" --policy-name "$name" --policy-document \
    "{\"Version\":\"2012-10-17\",\"Statement\":[
      {\"Effect\":\"Allow\",\"Resource\":\"$table_arn\",\"Action\":[\"dynamodb:GetItem\",\"dynamodb:PutItem\",
       \"dynamodb:UpdateItem\",\"dynamodb:DeleteItem\",\"dynamodb:Query\",\"dynamodb:ConditionCheckItem\"]},
      {\"Effect\":\"Allow\",\"Resource\":\"$log_arn\",\"Action\":[\"logs:CreateLogStream\",\"logs:PutLogEvents\"]}]}"
}

# ------------------------------------------------------------------------------------------------

create_log_group() {
  aws logs create-log-group --log-group-name "/aws/lambda/$name" 2>/dev/null || true
  aws logs put-retention-policy --log-group-name "/aws/lambda/$name" --retention-in-days 1
}

# ------------------------------------------------------------------------------------------------

# An existing function is updated in place: its address is built into the apps.
deploy_function() {
  local account="$1"
  if aws lambda get-function --function-name "$name" >/dev/null 2>&1; then
    aws lambda update-function-code --function-name "$name" --zip-file "fileb://$zip" >/dev/null
    aws lambda wait function-updated-v2 --function-name "$name"
    return
  fi
  aws lambda create-function --function-name "$name" --runtime provided.al2023 --handler bootstrap \
    --architectures x86_64 --memory-size 128 --timeout 10 \
    --role "arn:aws:iam::$account:role/$name-$region" \
    --environment "Variables={EPM_TABLE=$name}" --zip-file "fileb://$zip" >/dev/null
  aws lambda wait function-active-v2 --function-name "$name"
}

# ------------------------------------------------------------------------------------------------

# Anyone can reach the address; the server itself checks the signature of each request.
create_url() {
  if ! aws lambda get-function-url-config --function-name "$name" >/dev/null 2>&1; then
    aws lambda create-function-url-config --function-name "$name" --auth-type NONE >/dev/null
  fi
  aws lambda add-permission --function-name "$name" --statement-id public-url --principal '*' \
    --action lambda:InvokeFunctionUrl --function-url-auth-type NONE >/dev/null 2>&1 || true
  aws lambda add-permission --function-name "$name" --statement-id public-invoke --principal '*' \
    --action lambda:InvokeFunction --invoked-via-function-url >/dev/null 2>&1 || true
}

# ------------------------------------------------------------------------------------------------

# An unknown device makes the server read the database, so "device" proves the whole path.
check_url() {
  local url answer
  url=$(aws lambda get-function-url-config --function-name "$name" --query FunctionUrl --output text)
  sleep 5
  answer=$(curl -s -w ' %{http_code}' "${url}v1/vault" \
    -H 'X-EPM-Account: probe' -H 'X-EPM-Device: probe')
  echo "Check answer: $answer"
  case "$answer" in
    *'"device"'*' 401') echo "OK. Server address: ${url%/}" ;;
    *) echo "The check failed. Send the check answer to the assistant." >&2; exit 1 ;;
  esac
}

# ------------------------------------------------------------------------------------------------

case "${1:-deploy}" in
  invite) make_invites "${2:-1}" ;;
  deploy)
    [ -f "$zip" ] || { echo "Upload epm-sync-server.zip next to this script." >&2; exit 1; }
    account=$(aws sts get-caller-identity --query Account --output text)
    create_table
    create_role "$account"
    create_log_group
    deploy_function "$account"
    create_url
    check_url
    ;;
  *) echo "Use: bash aws-deploy.sh [deploy | invite <count>]" >&2; exit 1 ;;
esac
