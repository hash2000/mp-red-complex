# Релизы: сборка, проверка, публикация

Документ описывает, как в проекте выпускается версия: чем собирается релизный
пакет, где появляется архив, как его проверить и как приложить к GitHub Release.

## Коротко

Релиз собирается локально одним скриптом:

```powershell
.\scripts\build-release.ps1 -Version 0.2.0
```

Скрипт делает Release-сборку под Windows x64, упаковывает переносимый архив
`artifacts\RedComplex-0.2.0-win64.zip` и проверяет, что в пакете есть все
внешние DLL. Готовый zip прикладывается к GitHub Release вручную.

## Почему сборка локальная, а не в GitHub Actions

Раньше релиз собирал workflow `.github/workflows/release.yml`: тег `vX.Y.Z`
запускал прогон на `windows-latest`, который ставил зависимости через vcpkg и
публиковал релиз. Сборка Qt 6 из исходников через vcpkg занимает десятки
гигабайт (buildtrees, установленные пакеты и кэш), а стандартный раннер GitHub
даёт меньше места — прогон падал на нехватке диска.

Workflow удалён. Сборка Qt и остальных портов vcpkg теперь выполняется на
машине разработчика, где места достаточно, а в GitHub попадает только готовый
архив — релиз создаётся вручную из веб-интерфейса или через `gh`.

## Требования к машине сборки

- Windows x64 и Visual Studio с clang-cl, CMake 4.1+ и Ninja в `PATH`.
- Клон vcpkg с зафиксированным в `vcpkg.json` `builtin-baseline`; каталог
  задаётся переменной `VCPKG_ROOT` (либо `CMakeSettings.json`, либо
  `-VcpkgRoot`).
- Свободное место: около 3 ГБ на релизный каталог сборки с уже установленными
  зависимостями и около 60 МБ на готовый архив. Если vcpkg пересобирает порты с
  нуля (сменился `builtin-baseline` или кэш), требуется заметно больше — до
  20 ГБ; сам кэш пакетов vcpkg занимает десятки гигабайт.
- Полный список параметров и общие требования — в
  [scripts/README.md](../../scripts/README.md).

## Как выпустить версию

1. Обновите рабочую копию и соберите пакет с версией будущего тега:

   ```powershell
   git switch main
   git pull
   .\scripts\build-release.ps1 -Version 0.2.0
   ```

2. Проверьте архив (см. «Проверка перед публикацией» ниже). Имя архива должно
   совпадать с версией тега: `v0.2.0` → `RedComplex-0.2.0-win64.zip`.

3. Поставьте аннотированный тег и отправьте его на GitHub:

   ```powershell
   git tag -a v0.2.0 -m "RedComplex 0.2.0"
   git push origin v0.2.0
   ```

4. Создайте GitHub Release и приложите к нему архив:
   **Releases → Draft a new release → Choose a tag → `v0.2.0` → Attach binaries →
   Publish release**. Через `gh` то же самое короче:

   ```powershell
   gh release create v0.2.0 artifacts\RedComplex-0.2.0-win64.zip `
     --title "RedComplex 0.2.0" `
     --notes "Переносимая сборка RedComplex для Windows x64."
   ```

   Версия с дефисом (`0.2.0-beta`) публикуется как pre-release: в веб-форме
   поставьте флажок **Set as a pre-release**, в `gh` добавьте `--prerelease`.

5. В описании релиза достаточно повторить инструкцию пользователю из
   `packaging/README.txt`: скачать zip, распаковать, запускать `RedComplex.cmd`.
   Готовые заметки о выпуске лежат рядом с этим файлом: [v0.0.8.md](v0.0.8.md)
   — текущая, [v0.0.7.md](v0.0.7.md) — предыдущая.

Теги не переиспользуются. Если нужно пересобрать версию, удалите тег и поставьте
заново:

```powershell
git tag -d v0.2.0                 # локально
git push origin :refs/tags/v0.2.0 # удалить на GitHub
```

## Что делает build-release.ps1

1. **Инструменты.** Инициализирует окружение Visual Studio (`INCLUDE`, `LIB`,
   `PATH`), находит clang-cl (в Visual Studio, затем в `PATH` и LLVM) и
   toolchain vcpkg. Без clang-cl сборка идёт компилятором MSVC с
   предупреждением.
2. **Конфигурация.** Готовит отдельный каталог `build\x64-Clang-Release`:
   генератор Ninja, `CMAKE_BUILD_TYPE=Release`, триплет `x64-windows`. Штатная
   Debug-сборка `build\x64-Clang-Debug` не затрагивается.
