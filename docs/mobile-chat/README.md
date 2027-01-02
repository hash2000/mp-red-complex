# RedComplex Chat — Android chat-only клиент и общий сетевой клиент

- **Статус:** общая cross-platform логика (`ChatClientSession`, клиентский
  SQLCipher store/outbox/курсор, non-UI идентичность, TCP/TLS транспорт) и
  переносимый Qt Widgets интерфейс собираются и проверяются host-тестами на
  Windows. Сборка APK/AAB требует официального Qt for Android kit, JDK, Android
  SDK/NDK и не-Qt vcpkg зависимостей для Android ABI — точный фактический статус
  проверки в этой среде указан в разделе «Что проверено».
- **Пакет Android:** applicationId/package `ru.hash2000.redcomplex.chat`,
  отображаемое имя `RedComplex Chat`, основной ABI `arm64-v8a` (дополнительно
  поддерживается `x86_64` для эмулятора; `armeabi-v7a` не объявляется).
- **Связанные документы:** [Сеть](../networking/README.md),
  [Серверы и `CollabRoom`](../collab-servers/README.md),
  [Профили](../profiles/README.md), [Идентичность](../identity/README.md).

## 1. Назначение, границы и не-goals

`RedComplex Chat` — **только клиент текстового чата комнат** (`CollabRoom`).
Он подключается исходящим TCP/TLS-соединением к серверу комнат, проходит
стандартный `PeerConnection` handshake и `CollabE2ESession`, выбирает комнату из
каталога, показывает историю из локального SQLCipher-хранилища, догружает
пропущенные сообщения страницами и отправляет неотправленные сообщения из
персистентного outbox.

Обязательные не-goals MVP (отсутствуют в UI или жёстко выключены capability
настройкой `ChatFeatures`, а не ведут к неработающим кнопкам):

- хостинг сервисов, приём входящих peer-подключений, роль серверного ведущего,
  открытый слушающий порт на устройстве (`localPort() == 0`);
- `MainWindow`, `DocumentsUiController`, `WidgetsBuilder`, `DocumentWidget`,
  дерево документов и desktop-каталог документов;
- доска/whiteboard (`BoardView`, `RedComplexBoard`), графика и OpenGL-виджеты
  (`RedComplexGraphics`), GNS P2P/ICE (`GnsPeerTransport`);
- редактирование и удаление сообщений в MVP, вложения/файловые диалоги SAF,
  отправка медиа и стикеров, голос/видео, push-уведомления;
- фоновая служба постоянного опроса сервера. Когда приложение ушло в фон или
  устройство уснуло, клиент переходит в `Suspended` и не производит сетевых
  попыток. После пробуждения он немедленно переподключается и догружает
  пропущенное.

Первая версия работает с отдельным приватным профилем мобильного приложения.
Форматы ключей, KDF и `auth.enc` при этом **не выдуманы заново**, а переиспользованы
из desktop (`Extensions::Users::Crypto`, `AuthKdfParams`, `Bip39`,
`Identity::fromMasterSeed`, `deriveDatabaseKey`): профиль с `auth.enc` можно
перенести между desktop-профилем и мобильным каталогом пользователя.

## 2. Модули и цели: `cross-platform`, `desktop-only`, `mobile-like`

| Класс / CMake target | Категория | Поддерживаемые ОС | Назначение и причина выделения |
|---|---|---|---|
| `RedComplexNet` (+ `TcpPeerTransport`, `TcpPeerLink` в `src/Libs/Net/tcp/`) | `cross-platform` | Windows, Android (без GNS), Linux | Контракт `IPeerTransport`/`IPeerChannel`/`IPeerLink`, `PeerConnection` и кадровый поток TCP/TLS. GNS включается только при `RedComplex_ENABLE_GNS=ON` и наличии пакета; на Android принудительно `OFF` |
| `RedComplexIdentity`, `RedComplexCollab`, `RedComplexReplica` | `cross-platform` | Windows, Android | Ключи/карточка Ed25519/X25519, `CollabE2ESession`, `IdentityCollabCrypto`, `ChatMessage`, кодеки `ChatSyncMessages`, `CollabDefaults` (общий список каналов/features), `CollabRoomCore` |
| `RedComplexCollabNet` (`src/Libs/CollabNet/`) | `cross-platform` | Windows, Android | Non-UI `CollabNetworkService` и `collab_options` (без `UsersModule` и `DocumentsUI`): единственный конструктор с внешними `TransportFactory`/`ConfigFactory` + явный `ICollabCrypto` (линкует `RedComplexEngineAbstractions`, не desktop `Engine`). Связывание с `UsersService` для desktop находится в `ServicesFactory` |
| `RedComplexEngineAbstractions` (`src/Libs/EngineAbstractions/`) | `cross-platform` | Windows, Android | Базовое кроссплатформенное ядро команд/контекстов/парсера (`CommandContext`, абстрактный `CommandController`, `CommandProcessor`, `ICommand`, `ServicesRegistry`, `SystemOptionsRegistry`, интерфейс `ISystemOptionsPersistence`). Desktop-реализации профиля/системных команд — в `RedComplexEngine` (`desktop-only`), Android работает на `EngineAbstractions` (отдельная цель `EngineAndroid` не нужна) |
| `RedComplexUserAuth` (`src/Libs/UserAuth/`) | `cross-platform` | Windows, Android | Non-UI регистрация/вход/импорт seed (`UserAuthService`), перенесённые из `UsersModule` чистые `crypto_extensions`/`auth_kdf` (Argon2id + XChaCha20-Poly1305 `auth.enc`). Без `DatabasesService`, `QSqlDatabase` и UI |
| `RedComplexChatClientModule` (`src/Content/ChatClientModule/`, цель `RedComplexChatClientModule`) | Тематический модуль `Content`: `store/` и `session/` — `cross-platform`, `widgets/` — `mobile-like` | Windows (host-тесты и host GUI чата), Android | **Одна библиотека вместо трёх мелких** `ChatStore`/`ChatClient`/`ChatClientUi` (они использовались только вместе в чат-клиенте и засоряли `Libs`). Внутри: `store/` (`IChatClientStore` SQLCipher/in-memory), `session/` (`ChatClientSession`, шлюзы, планировщик), `widgets/` (`ChatClientUiController`, `MobileChatWidget` экраны на `QStackedWidget`, `ChatRoomFeedStorage`). Модуль не знает, где будет использован; подключается напрямую на Android и через `Content` на desktop |
| `RedComplexChatWidgets` (`src/Libs/ChatWidgets/`) | `mobile-like` / shared UI (Qt Widgets) | Windows, Android | Чисто визуальный чат: `ChatWidget`, `ChatInput`, `ChatFeedView`, `ChatTheme`, `chat_entry_builder`, `collab_chat_message.h` и `ChatFeatures`. Не знает о сети, БД и `DocumentsUI` — принимает `Feed::Model`. Вынесены из исходников `RedComplexCollabModule` (модуль линкует цель, дублей символов нет) |
| `RedComplexLauncher` (`src/Executable/RedComplexLauncher/`) | `desktop-only` | Windows desktop | Полный desktop launcher: `DocumentsUI`, `MainWindow`, `WidgetsBuilder`, `RedComplexGraphics`, `RedComplexBoard`, все модули и GNS по умолчанию. Профиль пользователя сохранён (`organizationName = "Hash2000"`, `applicationName = "red-complex"`) |
| `RedComplexCollabModule`, `CollabHostService`, `RedComplexDocumentsUI`, `RedComplexGraphics`, `RedComplexBoard`, `RedComplexInteraction`, `RedComplexUsersModule`, `RedComplexDatabaseModule` | `desktop-only` | Только desktop | Документы, доски, desktop хостинг/композиция и хранилища профиля. В Android-сборке не подключаются через `add_subdirectory` и не попадают в транзитивный граф |
| `CollabRoom`, `CollabRoomServerCore`, `CollabRoomCore`, `SqlCipherRoomStore` | `cross-platform` серверное ядро (`CollabRoomCore`/кодеки — в `RedComplexCollab`), исполняемый файл `CollabRoom.exe` собирается для host/серверов | Windows/серверы | Многоклиентская комната на GNS (`gns` по умолчанию) или TCP/TLS (`--transport tcp`). На Android в default build не входит |
| `RedComplexChatAndroid` (`src/Executable/RedComplexChatAndroid/`) | `mobile-like` точка входа | Android (`APK`/`AAB`), также собирается на Windows для проверки компиляции общего `main.cpp` и UI | Тонкий `main.cpp` на `QApplication` (не desktop `Application::setupQt` с OpenGL 3.3 и `Segoe UI`): базовый стиль/шрифт, `.qrc` ресурсы, `QStackedWidget` экранов, подключение `applicationStateChanged` к `ChatClientSession`. На Android — Qt native shared library через `qt_add_executable` и `androiddeployqt`, `AndroidManifest.xml` из `android/` package source dir |

