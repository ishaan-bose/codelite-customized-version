# Temporary: Set Up This Computer and the uninstaller on a real Windows, clicked like a user does
import base64, ctypes, ctypes.wintypes as wt, io, json, os, subprocess, time
from PIL import ImageGrab
user32 = ctypes.windll.user32
exe = r"C:\codelite-fork-test\bin\codelite.exe"
conf = os.path.join(os.environ["APPDATA"], "CodeLiteFork-PLACEHOLDER", "config", "codelite.conf")
tools = os.path.join(os.environ["LOCALAPPDATA"], "CodeLite", "tools")
msys = os.path.join(tools, "msys64")
PROC = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)

def text_of(hwnd):
    b = ctypes.create_unicode_buffer(512)
    user32.SendMessageW(hwnd, 0x000D, 512, b)
    return b.value

def windows():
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

def click(label, wait=60):
    for _ in range(wait):
        for h in windows():
            if text_of(h).replace("&", "") == label and user32.IsWindowEnabled(h):
                user32.SetForegroundWindow(user32.GetAncestor(h, 2))  # BM_CLICK needs the active window
                time.sleep(1)
                user32.PostMessageW(h, 0x00F5, 0, 0)
                print("clicked", label, flush=True)
                return True
        time.sleep(1)
    print("no button", label, flush=True)
    return False

def texts():
    return [t for t in (text_of(h) for h in windows()) if len(t) > 15][-40:]

def shot(name):
    out = io.BytesIO()
    ImageGrab.grab().convert("RGB").save(out, "JPEG", quality=55)
    print(f"SHOT {name} " + base64.b64encode(out.getvalue()).decode(), flush=True)

def state(label):
    print(label, {n: os.path.exists(os.path.join(tools, n)) for n in
          ["msys64", r"msys64\.codelite-ready", r"msys64\ucrt64\share\xmake\xmake.exe", "msys2-base.sfx.exe"]}, flush=True)

os.makedirs(os.path.dirname(conf), exist_ok=True)
json.dump({"General": {"BootstrapCompleted": True, "setup/show-computer-window": True, "theme/app_scheme": "Monokai"}},
          open(conf, "w", encoding="utf-8"))
p = subprocess.Popen([exe])
time.sleep(25)
shot("setup-window")
click("Download and Install")
for _ in range(180):
    if os.path.exists(os.path.join(msys, ".codelite-ready")):
        break
    time.sleep(1)
time.sleep(45)  # in the middle of the downloads of pacman
state("before stop")
shot("running")
click("Stop")
time.sleep(90)
state("after stop")
shot("after-stop")
print("\n---\n".join(texts()), flush=True)
os.system('tasklist | findstr /i "pacman gpg bash dirmngr"')
