from common import *
VK.update({"f9": 0x78, "0": 0x30})
import glob, sys
sys.stdout.reconfigure(encoding="utf-8", errors="replace")

def text_of(hwnd):
    b = ctypes.create_unicode_buffer(512)
    user32.SendMessageW(hwnd, 0x000D, 512, b)
    return b.value

def all_windows():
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

def press(label, wait=30):
    for _ in range(wait):
        for h in all_windows():
            if text_of(h).replace("&", "") == label and user32.IsWindowEnabled(h):
                user32.PostMessageW(h, 0x00F5, 0, 0)
                print("clicked", label, flush=True)
                return True
        time.sleep(1)
    print("no button", label, flush=True)
    return False

def texts():
    return [t for t in (text_of(h) for h in all_windows()) if len(t) > 15][-40:]

def real_press(label, wait=30):
    for _ in range(wait):
        for h in all_windows():
            if text_of(h).replace("&", "") == label and user32.IsWindowEnabled(h):
                r = wt.RECT()
                user32.GetWindowRect(h, ctypes.byref(r))
                click((r.left + r.right) // 2, (r.top + r.bottom) // 2)
                print("clicked", label, flush=True)
                return True
        time.sleep(1)
    print("no button", label, flush=True)
    return False

# Like a computer without a compiler
full_path = os.environ["PATH"]
os.environ["PATH"] = ";".join(p for p in os.environ["PATH"].split(";") if not any(
    n in p.lower() for n in ("mingw", "strawberry", "llvm", "msys", "python")))
tools = os.path.join(os.environ["LOCALAPPDATA"], "CodeLite", "tools")

def step(name, fn):
    print("STEP", name, flush=True)
    try:
        fn()
    except Exception as e:
        print("FAILED", name, repr(e), flush=True)

def setup():
    configure({"setup/show-computer-window": True})
    subprocess.Popen([exe])
    time.sleep(30)
    real_press("Python")
    shot("setup-before")
    real_press("Download and Install")
    for n in range(200):
        time.sleep(10)
        if any(t.startswith("Everything that you ticked") or "was not installed" in t for t in texts()):
            break
        if n % 30 == 5:
            shot(f"setup-{n}")
    shot("setup-done")
    print("\n".join(texts()), flush=True)
    kill()

def cpu(pid):
    h = kernel32.OpenProcess(0x1000, False, pid)
    c, e, k, u = (wt.FILETIME() for _ in range(4))
    kernel32.GetProcessTimes(h, ctypes.byref(c), ctypes.byref(e), ctypes.byref(k), ctypes.byref(u))
    kernel32.CloseHandle(h)
    return sum((f.dwHighDateTime << 32 | f.dwLowDateTime) for f in (k, u)) / 1e7

def settle(pid, label):
    began, at = time.time(), cpu(pid)
    last, quiet, done = at, 0, began
    while time.time() - began < 40 and quiet < 5:
        time.sleep(0.2)
        now = cpu(pid)
        if now - last < 0.02:
            quiet += 1
        else:
            quiet, done = 0, time.time()
        last = now
    print(f"TIMING {label}: {done - began:.1f} s, CPU {last - at:.1f} s", flush=True)

def cpp_file(folder):
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, "main.cpp")
    open(path, "w", newline="\n").write('#include <iostream>\n\nint main()\n{\n    std::cout << "hello" << std::endl;\n    return 0;\n}\n')
    return path

def diagnose_clangd(source):
    ps = "[Console]::OutputEncoding=[Text.Encoding]::UTF8; Get-CimInstance Win32_Process -Filter \"Name='clangd.exe'\" | ForEach-Object { $_.CommandLine }"
    out = subprocess.run(["powershell", "-NoProfile", "-Command", ps], capture_output=True).stdout.decode("utf-8", "replace")
    print("CLANGD command:", out.strip(), flush=True)
    import shlex
    for line in out.splitlines()[:1]:
        args = [a.strip('"') for a in shlex.split(line, posix=False)]
        args = [a for a in args if not a.startswith("--log")]
        r = subprocess.run(args + [f"--check={source}"], capture_output=True, timeout=120)
        lines = r.stderr.decode("utf-8", "replace").splitlines()
        for x in [x for x in lines if x.startswith("E[") or "command" in x.lower() or "driver" in x.lower()][:30]:
            print("CHECK", x[:600], flush=True)
    for gpp in ("g++", "clang++", "clangd"):
        print("WHERE", gpp, subprocess.run(["where", gpp], capture_output=True, text=True).stdout.split(), flush=True)

def own_compiler():
    # C1 with the user's own MinGW on PATH, and the log with an accented folder
    clean = os.environ["PATH"]
    os.environ["PATH"] = full_path
    configure()
    start(cpp_file(os.path.join(work, "café app")))
    time.sleep(30)
    shot("c1-own-compiler")
    diagnose_clangd(os.path.join(work, "café app", "main.cpp"))
    kill()
    os.environ["PATH"] = clean
    raw = open(os.path.join(data, "logs", "codelite.log"), "rb").read()
    print("ACCENT failed-to-open lines:", raw.count(b"Failed to open file"), flush=True)

