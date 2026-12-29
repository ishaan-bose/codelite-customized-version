import os, subprocess, sys, time
root = os.environ["SystemRoot"]
ps = root + r"\System32\WindowsPowerShell\v1.0\powershell.exe"
tools = r"C:\CodeLiteTools-probe"
msys = tools + r"\msys64"
bash = msys + r"\usr\bin\bash.exe"
installer = tools + r"\msys2-base.sfx.exe"
url = "https://repo.msys2.org/distrib/x86_64/msys2-base-x86_64-20261216.sfx.exe"
sha = "a05733f07e50a41649316ed7d850f50ecaf1750b2a1bfba3fd31f9d9dfe41024"

def join(args):  # as ArrayJoin() of winprocess_impl.cpp
    out = []
    for a in args:
        if " " in a or "'" in a:
            a = '"' + a.replace('"', '\\"') + '"'
        out.append(a)
    return " ".join(out)

def run(title, args, file=None):
    line = join(args)
    print("=== " + title + "\n" + line, flush=True)
    start = time.time()
    p = subprocess.Popen(line, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         cwd=os.path.expanduser("~"), creationflags=subprocess.CREATE_NEW_CONSOLE)
    for raw in p.stdout:
        print(raw.decode("utf-8", "replace").rstrip(), flush=True)
        if p.poll() is not None:
            break
    p.wait()
    print(f"=== exit {p.returncode} after {time.time()-start:.0f}s; file there: {os.path.exists(file) if file else '-'}", flush=True)

os.makedirs(tools, exist_ok=True)
run("protect", [root + r"\System32\icacls.exe", tools, "/inheritance:r", "/grant:r",
    os.environ["USERDOMAIN"] + "\\" + os.environ["USERNAME"] + ":(OI)(CI)F", "*S-1-5-18:(OI)(CI)F", "*S-1-5-32-544:(OI)(CI)F"])
run("download", [root + r"\System32\curl.exe", "-fL", "--retry", "2", "-o", installer, url], installer)
run("check", [ps, "-NoProfile", "-Command",
    f"if ([BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes('{installer}'))).Replace('-','') -ne '{sha}') {{ Remove-Item -Force -LiteralPath '{installer}'; Write-Output 'This file is not the expected one, so it is not used.' }}"], installer)
run("unpack", [installer, "-y", "-o" + tools + "\\"], bash)
run("remove", [ps, "-NoProfile", "-Command", f"Remove-Item -Force -LiteralPath '{installer}'"])
run("first start", [bash, "-lc", "true"])
run("ready", [bash, "-lc", "[ -s /etc/pacman.d/gnupg/pubring.gpg ] && touch /.codelite-ready"], msys + r"\.codelite-ready")
unlock = "ps -e | grep -q /pacman || rm -f /var/lib/pacman/db.lck; "
run("update 1", [bash, "-lc", unlock + "pacman --noconfirm -Syuu"])
run("update 2", [bash, "-lc", unlock + "pacman --noconfirm -Syuu"])
pk = " ".join("mingw-w64-ucrt-x86_64-" + n for n in ["gcc", "gdb", "make", "clang-tools-extra", "xmake", "pkgconf", "git"])
run("tools", [bash, "-lc", unlock + "pacman --noconfirm -Syu --needed " + pk], msys + r"\ucrt64\bin\xmake.exe")
for n in ["g++", "gdb", "mingw32-make", "clangd"]:
    f = msys + "\\ucrt64\\bin\\" + n + ".exe"
    print(n, os.path.exists(f))
run("xmake", [msys + r"\ucrt64\share\xmake\xmake.exe", "--version"])

# Rust and Python, into folders of their own
os.environ["CARGO_HOME"] = tools + r"\cargo"
os.environ["RUSTUP_HOME"] = tools + r"\rustup"
os.environ["RUSTUP_INIT_SKIP_PATH_CHECK"] = "yes"
ri = tools + r"\rustup-init.exe"
curl = root + r"\System32\curl.exe"
run("rustup download", [curl, "-fL", "--retry", "2", "-o", ri, "https://static.rust-lang.org/rustup/archive/1.29.4/x86_64-pc-windows-gnu/rustup-init.exe"], ri)
run("rust install", [ri, "-y", "--default-host", "x86_64-pc-windows-gnu", "--profile", "minimal", "--component",
    "rust-analyzer,rust-src,rustfmt,clippy"], tools + r"\cargo\bin\rust-analyzer.exe")
uv = tools + r"\uv\uv.exe"
zipf = tools + r"\uv\uv.zip"
os.makedirs(tools + r"\uv", exist_ok=True)
os.environ["UV_PYTHON_PREFERENCE"] = "only-managed"
run("uv download", [curl, "-fL", "--retry", "2", "-o", zipf, "https://github.com/astral-sh/uv/releases/download/0.14.0/uv-x86_64-pc-windows-msvc.zip"], zipf)
run("uv unpack", [root + r"\System32\tar.exe", "-xf", zipf, "-C", tools + r"\uv"], uv)
venv = tools + r"\python-tools"
py = venv + r"/Scripts/python.exe"
run("venv", [uv, "venv", "--allow-existing", venv], py)
run("pip tools", [uv, "pip", "install", "--python", py, "--upgrade", "basedpyright", "ruff"], venv + r"/Scripts/ruff.exe")
run("debugpy", [uv, "pip", "install", "--python", py, "--target", tools + r"\dbg", "--upgrade", "debugpy"], tools + r"\dbg\debugpy")