## 3. Граф зависимостей и проверка его чистоты

Цель `RedComplexChatAndroid` (и её host-эквивалент) транзитивно **не содержит**:

- `RedComplexGraphics`, `RedComplexBoard`, `RedComplexInteraction`;
- `RedComplexDocumentsUI` и desktop `MainWindow`;
- монолитного `RedComplexCollabModule`, `CollabChatWidget`, `CollabHostService`,
  стикер-сервисов и desktop media store;
- `GnsPeerTransport`, исходников/заголовков GNS и цели `GameNetworkingSockets`;
- `RedComplexUsersModule` и `RedComplexDatabaseModule` (не из-за папки, а потому
  что их реализации тянут `DatabasesService`/`DocumentsUI` — используется
  отдельный non-UI `RedComplexUserAuth`).

Повторяемая проверка графа через CMake Graphviz (`cmake --graphviz=...` парсится
скриптом по всем достижимым узлам, а не только прямым строкам
`target_link_libraries`):

```powershell
# Строгий прогон (GNS также запрещён в графе): на Android build-каталоге или на
# host-каталоге с RedComplex_ENABLE_GNS=OFF:
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\check-android-graph.ps1 -BuildDirectory build\x64-Clang-GNSOff

# Прогон по десктопному графу (GNS ON в RedComplexNet PUBLIC): проверяет, что
# отсутствуют все desktop-only цели (Graphics/Board/Interaction/DocumentsUI/
# CollabModule/UsersModule/CrashHandler/Launcher) и OpenGL цели; GNS разрешён
# флагом -AllowGns только потому, что это host-сборка RedComplexNet с GNS.
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\check-android-graph.ps1 -BuildDirectory build\x64-Clang-Debug -AllowGns

# Для реальной Android-конфигурации (ANDROID=TRUE) GNS принудительно OFF, поэтому
# скрипт запускается БЕЗ -AllowGns:
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\check-android-graph.ps1 -BuildDirectory build\android-arm64
```

`cmake --graphviz` не компилирует исходники (только регенерирует конфигурацию
уже сконфигурированного каталога). Скрипт проверен и на чистых графах (exit 0),
и на внедрении запрещённой цели через `-ExtraForbidden` (exit 1 со списком
нарушителей). В корневом `CMakeLists.txt` `RedComplex_ENABLE_GNS`
по умолчанию `ON` для desktop и `OFF` для Android; явное
`RedComplex_ENABLE_GNS=ON` при `ANDROID` останавливает конфигурацию с ясным
`FATAL_ERROR` (несовместимый/не кросс-собранный GNS пакет). `Servers`, `src/Tools`,
`RedComplexCrashHandler`, `Content` desktop-модулей и `tests` в default build
Android не добавляются (`Qt6::Test` подключается только в host-тестах).

## 4. Идентичность, вход и хранение ключей

1. Профиль `default` проекта не имеет права на encrypted stores и сеть. Поэтому
   мобильное приложение показывает экран входа/регистрации/импорта seed-фразы до
   подключения к серверу.
2. `UserAuthService` хранит аккаунты в `<rootDir>/users/<userHash>/`:
   - `auth.enc` — бинарный `RCA1` формат проекта (`encodeAuthFile`): 16-байтная
     соль, параметры Argon2id (`AuthKdfParams`, пресет Fast: `ops=2`,
     `mem=64 МиБ`) и зашифрованная XChaCha20-Poly1305 BIP39 seed-фраза. Права
     файла — только владелец;
   - `identity.json` — публичная `IdentityCard`, подписанная ключом пользователя
     и проверяемая через `Identity::verifyCard` при входе;
   - общий индекс `<rootDir>/users/accounts.json` содержит только публичные поля
     (`userHash`, `username`, `displayName`, времена создания/входа). Ключи,
     пароль, seed-фраза и ключ БД туда не записываются.
3. BIP39 wordlist берётся из `:/userauth/bip39/english.txt` (ресурс `.qrc`
   внутри APK, без поиска в текущем рабочем каталоге) и при первом использовании
   распаковывается в приватный каталог приложения — так существующий `Bip39`
   (`RedComplexBase`) читает файл своим прежним форматом без изменения формул.
   На host-тестах путь к `english.txt` передаётся явно.
4. SQLCipher ключ локального чата выводится существующей функцией
   `Extensions::Users::Crypto::deriveDatabaseKey(masterSeed)` (context
   `"appdbkey "` в `crypto_kdf_derive_from_key`) — та же формула, что у профиля
   desktop. Сырые 32 байта передаются в `IChatClientStore::open(path,
   keyHex)` как hex и применяются через `PRAGMA key = "x'<hex>'"` (hex заранее
   проверяется регулярным выражением — SQL-инъекция исключена). Ключ **не
   пишется** в `QSettings`, логи или JSON.
5. Локальная БД чата (`chat_<userHash>.db`) лежит в приватном каталоге приложения
   (`QStandardPaths::AppConfigLocation` / `AppDataLocation` через `QDir`,
   открывается `sqlite3_open_v2` с UTF-8 путём — как `SQLiteConnection`).
   Открывается **только после успешной аутентификации**; при logout соединение
   с store закрывается и ключи сессии затираются (`IdentityKeys::wipe`,
   `sodium_memzero`).
6. Настройки подключения без секретов (последний host/порт, список endpoint,
   режим TLS, отпечаток CA/pin без приватных ключей, `expectedServerPeerId`) могут
   храниться в `QSettings`. Пароль комнаты и приватные ключи идентичности в
   `QSettings` не сохраняются.

### Реальная схема шифрования (не путать со сквозной)

- **На устройстве в покое:** SQLCipher шифрует и локальную историю клиента, и
  серверную `room.db`.
- **В пути до сервера:** TLS (`QSslSocket`) защищает транспортный поток, а
  `CollabE2ESession` шифрует прикладные payload между endpoint и комнатой
  (pair-wise X25519 seal / групповой `roomKey` `CGRP`, replay guard, feature
  `collab.e2e.v1` обязательна у всех пиров сервера).
- **На сервере:** `CollabRoom` (headless или встроенный `CollabRoomHostService`)
  расшифровывает сообщения для проверки ACL и назначения автора/`serverSeq` и
  сохраняет открытый текст внутри своего SQLCipher `room.db`. При прохождении
  через мост между двумя desktop-ноутбуками текст также расшифровывается на
  desktop-посреднике и заново шифруется на следующем сегменте (GNS E2E между
  `CollabNetworkService` ноутбуков). Это модель **доверенных серверов и
  desktop-посредников** (шифрование канала + шифрование БД на диске сервера), а
  **не** end-to-end модель «серверы физически не могут прочитать текст».

## 5. Локальный store, курсор, outbox и многостраничная догрузка

`IChatClientStore` (SQLCipher через `SQLiteConnection` и `SQLiteReader` из
`Libs/Resources/db/sqlite/` — те же классы проекта, что использует `Resources`,
без плагина `QSQLITE` и без прямых вызовов `sqlite3_*` в коде store; серверный
`SqlCipherRoomStore` намеренно остаётся на C API, чтобы headless `CollabRoom`
не линковал библиотеку `Resources` с `Qt6::Widgets`. Особенность `SQLiteReader`:
`exec()` делает `reset()` только внутри себя, поэтому при повторной серии
`bindValue()`…`exec()` перед новой серией биндингов вызывается `stmt->reset()`).
Схема `PRAGMA user_version = 1`, миграция в транзакции `BEGIN IMMEDIATE`…`COMMIT`:

- `chat_messages`: первичный ключ `(service_id, message_id)` — идемпотентность
  по `messageId`; колонка `server_seq` и индекс `(service_id, server_seq)` для
  выборки по порядку; `payload_json` хранит полный `ChatMessage::toJson()`.
- `chat_cursors`: ключ `(account_hash, server_identity, room_id)` →
  `after_seq`. Курсор **не привязан к IP**, не переносится между двумя разными
  учётными записями (`account_hash`) и между двумя разными серверами:
  `server_identity` равен **подтверждённому handshake `serverPeerId` сервера**
  (`session.id`, hex), который дополнительно сверяется с pin
  `expectedServerPeerId`, если pin задан. Обновление курсора использует `MAX(старый,
  новый)` на уровне SQL и сохраняется в той же транзакции страницы, чтобы запоздалый
  пакет не откатил позицию назад.
