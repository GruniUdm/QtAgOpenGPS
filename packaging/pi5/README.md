# Переносимый бандл QtAgOpenGPS для Raspberry Pi 5

Как собрать один архив, который можно отдать человеку: он распаковывает,
запускает `./install.sh` — и приложение работает на его малине без Qt,
без сборки и без ручной возни с библиотеками.

Результат: `QtAgOpenGPS-pi5.tar.gz` (~97 МБ, внутри 218 МБ), установка в
`/opt/QtAgOpenGPS`, команда `qtagopengps`, ярлык в меню.

```bash
python3 packaging/pi5/make-bundle.py    # собрать → /var/tmp/xbuild/dist/QtAgOpenGPS-pi5.tar.gz
python3 packaging/pi5/verify-bundle.py  # проверить
```

Скрипты можно запускать из любого каталога: входные файлы они берут из
`/var/tmp/xbuild`, а `run.sh`/`install.sh`/`uninstall.sh`/`README.txt` для
архива — из `packaging/pi5/bundle/`.

---

## 1. На чём это держится

Кросс-сборочное окружение и его устройство описаны в
[`claudedocs/debian11_arm64_cross_build.md`](../claudedocs/debian11_arm64_cross_build.md).
Здесь важно только то, что влияет на переносимость:

| Что | Значение | Почему важно |
|---|---|---|
| Целевая ОС сборки | Debian 11 bullseye, glibc 2.31 | более старую glibc на малине не поставить, чем собрано |
| Архитектура | `-march=armv8.2-a` | бинарник содержит ~14 тыс. `ldaddal` (LSE-атомики) → только Cortex-A76 и новее, то есть **Pi 5**; на Pi 4 будет `Illegal instruction` |
| Qt | 6.8.3, собран из `~/Qt/6.8.3/Src` в `qt-install/` | системного Qt 6.8.3 нет ни в Debian 11, ни в Debian 12 |
| QML | вкомпилирован в бинарник через qrc | исходники `qml/` в бандл не нужны |

Проверить архитектуру бинарника перед отправкой:

```bash
readelf -A aog-build/QtAgOpenGPS | head              # Tag_CPU_arch
objdump -d QtAgOpenGPS.stripped | grep -c ldaddal    # >0 → нужен ARMv8.2
```

## 2. Что делает `make-bundle.py`

1. Копирует `aog-build/QtAgOpenGPS` в `dist/QtAgOpenGPS-pi5/bin/`, стрипает.
2. Переписывает его `RPATH` с `/var/tmp/xbuild/qt-install/lib:` на
   `$ORIGIN/../lib`. Правка идёт **на месте, в `.dynstr`**: новая строка
   короче старой (11 против 32 байт), поэтому длина таблицы не меняется и
   `patchelf` не нужен. Скрипт падает, если строка не найдена или встречается
   больше одного раза.
3. Копирует нужные плагины Qt и QML-модули целиком, затем считает
   транзитивное замыкание `NEEDED` **включая плагины и QML-плагины** —
   именно так подтягиваются `libQt6XcbQpa`, `libQt6Svg`,
   `libQt6EglFSDeviceIntegration`, которые не нужны самому приложению.
4. Стрипает все `.so` и пишет `lib/BUNDLED.txt` (список упакованного —
   `install.sh` по нему проверяет целостность после установки).
5. Кладёт `run.sh`, `install.sh`, `uninstall.sh`, `README.txt` из `bundle/`.
6. Пакует `dist/QtAgOpenGPS-pi5.tar.gz`.

`verify-bundle.py` независимо обходит все ELF в бандле и проверяет, что каждая
`NEEDED` либо лежит в `lib/`, либо входит в список системных, и что абсолютных
`RPATH` нигде не осталось. Прогоняйте его после каждой правки скрипта.

## 3. Раскладка и почему она именно такая

```
bin/QtAgOpenGPS     RUNPATH = $ORIGIN/../lib  → <bundle>/lib
bin/qt.conf         Prefix=..  → <bundle>; Plugins=plugins, Qml2Imports=qml
bin/icons/          findIconPath() ищет icons/64x64/icon.png рядом с бинарником
lib/                Qt + сторонние библиотеки
plugins/            RUNPATH = $ORIGIN/../../lib → <bundle>/lib
qml/QtQuick/…       RUNPATH = $ORIGIN/../../lib     → <bundle>/lib
qml/QtQuick/Controls/…  $ORIGIN/../../../lib        → <bundle>/lib
qml/Qt/labs/…       $ORIGIN/../../../../lib         → <bundle>/lib
```

Все относительные `RUNPATH` в `qt-install/` уже посчитаны под эту глубину:
`plugins/<каталог>/`, `qml/<модуль>/`, `qml/QtQuick/<модуль>/` и т. д. —
поэтому переносить `plugins/` и `qml/` на другой уровень нельзя, иначе Qt
перестанет находить `lib/`. Бинарник лежит в `bin/`, чтобы `bin/qt.conf`
через `Prefix=..` указывал на корень бандла.

Сторонние библиотеки из `lib/` (ICU, FFmpeg) своего `RUNPATH` не имеют,
поэтому их взаимные зависимости разрешаются только через
`LD_LIBRARY_PATH`, который выставляет `run.sh`. Запускать
`bin/QtAgOpenGPS` напрямую не нужно — ярлык и `qtagopengps` ведут на
`run.sh`.

## 4. Что кладётся внутрь, а что берётся из системы

