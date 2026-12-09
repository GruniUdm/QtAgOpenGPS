#!/bin/sh
# Запуск QtAgOpenGPS из распакованного/установленного каталога.
HERE=$(cd "$(dirname "$0")" && pwd)

export LD_LIBRARY_PATH="$HERE/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$HERE/plugins"
export QML2_IMPORT_PATH="$HERE/qml"

# На Raspberry Pi с Wayland (labwc/wayfire) Qt-плагина wayland в этой сборке нет,
# поэтому по умолчанию идём через XWayland. На чистом X11 это тоже верно.
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
if [ "$QT_QPA_PLATFORM" = "xcb" ] && [ -z "$DISPLAY" ]; then
    export DISPLAY=:0
fi

cd "$HERE"
exec "$HERE/bin/QtAgOpenGPS" "$@"
