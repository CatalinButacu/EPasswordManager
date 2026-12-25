import argparse
import math
from typing import NamedTuple

KIB = 1024
PEOPLE = 1000
DAYS = 30
STORAGE_OVERHEAD = 100
HEAD_BYTES = 59
DEVICE_BYTES = 163
MFA_BYTES = 200
VAULT_METADATA_BYTES = 64


class Cost(NamedTuple):
    reads: int
    writes: int
    requests: int = 1


def total(*costs):
    return Cost(*(sum(column) for column in zip(*costs)))


def actions(vault_bytes):
    vault_reads = math.ceil(vault_bytes / (4 * KIB))
    vault_writes = math.ceil(vault_bytes / KIB)
    unchanged = Cost(2, 1)  # Device read/write and head read.
    full_get = Cost(2 + vault_reads, 1)
    put = Cost(5, 3 + 2 * vault_writes)  # Includes MFA read and transactional MFA check.
    pairing = Cost(6, 3)
    register = Cost(5, 6)
    return {
        "Unlock/activate, unchanged": unchanged,
        "Upload, no conflict": put,
        "Second device receives upload": full_get,
        "Add device (including post-unlock check)": total(pairing, register, full_get, unchanged),
    }


def positive_limit(text):
    value = float(text)
    if not math.isfinite(value) or value <= 0:
        raise argparse.ArgumentTypeError("must be finite and positive")
    return value


def metric(name, value, limit, unit):
    status = "PASS" if value <= limit else "FAIL"
    integral = isinstance(value, int) or value.is_integer()
    display = f"{int(value):,}" if integral else f"{value:,.3f}"
    print(f"  {name:25} {display:>12} {unit} (limit {limit:,.12g}) {status}")


def profile(name, costs, unlocks, saves, vault_bytes, limits):
    unlock, save, receive, _ = costs.values()
    uploads = saves / limits.saves_per_upload
    daily = Cost(*(PEOPLE * (a * unlocks + (b + c) * uploads)
                   for a, b, c in zip(unlock, save, receive)))
    storage = PEOPLE * (HEAD_BYTES + 2 * DEVICE_BYTES + MFA_BYTES
                        + vault_bytes + 5 * STORAGE_OVERHEAD)
    print(f"{name}: {unlocks} unlocks and {saves} saves/person/day, two devices")
    metric("Monthly Lambda requests", daily.requests * DAYS, limits.lambda_requests, "requests")
    metric("Table storage", storage / 1e9, limits.storage_gb, "GB")
    metric("Average reads", daily.reads / 86400, limits.read_units, "units/s")
    metric("Average writes", daily.writes / 86400, limits.write_units, "units/s")
    metric("Busiest-hour reads", daily.reads * 0.2 / 3600, limits.read_units, "units/s")
    metric("Busiest-hour writes", daily.writes * 0.2 / 3600, limits.write_units, "units/s")


def main():
    parser = argparse.ArgumentParser(description="Estimate capacity for established sync accounts.")
    parser.add_argument("--write-units", type=positive_limit, default=25, help="write units/s")
    parser.add_argument("--read-units", type=positive_limit, default=25, help="read units/s")
    parser.add_argument("--storage-gb", type=positive_limit, default=25, help="decimal GB")
    parser.add_argument("--lambda-requests", type=positive_limit, default=1000000,
                        help="requests/month")
    parser.add_argument("--saves-per-upload", type=int, default=1,
                        help="average number of saves grouped into one upload (default: 1)")
    limits = parser.parse_args()
    if limits.saves_per_upload < 1:
        parser.error("--saves-per-upload must be at least 1")
    print("1000 people, 30 days/month, one second-device receive per upload.")
    print(f"{limits.saves_per_upload} save(s) per upload.")
    print("No idle polls, retries, or one-time setup in the profiles.")
    for kib in (10, 50, 100):
        vault_bytes = 4 * ((kib * KIB + 2) // 3) + VAULT_METADATA_BYTES
        costs = actions(vault_bytes)
        print(f"\n{kib} KiB sealed blob ({vault_bytes:,} bytes in DynamoDB before storage overhead)")
        print(f"{'Client action':44} {'Reads':>5} {'Writes':>6} {'Lambda':>6}")
        for action, (reads, writes, requests) in costs.items():
            print(f"{action:44} {reads:5} {writes:6} {requests:6}")
        profile("Normal", costs, 5, 1, vault_bytes, limits)
        profile("Heavy", costs, 20, 10, vault_bytes, limits)


if __name__ == "__main__":
    main()
