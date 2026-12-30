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
    found = main_window()
    if len(found) == 1:  # with a second window (a dialog), leave it in front
        user32.ShowWindow(found[0][0], 3)
        user32.SetForegroundWindow(found[0][0])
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

def tree(label):
    r = wt.RECT()
    def child(h, _):
        if user32.IsWindowVisible(h):
            user32.GetWindowRect(h, ctypes.byref(r))
            c = ctypes.create_unicode_buffer(128)
            user32.GetClassNameW(h, c, 128)
            style = user32.GetWindowLongW(h, -16) & 0xffffffff
            if r.left >= 360 and r.top < 690:
                print(label, hex(h), "parent", hex(user32.GetParent(h)), c.value, (r.left, r.top, r.right, r.bottom),
                      hex(style), flush=True)
        return True
    for h, _ in main_window():
        user32.EnumChildWindows(h, PROC(child), 0)

# C18: an empty C++ workspace, then a file opened and closed, so the editor area has no page
start(ws)
time.sleep(5)
key("ctrl+n", 3)
type_text("x")
key("ctrl+z", 1)
key("ctrl+w", 3)
shot("c18-after-close")
# C10: the first terminal, then one more with "+"
key("ctrl+`", 4)
key("enter", 4)
type_text("echo first")
key("enter", 3)
shot("c10-first")
click(17, 481)
key("enter", 4)
type_text("echo second")
key("enter", 3)
shot("c10-plus")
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
tree("peek")
user32.SetCursorPos(980, 337)
time.sleep(2)
shot("c14-peek-hover")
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
for h, title in main_window():
    def child(c, _):
        b = ctypes.create_unicode_buffer(128)
        user32.GetWindowTextW(c, b, 128)
        if b.value == "Open With The Changes":
            user32.SetForegroundWindow(h)
            user32.PostMessageW(c, 0x00F5, 0, 0)
        return True
    user32.EnumChildWindows(h, PROC(child), 0)
time.sleep(6)
shot("e6-restored")
kill()