- `chat_outbox`: ключ `(service_id, message_id)`, неизменные `messageId` (UUID
  без скобок), `serviceId`, `text`, `createdAtMs` (плюс счётчик попыток, время
  последней попытки и `last_error`). Запись в SQLite выполняется **до первой
  сетевой отправки**. Удаление элемента происходит **только после получения
  `chat-ack`**. Ответ `chat-error` с `messageId` не удаляет запись: в БД
  записывается `lastError` (в `displayMessages` элемент получает `failed=true`
  и `pendingError` для отображения ошибки в UI). При `retryable=false` клиент
  заносит `messageId` во внутрисессионный `rejectedOutboxIds`, чтобы авто-повторы
  не крутились в петле; явный вызов `retryRejectedOutbox(serviceId)` снимает
  эту блокировку и повторяет отправку с тем же неизменным `messageId`.

### Порядок догрузки и живой поток во время синхронизации

1. После TCP/TLS + `PeerConnection` handshake проверяется `expectedServerPeerId`
   (если задан). При несовпадении клиент разрывает сессию до `chat-join` и не
   отправляет ни сообщений, ни outbox.
2. Отправляется `catalog-request` (канал 0) для списка чатов и `chat-join` для
   открытой комнаты. На повторные события подключения `chat-join` для одной
   активной сессии подключения отправляется один раз (`joinInFlight` флаг).
3. По `chat-joined` клиент читает подтверждённый локальный курсор `cursor` из
   store и отправляет `chat-sync-request(afterSeq=cursor, limit=pageLimit)`
   (строго **один** запрос страницы одновременно).
4. Live `chat-message`, пришедшие во время серии страниц, **буферизуются в
   памяти** (не двигают курсор сами по себе). Если приложение упадёт во время
   догрузки, память пропадёт, но сервер отдаст эти записи снова со следующей
   страницы по последнему закоммиченному курсору — потерь нет.
5. Полученная `chat-sync-page` сохраняется вызовом
   `store->saveMessagesPage(cursorKey, messages, nextCursor)` в **одной
   транзакции SQL** (сообщения upsert по `(serviceId, messageId)` + курсор) и
   заканчивается `COMMIT` **до** выхода из метода store.
   - При ошибке записи store курсор в БД не меняется и следующая страница **не
     запрашивается**: клиент останавливает серию и переходит в `Offline`/повтор
     с последнего закоммиченного курсора.
   - После успешного commit, если `hasMore == true`, сразу запрашивается
     следующая страница с `afterSeq = новый подтверждённый курсор`. Число
     страниц за одно восстановление **не ограничивается** 1–2: клиент идёт, пока
     `hasMore == false`. Защита от бага сервера с `hasMore=true` и
     непродвигающимся `nextCursor` превращает такую петлю в ошибку синхронизации,
     а не бесконечный цикл.
6. Когда `hasMore == false`, из памятного буфера live-сообщений берётся
   упорядоченный по `serverSeq` **непрерывный префикс** от текущего курсора
   (пропуск через дыру запрещён) и коммитится вместе с новым курсором тем же
   `saveMessagesPage` (повторные `messageId` дедуплицируются первичным ключом БД).
   Если после этого в буфере остались более поздние записи с разрывом в номерах,
   выполняется ещё одна серия страниц от курсора — они подтягиваются из
   персистентного store сервера. После пустого остатка буфер очищается, клиент
   переходит в `Online`.
7. В `Online`:
   - последовательно (в FIFO-порядке `createdAtMs` и порядка вставки) отправляются
     записи outbox открытой комнаты через `network->send()` (E2E на канале 0);
     отправленные записи остаются в `chat_outbox` до `chat-ack`;
   - новое сообщение пользователя сразу пишется в outbox и показывается в ленте
     как локальное (pending) — перерисовка UI всегда идёт только из
     подтверждённого store + outbox-модели, с дедупликацией по `messageId`;
     live echo собственного сообщения и страница истории не создают дублей;
   - `chat-ack` удаляет запись из outbox и обновляет счётчик неотправленных в UI;
     повторный `chat-ack` идемпотентен.
8. Если `oldestAvailableSeq` из `chat-joined`/`chat-sync-page` больше запрошенного
   курсора (то есть между последней записью клиента и началом хранимой истории
   есть пропуск), UI показывает явное предупреждение «Часть старой истории
   недоступна на сервере…», не делая вид, что синхронизация полная. По умолчанию
   сервер скрытую ретенцию сообщений **не включает**.

### Подключение к desktop TCP/TLS Room: общий чат с GNS-узлами и телефонами соседних ноутбуков

Когда клиент подключается к серверу, поднятому внутри `RedComplexLauncher` на
вкладке **«TCP/TLS Room»** (`CollabRoomHostService` с привязанным `CollabHostService`),
эта комната не изолирована от сети GNS того же ноутбука:

- В сервере комнат через `CollabRoomChatBridge` доступны **те же чат-сервисы узла**
  (и удалённые чат-сервисы из каталога `lobby()` этого desktop), что в документе
  «Сервисы»/«Лобби» GNS-узла. Первый вход по-прежнему ведёт в гостевую
  `guest-lobby`, но **допуск в лобби единый по субъекту** с лобби GNS на этом
  компьютере (одобрение на вкладке GNS или на TCP действует в обеих сетях).
- Телефон общается в одной комнате (`serviceId`) с пользователями, открывшими чат
  на самом desktop (без телефона), с участниками GNS и с телефонами, подключёнными
  к TCP/TLS Room **другого ноутбука**, если ноутбуки связаны сетью узла (GNS).
  Каждый desktop посредник пересылает сообщения телефонов своего Wi-Fi на
  ведущего сервиса по защищённой GNS-сессии и возвращает общую рассылку своим
  телефонам. Автором сообщения телефона везде остаётся его `user:<userHash>`, а
  не ноутбук-посредник.
- Для телефона ничего не меняется в протоколе синхронизации: он по-прежнему
  синхронизируется `chat-join`/`chat-sync-request` со своим сервером комнат,
  курсор хранится для ключа `(account, serverIdentity, roomId)`, а `serverSeq`
  присваивается локальной `room.db` того сервера, к которому подключён телефон
  (поэтому в едином чате у серверов A и B свои локальные `serverSeq`, но каждый
  телефон получает непрерывный поток и дедупликацию по `messageId`).
- Если ведущий сервиса недоступен через мост, клиент получает `chat-error`:
  `bridge-unavailable` (`retryable=true` с `messageId` для исходящих сообщений —
  outbox остаётся сохранён и повторяется; при `chat-join` `retryable=false` —
  клиент остаётся в списке комнат Online с понятной ошибкой). Каталог клиент
  перезапрашивает событийно, фонового polling моста нет.
- При подключении к отдельному процессу headless `CollabRoom.exe` моста к
  чьему-либо GNS-узлу нет — это самостоятельный сервер со своей `room.db`.

### Совместимость со старыми клиентами

`ChatClientSession` использует тот же `appId = "redcomplex.tools"`, набор
каналов `CollabDefaults::defaultChannelSpecs()` и feature `collab.e2e.v1`, что и
desktop `CollabNetworkService`/`CollabRoomServer`. Сервер поддерживает
одновременно `room->peers` (старый `sync-request`) и `chatSubscribers` (новый
`chat-join`), рассылает live `chat-message` объединению без дублей и сохраняет
формат `chat-message`, читаемый старым `CollabHostService` и прямым старым
протокольным клиентом.

## 6. Состояния, сон, reconnect и смена сети

Модель состояний `ChatClientSession` (`ChatSessionState`):

| Состояние | Смысл |
|---|---|
| `LoggedOut` | Требуется вход/регистрация/импорт seed. Store закрыт, сеть выключена |
| `Connecting` | Поднимается TCP/TLS и peer handshake с сервером комнаты |
| `Synchronizing` | Handshake и проверка сервера пройдены; идут `chat-join` и пакетная догрузка истории |
| `Online` | Догрузка завершена; работает live-приём и отправка outbox (для outbox внешне виден живой путь к серверу) |
| `Offline` | Приложение активно, но сети/сервера нет или сессия разорвана. Outbox сохранён в локальном SQLCipher и будет отправлен позже |
| `Suspended` | Приложение неактивно/уснуло. Сетевые попытки и backoff-таймеры не выполняются |

Разделение транспортного и логического состояния: обрыв сокета или idle timeout
`PeerConnection` (штатные ping/pong `PeerConnection` сохранены с интервалами по
умолчанию — специального периодического polling сервера или списка участников
клиент **не делает**) завершает только транспортную сессию. На сервере пир
удаляется из `peers`/`chatSubscribers` (online-подписок), но остаётся в
`room_roles` (членство и роли сохраняются). Клиент не «покидает сервис навсегда».

