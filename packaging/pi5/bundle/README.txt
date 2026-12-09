QtAgOpenGPS для Raspberry Pi 5
==============================

Сборка для 64-битной системы (aarch64): Raspberry Pi OS / Debian 11 (Bullseye)
и новее. Собрана под ARMv8.2-A, поэтому процессор должен её поддерживать
(Cortex-A76 и новее, то есть Pi 5; на Pi 4 не запустится).

Установка
---------
    tar xzf QtAgOpenGPS-pi5.tar.gz
    cd QtAgOpenGPS-pi5
    ./install.sh

Скрипт поставит системные пакеты (glibc, Mesa, X11), скопирует программу в
/opt/QtAgOpenGPS, добавит команду qtagopengps и ярлык в меню приложений.

Полезные варианты:
    ./install.sh --prefix ~/Apps/QtAgOpenGPS   установить в свой каталог
    ./install.sh --no-deps                     не трогать apt
    ./install.sh --autostart                   запускать при входе в сессию

Запуск без установки — прямо из распакованного каталога:
    ./run.sh

Удаление:
    ./uninstall.sh

Что внутри
----------
    bin/QtAgOpenGPS   сама программа (QML вкомпилирован внутрь)
    lib/              Qt 6.8.3 и сторонние библиотеки, собранные под Debian 11
    plugins/          плагины Qt (xcb, eglfs, linuxfb, изображения, TLS, SQLite)
    qml/              QML-модули Qt
    run.sh            запуск с правильными путями
    install.sh        установка

Почему не «просто бинарник»
---------------------------
Программа собрана на Debian 11 (glibc 2.31), а Qt и его зависимости — не
системные, поэтому рядом с ней лежат ровно те версии libicu, libssl, libav*,
которыми она линковалась. Иначе на другой системе она не найдёт ICU 67,
OpenSSL 1.1 и libavformat 58.

Из системы берутся только: glibc, libstdc++, драйверы графики (Mesa: EGL/GLES,
libdrm, libgbm) и базовые X11/libglib — их подменять нельзя, они должны
совпадать с ядром и GPU-драйвером конкретной платы. Их и ставит install.sh.

Если что-то не запускается
--------------------------
Запустите run.sh из терминала и посмотрите вывод. Частые случаи:

* «error while loading shared libraries» — не хватает системного пакета:
      sudo apt install -y libegl1 libgles2 libgl1 libgbm1 libx11-6 libpulse0
* «qt.qpa.xcb: could not connect to display» — нет графической сессии или
  не установлен DISPLAY. Из SSH на рабочем столе:
      DISPLAY=:0 ./run.sh
* Тёмный/пустой экран, ошибки OpenGL — проверьте драйвер:
      glxinfo -B
  На Pi 5 нужен штатный KMS-драйвер Mesa (по умолчанию в Raspberry Pi OS).
* Ошибка «Illegal instruction» — процессор не поддерживает ARMv8.2
  (эта сборка для Pi 5; на Pi 4 не пойдёт).