3. **Сборка.** `cmake --build build\x64-Clang-Release --target RedComplexLauncher`.
   Цель `RedComplexLauncher` собирается как GUI-приложение Windows (`WIN32_EXECUTABLE`),
   поэтому окно консоли при запуске не появляется. В Debug подсистема остаётся
   консольной — `qDebug()` и `stdout` видны при отладке. В Release сообщения Qt
   попадают в отладчик (OutputDebugString): консольного вывода у приложения нет.
4. **Упаковка.** Вызывает `scripts/package-release.ps1`: копирует
   `RedComplexLauncher.exe`, библиотеки Qt и зависимости из vcpkg, вызывает
   `windeployqt`, добавляет плагины Qt, `Configurations`, `README.txt`,
   `RedComplex.cmd`, `RedComplex.ico`, `LICENSE` и `version.txt`, проверяет
   комплектность через `dumpbin` и упаковывает каталог в zip.

Повторный запуск переиспользует каталог сборки: зависимости vcpkg уже
установлены, а CMake пересобирает только изменившиеся файлы. Первый запуск в
новом каталоге заметно дольше: vcpkg распаковывает пакеты из локального кэша.

## Версия пакета

- `-Version 0.2.0` — явная версия; ведущая `v` отбрасывается.
- Без `-Version` скрипт берёт тег текущего коммита (`v0.2.0` → `0.2.0`), а если
  коммит не помечен тегом — `0.0.0-local`. Такую сборку удобно проверять, но
  публиковать её как релиз не стоит.

Версия и параметры сборки попадают в `version.txt` внутри архива.

## Проверка перед публикацией

- **Тесты.** Запустите сборку с `-RunTests`: скрипт соберёт и прогонит тесты до
  упаковки и не станет упаковывать пакет из непроверенной сборки.
- **Зависимости.** Проверка `dumpbin` включена по умолчанию: если какая-то
  импортируемая DLL отсутствует в пакете и в System32, скрипт падает до
  публикации. Отключается флагом `-NoVerify`.
- **Живой запуск.** Соберите с `-KeepStaging` и запустите `RedComplex.cmd` из
  каталога `artifacts\RedComplex-<версия>-win64`: приложение должно открыть
  главное окно, консоль и панели, тема — примениться.
- **Значок.** `RedComplexLauncher.exe` в Проводнике и созданный при первом запуске
  `RedComplex.lnk` должны показывать фирменный значок; он же — в заголовке окна
  и на панели задач.
- **Состав архива.** В `artifacts\RedComplex-<версия>-win64` должны быть
  `platforms\qwindows.dll` (иначе приложение не стартует), `tls\qopensslbackend.dll`
  (иначе не работают HTTPS-запросы), `Configurations\bootstrap.yaml` и
  `version.txt` с ожидаемой версией.
- **Чистая машина.** Полезно распаковать архив на компьютере без Visual Studio
  и проверить первый запуск: так ловятся пропавшие runtime-библиотеки.

## Что внутри архива

```text
RedComplex-0.2.0-win64/
  RedComplex.cmd        запускалка: копирует конфигурацию в профиль при первом запуске
  RedComplex.ico        значок приложения для ярлыка
  RedComplex.lnk        ярлык с этим значком (создаётся при первом запуске)
  RedComplexLauncher.exe          приложение со встроенным значком
  Qt6*.dll, *.dll       Qt 6, OpenSSL, SQLCipher, libsodium, yaml-cpp, ICU
  platforms\, tls\,     плагины Qt: платформа Windows, стили, HTTPS,
  styles\, ...          форматы изображений и т. д.
  Configurations\       эталонная конфигурация (bootstrap.yaml, applications,
                        assets, database_types, dataflow)
  README.txt            инструкция для пользователя
  LICENSE
  version.txt           версия пакета, конфигурация сборки и baseline vcpkg
```

Часть зависимостей Qt лежит в vcpkg не в `bin`, а в `tools` (например,
`brotlidec.dll` и `bz2.dll`, которые нужны `freetype.dll` и `Qt6Network.dll`).
Скрипт упаковки добирает DLL и оттуда, поэтому архив запускается без Visual
Studio на машине пользователя.

## Первый запуск у пользователя

Приложение читает конфигурацию не рядом с `exe`, а из профиля:

```text
%LOCALAPPDATA%\Hash2000\red-complex
```

Поэтому архив нельзя просто распаковать и запустить `RedComplexLauncher.exe` на чистой
машине: сначала нужна эталонная конфигурация в профиле. Это делает
`RedComplex.cmd`:

- если `%LOCALAPPDATA%\Hash2000\red-complex\bootstrap.yaml` нет — копирует туда
  папку `Configurations`;
- создаёт рядом `RedComplex.lnk` с фирменным значком, если его ещё нет;
- затем запускает `RedComplexLauncher.exe`.

