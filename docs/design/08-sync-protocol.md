# Design 08 — Sync protocol (sync part S2)

Status: draft for the owner's review
Date: 2026-12-22
Decisions: 1a AWS (Lambda function URL + DynamoDB, always-free amounts only), 2a server in C++ on a custom Lambda runtime, 3a Ed25519 device keys + pairing code, 4a sync after each save and every 5 minutes while unlocked (the timer was dropped on 2026-12-24, see section 4).

## 1. What the server holds

- One encrypted vault blob per account: the same bytes as the vault file on disk. It is sealed with XChaCha20-Poly1305, with a key from Argon2id and the master password. The salt and the KDF cost are in the file header.
- A revision number for the blob.
- The public key of each device of the account.
- Short-lived pairing codes.
- Unused, single-use sign-up invites.

The server never gets the master password, a key that opens the vault, or any entry in plain text. A new device needs only two things: the pairing code (to be allowed to download) and the master password (to open what it downloads).

What the server can see: the account id, device ids, the blob size, the request times and the IP addresses.

## 2. Requests

One Lambda function behind a function URL (HTTPS). All bodies are JSON. Blobs are base64.

| Method and path           | Who                     | Body                                     | Answer                                                                                              |
| ------------------------- | ----------------------- | ---------------------------------------- | --------------------------------------------------------------------------------------------------- |
| `POST /v1/accounts`       | a first device          | `{ "device_key": <32-byte public key>, "invite": <code> }` | `201 { "account": <id>, "device": <id> }` |
| `DELETE /v1/accounts`     | a device of the account | —                                        | `204` (deletes the vault and all devices) |
| `GET /v1/vault`           | a device of the account | —                                        | `200 { "revision": n, "blob": … }` or `404` when nothing is stored yet                              |
| `GET /v1/vault/since/<n>` | a device of the account | —                                        | `204` if unchanged; otherwise the same answer as `GET /v1/vault` |
| `PUT /v1/vault`           | a device of the account | `{ "base": n, "blob": … }`               | `200 { "revision": n+1 }`, or `409 { "revision": current }` when `base` is not the current revision |
| `POST /v1/pairing`        | a device of the account | —                                        | `201 { "code": <pairing code>, "expires": <unix time> }` (valid for 10 minutes, one use)            |
| `POST /v1/devices`        | the new device          | `{ "code": …, "device_key": … }`         | `201 { "account": <id>, "device": <id> }`                                                           |
| `GET /v1/devices`         | a device of the account | —                                        | `200 [ { "device": <id>, "added": <unix time> } ]`                                                  |
| `DELETE /v1/devices/<id>` | a device of the account | —                                        | `204` (removes a lost device)                                                                       |

Errors: `400` bad request, `401` bad signature or time, `403` invalid or used invite, `404` not found, `409` revision conflict, `413` blob too large, `429` too many requests.

## 3. Signing each request

Every request except `POST /v1/accounts` and `POST /v1/devices` carries these headers:

- `X-EPM-Account`: the account id
- `X-EPM-Device`: the device id
- `X-EPM-Time`: unix seconds
- `X-EPM-Signature`: Ed25519 signature (base64) over these bytes:
  `"EPM-SYNC-1\n" + method + "\n" + path + "\n" + time + "\n" + hex(SHA-256(body))`

`POST /v1/accounts` and `POST /v1/devices` are signed the same way with the new key, to prove that the sender holds the key. The account and device headers are left out there.

The server checks three things:

1. The signature, with the stored public key of that device.
2. The time is within 300 seconds of the server clock.
3. The time is greater than the last time used by that device. This stops a request from being sent twice (replay).

## 4. Sync on the device

1. `GET /v1/vault/since/<last revision>`. A `204` means there is nothing new. Use `GET /v1/vault` if no revision is known.
2. If it is new, decrypt the blob with the open vault key, then `merge(local, remote)` (S1). The result becomes the local vault.
3. If the local vault differs from the remote one, encrypt it and send `PUT /v1/vault` with `base` set to the remote revision.
4. On `409`, start again at step 1, at most 3 times.

When it runs: after unlock, after each save, and when the app comes back to the front. There is no timer (changed 2026-12-24 from "every 5 minutes", which would pass the free 1 million requests a month with 1000 users).

**Request time.** The server refuses a time that is not greater than the last one from that device, and one sync sends several requests. The app sends `max(now, last sent + 1)`.

**Clock check.** The merge trusts each entry's `changed` time, so a device with a wrong clock could win when it should not. Each answer carries the server time in the `Date` header. The device does not sync when its clock is more than 5 minutes off, and the app shows "Your clock is wrong; sync is paused."

## 5. Pairing a new device

1. Device A (unlocked) asks for a pairing code and shows it as text. A QR code can come later.
2. Device B enters the code. It makes its own Ed25519 key and calls `POST /v1/devices`.
3. Device B downloads the blob, and the user types the master password to open it.

The code is 128 random bits, shown as 26 base32 characters in groups of 4. It is stored only as a SHA-256 hash, with a DynamoDB TTL of 10 minutes, and it is deleted after one use.

## 6. Storage (DynamoDB, one table)

| Key `pk`              | Key `sk`       | Fields                                                |
| --------------------- | -------------- | ----------------------------------------------------- |
| `acct#<account>`      | `head`         | `revision`                                            |
| `acct#<account>`      | `vault`        | `revision`, `blob`                                    |
| `acct#<account>`      | `dev#<device>` | `public_key`, `added`, `last_time`, `minute`, `count` |
| `pair#<sha256(code)>` | `pair`         | `account`, `ttl`                                      |
| `invite#<sha256(code)>` | `invite`      | —                                                     |

- New demo tables use provisioned capacity of 25 read and 25 write units.
- Sign-up consumes a normalized invite, creates the head at revision 0, and registers the first device in one transaction. Invites use the same format and normalization as pairing codes; no public endpoint issues invites.
- A vault write checks the head's revision and updates the head and vault in one transaction. If the head is gone, neither item is written. Pairing also requires an existing head.
- Account deletion removes the head, the vault, and the other devices, in that order. It removes the caller last so that a partially completed deletion can be retried.

## 7. Limits and cost guard

- Blob size: at most 100 KB. A vault of a few hundred entries is far smaller. Larger vaults need chunking later. The DynamoDB item limit (believed to be 400 KB) is still to be verified.
- 30 requests per minute per device, counted in the device item.
- One new account per invite.
- Lambda reserved concurrency: 2. Memory: 128 MB.
- Logs: errors only, with 1-day retention.
- The owner sets a budget alert in the AWS console (check first that it costs nothing).

## 8. Server code (C++)

- The custom runtime `provided.al2023` with the AWS Lambda C++ runtime library, and the AWS SDK for C++ (DynamoDB part). Package names in vcpkg are still to be checked.
- The handler logic is plain C++ with no AWS types: parse request, check signature, decide, answer. It is unit-tested locally with a fake store. The AWS part is a thin layer around it.
- The build runs on Linux (GCC preset or CI), because Lambda runs Amazon Linux.

## 9. Open points

- A blob above 100 KB (chunking or S3) is left for later.
- Account recovery when all devices are lost: no device key is left, so nothing can download the blob. Recovery uses the local `.bak`, an export, or a recovery code (to design later).
- Removing a lost device stops its requests, but it does not re-key the vault. A lost device that still knows the master password could still read old copies of the blob it already has.