Внутрь — всё, что зависит от версии и чего может не быть на малине:
ICU 67, OpenSSL 1.1, FFmpeg 58, xcb-хелперы, libxkbcommon,
fontconfig/freetype, glib, libstdc++-зависимые мелочи.

Из системы — только то, что обязано совпадать с конкретной платой и ядром:

* glibc (`libc`, `libm`, `libpthread`, `ld-linux`, …) — линковать чужую нельзя;
* Mesa: `libEGL`, `libGLESv2`, `libgbm`, `libdrm`, `libglvnd` — драйвер GPU;
* X11/libglib/libdbus/libsystemd — базовая система.

Этот список — `SYSTEM_LIBS` в `make-bundle.py` и одновременно список
пакетов `DEPS` в `bundle/install.sh`. **Меняя один, меняйте другой**,
иначе либо библиотека уедет в бандл зря, либо установщик не поставит
нужное.

Шрифты (`fonts-dejavu-core`) обязательны: без них QML рисует квадраты.

## 5. Чего в бандле сознательно нет

* `libnoplat.so` — это обход бага Mali-G52 на RK3568 (`EGL_EXT_platform_x11`
  с 32-битным `xcb_window_t`). На Pi 5 с Mesa он не нужен и только мешает.
  Если понадобится вернуть поддержку RK3568 — это отдельный бандл.
* Плагин Wayland — в этой сборке Qt его нет. `run.sh` ставит
  `QT_QPA_PLATFORM=xcb`, то есть работа идёт через XWayland, который есть в
  Raspberry Pi OS по умолчанию. На чистом X11 это тоже верно.
* Медиа-бэкенд QtMultimedia (`plugins/multimedia/`) — его не было и в
  исходной сборке Qt, поэтому при старте печатается
  `No QtMultimedia backends found`. Это не ошибка и на родной плате тоже.
* `platformthemes/libqgtk3.so` — тянет весь GTK. Стили QML
  (Material/Fusion/Basic) упакованы, внешняя тема не нужна.

## 6. Что делает `install.sh` на малине

1. Проверяет `uname -m` = `aarch64` (на 32-битной ОС ставить бессмысленно).
2. Проверяет glibc ≥ 2.30 по `ldd --version`.
3. `apt-get install` системных пакетов (`--no-deps`, если не хочется).
4. Копирует `bin/ lib/ plugins/ qml/ run.sh` в `/opt/QtAgOpenGPS`
   (или в `--prefix`).
5. Проверяет, что `ldd` не находит `not found`, и что все файлы из
   `lib/BUNDLED.txt` на месте.
6. Делает `/usr/local/bin/qtagopengps`, `.desktop` в
   `/usr/local/share/applications`, по флагу `--autostart` — ещё и автозапуск.

`uninstall.sh` убирает всё это и не трогает личные данные пользователя.

## 7. Как проверить, не отправляя малине

Быстрый прогон без платы — через qemu-user (пакет не нужен, достаточно
скачать и распаковать `.deb`):

```bash
apt-get download qemu-user-static
dpkg-deb -x qemu-user-static_*.deb /tmp/qemu
B=dist/QtAgOpenGPS-pi5
HOME=/tmp/qh QT_QPA_PLATFORM=offscreen \
LD_LIBRARY_PATH=$B/lib QT_PLUGIN_PATH=$B/plugins QML2_IMPORT_PATH=$B/qml \
  timeout 45 /tmp/qemu/usr/bin/qemu-aarch64-static -L /var/tmp/xbuild/sysroot -cpu max \
  $B/bin/QtAgOpenGPS
```

`exit=124` означает «живёт до таймаута», то есть Qt инициализировался, плагин
платформы и QML загрузились. Если QML не сошёлся, приложение само печатает
`MainWindow.qml did not load. Aborting.` и завершается.

Второй полезный прогон — с `QT_DEBUG_PLUGINS=1`, чтобы видеть, что
платформенный плагин берётся из `plugins/` бандла, а не откуда-то ещё.

Сам `install.sh` на x86-хосте проверяется подменой `uname`, `ldd`, `id` и
`sudo` в `PATH` и запуском с `--prefix /tmp/… --no-deps`.

## 8. Типовые поломки

| Симптом | Причина |
|---|---|
| `Illegal instruction` | плата не ARMv8.2 (Pi 4 и старше) |
| `error while loading shared libraries: libicuuc.so.67` | бандл распакован не целиком или запускается голый `bin/QtAgOpenGPS` вместо `run.sh` |
| `qt.qpa.xcb: could not connect to display` | нет `DISPLAY`, либо не запущен XWayland; из SSH: `DISPLAY=:0 ./run.sh` |
| Приложение стартует, но окно пустое | лаунчер не тот: должен быть `run.sh`, чтобы подхватился `LD_LIBRARY_PATH` |
| `version GLIBC_2.3x not found` | на малине старее Bullseye — обновите систему |
| После `make-bundle.py` Qt не находит плагины | сдвинули `bin/` или `plugins/`; `qt.conf` и `$ORIGIN` рассчитаны на текущую глубину |

## 9. Если нужно пересобрать после изменений в коде

```bash
cd ~/github/QtAgOpenGPS && ./build-debian11-arm64.sh     # → /var/tmp/xbuild/aog-build/QtAgOpenGPS
python3 packaging/pi5/make-bundle.py
python3 packaging/pi5/verify-bundle.py
```

`make-bundle.py` берёт **нестрипаный** `aog-build/QtAgOpenGPS`, а не
`QtAgOpenGPS.stripped`: стрип и правку `RPATH` он делает сам над копией.
