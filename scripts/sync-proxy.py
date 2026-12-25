"""Forward loopback HTTP traffic to the local floci function URL."""

import argparse
import http.client
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import re


def copy_bytes(source, target, size):
    while size:
        block = source.read(min(size, 65536))
        if not block:
            raise EOFError("incomplete HTTP body")
        target(block)
        size -= len(block)


def copy_chunks(source, target):
    while True:
        line = source.readline(65537)
        if not line.endswith(b"\r\n") or len(line) > 65536:
            raise ValueError("invalid HTTP chunk size line")
        size = int(line.split(b";", 1)[0], 16)
        if size < 0:
            raise ValueError("negative HTTP chunk size")
        target(line)
        if size == 0:
            break
        copy_bytes(source, target, size + 2)

    while True:
        line = source.readline(65537)
        if not line.endswith(b"\r\n") or len(line) > 65536:
            raise ValueError("invalid HTTP trailer line")
        target(line)
        if line == b"\r\n":
            return


class Proxy(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    timeout = 20

    def log_message(self, *_args):
        pass

    def __getattr__(self, name):
        if name.startswith("do_"):
            return self.forward
        raise AttributeError(name)

    def forward(self):
        self.close_connection = True
        upstream = http.client.HTTPConnection("127.0.0.1", 4566, timeout=self.timeout)
        try:
            response = self.send_upstream(upstream)
        except (OSError, EOFError, ValueError, http.client.HTTPException):
            self.send_error(502, "Could not forward the request to local floci")
        else:
            with response:
                self.send_downstream(response)
        finally:
            upstream.close()

    def send_upstream(self, upstream):
        # The base handler normalizes paths starting with "//"; signatures use the raw path.
        path = self.raw_requestline.split()[1].decode("iso-8859-1")
        upstream.putrequest(self.command, path, skip_host=True, skip_accept_encoding=True)
        upstream.putheader("Host", self.server.function_host)
        for name, value in self.headers.raw_items():
            if name.lower() != "host":
                upstream.putheader(name, value)
        upstream.endheaders()

        if self.headers.get("Transfer-Encoding", "").lower() == "chunked":
            copy_chunks(self.rfile, upstream.send)
        else:
            length = int(self.headers.get("Content-Length", "0"))
            if length < 0:
                raise ValueError("negative HTTP content length")
            copy_bytes(self.rfile, upstream.send, length)
        return upstream.getresponse()

    def send_downstream(self, response):
        self.send_response_only(response.status, response.reason)
        for name, value in response.getheaders():
            self.send_header(name, value)
        self.end_headers()

        if self.command == "HEAD" or response.status in (204, 304):
            return
        if response.chunked:
            copy_chunks(response.fp, self.wfile.write)
        elif response.length is not None:
            copy_bytes(response, self.wfile.write, response.length)
        else:
            while block := response.read(65536):
                self.wfile.write(block)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", type=int)
    parser.add_argument("host", help="Host header for the deployed function URL")
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        parser.error("port must be between 1 and 65535")
    if not re.fullmatch(r"[A-Za-z0-9.-]+(?::[0-9]+)?", args.host):
        parser.error("host must be a hostname with an optional port")

    with ThreadingHTTPServer(("127.0.0.1", args.port), Proxy) as server:
        server.function_host = args.host
        server.serve_forever()


if __name__ == "__main__":
    main()
