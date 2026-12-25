"""Starts codelite-agent-guard the way CodeLite does, for the tests."""

import json
import os
import socket
import subprocess
import tempfile
import threading
import time


class Lock:
    def __init__(self, guard, project, command, *, kind="agent", network="none", hosts=(), home="", env=None,
                 readonly=(), snapshots=(), own_folders=(), own_scratch=(), heartbeat=True, cwd=None, writable=None, **popen):
        self.runtime = tempfile.mkdtemp(prefix="cl-lock-")
        os.makedirs(self.runtime + "/in", mode=0o700, exist_ok=True)
        self.events = []
        self.server = socket.socket(socket.AF_UNIX)
        self.server.bind(self.runtime + "/control.sock")
        self.server.listen(1)
        self.connection = None
        self.heartbeat = heartbeat
        spec = {
            "kind": kind, "command": command, "cwd": cwd or project, "writable": writable or [project],
            "readonly": list(readonly), "home": home, "env": env or {}, "network": network, "hosts": list(hosts),
            "runtime": self.runtime, "snapshots": list(snapshots),
            "own_folders": list(own_folders), "own_scratch": list(own_scratch),
            "upstream_proxy": os.environ.get("CODELITE_TEST_UPSTREAM_PROXY", ""),
        }
        path = self.runtime + "/spec.json"
        with os.fdopen(os.open(path, os.O_WRONLY | os.O_CREAT, 0o600), "w") as f:
            json.dump(spec, f)
        popen.setdefault("stdin", subprocess.DEVNULL)
        popen.setdefault("stdout", subprocess.PIPE)
        popen.setdefault("stderr", subprocess.STDOUT)
        self.process = subprocess.Popen([guard, "run", path], **popen)
        self.closed = False
        threading.Thread(target=self._serve, daemon=True).start()

    def _serve(self):
        self.server.settimeout(10)
        try:
            self.connection, _ = self.server.accept()
        except OSError:
            return
        self.connection.settimeout(0.5)
        text = b""
        while not self.closed:
            try:
                if self.heartbeat:
                    self.connection.send(b"h")
                data = self.connection.recv(4096)
                if not data:
                    return
                text += data
                while b"\n" in text:
                    line, text = text.split(b"\n", 1)
                    self.events.append(json.loads(line))
            except socket.timeout:
                pass
            except OSError:
                return

    def wait_event(self, name, timeout=15):
        end = time.time() + timeout
        while time.time() < end:
            for event in self.events:
                if event["event"] == name:
                    return event
            time.sleep(0.01)
        raise AssertionError(f"no '{name}' from the guard, got {self.events}")

    def stop(self):
        begin = time.time()
        self.connection.send(b"s")
        event = self.wait_event("stopped")
        event["seen_ms"] = int((time.time() - begin) * 1000)
        return event

    def vanish(self):
        """CodeLite crashed: the connection ends"""
        self.closed = True
        self.connection.shutdown(socket.SHUT_RDWR)
        self.connection.close()

    def output(self, timeout=60):
        out, _ = self.process.communicate(timeout=timeout)
        return out.decode(errors="replace")
