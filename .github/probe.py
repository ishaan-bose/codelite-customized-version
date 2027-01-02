from probe_common import *
import sys
VK.update({"0": 0x30, ",": 0xBC})
sys.stdout.reconfigure(encoding="utf-8", errors="replace")

def rects(tag):
    for h, t in main_window():
        menu = user32.GetMenu(h)
        out = []
        for i in range(user32.GetMenuItemCount(menu)):
            r = wt.RECT()
            user32.GetMenuItemRect(h, menu, i, ctypes.byref(r))
            out.append((r.right - r.left, r.bottom - r.top))
        print("MENU", tag, out, flush=True)
        break

user32.GetMenu.restype = ctypes.c_void_p
user32.GetMenuItemCount.argtypes = [ctypes.c_void_p]
user32.GetMenuItemRect.argtypes = [wt.HWND, ctypes.c_void_p, wt.UINT, ctypes.c_void_p]
configure()
p = start(wait=20)
time.sleep(5)
click(132, 207)
time.sleep(5)
key("enter", 30)
shot("p-created")
close()
for zoom in (100, 150, 200):
    configure({"theme/zoom": zoom})
    p = start(wait=20)
    time.sleep(8)
    rects(f"start{zoom}")
    shot(f"start{zoom}")
    click(15, 40)
    shot(f"file{zoom}")
    key("esc"); key("esc")
    click(700, 400, button="right")
    shot(f"ctx{zoom}")
    key("esc", 1); key("esc", 1)
    close()
configure()
p = start(wait=20)
for n in range(5):
    key("ctrl+=", 3)
rects("live200")
shot("live200")
kill()
