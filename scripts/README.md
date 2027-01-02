# Скрипты RedComplex

Каталог содержит обёртки над CMake и CTest для Windows: запуск тестов, сборка
релизного пакета и пересборка значка приложения. Все скрипты работают с тем же
деревом исходников, что и `CMakeSettings.json`, и не создают отдельную копию
проекта.

## Требования

- Windows и Windows PowerShell 5.1 или новее.
- CMake 4.1+ в `PATH` (`cmake`, `ctest`) и Ninja в `PATH`.
- Клон vcpkg и переменная `VCPKG_ROOT` (либо `CMakeSettings.json` с
  `cmakeToolchain`).
- Visual Studio с clang-cl. Окружение Visual Studio (`INCLUDE`, `LIB`, `PATH`)
  подхватывается автоматически через `VsDevCmd.bat`; если оно уже настроено,
  передайте `-NoVsEnvironment`.
- Свободное место: около 3 ГБ на релизный каталог сборки (зависимости vcpkg
  устанавливаются в него) и около 60 МБ на готовый архив. Первая установка
  портов с нуля требует заметно больше места, поэтому пакет собирается
  локально, а не в GitHub Actions.
- Файлы `.ps1` сохранены в UTF-8 с BOM: Windows PowerShell 5.1 иначе неверно
  читает русские строки сообщений.

## Быстрый старт

Скрипты `run-tests.ps1` и `run-test.ps1` сами выставляют `QT_PLUGIN_PATH` через
`Initialize-RedComplexTestEnvironment`, поэтому Qt-тесты не падают с
`Could not find the Qt platform plugin "windows"`. При ручном запуске `ctest`
переменную нужно задать самостоятельно.

Из корня репозитория:

```powershell
# Собрать релизный пакет (Release-сборка + zip в artifacts)
.\scripts\build-release.ps1

# Пересобрать PNG и ICO значка из SVG
.\scripts\generate-icons.ps1

# Собрать и запустить все тесты
.\scripts\run-tests.ps1

# Только UI-тесты
.\scripts\run-tests.ps1 -Suite ui

# Только тесты Interaction
.\scripts\run-tests.ps1 -Suite interaction

# Параллельный запуск и JUnit-отчёт
.\scripts\run-tests.ps1 -Parallel 8 -JUnit build\test-results.xml

# Один тест целиком
.\scripts\run-test.ps1 TestEngine

# Одна тестовая функция
.\scripts\run-test.ps1 -Name TestEngine -TestFunction testContext_VariablesLazyMode

# Проверка отчёта о падении: запуск diag action=crash-test и валидация дампа
.\scripts\run-crash-test.ps1

# Список наборов и тестов
.\scripts\list-tests.ps1

# Список наборов вместе с функциями Qt Test
.\scripts\list-tests.ps1 -Functions

# Только сборка тестов, без запуска
.\scripts\build-tests.ps1 -Suite database
```

Если PowerShell блокирует выполнение сценариев:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-release.ps1
```

## Сборка релизного пакета

`build-release.ps1` выполняет весь путь выпуска версии:

1. инициализирует окружение Visual Studio и ищет clang-cl;
2. конфигурирует отдельный каталог `build\x64-Clang-Release` (Ninja + vcpkg,
   конфигурация Release);
3. собирает цель `RedComplexLauncher`;
4. вызывает `package-release.ps1`, который готовит каталог развёртывания и zip.

Штатная Debug-сборка `build\x64-Clang-Debug` не переиспользуется: у неё другая
конфигурация, а её кэш CMake нельзя переконфигурировать под Release без потери
Debug-сборки. Повторные запуски релизного скрипта работают с тем же
`build\x64-Clang-Release`, поэтому зависимости vcpkg не переустанавливаются, а
CMake пересобирает только изменившиеся файлы.

```powershell
# Версия берётся из тега текущего коммита (v0.1.0 -> 0.1.0), иначе 0.0.0-local
.\scripts\build-release.ps1

# Явная версия, прогон тестов и сохранённый каталог развёртывания
.\scripts\build-release.ps1 -Version 0.2.0-beta -RunTests -KeepStaging

# Полная пересборка с нуля
.\scripts\build-release.ps1 -Clean -Version 0.2.0

