RedComplex — переносимая сборка для Windows x64
================================================

Запуск
------
Дважды щёлкните RedComplex.cmd (или запустите его из консоли).

При первом запуске рядом с запускалкой создаётся RedComplex.lnk — ярлык с
фирменным значком приложения. Дальше запускать можно и через него: значок
виден в Проводнике, на панели задач и при закреплении программы.

При первом запуске эталонная конфигурация из папки Configurations копируется в
профиль пользователя:

    %LOCALAPPDATA%\Hash2000\red-complex

Дальше приложение работает с этой рабочей копией: её можно менять, и при
следующих запусках она не перезаписывается.

Вернуть эталонные описания приложения, тему и список миграций из этой сборки:

    RedComplex.cmd --system-check-reset

Команда копирует в рабочую копию только файлы, которые есть в Configurations,
и ничего не удаляет. Если такие файлы нужно сначала сохранить в архиве, а
лишние — удалить, используйте полное обновление:

    RedComplex.cmd --system-hard-reset

Текущая конфигурация архивируется в
%LOCALAPPDATA%\Hash2000\red-complex\backups\configuration.

Прежний аргумент /update-config оставлен как синоним --system-check-reset.

Базы данных, пользовательские профили и файлы в
%LOCALAPPDATA%\Hash2000\red-complex\data, users и profiles при этом не
затрагиваются. Те же операции доступны из консоли приложения:

    system action=check-reset
    system action=hard-reset

Выбор темы и yaml-приложения на один запуск (параметры перекрывают профиль):

    RedComplex.cmd --theme dark
    RedComplex.cmd --application base
    RedComplex.cmd -t dark -a singletone

Состав архива
-------------
RedComplex.cmd      запускалка
RedComplexLauncher.exe  приложение (со встроенным значком)
RedComplex.ico      значок приложения
RedComplex.lnk      ярлык с этим значком (создаётся при первом запуске)
*.dll               Qt 6 и зависимости: OpenSSL, SQLCipher, libsodium, yaml-cpp, ICU
platforms\, tls\,   плагины Qt (платформа Windows, стили, HTTPS, форматы изображений)
styles\ и другие
Configurations\     эталонная конфигурация: bootstrap.yaml, applications, assets,
                    database_types, dataflow
version.txt         версия сборки
LICENSE             лицензия проекта

Требования
----------
Windows 10/11 x64.

Если приложение не запускается из-за отсутствующих системных библиотек,
установите Visual C++ Redistributable 2015-2022 (x64) с сайта Microsoft.

Лицензии
--------
Проект распространяется по лицензии из файла LICENSE.

Qt 6 используется по лицензии LGPLv3:
https://www.qt.io/licensing/open-source-lgpl-obligations
