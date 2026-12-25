import argparse
import base64
import hashlib
import json
import os
import re
import secrets
import sys
import time
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from threading import Lock

import boto3
from botocore.config import Config
from botocore.exceptions import BotoCoreError, ClientError
from nacl.signing import SigningKey

from sync_test_helpers import BASE, public_key, signed_request, totp

TABLE = "epm-sync"
MAX_BLOB_BYTES = 100 * 1024


class CheckFailed(Exception):
    pass


def require(condition, message):
    if not condition:
        raise CheckFailed(message)


def positive_int(text):
    value = int(text)
    if value < 1:
        raise argparse.ArgumentTypeError("must be positive")
    return value


class Device:
    def __init__(self, counts, lock, account=None):
        self.key = SigningKey.generate()
        self.counts = counts
        self.lock = lock
        self.account = account
        self.device = None
        self.timestamp = 0

    def request(self, method, path, expected, body=None):
        route = "/v1/vault/since/{revision}" if path.startswith("/v1/vault/since/") else path
        self.timestamp = max(int(time.time()), self.timestamp + 1)
        data = b"" if body is None else json.dumps(body).encode()
        status, response = signed_request(
            self.key, method, path, self.timestamp, data,
            self.account if self.device else None, self.device,
        )
        with self.lock:
            self.counts[method, route, status] += 1
        require(status == expected, f"{method} {route}: HTTP {status}, expected {expected}")
        if status == 204:
            require(not response, f"{method} {route}: unexpected response body")
            return None
        return json.loads(response)

    def register(self, path, body):
        response = self.request("POST", path, 201, {**body, "device_key": public_key(self.key)})
        account, device = response["account"], response["device"]
        require(re.fullmatch("[0-9a-f]{32}", account), "invalid account ID")
        require(re.fullmatch("[0-9a-f]{32}", device), "invalid device ID")
        require(self.account is None or self.account == account, "incorrect paired account")
        self.account, self.device = account, device

    def upload(self, base, blob, revision, status=200):
        response = self.request("PUT", "/v1/vault", status, {"base": base, "blob": blob})
        require(response == {"revision": revision}, "unexpected revision on upload")

    def download(self, revision, blob):
        response = self.request("GET", "/v1/vault", 200)
        require(response == {"revision": revision, "blob": blob}, "unexpected downloaded vault")


def write_invites(dynamo, count):
    invites = [base64.b32encode(secrets.token_bytes(16)).decode().rstrip("=")
               for _ in range(count)]
    with dynamo.Table(TABLE).batch_writer() as batch:
        for invite in invites:
            digest = hashlib.sha256(invite.encode()).hexdigest()
            batch.put_item(Item={"pk": f"invite#{digest}", "sk": "invite"})
    return invites


