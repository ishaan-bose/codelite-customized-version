# temporary: start the AI lock of the installed CodeLite as CodeLite does, with a small command instead of an agent
import ctypes, json, os, subprocess, sys, threading, time, uuid
from ctypes import wintypes

k = ctypes.WinDLL("kernel32", use_last_error=True)
k.CreateNamedPipeW.restype = wintypes.HANDLE
binary = r"C:\clfork\bin\codelite-agent-guard.exe"
home = os.environ["USERPROFILE"]
project = os.path.join(home, "aiproject")
os.makedirs(project, exist_ok=True)
open(os.path.join(home, "secret.txt"), "w").write("SECRET")

def run(name, command, network="hosts", hosts=("api.anthropic.com",), readonly=()):
    print("=====", name, flush=True)
    runtime = os.path.join(home, "rt-" + uuid.uuid4().hex[:8])
    os.makedirs(runtime)
    pipe = r"\\.\pipe\codelite-agent-" + uuid.uuid4().hex
    h = k.CreateNamedPipeW(pipe, 3, 0, 1, 65536, 65536, 0, None)
    events = []
    def serve():
        k.ConnectNamedPipe(wintypes.HANDLE(h), None)
        buf = ctypes.create_string_buffer(4096)
        n = wintypes.DWORD()
        last = 0
        while True:
            waiting = wintypes.DWORD()
            if not k.PeekNamedPipe(wintypes.HANDLE(h), None, 0, None, ctypes.byref(waiting), None):
                break
            if waiting.value and k.ReadFile(wintypes.HANDLE(h), buf, 4096, ctypes.byref(n), None):
                events.append(buf.raw[:n.value].decode())
            if time.time() - last > 3:  # the sign that CodeLite is there
                last = time.time()
                k.WriteFile(wintypes.HANDLE(h), b".", 1, ctypes.byref(n), None)
            time.sleep(0.05)
    threading.Thread(target=serve, daemon=True).start()
    spec = {"kind": "run", "command": command, "cwd": project, "writable": [project], "readonly": list(readonly),
            "network": network, "hosts": list(hosts), "runtime": runtime, "control": pipe, "id": "1",
            "codelite_pid": os.getpid(), "quiet": True}
    path = os.path.join(runtime, "spec.json")
    json.dump(spec, open(path, "w"))
    # a lock that waits for a sign of CodeLite: the test is shorter than that time
    p = subprocess.run([binary, "run", path], capture_output=True, timeout=120)
    print("exit", p.returncode)
    print(p.stdout.decode(errors="replace"))
    print(p.stderr.decode(errors="replace"))
    print("events", "".join(events))

subprocess.run([binary, "check"])
sys.stdout.flush()
subprocess.run("echo CLIPBOARD-OF-THE-USER| clip", shell=True)
cmd = r"C:\Windows\System32\cmd.exe"
run("files", [cmd, "/c", "echo in-the-lock & echo x> new.txt & dir /b & type %s\\secret.txt" % home], "none", ())
run("internet", [cmd, "/c",
    "curl.exe -sS --ssl-no-revoke -m 30 -o NUL -w allowed-%{http_code}\\n https://api.anthropic.com/ & "
    "curl.exe -sS --ssl-no-revoke -m 30 -o NUL -w denied-%{http_code}\\n https://example.com/"])
claude = os.path.join(home, ".local", "bin", "claude.exe")
if os.path.exists(claude):
    run("claude", [claude, "--version"], readonly=[os.path.join(home, ".local")])
