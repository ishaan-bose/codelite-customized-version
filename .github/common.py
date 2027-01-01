# Temporary: checks on GitHub's Windows of the installer of the Windows work. Removed afterwards
import base64, ctypes, ctypes.wintypes as wt, io, json, os, subprocess, time
from PIL import ImageGrab
user32 = ctypes.windll.user32
kernel32 = ctypes.windll.kernel32
user32.SetProcessDPIAware()
exe = r"C:\codelite-fork-test\bin\codelite.exe"
data = os.path.join(os.environ["APPDATA"], "CodeLiteFork-PLACEHOLDER")
conf = os.path.join(data, "config", "codelite.conf")
PROC = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
work = r"C:\clt\work"

def shot(name):
    out = io.BytesIO()
    ImageGrab.grab().convert("RGB").save(out, "JPEG", quality=55)
    print(f"SHOT {name} " + base64.b64encode(out.getvalue()).decode(), flush=True)

VK = {"ctrl": 0x11, "shift": 0x10, "alt": 0x12, "enter": 0x0D, "esc": 0x1B, "end": 0x23, "home": 0x24,
      "down": 0x28, "up": 0x26, "left": 0x25, "right": 0x27, "tab": 9, "back": 8, "space": 32,
      "f2": 0x71, "f5": 0x74, "f7": 0x76, "f12": 0x7B, "=": 0xBB, "-": 0xBD, "\\": 0xDC, "`": 0xC0, ",": 0xBC}

def key(combo, pause=0.4):
    codes = [VK.get(k) or (user32.VkKeyScanW(ord(k)) & 0xFF) for k in combo.split("+")]
    for c in codes:
        user32.keybd_event(c, user32.MapVirtualKeyW(c, 0), 0, 0)
    for c in reversed(codes):
        user32.keybd_event(c, user32.MapVirtualKeyW(c, 0), 2, 0)
    time.sleep(pause)

def type_text(text):
    for ch in text:
        if ch == "\n":
            key("enter", 0.05)
            continue
        r = user32.VkKeyScanW(ord(ch))
        codes = ([0x10] if r & 0x100 else []) + [r & 0xFF]
        for c in codes:
            user32.keybd_event(c, 0, 0, 0)
        for c in reversed(codes):
            user32.keybd_event(c, 0, 2, 0)
        time.sleep(0.03)

def click(x, y, times=1, button="left"):
    down, up = (2, 4) if button == "left" else (8, 16)
    user32.SetCursorPos(x, y)
    time.sleep(0.3)
    for _ in range(times):
        user32.mouse_event(down, 0, 0, 0, 0)
        user32.mouse_event(up, 0, 0, 0, 0)
        time.sleep(0.1)
    time.sleep(1)

def windows():
    found = []
    def top(h, _):
        b = ctypes.create_unicode_buffer(512)
        user32.GetWindowTextW(h, b, 512)
        if user32.IsWindowVisible(h) and b.value:
            found.append((h, b.value))
        return True
    user32.EnumWindows(PROC(top), 0)
    return found

def main_window():
    found = [(h, t) for h, t in windows() if "CodeLite" in t]
    print("windows", [t for _, t in found], flush=True)
    return found

def configure(extra=None):
    os.makedirs(os.path.dirname(conf), exist_ok=True)
    general = {"BootstrapCompleted": True, "setup/show-computer-window": False}
    general.update(extra or {})
    json.dump({"General": general}, open(conf, "w", encoding="utf-8"))

def start(*args, wait=25):
    p = subprocess.Popen([exe, *args])
    time.sleep(wait)
    found = main_window()
    if len(found) == 1:
        user32.ShowWindow(found[0][0], 3)
        user32.SetForegroundWindow(found[0][0])
    time.sleep(3)
    return p

def close(wait=12):
    for h, _ in main_window():
        user32.PostMessageW(h, 0x0010, 0, 0)
    time.sleep(wait)

def kill():
    subprocess.run("taskkill /f /t /im codelite.exe", shell=True)
    time.sleep(3)

def sample_files():
    os.makedirs(work, exist_ok=True)
    files = []
    for n in ("main", "other", "third"):
        path = os.path.join(work, n + ".cpp")
        body = "".join(f"    total += {i};\n" for i in range(60))
        open(path, "w", newline="\n").write("int " + n + "_function()\n{\n    int total = 0;\n" + body + "    return total;\n}\n")
        files.append(path)
    return files
