# Design 08 — Sync protocol (sync part S2)

Status: draft for the owner's review
Date: 2026-12-22
Decisions: 1a AWS (Lambda function URL + DynamoDB, always-free amounts only), 2a server in C++ on a custom Lambda runtime, 3a Ed25519 device keys + pairing code, 4a sync after each save and every 5 minutes while unlocked (the timer was dropped on 2026-12-24, see section 4).

## 1. What the server holds

- One encrypted vault blob per account: the same bytes as the vault file on disk. It is sealed with XChaCha20-Poly1305, with a key from Argon2id and the master password. The salt and the KDF cost are in the file header.
- A revision number for the blob.
- The public key of each device of the account.
- The active and pending authenticator secrets and the hash of the single-use recovery code, when present.
- Short-lived pairing codes.
- Unused, single-use sign-up invites.

The server stores the TOTP secret so it can verify authenticator codes. It never gets the master password, a key that
opens the vault, or any entry in plain text. A new device needs the pairing code and an authenticator or recovery code
to download the vault, and the master password to open it.

What the server can see: the account id, device ids, the blob size, the request times and the IP addresses.

## 2. Requests

One Lambda function behind a function URL (HTTPS). All bodies are JSON. Blobs are base64.

| Method and path           | Who                     | Body                                     | Answer                                                                                              |
| ------------------------- | ----------------------- | ---------------------------------------- | --------------------------------------------------------------------------------------------------- |
| `POST /v1/accounts`       | a first device          | `{ "device_key": <32-byte public key>, "invite": <code> }` | `201 { "account": <id>, "device": <id> }` |
| `DELETE /v1/accounts`     | a device of the account | —                                        | `204` (deletes the vault, MFA, and all devices) |
| `GET /v1/vault`           | a device of the account | —                                        | `200 { "revision": n, "blob": … }` or `404` when nothing is stored yet                              |
| `GET /v1/vault/since/<n>` | a device of the account | —                                        | `204` if unchanged; otherwise the same answer as `GET /v1/vault` |
| `PUT /v1/vault`           | a device of the account | `{ "base": n, "blob": … }`               | `200 { "revision": n+1 }`, or `409 { "revision": current }` when `base` is not the current revision |
| `POST /v1/pairing`        | a device of the account | —                                        | `201 { "code": <pairing code>, "expires": <unix time> }` (valid for 10 minutes, one use)            |
| `POST /v1/mfa`           | a device of the account | Empty for initial setup; for rotation, `{ "code": … }` or `{ "recovery": … }` | `201 { "secret": <base32> }` (pending) |
| `POST /v1/mfa/confirm`   | a device of the account | `{ "code": <six-digit string> }`          | `200 { "recovery": <code> }` (activates the pending secret) |
| `POST /v1/devices`        | the new device          | `{ "code": …, "device_key": …, "totp": … }` or `{ "code": …, "device_key": …, "recovery": … }` | `201 { "account": <id>, "device": <id> }` |
| `GET /v1/devices`         | a device of the account | —                                        | `200 [ { "device": <id>, "added": <unix time> } ]`                                                  |
| `DELETE /v1/devices/<id>` | a device of the account | —                                        | `204` (removes a lost device)                                                                       |

Errors: `400` bad request, `401` bad signature or time or failed device pairing, `403` invalid or used invite or
MFA not satisfied, `404` not found, `409` revision conflict, `413` blob too large, `429` too many requests,
`503` contention prevented the operation from completing.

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

## 5. MFA and pairing a new device

An account must confirm MFA before it can upload a vault or issue a pairing code. Until then, `PUT /v1/vault` and
`POST /v1/pairing` return `403 {"error":"mfa"}`. A signed `POST /v1/mfa` returns a pending 20-byte random secret as
unpadded base32. Add it to an authenticator and confirm with a signed `POST /v1/mfa/confirm`. The server checks
six-digit RFC 6238 TOTP (HMAC-SHA-1, 30-second steps) at the preceding, current, and following steps of its own clock.
A step must be strictly newer than the account's last accepted step, including on confirmation and rotation.
Wrong codes return `403`. Confirmation shows the new recovery code once; only its normalized SHA-256 hex is stored.