Таймеры и время инъектируются через `IChatScheduler` (`nowMs()` +
отменяемые отложенные задачи): в продакшне это адаптер над `QTimer` Qt Core, в
тестах — детерминированный fake scheduler с `advanceBy(ms)`. Поэтому тесты сна
и backoff не ждут реальные минуты.

- **Suspend:** переход `QGuiApplication` в `Qt::ApplicationInactive` или
  `Qt::ApplicationSuspended` вызывает `ChatClientSession::suspend()`. Он
  отменяет запланированный backoff, инвалидирует колбэки текущей попытки по
  поколению (`generation`), останавливает транспорт (закрытие старого сокета
  безопаснее, чем считать его живым после сна) и переводит клиент в `Suspended`.
  Длительных сетевых операций из UI-обработчика состояния не выполняется. Даже
  при продвижении fake time на часы в `Suspended` не происходит ни одной
  попытки подключения.
- **Resume:** переход в `Qt::ApplicationActive` вызывает `resume()`. Он
  отменяет старый backoff и **немедленно** выполняет первую попытку: новый
  транспорт (через единый `CollabNetworkService`, который всегда держит не более
  одного активного `IPeerTransport`) → TCP/TLS → handshake/E2E → проверка
  `serverPeerId` → `chat-join` → пакетная догрузка → outbox → `Online`.
  Повторные сигналы `Active`/`resume()` во время уже идущего
  `Connecting`/`Synchronizing` или `Online` игнорируются (не создают параллельных
  транспортов и не дублируют `chat-join`). Состояние `Suspended` не планирует
  новую попытку через backoff.
- **Backoff с jitter:** если сеть/сервер недоступны, пока приложение активно,
  используется exponential backoff (1 с, 2 с, 4 с, 8 с, … с потолком, например
  30 с) и случайным джиттером (настраивается доля, в тестах `0` для
  детерминизма). Для одной сессии существует **не более одного** активного
  reconnect-таймера/задачи в scheduler (перед планированием старая отменяется).
  После успешного входа в `Online` задержка сбрасывается к начальному значению.

### Смена IP и endpoint сервера

- Собственный IP телефона клиента не публикуется и не рассылается: входящих
  подключений нет, смена сети просто приводит к новому исходящему соединению.
- В `ChatClientConfig` хранятся исходный логический адрес сервера (`host`,
  порт/домен) и `endpoints` — список альтернативных адресов **одного и того же
  логического сервера** (одна `room.db` и одна серверная идентичность). При сбое
  или смене сети клиент при новой попытке перебирает endpoint (первый при
  успешной установке основной/первый рабочий, при ошибке переход к следующему).
  При каждом подключении доменное имя разрешается заново (DNS) — внутри
  `TcpPeerTransport::connectToHost`/`connectToUrl` или `CollabNetworkService`.
- Опциональный `expectedServerPeerId` проверяется по `session.id` после
  handshake: если адрес отвечает чужой сервер с другим ключом/историей, клиент
  закрывает сессию и пробует следующий endpoint, не входя в комнату и не
  отправляя outbox. `serverIdentity` для локального курсора равен
  подтверждённому сервером `session.id` (`serverPeerId`), а не IP — поэтому смена
  IP одного сервера (с тем же `server.seed`) **не сбрасывает локальный курсор**,
  а два разных сервера (разные ключи сервера) не делят один курсор.

## 7. UI и переносимость mobile-like

- Интерфейс строится напрямую на Qt Widgets в библиотеке `RedComplexChatClientModule`,
  без `DocumentsUiController`, `MainWindow`, `WidgetRegistry` и дерева
  документов. Для `CollabNetworkService` создаётся обычный
  `std::shared_ptr<CommandContext>(nullptr, nullptr, "chat.client", ...)` без
  глобальной переменной `documents.active.context` и без `DocumentsUI`.
- Навигация — `QStackedWidget` с четырьмя экранами:
  1. Вход / регистрация / импорт seed (поля логина и пароля, отображение
     сгенерированной seed-фразы один раз при регистрации с пояснением сохранить
     её, импорт 12/24 слов).
  2. Подключение к серверу: `host`/порт, 4 режима в `tlsModeCombo`: `tls-ca`
     (`TlsRequired` с системными CA + опциональным путём к CA PEM), `tls-pin`
     (`TlsRequired` со строгим `pinnedServerCertSha256` отпечатком сертификата),
     `insecure-tls` (`TlsRequired` + явный `allowInsecureDev`, только dev) и
     `plain-dev` (`PlainTcp` — открытый TCP к серверу с `--insecure-dev`, только
     dev LAN). Поле `expectedServerPeerId` (pin `serverPeerId`), пароль комнаты
     (в поле ввода с `Password` echo mode, не пишется в `QSettings`), список
     альтернативных endpoint. При выбранном небезопасном режиме (`plain-dev`,
     `insecure-tls` или `allowInsecureDev`) в приложении **всегда** виден явный
     индикатор (`insecureBanner`) с предупреждением о небезопасном режиме.
  3. Список чатов сервера из `catalog-response` (кнопка «Обновить» вызывает
     `requestCatalogRefresh()` — явный пользовательский `catalog-request`,
     а не периодический опрос; изменения также приходят по `catalog-response`
     и серверным событиям `catalog-changed`, на которые клиент отвечает
     запросом каталога), кнопки
     «Открыть чат», «Настройки сервера», «Выйти из учётной записи».
  4. Открытый чат: `ChatWidget` с `ChatFeatures::textOnlyMvp()` (нет вложений,
     внешнего редактора, стикеров и правки/удаления; Enter/кнопка «Отправить»
     шлют текст) и локальным `Feed::Model` + `IFeedStorage`-адаптером поверх
     `IChatClientStore` (подтверждённые сообщения из SQLCipher + отложенные
     outbox карточки без дублей по `messageId`), кнопка «← Назад» к списку чатов.
- Строка состояния всегда отображает понятный текст состояния:
  `Подключение…` (`Connecting`), `Синхронизация истории…` (`Synchronizing`),
  `В сети` (`Online`), `Нет соединения — исходящие сохранены локально (N)`
  (`Offline` с индикатором числа записей outbox), `Приостановлено (фон)` /
  «Сеанс приостановлен» (`Suspended`), плюс ошибку отправки/предупреждение о
  неполной истории сервера при наличии.
- Фиксированного размера окна `1400×900` нет: на Android окно занимает экран
  (`QWidget` root на весь доступный экран через `show()` — Qt Android сам
  разворачивает activity), в host-проверке используется компактный стартовый
  размер (например `420×760` через `resize` с `setMinimumSize` в разумных
  границах, не блокирующих ресайз). Раскладки строятся на вертикальных/горизонтальных
  `QLayout` с переносом/сжатием (`QSizePolicy::Preferred/Ignored` или
  `Expanding` для списков и текста), без фиксированных ширин под десктоп.
  Шрифт — стандартный шрифт Qt (`QFont()` — на Android Roboto/Noto Sans), без
  жёсткого `Segoe UI` и без вызова desktop `Application::setupAppearance()`.
  Цвета — тёмная палитра Qt + `.qrc` stylesheet с увеличенными touch-размерами
  кнопок и полей (`min-height` порядка 36–44 px, удобные отступы).
  Открытие экранной клавиатуры на Android обрабатывается Qt Android
  (`QInputMethod` resize behavior `Qt::WA_InputMethodEnabled` у полей ввода —
  `QWidget` поддерживает по умолчанию; в манифесте Android не требуется
  специального `windowSoftInputMode`, кроме стандартного `adjustResize`, который
  задаётся в `AndroidManifest.xml` activity). Ориентация портретная/альбомная не
  фиксируется в манифесте — Qt автоматически перестраивает layout при
  изменении геометрии.

### Диагностика: как понять, почему клиент чата не подключается

`RedComplex Chat` говорит протоколом комнат `CollabRoomCore` (`catalog-request`,
`chat-join`, `chat-sync-request`, `chat-message` поверх `PeerConnection` и
`CollabE2ESession`) поверх **`TcpPeerTransport`** — исходящего `QTcpSocket` или
`QSslSocket`. Он не умеет подключаться к GNS-листенеру и не является клиентом
устройства Launcher с `GnsPeerTransport`.

Где смотреть (всё уже встроено в приложение):

