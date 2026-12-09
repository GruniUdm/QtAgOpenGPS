# Cross-compiling QtAgOpenGPS for RK3568 / Debian 11 (aarch64)

Target board: Rockchip RK3568 (4x Cortex-A55, Mali-G52), Debian 11 bullseye
vendor image, Xorg + XFCE, `linaro@192.168.0.107` (password `linaro`).

Debian 11 only ships Qt 5.15, and building Qt natively on the A55 would take
10+ hours, so Qt 6.8.3 and the app are cross-compiled on the development PC
and copied to the board.

## Everyday use

```bash
cd ~/qtaog/qtaog011026

./build-debian11-arm64.sh                              # build only
BOARD_PASS=linaro ./build-debian11-arm64.sh --deploy   # build + copy to the board
BOARD_PASS=linaro ./build-debian11-arm64.sh --run      # build + copy + restart on the board display
./build-debian11-arm64.sh --clean                      # wipe build dir and reconfigure
```

- `--deploy` replaces the binary but does not stop a running app; the new
  version is used on next start. The previous binary is kept as
  `~/QtAgOpenGPS/QtAgOpenGPS.prev` on the board.
- `--run` restarts the app on the board's display; log: `/tmp/aog.log` on the board.
- Environment overrides: `BOARD` (ssh target), `BOARD_PASS` (or set up a key
  once with `ssh-copy-id linaro@192.168.0.107`), `JOBS`, `XBUILD`.

## Layout

### Development PC — `/var/tmp/xbuild` (ext4; `~` is NTFS, unsuitable for builds)

| Path | Contents |
|---|---|
| `gcc-arm-10.3-2021.07-x86_64-aarch64-none-linux-gnu/` | ARM GNU toolchain (gcc 10.3) |
| `sysroot/` | copy of the board's `/usr` incl. `-dev` packages |
| `toolchain-aarch64.cmake` | CMake toolchain file |
| `qt-build/`, `qt-install/` | Qt 6.8.3 aarch64 build tree / staged install |
| `aog-build/` | QtAgOpenGPS build tree |
| `noplat.c`, `libnoplat.so` | Mali EGL workaround (see below) |
| `gltest/` | small Qt GL test program used for debugging |

Do not delete `/var/tmp/xbuild` (~5 GB): recreating it means redoing all of
the steps below. Host tools used: `~/Qt/6.8.3/gcc_64` (host Qt),
`~/Qt/Tools/CMake` (3.29), `~/Qt/Tools/Ninja`.

### Board

| Path | Contents |
|---|---|
| `/opt/qt6.8-aarch64` | Qt 6.8.3 runtime (registered in `/etc/ld.so.conf.d/50-qt6.8-aarch64.conf`) |
| `~/QtAgOpenGPS/QtAgOpenGPS` | the app |
| `~/QtAgOpenGPS/run.sh` | launcher (sets Qt paths + preloads `libnoplat.so`) |
| `~/Desktop/QtAgOpenGPS.desktop` | desktop shortcut (also in `~/.local/share/applications`) |

Always start the app through `run.sh`; started directly, the window stays transparent.

## Gotchas found during setup

### Mali: transparent window (fixed by `libnoplat.so`)
libmali advertises `EGL_EXT_platform_x11`. Qt's xcb_egl plugin then calls
`eglCreatePlatformWindowSurfaceEXT` with a pointer to a 32-bit `xcb_window_t`,
while Mali reads a 64-bit X11 `Window` → nothing is presented, the window
shows the desktop behind it (even a plain `glClear` does not appear;
glmark2 works). `libnoplat.so` is an `LD_PRELOAD` shim that removes
`EGL_*_platform_x11` from `eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS)`, so
Qt falls back to `eglGetDisplay` / `eglCreateWindowSurface`.

### Toolchain vs. board glibc
The ARM toolchain's own libstdc++ requires glibc 2.33; the board has 2.31.
The toolchain file therefore uses the board's libstdc++ and C++ headers from
the sysroot (`-nostdinc++`, `-isystem .../c++/10`,
`-L sysroot/usr/lib/gcc/aarch64-linux-gnu/10`). The toolchain's
`include-fixed/pthread.h` and `include-fixed/bits/` were moved to
`disabled-include-fixed/` (they are for glibc 2.33 and break with 2.31).

### Sysroot
- Copied with `tar` over ssh (no rsync on the board; WiFi is slow — compress).
- Absolute symlinks were converted to relative ones (`scripts/fixlinks.py`).
- Debian multiarch: `-isystem sysroot/usr/include/aarch64-linux-gnu`,
  `-B/-L/-rpath-link sysroot/usr/lib/aarch64-linux-gnu`.

