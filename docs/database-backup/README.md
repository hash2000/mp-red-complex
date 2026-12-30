# Резервное копирование баз данных

Документ модуля `DatabaseModule` создаёт копии файлов баз, зарегистрированных в
`DatabasesService`, и восстанавливает базу из копии. Реестр баз — тот же, что
использует приложение: типы описаны в `database_types/<тип>.yaml`, базы по
умолчанию создаются для каждого типа, а дополнительные базы хранятся в общем
`<path.profile>/databases.yaml` и личном реестре `path.databases.registry`.

Основные классы:

- `DatabaseBackupService` — `src/Content/DatabaseModule/services/database_backup_service.h`;
- `DatabaseBackupWidget` — `src/Content/DatabaseModule/widgets/database_backup_widget.h`;
- `DatabaseBackupDocument` — `src/Content/DatabaseModule/documents/database_backup_document.h`;
- `DatabaseStoreInfo`, `DatabaseBackupInfo` — `src/Content/DatabaseModule/models/database_backup.h`.

## 1. Реестр баз

Сервис перечисляет все **зарегистрированные** базы из
`DatabasesService::databases()`:

```text
system_router   type=system_router   path=<общий data>/system_router.db
router_2        type=system_router   path=<каталог data своей области>/router_2.db
game            type=game            path=<каталог data пользователя>/game.db, encrypted=true
...
```

Для каждой базы `DatabaseBackupService::stores()` собирает:

| Поле | Источник |
|---|---|
| `alias` | имя базы (`DatabaseInfo::name`) |
| `type` | тип базы (`DatabaseInfo::type`) |
| `path` | `DatabaseInfo::resolvedPath` (пусто в реестре — `data/<имя>.db`) |
| `encrypted` | итоговый признак шифрования базы (`DatabaseInfo::encrypted`) |
| `walCheckInterval`, `walMaxSizeMb` | описание типа (`DatabaseTypeInfo`) |
| `fileExists`, `fileSize` | файловая система |
| `backupCount`, `lastBackupAt` | каталог копий |

Базы, которой нет в реестре, для сервиса не существует — даже если файл базы
лежит в профиле.

## 2. Где лежат копии

```text
<path.profile>/backups/<alias>/<yyyyMMdd-HHmmss-zzz>.db
```

Имя сортируется по времени; при совпадении миллисекунд добавляется суффикс
`-1`, `-2` и т. д. Каталог копий конкретной базы возвращает
`backupDirectory(alias)`, список — `backups(alias)` (новые сверху).

Копия — **файл базы как есть**. Для базы с `encrypted: true` это
зашифрованный файл SQLCipher: копия не содержит открытого текста, а
восстановление не требует отдельного экспорта. Поэтому сервис не использует
`VACUUM INTO`/`sqlcipher_export` и не зависит от ключа при копировании файла.

## 3. Создание копии

`createBackup(alias)`:

1. открывает соединение через `DatabasesService::connection(alias)` — это
   гарантирует, что файл существует и миграции применены;
2. выполняет `PRAGMA wal_checkpoint(TRUNCATE)`. После этого WAL пуст, а
   основной файл содержит последний коммит: копия файла состоятельна;
3. копирует файл в каталог копий и сверяет размер;
4. отправляет `backupCreated(alias, path)` и `backupsChanged(alias)`.

Если база зашифрована, а ключ не установлен (`DatabasesService::setEncryptionKey`),
соединение не откроется и сервис вернёт ошибку — копию зашифрованной базы без
ключа сделать нельзя. Если файла базы ещё нет, открытие создаст его с
применёнными миграциями: копия будет содержать схему без пользовательских
данных.

## 4. Восстановление

`restoreBackup(alias, backupPath)`:

1. проверяет копию `DatabasesService::verifyDatabaseFile`: файл открывается с
   учётом шифрования базы и проходит `PRAGMA integrity_check`. Проверка
   идёт на отдельном соединении, рабочая база не затрагивается;
