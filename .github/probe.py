import base64, ctypes, glob, io, os, subprocess, sys, threading, time
from ctypes import wintypes as W
from PIL import ImageGrab

u = ctypes.windll.user32
u.SetProcessDPIAware()
u.SendMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u.SendMessageW.restype = ctypes.c_ssize_t
PROC = ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)

def text(h):
    b = ctypes.create_unicode_buffer(300); u.GetWindowTextW(h, b, 300); return b.value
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
    # Close the windows of the first start
    for h in tops(pid):
        t = text(h)
        if cls(h) == "#32770" or "Set Up" in t or "Wizard" in t:
            u.PostMessageW(h, 0x10, 0, 0); time.sleep(2)
    time.sleep(3); dump(pid)
    main = max(tops(pid), key=lambda h: len(children(h)))
    u.SetForegroundWindow(main); time.sleep(1)
    chord(0x12, ord('O'))  # Alt+O: Settings
    time.sleep(6); dump(pid); shot(tag + "-settings")
    dlg = [h for h in tops(pid) if "Settings" in text(h)]
    if dlg:
        dlg = dlg[0]
        combos = [c for c in children(dlg) if cls(c) == "ComboBox" and u.IsWindowVisible(c)]
        print("combos", len(combos), flush=True)
        c = combos[0]
        r = u.SendMessageW(c, 0x14D, -1, ctypes.cast(ctypes.c_wchar_p(scheme), ctypes.c_void_p).value)  # CB_SELECTSTRING
        print("select", r, flush=True)
        u.PostMessageW(u.GetParent(c), 0x111, (1 << 16) | (u.GetDlgCtrlID(c) & 0xffff), c)  # CBN_SELCHANGE
        time.sleep(3); shot(tag + "-chosen")
        for label in ("&Apply", "Apply", "&OK", "OK"):
            for b in children(dlg):
                if cls(b) == "Button" and text(b) == label and u.IsWindowEnabled(b):
                    print("click", label, flush=True); u.SetForegroundWindow(dlg); time.sleep(0.5)
                    u.PostMessageW(b, 0xF5, 0, 0); time.sleep(5)
    time.sleep(5); dump(pid); shot(tag + "-after")
    for h in tops(pid):
        if h != main: u.PostMessageW(h, 0x10, 0, 0); time.sleep(1)
    u.PostMessageW(main, 0x10, 0, 0)
    try:
        gdb.wait(timeout=60)
    except subprocess.TimeoutExpired:
        print("still running", flush=True); shot(tag + "-hang"); gdb.kill(); subprocess.run("taskkill /F /IM codelite.exe", capture_output=True)
    time.sleep(1)
    print("=== GDB " + tag, flush=True)
    print("".join(lines[-90:]), flush=True)

session("dark", "VS Code Dark")
session("light", "VS Code Light")
