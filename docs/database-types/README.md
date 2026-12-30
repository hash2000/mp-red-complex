# Типы баз данных и реестр баз

`DatabasesService` разделяет два понятия:

- **тип базы** — строгое описание того, что и как хранится: SQL-миграции
  (схема), шифрование SQLCipher и настройки WAL;
- **база (алиас)** — имя, тип и путь к файлу. Баз одного типа может быть
  несколько, каждая открывается отдельным соединением.

## Конфигурация

`bootstrap.yaml` перечисляет только типы:

```yaml
database-types:
  items:
    - accounts
    - collab
    - collab_chat
    - collab_media
    - stickers
    - fetch_api
    - text_chunks
    - text_editor
    - system_router
```

Тип `collab_media` — незашифрованное (`encrypted: false`) медиа-хранилище
личного каталога данных текущего профиля (`path.databases`, при входе в
пользователя переходит вместе с `path.databases`) для картинок и видео,
пересылаемых между пользователями в чате, и их кеша: таблица `media_items` с ключом
`sha256` (`hash`), `mime`, размерами и BLOB-данными. Содержимое может быть личным,
поэтому это профильный медиа-кеш; стикер-паки от него не зависят. Сервис работы
с ним — `CollabMediaStore` в `CollabModule` (квоты и LRU по глобальным параметрам
`chat.media.*`, `chat.attachment.maxBytes`).
Тип `stickers` — самодостаточная база стикер-паков (`packs` и `stickers`): картинки,
gif и короткие видео лежат прямо в BLOB-колонке `stickers.data` вместе с `mime` и
`duration_ms`, а `media_hash` — кеш sha256 содержимого, а не ссылка на другую базу.
Паки никак не зависят от `collab_media`, хранятся незашифрованно как свободно
переносимый контент и доступны до входа в профиль. База `stickers` по умолчанию —
всегда общий файл `<path.profile>/data/stickers.db`, одинаковый для всех
пользователей. Миграция `20261226120000` добавляет BLOB и метаданные в `stickers`;
строки старого формата с пустым `data` один раз заполняются из прежнего
`CollabMediaStore`, если он передан сервису паков. Подробнее — [сеть](../networking/README.md).

Тип `text_chunks` хранит языки и правила поиска частей текста, а также режим
сворачивания (`fold_mode`) и признак участия правила в нём (`fold`). Тип `text_editor` — кеш
открытых текстовых редакторов: выгруженные страницы, история undo, сессии
для автовосстановления и список ранее открытых файлов для меню «Открыть
заново». Одна база `text_editor` обслуживает все файлы.

Тип `collab` — профильные данные CollabModule: описание сервисов узла
(`collab_services`, `collab_service_documents`), заместители, политика
доступа, известные пиры, локальные псевдонимы, роли и аудит, выданные
приглашения (`collab_invites` — включая сохранённый `token` из миграции
`20261229120000` — и таблица погашений `collab_invite_uses`), заместители и
выборы (миграция `20261229160000`: колонки `authority_leader`/`authority_endpoint`
в `collab_services`, журнал голосов `collab_authority_votes` и чекпоинты
`collab_standby_snapshots`, а `collab_deputies` хранит реальные `mode`/`priority`/`accepted`).
Колонки `collab_network` созданы первой миграцией, но в коде не читаются и не
пишутся — настройки сети живут в `options.yaml` (`collab.*`). Одна база `collab`
обслуживает весь узел; сетевые подключения и включение режима хранятся в
системных параметрах `collab.*`. Отдельный headless-сервер `CollabRoom.exe`
хранит свои комнаты в собственной SQLCipher базе `<data-dir>/room.db` со схемой
`room_schema_version` (не описывается в `bootstrap.yaml` и не смешивается с
пользовательской `collab.db` — см. `docs/collab-servers/README.md` раздел 13).

Описание типа — `Configurations/database_types/<тип>.yaml`:

```yaml
name: system_router
description: Маршруты и параметры системного маршрутизатора
encrypted: false
wal: {checkInterval: 60000, maxSizeMb: 20}
migrations:
  - version: 20261128090000
    description: Initialize database
    up: database_types/migrations/system_router/20261128090000-up-Initialize-database.sql
    down: database_types/migrations/system_router/20261128090000-down.sql
```

Дополнительные параметры хранения можно задать в описании типа; они
становятся переменными контекста `.database.types.<тип>` с тем же именем.
Например, тип кеша редакторов выбирает, где хранить буферы:

```yaml
# database_types/text_editor.yaml
buffer:
  storage: database   # или temp
```

Значение доступно как `database.types.text_editor.buffer.storage`;
`database` — база (по умолчанию), `temp` — временный файл.

Путь к файлу в тип не входит. Старые профили с каталогом `stores/` и блоком
`stores.items` читаются как запасной вариант.

Схему хранилища задаёт первая миграция (`Initialize database`); данные —
сиды — добавляются отдельными миграциями. Так сделано у `text_chunks`
(базовая схема + популярные языки) и у `fetch_api` (дерево запросов + таблица
`headers` с известными HTTP-заголовками, миграция `Add known headers`).

