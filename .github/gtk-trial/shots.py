# Temporary trial: run each build with several scalings, take a picture, print it into the log
import base64, io, os, subprocess, sys, time
from PIL import ImageGrab

def show(name, img):
    b = io.BytesIO()
    img.convert("RGB").save(b, "JPEG", quality=70)
    data = base64.b64encode(b.getvalue()).decode()
    print("PICTURE-BEGIN", name)
    for i in range(0, len(data), 4000):
        print("PIC", data[i:i + 4000])
    print("PICTURE-END", name, flush=True)

def run(name, exe, env, arg=None):
    e = dict(os.environ, **env)
    start = time.time()
    p = subprocess.Popen([exe] + ([arg] if arg else []), env=e, stderr=open(name + ".err", "wb"))
    time.sleep(12 if not arg else 16)
    show(name, ImageGrab.grab())
    print("RUN", name, "alive" if p.poll() is None else "exited %s" % p.returncode)
    p.kill()
    p.wait()
    print("STDERR", name, open(name + ".err", "rb").read()[-1500:])
    if os.path.exists("tiny-info.txt"):
        print("INFO", name, open("tiny-info.txt").read().strip())
        os.remove("tiny-info.txt")

msw, gtk = sys.argv[1], sys.argv[2]
run("msw-100", msw, {})
run("gtk-100", gtk, {})
# What GTK 3 does at 125% and 150% Windows scaling: widgets stay at 1x, only the fonts get the higher DPI
run("gtk-125", gtk, {"GDK_WIN32_FONT_RESOLUTION": "120"})
run("gtk-150", gtk, {"GDK_WIN32_FONT_RESOLUTION": "144"})
# At 200% everything is doubled
run("gtk-200", gtk, {"GDK_SCALE": "2", "GDK_WIN32_FONT_RESOLUTION": "96"})
run("gtk-dark-100", gtk, {"GTK_THEME": "Adwaita:dark"})
run("gtk-dialog", gtk, {}, "dialog")
run("msw-dialog", msw, {}, "dialog")
