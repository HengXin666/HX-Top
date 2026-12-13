#!/usr/bin/env python3
"""Slims an AppDir and undoes linuxdeploy's patchelf

Drops GTK modules, pixbuf loaders and typelibs HX-Top never loads and the host's driver libraries, then every library
no ELF in the AppDir needs. Last, puts back
pristine copies of the binaries (saved before linuxdeploy ran) and system libraries: linuxdeploy's patchelf rewrites Arch
libraries with .relr.dyn sections into files that crash in ld.so; AppRun finds usr/lib through LD_LIBRARY_PATH

Usage: prune-appdir.py <AppDir> <dir holding the untouched usr/bin and usr/libexec>
"""

import fnmatch
import shutil
import subprocess
import sys
from pathlib import Path

# GTK media (GStreamer) and print backends, GObject introspection typelibs, the WMF pixbuf loader (glycin decodes the rest)
DROP = ["lib/gtk-4.0", "lib/girepository-1.0", "lib/gdk-pixbuf-2.0/2.10.0/loaders"]
# GPU drivers and their loaders come from the host; the plugin's own linuxdeploy pass ignores --exclude-library
HOST_ONLY = ["libGL*", "libEGL*", "libGLX*", "libGLdispatch*", "libOpenGL*", "libvulkan*", "libnvidia*", "libcuda*",
             "libgbm*", "libdrm*"]
# Arch and Fedora, then Debian and Ubuntu multiarch
SYSTEM_LIBS = [Path("/usr/lib"), Path("/usr/lib64"), Path("/usr/lib/x86_64-linux-gnu"), Path("/lib/x86_64-linux-gnu")]


def is_elf(p: Path) -> bool:
    try:
        with p.open("rb") as f:
            return f.read(4) == b"\x7fELF"
    except OSError:
        return False


def needed(p: Path) -> list[str]:
    out = subprocess.run(["readelf", "-d", str(p)], capture_output=True, text=True).stdout
    return [l.split("[", 1)[1].split("]", 1)[0] for l in out.splitlines() if "(NEEDED)" in l]


def main() -> None:
    appdir, pristine = Path(sys.argv[1]), Path(sys.argv[2])
    usr = appdir / "usr"
    for rel in DROP:
        shutil.rmtree(usr / rel, ignore_errors=True)
    cache = usr / "lib/gdk-pixbuf-2.0/2.10.0/loaders.cache"
    if cache.exists():
        cache.write_text("")

    lib = usr / "lib"
    for p in list(lib.iterdir()):
        if any(fnmatch.fnmatch(p.name, pat) for pat in HOST_ONLY):
            p.unlink()
    libs = {p.name: p for p in lib.iterdir() if p.is_file() or p.is_symlink()}
    roots = [p for p in usr.rglob("*") if p.is_file() and not p.is_symlink() and is_elf(p) and p.parent != lib]
    keep: set[str] = set()
    todo = [n for r in roots for n in needed(r)]
    while todo:
        n = todo.pop()
        if n in keep or n not in libs:
            continue
        keep.add(n)
        todo += needed(libs[n].resolve())
    dropped = [n for n in libs if n not in keep]
    for n in dropped:
        libs[n].unlink()
    print(f"pruned {len(dropped)} libraries, kept {len(keep)}")

    restored = 0
    for p in usr.rglob("*"):
        if p.is_symlink() or not p.is_file() or not is_elf(p):
            continue
        rel = p.relative_to(lib) if p.is_relative_to(lib) else None
        if rel is not None:
            sources = [d / rel for d in SYSTEM_LIBS]
        else:
            sources = [pristine / p.relative_to(usr)]
        src = next((s for s in sources if s.is_file()), None)
        if src is None:
            sys.exit(f"no pristine copy of {p}")
        shutil.copy2(src.resolve(), p)
        restored += 1
    print(f"restored {restored} pristine files")


if __name__ == "__main__":
    main()