To rotate the secret, send a current authenticator code as `code` or the recovery code as `recovery` in the setup
request. That factor is consumed, but the old authenticator secret stays active until confirmation succeeds. The new
confirmation replaces the old recovery code.

1. Device A (unlocked) asks for a pairing code and shows it as text. A QR code can come later.
2. Device B provides the pairing code and exactly one of a six-digit `totp` string or `recovery` string. It makes its
   own Ed25519 key and signs `POST /v1/devices`.
3. Device B downloads the blob, and the user types the master password to open it.

Pairing and recovery codes each have 128 random bits, shown as 26 base32 characters in groups of 4. Case, hyphens,
and spaces are ignored when normalizing. A pairing code is stored only as a SHA-256 hash and expires after 10 minutes.
The server checks the signature and pairing code before the second factor. A wrong second factor returns `401` and
does not consume the pairing code except on the fifth wrong attempt. Successful pairing consumes both the pairing
code and the TOTP step or recovery code atomically. Using recovery to pair deletes both MFA secrets and the recovery
hash; the new device can enroll MFA again. Existing signed devices can still read the vault during setup.

## 6. Storage (DynamoDB, one table)

| Key `pk`              | Key `sk`       | Fields                                                |
| --------------------- | -------------- | ----------------------------------------------------- |
| `acct#<account>`      | `head`         | `revision`                                            |
| `acct#<account>`      | `vault`        | `revision`, `blob`                                    |
| `acct#<account>`      | `dev#<device>` | `public_key`, `added`, `last_time`, `minute`, `count` |
| `acct#<account>`      | `mfa`          | `version`, `pending`, `active`, `last_step`, `recovery_hash` |
| `pair#<sha256(code)>` | `pair`         | `account`, `ttl`, `failures`                          |
| `invite#<sha256(code)>` | `invite`      | —                                                     |

- New demo tables use provisioned capacity of 25 read and 25 write units.
- Sign-up consumes a normalized invite, creates the head at revision 0, and registers the first device in one transaction. Invites use the same format and normalization as pairing codes; no public endpoint issues invites.
- A vault write checks the head's revision and confirmed MFA in the same transaction as the head and vault update.
  Issuing a pairing code also requires an existing head and confirmed MFA.
- MFA confirmation checks that the item has not changed since the code was checked. Device registration atomically
  checks the account head, the MFA state and the pairing state, and either records a failure or consumes the pairing
  code and second factor and creates the device.
- Account deletion removes the head first, then the vault, MFA, and the other devices. It removes the caller last so
  that a partially completed deletion can be retried.

## 7. Limits and cost guard

- Blob size: at most 100 KB. A vault of a few hundred entries is far smaller. Larger vaults need chunking later. The DynamoDB item limit (believed to be 400 KB) is still to be verified.
- 30 requests per minute per device, counted in the device item.
- One new account per invite.
- Lambda memory: 128 MB. Reserved concurrency was 2; a new account has a limit of 10 in total and AWS then allows no reservation, so the account limit is the cap (2026-12-25).
- `deploy/sync-server/aws-deploy.sh` creates the server from AWS CloudShell and gives the table only the free units that other tables leave.
- Logs: errors only, with 1-day retention.
- The owner sets a budget alert in the AWS console (check first that it costs nothing).

## 8. Server code (C++)

- The custom runtime `provided.al2023` with the AWS Lambda C++ runtime library, and the AWS SDK for C++ (DynamoDB part). Package names in vcpkg are still to be checked.
- The handler logic is plain C++ with no AWS types: parse request, check signature, decide, answer. It is unit-tested locally with a fake store. The AWS part is a thin layer around it.
- The build runs on Linux (GCC preset or CI), because Lambda runs Amazon Linux.

## 9. Open points

- A blob above 100 KB (chunking or S3) is left for later.
- If all devices are lost and there is no valid pairing code, the MFA recovery code alone cannot restore access.
  Recovery then requires a local `.bak` or an export.
- Removing a lost device stops its requests, but it does not re-key the vault. A lost device that still knows the master password could still read old copies of the blob it already has.
