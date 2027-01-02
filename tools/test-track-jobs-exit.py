#!/usr/bin/env python3
"""Closing the game stops the custom track workers, however slow the network is.

Builds the real registry, permission and download workers with their HTTPS
transport (tools/test-track-jobs.cpp) and leaves main while they are busy
against a local TLS server. Each case must exit normally and soon, with no
worker running in the last exit handler and no new one accepted:
  1. leaving at once,
  2. a server silent before the TLS handshake, or after the request,
  3. a server asking for a retry in 60 seconds (503 and 429),
  4. a system DNS lookup that takes 5 seconds,
  5. a stalled track download, which leaves no files,
  6. both lists loaded, as a check that the fixture works at all.
"""
import json
import os
from pathlib import Path
import socket
import ssl
import subprocess
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
HOSTS = ("raw.githubusercontent.com", "www.projectsaphi.com")
# Far under the 35 second request limit and the 60 second retry.
EXIT_LIMIT = 1.5
REPEAT = int(os.environ.get("TRACK_JOBS_REPEAT", "5"))

FILES = {
    "registry.json": {"schema_version": 1, "id_scheme": {}, "tracks": [{
        "track_key": "pair", "display_title": "Pair", "credits": [{"name": "Boxic", "role": "track"}],
        "provenance": {"saphi": {"track_id": 2}},
        "revisions": [{"revision": "1.0.0", "hash_state": "verified",
                       "files": {"lev": {"sha256": "a" * 64, "size": 100}, "vrm": {"sha256": "b" * 64, "size": 200}},
                       "provenance": {"saphi_downloads": [{"kind": "lev", "download_id": 1},
                                                          {"kind": "vrm", "download_id": 2}]}}]}]},
    "consent.json": {"format": 1, "tracks": [], "authors": [{
        "saphi_author_id": 1, "name": "Boxic",
        "client_listing": {"status": "granted", "on": "2026-11-12", "evidence": "fixture", "scope": "all_saphi_tracks"}}]},
}


class Server:
    """Answers per `behaviour`: hello, request, 503, 429 or files. `reached` counts stalled or refused clients."""

    def __init__(self, context, behaviour):
        self.context, self.behaviour = context, behaviour
        self.reached = threading.Semaphore(0)
        self.open = []
        self.listener = socket.create_server(("127.0.0.1", 0), backlog=16)
        self.port = self.listener.getsockname()[1]
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            try:
                client = self.listener.accept()[0]
            except OSError:
                return
            self.open.append(client)
            threading.Thread(target=self.serve, args=(client,), daemon=True).start()

    def serve(self, client):
        try:
            if self.behaviour == "hello":
                client.recv(1)
                self.reached.release()
                return
            client = self.context.wrap_socket(client, server_side=True)
            self.open.append(client)
            path = client.recv(4096).split(b" ")[1].decode()
            name = path.rsplit("/", 1)[-1]
            if self.behaviour in ("503", "429"):
                client.sendall(f"HTTP/1.1 {self.behaviour} Busy\r\nRetry-After: 60\r\nContent-Length: 0\r\n"
                               "Connection: close\r\n\r\n".encode())
                client.close()
            elif self.behaviour == "files" and name in FILES:
                body = json.dumps(FILES[name]).encode()
                client.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(body) + body)
                client.close()
                return
            self.reached.release()
        except OSError:
            pass

    def __enter__(self):
        return self

    def __exit__(self, *_):
        for item in (self.listener, *self.open):
            try:
                item.shutdown(socket.SHUT_RDWR)  # wakes a thread blocked on it
            except OSError:
                pass
            item.close()


def build(work):
    binary = work / "jobs"
    subprocess.run(
        ["g++", "-m32", "-std=c++17", "-O1", "-Wall", "-Wextra", "-DCTR_AP", "-DCTR_EXPANDED_AP", "-DASIO_STANDALONE",
         "-Iap", "-Iinclude", "-Iap/vendor/asio/include", "-Iap/vendor/json/include",
         *os.environ.get("TRACK_JOBS_FLAGS", "").split(),
         "tools/test-track-jobs.cpp", "ap/ap_custom_track_download.cpp", "ap/ap_track_registry.cpp",
         "ap/ap_track_consent.cpp", "-Wl,--wrap=getaddrinfo", "-lssl", "-lcrypto", "-pthread", "-o", binary],
        cwd=ROOT, check=True)
    return binary


def certificate(work):
    cert, key = work / "tls.pem", work / "tls-key.pem"
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1", "-subj", "/CN=fixture",
                    "-addext", "subjectAltName=" + ",".join("DNS:" + h for h in HOSTS), "-keyout", key, "-out", cert],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)
    return cert, context


def trial(command, work, cert, context, behaviour, mode, clients, extra=None):
    """Returns the seconds between asking to leave and the end of the process."""
    tracks = work / "tracks"
    tracks.mkdir(exist_ok=True)
    with Server(context, behaviour) as server:
        env = dict(os.environ, SSL_CERT_FILE=str(cert), FIXTURE_PORT=str(server.port), **(extra or {}))
        process = subprocess.Popen([*command, mode, str(tracks)], env=env, stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            for _ in range(clients):
                assert server.reached.acquire(timeout=20), f"{behaviour}: no request arrived"
            if behaviour in ("503", "429") or extra:
                time.sleep(0.15)  # let the client reach its own wait
            started = time.monotonic()
            out, err = process.communicate(b"q", timeout=30)
            elapsed = time.monotonic() - started
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    assert process.returncode == 0, f"{behaviour}/{mode}: exit {process.returncode}\n{err.decode()[-1500:]}"
    assert b"late 0" in out, f"{behaviour}/{mode}: a worker outlived the exit\n{out.decode()}"
    if mode in ("done", "download"):
        assert b"lists 2 2" in out, f"{behaviour}/{mode}: lists not loaded\n{out.decode()}{err.decode()[-1500:]}"
    assert not any(tracks.iterdir()), f"{behaviour}/{mode}: files left behind"
    return elapsed


CASES = (  # name, server behaviour, mode, clients to wait for, environment
    ("at once", "hello", "now", 0, None),
    ("silent before TLS", "hello", "key", 2, None),
    ("silent after the request", "request", "key", 2, None),
    ("503 retry wait", "503", "key", 2, None),
    ("429 retry wait", "429", "key", 1, None),  # the second client waits behind the first
    ("slow DNS", "hello", "key", 0, {"FIXTURE_DNS_MS": "5000"}),
    ("stalled download", "files", "download", 1, None),
    ("lists loaded", "files", "done", 0, None),
)


def run(command, work, cases=CASES):
    cert, context = certificate(work)
    failed = []
    for name, behaviour, mode, clients, extra in cases:
        try:
            times = [trial(command, work, cert, context, behaviour, mode, clients, extra) for _ in range(REPEAT)]
            limit = EXIT_LIMIT if mode != "done" else 20
            assert max(times) < limit, f"took {max(times):.2f} s to exit"
            print(f"ok   {name}: {len(times)} exits, slowest {max(times) * 1000:.0f} ms")
        except (AssertionError, subprocess.TimeoutExpired) as error:
            failed.append(name)
            print(f"FAIL {name}: {error}")
    return failed


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        failures = run([build(work)], work)
    raise SystemExit(f"{len(failures)} cases failed" if failures else 0)
