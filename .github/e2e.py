# Temporary: fixes of the editor bugs, clicked and typed on a real Windows. Removed afterwards
import base64, ctypes, ctypes.wintypes as wt, io, json, os, subprocess, time
from PIL import ImageGrab
user32 = ctypes.windll.user32
user32.SetProcessDPIAware()
exe = r"C:\codelite-fork-test\bin\codelite.exe"
data = os.path.join(os.environ["APPDATA"], "CodeLiteFork-PLACEHOLDER")
conf = os.path.join(data, "config", "codelite.conf")
PROC = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)

def shot(name):
    out = io.BytesIO()
    ImageGrab.grab().convert("RGB").save(out, "JPEG", quality=55)
    print(f"SHOT {name} " + base64.b64encode(out.getvalue()).decode(), flush=True)

VK = {"ctrl": 0x11, "shift": 0x10, "alt": 0x12, "enter": 0x0D, "esc": 0x1B, "end": 0x23, "home": 0x24,
      "down": 0x28, "up": 0x26, "left": 0x25, "right": 0x27, "f12": 0x7B, "pgdn": 0x22, "`": 0xC0, "tab": 9}

def key(combo, pause=0.4):
    codes = [VK.get(k) or (user32.VkKeyScanW(ord(k)) & 0xFF) for k in combo.split("+")]
    for c in codes:
        user32.keybd_event(c, user32.MapVirtualKeyW(c, 0), 0, 0)
    for c in reversed(codes):
        user32.keybd_event(c, user32.MapVirtualKeyW(c, 0), 2, 0)
    time.sleep(pause)

def type_text(text):
    for ch in text:
        r = user32.VkKeyScanW(ord(ch))
        key(("shift+" if r & 0x100 else "") + ch if ch != "\n" else "enter", 0.03)

def click(x, y, times=1):
    user32.SetCursorPos(x, y)
    time.sleep(0.3)
    for _ in range(times):
        user32.mouse_event(2, 0, 0, 0, 0)
        user32.mouse_event(4, 0, 0, 0, 0)
        time.sleep(0.1)
    time.sleep(1)

def main_window():
    found = []
    def top(h, _):
        b = ctypes.create_unicode_buffer(512)
        user32.GetWindowTextW(h, b, 512)
        if user32.IsWindowVisible(h) and "CodeLite" in b.value:
            found.append((h, b.value))
        return True
    user32.EnumWindows(PROC(top), 0)
    print("windows", [t for _, t in found], flush=True)
    return found

def start(*args):
    p = subprocess.Popen([exe, *args])
    time.sleep(20)
    for h, title in main_window():
        if " - " in title or title == "CodeLite":
            user32.ShowWindow(h, 3)
            user32.SetForegroundWindow(h)
    time.sleep(3)
    return p

def kill():
    subprocess.run("taskkill /f /t /im codelite.exe", shell=True)
    time.sleep(3)

os.makedirs(os.path.dirname(conf), exist_ok=True)
json.dump({"General": {"BootstrapCompleted": True, "setup/show-computer-window": False}},
          open(conf, "w", encoding="utf-8"))
work = r"C:\clt\work"
os.makedirs(work, exist_ok=True)
cpp = os.path.join(work, "main.cpp")
body = "".join(f"    total += square({i});\n" for i in range(60))
open(cpp, "w", newline="\n").write(
    "int square(int value)\n{\n    int result = value * value;\n    return result;\n}\n\n"
    "int long_function_with_a_header(int first_argument, int second_argument)\n{\n    int total = 0;\n"
    + body + "    return total + first_argument + second_argument;\n}\n")
ws = os.path.join(work, "oldws.workspace")
open(ws, "w").write('<?xml version="1.0" encoding="UTF-8"?>\n<CodeLite_Workspace Name="oldws" Database="" Version="10000">\n'
                    '  <BuildMatrix>\n    <WorkspaceConfiguration Name="Debug" Selected="yes"/>\n  </BuildMatrix>\n</CodeLite_Workspace>\n')

step = os.environ.get("STEP", "all")

# C18: an empty C++ workspace, no file open
start(ws)
time.sleep(5)
shot("c18-empty-workspace")
key("ctrl+`", 4)
shot("c10-terminal")
kill()

# C14 peek, C8 sticky header
start(cpp)
time.sleep(10)
key("ctrl+g", 1)
type_text("12")
key("enter", 1)
key("end")
for _ in range(5):
    key("left", 0.1)
key("alt+f12", 5)
shot("c14-peek")
key("esc", 1)
key("ctrl+g", 1)
type_text("45")
key("enter", 2)
shot("c8-sticky")

# E6: unsaved text survives a kill
key("ctrl+g", 1)
type_text("1")
key("enter", 1)
key("home")
type_text("// NOT SAVED")
time.sleep(6)
kill()
start()
time.sleep(5)
shot("e6-dialog")
key("enter", 5)
shot("e6-restored")
kill()