```yaml
migrations:
  - version: 20261128090000
    description: Initialize database
    up: database_types/migrations/fetch_api/20261128090000-up-Initialize-database.sql
    down: database_types/migrations/fetch_api/20261128090000-down.sql
  - version: 20261202190000
    description: Add known headers
    up: database_types/migrations/fetch_api/20261202190000-up-Add-known-headers.sql
    down: database_types/migrations/fetch_api/20261202190000-down.sql
```

Если профиль остался от предыдущей версии приложения и в нём нет ни имени
нового типа, ни файла `database_types/<тип>.yaml`, тип берётся из эталонной
конфигурации (`path.configurations`) вместе с его миграциями. Так новые типы
появляются после обновления приложения без ручного копирования профиля.
Если описание типа в профиле есть, но в нём нет миграций, добавленных в
эталоне, эти миграции подключаются к типу автоматически. Признак `encrypted`
(свойство схемы типа) синхронизируется из эталонного описания типа. Тип, описание
которого в профиле есть, но убран из `items`, остаётся отключённым.

## Базы

Для каждого объявленного типа автоматически существует **база по умолчанию**:
имя совпадает с типом. Обычно её файл — `data/<имя>.db` текущего каталога
данных (`path.databases`: общий `data/` до входа, `users/<hash>/data/` после
входа), если для базы не задан явный путь `path.databases.<имя>.file`.
Такие явные пути задаются в `Resources` и не переопределяются при входе для
общих баз:

- `accounts.db` — `<path.profile>/data/accounts.db`, не шифруется;
- `stickers.db` — `<path.profile>/data/stickers.db`, не шифруется, общая для
  всех пользователей;
- `system_router.db` — `<path.profile>/data/system_router.db`, не шифруется и
  служит базой по умолчанию типа `system_router` у всех пользователей.

Дополнительные базы делятся на **общие** и **личные**:

- общие (`shared = true`) лежат в общем каталоге `<path.profile>/data` (путь
  разрешается от `path.databases.shared`), всегда незашифрованные и записаны в
  общий реестр `<path.profile>/databases.yaml`; их видят все профили;
- личные (`shared = false`) записаны в личный реестр
  `path.databases.registry` (`<users>/<hash>/databases.yaml` вошедшего
  пользователя; если он не задан — в общий файл), относительные пути считаются
  от личного каталога `data` (`path.databases`).

Формат записи реестра:

```yaml
databases:
  - name: router_2
    type: system_router
    path: router_2.db
    encrypted: true
```

`encrypted` в записи реестра необязателен: без него берётся `encrypted` типа.
Он позволяет при незашифрованном типе `system_router` иметь зашифрованные
личные базы того же типа. В общем реестре `encrypted` принудительно `false`.
Поле `DatabaseInfo::encrypted` хранит итоговый признак шифрования базы, и
`connection()`, `verifyDatabaseFile()` и `DatabaseBackupService` используют
именно его.

Правила пути в реестре:

- пустой `path` — `data/<имя>.db` каталога данных своей области (или явный путь
  `path.databases.<имя>.file`);
- относительный — от каталога `data` своей области (выход за его пределы
  запрещён);
- абсолютный — как указан (для API; документ `system-router-databases`
  произвольный путь не принимает).

Системные алиасы (базы, описанные системной конфигурацией, а не созданные
пользователем) пока не используются: в `BootstrapConfig` для них есть
структура `Config::databases`, но эталонная конфигурация их не объявляет.

## API

```cpp
auto* service = ...; // DatabasesService

// Соединение по имени (алиасу) и по типу + пути.
SQLiteConnection* byName = service->connection("system_router");
SQLiteConnection* byPath = service->connection("system_router", "router_2.db");

// Список баз, типов и операции реестра.
const auto all = service->databases();
const auto routers = service->databases("system_router");
service->createDatabase("router_3", "system_router", {});
service->copyDatabase("system_router", "router_4", {});
service->removeDatabase("router_3", /*removeFile*/ true);
```

`createDatabase()` и `copyDatabase()` сразу открывают базу, применяют миграции
типа и только после успеха сохраняют запись в реестре. У обоих методов после
`error` есть необязательные параметры `std::optional<bool> encrypted` и
`bool shared = false`: личная база может задать шифрование отдельно от типа.
Копирование между базами с одинаковым шифрованием копирует файл, а при разном
использует `sqlcipher_export` на открытом соединении исходной базы.
`removeDatabase()` не разрешает удалять базу по умолчанию.

## SystemRouter

Дерево системного маршрутизатора показывает комбо баз типа `system_router`.
Кнопка «Управление базами маршрутизации» открывает документ-синглтон
`system-router-databases` со списком баз и глиф-кнопками создания, копирования,
удаления и обновления. В диалоге задаётся только имя и область хранения (общая
или личная — выбор личной доступен после входа пользователя); произвольный путь
не задаётся. Подробнее — [SystemRouter](../system-router/README.md).

## См. также

- [Описание типов в конфигурации](../../src/Configurations/database_types/README.md)
- [Резервное копирование](../database-backup/README.md)
- [Контексты](../contexts/README.md)
