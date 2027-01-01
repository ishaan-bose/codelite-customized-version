from common import *
files = sample_files()
configure()
p = start(*files)
time.sleep(5)
shot("start")

def cpu(pid):
    h = kernel32.OpenProcess(0x1000, False, pid)
    c, e, k, u = (wt.FILETIME() for _ in range(4))
    kernel32.GetProcessTimes(h, ctypes.byref(c), ctypes.byref(e), ctypes.byref(k), ctypes.byref(u))
    kernel32.CloseHandle(h)
    return sum((f.dwHighDateTime << 32 | f.dwLowDateTime) for f in (k, u)) / 1e7

def settle(pid, label):
    began, last, quiet, at = time.time(), cpu(pid), 0, cpu(pid)
    while time.time() - began < 40 and quiet < 5:
        time.sleep(0.2)
        now = cpu(pid)
        quiet = quiet + 1 if now - last < 0.02 else 0
        last = now
    print(f"TIMING {label}: {time.time() - began - 1:.1f} s, CPU {last - at:.1f} s", flush=True)

for n in range(3):
    key("ctrl+=", 0.15)
    settle(p.pid, f"zoom in {n + 1}")
    shot(f"zoom-{n + 1}")
key("ctrl+-", 0.15)
settle(p.pid, "zoom out")

# Where the time goes: look at the main thread while a zoom step runs
gdb = r"C:\msys64\clang64\bin\gdb.exe"
for n, delay in enumerate([0.4, 1.0, 1.8, 2.6, 3.4, 0.7]):
    key("ctrl+=" if n % 2 == 0 else "ctrl+-", 0.1)
    time.sleep(delay)
    out = subprocess.run([gdb, "-batch", "-p", str(p.pid), "-ex", "thread 1", "-ex", "bt 45"],
                         capture_output=True, text=True, timeout=300)
    lines = [l[:230] for l in out.stdout.splitlines() if l.startswith("#")]
    print(f"STACK {n} after {delay}\n" + "\n".join(lines), flush=True)
    settle(p.pid, f"after sample {n}")
kill()