def zoom_and_menus():
    configure()
    files = sample_files()
    p = start(*files)
    time.sleep(10)
    for n in range(3):
        key("ctrl+=", 0.1)
        settle(p.pid, f"zoom in {n + 1}")
    shot("zoomed")
    click(15, 32)
    time.sleep(2)
    shot("menu-file-zoomed")
    key("esc")
    key("esc")
    click(600, 300, button="right")
    time.sleep(2)
    shot("menu-context-zoomed")
    key("esc", 1)
    key("ctrl+0", 0.1)
    settle(p.pid, "reset")
    click(15, 32)
    time.sleep(2)
    shot("menu-file-reset")
    key("esc")
    key("esc")
    # split, restart
    click(600, 300)
    key("ctrl+\\", 3)
    shot("split-before")
    close()
    start()
    time.sleep(8)
    shot("split-after")
    kill()

def theme():
    configure({"theme/app_scheme": "<follow system>"})
    subprocess.Popen([exe, *sample_files()])
    time.sleep(25)
    for h, _ in main_window():
        user32.ShowWindow(h, 3)
        user32.SetForegroundWindow(h)
    click(600, 300)
    key("ctrl+shift+f", 3)
    shot("theme-dark")

    def apps_light(value):
        subprocess.run(["reg", "add", r"HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize", "/v",
                        "AppsUseLightTheme", "/t", "REG_DWORD", "/d", str(value), "/f"], capture_output=True)
        time.sleep(3)
        click(900, 745)  # the task bar, then back to CodeLite
        click(500, 12)
        time.sleep(15)

    apps_light(1)
    shot("theme-light")
    apps_light(0)
    shot("theme-dark-again")
    kill()

def cpp_project():
    VK["f8"] = 0x77
    configure({"LogVerbosity": 3})
    start()
    click(132, 207)
    time.sleep(5)
    real_press("Create", 10)
    time.sleep(30)
    click(700, 250)
    key("ctrl+g", 1)
    type_text("1\n")
    time.sleep(1)
    key("home")
    type_text("this is wrong;\n")
    key("ctrl+s", 3)
    key("f7", 40)
    shot("build-error")

    def line6():
        click(700, 150)
        key("ctrl+g", 1)
        type_text("6\n")
        time.sleep(1)

    for name, action in (("dclick-word", lambda: click(200, 518, 2)), ("dclick-empty", lambda: click(700, 518, 2)),
                         ("click-once", lambda: click(200, 518)), ("f8", lambda: key("f8"))):
        line6()
        print("ACTION", name, flush=True)
        action()
        time.sleep(3)
        shot(name)
    kill()
    log = open(os.path.join(data, "logs", "codelite.log"), encoding="utf-8", errors="replace").read()
    for x in [x for x in log.splitlines() if "Build Tab View" in x][-60:]:
        print("LOG", x[:400], flush=True)

def python_project():
    configure()
    start()
    click(151, 319)
    time.sleep(5)
    real_press("Create", 10)
    time.sleep(40)
    key("f5", 40)
    shot("d5-python-debug")
    key("f5", 15)
    shot("d5-python-continued")
    kill()

def files_work():
    configure()
    folder = os.path.join(work, "files")
    path = cpp_file(folder)
    start(path)
    os.remove(path)
    time.sleep(3)
    click(600, 10)
    time.sleep(3)
    shot("b26-deleted")
    key("ctrl+s", 3)
    print("B26 saved again:", os.path.exists(path), flush=True)
    key("ctrl+n", 3)
    type_text("int x;")
    key("ctrl+shift+s", 3)
    new = os.path.join(folder, "fresh.cpp")
    type_text(new + "\n")
    time.sleep(4)
    shot("b24-saved-as")
    print("B24 saved:", os.path.exists(new), flush=True)
    kill()

def right_menu(x, name, hover=None):
    click(x, 300, button="right")
    time.sleep(2)
    if hover:
        user32.SetCursorPos(*hover)
        time.sleep(2)
    shot(name)
    key("esc", 1)
    key("esc", 1)

def menus():
    VK["0"] = 0x30
    configure()
    p = start(*sample_files())
    time.sleep(10)
    right_menu(450, "n-margin-normal")
    right_menu(700, "n-editor-normal")
    for n in range(3):
        key("ctrl+=", 1)
    time.sleep(3)
    right_menu(700, "z-editor")
    # Refactor is about the 9th entry: hover down the left side of the menu until its submenu opens
    click(700, 150, button="right")
    time.sleep(2)
    shot("z-editor-high")
    for n in range(7):
        key("down", 0.2)
    key("down", 0.2)
    key("down", 0.2)
    key("right", 2)
    shot("z-editor-submenu")
    key("esc", 1)
    key("esc", 1)
    key("esc", 1)
    click(15, 32)
    time.sleep(2)
    user32.SetCursorPos(85, 404)
    time.sleep(2)
    shot("z-file-submenu")
    key("esc", 1)
    key("esc", 1)
    key("ctrl+alt+0", 3)
    shot("r-window")
    click(15, 32)
    time.sleep(2)
    shot("r-file")
    key("esc", 1)
    key("esc", 1)
    right_menu(700, "r-editor")
    print("ALIVE", p.poll() is None, flush=True)
    kill()

os.makedirs(r"C:\clt", exist_ok=True)
step("setup", setup)
step("cpp", cpp_project)
