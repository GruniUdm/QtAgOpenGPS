#!/bin/sh
# Удаление QtAgOpenGPS, установленного через install.sh
set -eu

PREFIX=/opt/QtAgOpenGPS
while [ $# -gt 0 ]; do
    case "$1" in
        --prefix) PREFIX=${2:?--prefix требует путь}; shift 2 ;;
        --prefix=*) PREFIX=${1#*=}; shift ;;
        -h|--help) sed -n '2,3p' "$0"; exit 0 ;;
        *) echo "Неизвестный параметр: $1" >&2; exit 1 ;;
    esac
done

SUDO=""
[ "$(id -u)" -ne 0 ] && command -v sudo >/dev/null 2>&1 && SUDO="sudo"

$SUDO rm -f /usr/local/bin/qtagopengps
$SUDO rm -f /usr/local/share/applications/qtagopengps.desktop
rm -f "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/qtagopengps.desktop"
$SUDO rm -rf "$PREFIX"

echo "Удалено. Личные данные приложения (настройки, поля) в домашнем каталоге не тронуты."
