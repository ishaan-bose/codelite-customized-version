#!/usr/bin/env python3
"""Find out which entries of the "Add Library" list work on Windows (MinGW, MSYS2 UCRT64).

Writes two files:
  Runtime/cpp-libraries/system-packages.json   the "msys2" names of the Ubuntu packages
  Runtime/cpp-libraries/windows-libraries.json the libraries that CodeLite can not install on Windows

It reads only official package lists. It does not build anything, so "available" means "the package says that it
supports MinGW", not "it was tried".

Needs: the Python package "zstandard", and clones of xmake-repo and vcpkg.
  curl -O https://repo.msys2.org/mingw/ucrt64/ucrt64.files
  curl -O https://repo.msys2.org/msys/x86_64/msys.db
  make-windows-libraries.py ucrt64.files msys.db XMAKE_REPO VCPKG
"""

import io
import json
import re
import sys
import tarfile
from pathlib import Path

import zstandard

PREFIX = "mingw-w64-ucrt-x86_64-"

# Ubuntu packages that Windows does not need: the window system, OpenGL and similar are a part of Windows or of MinGW
NOTHING = """libx11-dev libxext-dev libxi-dev libxrender-dev libxrandr-dev libxcursor-dev libxfixes-dev libxinerama-dev
libxtst-dev libxss-dev libxft-dev libxmu-dev libxxf86vm-dev libxt-dev libsm-dev libice-dev libxau-dev libxcb1-dev
libxcb-image0-dev libxcb-render-util0-dev libxcb-util-dev libxcomposite-dev libxdamage-dev libxdmcp-dev x11proto-dev
xtrans-dev libxkbcommon-dev libwayland-dev libwayland-bin wayland-protocols libdecor-0-dev libgl-dev libopengl-dev
libglx-dev libgl1-mesa-dev libgles2-mesa-dev libglu1-mesa-dev libegl1-mesa-dev libudev-dev libdrm-dev libselinux1-dev
libibus-1.0-dev python3-venv libasound2-dev libpulse-dev vulkan-tools""".split()

# Names that no .pc file tells. "msys:" is a build tool of MSYS2 itself, the others are MinGW packages
BY_HAND_NAMES = {
    "autoconf": ["msys:autoconf-wrapper"], "automake": ["msys:automake-wrapper"],
    "autoconf-archive": ["msys:autoconf-archive"], "libtool": ["libtool"], "libtool-bin": ["libtool"],
    "libltdl-dev": ["libtool"], "m4": ["msys:m4"], "perl": ["msys:perl"], "bison": ["msys:bison"],
    "flex": ["msys:flex"], "gperf": ["msys:gperf"], "ruby": ["ruby"], "pkg-config": ["pkgconf"],
    "python3-dev": ["python"], "python3-numpy": ["python-numpy"], "pybind11-dev": ["pybind11"], "gnuplot": ["gnuplot"],
    "clang": ["clang"], "llvm-dev": ["llvm"], "libclang-dev": ["clang"], "gfortran": ["gcc-fortran"],
    "glslang-tools": ["glslang"], "tesseract-ocr-eng": ["tesseract-data-eng"], "vlc": ["vlc"],
    "freeglut3-dev": ["freeglut"], "freetds-dev": ["freetds"], "libgdbm-dev": ["gdbm"], "libjudy-dev": ["judy"],
    "liblpsolve55-dev": ["lpsolve"], "libmfem-dev": ["mfem"], "libmpfi-dev": ["mpfi"], "libnatpmp-dev": ["libnatpmp"],
    "libpari-dev": ["pari"], "petsc-dev": ["petsc"], "libglm-dev": ["glm"], "libhdf4-dev": ["hdf4"],
    "libblis-dev": ["blis"], "libaa1-dev": ["aalib"], "ladspa-sdk": ["ladspa-sdk"], "libasio-dev": ["asio"],
    "libsoil-dev": ["soil"], "libstk-dev": ["stk"], "libudunits2-dev": ["udunits"], "libunrar-dev": ["unrar"],
    "libxvidcore-dev": ["xvidcore"], "libvterm-dev": ["libvterm"],
    "libwebrtc-audio-processing-dev": ["webrtc-audio-processing-1"],
    "gstreamer1.0-plugins-good": ["gst-plugins-good"],
}

# Libraries that MSYS2 has ready built, for those that Xmake or vcpkg can not build with MinGW, and where the name of
# the MSYS2 package or of its .pc file is not the same as in the list: (packages, .pc file, more libraries to link)
READY = {
    "OpenCV": (["opencv"], "opencv5", []),
    "FFmpeg": (["ffmpeg"], "libavcodec", ["avformat", "avutil", "avfilter", "avdevice", "swscale", "swresample"]),
    "GTK 3": (["gtk3"], "gtk+-3.0", []),
    "ncurses": (["ncurses"], "ncursesw", []),
    "ICU": (["icu"], "icu-uc", ["icuin"]),
    "ONNX Runtime": (["onnxruntime"], "libonnxruntime", []),
    "libpq (PostgreSQL C)": (["postgresql"], "libpq", []),
    "GNU Scientific Library": (["gsl"], "gsl", []),
    "OpenAL Soft": (["openal"], "openal", []),
    "Vulkan SDK": (["vulkan-loader", "vulkan-headers"], "vulkan", []),
    "OpenBLAS": (["openblas"], "openblas", []),
}

