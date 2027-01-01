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

# 1. The C and C++ tools, like a new user
configure({"setup/show-computer-window": True})
p = subprocess.Popen([exe])
time.sleep(25)
press("Download and Install")
for _ in range(90):
    time.sleep(10)
    if any(t.startswith("Everything that you ticked") or "was not installed" in t for t in texts()):
        break
shot("setup-done")
kill()
configure()
os.makedirs(work, exist_ok=True)
os.makedirs(r"C:\clt", exist_ok=True)

# C1: a plain C++ file must not have false errors. C12: the terminal finds the tools
app = os.path.join(work, "café app")
os.makedirs(app, exist_ok=True)
cpp = os.path.join(app, "main.cpp")
open(cpp, "w", newline="\n").write('#include <iostream>\n\nint main()\n{\n    int total = 40;\n    total += 2;\n'
                                   '    std::cout << "total " << total << std::endl;\n    return 0;\n}\n')
p = start(cpp)
time.sleep(25)
shot("c1-file")
key("ctrl+`", 5)
key("enter", 4)
type_text("g++ --version > c:\\clt\\gpp.txt & gdb --version > c:\\clt\\gdb.txt & where xmake make git > c:\\clt\\where.txt\n")
time.sleep(8)
shot("c12-terminal")
for f in ("gpp", "gdb", "where"):
    path = rf"c:\clt\{f}.txt"
    print("C12", f, open(path, errors="replace").read()[:300] if os.path.exists(path) else "NO FILE", flush=True)

# C5: a breakpoint in a folder with an accent
key("ctrl+`", 2)
click(600, 300)
key("ctrl+g", 1)
type_text("6\n")
time.sleep(1)
key("f9", 2)
shot("c5-breakpoint")
key("f5", 45)
shot("c5-debug")
key("shift+f5", 5)
for log in glob.glob(os.path.join(data, "*.log")) + glob.glob(os.path.join(data, "logs", "*.log")):
    raw = open(log, "rb").read()
    print("LOG", log, len(raw), flush=True)
    for line in [l for l in raw.split(b"\n") if b"caf" in l][:12]:
        print("C2", line[:400], flush=True)
print("files in data", os.listdir(data), flush=True)
kill()
