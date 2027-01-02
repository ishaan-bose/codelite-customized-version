from probe_common import *
import sys
VK.update({"0": 0x30, "f8": 0x77, "`": 0xC0})
sys.stdout.reconfigure(encoding="utf-8", errors="replace")

def all_windows():
    found = []
    def child(h, _):
        if user32.IsWindowVisible(h):
            found.append(h)
        return True
    def top(h, _):
        if user32.IsWindowVisible(h):
            found.append(h)
            user32.EnumChildWindows(h, PROC(child), 0)
        return True
    user32.EnumWindows(PROC(top), 0)
    return found

def text_of(hwnd):
    b = ctypes.create_unicode_buffer(512)
    user32.SendMessageW(hwnd, 0x000D, 512, b)
    return b.value

def real_press(label, wait=20):
    for _ in range(wait):
        for h in all_windows():
            if text_of(h).replace("&", "") == label and user32.IsWindowEnabled(h):
                r = wt.RECT()
                user32.GetWindowRect(h, ctypes.byref(r))
                click((r.left + r.right) // 2, (r.top + r.bottom) // 2)
                return True
        time.sleep(1)
    print("no button", label, flush=True)
    return False

def cpu(pid):
    h = kernel32.OpenProcess(0x1000, False, pid)
    c, e, k, u = (wt.FILETIME() for _ in range(4))
    kernel32.GetProcessTimes(h, ctypes.byref(c), ctypes.byref(e), ctypes.byref(k), ctypes.byref(u))
    kernel32.CloseHandle(h)
    return sum((f.dwHighDateTime << 32 | f.dwLowDateTime) for f in (k, u)) / 1e7

def settle(pid, label):
    began, at = time.time(), cpu(pid)
    last, quiet, done = at, 0, began
    while time.time() - began < 40 and quiet < 6:
        time.sleep(0.2)
        now = cpu(pid)
        if now - last < 0.02:
            quiet += 1
        else:
            quiet, done = 0, time.time()
        last = now
    print(f"TIMING {label}: {done - began:.1f} s, CPU {last - at:.1f} s", flush=True)

def class_of(h):
    b = ctypes.create_unicode_buffer(128)
    user32.GetClassNameW(h, b, 128)
    return b.value

def combos(tag):
    for h in all_windows():
        if class_of(h).lower() == "combobox":
            r = wt.RECT()
            user32.GetWindowRect(h, ctypes.byref(r))
            print("COMBO", tag, r.right - r.left, r.bottom - r.top, "item", user32.SendMessageW(h, 0x0154, -1, 0), text_of(h), flush=True)

print("screen", user32.GetSystemMetrics(0), user32.GetSystemMetrics(1), "dpi", user32.GetDpiForSystem(), flush=True)
configure({"LogVerbosity": 3})
p = start()
click(132, 207)
time.sleep(5)
real_press("Create")
time.sleep(40)
real_press("Not Now", 5)
time.sleep(3)
click(700, 200)
key("ctrl+`", 5)
real_press("OK", 5)
time.sleep(5)
combos("100")
shot("z100")
for n in range(6):
    key("ctrl+=", 0.15)
    for k in range(4):
        if n == 2:
            shot(f"during-{k}")
    settle(p.pid, f"zoom in {n + 1}")
    if n in (1, 3, 5):
        combos(f"in{n+1}")
        shot(f"z-in{n+1}")
click(600, 200, button="right")
time.sleep(2)
shot("menu-context")
key("esc", 1)
key("esc", 1)
key("ctrl+alt+0", 0.15)
settle(p.pid, "reset")
combos("reset")
shot("reset")
kill()
# can the screen scaling be changed without logging off?
for step in (1, 2):
    ok = user32.SystemParametersInfoW(0x009F, ctypes.c_uint(step), None, 1)
    time.sleep(5)
    r = subprocess.run(["powershell", "-NoProfile", "-Command", "Add-Type 'using System;using System.Runtime.InteropServices;public class D{[DllImport(\"user32.dll\")]public static extern uint GetDpiForSystem();}';[D]::GetDpiForSystem()"], capture_output=True, text=True)
    print("SCALING step", step, ok, "new process dpi", r.stdout.strip(), flush=True)