# Libraries that MSYS2 has, but that do not work from there
NOT_READY = {
    "LibreSSL": "MSYS2 keeps it apart from OpenSSL, where the compiler does not look.",
}

# Lines of the entry itself that only work on Linux
LINUX_LINKS = {"X11", "GL", "GLU", "dl", "rt", "i2c"}
LINUX_LINES = ("add_syslinks(\"GL\")", "/usr/", "hipcc")


def read_zst(path):
    reader = zstandard.ZstdDecompressor().stream_reader(open(path, "rb"))
    return tarfile.open(fileobj=reader, mode="r|")


def read_ucrt64(path):
    """The names of the packages, and which one has which .pc file"""
    names, pc = set(), {}
    with read_zst(path) as archive:
        for member in archive:
            if not member.name.endswith("/files"):
                continue
            name = member.name.split("/")[0].rsplit("-", 2)[0].removeprefix(PREFIX)
            names.add(name)
            for line in archive.extractfile(member).read().decode().split("\n"):
                if line.endswith(".pc") and "/pkgconfig/" in line:
                    pc[line.rsplit("/", 1)[1][:-3]] = name
    return names, pc


def find_ready(library, names, pc):
    """The MSYS2 package that has the same name as the one in the list, and a .pc file that says how to use it"""
    name = library["name"]
    if name in READY:
        packages, file, links = READY[name]
        missing = [p for p in packages if p not in names]
        if missing or file not in pc:
            sys.exit(f"MSYS2 does not have {missing or file} for {name}")
        return packages, file, links
    package = library["package"].split("~")[0].split("::")[-1].split("[")[0]
    for candidate in (package, "lib" + package, package.removeprefix("lib")):
        files = [f for f, owner in pc.items() if owner == candidate]
        for file in (candidate, "lib" + candidate, candidate.removeprefix("lib")):
            if file in files:
                return [candidate], file, []
        if len(files) == 1:
            return [candidate], files[0], []
    return None


def read_names(path):
    with read_zst(path) as archive:
        return {m.name.split("/")[0].rsplit("-", 2)[0] for m in archive if m.name.endswith("/desc")}


def fits_xmake(spec):
    """Does a platform text of on_install(), for example "windows|x64" or "!mingw or mingw|!i386", fit?"""

    def term(text):
        negated = text.startswith("!")
        text = text.lstrip("!")
        if text.startswith("@"):  # the computer that builds
            name, _, arch = text[1:].partition("|")
            value = name == "windows"
        else:
            name, _, arch = text.partition("|")
            value = name == "mingw"
        if arch:
            value = value and (arch.lstrip("!") in ("x86_64", "x64")) != arch.startswith("!")
        return value != negated

    return any(all(term(t.strip()) for t in part.split(" and ")) for part in spec.split(" or "))


def xmake_supports(repo, package):
    """None: xmake-repo does not have it"""
    recipe = Path(repo) / "packages" / package[0] / package / "xmake.lua"
    if not recipe.is_file():
        return None
    return lua_supports(recipe.read_text())


def lua_supports(text):
    calls = re.findall(r"on_install\s*\(([^\n]*?)function", text)
    if not calls:
        return True
    for arguments in calls:
        specs = re.findall(r'"([^"]*)"', arguments)
        if not specs or any(fits_xmake(spec) for spec in specs):
            return True
    return False


def vcpkg_supports(repo, port):
    manifest = Path(repo) / "ports" / port / "vcpkg.json"
    if not manifest.is_file():
        return None
    expression = json.loads(manifest.read_text()).get("supports")
    if not expression:
        return True
    # What a MinGW build is for vcpkg: https://learn.microsoft.com/en-us/vcpkg/reference/vcpkg-json#platform-expression
    true = {"windows", "mingw", "x64"}
    python = re.sub(r"[a-z0-9]+", lambda m: str(m[0] in true) if m[0] not in ("and", "or", "not") else m[0],
                    expression)
    python = python.replace("!", " not ").replace("&", " and ").replace("|", " or ").replace(",", " or ")
    python = re.sub(r"\b(and|or)(\s+\1\b)+", r"\1", python)
    return bool(eval(python, {"__builtins__": {}}))


def write_rust_names(path, pc):
    """The Rust libraries that need something of the system: the "msys2" packages, from the .pc names of Fedora"""
    lines = []
    for line in path.read_text().split("\n"):
        match = re.match(r'(\s*"[^"]+": )(\{.*\})(,?)$', line)
        entry = json.loads(match[2]) if match else None
        if isinstance(entry, dict) and "rpm" in entry:
            wanted = entry["rpm"]
            files = [re.fullmatch(r"pkgconfig\((.*)\)", name) for name in wanted or []]
            if wanted and all(f and f[1] in pc for f in files):
                entry["msys2"] = list(dict.fromkeys(PREFIX + pc[f[1]] for f in files))
                line = match[1] + json.dumps(entry) + match[3]
        lines.append(line)
    path.write_text("\n".join(lines))


