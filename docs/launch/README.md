# Параметры запуска

`RedComplexLauncher.exe` понимает параметры командной строки для выбора темы, yaml-приложения
и обслуживания рабочей конфигурации. Длинные имена начинаются с `--`, короткие —
с `-`; значение можно передать через пробел или знаком `=`:

```text
RedComplexLauncher.exe --theme dark
RedComplexLauncher.exe --theme=dark
RedComplexLauncher.exe -t dark
```

## Параметры

| Длинный | Короткий | Упрощённый | Значение | Назначение |
|---|---|---|---|---|
| `--theme` | `-t` | — | имя темы | тема из `assets/themes/<имя>` |
| `--application` | `-a` | — | имя приложения | `applications/<имя>/main.yaml` |
| `--command` | `-c` | — | текст команды | выполнить команду консоли после построения оболочки |
| `--system-hard-reset` | `-H` | `--hard-reset` | — | полное обновление конфигурации с архивом и удалением лишнего |
| `--system-check-reset` | `-C` | `--check-reset` | — | обновление без удаления: только файлы из `Configurations` |
| `--help` | `-h` | — | — | справка по параметрам |

Имена темы и приложения — это имена каталогов: строчная латиница, цифры,
подчёркивание и дефис. Имя приводится к нижнему регистру.

Примеры:

```text
RedComplexLauncher.exe --theme dark --application base
RedComplexLauncher.exe -t dark -a singletone

RedComplexLauncher.exe --system-check-reset
RedComplexLauncher.exe --system-hard-reset
```

Прежний аргумент `RedComplex.cmd /update-config` сохранён как синоним
`--system-check-reset`.

## Команда после запуска

`--command` выполняет команду консоли после того, как построена оболочка:
зарегистрированы команды, службы и журнал. Приложение остаётся запущенным —
параметр нужен для автоматизации и проверок в CI.

```text
RedComplexLauncher.exe --command "diag action=status"
RedComplexLauncher.exe --command="diag action=bundle, path=D:/tmp/diag.zip"
RedComplexLauncher.exe -c "diag action=crash-test"
```

`diag action=crash-test` намеренно роняет процесс: код завершения — `0xC0000005`,
а в `<профиль>/crashes/` появляется отчёт и minidump. Полная проверка пайплайна
оформлена скриптом `scripts\run-crash-test.ps1`: он запускает приложение в
изолированном профиле (`REDCOMPLEX_PROFILE_DIR`) и проверяет отчёт, дамп и журнал.

## Приоритет темы и приложения

Значения читаются в таком порядке:

1. `bootstrap.yaml` — значения по умолчанию для нового профиля;
2. `profiles/<имя>/appearance.yaml` — настройки пользователя;
3. параметры командной строки — **наивысший приоритет**.

Параметры `--theme` и `--application` перекрывают профиль только на время
запуска: в `appearance.yaml` они не записываются, поэтому следующий обычный
запуск снова использует настройки пользователя.

При перекрытии `--application` вьюпорт берётся из `main.yaml` выбранного
приложения, а не из профиля: у профиля мог быть вьюпорт другого yaml-приложения.

Если явно указанной темы или приложения нет, приложение сообщает об ошибке и не
запускается. Молчаливого отката к профилю нет — иначе было бы непонятно, какой
именно параметр не сработал.

## Сброс конфигурации

Обе операции работают с двумя каталогами:

- **эталон** — `Configurations` рядом с `RedComplexLauncher.exe` (при запуске из дерева
  исходников — `src/Configurations`);
- **рабочая копия** — `path.profile`, то есть
  `%LOCALAPPDATA%\Hash2000\red-complex` в переносимой сборке.

Приложение только копирует файлы и не обращается к базам данных, поэтому
сброс можно выполнять и при закрытом, и при открытом приложении. Оба параметра
относятся к обслуживанию: главное окно не создаётся, результат показывается
диалогом и пишется в лог, код возврата — `0` при успехе и `1` при ошибке.

Пользовательские данные не затрагиваются ни одной из операций:

```text
data/            файлы баз данных
users/           данные пользователей
profiles/        профили и appearance.yaml
backups/         копии баз и архивы конфигурации
tools/           загруженные инструменты
databases.yaml   реестр дополнительных баз
```

### Check reset

```text
RedComplexLauncher.exe --system-check-reset
RedComplexLauncher.exe -C
RedComplexLauncher.exe --check-reset
```

Копирует в рабочую копию **только те файлы, которые есть в эталоне**:

- создаёт недостающие каталоги;
- перезаписывает совпадающие файлы;
- ничего не удаляет — лишние файлы рабочей копии остаются на месте;
- архив не создаёт.

Это обычное обновление описаний приложений, темы и миграций из новой сборки.
Если типы записи конфликтуют (в эталоне каталог, в рабочей копии файл с тем же
именем), операция завершается ошибкой, а не удаляет конфликтующую запись.

### Hard reset

```text
RedComplexLauncher.exe --system-hard-reset
RedComplexLauncher.exe -H
RedComplexLauncher.exe --hard-reset
```

Полное обновление:

1. текущая конфигурация архивируется в
   `backups/configuration/<ГГГГММДД-ЧЧММСС>[-N]/` — без пользовательских
   каталогов, только `bootstrap.yaml`, `applications`, `assets`,
   `database_types`, `dataflow` и прочие файлы конфигурации;
2. все файлы эталона копируются в рабочую копию;
3. всё, чего нет в эталоне, удаляется — и в корне, и внутри общих каталогов.

Версии не сравниваются: hard reset не проверяет `version` в `bootstrap.yaml` и
не пытается сохранить «более новую» рабочую копию. Архив создаётся первым, и
если его не удалось записать, удаление не начинается.

Архивы не удаляются автоматически; старые можно убрать вручную.

## Команды внутри приложения

Те же операции доступны из консоли запущенного приложения:

```text
system action=check-reset
system action=hard-reset
```

`action=check` и `action=hard` — короткие синонимы. Команда использует те же
правила и те же каталоги, но не завершает приложение. Изменения вступают в силу
после перезапуска; команда выводит предупреждение об этом и путь к архиву.

## Исходники

- `src/Libs/Engine/launch/launch_options.*` — разбор аргументов и справка;
- `src/Libs/Engine/configuration/configuration_updater.*` — архивирование,
  check reset и hard reset;
- `src/Libs/Engine/commands/system_command.*` — команда `system`;
- `src/Libs/DocumentsUI/application.cpp` — порядок запуска: аргументы → ресурсы →
  сброс конфигурации или bootstrap;
- `src/Libs/Engine/scripting/bootstrap/bootstrap_manager.*` — перекрытие темы и
  приложения после чтения профиля;
- `src/Libs/DocumentsUI/scripting/application/class_manager.cpp` — вьюпорт из
  `main.yaml`, когда `--application` перекрыл профиль.

## Тесты

- `tests/engine/test_launch_options.cpp` — длинные, короткие и упрощённые имена,
  `=`, `/update-config`, `--command`, ошибки и справка;
- `tests/engine/test_configuration_updater.cpp` — check reset без удаления,
  hard reset с архивом и удалением лишнего, сохранение пользовательских данных,
  запрет совпадающих и вложенных каталогов;
- `tests/engine/test_profile.cpp` — приоритет параметров над профилем и
  отсутствие записи в `appearance.yaml`;
- `tests/ui/test_class_manager.cpp` — вьюпорт из описания приложения при пустом
  `application.viewport`.
