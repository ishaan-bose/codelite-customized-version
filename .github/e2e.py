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

gdb = r"C:\msys64\clang64\bin\gdb.exe"
count = [0]
def windows_count():
    n = [0]
    def child(h, _):
        n[0] += 1
        return True
    def top(h, _):
        user32.EnumChildWindows(h, PROC(child), 0)
        return True
    for h, _ in main_window():
        top(h, 0)
    print("child windows", n[0], flush=True)
windows_count()
import collections, random
for n in range(70):
    key("ctrl+=" if n % 2 == 0 else "ctrl+-", 0.1)
    time.sleep(0.3 + random.random() * 5.5)
    out = subprocess.run([gdb, "-batch", "-p", str(p.pid), "-ex", "thread 1", "-ex", "bt 120"],
                         capture_output=True, text=True, timeout=300)
    frames = []
    for line in out.stdout.splitlines():
        if line.startswith("#") and frames[-1:] != [line]:
            name = line.split(" in ", 1)[-1].split(" () from")[0]
            name = name.split(" (")[0][:90]
            module = line.rsplit("\\", 1)[-1].rsplit("/", 1)[-1]
            frames.append(name + " @" + module if " from " in line else name)
    print(f"S{n} " + " < ".join(f.replace("wxmsw334u_clang_x64_custom!", "wx!").replace(" @wxmsw334u_clang_x64_custom.dll", "") for f in frames[1:]
                               if "ntdll" not in f), flush=True)
    settle(p.pid, f"after sample {n}")
kill()
