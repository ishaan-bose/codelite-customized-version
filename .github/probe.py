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
                            "-ex", "x/i $pc", "-ex", "bt 40", "-ex", "info symbol $pc", "-ex", "info sharedlibrary codelite",
                            "-ex", "info files", "--args", exe],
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
    combos = [c for c in children(main) if cls(c) == "ComboBox" and u.IsWindowVisible(c) and text(c).startswith("VS Code")]
    print("combos", [text(c) for c in combos], [(cls(c), text(c)) for c in children(main) if "Combo" in cls(c)], flush=True)
    if combos:
        c = combos[0]
        wanted = ctypes.create_unicode_buffer(scheme)
        r = u.SendMessageW(c, 0x14D, -1, ctypes.addressof(wanted))
        items = []
        for i in range(u.SendMessageW(c, 0x146, 0, 0)):
            item = ctypes.create_unicode_buffer(200); u.SendMessageW(c, 0x148, i, ctypes.addressof(item)); items.append(item.value)
        print("items", items, flush=True)
        print("select", r, flush=True)
        u.PostMessageW(u.GetParent(c), 0x111, (1 << 16) | (u.GetDlgCtrlID(c) & 0xffff), c)
    time.sleep(5); dump(pid); shot(tag + "-after")
    u.PostMessageW(main, 0x10, 0, 0)
    try:
        gdb.wait(timeout=60)
    except subprocess.TimeoutExpired:
        print("still running", flush=True); shot(tag + "-hang"); gdb.kill(); subprocess.run("taskkill /F /IM codelite.exe", capture_output=True)
    time.sleep(1)
    print("=== GDB " + tag, flush=True)
    print("".join(lines[-90:]), flush=True)

session("to-light", "VS Code Light")
session("to-dark", "VS Code Dark")
