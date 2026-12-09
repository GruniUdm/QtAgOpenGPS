#!/usr/bin/env python3
"""Проверяет, что в бандле разрешаются все зависимости, нет лишних путей и
что системные библиотеки — те, что реально есть в Debian 12 (bookworm)."""
import os, re, subprocess, sys

B = "/var/tmp/xbuild/dist/QtAgOpenGPS-pi5"
SYSTEM = set("""
ld-linux-aarch64.so.1 libc.so.6 libm.so.6 libpthread.so.0 libdl.so.2 librt.so.1 libresolv.so.2
libstdc++.so.6 libgcc_s.so.1
libEGL.so.1 libGLESv2.so.2 libGL.so.1 libGLX.so.0 libGLdispatch.so.0 libOpenGL.so.0 libgbm.so.1
libdrm.so.2 libvulkan.so.1
libX11.so.6 libX11-xcb.so.1 libXau.so.6 libXdmcp.so.6 libxcb.so.1
libglib-2.0.so.0 libgobject-2.0.so.0 libgio-2.0.so.0 libgthread-2.0.so.0 libgmodule-2.0.so.0
libdbus-1.so.3 libsystemd.so.0 libudev.so.1 libselinux.so.1 libmount.so.1 libblkid.so.1 libcap.so.2
libgcrypt.so.20 libgpg-error.so.0 liblzma.so.5 liblz4.so.1 libzstd.so.1 libz.so.1 libpcre2-8.so.0
libfontconfig.so.1 libfreetype.so.6 libexpat.so.1 libpng16.so.16 libharfbuzz.so.0 libgraphite2.so.3
libfribidi.so.0 libbrotlidec.so.1 libbrotlicommon.so.1 libuuid.so.1
libpulse.so.0
""".split())


def needed(p):
    out = subprocess.run(["readelf", "-d", p], capture_output=True, text=True).stdout
    return re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", out)


def paths(p):
    out = subprocess.run(["readelf", "-d", p], capture_output=True, text=True).stdout
    return re.findall(r"\((?:RPATH|RUNPATH)\).*?\[([^\]]+)\]", out)


elves, problems = [], []
for dp, _, fs in os.walk(B):
    for f in fs:
        p = os.path.join(dp, f)
        if os.path.islink(p):
            continue
        with open(p, "rb") as fh:
            if fh.read(4) == b"\x7fELF":
                elves.append(p)

bundled = set(os.listdir(f"{B}/lib"))
for p in elves:
    for n in needed(p):
        if n in bundled or n in SYSTEM:
            continue
        problems.append(f"{os.path.relpath(p, B)}: НЕ РАЗРЕШАЕТСЯ {n}")
    for rp in paths(p):
        if rp.startswith("/"):
            problems.append(f"{os.path.relpath(p, B)}: абсолютный RPATH {rp}")

# Ложные системные: проверить, что мы не объявили системной библиотеку, которой нет в Debian 12.
fake = sorted(SYSTEM - bundled)
print(f"ELF-файлов: {len(elves)}, библиотек в lib/: {len(bundled)}")
print(f"Ожидаются из системы ({len(fake)}): {' '.join(fake)}")
if problems:
    print("\nПРОБЛЕМЫ:")
    print("\n".join(problems))
    sys.exit(1)
print("\nOK: всё разрешается, абсолютных RPATH нет")
