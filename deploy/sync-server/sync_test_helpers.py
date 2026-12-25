import base64
import hashlib
import hmac
import os
from urllib.error import HTTPError
from urllib.request import HTTPRedirectHandler, ProxyHandler, Request, build_opener

BASE = "http://127.0.0.1:4566"


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


def public_key(key):
    return base64.b64encode(bytes(key.verify_key)).decode()


def signed_request(key, method, path, timestamp, data, account=None, device=None):
    digest = hashlib.sha256(data).hexdigest()
    message = f"EPM-SYNC-1\n{method}\n{path}\n{timestamp}\n{digest}".encode()
    headers = {
        "Host": os.environ["URL_HOST"],
        "Content-Type": "application/json",
        "X-EPM-Time": str(timestamp),
        "X-EPM-Signature": base64.b64encode(key.sign(message).signature).decode(),
    }
    if account:
        headers.update({"X-EPM-Account": account, "X-EPM-Device": device})
    body = data if method in ("POST", "PUT") else None
    request = Request(BASE + path, data=body, method=method, headers=headers)
    opener = build_opener(ProxyHandler({}), NoRedirect())
    try:
        with opener.open(request, timeout=60) as response:
            return response.status, response.read()
    except HTTPError as error:
        with error:
            return error.code, error.read()


def totp(secret, step):
    digest = hmac.digest(base64.b32decode(secret), step.to_bytes(8, "big"), "sha1")
    offset = digest[-1] & 15
    value = int.from_bytes(digest[offset:offset + 4], "big") & 0x7fffffff
    return f"{value % 1000000:06d}"