### Board apt sources
The vendor mirror (ustc) was extremely slow, and the bullseye-security pool
has been removed from deb.debian.org / security.debian.org. Current
`/etc/apt/sources.list`:

```
deb http://deb.debian.org/debian bullseye main contrib non-free
deb http://deb.debian.org/debian bullseye-updates main contrib non-free
deb http://archive.debian.org/debian-security bullseye-security main contrib non-free
```

Original saved as `/etc/apt/sources.list.bak-ustc`. Many vendor packages
(libdrm, xserver, libmali, gstreamer, rockchip-*) are on hold — leave them.

### App CMake
`CMakeLists.txt` sets `QT_HOST_PATH=/usr` when cross-compiling, so it must be
passed explicitly: `-DQT_HOST_PATH=~/Qt/6.8.3/gcc_64` (the script does this).

## Rebuilding Qt (only if new Qt modules are needed)

1. Install the extra `-dev` packages on the board and refresh the sysroot
   (copy the new files, then run `python3 -I scripts/fixlinks.py sysroot`).
2. Configure (add modules to `QT_BUILD_SUBMODULES`):

```bash
cd /var/tmp/xbuild/qt-build
export PATH=$HOME/Qt/Tools/CMake/bin:$HOME/Qt/Tools/Ninja:$PATH
cmake -G Ninja -S $HOME/Qt/6.8.3/Src -B . \
 -DCMAKE_TOOLCHAIN_FILE=/var/tmp/xbuild/toolchain-aarch64.cmake \
 -DQT_HOST_PATH=$HOME/Qt/6.8.3/gcc_64 \
 -DCMAKE_INSTALL_PREFIX=/opt/qt6.8-aarch64 -DCMAKE_STAGING_PREFIX=/var/tmp/xbuild/qt-install \
 -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON \
 -DQT_BUILD_SUBMODULES="qtbase;qtshadertools;qtdeclarative;qtsvg;qtimageformats;qtmultimedia;qtpositioning;qtlocation;qtserialport;qtconnectivity;qtcharts" \
 -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF \
 -DINPUT_opengl=es2 -DFEATURE_opengles2=ON -DFEATURE_egl=ON -DFEATURE_xcb=ON -DFEATURE_xcb_xlib=ON -DFEATURE_xlib=ON \
 -DFEATURE_eglfs=ON -DFEATURE_wayland=OFF -DFEATURE_vulkan=OFF \
 -DFEATURE_ffmpeg=OFF -DFEATURE_gstreamer=OFF -DFEATURE_pulseaudio=ON \
 -DFEATURE_openssl_runtime=ON -DFEATURE_dbus=ON -DFEATURE_glib=ON -DFEATURE_fontconfig=ON \
 -DFEATURE_system_doubleconversion=OFF
```

3. `ninja -j16 && cmake --install .` (~35 min on the 16-core PC).
4. Copy to the board:

```bash
tar -C /var/tmp/xbuild/qt-install -czf - . | ssh linaro@192.168.0.107 \
  'cat > /tmp/qt.tgz && sudo sh -c "mkdir -p /opt/qt6.8-aarch64 && tar -C /opt/qt6.8-aarch64 -xzf /tmp/qt.tgz && rm /tmp/qt.tgz && ldconfig"'
```

5. Rebuild the app with `./build-debian11-arm64.sh --clean --run`.

`FEATURE_system_doubleconversion=OFF` is needed because the sysroot's
double-conversion CMake config contains an absolute `/usr/include` path.

## Known limitations

- QtMultimedia has no media backend (ffmpeg/gstreamer in bullseye are too
  old) — `QSoundEffect`/`QAudioSink` work, `MediaPlayer`/video do not.
- Warning `Primitive topology 0x6 not supported`: `QSGGeometry::DrawTriangleFan`
  is not supported by Qt RHI on this backend (the same warning appears on the
  Raspberry Pi build); geometry using it is likely not drawn.
- Rendering tweaks for this board (in the app, all non-Android platforms):
  MSAA x4 (`main.cpp`, override with `AOG_MSAA_SAMPLES`, `0` = off) and
  mipmaps on the floor texture (`scenegraph/texturefactory.cpp`) against
  grid flicker and distant-texture noise.

## Portable bundle for other boards (Raspberry Pi 5)

To hand the app to someone else as a self-contained archive with an install
script (Qt, ICU, OpenSSL, FFmpeg bundled; only glibc/Mesa/X11 from the
system), see [`packaging/pi5/README.md`](../packaging/pi5/README.md).
Short version: `python3 packaging/pi5/make-bundle.py` →
`/var/tmp/xbuild/dist/QtAgOpenGPS-pi5.tar.gz`.
