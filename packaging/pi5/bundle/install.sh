#!/bin/sh
# Установка QtAgOpenGPS на Raspberry Pi (aarch64).
#
#   ./install.sh                 в /opt/QtAgOpenGPS + ярлык в меню
#   ./install.sh --prefix ~/Apps установить в свой каталог
#   ./install.sh --no-deps       не ставить системные пакеты через apt
#   ./install.sh --autostart     ещё и автозапуск при входе в графическую сессию
set -eu

PREFIX=/opt/QtAgOpenGPS
DO_DEPS=1
AUTOSTART=0
while [ $# -gt 0 ]; do
    case "$1" in
        --prefix) PREFIX=${2:?--prefix требует путь}; shift 2 ;;
        --prefix=*) PREFIX=${1#*=}; shift ;;
        --no-deps) DO_DEPS=0; shift ;;
        --autostart) AUTOSTART=1; shift ;;
        -h|--help) sed -n '2,9p' "$0"; exit 0 ;;
        *) echo "Неизвестный параметр: $1" >&2; exit 1 ;;
    esac
done

SRC=$(cd "$(dirname "$0")" && pwd)

if [ "$(uname -m)" != "aarch64" ]; then
    echo "ОШИБКА: эта сборка для aarch64 (Raspberry Pi 4/5 с 64-битной ОС)." >&2
    echo "Сейчас: $(uname -m)." >&2
    exit 1
fi

# glibc на цели должна быть не старше 2.30 (Debian 11 / Raspberry Pi OS Bullseye и новее).
glibc_ok=$(ldd --version 2>/dev/null | head -1 | grep -oE '[0-9]+\.[0-9]+$' || echo 0)
if [ "${glibc_ok%%.*}" -lt 2 ] || { [ "${glibc_ok%%.*}" -eq 2 ] && [ "${glibc_ok#*.}" -lt 30 ]; }; then
    echo "ОШИБКА: нужна glibc >= 2.30 (Debian 11 / Bullseye и новее), найдена $glibc_ok." >&2
    echo "Обновите систему: sudo apt update && sudo apt full-upgrade" >&2
    exit 1
fi

SUDO=""
if [ "$(id -u)" -ne 0 ]; then
    if command -v sudo >/dev/null 2>&1; then SUDO="sudo"; fi
fi

# Системные библиотеки, которые намеренно не входят в бандл (графика Mesa, glibc, X11).
DEPS="libc6 libstdc++6 libegl1 libgles2 libgl1 libglx0 libglvnd0 libgbm1 libdrm2
      libx11-6 libx11-xcb1 libxcb1 libglib2.0-0 libdbus-1-3 libsystemd0 libudev1
      libfontconfig1 libfreetype6 libexpat1 libpng16-16 libharfbuzz0b libfribidi0
      libbrotli1 libuuid1 libpulse0 libgcrypt20 libgpg-error0 liblzma5 liblz4-1
      libzstd1 zlib1g xkb-data fonts-dejavu-core"

if [ "$DO_DEPS" = 1 ] && command -v apt-get >/dev/null 2>&1; then
    echo "==> Проверяю системные пакеты"
    # shellcheck disable=SC2086
    if $SUDO apt-get install -y --no-install-recommends $DEPS >/dev/null 2>&1; then
        echo "    готово"
    else
        echo "    ВНИМАНИЕ: автоматическая установка не удалась (нет прав или сети)."
        echo "    Если приложение не запустится, выполните:"
        echo "      sudo apt update && sudo apt install -y $DEPS"
    fi
fi

echo "==> Устанавливаю в $PREFIX"
$SUDO mkdir -p "$PREFIX"
$SUDO cp -a "$SRC/bin" "$SRC/lib" "$SRC/plugins" "$SRC/qml" "$SRC/run.sh" "$PREFIX/"
$SUDO chmod +x "$PREFIX/run.sh" "$PREFIX/bin/QtAgOpenGPS"

# Проверка, что все зависимости разрешаются.
missing=$(cd "$PREFIX" && LD_LIBRARY_PATH="$PREFIX/lib" ldd bin/QtAgOpenGPS 2>/dev/null | awk '/not found/{print $1}' | sort -u)
libs_missing=""
for so in $(cat "$PREFIX/lib/BUNDLED.txt" 2>/dev/null); do
    [ -e "$PREFIX/lib/$so" ] || libs_missing="$libs_missing $so"
done
if [ -n "$missing$libs_missing" ]; then
    echo
    echo "ВНИМАНИЕ: не хватает библиотек:$missing$libs_missing"
    echo "Поставьте их через apt, например: sudo apt install -y $DEPS"
else
    echo "    все зависимости на месте"
fi

# Ярлык в PATH.
BINDIR=/usr/local/bin
if $SUDO install -d "$BINDIR" 2>/dev/null && $SUDO ln -sf "$PREFIX/run.sh" "$BINDIR/qtagopengps" 2>/dev/null; then
    echo "==> Команда: qtagopengps"
fi

# Пункт в меню приложений.
ICON="$PREFIX/bin/icons/64x64/icon.png"
ENTRY_DIR=/usr/local/share/applications
if $SUDO install -d "$ENTRY_DIR" 2>/dev/null; then
    $SUDO tee "$ENTRY_DIR/qtagopengps.desktop" >/dev/null <<EOF
[Desktop Entry]
Type=Application
Name=QtAgOpenGPS
Comment=GPS guidance for agriculture
Exec=$PREFIX/run.sh
Icon=$ICON
Terminal=false
Categories=Utility;Science;
EOF
    $SUDO chmod 644 "$ENTRY_DIR/qtagopengps.desktop"
fi

if [ "$AUTOSTART" = 1 ]; then
    AUTODIR="${XDG_CONFIG_HOME:-$HOME/.config}/autostart"
    mkdir -p "$AUTODIR"
    cat > "$AUTODIR/qtagopengps.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=QtAgOpenGPS
Exec=$PREFIX/run.sh
Icon=$ICON
X-GNOME-Autostart-enabled=true
EOF
    echo "==> Автозапуск включён: $AUTODIR/qtagopengps.desktop"
fi

echo
echo "Готово. Запуск:  qtagopengps    (или $PREFIX/run.sh)"
echo "Удалить:         $SRC/uninstall.sh"
