"""Run the public C++ inventory client against isolated TLS authorities."""

import base64
import hashlib
import hmac
import json
import os
import ssl
import subprocess
import sys
import tempfile
import threading
import time
from contextlib import ExitStack
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, quote, urlsplit


def run(binary, certificate, *, allocation_hint=False):
    with tempfile.TemporaryDirectory() as tmp, ExitStack() as stack:
        cert, key = Path(tmp, "cert.pem"), Path(tmp, "key.pem")
        subprocess.run(
            [
                "openssl",
                "req",
                "-x509",
                "-newkey",
                "rsa:2048",
                "-nodes",
                "-days",
                "1",
                "-subj",
                "/CN=localhost",
                "-addext",
                "subjectAltName=DNS:localhost",
                "-keyout",
                str(key),
                "-out",
                str(cert),
            ],
            check=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        calls, errors = [], []
        stop = threading.Event()

        def handler(discovery):
            class Server(BaseHTTPRequestHandler):
                protocol_version = "HTTP/1.1"

                def log_message(self, *_):
                    pass

                def do_POST(self):
                    try:
                        assert not discovery
                        assert self.path == "/api/turn-server/credentials"
                        assert bool(self.connection.getpeercert()) == certificate
                        assert self.headers.get("Authorization") == (
                            None if certificate else "Bearer device-only"
                        )
                        body = json.loads(
                            self.rfile.read(int(self.headers["Content-Length"]))
                        )
                        assert body == {"ttlSeconds": 19}
                        encoded = json.dumps(
                            {
                                "username": "issued",
                                "credential": "proof",
                                "urls": ["turn:relay.test:3478"],
                                "ttl": 19,
                            }
                        ).encode()
                        self.send_response(200)
                        self.send_header("Content-Type", "application/json")
                        self.send_header("Content-Length", str(len(encoded)))
                        self.end_headers()
                        self.wfile.write(encoded)
                    except Exception as error:
                        errors.append(str(error))
                        self.send_error(500)

                def do_GET(self):
                    try:
                        self.respond()
                    except (BrokenPipeError, ConnectionResetError, ssl.SSLEOFError):
                        pass
                    except Exception as error:
                        errors.append(str(error))
                        self.send_error(500)

                def respond(self):
                    path = urlsplit(self.path)
                    params = json.loads(parse_qs(path.query).get("params", ["{}"])[0])
                    calls.append(path.path)
                    assert self.connection.selected_alpn_protocol() == "http/1.1"
                    assert bool(self.connection.getpeercert()) == (
                        certificate and not discovery
                    )
                    assert self.headers.get("Authorization") == (
                        None if certificate else "Bearer device-only"
                    )
                    if discovery:
                        assert path.path == "/.well-known/rstream/engine"
                        body = {
                            "version": 1,
                            "projectEndpoint": "localhost",
                            "mtlsApiUrl": f"https://localhost:{protected.server_port}/api",
                            "capabilities": ["engine-api-mtls"],
                        }
                    elif path.path == "/api/clients":
                        assert params == {
                            "limit": 1,
                            "filters": {"labels": {"visible": None}},
                        }
                        body = [{"agent": "fixture"}]
                    elif path.path == "/api/tunnels":
                        assert params == {"limit": 1, "filters": {"publish": False}}
                        body = [{"publish": False}]
                    else:
                        assert path.path == "/api/sse"
                        name = params["tunnels"]["name"]
                        assert (
                            set(params) == {"tunnels"}
                            and params["tunnels"]["status"] == "online"
                        )
                        if name == "policy":
                            self.send_error(403)
                            return
                        self.send_response(200)
                        self.send_header("Content-Type", "text/event-stream")
                        self.send_header("Transfer-Encoding", "chunked")
                        self.send_header("Connection", "close")
                        self.close_connection = True
                        self.end_headers()
                        initial = {
                            "type": "state.initial",
                            "object": {
                                "snapshot_at": "2026-01-02T03:04:05Z",
                                "clients": [{}],
                                "tunnels": [{}, {}],
                            },
                        }

                        def chunk(data):
                            self.wfile.write(
                                f"{len(data):x}\r\n".encode() + data + b"\r\n"
                            )
                            self.wfile.flush()

                        def event(value):
                            chunk(("data: " + json.dumps(value) + "\n\n").encode())

                        if name == "bad":
                            event(
                                {
                                    "type": "tunnel.updated",
                                    "object": {"id": "out-of-order"},
                                }
                            )
                            chunk(b"")
                            return
                        if name == "reconnect":
                            if calls.count("/api/sse") == 1:
                                event(initial)
                                chunk(b'data: {"type":"state.initial"')
                                return
                            else:
                                initial["object"]["tunnels"] = [{"id": "new"}]
                                event(initial)
                                for action, row in [
                                    ("updated", {"id": "upsert"}),
                                    ("created", {"id": "upsert", "name": "changed"}),
                                    ("deleted", {"id": "new"}),
                                ]:
                                    event({"type": "tunnel." + action, "object": row})
                        elif name == "events":
                            event(initial)
                            event({"type": "tunnel.created", "object": {"id": "event"}})
                        elif name == "idle":
                            event(initial)
                            stop.wait(30)
                        chunk(b"")
                        return
                    payload = json.dumps(body).encode()
                    self.send_response(200)
                    self.send_header("Content-Length", str(len(payload)))
                    self.send_header("Content-Type", "application/json")
                    self.send_header("Cache-Control", "max-age=300")
                    self.end_headers()
                    self.wfile.write(payload)

            return Server

        def serve(discovery):
            server = ThreadingHTTPServer(("127.0.0.1", 0), handler(discovery))
            ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            ctx.load_cert_chain(cert, key)
            ctx.set_alpn_protocols(["http/1.1"])
            ctx.load_verify_locations(cert)
            ctx.verify_mode = (
                ssl.CERT_REQUIRED
                if certificate and not discovery
                else ssl.CERT_OPTIONAL
            )
            server.socket = ctx.wrap_socket(server.socket, server_side=True)
            threading.Thread(target=server.serve_forever, daemon=True).start()
            stack.callback(server.server_close)
            stack.callback(server.shutdown)
            return server

        protected = serve(False)
        source = serve(True) if certificate else protected
        uri = f"tcp://localhost:{source.server_port}?ssl&ssl.cacert_file={quote(str(cert), safe='')}"
        env = {k: v for k, v in os.environ.items() if not k.startswith("RSTREAM_")}
        if not certificate:
            expires = int(time.time()) + 180

            def encode(value):
                encoded = base64.urlsafe_b64encode(json.dumps(value).encode())
                return encoded.rstrip(b"=").decode()

            claims = {"type": "pat", "token_endpoint": "test", "exp": expires}
            hint = encode({"rstream_turn_relay_allocate": True})
            if allocation_hint:
                pat = f"{hint}.{encode(claims)}.fixture"
            else:
                grants = dict(claims, permissions=["turn.relay.allocate"])
                pat = f"e30.{encode(grants)}.fixture"
            denied = encode(dict(claims, permissions=[]))
            misplaced = encode(dict(claims, turn_relay_allocate=True))
            string_hint = encode({"rstream_turn_relay_allocate": "true"})
            env.update(
                RSTREAM_TEST_DENIED_PAT=f"{hint}.{denied}.fixture",
                RSTREAM_TEST_MISPLACED_PAT=f"e30.{misplaced}.fixture",
                RSTREAM_TEST_STRING_PAT=f"{string_hint}.{encode(claims)}.fixture",
            )
            user = f"v1:{expires}:pat:localhost:test"
            prk = hmac.digest(
                b"realm.example.test", hashlib.sha256(pat.encode()).digest(), "sha256"
            )
            signing = hmac.digest(prk, b"turn-pat-v1" + bytes([1]), "sha256")
            env.update(
                RSTREAM_TEST_LOCAL_PAT=pat,
                RSTREAM_TEST_TURN_USERNAME=user,
                RSTREAM_TEST_TURN_PROOF=base64.b64encode(
                    hmac.digest(signing, user.encode(), "sha256")
                ).decode(),
            )
        env["RSTREAM_ENGINE_ADDRESS"] = uri
        if certificate:
            env["RSTREAM_ENGINE_ADDRESS"] += (
                f"&ssl.cert_file={quote(str(cert), safe='')}&ssl.key_file={quote(str(key), safe='')}"
            )
        else:
            env["RSTREAM_AUTHENTICATION_TOKEN"] = "device-only"
        try:
            result = subprocess.run([binary], env=env, timeout=45)
            if result.returncode:
                raise RuntimeError(
                    f"Inventory client exited {result.returncode} (certificate={certificate}, paths={calls}, fixture errors={errors})"
                )
        finally:
            stop.set()
        assert not errors, errors
        assert calls.count("/.well-known/rstream/engine") == int(certificate), calls


if __name__ == "__main__":
    for use_certificate in (False, True):
        run(sys.argv[1], use_certificate)
    run(sys.argv[1], False, allocation_hint=True)
