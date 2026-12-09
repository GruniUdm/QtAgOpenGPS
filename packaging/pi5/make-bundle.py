#!/usr/bin/env python3
"""Собирает самодостаточный бандл QtAgOpenGPS для Raspberry Pi 5 (aarch64).

Раскладка:  bin/ lib/ plugins/ qml/ + run.sh + install.sh
Результат:  /var/tmp/xbuild/dist/QtAgOpenGPS-pi5.tar.gz
"""
import os, re, shutil, stat, subprocess, sys, tarfile

ROOT = "/var/tmp/xbuild"
QT = f"{ROOT}/qt-install"
SYSROOT = f"{ROOT}/sysroot"
APP = f"{ROOT}/aog-build/QtAgOpenGPS"
STRIP = f"{ROOT}/gcc-arm-10.3-2021.07-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-strip"
SCRIPTS = os.path.dirname(os.path.abspath(__file__))
NAME = "QtAgOpenGPS-pi5"
OUT = f"{ROOT}/dist/{NAME}"

SEARCH = [f"{QT}/lib", f"{SYSROOT}/usr/lib/aarch64-linux-gnu", f"{SYSROOT}/usr/lib",
          f"{SYSROOT}/lib/aarch64-linux-gnu", f"{SYSROOT}/lib"]

# Берутся из системы на Pi (glibc/toolchain, Mesa, базовый десктоп). Ставятся install.sh через apt.
SYSTEM_LIBS = set("""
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

PLUGIN_DIRS = ["platforms", "xcbglintegrations", "egldeviceintegrations", "platforminputcontexts",
               "imageformats", "iconengines", "tls", "sqldrivers", "geoservices", "position",
               "networkinformation", "generic", "multimedia"]
PLUGIN_SKIP = {"libqminimalegl.so"}
PLATFORMTHEMES = ["libqxdgdesktopportal.so"]   # gtk3-тему не берём: тянет весь GTK

QML_SKIP = {"QtQuick3D", "QtTest", "Assets"}
QML_SUBSKIP = {"QtQuick/Controls/FluentWinUI3", "QtQuick/Controls/Imagine", "QtQuick/Controls/iOS",
               "QtQuick/Controls/macOS", "QtQuick/Controls/Windows"}


def needed(path):
    out = subprocess.run(["readelf", "-d", path], capture_output=True, text=True).stdout
    return re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", out)


def find_lib(name):
    for d in SEARCH:
        p = os.path.join(d, name)
        if os.path.exists(p):
            return p
    return None


def is_elf(path):
    with open(path, "rb") as f:
        return f.read(4) == b"\x7fELF"


def strip(path):
    os.chmod(path, os.stat(path).st_mode | stat.S_IWUSR)
    subprocess.run([STRIP, "--strip-unneeded", path], check=True)


def patch_app_rpath(path):
    """Заменяет абсолютный RUNPATH на $ORIGIN/../lib прямо в .dynstr (длина не растёт)."""
    data = bytearray(open(path, "rb").read())
    old = f"{QT}/lib:".encode()
    new = b"$ORIGIN/../lib"
    i = data.find(old + b"\0")
    if i < 0 or data.count(old) != 1:
        sys.exit("RUNPATH не найден или неоднозначен в бинарнике")
    data[i:i + len(old)] = new + b"\0" * (len(old) - len(new))
    open(path, "wb").write(data)
    rp = subprocess.run(["readelf", "-d", path], capture_output=True, text=True).stdout
    print("  app:", [l.strip() for l in rp.splitlines() if "PATH" in l])


def main():
    if os.path.exists(OUT):
        shutil.rmtree(OUT)
    for d in ("bin", "lib", "plugins", "qml"):
        os.makedirs(f"{OUT}/{d}")

    print("== приложение")
    app = f"{OUT}/bin/QtAgOpenGPS"
    shutil.copy2(APP, app)
    strip(app)
    patch_app_rpath(app)
    shutil.copytree(f"{ROOT}/aog-build/icons", f"{OUT}/bin/icons")
    with open(f"{OUT}/bin/qt.conf", "w") as f:
        f.write("[Paths]\nPrefix=..\nLibraries=lib\nPlugins=plugins\nQml2Imports=qml\n")

    print("== плагины Qt")
    roots = [app]
    for d in PLUGIN_DIRS:
        src = f"{QT}/plugins/{d}"
        if not os.path.isdir(src):
            continue
        os.makedirs(f"{OUT}/plugins/{d}")
        for so in sorted(os.listdir(src)):
            if so in PLUGIN_SKIP:
                continue
            dst = f"{OUT}/plugins/{d}/{so}"
            shutil.copy2(f"{src}/{so}", dst)
            roots.append(dst)
    os.makedirs(f"{OUT}/plugins/platformthemes")
    for so in PLATFORMTHEMES:
        dst = f"{OUT}/plugins/platformthemes/{so}"
        shutil.copy2(f"{QT}/plugins/platformthemes/{so}", dst)
        roots.append(dst)

    print("== QML-модули")
    for top in sorted(os.listdir(f"{QT}/qml")):
        src = f"{QT}/qml/{top}"
        if top in QML_SKIP:
            continue
        if os.path.isfile(src):
            shutil.copy2(src, f"{OUT}/qml/{top}")
            continue

        def ignore(dirpath, names, _top=top):
            rel = os.path.relpath(dirpath, f"{QT}/qml")
            return [n for n in names if f"{rel}/{n}" in QML_SUBSKIP]
        shutil.copytree(src, f"{OUT}/qml/{top}", ignore=ignore, symlinks=False)
    for dp, _, fs in os.walk(f"{OUT}/qml"):
        roots += [os.path.join(dp, f) for f in fs if f.endswith(".so")]

    print("== замыкание зависимостей")
    bundled, missing, queue = {}, set(), list(roots)
    while queue:
        for n in needed(queue.pop()):
            if n in SYSTEM_LIBS or n in bundled:
                continue
            p = find_lib(n)
            if not p:
                missing.add(n)
                continue
            dst = f"{OUT}/lib/{n}"
            shutil.copy2(os.path.realpath(p), dst)
            bundled[n] = dst
            queue.append(dst)
    if missing:
        sys.exit(f"не найдены библиотеки: {sorted(missing)}")

    print("== strip")
    for dp, _, fs in os.walk(OUT):
        for f in fs:
            p = os.path.join(dp, f)
            if p != app and not os.path.islink(p) and is_elf(p):
                strip(p)

    for s in ("run.sh", "install.sh", "uninstall.sh", "README.txt"):
        shutil.copy2(f"{SCRIPTS}/bundle/{s}", f"{OUT}/{s}")
        if s.endswith(".sh"):
            os.chmod(f"{OUT}/{s}", 0o755)

    with open(f"{OUT}/lib/BUNDLED.txt", "w") as f:
        f.write("\n".join(sorted(bundled)) + "\n")

    tgz = f"{ROOT}/dist/{NAME}.tar.gz"
    with tarfile.open(tgz, "w:gz") as t:
        t.add(OUT, arcname=NAME)
    size = sum(os.path.getsize(os.path.join(dp, f)) for dp, _, fs in os.walk(OUT) for f in fs)
    print(f"== готово: {len(bundled)} библиотек, {size / 2**20:.0f} MB распаковано, "
          f"архив {os.path.getsize(tgz) / 2**20:.0f} MB -> {tgz}")


if __name__ == "__main__":
    main()