# Только собрать, без упаковки
.\scripts\build-release.ps1 -NoPackage
```

| Параметр | По умолчанию | Назначение |
|----------|--------------|------------|
| `-Version` | тег текущего коммита или `0.0.0-local` | Версия для имени архива; ведущая `v` отбрасывается. |
| `-BuildDirectory` | `build\x64-Clang-Release` | Каталог релизной сборки. |
| `-Triplet` | `x64-windows` | Триплет vcpkg. В `x64-windows` уже есть Release-библиотеки, поэтому Qt не пересобирается; `x64-windows-release` требует установки всех портов заново. |
| `-OutputDirectory` | `artifacts` | Каталог для готового архива. |
| `-VcpkgRoot` | из окружения или `CMakeSettings.json` | Каталог клона vcpkg. |
| `-ClangClPath` | поиск в Visual Studio, PATH и LLVM | Компилятор; без него сборка идёт MSVC. |
| `-Clean` | выключен | Удалить каталог сборки перед конфигурацией. |
| `-Reconfigure` | выключен | Заново выполнить конфигурацию CMake. |
| `-NoPackage` | выключен | Только собрать `RedComplexLauncher`. |
| `-RunTests` | выключен | Собрать и прогнать тесты до упаковки. |
| `-NoVerify` | выключен | Не проверять через `dumpbin`, что все внешние DLL в архиве. |
| `-KeepStaging` | выключен | Оставить каталог развёртывания для проверки. |
| `-NoQtDeploy` | выключен | Не вызывать `windeployqt`. |
| `-Parallel` | все ядра | Число параллельных задач сборки. |
| `-NoVsEnvironment` | выключен | Не инициализировать окружение Visual Studio. |

Скрипт печатает путь к готовому архиву и размер. Как опубликовать архив и что
делать при ошибках — в [docs/releases/README.md](../docs/releases/README.md).

## package-release.ps1

Собирает каталог развёртывания из уже собранного `RedComplexLauncher.exe` и упаковывает
его в zip. Обычно вызывается из `build-release.ps1`; отдельный запуск нужен,
чтобы переупаковать готовую сборку (например, с другим `-Version`).

| Параметр | По умолчанию | Назначение |
|----------|--------------|------------|
| `-Version` | обязателен | Версия для имени архива. |
| `-BuildDirectory` | `build\x64-Clang-Release` | Каталог с `RedComplexLauncher.exe`; если релизного нет — единственный сконфигурированный каталог в `build`. |
| `-OutputDirectory` | `artifacts` | Каталог для архива. |
| `-NoQtDeploy` | выключен | Не вызывать `windeployqt`: Qt копируется из vcpkg вручную. |
| `-VerifyDependencies` | выключен | Проверить через `dumpbin`, что каждая импортируемая DLL есть в пакете или в System32. |
| `-KeepStaging` | выключен | Оставить каталог развёртывания. |

```powershell
# Переупаковать уже собранную релизную сборку
.\scripts\package-release.ps1 -Version 0.0.0-local -KeepStaging
```

## generate-icons.ps1

Пересобирает PNG и ICO значка из `src\Executable\RedComplexLauncher\assets\icons\red-complex.svg`.
Обычная сборка `RedComplexLauncher` растровые файлы не генерирует: они лежат в
репозитории готовыми, а SVG — их источник. Скрипт собирает служебную цель
`IconGenerator` (консольный инструмент на Qt Svg) и рендерит SVG во все размеры.

| Параметр | По умолчанию | Назначение |
|----------|--------------|------------|
| `-Svg` | `src\Executable\RedComplexLauncher\assets\icons\red-complex.svg` | Исходный SVG. |
| `-OutputDirectory` | каталог SVG | Куда писать PNG и ICO. |
| `-BuildDirectory` | `build\x64-Clang-Debug` | Где собрать `IconGenerator`. |
| `-Sizes` | `16,20,24,32,40,48,64,128,256,512,1024` | Размеры PNG; ICO получает кадры до 256 px. |
| `-NoBuild` | выключен | Не собирать `IconGenerator`, использовать готовый. |

```powershell
# Штатный значок: перезаписать PNG и ICO рядом с SVG
.\scripts\generate-icons.ps1

