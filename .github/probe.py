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
    f"if ((Get-FileHash -Algorithm SHA256 -LiteralPath '{installer}').Hash -ne '{sha}') {{ Remove-Item -Force -LiteralPath '{installer}'; Write-Output 'This file is not the expected one, so it is not used.' }}"], installer)
run("unpack", [installer, "-y", "-o" + tools + "\\"], bash)
run("remove", [ps, "-NoProfile", "-Command", f"Remove-Item -Force -LiteralPath '{installer}'"])
run("first start", [bash, "-lc", "true"])
run("ready", [bash, "-lc", "[ -s /etc/pacman.d/gnupg/pubring.gpg ] && touch /.codelite-ready"], msys + r"\.codelite-ready")
unlock = "ps -e | grep -q /pacman || rm -f /var/lib/pacman/db.lck; "
run("update 1", [bash, "-lc", unlock + "pacman --noconfirm -Syuu"])
run("update 2", [bash, "-lc", unlock + "pacman --noconfirm -Syuu"])
pk = " ".join("mingw-w64-ucrt-x86_64-" + n for n in ["gcc", "gdb", "make", "clang-tools-extra", "xmake", "pkgconf", "git"])
run("tools", [bash, "-lc", unlock + "pacman --noconfirm -Syu --needed " + pk], msys + r"\ucrt64\bin\xmake.exe")
for n in ["g++", "gdb", "mingw32-make", "clangd", "xmake"]:
    f = msys + "\\ucrt64\\bin\\" + n + ".exe"
    print(n, os.path.exists(f))
run("xmake", [msys + r"\ucrt64\bin\xmake.exe", "--version"])
