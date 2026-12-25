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
профиля (работает и в открытом профиле `default`, без ключа шифрования) для вложений чата и картинок стикеров: таблица
`media_items` с ключом `sha256` (`hash`), `mime`, размерами и BLOB-данными.
Сервис работы с ним — `CollabMediaStore` в `CollabModule` (квоты и LRU по
глобальным параметрам `chat.media.*`, `chat.attachment.maxBytes`).
Тип `stickers` — каталог стикер-паков (`packs` и `stickers` с `media_hash` в
`collab_media`); паки хранятся незашифрованно как разделяемый контент и
доступны до входа в профиль. Подробнее — [сеть](../networking/README.md).

Тип `text_chunks` хранит языки и правила поиска частей текста, а также режим
сворачивания (`fold_mode`) и признак участия правила в нём (`fold`). Тип `text_editor` — кеш
открытых текстовых редакторов: выгруженные страницы, история undo, сессии
для автовосстановления и список ранее открытых файлов для меню «Открыть
заново». Одна база `text_editor` обслуживает все файлы.

Тип `collab` — профильные данные CollabModule: описание сервисов узла
(`collab_services`, `collab_service_documents`), заместители, политика
доступа, известные пиры и локальные псевдонимы. Одна база `collab`
обслуживает весь узел; сетевые подключения и включение режима хранятся в
системных параметрах `collab.*`.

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
имя совпадает с типом, файл — `data/<имя>.db` профиля. Для `system_router` это
база `system_router` и файл `data/system_router.db`.

Дополнительные базы хранятся в `<path.profile>/databases.yaml`:

```yaml
databases:
  - name: router_2
    type: system_router
    path: router_2.db
```

Правила пути:

- пустой `path` — `data/<имя>.db`;
- относительный — от каталога `data` профиля (выход за его пределы запрещён);
- абсолютный — как указан.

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
типа и только после успеха сохраняют запись в реестре. `removeDatabase()` не
разрешает удалять базу по умолчанию.

## SystemRouter

Дерево системного маршрутизатора показывает комбо баз типа `system_router`.
Кнопка «Управление базами маршрутизации» открывает документ-синглтон
`system-router-databases` со списком баз и действиями «Создать», «Копировать»,
«Удалить». Подробнее — [SystemRouter](../system-router/README.md).

## См. также

- [Описание типов в конфигурации](../../src/Configurations/database_types/README.md)
- [Резервное копирование](../database-backup/README.md)
- [Контексты](../contexts/README.md)
