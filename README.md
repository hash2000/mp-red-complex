# mp-red-complex

## Запуск

Тема и yaml-приложение на один запуск (перекрывают профиль пользователя):

```text
RedComplexLauncher.exe --theme dark --application base
RedComplexLauncher.exe -t dark -a singletone
```

Обслуживание рабочей конфигурации:

```text
RedComplexLauncher.exe --system-check-reset   # только файлы из Configurations, без удаления
RedComplexLauncher.exe --system-hard-reset    # архив текущей конфигурации + полное обновление
```

В запущенном приложении те же действия доступны командами
`system action=check-reset` и `system action=hard-reset`. Подробности —
[docs/launch/README.md](docs/launch/README.md).

## Документация

- [docs/README.md](docs/README.md) — контексты, документы, консоль и SystemRouter.

## Релизы

Релизный пакет собирается локально: сборка Qt через vcpkg требует больше диска,
чем даёт стандартный раннер GitHub Actions, поэтому CI-workflow в проекте нет.
Один скрипт выполняет весь путь — Release-сборка под Windows x64 и zip-архив:

```powershell
# Версия из тега текущего коммита, иначе 0.0.0-local
.\scripts\build-release.ps1

# Явная версия, прогон тестов и сохранённый каталог развёртывания
.\scripts\build-release.ps1 -Version 0.1.0 -RunTests -KeepStaging
```

Готовый архив появляется в `artifacts\RedComplex-<версия>-win64.zip` и
прикладывается к GitHub Release вручную. Как выпустить версию, что лежит в
архиве и что делать при ошибках — в [docs/releases/README.md](docs/releases/README.md).

## Тесты

Скрипты запуска тестов описаны в [scripts/README.md](scripts/README.md):

```powershell
# Все тесты: сборка и ctest
.\scripts\run-tests.ps1

# Один набор или один тест
.\scripts\run-tests.ps1 -Suite ui
.\scripts\run-test.ps1 TestEngine
```
