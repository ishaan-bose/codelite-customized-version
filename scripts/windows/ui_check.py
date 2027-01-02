"""The automatic check of the layout on Windows.

Starts the installed CodeLite at several zoom levels, opens its views and windows with the keyboard, and fails when
a text does not fit into its control or did not follow the zoom. The looking is done by CodeLite itself: see
Plugin/Theme/clUICheck.cpp. A picture of every step is saved, for what no program can see.

    python ui_check.py <folder of CodeLite> <folder for the report and the pictures>

Only for a computer that nobody uses, like the one of GitHub: it presses keys and clicks, and it replaces the settings
of CodeLite. The screen scaling of Windows is not changed (that needs a new sign in), only the zoom of CodeLite.
"""

import ctypes
import ctypes.wintypes as wt
import json
import os
import subprocess
import sys
import time

from PIL import ImageGrab

ZOOMS = (100, 125, 150, 200)
user32 = ctypes.windll.user32
user32.SetProcessDPIAware()
PROC = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
VK = {"ctrl": 0x11, "shift": 0x10, "alt": 0x12, "enter": 0x0D, "esc": 0x1B, "`": 0xC0, ",": 0xBC, "=": 0xBB}

# The windows and views to look at: the name of the picture, then the keys, or the name of a command for the palette
STEPS = [
    ("start", None),
    ("terminal", "ctrl+`"),
    ("find-bar", "ctrl+f"),
    ("search", "ctrl+shift+f"),
    ("settings", "ctrl+,"),
    ("shortcuts", "ctrl+k ctrl+s"),
    ("add-library", "Add Library"),
    ("new-project", "New Project"),
    ("set-up", "Set Up This Computer"),
]


def key(combo, pause=0.4):
    for part in combo.split(" "):
        codes = [VK.get(k) or (user32.VkKeyScanW(ord(k)) & 0xFF) for k in part.split("+")]
        for code in codes:
            user32.keybd_event(code, user32.MapVirtualKeyW(code, 0), 0, 0)
        for code in reversed(codes):
            user32.keybd_event(code, user32.MapVirtualKeyW(code, 0), 2, 0)
        time.sleep(0.1)
    time.sleep(pause)


def type_text(text):
    for ch in text:
        scan = user32.VkKeyScanW(ord(ch))
        codes = ([VK["shift"]] if scan & 0x100 else []) + [scan & 0xFF]
        for code in codes:
            user32.keybd_event(code, 0, 0, 0)
        for code in reversed(codes):
            user32.keybd_event(code, 0, 2, 0)
        time.sleep(0.03)


def click(x, y, button="left"):
    down, up = (2, 4) if button == "left" else (8, 16)
    user32.SetCursorPos(x, y)
    time.sleep(0.3)
    user32.mouse_event(down, 0, 0, 0, 0)
    user32.mouse_event(up, 0, 0, 0, 0)
    time.sleep(1)


def windows(parent=None):
    found = []

    def add(hwnd, _):
        if user32.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True

    if parent:
        user32.EnumChildWindows(parent, PROC(add), 0)
    else:
        user32.EnumWindows(PROC(add), 0)
    return found


def text_of(hwnd):
    buffer = ctypes.create_unicode_buffer(512)
    user32.SendMessageW(hwnd, 0x000D, 512, buffer)
    return buffer.value