# Свой SVG и отдельный каталог
.\scripts\generate-icons.ps1 -Svg D:\art\icon.svg -OutputDirectory D:\art\out
```

После генерации пересоберите `RedComplexLauncher`, чтобы ICO попал в exe:

```powershell
cmake --build build\x64-Clang-Debug --target RedComplexLauncher
```

## Наборы тестов

| Набор | Состав |
|-------|--------|
| `services` | `TestItemsService`, `TestInventoriesService` |
| `engine` | `TestEngine` |
| `database` | `TestDatabasesService`, `TestLazyNodesDataProviderDb`, `TestDatabaseBackup`, `TestDatabaseQuery` |
| `modules` | `TestDocumentsModule`, `TestFetchApi`, `TestDirectoryExplorer`, `TestBufferCommands`, `TestContextCommands` |
| `system-router` | `TestSystemRouter`, `TestSystemRouterDb` |
| `ui` | `TestUiZones`, `TestDocumentTabs`, `TestReadingLayout`, `TestPropertiesPanel`, `TestClassManager`, `TestHighlighters`, `TestPagedTextEditor` |
| `basewidgets` | `TestLazyTreeView`, `TestLazyTreeWidget`, `TestElidedPathField` |
| `identity` | `TestIdentity` |
| `net` | `TestNet` |
| `replica` | `TestReplica` |
| `collab` | `TestCollab`, `TestCollabNetwork`, `TestCollabBridge`, `TestCollabWhiteboard`, `TestChatRoomSync`, `TestChatClientStore`, `TestChatClient` |
| `users` | `TestUsers` |
| `interaction` | `TestInteraction` |
| `board` | `TestBoard` |
| `diag` | `TestDiag`, `TestDiagnostics` |
| `all` | Объединение всех наборов (по умолчанию) |

## run-tests.ps1

Собирает цели выбранного набора и запускает соответствующие тесты через `ctest`.

| Параметр | По умолчанию | Назначение |
|----------|--------------|------------|
| `-Suite` | `all` | Имя набора из таблицы выше. |
| `-BuildDirectory` | `build\x64-Clang-Debug` | Каталог сборки. Относительный путь считается от корня репозитория. Если штатного каталога нет, скрипт ищет единственный `build\*\CMakeCache.txt`. |
| `-NoBuild` | выключен | Не собирать тесты, запустить уже собранные. |
| `-Parallel` | `1` | Число параллельных процессов `ctest --parallel`. Сборка всегда выполняется с `--parallel`. |
| `-Platform` | не задан | Значение `QT_QPA_PLATFORM`, например `offscreen` для headless-запуска. |
| `-JUnit` | не задан | Путь XML-отчёта `ctest --output-junit`; каталог создаётся автоматически. |
| `-CtestArguments` | пусто | Дополнительные аргументы ctest массивом, например `'--repeat', 'until-fail:3'`. |
| `-NoVsEnvironment` | выключен | Не инициализировать окружение Visual Studio. |

Скрипт вызывает ctest с точным фильтром `-R '^(TestA|TestB)$'` и `--no-tests=error`,
поэтому пропавшее или переименованное имя теста сразу считается ошибкой.

## run-test.ps1

Собирает одну цель и запускает её как обычный исполняемый файл Qt Test из каталога
сборки. Рабочий каталог процесса — каталог сборки.

| Параметр | По умолчанию | Назначение |
|----------|--------------|------------|
| `-Name` | обязателен | Имя цели CMake без `.exe`, например `TestEngine`. Позиционный параметр. |
| `-TestFunction` | не задан | Имя функции Qt Test; передаётся позиционным аргументом. |
| `-ListFunctions` | выключен | Вывести функции теста (`-functions`) и не запускать тесты. |
| `-QtArguments` | пусто | Дополнительные аргументы Qt Test массивом, например `'-v2'`. |
| `-NoBuild` | выключен | Не собирать цель. |
| `-BuildDirectory` | `build\x64-Clang-Debug` | Каталог сборки. |
| `-Platform` | не задан | Значение `QT_QPA_PLATFORM`. |
| `-NoVsEnvironment` | выключен | Не инициализировать окружение Visual Studio. |

## run-crash-test.ps1

Регрессия на весь диагностический пайплайн. Скрипт проверяет три сценария:

| Сценарий | Что запускается | Ожидаемый тип отчёта |
|---|---|---|
| `seh` | `RedComplexLauncher --command "diag action=crash-test"` | `unhandled-exception`, `0xC0000005` |
| `fast-fail` | `TestCrashHelper <dir> fast-fail` | `fast-fail`, `0xC0000602` |
| `stack-overflow` | `TestCrashHelper <dir> stack-overflow` | `stack-overflow`, `0xC00000FD` |

Для каждого проверяются код завершения, JSON-отчёт (тип, код исключения, pid,
`hasDump`), minidump (сигнатура `MDMP`, каталог потоков, `ExceptionStream`,
`ModuleListStream`, имя модуля) и журнал приложения. Отчёты и дампы копируются
в `<build>\crash-test-artifacts\<сценарий>`.

Сценарии `fast-fail` и `stack-overflow` требуют `TestCrashHelper.exe` в каталоге
сборки (собирается вместе с `TestDiag`); без него они пропускаются с
предупреждением — отключить их можно `-NoHelperScenarios`.

Запуск изолирован: временный рабочий каталог с копией `Configurations` и профиль
через `REDCOMPLEX_PROFILE_DIR`, поэтому профиль пользователя не затрагивается.
Эталонная конфигурация копируется в профиль заранее — первый запуск не должен
показывать модальный диалог обновления конфигурации.

| Параметр | По умолчанию | Назначение |
|----------|--------------|------------|
| `-BuildDirectory` | `build\x64-Clang-Debug` | Каталог сборки с `RedComplexLauncher.exe`. |
| `-TimeoutSeconds` | `180` | Сколько ждать завершения процесса. |
| `-Platform` | не задан | `QT_QPA_PLATFORM`, например `offscreen` для headless-агента. |
| `-NoHelperScenarios` | выключен | Только сценарий приложения, без fast-fail и stack-overflow. |
| `-KeepArtifacts` | выключен | Оставить временный рабочий каталог и профиль. |
| `-NoVsEnvironment` | выключен | Не инициализировать окружение Visual Studio. |

```powershell
# Все три сценария
.\scripts\run-crash-test.ps1