Каталог `profiles` (настройки пользователей) создаётся приложением при первом
запуске и не входит в эталонную конфигурацию, поэтому обновление конфигурации
его не перезаписывает.

`RedComplex.cmd --system-check-reset` повторно копирует эталонную конфигурацию поверх
рабочей (полезно после обновления сборки), не трогая `data`, `users` и
`profiles` в профиле.

## Обновление версий vcpkg

Версии портов задаёт `builtin-baseline` в `vcpkg.json` — коммит vcpkg, от
которого строятся зависимости. Менять его стоит осознанно:

1. Обновить клон vcpkg: `git -C <vcpkg> fetch; git -C <vcpkg> checkout <sha>`.
2. Заменить `builtin-baseline` в `vcpkg.json` на полный 40-символьный хеш.
3. Пересобрать пакет с нуля: `.\scripts\build-release.ps1 -Clean -Version <версия>`.
   Порты под новый baseline пересоберутся один раз и надолго; дальше пакеты
   берутся из локального кэша.

Новый baseline попадает в `version.txt` архива: по нему видно, из каких версий
библиотек собран пакет.

## Если сборка не собралась

| Симптом | Причина и что делать |
|---|---|
| «Не найден toolchain vcpkg» | Не задан `VCPKG_ROOT` и нет `cmakeToolchain` в `CMakeSettings.json`. Укажите каталог клона: `-VcpkgRoot D:\proj\vcpkg`. |
| vcpkg не находит `builtin-baseline` / порт не собирается | Клон vcpkg старше зафиксированного коммита: `git -C <vcpkg> fetch`. |
| `CMake was unable to find a build program corresponding to "Ninja"` | Ninja нет в `PATH`: установите и перезапустите терминал. |
| Сборка идёт MSVC вместо clang-cl | clang-cl не найден. Передайте путь явно: `-ClangClPath "<VS>\VC\Tools\Llvm\x64\bin\clang-cl.exe"`. |
| Не хватает места на диске при конфигурации | Освободите 15 ГБ: удалите старые каталоги `build\*` или кэш `%LOCALAPPDATA%\vcpkg\archives` (после этого зависимости придётся пересобрать). |
| `windeployqt` не найден, Qt копируется вручную | Feature `windeployqt` не установлена в vcpkg: переустановите зависимости или соберите с `-NoQtDeploy`, проверив DLL по `-VerifyDependencies`. |
| Сборка падает на конфигурации CMake | Смотрите вывод `cmake`: обычно это ошибка vcpkg или несовместимая версия CMake (нужна 4.1+). |
| Пакет собран, но у пользователя не стартует | Нужно запускать `RedComplex.cmd` (копирует `Configurations` в профиль); при ошибке системных библиотек — установить Visual C++ Redistributable 2015–2022 x64. |
| «Не удаётся найти `brotlidec.dll` / `bz2.dll`» | В пакет не попали зависимости Qt из `tools\Qt6\bin`; проверьте, что упаковка шла через `package-release.ps1` без ошибок, и включите `-VerifyDependencies`. |
| Не работают HTTPS-запросы | В архив не попал `tls\qopensslbackend.dll`; проверьте предупреждение шага упаковки. |
| На другом компьютере кнопки/вкладки светлые и другого размера | Сборка до версии с фиксированным стилем Fusion или устаревшая копия темы в профиле. Обновите сборку и выполните `RedComplex.cmd --system-check-reset`; подробности — [appearance](../appearance/README.md). |

## Ограничения

- **Только Windows x64.** Триплет `x64-windows` и `windeployqt` из vcpkg
  рассчитаны на Windows; для других платформ нужен отдельный сценарий.
- **Компилятор — clang-cl.** Проект штатно собирается им (см.
  `CMakeSettings.json`): Visual Studio даёт заголовки и библиотеки, clang-cl —
  компилятор. Чтобы собирать MSVC, уберите поиск clang-cl (`-ClangClPath` не
  задавать и убрать его из `PATH`).
- **Тесты по умолчанию не запускаются.** Релизная сборка намеренно короткая;
  тесты включаются флагом `-RunTests`.
- **Размер релиза.** Основной вес архива — ICU, Qt и плагины; это нормально
  для Qt-приложения. Если понадобится уменьшить, можно перейти на сборку Qt
  без ICU или исключить неиспользуемые модули.

## Связанные файлы

- `scripts/build-release.ps1` — конфигурация, Release-сборка и вызов упаковки.
- `scripts/package-release.ps1` — сборка каталога развёртывания и zip.
- `scripts/_common.ps1` — общие функции: окружение Visual Studio, поиск
  clang-cl и toolchain vcpkg.
- `packaging/RedComplex.cmd`, `packaging/README.txt` — файлы, попадающие в архив.
- `vcpkg.json` — зависимости, features и зафиксированный `builtin-baseline`.