1. **В нижней строке состояния приложения и окне «Лог»:**
   - на основном окне нет ни большого журнала, ни подписи пути к файлу — внизу
     остаются только короткие строки: последняя краткая ошибка подключения
     (`errorStatusLabel` — первая фраза причины сбоя, полный текст в tooltip
     ошибки), состояние подключения (`sessionStatusLabel`) и доставка/очередь
     исходящих (`outboxStatusLabel`);
   - правее надписи состояния подключения стоит компактная кнопка **«Лог»**
     (`openLogButton`). Она открывает отдельное немодальное окно диалога
     (`connectionLogDialog`, заголовок «Журнал подключения») — на Android такое
     окно штатно закрывается кнопкой/жестом «Назад» или крестиком, не закрывая
     чат. Внутри окна на всю его область (layout без отступов, `QPlainTextEdit`
     на всё пространство) располагается `connectionLogView` с полным журналом:
     параметры попытки (`host:port`, режим защиты, ожидаемый `serverPeerId`, задан
     ли пароль комнаты — сами пароли и ключи никогда не пишутся), переходы
     состояний, подтверждённый `serverPeerId` сервера после handshake, ошибки
     сокета/TLS и причины отказов. Окно можно держать открытым — текст в нём
     обновляется в реальном времени;
   - путь к полному файловому логу указан в tooltip окна журнала и возвращается
     `ChatClientUiController::defaultSessionLogFilePath()`:
     `<UserAuthService::defaultRootDir()>/logs/red-complex-chat.log`
     (`<QStandardPaths::AppConfigLocation>/logs/red-complex-chat.log`, либо
     каталог из переменной окружения `REDCOMPLEX_CHAT_DATA_DIR`, если она задана).
     При превышении 5 МБ прошлый файл переименовывается в `red-complex-chat.log.prev`.
   Проверено фактически: обе цели (`CollabRoom.exe` на TLS и GUI
   `RedComplexChatAndroid.exe` на платформе `windows`) запускаются при очищенном
   `QT_PLUGIN_PATH` и без путей vcpkg в `PATH`.
   Важно учитывать, что **Qt 6 загружает TLS-бэкенд OpenSSL плагином**
   (`tls/qopensslbackend(d).dll`): раньше при запуске этих бинарников напрямую
   из каталога сборки без `QT_PLUGIN_PATH` TLS-бэкенд не находился (`No functional
   TLS backend was found`) и сервер с TLS падал при старте с ошибкой загрузки PEM.
   Чтобы сборочный каталог Windows работал «из коробки», в post-build шаги целей
   `CollabRoom` и host-цели `RedComplexChatAndroid` добавлено копирование рядом с
   exe плагинов `tls/` (`qopensslbackend`, `qcertonlybackend`), OpenSSL DLL, а для
   host GUI чата — также `platforms/qwindows(d).dll`. (Релизный пакет desktop и
   так получает `tls/` через `windeployqt`.)

2. **Запуск с хоста Windows из консоли (PowerShell/cmd):** Debug-сборка
   `RedComplexChatAndroid.exe` имеет консоль и пишет `qInfo`/`qWarning` в
   stderr. Для изоляции профиля удобно задать `REDCOMPLEX_CHAT_DATA_DIR`:
   ```powershell
   $env:REDCOMPLEX_CHAT_DATA_DIR = "D:/temp/rc-chat-debug"
   ./build/x64-Clang-Debug/RedComplexChatAndroid.exe
   Get-Content "$env:REDCOMPLEX_CHAT_DATA_DIR/logs/red-complex-chat.log" -Tail 60 -Wait
   ```
   На реальном Android-устройстве/эмуляторе штатный вывод Qt сохраняется и виден
   в `adb logcat` (фильтруйте по `ChatClient` или `TcpPeerTransport`):
   `adb logcat -v time | Select-String "ChatClient|TcpPeerTransport|Collab"`.
3. **На стороне сервера `CollabRoom.exe`** запускайте в консоли (не в скрытом
   окне): сервер печатает строку готовности `COLLAB_ROOM_READY port=<порт>
   peerId=<hex> pid=<pid>`, строку `TcpPeerTransport: сервер слушает TCP <адрес>
   порт <порт> TLS: да` (или `НЕТ (plain)`), а при событиях клиентов — `CollabRoom:
   клиент подключён, peerId=...`, `клиент отключён ...` или `CollabRoom transport
   error: ...` (например, неверный пароль комнаты или неверный пакет). Секреты в
   stdout/stderr не выводятся.

#### Быстрый вариант без отдельного `CollabRoom.exe`: сервер комнат внутри Launcher

Чтобы тестировать `RedComplex Chat` сразу с UI и смотреть аудит и пакеты в Launcher,
отдельный консольный сервер можно не поднимать:

1. В Launcher откройте документ **«Сеть»** → вкладка **«TCP/TLS Room»** (рядом внутри
   «Сети» есть «GNS Node»). Включение делается глиф-кнопкой с подсветкой состояния
   **«🗄 Сервер комнат»**.
2. Оставьте `Адрес привязки` = `0.0.0.0` (для доступа с телефона/эмулятора по сети),
   порт — например `49000` или `0` («Авто»). `Защита канала` = `TLS`, сертификат/ключ
   пустые (встроенный dev-сертификат) либо свои PEM. Задайте **«Ключ сети»** (пароль
   рукопожатия; если оставить пустым — войти сможет любой в сети). Для входа клиенту
   достаточно адреса и этого ключа сети.
3. Нажмите глиф-кнопку сервера комнат. В блоке **«Параметры для клиента RedComplex
   Chat»** появятся адрес, pin и `ID сервера (peerId)` с кнопками «Копировать».
4. В клиенте чата (`RedComplex Chat`) на экране сервера укажите:
   - хост и порт (`10.0.2.2` из эмулятора или LAN-IP телефона — см. подпись доступности
     под адресом);
   - режим защиты: **«TLS: pin отпечатка сертификата»** и значение pin (pin работает
     и для LAN-IP вне SAN; при проверке CA без общего CA будет отказ);
   - **ID сервера** можно оставить **пустым** (pin сертификата + пароль комнаты
     уже проверяют сервер; при заданном ID выполняется дополнительный pin `serverPeerId`);
   - пароль комнаты — тот же «Ключ сети», если задавали в п. 2.
5. **Первый вход уходит в «Гостевую комнату».** Комната `chat-main` («Общий чат»)
   автоматически больше не создаётся (ранее созданная в `room.db` остаётся в БД —
   её можно удалить кнопкой «Удалить выбранную»). Клиент сам один раз входит в
   гостевую комнату `guest-lobby`, может писать там сообщения (они хранятся на
   сервере с историей), видит только её в списке и строку ожидания одобрения внизу.
   Войти в сервисный чат напрямую до одобрения не даст сервер (`chat-error`
   `approval-pending` без разрыва сокета).
6. **Одобрение в Launcher:** на вкладке «TCP/TLS Room» в группе **«Гости сервера
   комнат — ожидают одобрения в лобби»** выберите гостя и нажмите **«✓ Одобрить в
   лобби»** (или «✕ Отклонить»). Одобрять может только локальный администратор
   сервера (или субъект-владелец/модератор при явном `approverSubject` — проверяется
   `canModerateSubject`). Одобрение сохраняется в `lobby-access.json` и не требует
   повторения после перезапуска сервера.
7. **После одобрения** клиент получает `lobby-approved` + каталог и сам выходит из
   гостевой комнаты на список чатов лобби. В списке — только **чат-сервисы** из ваших
   «Сервисов» (`collab-services`, дескрипторы, `AccessPolicy` и роли синхронизируются
   с хостом автоматически; доски и чат-клиентом, и сервером исключены), к которым у
   пользователя есть право `chat.read` (`canView`). Отправка проверяется по
   `chat.send`, и live-рассылка фильтруется по `canView` каждого получателя.
8. **Аудит и DevTools — общими кнопками внизу вкладки «Сеть»** (группа «Разделы и
   отладка» под вложенными вкладками: Сервисы, Лобби, Гостевая комната, Аудит,
   Приглашения, DevTools). В аудите видны также `roomhost.lobby.approve` /
   `roomhost.lobby.deny`, а в DevTools — пакеты `lobby-state`, `lobby-approved`,
   `chat-join`, `chat-sync-*`, `chat-message`, `chat-ack` и др.

**Важно про потерю фокуса окна чата на Windows:** раньше любое
`QGuiApplication::applicationStateChanged` при переключении окна вводило сессию в
`Suspended` и закрывало TCP-сокет — поэтому гость пропадал из списка «Гости
сервера комнат» в Launcher, стоило переключиться на окно Launcher, и возвращался
при возврате фокуса. В `ChatClientUiController` автоматический переход по
`applicationStateChanged` с `Qt::ApplicationInactive` теперь игнорируется на
desktop (разрыва и переподключения нет), а на Android по-прежнему вызывает
`suspend()`/`resume()` по жизненному циклу мобильного приложения. Явные вызовы
`handleApplicationState()`/`suspend()` работают без изменений и проверены тестами.

Проверочный список типичных причин «не подключается» (по сообщениям журнала):

