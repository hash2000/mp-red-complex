# Профили пользователей

Профиль — это каталог с настройками текущего пользователя в рабочей копии
конфигурации:

```text
<path.profile>/profiles/<имя>/
  appearance.yaml        оформление и описываемое приложение
  options.yaml           значения системных параметров (глобальный контекст)
```

`path.profile` — каталог, который приложение читает при запуске
(`%LOCALAPPDATA%\Hash2000\red-complex` в переносимой сборке). Каталог
`profiles` создаётся автоматически; в эталонной конфигурации
(`src/Configurations`) его нет, поэтому `RedComplex.cmd --system-check-reset` не
перезаписывает пользовательские настройки.

## Профиль default

Пока пользователь не вошёл в систему, работает профиль `default`:

- при первом запуске `Resources::load()` создаёт `profiles/default`;
- `BootstrapManager::reload()` читает `bootstrap.yaml` и передаёт его блок
  `appearance` как значения по умолчанию;
- если `profiles/default/appearance.yaml` ещё нет (или он пуст), файл
  создаётся из этих значений;
- при следующих запусках действует уже `appearance.yaml` профиля, а
  `bootstrap.yaml` остаётся только шаблоном для новых профилей.

Поэтому оформление можно менять в `profiles/default/appearance.yaml` вручную,
не трогая описание приложения. Чтобы вернуть значения из `bootstrap.yaml`,
достаточно удалить файл настроек профиля.

```yaml
theme: dark
application:
  name: base
  viewport:
    xtype: BaseViewport
```

Неизвестные и отсутствующие ключи не ломают запуск: недостающие значения
берутся из `bootstrap.yaml`. Синтаксическая ошибка YAML или неверный тип
`theme`/`application` считаются ошибкой конфигурации профиля.

## Системные параметры (`options.yaml`)

Значения системных параметров (`documents.text.*`, `documents.tabs.order`,
`explorer.delete.mode` и т. п.) хранятся отдельно от оформления — в
`profiles/<имя>/options.yaml`:

```yaml
documents.text.wordwrap: true
documents.text.reading: false
documents.text.folding: true
documents.text.folding.nested: true
documents.text.folding.embedded: true
documents.text.block.highlight: true
```

- при запуске `CommandController::initSystemContexts()` сначала применяет
  значения по умолчанию из `SystemOptionsRegistry`, затем накладывает
  `options.yaml` текущего профиля (`default`) через `SystemOptionsStore::load`;
- при смене профиля пользователя (`Resources::loadProfile` / `selectProfile`,
  в том числе вход и выход через `UsersService`) срабатывает callback
  `Resources::setProfileChangedCallback`, и контроллер вызывает
  `CommandController::reloadSystemOptions()`: параметры сначала возвращаются к
  значениям по умолчанию (чужие значения прежнего профиля не переносятся), затем
  накладывается `options.yaml` **нового текущего профиля**. Во время такой
  загрузки автосохранение отключено (файл профиля не перезаписывается чтением),
  но сигнал `variableChanged` рассылается, поэтому слушатели вроде
  `CollabNetworkService` сразу применяют сохранённые настройки (например,
  `collab.stunServers` через `setStunServers`). Исключение — сессионное
  `collab.enabled`: включение сети из файла при смене профиля не вызывается;
- любое изменение параметра из документа системных настроек или консоли
  (`variable action=set`) сразу записывается в `options.yaml` **текущего** профиля
  (`SystemOptionsStore::save` берёт путь `path.profiles.current` на момент записи);
- отсутствующий файл — не ошибка: остаются значения по умолчанию. Неизвестные
  ключи и значения неверного типа пропускаются с предупреждением;
- текстовые документы читают эти глобальные значения как значения по умолчанию
  при создании; собственные переключатели документа их не меняют.

## Профиль пользователя

После входа профиль переключается на имя `user hash` (см.
[docs/identity/README.md](../identity/README.md)):

```text
<path.profile>/
  data/accounts.db                 общий локальный реестр: имя → user hash
  data/system_router.db            общий маршрутизатор по умолчанию (открытый)
  data/stickers.db                 общий каталог стикеров (открытый)
  databases.yaml                   общий реестр общих дополнительных баз
  users/<user hash>/
    auth.enc                       seed-фраза под паролем
    identity.json                  публичная карточка (ключи, имя, подпись)
    data/                          приватные базы пользователя (SQLCipher)
    databases.yaml                 реестр личных баз пользователя
  profiles/<user hash>/
    appearance.yaml                оформление
    options.yaml                   системные параметры
```

- `accounts.db` не шифруется: он нужен до ввода пароля, чтобы найти `user hash`
  по имени. В нём нет seed и ключей.