2. закрывает соединение с базой (`DatabasesService::closeDatabase`) — WAL
   сворачивается;
3. сохраняет текущий файл страховочной копией
   `<yyyyMMdd-HHmmss-zzz>-before-restore.db` в тот же каталог; если копию
   сохранить не удалось, восстановление не начинается;
4. удаляет `-wal`, `-shm`, `-journal` старой базы и заменяет файл копией;
5. открывает базу заново — применяются миграции, если копия старее схемы;
6. отправляет `backupRestored(alias, path)` и `backupsChanged(alias)`.

Если восстановленная база не открывается (например, копия сделана с другим
ключом), сервис возвращает страховочную копию на место и сообщает об ошибке —
база остаётся в прежнем состоянии.

Удаление (`removeBackup`) разрешено только для файлов внутри каталога копий
этой базы: чужие файлы сервис не трогает.

## 5. Документ и виджет

Тип документа: `Content.Database.DatabaseBackup`, xtype
`database-backup`, синглтон.

```text
documents action=create, target=database-backup
```

Документ открыт в боковой панели приложения `base`
(`applications/base/main.yaml`). Сверху — базы (имя, количество копий,
🔒 для зашифрованных), ниже — путь к файлу, настройки WAL, таблица копий и
действия:

| Действие | Что делает |
|---|---|
| «Создать копию» | `createBackup` для выбранной базы |
| «Восстановить» | подтверждение и `restoreBackup` для выбранной копии |
| «Удалить» | подтверждение и `removeBackup` |
| «Каталог» | открывает каталог копий базы |
| «Обновить» | перечитывает реестр баз и каталог копий |

Выбранную базу документ хранит в переменной контекста `store`; по ней он
восстанавливает выбор после повторного открытия (метаданные типа описывают
переменную для диалога создания документа). Сведения о базе показываются
в панели «Свойства» (группа «Свойства документа»).

Ошибки виджет показывает в строке статуса, а документ дублирует их в консоль
через `CommandController::printError`. Диалоги используются только для
подтверждения восстановления и удаления.

## 6. Регистрация

- Сервис: `ServicesFactory::registerServices` (`src/Executable/RedComplexLauncher/services.cpp`)
  — `registerFactory<DatabaseBackupService>`, зависимости `Resources`,
  глобальный контекст и `DatabasesService`.
- Тип документа: `WidgetsBuilder` (`src/Executable/RedComplexLauncher/widgets_builder.cpp`),
  метаданные — `registerDocumentMetadata`.
- Оформление вкладки: `assets/themes/dark/documents.yaml`; стили —
  `assets/themes/dark/stylesheets/database-backup.qss`
  (подключён в `stylesheets/index.yaml`).

## 7. Тесты

`TestDatabaseBackup` (`src/Content/DatabaseModule/tests/test_database_backup.cpp`)
проверяет:

- список баз из реестра и путь по умолчанию;
- создание копии, содержимое копии и счётчик копий в реестре;
- восстановление, замену данных и появление страховочной копии;
- сохранение шифрования (копия не начинается с заголовка SQLite) и отказ
  восстановления без ключа;
- отказ восстановления из повреждённого файла без изменения рабочей базы;
- удаление только внутри каталога копий;
- выбор базы виджетом и синхронизацию `store` в контексте документа.

## 8. Ограничения

- Операции выполняются в потоке вызывающей стороны (GUI). Для больших баз
  создание копии занимает время и блокирует интерфейс.
- Копия не сжимается и не упаковывается в архив — это файл базы.
- Страховочные копии не удаляются автоматически; чистить каталог можно вручную
  (файлы с суффиксом `-before-restore`).
- Копия зашифрованной базы привязана к ключу SQLCipher: восстановить её можно
  только с тем же ключом.
- После восстановления открытые документы других модулей могут показывать
  данные, загруженные до замены файла: переоткройте их или нажмите «Обновить».