| Что введено / сообщение в журнале | Причина и что сделать |
|---|---|
| В поле «Сервер/порт» указан адрес и порт из GNS-сети Launcher (или внешний `ip:port`, полученный по STUN) | Это **не TCP-порт комнаты**. GNS в Launcher говорит протоколом GameNetworkingSockets; STUN отражает внешний UDP-мэппинг NAT и его порт может меняться (UPnP в Launcher тоже для GNS). Для чата нужен TCP-сервер комнат: либо отдельный процесс **`CollabRoom.exe --transport tcp`** (его TCP-порт берётся из `COLLAB_ROOM_READY port=<порт>` или из строки `сервер слушает TCP`, а `ID сервера` — его `peerId` из `server.seed`), либо встроенный сервер на вкладке **«Сеть» → «TCP/TLS Room»** Launcher (адрес, `ID сервера (peerId)` и pin берутся из блока «Параметры для клиента RedComplex Chat» на этой вкладке). В обоих случаях `expectedServerPeerId` (`ID сервера`) — это `peerId` сервера комнат, а **не** «peerId узла»/пользователя с первой вкладки «Сеть» Launcher |
| `Сервер не соответствует ожидаемому serverPeerId... Ожидался X, сервер представился Y` | В поле «ID сервера» введён другой ID (часто ID пользователя Launcher вместо `peerId` сервера `CollabRoom`). Впишите `Y` (проверив, что это действительно ваш сервер) или оставьте поле пустым для локального теста без pin сервера |
| `Ошибка TCP-сокета ... Connection refused` / `Сервер закрыл TCP-соединение до завершения handshake` | На указанном IP и TCP-порту никого нет или там не TCP-комната (например, порт GNS или открытый TCP без TLS при включённом TLS у клиента — сервер закрывает сокет на чужие байты). Проверьте, что `CollabRoom` запущен с `--transport tcp`, `--bind` доступен клиенту и порт совпадает |
| `Проверка сертификата TLS не пройдена (...)` при режиме `tls-ca` | Клиент не доверяет цепочке CA, сертификат самоподписан, либо IP/имя в адресе не входит в SAN сертификата (например, сертификат выписан на `localhost`/`127.0.0.1`, а в поле «Сервер» введён `10.0.2.2` или LAN-IP). Решения: указать CA PEM в поле «CA сертификат» (путь должен читаться **устройством клиента** — на Android файл Windows диска недоступен), выбрать режим **«TLS: pin отпечатка сертификата»** (`tls-pin`) и вставить SHA-256 отпечаток DER-сертификата (pin работает и для самоподписанного сертификата, не зависит от CA и имени SAN), либо для локального теста LAN использовать `plain-dev` вместе с сервером `--insecure-dev` (тогда будет виден красный баннер небезопасного режима). Отпечаток сертификата (именно DER, а не hex файла PEM): `openssl x509 -in server.pem -outform DER \| openssl dgst -sha256` — вставить 64 hex-символа без пробелов и знака `=` |
| TLS выбран на клиенте, сервер запущен с `--insecure-dev` (или наоборот) | Несовместимые режимы шифрования: при сервере `--insecure-dev` выбирайте `plain-dev` («Plain TCP без шифрования»); при сервере с `--tls-cert`/`--tls-key` — `tls-ca`, `tls-pin` или явно dev-режим `insecure-tls` (только для теста, если сертификат самоподписан и pin/CA не настроены — `insecure-tls` не проверяет подлинность сертификата и лишь шифрует канал) |
| `Таймаут подключения ... сервер не ответил` | Адрес недостижим: из Android-эмулятора хост-машина Windows доступна как **`10.0.2.2`** (не `127.0.0.1`), сервер должен слушать `--bind 0.0.0.0`. На физическом телефоне нужен реальный LAN-IP компьютера (одна Wi-Fi сеть, нет AP isolation), а в брандмауэре Windows должен быть разрешён **входящий TCP** на порт комнаты. Для доступа из интернета нужен проброс TCP-порта на роутере, а не STUN/UDP UPnP |
| В журнале `Handshake и проверка сервера пройдены`, переход в `Online`, но ошибка `access-denied` / «Не удалось открыть комнату» | Транспорт и TLS/E2E работают! Отказ пришёл от комнаты: у учётной записи нет права `canView` (`chat.read`/`board.view` по классу документа) или роли в комнате (`trustMode` закрыт для неизвестных пользователей), комната отключена или указан чужой `serviceId`. Выберите доступную комнату из списка каталога на сервере |

Проверить TCP-доступность порта сервера с машины разработки можно и без чата:

```powershell
Test-NetConnection <IP-сервера> -Port <порт-CollabRoom>
```

`TcpTestSucceeded: True` означает, что TCP-порт принимает соединения (если после
этого TLS падает — дело в сертификате/режиме TLS; если `False` — порт закрыт,
не тот адрес или сервер не слушает TCP на этом интерфейсе).

## 8. Сборка

### Host-сборка и тесты на Windows (без Android SDK)

Штатная сборка `x64-Clang-Debug` (`clang-cl`, toolchain vcpkg):

```powershell
cmake --build build/x64-Clang-Debug --target RedComplexChatAndroid --parallel
cmake --build build/x64-Clang-Debug --target RedComplexLauncher --parallel
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-test.ps1 TestChatClient
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-test.ps1 TestTcpTransport
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-test.ps1 TestChatRoomSync
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-test.ps1 TestChatClientStore
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-test.ps1 TestUserAuth
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-test.ps1 TestChatClientUi
```

Сборка и проверка сетевого стека без GNS (отдельный каталог конфигурации; общий
`vcpkg_installed` переиспользуется только как поставщик Qt/sodium/sqlcipher —
сам GNS при `RedComplex_ENABLE_GNS=OFF` не ищется, не компилируется и не линкуется):

```powershell
$clang = "C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/Llvm/x64/bin/clang-cl.exe"
cmake -B build/x64-Clang-GNSOff -S . -G Ninja -DCMAKE_BUILD_TYPE=Debug `
  -DCMAKE_C_COMPILER="$clang" -DCMAKE_CXX_COMPILER="$clang" `
  -DVCPKG_TARGET_TRIPLET=x64-windows -DRedComplex_ENABLE_GNS=OFF `
  -DVCPKG_INSTALLED_DIR="$PWD/build/x64-Clang-Debug/vcpkg_installed" `
  -DVCPKG_MANIFEST_INSTALL=OFF `
  -DCMAKE_TOOLCHAIN_FILE="D:/proj/vcpkg/scripts/buildsystems/vcpkg.cmake"
cmake --build build/x64-Clang-GNSOff --target TestNet TestTcpTransport TestCollab TestChatRoomSync TestChatClient CollabRoom --parallel
```

Перед ручным `ctest` в отдельном каталоге с внешним `VCPKG_INSTALLED_DIR`
задайте путь к platform plugins и DLL основной сборки:

```powershell
$vcpkgInst = (Resolve-Path 'build/x64-Clang-Debug/vcpkg_installed').Path
$env:QT_PLUGIN_PATH = Join-Path $vcpkgInst 'x64-windows/debug/Qt6/plugins'
$env:PATH = (Join-Path $vcpkgInst 'x64-windows/debug/bin') + ';' + (Resolve-Path 'build/x64-Clang-GNSOff').Path + ';' + $env:PATH
ctest --test-dir build/x64-Clang-GNSOff -R '^(TestNet|TestTcpTransport|TestCollab|TestChatRoomSync|TestChatClient)$' --output-on-failure
```

### Кросс-сборка APK / AAB для Android

На машине с настроенным **официальным Qt for Android kit** (не Qt из vcpkg!) и
совместимыми JDK 17, Android SDK (platform/build-tools/cmdline-tools) и Android
NDK версии, указанной для этого Qt kit в документации Qt:

1. **Не смешивайте два Qt и два manifest.** Корневой `vcpkg.json` содержит
   `qtbase`, `qtsvg`, `qt5compat`, `windeployqt` и `gamenetworkingsockets` — он
   **не меняется** для Windows и **не используется** на Android. Для Android
   создан отдельный не-Qt manifest `android/vcpkg/vcpkg.json` с зависимостями
   `zlib`, `entt`, `libsodium`, `sqlcipher` (feature `json1`), `openssl` и
   `yaml-cpp` (без Qt-портов и GNS).
2. Используйте официальный Qt Android toolchain/initial cache файл из вашего Qt
   kit (`<QtKit>/lib/cmake/Qt6/qt.toolchain.cmake` или Qt Creator Android kit)
   и переключите vcpkg на манифест Android:

   ```powershell
   # Пути — примеры; подставьте свои версии Qt/JDK/SDK/NDK.
   $qtAndroid = "C:/Qt/6.8.3/android_arm64_v8a"   # или установленная у вас версия Qt
   $ndk = "C:/Android/Sdk/ndk/<версия-совместимая-с-Qt>"
   cmake -B build/android-arm64 -S . -G Ninja `
     -DCMAKE_TOOLCHAIN_FILE="$qtAndroid/lib/cmake/Qt6/qt.toolchain.cmake" `
     -DANDROID_ABI=arm64-v8a -DANDROID_SDK_ROOT="C:/Android/Sdk" -DANDROID_NDK_ROOT="$ndk" `
     -DQT_HOST_PATH="<путь к desktop Qt host tools той же версии>" `
     -DVCPKG_TOOLCHAIN_FILE="D:/proj/vcpkg/scripts/buildsystems/vcpkg.cmake" `
     -DVCPKG_CHAINLOAD_TOOLCHAIN_FILE="$qtAndroid/lib/cmake/Qt6/qt.toolchain.cmake" `
     -DVCPKG_TARGET_TRIPLET=arm64-android -DVCPKG_MANIFEST_DIR="$PWD/android/vcpkg" `
     -DVCPKG_MANIFEST_INSTALL=ON -DRedComplex_ENABLE_GNS=OFF
   ```

   Примечание: в проектах с vcpkg + Qt toolchain используется цепочка vcpkg
   toolchain → Qt Android toolchain через `VCPKG_CHAINLOAD_TOOLCHAIN_FILE` (или
   наоборот — Qt toolchain с `CMAKE_PROJECT_INCLUDE` vcpkg; важно, чтобы
   `VCPKG_MANIFEST_DIR` указывал на `android/vcpkg`, а `VCPKG_TARGET_TRIPLET` был
   Android-триплетом, а не `x64-windows`). Для ABI `x86_64` отдельный
   build-каталог с `-DANDROID_ABI=x86_64 -DVCPKG_TARGET_TRIPLET=x64-android`.
   На Android `RedComplex_ENABLE_GNS` уже принудительно `OFF`.