# Headless-агент CI: сборка уже готова, Qt работает без экрана
.\scripts\run-crash-test.ps1 -Platform offscreen

# Оставить каталог запуска для разбора
.\scripts\run-crash-test.ps1 -KeepArtifacts
```

Скрипт не собирает приложение: в CI сначала выполните
`cmake --build <build> --target RedComplexLauncher` (обработчик падений собирается вместе
с ним) и `cmake --build <build> --target TestCrashHelper`, затем запускайте
проверку. Код возврата `0` — пайплайн исправен, `1` — отчёт или дамп не
соответствуют ожиданиям (сообщение указывает, какая проверка не прошла).

## enable-wer-dumps.ps1

Включает локальные дампы Windows Error Reporting для `RedComplexLauncher.exe` — вторую
линию после внешнего обработчика. Нужны права администратора: настройка
хранится в `HKLM\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps`.

```powershell
# Полный дамп в %LOCALAPPDATA%\CrashDumps, хранить 10 штук
.\scripts\enable-wer-dumps.ps1

# Только mini-дампы, 5 штук
.\scripts\enable-wer-dumps.ps1 -DumpType 1 -DumpCount 5

# Убрать настройку
.\scripts\enable-wer-dumps.ps1 -Remove
```

WER пишет дамп сам, в том числе при fast-fail и переполнении стека. Приложение
при следующем запуске импортирует найденные дампы в каталог отчётов профиля и
показывает их в `diag status` и диагностическом архиве. Полный дамп занимает
сотни мегабайт — на CI обычно достаточно `-DumpType 1`.

## build-tests.ps1

Собирает тесты выбранного набора и не запускает их. Параметры: `-Suite`,
`-BuildDirectory`, `-Parallel` (передаётся в `cmake --build --parallel`),
`-NoVsEnvironment`.

## list-tests.ps1

Показывает наборы, цели, признак сборки и, с `-Functions`, функции Qt Test.
Параметры: `-Suite`, `-BuildDirectory`, `-Functions`, `-Platform`.
Скрипт ничего не собирает; для отсутствующих тестов выводится «не собран».

## Окружение запуска

- `QT_PLUGIN_PATH` задаётся автоматически, если он ещё не задан: берётся
  `vcpkg_installed\<triplet>\debug\Qt6\plugins` (затем `release` и общий вариант).
- `QT_QPA_PLATFORM` меняется только при явном `-Platform`.
- `PATH` и переменные Visual Studio меняются только на время сборки в текущем процессе.

## Добавление нового теста

1. Добавьте цель и `add_test` в CMake, как у существующих тестов.
2. Добавьте имя цели в подходящий набор в `scripts\_common.ps1`, чтобы новый тест
   попал в `all` и в `run-tests.ps1 -Suite <набор>`.
3. `scripts\run-test.ps1 <ИмяЦели>` работает с новой целью без правки скриптов.

## Коды возврата

Скрипты возвращают код сборки или тестов: `0` — успех, ненулевое значение — ошибка.
`run-tests.ps1` и `build-release.ps1` дополнительно печатают итоговое сообщение,
но не скрывают вывод CMake, ctest и компилятора.

## Ограничения

- CTest пишет `Testing\Temporary\LastTest.log`, поэтому каталог сборки должен быть
  доступен для записи.
- GUI-тесты на headless-агенте запускайте с `-Platform offscreen`.
- Скрипты рассчитаны на Windows и Visual Studio; для Linux используйте `ctest`
  напрямую.
- Релизный пакет собирается только под Windows x64: триплет `x64-windows` и
  `windeployqt` из vcpkg.