def press_button(label, wait=10):
    for _ in range(wait):
        for top in windows():
            for hwnd in [top, *windows(top)]:
                if text_of(hwnd).replace("&", "") == label and user32.IsWindowEnabled(hwnd):
                    rect = wt.RECT()
                    user32.GetWindowRect(hwnd, ctypes.byref(rect))
                    click((rect.left + rect.right) // 2, (rect.top + rect.bottom) // 2)
                    return True
        time.sleep(1)
    return False


class Check:
    def __init__(self, program, out):
        self.exe = os.path.join(program, "bin", "codelite.exe")
        self.out = out
        os.makedirs(out, exist_ok=True)
        self.report = os.path.abspath(os.path.join(out, "ui_check.txt"))
        open(self.report, "w").close()
        self.data = os.path.join(os.environ["APPDATA"], "CodeLiteFork-PLACEHOLDER")
        self.conf = os.path.join(self.data, "config", "codelite.conf")
        self.problems = []

    def configure(self, zoom):
        os.makedirs(os.path.dirname(self.conf), exist_ok=True)
        settings = {}
        if os.path.exists(self.conf):
            with open(self.conf, encoding="utf-8") as file:
                settings = json.load(file)
        general = settings.setdefault("General", {})
        general.update({"BootstrapCompleted": True, "setup/show-computer-window": False, "theme/zoom": zoom,
                        "LogVerbosity": 1})
        with open(self.conf, "w", encoding="utf-8") as file:
            json.dump(settings, file)

    def shot(self, name):
        ImageGrab.grab().convert("RGB").save(os.path.join(self.out, name + ".jpg"), quality=55)

    def main_window(self):
        found = [hwnd for hwnd in windows() if "CodeLite" in text_of(hwnd)]
        return found[0] if found else None

    def start(self, zoom):
        self.configure(zoom)
        process = subprocess.Popen([self.exe], env={**os.environ, "CODELITE_UI_CHECK": self.report})
        for _ in range(60):
            time.sleep(1)
            if self.main_window():
                break
        time.sleep(15)
        hwnd = self.main_window()
        if not hwnd:
            self.problems.append(f"zoom={zoom} CodeLite did not open a window")
        else:
            user32.ShowWindow(hwnd, 3)
            user32.SetForegroundWindow(hwnd)
        time.sleep(3)
        return process

    def close(self, process):
        hwnd = self.main_window()
        if hwnd:
            user32.PostMessageW(hwnd, 0x0010, 0, 0)
        try:
            process.wait(20)
        except subprocess.TimeoutExpired:
            self.shot("did-not-close")
            self.problems.append("CodeLite did not close")
        subprocess.run("taskkill /f /t /im codelite.exe", shell=True, capture_output=True)
        time.sleep(2)

    def make_project(self):
        """A C++ project, which every later start opens again: its toolbar has the list of build configurations"""
        process = self.start(100)
        click(132, 207)  # "New C++ Project" of the start page
        time.sleep(5)
        if not press_button("Create"):
            self.problems.append("the sample project was not made")
        time.sleep(30)
        press_button("Not Now", 5)
        time.sleep(3)
        self.close(process)

    def look(self, zoom):
        process = self.start(zoom)
        press_button("Not Now", 2)
        for name, action in STEPS:
            hwnd = self.main_window()
            if action and action[0].isupper():
                key("ctrl+shift+p", 1.5)
                type_text(action)
                time.sleep(1)
                key("enter", 3)
            elif action:
                key(action, 3)
            if name == "terminal" and press_button("OK", 3):  # the first terminal asks for the shell
                time.sleep(3)
            time.sleep(2)
            self.shot(f"z{zoom}-{name}")
            if name in ("settings", "shortcuts", "add-library", "new-project", "set-up"):
                key("esc", 1.5)
                if name == "set-up":
                    key("esc", 1.5)
        if process.poll() is not None:
            self.problems.append(f"zoom={zoom} CodeLite ended by itself")
        click(700, 300, button="right")
        time.sleep(2)
        self.shot(f"z{zoom}-context-menu")
        key("esc", 1)
        key("esc", 1)
        self.close(process)

    def change_zoom(self):
        """Zoom while CodeLite runs, which is another way than starting with a zoom"""
        process = self.start(100)
        press_button("Not Now", 2)
        for step in range(1, 5):
            key("ctrl+=", 4)
            self.shot(f"step{step}")
        key("ctrl+alt+0", 4)
        self.shot("step-reset")
        self.close(process)

    def run(self):
        self.make_project()
        for zoom in ZOOMS:
            print("zoom", zoom, flush=True)
            self.look(zoom)
        self.change_zoom()

        with open(self.report, encoding="utf-8", errors="replace") as file:
            lines = file.read().splitlines()
        self.problems += [line for line in lines if " INFO " not in line]
        for line in lines:
            if " INFO " in line:
                print(line)
        log = os.path.join(self.data, "logs", "codelite.log")
        if os.path.exists(log):
            with open(log, encoding="utf-8", errors="replace") as file:
                for line in file:
                    if "The windows were changed in" in line:
                        print(line.strip())
        print(f"{len(self.problems)} problems")
        for problem in self.problems:
            print(problem)
        return 1 if self.problems else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(Check(sys.argv[1], sys.argv[2]).run())
