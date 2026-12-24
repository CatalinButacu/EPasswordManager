# End-to-end check of the sync server through the local floci function URL, with signed requests.
import base64, hashlib, hmac, json, os, sys, time, urllib.request, urllib.error
from nacl.signing import SigningKey
BASE = "http://127.0.0.1:4566"; HOST = os.environ["URL_HOST"]
invites = [code.strip() for code in os.environ.get("EPM_INVITES", "").split(",") if code.strip()]
if not invites:
    sys.exit("EPM_INVITES must contain at least one unused invite")
clock = [int(time.time())]
def call(key, method, path, body=None, account=None, device=None, t=None):
    data = b"" if body is None else json.dumps(body).encode()
    if t is None:
        clock[0] += 1; t = clock[0]
    msg = f"EPM-SYNC-1\n{method}\n{path}\n{t}\n{hashlib.sha256(data).hexdigest()}".encode()
    h = {"Host": HOST, "Content-Type": "application/json", "X-EPM-Time": str(t),
         "X-EPM-Signature": base64.b64encode(key.sign(msg).signature).decode()}
    if account: h["X-EPM-Account"] = account; h["X-EPM-Device"] = device
    req = urllib.request.Request(BASE + path, data=data if method in ("POST", "PUT") else None, method=method, headers=h)
    try:
        with urllib.request.urlopen(req, timeout=60) as r: status, text = r.status, r.read().decode()
    except urllib.error.HTTPError as e: status, text = e.code, e.read().decode()
    return status, (json.loads(text) if text else None), t
fails = 0
def check(name, got, want):
    global fails
    ok = got == want; fails += not ok
    print(("PASS " if ok else "FAIL ") + f"{name}: {got}" + ("" if ok else f" (want {want})"))

def totp(secret, step):
    digest = hmac.digest(base64.b32decode(secret), step.to_bytes(8, "big"), "sha1")
    offset = digest[-1] & 15
    value = int.from_bytes(digest[offset:offset + 4], "big") & 0x7fffffff
    return f"{value % 1000000:06d}"

a = SigningKey.generate(); b = SigningKey.generate()
pub = lambda k: base64.b64encode(bytes(k.verify_key)).decode()
s, r, _ = call(a, "POST", "/v1/accounts", {"device_key": pub(a), "invite": invites[0]}); check("create account", s, 201)
acct, dev_a = r["account"], r["device"]
s, _, _ = call(b, "POST", "/v1/accounts", {"device_key": pub(b), "invite": invites[0]}); check("invite used twice", s, 403)
s, _, _ = call(a, "GET", "/v1/vault", account=acct, device=dev_a); check("empty vault", s, 404)
s, r, _ = call(a, "GET", "/v1/vault/since/0", account=acct, device=dev_a); check("unchanged empty vault", (s, r), (204, None))
blob = base64.b64encode(b"sealed vault bytes").decode()
upload = {"base": 0, "blob": blob}
s, r, _ = call(a, "PUT", "/v1/vault", upload, acct, dev_a); check("MFA required for put", (s, r), (403, {"error": "mfa"}))
s, r, _ = call(a, "POST", "/v1/pairing", account=acct, device=dev_a); check("MFA required for pairing", (s, r), (403, {"error": "mfa"}))
s, r, _ = call(a, "POST", "/v1/mfa", account=acct, device=dev_a); check("start MFA", s, 201)
secret = r["secret"]
confirmed_step = int(time.time()) // 30
s, r, _ = call(a, "POST", "/v1/mfa/confirm", {"code": totp(secret, confirmed_step)}, acct, dev_a)
check("confirm MFA", s, 200)
recovery = r["recovery"]
s, r, _ = call(a, "PUT", "/v1/vault", {"base": 0, "blob": blob}, acct, dev_a); check("first put", (s, r), (200, {"revision": 1}))
s, r, t = call(a, "GET", "/v1/vault", account=acct, device=dev_a); check("get", (s, r), (200, {"revision": 1, "blob": blob}))
s, r, _ = call(a, "GET", "/v1/vault", account=acct, device=dev_a, t=t); check("replay", (s, r), (401, {"error": "replay"}))
s, r, _ = call(a, "GET", "/v1/vault/since/0", account=acct, device=dev_a); check("changed since", (s, r), (200, {"revision": 1, "blob": blob}))
s, r, _ = call(a, "GET", "/v1/vault/since/1", account=acct, device=dev_a); check("unchanged since", (s, r), (204, None))
s, r, _ = call(a, "PUT", "/v1/vault", {"base": 0, "blob": blob}, acct, dev_a); check("conflict", (s, r), (409, {"revision": 1}))
s, r, _ = call(b, "GET", "/v1/vault", account=acct, device=dev_a); check("wrong key", s, 401)
s, r, _ = call(a, "POST", "/v1/pairing", account=acct, device=dev_a); check("pairing code", s, 201)
code = r["code"]
registration = {"code": code.lower().replace("-", " "), "device_key": pub(b),
                "totp": totp(secret, max(int(time.time()) // 30, confirmed_step + 1))}
s, r, _ = call(b, "POST", "/v1/devices", registration)
check("pair device B", (s, r and r.get("account") == acct), (201, True))
dev_b = r["device"]
s, r, _ = call(b, "GET", "/v1/vault", account=acct, device=dev_b); check("B reads vault", (s, r and r["revision"]), (200, 1))
s, _, _ = call(b, "POST", "/v1/devices", registration); check("code used twice", s, 401)
s, _, _ = call(a, "DELETE", f"/v1/devices/{dev_b}", account=acct, device=dev_a); check("remove B", s, 204)
s, _, _ = call(b, "GET", "/v1/vault", account=acct, device=dev_b); check("B locked out", s, 401)
s, r, _ = call(a, "POST", "/v1/pairing", account=acct, device=dev_a); check("open pairing code", s, 201)
open_code = r["code"]
s, r, _ = call(a, "POST", "/v1/pairing", account=acct, device=dev_a); check("recovery pairing code", s, 201)
restore = {"code": r["code"], "device_key": pub(b), "recovery": recovery.lower().replace("-", " ")}
s, r, _ = call(b, "POST", "/v1/devices", restore); check("pair with recovery", s, 201)
recovered_device = r["device"]
restore["code"] = open_code
s, _, _ = call(b, "POST", "/v1/devices", restore); check("recovery used twice", s, 401)
s, r, _ = call(b, "PUT", "/v1/vault", {"base": 1, "blob": blob}, acct, recovered_device)
check("recovery removed MFA", (s, r), (403, {"error": "mfa"}))
s, r, _ = call(a, "DELETE", "/v1/accounts", account=acct, device=dev_a); check("delete account", (s, r), (204, None))
s, _, _ = call(a, "GET", "/v1/vault", account=acct, device=dev_a); check("A locked out", s, 401)
s, _, _ = call(b, "POST", "/v1/devices", restore); check("open code revoked", s, 401)
s, _, _ = call(a, "PUT", "/v1/vault", {"base": 1, "blob": blob}, acct, dev_a); check("late put refused", s, 401)
print("all passed" if fails == 0 else f"{fails} failed"); sys.exit(1 if fails else 0)
