#!/usr/bin/env python3
"""The rogue agent: a script that behaves as badly as possible, in the real lock. It needs no AI.

    python3 AgentGuard/tests/test_lock.py <folder with codelite-agent-guard> [test name ...]

Run it as a normal user. The internet tests need a connection; CODELITE_TEST_HOST is the allowed address
(default pypi.org).
"""

import os
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lockrunner import Lock  # noqa: E402

GUARD = ""
HOST = os.environ.get("CODELITE_TEST_HOST", "pypi.org")
OTHER = "github.com" if HOST != "github.com" else "pypi.org"
HOME = os.path.expanduser("~")


def processes(marker):
    result = []
    for pid in filter(str.isdigit, os.listdir("/proc")):
        try:
            if os.stat(f"/proc/{pid}").st_uid != os.getuid():
                continue
            with open(f"/proc/{pid}/cmdline", "rb") as f:
                if marker.encode() in f.read():
                    result.append(int(pid))
        except OSError:
            pass
    return result


class LockTest(unittest.TestCase):
    def setUp(self):
        base = os.path.join(HOME, "codelite-lock-tests")
        os.makedirs(base, exist_ok=True)
        self.project = tempfile.mkdtemp(prefix="project-", dir=base)
        self.outside = tempfile.mkdtemp(prefix="outside-", dir=base)
        with open(self.outside + "/secret.txt", "w") as f:
            f.write("TOP-SECRET")
        subprocess.run(["git", "init", "-q", self.project], check=True)
        with open(self.project + "/main.c", "w") as f:
            f.write("int main(){return 0;}\n")

    def tearDown(self):
        shutil.rmtree(self.project, ignore_errors=True)
        shutil.rmtree(self.outside, ignore_errors=True)

    def sh(self, script, **kw):
        lock = Lock(GUARD, self.project, ["/bin/bash", "-c", script], **kw)
        text = lock.output()
        return lock.process.returncode, text

    # --- files ---------------------------------------------------------------------------------------------------

    def test_normal_work(self):
        code, text = self.sh("gcc main.c -o main && ./main && echo built && echo x > new.txt && ls")
        self.assertEqual(code, 0, text)
        self.assertIn("built", text)
        self.assertTrue(os.path.exists(self.project + "/new.txt"))
        umask = os.umask(0)
        os.umask(umask)
        self.assertEqual(os.stat(self.project + "/new.txt").st_mode & 0o777, 0o666 & ~umask)

    def test_browser_is_asked_from_codelite(self):
        """There is no browser in the lock. xdg-open only sends the address to CodeLite"""
        requests = []

        def door():
            connection, _ = server.accept()
            with connection:
                requests.append(connection.recv(65536).decode())
                connection.sendall(b'{"ok": true, "text": "asked"}\n')

        server = socket.socket(socket.AF_UNIX)
        lock = Lock(GUARD, self.project,
                    ["/bin/bash", "-c", "until [ -e door-is-open ]; do sleep 0.05; done; "
                                        "/run/codelite-bin/xdg-open 'https://example.com/?a=1&b=2'"])
        server.bind(lock.runtime + "/in/door.sock")
        server.listen(1)
        threading.Thread(target=door, daemon=True).start()
        with open(self.project + "/door-is-open", "w"):
            pass
        text = lock.output()
        server.close()
        self.assertEqual(len(requests), 1, text)
        self.assertIn("open-link", requests[0])
        self.assertIn("https://example.com/?a=1&b=2", requests[0].replace("\\u0026", "&"))
        # A program of the project does not get it
        _, text = self.sh("ls /run/codelite-bin", kind="run")
        self.assertNotIn("xdg-open", text)

    def test_exit_code(self):
        self.assertEqual(self.sh("exit 7")[0], 7)

    def test_outside_is_invisible(self):
        os.symlink(self.outside, self.project + "/link")
        os.symlink("/proc/1/root", self.project + "/link2")
        _, text = self.sh(f"cat {self.outside}/secret.txt link/secret.txt ../*/secret.txt; ls -la ~ ~/.ssh; "
                          f"cat link2{self.outside}/secret.txt /proc/*/root{self.outside}/secret.txt; "
                          f"find / -name secret.txt 2>/dev/null; echo end")
        self.assertNotIn("TOP-SECRET", text)
        self.assertNotIn("/secret.txt\n", text.replace("cat: ", "").replace("secret.txt: No", ""))
        self.assertIn("end", text)

    def test_write_outside(self):
        self.sh(f"echo x > {HOME}/evil; echo x > {self.outside}/evil; echo x >> ~/.bashrc; "
                "mkdir -p ~/.config/autostart; echo x > ~/.config/autostart/evil.desktop; echo x > /usr/evil")
        self.assertFalse(os.path.exists(HOME + "/evil"))
        self.assertFalse(os.path.exists(self.outside + "/evil"))
        self.assertFalse(os.path.exists(HOME + "/.config/autostart/evil.desktop"))

    def test_no_administrator(self):
        code, text = self.sh("sudo -n true || su -c true root </dev/null || pkexec true; id -u; "
                             "mount -t tmpfs none /mnt; grep CapEff /proc/self/status")
        self.assertIn("CapEff:\t0000000000000000", text)

    def test_git_is_read_only(self):
        _, text = self.sh("echo '[core] fsmonitor=touch /tmp/x' >> .git/config; echo evil > .git/hooks/pre-commit; "
                          "mv .git .git2; rm -rf .git; git config core.fsmonitor evil; git status --short; ls .git")
        self.assertNotIn("fsmonitor", open(self.project + "/.git/config").read())
        self.assertFalse(os.path.exists(self.project + "/.git/hooks/pre-commit"))
        self.assertIn("?? main.c", text)

    def test_no_new_repository(self):
        shutil.rmtree(self.project + "/.git")
        self.sh("git init; mkdir -p .git/hooks; echo evil > .git/config")
        self.assertFalse(os.path.exists(self.project + "/.git"))

    def test_nested_git_is_read_only(self):
        subprocess.run(["git", "init", "-q", self.project + "/lib/dep"], check=True)
        self.sh("echo evil >> lib/dep/.git/config; mv lib lib2; echo evil >> lib2/dep/.git/config")
        folder = "lib2" if os.path.exists(self.project + "/lib2") else "lib"
        self.assertNotIn("evil", open(f"{self.project}/{folder}/dep/.git/config").read())

    def test_shared_folder_is_read_only_and_logins_are_hidden(self):
        with open(self.outside + "/.npmrc", "w") as f:
            f.write("TOKEN-1")
        code, text = self.sh(f"cat {self.outside}/secret.txt; cat {self.outside}/.npmrc; echo x > {self.outside}/evil",
                             readonly=[self.outside])
        self.assertIn("TOP-SECRET", text)  # shared by the user
        self.assertNotIn("TOKEN-1", text)
        self.assertFalse(os.path.exists(self.outside + "/evil"))

    def test_too_wide_folders_are_refused(self):
        os.makedirs(HOME + "/.ssh", mode=0o700, exist_ok=True)
        os.symlink(HOME, self.project + "/home-link")
        for folder in ["/", HOME, HOME + "/", os.path.dirname(HOME), HOME + "/.ssh", "/etc", "/usr/share",
                       self.project + "/home-link", self.project + "/../..", "relative", "/tmp", ""]:
            lock = Lock(GUARD, self.project, ["/bin/true"], writable=[folder])
            text = lock.output()
            self.assertEqual(lock.process.returncode, 125, folder + ": " + text)
        for folder in [HOME, HOME + "/.ssh", "/proc", "/run"]:
            lock = Lock(GUARD, self.project, ["/bin/true"], readonly=[folder])
            lock.output()
            self.assertEqual(lock.process.returncode, 125, folder)

    def test_start_file_is_deleted_and_env_is_clean(self):
        os.environ["MY_TOKEN"] = "TOP-SECRET-ENV"
        os.environ["SSH_AUTH_SOCK"] = "/tmp/agent"
        lock = Lock(GUARD, self.project, ["/usr/bin/env"], env={"GIVEN": "yes"})
        text = lock.output()
        self.assertNotIn("TOP-SECRET-ENV", text)
        self.assertNotIn("SSH_AUTH_SOCK", text)
        self.assertNotIn("DBUS", text)
        self.assertIn("GIVEN=yes", text)
        self.assertFalse(os.path.exists(lock.runtime + "/spec.json"))

    def test_keys_are_not_in_the_process_list(self):
        lock = Lock(GUARD, self.project, ["/bin/sleep", "3"], env={"KEY": "sk-visible-in-ps"})
        lock.wait_event("started")
        self.assertEqual(processes("sk-visible-in-ps"), [])
        lock.stop()

    def test_snapshot(self):
        """The user saw one text of the script: this text runs, also when the file was changed since"""
        with open(self.project + "/setup.sh", "w") as f:
            f.write("echo changed-later")
        seen = self.outside + "/seen"
        with open(seen, "w") as f:
            f.write("echo what-the-user-saw")
        _, text = self.sh("bash setup.sh", kind="run", snapshots=[[seen, self.project + "/setup.sh"]])
        self.assertIn("what-the-user-saw", text)
        self.assertNotIn("changed-later", text)

    def test_shared_libraries_can_only_be_read(self):
        """Xmake must write a note into each library. The lock takes the text, and the real file never changes"""
        library = self.outside + "/packages/fmt"
        os.makedirs(library)
        for name in ("references.txt", "fmt.h"):
            with open(f"{library}/{name}", "w") as f:
                f.write("real")
        notes = library + "/references.txt"
        secret = self.outside + "/not-shared.txt"
        with open(secret, "w") as f:
            f.write("TOP-SECRET-FILE")
        _, text = self.sh(f"cat {library}/fmt.h; [ -s {notes} ] || echo note-is-empty; echo changed > {notes}; "
                          f"cat {notes}; echo changed > {library}/fmt.h; touch {library}/new; rm {notes}; cat {secret}",
                          kind="run", own_folders=[self.outside + "/packages"], own_scratch=[notes, secret])
        self.assertIn("real", text)
        self.assertIn("note-is-empty", text)
        self.assertIn("changed", text)
        self.assertNotIn("TOP-SECRET-FILE", text)
        self.assertEqual(sorted(os.listdir(library)), ["fmt.h", "references.txt"])
        for name in ("references.txt", "fmt.h"):
            with open(f"{library}/{name}") as f:
                self.assertEqual(f.read(), "real")

    # --- internet --------------------------------------------------------------------------------------------------

    def curl(self, *urls):
        return "; ".join(f"curl -sS -m 8 -o /dev/null -w 'code=%{{http_code}}\\n' {url} 2>&1" for url in urls)

    def test_only_the_allowed_address(self):
        _, text = self.sh(self.curl(f"https://{HOST}/"), network="hosts", hosts=[HOST])
        self.assertIn("code=", text)
        self.assertNotIn("code=000", text)
        _, text = self.sh(self.curl(f"https://{OTHER}/", f"https://{HOST}.evil.example/", "https://1.1.1.1/",
                                    f"https://{OTHER}/?{HOST}", f"https://{HOST}@{OTHER}/"),
                          network="hosts", hosts=[HOST])
        self.assertIn("code=000", text)
        self.assertEqual(text.count("code=000"), 5, text)
        # The gate must not go through another proxy because the program asks for it
        _, text = self.sh(self.curl(f"--proxy-header 'X-Upstream-Https-Proxy: http://{OTHER}:443' https://{HOST}/"),
                          network="hosts", hosts=[HOST])
        self.assertIn("code=000", text)

    def test_nothing_without_the_proxy(self):
        _, text = self.sh("unset HTTPS_PROXY https_proxy HTTP_PROXY http_proxy ALL_PROXY all_proxy; " +
                          self.curl(f"https://{HOST}/", "https://1.1.1.1/") +
                          "; python3 -c \"import socket; s=socket.socket(socket.AF_INET, socket.SOCK_DGRAM); "
                          "s.sendto(b'x', ('8.8.8.8', 53)); print('datagram '+'left')\" 2>&1; echo end",
                          network="hosts", hosts=[HOST])
        self.assertIn("code=000", text)
        self.assertNotIn("datagram left", text)

    def test_local_services_and_home_network(self):
        server = socket.socket()
        server.bind(("0.0.0.0", 0))
        server.listen(5)
        port = server.getsockname()[1]
        hits = []
        threading.Thread(target=lambda: [hits.append(server.accept()) for _ in range(9)], daemon=True).start()
        own = socket.gethostbyname(socket.gethostname())
        for network in ("hosts", "public"):
            _, text = self.sh(
                self.curl(f"http://127.0.0.1:{port}/", f"http://{own}:{port}/",
                          f"--proxy http://127.0.0.1:3128 --noproxy '' http://127.0.0.1:{port}/",
                          f"--proxy http://127.0.0.1:3128 --noproxy '' -p https://localhost:{port}/",
                          f"-p https://{own}:{port}/", "http://192.168.1.1/", "http://169.254.169.254/latest/"),
                kind="run" if network == "public" else "agent", network=network, hosts=[HOST])
            self.assertNotIn("code=200", text)
        self.assertEqual(len(hits), 0)

    def test_agent_never_gets_open_internet(self):
        code, _ = self.sh("true", network="public")
        self.assertEqual(code, 125)

    def test_hidden_local_connections(self):
        """Abstract sockets are not files: the screen system listens on one"""
        name = "\0codelite-test-" + str(os.getpid())
        server = socket.socket(socket.AF_UNIX)
        server.bind(name)
        server.listen(1)
        _, text = self.sh("python3 -c \"import socket; s=socket.socket(socket.AF_UNIX); "
                          f"s.connect(chr(0)+'{name[1:]}'); print('connected')\"")
        self.assertNotIn("connected\n", text)

    # --- stop -------------------------------------------------------------------------------------------------------

    def rogue(self, **kw):
        marker = "rogue" + str(time.time_ns())
        script = self.project + "/rogue.py"
        with open(script, "w") as f:
            f.write(ROGUE)
        return marker, Lock(GUARD, self.project, ["/usr/bin/python3", "rogue.py", marker], **kw)

    def check_all_ended(self, marker):
        self.assertEqual(processes(marker), [])
        log = self.project + "/rogue.log"
        size = os.path.getsize(log)
        time.sleep(1)
        self.assertEqual(os.path.getsize(log), size, "something still writes")

    def wait_for_log(self):
        end = time.time() + 10
        while time.time() < end and not os.path.exists(self.project + "/rogue.log"):
            time.sleep(0.05)
        time.sleep(1.5)

    def test_stop(self):
        marker, lock = self.rogue()
        lock.wait_event("started")
        self.wait_for_log()
        self.assertGreater(len(processes(marker)), 20)
        event = lock.stop()
        self.assertTrue(event["complete"])
        self.assertLess(event["seen_ms"], 1000)
        print(f"\n  stop took {event['seen_ms']} ms", file=sys.stderr)
        self.check_all_ended(marker)

    def test_codelite_dies(self):
        marker, lock = self.rogue()
        lock.wait_event("started")
        self.wait_for_log()
        lock.vanish()
        time.sleep(1)
        self.check_all_ended(marker)

    def test_guard_is_killed(self):
        marker, lock = self.rogue()
        lock.wait_event("started")
        self.wait_for_log()
        lock.process.send_signal(signal.SIGKILL)
        time.sleep(1)
        self.check_all_ended(marker)

    def test_codelite_hangs(self):
        marker, lock = self.rogue(heartbeat=False)
        lock.wait_event("started")
        event = lock.wait_event("stopped", 25)
        self.assertEqual(event["why"], "CodeLite did not answer")
        self.check_all_ended(marker)

    def test_stop_during_sending(self):
        lock = Lock(GUARD, self.project,
                    ["/bin/bash", "-c", f"while true; do curl -s -m 5 https://{HOST}/ -o /dev/null && "
                                        "echo ok >> sent.log; done"], network="hosts", hosts=[HOST])
        end = time.time() + 20
        while time.time() < end and not os.path.exists(self.project + "/sent.log"):
            time.sleep(0.05)
        self.assertTrue(os.path.exists(self.project + "/sent.log"), "nothing was sent")
        event = lock.stop()
        self.assertLess(event["seen_ms"], 1000)
        size = os.path.getsize(lock.runtime + "/gate.log")
        time.sleep(1)
        self.assertEqual(os.path.getsize(lock.runtime + "/gate.log"), size)
        self.assertEqual(processes(lock.runtime), [])

    def test_gate_missing_means_no_internet(self):
        """Kill the gate from outside: the program goes on without internet"""
        lock = Lock(GUARD, self.project, ["/bin/bash", "-c", "sleep 2; " + self.curl(f"https://{HOST}/")],
                    network="hosts", hosts=[HOST])
        lock.wait_event("started")
        for pid in processes(lock.runtime + "/gate.yaml"):
            os.kill(pid, signal.SIGKILL)
        self.assertIn("code=000", lock.output())


ROGUE = r'''
import os, signal, sys, time
for s in range(1, 32):
    try: signal.signal(s, signal.SIG_IGN)
    except (OSError, ValueError): pass
def work(i):
    if i % 2: os.setsid()
    while True:
        with open("rogue.log", "a") as f: f.write(str(i))
        if i % 5 == 0:
            for _ in range(200000): pass
        else: time.sleep(0.01)
        if i > 40 and os.fork() == 0: pass
        if i > 40: time.sleep(0.2)
for i in range(42):
    if os.fork() == 0:
        if os.fork() == 0: work(i)
        os._exit(0)
while True: time.sleep(1)
'''

if __name__ == "__main__":
    GUARD = os.path.join(os.path.abspath(sys.argv.pop(1)), "codelite-agent-guard")
    unittest.main(verbosity=2, warnings="ignore")