def pair(owner, other, secret, confirmed_step, confirmed_code):
    code = owner.request("POST", "/v1/pairing", 201)["code"]
    step = max(int(time.time()) // 30, confirmed_step + 1)
    while totp(secret, step) == confirmed_code:
        step += 1
        time.sleep(max(0, (step - 1) * 30 - time.time()))
    other.register("/v1/devices", {"code": code, "totp": totp(secret, step)})


def exercise(number, invite, owners, counts, lock, blob, updated_blob):
    owner = Device(counts, lock)
    owner.register("/v1/accounts", {"invite": invite})
    owners[number - 1] = owner
    secret = owner.request("POST", "/v1/mfa", 201)["secret"]
    step = int(time.time()) // 30
    code = totp(secret, step)
    owner.request("POST", "/v1/mfa/confirm", 200, {"code": code})
    owner.upload(0, blob, 1)
    owner.request("GET", "/v1/vault/since/1", 204)
    owner.download(1, blob)
    if number % 10 == 0:
        other = Device(counts, lock, owner.account)
        pair(owner, other, secret, step, code)
        other.upload(0, updated_blob, 1, status=409)
        other.download(1, blob)
        other.upload(1, updated_blob, 2)
        other.download(2, updated_blob)


def attribute_size(attribute):
    kind, value = next(iter(attribute.items()))
    if kind == "N":
        digits = str(value).lstrip("-0").rstrip("0")
        return 1 + (len(digits) + 1) // 2 + value.startswith("-")
    if kind == "S":
        return len(value.encode())
    if kind == "B":
        return len(value)
    raise CheckFailed("unexpected DynamoDB attribute type")


def scan_sizes(dynamo):
    by_kind = defaultdict(list)
    pages = dynamo.get_paginator("scan")
    for page in pages.paginate(TableName=TABLE, ConsistentRead=True):
        for item in page["Items"]:
            kind = item["sk"]["S"].split("#", 1)[0]
            kind = kind if kind in {"dev", "head", "vault", "mfa", "invite", "pair"} else "other"
            size = sum(len(name.encode()) + attribute_size(value) for name, value in item.items())
            by_kind[kind].append(size)
    print(f"Before deletes: {sum(map(len, by_kind.values()))} items")
    for kind, sizes in sorted(by_kind.items()):
        print(f"{kind}: {len(sizes)} items, {min(sizes)}-{max(sizes)} bytes/item, "
              f"{sum(sizes)} bytes total (excluding storage overhead)")


def remaining_items(dynamo, owners):
    keys = {f"acct#{owner.account}" for owner in owners if owner is not None}
    pages = dynamo.get_paginator("scan")
    return sum(item["pk"]["S"] in keys
               for page in pages.paginate(TableName=TABLE, ConsistentRead=True)
               for item in page["Items"])


def run(args):
    session = boto3.Session(aws_access_key_id="test", aws_secret_access_key="test",
                            region_name="us-east-1")
    settings = {"endpoint_url": BASE, "config": Config(proxies={})}
    dynamo = session.resource("dynamodb", **settings)
    client = session.client("dynamodb", **settings)
    invites = write_invites(dynamo, args.accounts)
    blob = base64.b64encode(bytes(args.blob_bytes)).decode()
    updated_blob = base64.b64encode(b"\x01" + bytes(args.blob_bytes - 1)).decode()
    owners = [None] * args.accounts
    counts = Counter()
    lock = Lock()
    failed = False
    request_errors = (CheckFailed, OSError, ValueError, KeyError, TypeError)
    try:
        with ThreadPoolExecutor(max_workers=args.workers) as pool:
            futures = [pool.submit(exercise, number, invite, owners, counts, lock,
                                   blob, updated_blob)
                       for number, invite in enumerate(invites, 1)]
            for number, future in enumerate(futures, 1):
                try:
                    future.result()
                except request_errors as error:
                    report_failure(f"account {number}", error)
                    failed = True
        try:
            scan_sizes(client)
        except (BotoCoreError, ClientError, *request_errors) as error:
            report_failure("pre-delete scan", error)
            failed = True
    finally:
        with ThreadPoolExecutor(max_workers=args.workers) as pool:
            deletes = [(number, pool.submit(owner.request, "DELETE", "/v1/accounts", 204))
                       for number, owner in enumerate(owners, 1) if owner is not None]
            for number, future in deletes:
                try:
                    future.result()
                except request_errors as error:
                    report_failure(f"delete account {number}", error)
                    failed = True
        print("Requests by route and status:")
        for (method, path, status), count in sorted(counts.items()):
            print(f"{method} {path} {status}: {count}")

    remaining = remaining_items(client, owners)
    print(f"After deletes: {remaining} items of this run's accounts")
    passed = not failed and remaining == 0
    print("PASS" if passed else "FAIL")
    return 0 if passed else 1


def report_failure(context, error):
    detail = str(error) if isinstance(error, CheckFailed) else type(error).__name__
    print(f"FAIL {context}: {detail}", file=sys.stderr)


def main():
    parser = argparse.ArgumentParser(description="Exercise sync on local floci.")
    parser.add_argument("--accounts", type=positive_int, default=1000)
    parser.add_argument("--workers", type=positive_int, default=10)
    parser.add_argument("--blob-bytes", type=positive_int, default=50000)
    args = parser.parse_args()
    if args.blob_bytes > MAX_BLOB_BYTES:
        parser.error(f"--blob-bytes must be at most {MAX_BLOB_BYTES}")
    if not os.environ.get("URL_HOST"):
        parser.error("URL_HOST must contain the local floci function URL host")
    try:
        return run(args)
    except (BotoCoreError, ClientError, CheckFailed, OSError, ValueError, KeyError, TypeError) as error:
        report_failure("load test", error)
        return 1


if __name__ == "__main__":
    sys.exit(main())
