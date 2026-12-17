"""Exercise the native POST against a local fake TLS endpoint."""

from http.server import BaseHTTPRequestHandler, HTTPServer
import os
from pathlib import Path
import ssl
import subprocess
import tempfile
import threading
import time


ROOT = Path(__file__).resolve().parents[1]


class Endpoint(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        kind = {"logic-reports": "Logic", "relic-uploads": "Relic", "lap-uploads": "Lap"}[self.path.split("/")[3]]
        version = self.headers.get(f"X-CTR-{kind}-Consent")
        key = self.headers.get("Authorization")
        media_type = self.headers.get("Content-Type")
        body = self.rfile.read(int(self.headers["Content-Length"]))
        self.server.received.append((self.path, version, key, media_type, body))
        if self.server.stall:
            self.server.release.wait(timeout=4)
            return
        self.send_response(self.server.reply)
        if self.server.reply == 307:
            self.send_header("Location", "/redirect-target")
        self.end_headers()


def run():
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        cert, key, runner, fixture = (work / name for name in ("tls.pem", "tls-key.pem", "runner", "submission.bin"))
        subprocess.run(
            ["g++", "-m32", "-std=c++17", "-DASIO_STANDALONE", "-Iap", "-Iap/vendor/asio/include",
             "tools/test-lap-upload.cpp", "ap/ap_lap_upload_http.cpp", "-lssl", "-lcrypto", "-pthread", "-o", runner],
            cwd=ROOT, check=True,
        )
        subprocess.run([runner, fixture], check=True)
        subprocess.run(
            ["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1", "-subj", "/CN=localhost",
             "-addext", "subjectAltName=DNS:localhost", "-keyout", key, "-out", cert],
            check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, key)
        with HTTPServer(("127.0.0.1", 0), Endpoint) as server:
            server.socket = context.wrap_socket(server.socket, server_side=True)
            server.received = []
            server.stall = False
            server.release = threading.Event()
            port = str(server.server_port)
            thread = threading.Thread(target=server.serve_forever)
            thread.start()
            try:
                def post(host="localhost", mode="post"):
                    return int(subprocess.check_output(
                        [runner, host, port, mode], env=dict(os.environ, SSL_CERT_FILE=str(cert)), timeout=20,
                    ))

                expected = ("/api/ctr/lap-uploads/v1", "1", "Bearer " + "a" * 64,
                            "application/vnd.ctr.lap-upload", fixture.read_bytes())
                for reply in (201, 422, 429, 307):
                    count = len(server.received)
                    server.reply = reply
                    assert post() == reply
                    assert server.received[count:] == [expected]
                assert post("127.0.0.1") == 0
                assert len(server.received) == 4
                server.reply = 201
                assert post(mode="relic") == 201
                assert server.received.pop() == ("/api/ctr/relic-uploads/v1", "1", "Bearer " + "a" * 64,
                                                 "application/json", fixture.read_bytes())
                assert post(mode="logic") == 201
                assert server.received.pop() == ("/api/ctr/logic-reports/v1", "1", "Bearer " + "a" * 64,
                                                 "application/json", fixture.read_bytes())
                server.stall = True
                started = time.monotonic()
                assert post(mode="short") == 0
                assert time.monotonic() - started < 2
                assert server.received[4:] == [expected]
            finally:
                server.release.set()
                server.shutdown()
                thread.join()
        assert post() == 0
    print("9 fake TLS endpoint cases passed")


if __name__ == "__main__":
    run()