3. **OpenSSL для Qt Network и SQLCipher.** Выбран один согласованный механизм —
   **`QT_ANDROID_EXTRA_LIBS`**, задаваемый в `src/Executable/RedComplexChatAndroid/CMakeLists.txt`
   свойством цели на основе переменной `RedComplex_ANDROID_OPENSSL_DIR` (каталог с
   `libcrypto.so` и `libssl.so` для целевого ABI):
   - Qt Network на Android по умолчанию загружает OpenSSL динамически как `.so` —
     его недостаточно слинковать статически с SQLCipher;
   - положите `libcrypto.so` и `libssl.so` целевого ABI (из сборки OpenSSL для
     Android ABI — например официальный Qt OpenSSL build или vcpkg triplet с
     dynamic linkage для openssl) в каталог и передайте
     `-DRedComplex_ANDROID_OPENSSL_DIR=<путь к каталогу с libcrypto.so/libssl.so>`;
   - CMake свойство `QT_ANDROID_EXTRA_LIBS` автоматически упаковывает обе `.so` в
     `APK` (`lib/arm64-v8a/…`) и задаёт зависимость загрузки нативной `.so`.
     Windows post-build копирование DLL на Android не выполняется (`if(WIN32)`).

4. Сборка APK и AAB через цели Qt (`androiddeployqt` интегрирован в Qt CMake):

   ```powershell
   cmake --build build/android-arm64 --target RedComplexChatAndroid --parallel
   cmake --build build/android-arm64 --target apk --parallel
   # Для AAB (подписанный bundle собирается с Gradle и ключом релиза):
   # в Qt6 target bundle создаётся целью apk с -DQT_ANDROID_GENERATE_AAB=ON либо
   # задачей gradle bundleRelease из сгенерированного каталога android-build.
   ```

   Проверка содержимого APK (после реальной сборки):

   - `lib/arm64-v8a/libRedComplexChatAndroid_arm64-v8a.so` (имя Qt native `.so`
     соответствует шаблону Qt `lib<target>_<abi>.so`), плюс `lib/arm64-v8a/libc++_shared.so`,
     `libssl.so`, `libcrypto.so`;
   - отсутствие `.exe`, `.dll`, `.pdb`, `Launcher*`, `GameNetworkingSockets.dll`,
     OpenGL/graphics DLL; наличие `AndroidManifest.xml` с package
     `ru.hash2000.redcomplex.chat` и правами только `INTERNET` и
     `ACCESS_NETWORK_STATE`.

5. Установка и запуск на эмуляторе/устройстве:

   ```powershell
   adb install -r build/android-arm64/android-build-build/outputs/apk/debug/android-build-build-debug.apk
   # Точный путь APK выводит androiddeployqt в логе цели apk; проще найти:
   Get-ChildItem build/android-arm64 -Recurse -Filter *.apk
   adb shell am start -n ru.hash2000.redcomplex.chat/org.qtproject.qt.android.bindings.QtActivity
   ```

   - На эмуляторе Windows-хост доступен как `10.0.2.2` (`localhost` эмулятора —
     сам телефон!). Сервер `CollabRoom` должен слушать `0.0.0.0`, например
     `--transport tcp --insecure-dev --bind 0.0.0.0 --port 49000` (только для
     явного dev-теста). В `AndroidManifest.xml` стоит защитный production default
     `android:usesCleartextTraffic="false"` — он управляет Java HTTP/стеками, а
     нативный `QTcpSocket` (Qt `QTcpSocket` использует нативные сокеты) флагом
     Java cleartext не блокируется; явный индикатор небезопасного режима в UI
     всё равно показывается всегда.
   - На физическом устройстве указывайте реальный IP сервера в той же Wi-Fi/LAN
     сети и проверяйте firewall Windows для порта `CollabRoom`.

## 9. Что проверено, а что нет (по факту на 2026-12-30)

> Этот раздел обновляется строго по результатам реальных прогонов в текущей
> среде, без заявлений о непроведённых проверках.

