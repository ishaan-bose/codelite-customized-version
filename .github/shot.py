# Temporary: looks at the colours of CodeLite on a real Windows. Removed before the pull request
import base64, ctypes, ctypes.wintypes as wt, io, json, os, subprocess, time, winreg
from PIL import ImageGrab
user32 = ctypes.windll.user32
exe = r"C:\codelite-fork-test\bin\codelite.exe"
conf = os.path.join(os.environ["APPDATA"], "CodeLiteFork-PLACEHOLDER", "config", "codelite.conf")

def apps_light(value):
    key = winreg.CreateKey(winreg.HKEY_CURRENT_USER, r"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize")
    winreg.SetValueEx(key, "AppsUseLightTheme", 0, winreg.REG_DWORD, value)

def start(scheme):
    os.makedirs(os.path.dirname(conf), exist_ok=True)
    data = json.load(open(conf, encoding="utf-8")) if os.path.exists(conf) else {}
    general = data.setdefault("General", {})
    general.update({"theme/app_scheme": scheme, "BootstrapCompleted": True, "setup/show-computer-window": False})
    json.dump(data, open(conf, "w", encoding="utf-8"))
    p = subprocess.Popen([exe])
    time.sleep(25)
    return p

def shot(name):
    image = ImageGrab.grab().convert("RGB")
    out = io.BytesIO()
    image.save(out, "JPEG", quality=55)
    print(f"SHOT {name} " + base64.b64encode(out.getvalue()).decode(), flush=True)

def choose(text):
    found = []
    proc = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def child(hwnd, _):
        name = ctypes.create_unicode_buffer(64)
        user32.GetClassNameW(hwnd, name, 64)
        if name.value == "ComboBox" and user32.IsWindowVisible(hwnd):
            index = user32.SendMessageW(hwnd, 0x0158, -1, ctypes.c_wchar_p(text))  # CB_FINDSTRINGEXACT
            if index >= 0:
                found.append((hwnd, index))
        return True
    def top(hwnd, _):
        user32.EnumChildWindows(hwnd, proc(child), 0)
        return True
    user32.EnumWindows(proc(top), 0)
    print("combo boxes with", text, len(found))
    # As a user does it: open the list with the mouse, type the name, press Enter
    for hwnd, index in found[:1]:
        rect = wt.RECT()
        user32.SetForegroundWindow(user32.GetAncestor(hwnd, 2))
        time.sleep(1)
        user32.GetWindowRect(hwnd, ctypes.byref(rect))
        user32.SetCursorPos(rect.right - 12, (rect.top + rect.bottom) // 2)
        user32.mouse_event(2, 0, 0, 0, 0)
        user32.mouse_event(4, 0, 0, 0, 0)
        time.sleep(1)
        steps = index - user32.SendMessageW(hwnd, 0x0147, 0, 0)  # CB_GETCURSEL
        for _ in range(abs(steps)):
            key(0x28 if steps > 0 else 0x26)
        key(0x0D)
    time.sleep(12)
    data = json.load(open(conf, encoding="utf-8"))
    print("saved scheme:", data["General"].get("theme/app_scheme"))

def key(code):
    user32.keybd_event(code, 0, 0, 0)
    user32.keybd_event(code, 0, 2, 0)
    time.sleep(0.1)

def stop(p):
    subprocess.run(["taskkill", "/f", "/t", "/pid", str(p.pid)])
    time.sleep(3)

apps_light(1)
p = start("VS Code Light")
shot("light-start")
choose("Monokai")
shot("switched-to-monokai")
stop(p)
p = start("Monokai")
shot("restarted-monokai")
choose("VS Code Light")
shot("switched-to-light")
stop(p)