- `system_router.db` и `stickers.db` тоже не шифруются и всегда берутся из
  общего `data/` (явные пути `path.databases.<имя>.file`), поэтому остаются
  общими до и после входа. Дополнительные базы типа `system_router` могут быть
  общими (в общем `data/` и общем реестре) или личными (зашифрованными в
  `users/<hash>/data` с `encrypted: true` в личном `databases.yaml`).
- Ключ SQLCipher выводится из seed-фразы, поэтому базы в `users/<hash>/data`
  открываются только под этим пользователем.
- Выход возвращает профиль `default` и общий каталог `data/` (личные базы при
  этом недоступны).

### Интерфейс

Документы модуля `UsersModule`: `user-login` (вход и переход к регистрации),
`user-register` (форма, затем показ seed-фразы с обязательным подтверждением) и
`user-profile` (имя, `userHash`, `peerId`, публичные ключи и карточка). Профиль
без входа показывает «Гость» и кнопку «Войти». При смене пользователя каталог
активной темы сохраняется, поэтому глифы документов и оформление не пропадают;
пароль и seed не покидают машину. `UserWidget` и `UsersService` доступны через
команды `users` и `documents`.

## Параметры запуска

Тема и yaml-приложение из командной строки имеют приоритет над профилем:

```text
RedComplexLauncher.exe --theme light --application singletone
RedComplexLauncher.exe -t light -a singletone
```

Параметры применяются после чтения `appearance.yaml` и в него не записываются:
следующий запуск без параметров снова использует настройки профиля. Подробнее —
[Параметры запуска](../launch/README.md).

Рабочую копию конфигурации можно обновить, не удаляя пользовательские данные:

```text
RedComplexLauncher.exe --system-check-reset   # только файлы из Configurations, без удаления
RedComplexLauncher.exe --system-hard-reset    # архив текущей конфигурации + полное обновление
```

Те же действия доступны командой `system action=check-reset` и
`system action=hard-reset` в консоли приложения.

### Отдельный профиль для тестов

Переменная окружения `REDCOMPLEX_PROFILE_DIR` заменяет `path.profile`
(`%LOCALAPPDATA%\Hash2000\red-complex`) указанным каталогом. Так проверки
запускаются в изолированном профиле и не трогают настройки, журнал и отчёты
пользователя:

```powershell
$env:REDCOMPLEX_PROFILE_DIR = 'C:\temp\redcomplex-profile'
.\build\x64-Clang-Debug\RedComplexLauncher.exe
```

Каталог должен содержать рабочую копию конфигурации (`bootstrap.yaml`,
`applications`, `assets`, `database_types`): скопируйте туда содержимое
`src\Configurations`. Этим пользуется `scripts\run-crash-test.ps1`.

## Доступ к базам данных

Профилю неавторизованного пользователя доступны только открытые
(незашифрованные) хранилища:

- `Resources::allowsEncryptedStores()` возвращает `false`, пока выбран
  профиль `default`;
- `DatabasesService::connection()` и `verifyDatabaseFile()` отказывают в
  зашифрованной базе, даже если ключ шифрования уже установлен;
- `DatabaseBackupService` не показывает зашифрованные хранилища в списке и не
  выполняет с ними операции.

После входа в систему `Resources::loadProfile(userHash)` выбирает
`profiles/<user hash>` и разрешает зашифрованные хранилища; выход возвращает
профиль `default`. Применение оформления профиля на лету и экран настроек —
следующий шаг; сейчас настройки профиля читаются при старте приложения.

## Файлы

- `src/Libs/Engine/profiles/profile.*` — чтение, инициализация и сохранение
  `appearance.yaml`;
- `src/Libs/Resources/profiles/profile_name.*` — имя `default` и проверка
  допустимых имён профилей;
- `src/Libs/Resources/resources.*` — `path.profiles`, `path.profiles.current`,
  `currentProfileName()`, `selectProfile()`, `loadProfile()`,
  `setProfileChangedCallback()`, `allowsEncryptedStores()`;
- `src/Libs/Engine/scripting/bootstrap/bootstrap_manager.*` — применение
  профиля при запуске;
- `src/Libs/Engine/scripting/system_options/system_options_store.*` — чтение и
  запись `options.yaml` профиля;
- `src/Libs/Engine/launch/launch_options.*` и
  `src/Libs/Engine/configuration/configuration_updater.*` — параметры запуска
  и обновление рабочей копии.

## Тесты

- `tests/engine/test_profile.cpp` — инициализация пустого профиля, перекрытие
  значений по умолчанию, ошибки настроек, выбор каталога и права профиля;
- `src/Content/DatabaseModule/tests/test_databases_service.cpp` — запрет
  зашифрованной базы в профиле `default`;
- `src/Content/DatabaseModule/tests/test_database_backup.cpp` — скрытие
  зашифрованного хранилища в списке резервного копирования.