- **Проверено на Windows автотестами (host, реальные TCP/TLS сокеты и SQLCipher,
  а также fake gateway/scheduler для управления временем и потерей ACK):**
  - Дополнительно общий мост desktop-пространства проверен целью
    `TestCollabBridge` (`tests/collab/test_collab_bridge.cpp` — **6 passed,
    0 failed**, включая `initTestCase`/`cleanupTestCase`, 4 интеграционных
    сценария за ~19 с) на настоящих TCP/TLS сокетах с pin и `roomPassword`,
    SQLCipher и E2E loopback-сети узла (`CollabNetworkService` +
    `CollabHostService`):
    1) телефон + desktop чат + ноутбук в GNS + история до запуска TCP + гостевой
    запрет входа до одобрения + общий по субъекту лобби-допуск;
    2) два ноутбука с обеими сетями (A и B), телефоны в Wi-Fi каждого и оба
    desktop-чата в одной комнате — 4 источника сообщений видны везде ровно по
    одному разу, автор телефона B остаётся `user:<hash>` телефона;
    3) права `AccessPolicy` владельца для каждого субъекта телефона через мост
    посредника (`canView`/`access-denied`, read-only `canSend=false`), при этом
    все телефоны одобрены в лобби посредника;
    4) 1200 сообщений за офлайн-клиента + многостраничная догрузка после
    перезапуска клиента + перезапуск TCP-сервера с `room.db` (тот же
    `serverPeerId`) без дублей и с живой доставкой новых сообщений.
  - Основные 7 тестовых исполняемых целей: `TestTcpTransport` (19 passed, 0 failed),
    `TestChatRoomSync` (12/12), `TestChatClientStore` (5/5), `TestUserAuth` (7/7),
    `TestChatWidgets` (8/8), `TestChatClient` (23/23 — 21 тестовая функция,
    прогонялся многократно, в т.ч. подряд), `TestChatClientUi` (8/8 — на
    стандартной платформе `windows` и на `offscreen`). Итого 68 новых тестовых
    функций (82 результата с `initTestCase`/`cleanupTestCase`) — **0 failures**.
  - Все сценарии истории/outbox/ACL/pin (1–11) и lifecycle/restart подтверждены
    `TestChatClient` на реальном `CollabRoomServer` с `transport="tcp"` (включая
    TLS с CA `ca1.pem`, неверный CA, неверный пароль комнаты, E2E
    `CollabE2ESession`, миграцию v1→v2, догрузку 1250+ записей ровно один раз,
    перезапуск сервера с `room.db` и обмен между новым `ChatClientSession` и
    старым протокольным клиентом через `CollabNetworkService` на одной комнате).
  - Сборка **без GNS** (`build/x64-Clang-GNSOff`, `RedComplex_ENABLE_GNS=OFF`):
    собраны `RedComplexNet`, `RedComplexCollabNet`, `RedComplexChatClientModule`,
    `CollabRoom` и `CollabRoomServerCore`; 5 целей `TestNet`, `TestTcpTransport`,
    `TestCollab`, `TestChatRoomSync`, `TestChatClient` — **100% pass** (5/5).
    CLI `CollabRoom.exe` в сборке без GNS: `--transport gns` и TCP без сертификата
    дают чистые ошибки с подсказкой, а `--transport tcp --insecure-dev` печатает
    `COLLAB_ROOM_READY`, выдаёт громкое предупреждение и завершается кодом `0` по
    `quit` через stdin.
  - Проверка транзитивного графа `scripts/check-android-graph.ps1` через
    `cmake --graphviz`: строгий вариант (GNS запрещён) на `build/x64-Clang-GNSOff`
    и вариант с `-AllowGns` на основной сборке — оба прошли: в графе
    `RedComplexChatAndroid` нет `RedComplexGraphics`, `RedComplexBoard`,
    `RedComplexInteraction`, `RedComplexDocumentsUI`, `RedComplexCollabModule`,
    `RedComplexUsersModule`, `RedComplexDatabaseModule`, `RedComplexLauncher`,
    `RedComplexCrashHandler`, `Qt6OpenGL*` (на строгом прогоне и GNS). Негативный
    контроль с заведомо запрещённой целью корректно даёт exit 1. У цели
    `RedComplexChatAndroid.exe` на Windows в PE-импортах только Qt Core/Gui/
    Widgets/Network/Core5Compat/Xml (нет `Qt6OpenGL*`), а её запуск на Windows
    smoke-проверен с `.qrc` словарём и стилем (при изолированном
    `REDCOMPLEX_CHAT_DATA_DIR` процесс живёт и создаёт локальные каталоги).
  - Существующие цели и регрессии: `RedComplexLauncher.exe` собирается целью
    `RedComplexLauncher` и линкует `RedComplexGraphics`, `RedComplexBoard` и
    GNS; `TestEngine` (133/133, включая `testLaunchOptions_*`), `TestUiZones`
    (39/39, включая `documentContentDoesNotStretchWindow`), `TestUsers` (12/12),
    `TestCollabWhiteboard` (10/10), `TestNet` (29/29 с GNS) — зелёные.
    Штатный `scripts/run-tests.ps1` на стандартной платформе `windows`: **42 из
    44** исполняемых тестовых целей зелёные. Две упавшие цели упали **только**
    в существующих clipboard-слотах (`TestDatabaseQuery::
    contextMenuKeepsSelectionAndOpensEditor` и `TestCollabNetwork::
    testStickers_RibbonSelectionKeysAndOpenDatabase`) из-за системной ошибки
    Win32 `OpenClipboard` (`OleSetClipboard` COM `0x800401d0
    CLIPBRD_E_CANT_OPEN` — внешняя занятость системного буфера обмена в этой
    среде). На `-Platform offscreen` `TestDatabaseQuery` прошёл целиком (17/17),
    а слот `testStickers_RibbonSelectionKeysAndOpenDatabase` — отдельно (3/3);
    полный `TestCollabNetwork` на `offscreen` при этом не запускается как эталон
    из-за не относящегося к задаче преэкзистинг сбоя контекстного меню
    (`StickerPackDocument::showStickerContextMenu` в другом слоте на платформе
    без native окна). `scripts/run-crash-test.ps1` — **exit 0** (сценарии `seh`,
    `fast-fail`, `stack-overflow` на `RedComplexLauncher.exe` и соседнем
    `RedComplexCrashHandler.exe` прошли). Релизный сценарий также выполнен по факту:
    `scripts/build-release.ps1` — **exit 0** (Release `RedComplexLauncher.exe`
    собран целью `RedComplexLauncher`, проверка зависимостей 86 файлов прошла, ZIP
    создан; выбор `tar` в `package-release.ps1` сделан явным через
    `System32\tar.exe`, чтобы MSYS `tar` при запуске из Git Bash не путал диск
    `D:` с удалённым хостом). ZIP распакован во временный каталог и проверен:
    в корне `RedComplexLauncher.exe`, нет старого `Launcher.exe`, есть
    `RedComplexCrashHandler.exe`, `GameNetworkingSockets.dll`, OpenSSL DLL и
    `Configurations`. Запуск распакованного пакета через `RedComplex.cmd` с
    изолированным временным профилем (`LOCALAPPDATA`/`APPDATA`/
    `REDCOMPLEX_PROFILE_DIR` во временных каталогах) прошёл: конфигурация
    скопирована при первом старте, `RedComplexLauncher.exe` остался жив
    (`Responding=True`, окно `Red Complex (mp)`) и штатно закрылся через
    `CloseMainWindow`.
- **APK / AAB, `androiddeployqt`, эмулятор и физическое Android-устройство в этой
  среде НЕ собраны и НЕ проверялись.** Конкретно отсутствуют инструменты: JDK
  (на машине только JRE `1.8.0_491`), Android SDK, Android NDK, `adb`,
  `sdkmanager`, `androiddeployqt` и Qt for Android kit (проверены PATH,
  `ANDROID_HOME`/`ANDROID_SDK_ROOT`/`ANDROID_NDK_ROOT`/`JAVA_HOME` — переменные
  пусты, распространённые каталоги установки отсутствуют). Скрытая установка
  гигабайтных SDK не производилась. Локально проверено, что Android-ветка CMake
  ограничена `if(ANDROID)`/`if(NOT ANDROID)`, не ссылается на desktop-only цели,
  package/label/permissions/иконка заданы в `AndroidManifest.xml`, а граф цели
  приложения на host не содержит запрещённых библиотек. Весь сценарий ручной
  приёмки на устройстве — в чек-листе раздела 10 ниже.

## 10. Ручной end-to-end чек-лист для окружения с Android toolchain

Для проверки на реальном устройстве/эмуляторе после сборки APK (сервер на Windows
запущен на `0.0.0.0`, в комнате заведены два пользователя с правом `canView` и
`chat.send`):

1. Установить APK (`adb install -r ...`) на эмулятор (`arm64-v8a` образ на
   arm64-хосте или `x86_64` образ на x64-хосте) и запустить `RedComplex Chat`.
2. На Android зарегистрировать пользователя A (сохранить показанную seed-фразу),
   войти; в desktop (`RedComplexLauncher.exe` или тестовом клиенте) войти
   пользователем B в ту же комнату.
   - С эмулятора адрес сервера — `10.0.2.2`, порт сервера; для dev-теста включить
     явный небезопасный индикатор/режим, для production проверить TLS с CA/pin.
3. Подключиться обоим к одной комнате из `catalog-response`. Обменяться текстовыми
   сообщениями в обе стороны: оба видят сообщения ровно один раз, у сервера в
   `room.db` по одной строке на `messageId`.
4. Перевести Android в авиарежим/отключить Wi-Fi, отправить 3–5 текстовых
   сообщений: статус `Offline — исходящие сохранены локально`, счётчик outbox
   растёт, сообщения видны в ленте как локальные. Полностью закрыть и заново
   открыть приложение, войти тем же паролем — локальная история и outbox на месте
   (ключ store из разблокированной идентичности). Включить сеть — после
   reconnect и догрузки outbox отправляется в исходном порядке и очищается
   строго после `chat-ack`, без дублей.
5. Отправить клиентом B более 1000 (например 1200) сообщений, пока Android-клиент
   в фоне/уснул (`Suspended`). Разбудить/вернуть Android в `Active` — клиент
   сразу подключается без ожидания старого backoff и догружает **все** пропущенные
   сообщения через несколько страниц ровно один раз, переходя в `Online`.
6. Сменить сетевой путь к **тому же** серверу (например отключить основной IP
   интерфейса и оставить альтернативный endpoint из списка endpoint того же
   сервера с общей `room.db`): клиент переподключается к альтернативному endpoint,
   проверяет `expectedServerPeerId` и продолжает историю без сброса курсора.
   Затем попытаться направить клиента с тем же pin `serverPeerId` на другой
   независимый сервер с другим ключом — вход в комнату и отправка outbox должны
   быть заблокированы.
7. Проверить портретную и альбомную ориентацию, ширину экрана телефона, открытие
   экранной клавиатуры (строка ввода и последние сообщения остаются видимыми),
   системное увеличение шрифта и отсутствие шрифта Segoe UI, а также отсутствие
   кнопок вложений/стикеров/правки и неработающих кнопок. Убедиться, что в
   `Suspended` (смотреть лог `logcat` по `ChatClientSession`) нет периодических
   попыток соединения.