def main():
    files, msys_db, xmake_repo, vcpkg = sys.argv[1:5]
    root = Path(__file__).resolve().parents[2] / "Runtime" / "cpp-libraries"
    libraries = json.loads((root / "cpp-libraries.json").read_text())
    table = json.loads((root / "system-packages.json").read_text())
    names, pc = read_ucrt64(files)
    msys_names = read_names(msys_db)

    wanted = set()
    for library in libraries:
        wanted.update(library.get("system_packages", []))
        for part in library.get("parts", []):
            wanted.update(part.get("system_packages", []))
        if library["package"].startswith("apt::"):
            wanted.add(library["package"][5:])

    msys2 = {}
    for apt in sorted(wanted):
        if apt in NOTHING:
            msys2[apt] = []
        elif apt in BY_HAND_NAMES:
            packages = []
            for name in BY_HAND_NAMES[apt]:
                short = name.removeprefix("msys:")
                if short not in (msys_names if name != short else names):
                    sys.exit(f"MSYS2 has no package {short}")
                packages.append(short if name != short else PREFIX + name)
            msys2[apt] = packages
        else:
            file = table.get(apt, {}).get("pkgconfig")
            if file in pc:
                msys2[apt] = [PREFIX + pc[file]]

    for apt, packages in msys2.items():
        table.setdefault(apt, {})["msys2"] = packages
    about = table.pop("about")
    if "'msys2'" not in about:
        about += " 'msys2': Windows, the MinGW packages of MSYS2 (UCRT64). Written by scripts/windows/make-windows-libraries.py."
    lines = ['"about": ' + json.dumps(about)]
    lines += [f"{json.dumps(name)}: {json.dumps(entry)}" for name, entry in sorted(table.items())]
    (root / "system-packages.json").write_text("{\n" + ",\n".join(lines) + "\n}\n")

    write_rust_names(root.parent / "rust-libraries" / "system-packages.json", pc)

    unavailable = {}
    ready = {}
    for library in libraries:
        if library["install"] != "auto":
            continue
        package = library["package"]
        name = library["name"]
        if name in NOT_READY:
            unavailable[name] = NOT_READY[name]
            continue
        links = set(library.get("links", []))
        text = " ".join(library.get("target_lines", []))
        own = " ".join(library.get("root_lines", []))
        apts = library.get("system_packages", [])
        reason = None
        if library.get("only_for") == "linux":
            reason = "It is made for Linux only."
        elif links & LINUX_LINKS or any(line in text for line in LINUX_LINES):
            reason = "The lines that CodeLite would add work only on Linux."
        elif package.startswith("apt::") and not (table.get(package[5:], {}).get("pkgconfig") and msys2.get(package[5:])):
            reason = "MSYS2 has no package for it."
        elif any(apt not in msys2 for apt in apts):
            reason = "It needs other software that MSYS2 does not have."
        elif own and "package(" in own and not lua_supports(own):
            reason = "Its download has no version for Windows."
        elif package.startswith("vcpkg::"):
            if vcpkg_supports(vcpkg, package[7:].split("[")[0]) is False:
                reason = "vcpkg says that it does not support MinGW."
        elif package and "::" not in package:
            if xmake_supports(xmake_repo, package.split("~")[0].split(" ")[0]) is False:
                reason = "Xmake says that it can not build it with MinGW."
        if reason and library.get("only_for") != "linux" and (found := find_ready(library, names, pc)):
            packages, file, more = found
            ready[name] = {"package": "pkgconfig::" + file, "install": [PREFIX + p for p in packages], "links": more}
        elif name == "OpenMP":
            # A part of the compiler: it only has to be switched on
            ready[name] = {"package": "", "install": [], "links": [],
                           "target_lines": ['add_cxflags("-fopenmp")', 'add_ldflags("-fopenmp", {force = true})']}
        elif reason:
            unavailable[name] = reason

    def block(entries):
        return "{\n" + ",\n".join(f"{json.dumps(k)}: {json.dumps(v)}" for k, v in sorted(entries.items())) + "\n}"

    about = ("The Add Library list on Windows. 'ready': CodeLite takes the package of MSYS2, which is built already. "
             "'unavailable': CodeLite can not install it, and says why. Written by "
             "scripts/windows/make-windows-libraries.py from the lists of MSYS2, Xmake and vcpkg. Nothing was built.")
    (root / "windows-libraries.json").write_text(
        f'{{\n"about": {json.dumps(about)},\n"ready": {block(ready)},\n"unavailable": {block(unavailable)}\n}}\n')
    automatic = sum(1 for library in libraries if library["install"] == "auto")
    print(f"{automatic} automatic libraries: {len(ready)} from MSYS2, {len(unavailable)} not on Windows")


if __name__ == "__main__":
    main()
