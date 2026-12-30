import base64, ctypes, glob, io, os, subprocess, sys, threading, time
from ctypes import wintypes as W
from PIL import ImageGrab

u = ctypes.windll.user32
u.SetProcessDPIAware()
u.SendMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u.SendMessageW.restype = ctypes.c_ssize_t
PROC = ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)

def text(h):
    b = ctypes.create_unicode_buffer(300)
    u.SendMessageW(h, 0x0D, 300, ctypes.addressof(b))  # WM_GETTEXT reads the text of another program's controls too
    return b.value
def cls(h):
    b = ctypes.create_unicode_buffer(100); u.GetClassNameW(h, b, 100); return b.value
def children(h=None):
    out = []
    f = PROC(lambda c, l: out.append(c) or True)
    if h: u.EnumChildWindows(h, f, 0)
    else: u.EnumWindows(f, 0)
    return out
def pid_of(h):
    p = W.DWORD(); u.GetWindowThreadProcessId(h, ctypes.byref(p)); return p.value
def tops(pid):
    return [h for h in children() if u.IsWindowVisible(h) and pid_of(h) == pid]
def clpid():
    o = subprocess.run('tasklist /FI "IMAGENAME eq codelite.exe" /NH /FO CSV', capture_output=True, text=True).stdout
    return int(o.split('","')[1]) if 'codelite.exe' in o else 0
def shot(tag, width=900):
    im = ImageGrab.grab().convert("RGB")
    im.thumbnail((width, width))
    b = io.BytesIO(); im.save(b, "JPEG", quality=45)
    print(f"SHOT {tag} {base64.b64encode(b.getvalue()).decode()}", flush=True)
def dump(pid):
    for h in tops(pid):
        print("TOP", cls(h), repr(text(h)), flush=True)
def key(vk, up=False):
    u.keybd_event(vk, 0, 2 if up else 0, 0)
def chord(*vks):
    for v in vks: key(v)
    for v in reversed(vks): key(v, True)
    time.sleep(0.5)

exe = None
subprocess.run([glob.glob("installer/*.exe")[0], "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", r"/DIR=C:\cl", "/TASKS="], check=True)
time.sleep(5); subprocess.run("taskkill /F /IM codelite.exe", capture_output=True)
exe = glob.glob(r"C:\cl\**\codelite.exe", recursive=True)[0]
print("exe", exe, os.path.getsize(exe), flush=True)

def session(tag, scheme):
    env = dict(os.environ)
    gdb = subprocess.Popen([r"C:\msys64\clang64\bin\gdb.exe", "-q", "-batch",
                            "-ex", "set print thread-events off", "-ex", "run", "-ex", "echo \\n=== STOPPED\\n",
                            "-ex", "x/i $pc", "-ex", "bt 30", "-ex", "info symbol $pc", "-ex", "info sharedlibrary",
                            "--args", exe],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, text=True, errors="replace")
    lines = []
    threading.Thread(target=lambda: [lines.append(l) for l in gdb.stdout], daemon=True).start()
    time.sleep(40)
    pid = clpid(); print("pid", pid, flush=True); dump(pid); shot(tag + "-start")
    def close_others():
        for _ in range(4):
            main = max(tops(pid), key=lambda h: len(children(h)))
            for h in tops(pid):
                if h != main:
                    print("closing", repr(text(h)), flush=True); u.PostMessageW(h, 0x10, 0, 0); time.sleep(3)
        return max(tops(pid), key=lambda h: len(children(h)))
    main = close_others()
    u.SetForegroundWindow(main); time.sleep(1); shot(tag + "-ready")
    def gdi():
        k = ctypes.windll.kernel32
        k.OpenProcess.restype = W.HANDLE
        h = k.OpenProcess(0x0400, False, pid)
        u.GetGuiResources.argtypes = [W.HANDLE, W.DWORD]
        n = u.GetGuiResources(h, 0)
        k.CloseHandle.argtypes = [W.HANDLE]; k.CloseHandle(h)
        return n
    if tag == "look":
        def find_bar():
            for c in children(main):
                if u.IsWindowVisible(c) and cls(c) in ("Edit", "RICHEDIT50W"):
                    r = W.RECT(); u.GetWindowRect(c, ctypes.byref(r))
                    print("EDIT", r.left, r.top, r.right, r.bottom, flush=True)
        def click_editor():
            r = W.RECT(); u.GetWindowRect(main, ctypes.byref(r))
            u.SetCursorPos(r.left + (r.right - r.left) * 2 // 3, (r.top + r.bottom) // 2)
            u.mouse_event(2, 0, 0, 0, 0); u.mouse_event(4, 0, 0, 0, 0); time.sleep(1)
        chord(0x11, ord('N')); time.sleep(3); click_editor()
        chord(0x11, ord('F')); time.sleep(5); find_bar(); shot("find-a", 1100)
        key(0x1B); key(0x1B, True); time.sleep(2); click_editor()
        chord(0x11, ord('W')); time.sleep(8); shot("closed", 1100)
        chord(0x11, ord('N')); time.sleep(3); click_editor()
        chord(0x11, 0xBB); time.sleep(3); shot("zoom-3s", 1100); time.sleep(20); shot("zoom-23s", 1100)
        chord(0x11, ord('F')); time.sleep(8); find_bar(); shot("find-b", 1100)
        key(0x1B); key(0x1B, True); time.sleep(2); click_editor()
        chord(0x11, 0xBD); time.sleep(20); shot("zoomback", 1100)
        chord(0x11, ord('W')); time.sleep(8); shot("closed-b", 1100)
        dump(pid)
    combos = [c for c in children(main) if cls(c) == "ComboBox" and u.IsWindowVisible(c) and text(c).startswith("VS Code")]
    print("combos", [text(c) for c in combos], [(cls(c), text(c)) for c in children(main) if "Combo" in cls(c)], flush=True)
    if combos and tag != "look":
        c = combos[0]
        r = W.RECT(); u.GetWindowRect(c, ctypes.byref(r))
        u.SetCursorPos((r.left + r.right) // 2, (r.top + r.bottom) // 2); time.sleep(0.5)
        u.mouse_event(2, 0, 0, 0, 0); u.mouse_event(4, 0, 0, 0, 0); time.sleep(1.5)
        for vk in [0x24] + [0x28] * (2 if "Light" in scheme else 1) + [0x0D]:
            key(vk); key(vk, True); time.sleep(1)
        time.sleep(3); print("now", text(c), flush=True)
    time.sleep(5); dump(pid); shot(tag + "-after")
    u.PostMessageW(main, 0x10, 0, 0)
    try:
        gdb.wait(timeout=60)
    except subprocess.TimeoutExpired:
        print("still running", flush=True); shot(tag + "-hang"); gdb.kill(); subprocess.run("taskkill /F /IM codelite.exe", capture_output=True)
    time.sleep(1)
    print("=== GDB " + tag, flush=True)
    start = next((i for i, l in enumerate(lines) if "=== STOPPED" in l), 0)
    print("".join(lines[max(0, start - 30):start + 50]), flush=True)
    for l in lines[start:]:
        if "codelite" in l.lower() or "libplugin" in l or "libcodelite" in l or "wx" in l:
            print("LIB", l.rstrip(), flush=True)

session("to-light", "VS Code Light")
session("to-dark", "VS Code Dark")
session("look", "")
