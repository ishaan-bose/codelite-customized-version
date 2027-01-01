from common import *
VK.update({"f9": 0x78})
import glob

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

def cpp_project():
    configure()
    start()
    click(132, 207)
    time.sleep(5)
    shot("new-cpp-dialog")
    real_press("Create", 10)
    time.sleep(40)
    shot("c1-new-project")
    key("f7", 40)
    shot("build")
    key("ctrl+`", 5)
    key("enter", 3)
    type_text("g++ --version > c:\\clt\\gpp.txt & where g++ gdb xmake make git > c:\\clt\\where.txt\n")
    time.sleep(6)
    shot("c12-terminal")
    for f in ("gpp", "where"):
        path = rf"c:\clt\{f}.txt"
        print("C12", f, open(path, errors="replace").read()[:500] if os.path.exists(path) else "NO FILE", flush=True)
    click(700, 250)
    key("ctrl+g", 1)
    type_text("1\n")
    time.sleep(1)
    key("home")
    type_text("this is wrong;\n")
    key("ctrl+s", 3)
    key("f7", 40)
    shot("build-error")
    click(200, 447, 2)
    time.sleep(2)
    shot("c9-doubleclick")
    out = subprocess.run(["powershell", "-NoProfile", "-Command",
                          "Get-CimInstance Win32_Process -Filter \"name='clangd.exe'\" | % CommandLine"],
                         capture_output=True).stdout
    print("CLANGD", out[:900], flush=True)
    kill()

def python_project():
    configure()
    start()
    click(151, 319)
    time.sleep(5)
    shot("new-python-dialog")
    real_press("Create", 10)
    time.sleep(40)
    shot("python-project")
    key("f5", 40)
    shot("d5-python-debug")
    kill()

os.makedirs(r"C:\clt", exist_ok=True)
step("setup", setup)
step("cpp", cpp_project)
step("python", python_project)
