# Значок RedComplex

Фирменный знак приложения: зелёное поле и упрощённый комбайн, который
собирает приложения-плитки в бункер. Множество решений сводится в одно
приложение — отсюда и «комбайн».

## Файлы

- `red-complex.svg` — векторный источник, правится в любом редакторе SVG.
- `red-complex-<размер>.png` — растровые размеры 16…1024 для интерфейса.
- `red-complex.ico` — значок Windows (16, 20, 24, 32, 40, 48, 64, 128, 256).

SVG — единственный источник: PNG и ICO собраны из него. Обычная сборка
приложения их **не** пересобирает, готовые файлы лежат в репозитории.

## Как используется

- `red-complex.ico` встраивается в `RedComplexLauncher.exe` ресурсом `101`
  (`assets/launcher_icon.rc.in`): значок файла и панели задач.
- PNG входят в `assets/app_icon.qrc` и отдаются `LauncherApplication` через
  `Application::applicationIcon()` как `QIcon` окна.
- Копия `.ico` кладётся в переносимую сборку как `RedComplex.ico` — для ярлыка
  `RedComplex.lnk`, который создаёт `RedComplex.cmd` при первом запуске.

## Как пересобрать PNG и ICO

После правки SVG запустите из корня репозитория:

```powershell
.\scripts\generate-icons.ps1
```

Скрипт собирает служебную цель `IconGenerator` (консольный инструмент на Qt Svg,
внешние Inkscape/ImageMagick не нужны) и перезаписывает файлы в этом каталоге.
Затем пересоберите `RedComplexLauncher`, чтобы новый ICO попал в exe:

```powershell
cmake --build build\x64-Clang-Debug --target RedComplexLauncher
```

Параметры скрипта: `-Svg` (другой исходник), `-OutputDirectory` (другой
каталог), `-Sizes` (список размеров), `-NoBuild` (использовать уже собранный
`IconGenerator`). Подробнее — [scripts/README.md](../../../../../scripts/README.md).

Состав набора задан в `app_icon.qrc`; после добавления нового размера
обновите список в `LauncherApplication::applicationIcon()`.
