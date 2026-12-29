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
                user32.PostMessageW(h, 0x00F5, 0, 0)  # BM_CLICK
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
for _ in range(120):
    if os.path.exists(os.path.join(msys, r"usr\bin\bash.exe")):
        break
    time.sleep(1)
time.sleep(5)
state("before stop")
shot("running")
click("Stop")
time.sleep(60)
state("after stop")
shot("after-stop")
click("Download and Install")
for _ in range(90):
    time.sleep(10)
    if any(t.startswith("Everything that you ticked") or "was not installed" in t for t in texts()):
        break
time.sleep(5)
state("after install")
shot("after-install")
print("\n---\n".join(texts()), flush=True)
subprocess.run(["taskkill", "/f", "/t", "/pid", str(p.pid)])
time.sleep(5)
# The uninstaller, with "yes, remove the tools"
subprocess.Popen([r"C:\codelite-fork-test\unins000.exe"])
time.sleep(5)
click("Yes")
time.sleep(5)
shot("uninstall-question")
click("Yes")
time.sleep(90)
shot("uninstall-next")
click("Yes")
time.sleep(10)
click("OK", 15)
print("tools folder after uninstall:", os.path.exists(tools), "settings kept:", os.path.exists(conf))
