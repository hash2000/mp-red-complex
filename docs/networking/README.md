# ADR: сетевой слой и многопользовательские документы

- **Статус:** принято и дополнено. Транспорт (LAN, GNS P2P/ICE/SDR и резервный
  TCP-релей), рукопожатие, совместный текст, CRDT штрихов, сервисы и каталог,
  права, presence, блокировки и авторитет реализованы. Доска синхронизируется
  снимком `BoardReplica`/`board-state`, `BoardView` подключён через
  `CollabWhiteboardDocument`. Чат, медиа, серверные приложения и суперпиры —
  следующие этапы.
- **Дата:** 2026-12-10, дополнение — 2026-12-16.
- **Контекст:** `Launcher` — набор инструментов (документы, чат, доска), отдельно
  будет игра-лутер-шутер с серверами. Первый этап — локальная сеть, P2P без
  выделенного сервера. Нужны текстовый документ с картинками и видео, голосовой
  и видеочат, демонстрация экрана, многопользовательская доска, а также игровой
  обмен (снапшоты, ввод) и будущие серверы.

## Решение

1. **Транспорт — GameNetworkingSockets (GNS) 1.6.1 из vcpkg.** Он даёт
   шифрование, надёжную и ненадёжную доставку, фрагментацию сообщений до 512 КиБ,
   несколько полос (lanes) и P2P через ICE (STUN/TURN) — без собственной
   реализации reliability/криптографии.
2. **Идентичность — `Libs/Identity`.** Ключи Ed25519/X25519 детерминированно
   выводятся из seed-фразы BIP39, публичная карточка подписана, `peerId` —
   отпечаток ключа подписи. Серверы не хранят seed, ключи и карточки и не
   участвуют в проверке личности.
3. **`Libs/Net` — тонкая обёртка над GNS, ничего не знающая о документах,
   медиа и игре.** Только поиск пиров в локальной сети, соединения, каналы,
   рукопожатие с проверкой карточки, keepalive, backpressure и статистика.
4. **`Libs/Collab` — репликация документов** (операции, снапшоты, presence,
   права) поверх каналов `Libs/Net`. Не зависит от `DocumentsUI`, `Engine` и
   `Content`.
5. **`Libs/Media` — захват и кодеки** (голос, камера, экран), поверх каналов
   `Libs/Net`. Появляется на втором этапе.
6. **Документы — как обычные документы `Content`.** Пользователь открывает
   сетевой текстовый документ, доску или звонок командой `documents`; внутри
   `Content/CollabModule` документ связан с репликой `Libs/Collab`. Никакого
   отдельного «сетевого приложения» нет.
7. **Игры и серверы — отдельные цели `src/Games/*` и `src/Servers/*`.**
   Они линкуют `RedComplexNet` (и при необходимости `RedComplexCollab`), но не
   `DocumentsUI` и не `Content`: сервер без GUI, игра со своей логикой.
   Серверы только считают, балансируют подключения и маршрутизируют пиров;
   пользовательские данные через них не проходят.
8. **Первый этап — только локальная сеть:** обнаружение UDP-мультикастом,
   прямое подключение по IP:порт, необязательный пароль комнаты. Интернет
   (ICE, релей, выделенные серверы) — следующий этап, интерфейсы под него уже
   рассчитаны.

## Дополнение к ADR от 2026-12-16: сервисы, роли, приглашения и чат

Ниже зафиксированы решения, принятые после реализации первого этапа Collab.
Они дополняют решения выше и определяют ближайшую дорожную карту.

Состояние на 2026-12-16: транспорт, сервисы/каталог, права, presence,
блокировки, авторитет, снимок доски, **pair-wise E2E v1 и групповой
`roomKey`/ротация**, роли/`all`/аудит, инвайты, TOFU-комната, лимит комнаты и
шифрование `collab.db`, чат v1 и UI гостевой комнаты — в коде. Relay-tree
и медиа остаются следующими пунктами дорожной карты.

UI на 2026-12-17: «Сервисы» — таблица с действиями в строке, «Сервис» —
один документ и права участников через `PropertiesListWidget`, отдельные
документы гостевой комнаты, аудита и чата. Теги документов: `collab`,
`collab-settings`, `collab-shared-doc`; диалог сервиса выбирает только
`collab-shared-doc`.

«Лобби» (`collab-lobby`, бывший «Коридор») показывает все комнаты сервера с глифом,
доступностью, числом участников и списком «кто здесь»; скрытые через
`visibleInLobby` комнаты не отображаются, но уже подключённые участники
остаются. «Выгнать всех» в настройках сервиса исключает всех, кроме
owner/admin/moderator.

Гостевая комната — серверная (`collab-guest-room`, синглтон): в неё попадают
все подключения к серверу; принятый участник получает доступ в лобби.
Настройки сервиса сохраняются отдельной кнопкой в рамке, права — второй
кнопкой вместе с настройками.

### Профильные данные и шифрование

- **`collab.db` — одна база на профиль пользователя, а не на сервис.**
  `path.databases` указывает в `data` профиля, поэтому у авторизованного
  пользователя уже своя база. Отдельные базы на каждый сервис не вводятся:
  это усложняет миграции, бэкапы и открытие документов.
- **`collab.db` должна быть зашифрована** (`encrypted: true`): псевдонимы
  участников, история сервисов, политика и известные пиры — личные данные.
- **Псевдонимы не уходят в сеть.** Они хранятся только локально; в каталог,
  `Hello`, presence и операции передаются `userHash`/`peerId`, но не имя.
- **Профиль `default` не имеет доступа к сети и к encrypted-базам.** Сетевой
  режим требует авторизованного профиля и `currentUserHash`. Проверка должна
  быть и в команде/UI, и в `CollabNetworkService` (защита от обхода).
- Миграция существующих plaintext-баз: создать encrypted-базу, перенести
  данные, проверить, удалить старый файл после бэкапа. Бэкап
  `DatabaseBackupService` копирует уже зашифрованный файл.

**Реализовано 2026-12-16:** `collab.yaml` переведён на `encrypted: true`;
`CollabStorage` при старте распознаёт plaintext-файл, делает SQLCipher-export
в `collab.db.encrypted`, сохраняет исходник как `collab.db.plain.bak` и
подменяет файл. Без профильного ключа база не открывается.

### App-level E2E-шифрование (первый этап)

Шифрование GNS — транспортное. Оно не защищает полезную нагрузку на TCP-рееле
и не даёт сквозной гарантии, если релей или промежуточный узел видит кадры.
Поэтому нужен **отдельный app-level E2E-слой поверх `Libs/Net`**, одинаковый
для GNS и TCP-релея.

**Реализовано 2026-12-16 (1а, pair-wise):**

- фича `collab.e2e.v1` в рукопожатии; при наличии крипто-кодека пир без неё
  отключается с `ProtocolError`;
- `CollabE2E::encode` — конверт `[version][seq][payload]`;
- `CollabNetworkService::send` запечатывает сообщение `Identity::seal` для
  X25519-ключа получателя, а `onMessage` расшифровывает и проверяет
  `seq` через `ReplayGuard`;
- `ReplayGuard` действует в пределах соединения; после переподключения
  последовательность начинается заново; групповая схема добавляет `epoch`
  и меняет ключ при смене состава, поэтому старые сообщения отклоняются;
- сырой `channel()->send` (без E2E) получателем отбрасывается;
- покрыты все исходящие сообщения `CollabHostService` и `CollabService`;
- `collab-diagnostics` показывает режим E2E;
- тесты: подмена шифротекста, повтор `seq`, чужой отправитель, обход через
  сырой канал.

Групповой `roomKey` и ротация при смене состава/эпохи реализованы: хост-
авторитет выдаёт ключ pair-wise, группа идёт XSalsa20-Poly1305, `epoch`
связан с ключом.

Целевая схема:

- после подписанного рукопожатия стороны выводят парный секрет X25519
  (identity card уже содержит X25519-ключ) и используют его для доставки
  сессионного ключа;
- ведущий/комната выдаёт общий `roomKey` каждому участнику, запечатав его
  парным ключом; при смене эпохи, состава или по таймеру ключ ротируется;
- все сервисные сообщения (`catalog`, `access`, `presence`, `lock`,
  `authority`, текст, доска, чат, метаданные вложений) шифруются AEAD
  (AES-256-GCM или ChaCha20-Poly1305) с `serviceId`/`doc`/`epoch`/`seq` в AAD;
- nonce и `seq` защищают от повторов; старые/чужие эпохи отклоняются;
  ключи и расшифрованный буфер затираются после использования;
- релей видит только `peerId`/`appId`, размеры и шифротекст; содержимое
  доступно только участникам комнаты;
- GNS остаётся дополнительным слоем защиты (defense in depth), но не
  единственным.

Обязательный минимум первого этапа:

1. E2E-конверт для всех сообщений Collab и тесты на подмену/повтор/чужого
   отправителя — pair-wise v1 готов.
2. `roomKey` и ротация ключа при изменении состава/эпохи — реализовано.
3. Запрет TCP-релея без E2E для интернета; для доверенной LAN — явный режим.
4. Метрики/диагностика без раскрытия ключей и содержимого.

TLS для `RelayServer` при этом остаётся полезным для метаданных и защиты
транспорта, но **не заменяет E2E**: TLS-терминация на релее всё равно
позволяет ему читать полезную нагрузку.

### Роли и правило `all`

Роль — это набор возможностей, а не одно право. Роли хранятся отдельно от
политики (`collab_roles`), политика хранит права.

| Возможность | owner | admin | moderator | member |
|---|---|---|---|---|
| `access.all.edit` — править общие правила | да | да | нет | нет |
| `service.manage` — сервис, порт, видимость | да | да | нет | нет |
| `member.moderate` — кик, бан, мут | да | да | да | нет |
| `member.invite` — приглашения | да | да | да | нет |
| `authority.manage` — заместители/отказоустойчивость | да | да | нет | нет |
| контент (`board.*`, текст) | по политике | по политике | по политике | по политике |

- **`all` — общие правила сервера.** Их редактируют owner и admin; moderator
  не может, иначе один модератор может открыть или закрыть доступ всей комнате.
- **admin = «преемник».** Может всё, кроме owner-only операций: удаление
  сервиса, смена owner, снятие последнего admin. Это защита от lockout.
- **moderator** начинает с `member.moderate` + `member.invite`; его bundle
  будет уточняться по опыту эксплуатации.
- **admin и authority successor — разные сущности.** Админ управляет правами;
  заместитель поднимает сервис после отказа ведущего. При назначении админа
  нужно предлагать «также сделать заместителем», иначе сервис может остаться
  без живого ведущего.
- Все изменения ролей и `all` пишутся в аудит: кто, когда, что и почему.

**Реализовано 2026-12-16:** миграция `collab_roles`, `ServiceRole` и
capability-функции, `setServiceRole`/`serviceRole`/`serviceRoles`/
`canEditAllRules`/`canModerate`, команды `collab-access action=roles|role`.
Также добавлен журнал `collab_audit`: изменения ролей, `all` и правил доступа
пишутся с актором, действием, целью и временем; команда
`collab-access action=audit`. Пока не включены: проверка ролей в
UI/`BoardView` и автоматическое назначение заместителя при назначении admin.

### Владение и передача

Особой бизнес-логики передачи владения сейчас нет. Owner остаётся owner,
admin — управляющий, а не новый владелец. Модель `authority-transfer`/
`handback` остаётся заделом, но не выводится в UI. Если owner ушёл навсегда,
сервис продолжает работать под admin; owner-поле не меняется.

### Приглашающие ссылки

Ссылка — подписанный capability-токен, а не просто `serviceId` или пароль:

```text
redcomplex://join/v1?service=<id>&host=<endpoint>&token=<base64url>
```

Токен содержит `v`, `sid`, `iat`, `exp`, `jti`, `role`, `maxUses`,
`endpoint`, отпечаток ключа сервиса и подпись ключом identity card
владельца/админа. Правила:

- по умолчанию одноразовая, TTL 15 минут–24 часа;
- для мероприятий — многоразовая с `maxUses` и TTL;
- роль по умолчанию `guest`; права выдаёт политика, а не ссылка;
- отзыв по `jti`, учёт использований и TTL хранятся в `collab_invites`;
- ссылка не содержит пароль комнаты и не заменяет TOFU/политику;
- перед подключением показывать имя сервиса, отпечаток владельца и роль,
  не подключаться автоматически;
- для интернета ссылка может содержать адрес релея/`CollabRoom`, а не IP;
- QR — тот же URL; для веб-фолбэка токен держать во фрагменте (`#`).

**Реализовано 2026-12-16:** `InvitePayload`/`InviteToken` в
`Libs/Collab/invite`, подпись Ed25519 через identity card, проверка карточки,
подписи, срока и роли; таблица `collab_invites`, выпуск/список/отзыв,
`collab-invite`, `redeemInvite` с однократным списанием и тесты на подмену
роли/истёкший токен/повторное использование. Сетевой `invite-redeem`/
`invite-accepted`/`invite-denied` реализован; автоматическое подключение по
ссылке и TOFU-гостевая комната — следующий шаг.

### TOFU и гостевая комната

Режим доверия задаётся на уровне сервиса с серверным дефолтом:

- `open` — новый пользователь сразу получает guest-права (доверенная LAN);
- `guest-room` — по умолчанию: карантин до решения staff;
- `approval` — строгий режим: ничего, пока owner/admin не подтвердит.

Гостевая комната — не обычный сервис с документами, а отдельное минимальное
пространство. Гость видит только её, не получает каталог, снапшоты, доски и
псевдонимы других. Staff видит имя, отпечаток, время и запрос; действия:
«разрешить», «выдать права», «запретить», «игнорировать». «Игнорировать» —
оставить в ожидании с таймаутом; «запретить» — отказ и запись в бан/rate-limit.
Модератор может разрешать/банить, но не менять `all`; админ может и то, и другое.

**Реализовано 2026-12-16:** `ServiceTrustMode` (`open`/`guest-room`/
`approval`) в дескрипторе и миграции; очередь `pendingGuests`, сигналы
`guestRequested`/`guestChanged`, `approveGuest`/`denyGuest`/`setTrustMode`,
команды `collab-access action=trust|guests|approve|deny`. Неизвестный гость
при `guest-room`/`approval` не получает снимки и ждёт решения. Полноценный
отдельный UI гостевой комнаты — следующий шаг.

### Лимиты комнаты и топология

`collab.maxPeers` — это **лимит соединений узла** (2–64, по умолчанию 16), а не
размер комнаты. Размер комнаты задаётся отдельно:

- `service.maxParticipants` в дескрипторе сервиса;
- итоговый лимит хоста — `min(collab.maxPeers, service.maxParticipants)`.

**Реализовано 2026-12-16:** поле `maxParticipants` (2–64, по умолчанию 16),
миграция `max_participants`, проверка при `sync-request` (хост + гости), отказ
`access-denied` с причиной «Комната заполнена». Автопорог `relay-tree` пока не
включён — это следующий шаг.

Ориентиры:

- до 16 — звезда;
- 17–32 — звезда + AOI/коалесинг, только при хорошем канале и LAN;
- больше 24–32 — автоматический `relay-tree`, если есть суперпиры;
- больше 100 или интернет — `Servers/CollabRoom`, а не P2P-звезда;
- больше 64 — P2P-звезда не рассматривается.

Переключение `star → relay-tree` — автоматическое, с гистерезисом (вверх на 24,
вниз на 16), по числу пиров, отдаче, CPU и потерям. `CollabRoom` — отдельный
headless-узел с хорошим каналом, ведущий или чистый ретранслятор.

### Порты: мультиплексирование и `dedicated`

По умолчанию — **мультиплексирование**: один GNS-порт, внутри каналы по
сервису/документу. Это один порт для NAT/файрвола, одно обнаружение и один
набор ключей, проще мобильные сети и перенос сервиса.

`dedicated`-порт (отдельный UDP-порт на сервис) — только opt-in:
отдельный QoS/firewall/проброс, публичный сервис отдельно от личного, аудит.
Минусы: расход портов, больше сокетов и маяков, сложнее discovery, больше
поверхность для сканирования. Это не граница безопасности на том же хосте.

### Суперпиры

- По умолчанию — автоматический выбор по RTT, отдаче, потерям, CPU и
  стабильности; `K ≈ ceil(sqrt(N))`, sticky-выбор, fallback при отказе.
- Ручное назначение — только для долгоживущих сессий и только админам.
  Для этого нужен документ «Пиры» с текущими и подключавшимися пирами.
- Короткие сессии (2–5 человек или много людей) — только автоматика, без
  дашборда и без сбора истории.
- Сбор метрик включается для долгой сессии или диагностики.
- `relay-tree` требует прямых соединений клиентов с суперпирами (NAT
  traversal/релей); текущая звезда этого не умеет — это отдельный этап.

### Чат, история, медиа и стикеры

- **Chat v1** — host-relayed в живой сессии, подписанные сообщения
  `(author, seq, hash)`, локальная зашифрованная история. Этого достаточно
  для первого запуска.
- **История** — в отдельной зашифрованной базе типа `collab_chat` (файл на чат);
  глобальные квоты `chat.history.maxBytes`, `chat.media.maxBytes`,
  `chat.media.cacheDays`, `chat.attachment.maxBytes` зарегистрированы в
  `SystemOptionsRegistry`. UI показывает не больше 1000 последних
  сообщений и подгружает более старые страницы только по прокрутке вглубь
  (см. «UI чата» ниже).
- **Медиа (реализовано 2026-12-25; незашифрованное с 2026-12-25)** — отдельный
  тип базы `collab_media` (`data/collab_media.db` по умолчанию, `encrypted: false`,
  таблица `media_items`), НЕ в `collab.db`. Хранилище не шифруется: стикер-паки и
  вложения доступны в любом профиле, включая открытый `default` без входа и ключа.
  Флаг `encrypted` синхронизируется из эталонного описания типа в `BootstrapManager`
  (иначе старая копия yaml в профиле оставляла бы старое `encrypted: true`). Если
  на диске остался SQLCipher-файл прошлой версии, `CollabMediaStore` при первом
  обращении переводит его в plaintext через `sqlcipher_export` (с резервной копией
  `.encrypted.bak`), а без ключа откладывает старый файл в `.encrypted.bak` и
  создаёт новую незашифрованную базу. Реализация —
  `CollabMediaStore` (`storage/collab_media_store.*`): content-addressed
  ключ `sha256` (hex), дедупликация, проверка предела одного вложения
  (`chat.attachment.maxBytes`), квота объёма `chat.media.maxBytes` и срок
  `chat.media.cacheDays`, LRU-вытеснение по `last_used_at`. Только если соединение
  с БД недоступно совсем, объекты сеанса живут в памяти (с предупреждением через
  `printWarning`). Имя алиаса БД настраивается параметром `chat.media.dbAlias`,
  авто-запрос недостающих вложений — булевым `chat.media.autoDownload`.
- **Медиа в сообщении** — в markdown вставляется ссылка `media:<sha256>`
  (`![alt](media:...)` для картинки/gif и `!video[alt](media:...)` на отдельной
  строке для видео), а не путь к локальному файлу. Лента получает байты через
  `BlockContext::media` и рисует саму картинку (`QPixmap`/`QMovie` для gif);
  видео показывается карточкой с кнопкой «Открыть видео», которая по клику
  материализует байты во временный файл с безопасным расширением по mime и
  открывает его системным проигрывателем (`BlockContext::openMedia`).
- **Передача медиа по сети (реализовано 2026-12-25)** — конверты v1
  `media-request` (по хешу) и `media-chunk` (`hash`, `mime`, `size`, `index`,
  `count`, base64-чанк по 32 КиБ): отправка на канале `assets` (id 2,
  `Reliable`, maxPayload 64 КиБ, добавлен в план каналов узла) с fallback на
  канал `control` (0), если канал 2 не согласован; весь трафик проходит через
  `CollabNetworkService::send` с app-level E2E. Получатель собирает чанки с
  TTL 120 с, проверяет итоговый размер и сверяет `sha256` собранных байтов с
  заявленным `hash` — несовпадение отбрасывается. Мелкие статичные картинки
  (≤ 512 КиБ, кроме gif) пушатся сразу при отправке сообщения и вместе со
  снимком истории (`sendChatHistory`, бюджет 8 МиБ); **видео и gif целиком
  без запроса не передаются** — только по `media-request` (авто-запрос при
  отрисовке картинки/стикера либо явный запрос при открытии видео при
  `chat.media.autoDownload`). Вложения исполняются только системным
  обработчиком по явному клику.
- **Стикер-паки (реализовано 2026-12-25)**: одна БД типа `stickers`
  (общий `<path.profile>/data/stickers.db`, `encrypted: false` — паки
  разделяемый контент, общие для всех пользователей и доступные до входа)
  с таблицами `packs`/`stickers`; сами картинки лежат в
  `CollabMediaStore` по `media_hash`. Токен стикера в тексте — `:имяПака/имя:`.
  Пак экспортируется в ZIP (`pack.json` + `media/<hash>.<ext>`, метод store,
  CRC32 zlib) и импортируется обратно (методы store и deflate) с дедупликацией
  медиа по хешу (`storage/zip_archive.*`). Реализация —
  `StickerPackService` (`services/sticker_pack_service.*`), документ
  создания/редактирования — `StickerPackDocument` (`xtype collab-sticker-pack`,
  класс `Content.Collab.StickerPackDocument`, иконка `🧩`). Отдельная БД на пак
  возможна позже, UI-документ разницу скрывает.
- **Интерактивные сообщения** — `ChatMessage` несёт `kind` (`text`/`media`) и
  `attachments[]` (`{ hash, mime, size, width, height, durationMs }` плюс
  поле `name` для медиа стикеров `пак/имя`); `kind`/`attachments`/`color`
  сохраняются в `ChatJournal` и передаются по сети. Стикеры, пришедшие от
  пира без локального пака, отображаются через `hash` из `attachments`
  сообщения (кеш `remoteStickerHashes` в `CollabChatWidget`).
- **Gossip-чат** — отдельный эксперимент после chat v1: подписанные сообщения,
  дедупликация, анти-энтропия, локальная история. Для модерируемых комнат
  остаётся host/room, потому что в gossip нет авторитета для банов.

### UI чата

Показ истории — общая библиотека ленты `Libs/Feed` (см. [ленту](../feed/README.md)),
как доска в `Libs/Board`: виджет, модели, карточки и абстрактное хранилище не
знают о сети, а связь с `CollabHostService` и сборка сообщения остаются в
`Content/CollabModule`. Чат — лишь один из потребителей ленты.

| Что | Где | |
|---|---|---|
| `View` (прокручиваемый список записей) | `Libs/Feed/feed/feed_view.*` | лента |
| `Model` (глубина, страницы, порядок) | `Libs/Feed/model/feed_model.*` | лента |
| `IFeedStorage` (контракт хранилища) | `Libs/Feed/storage/feed_storage.h` | лента |
| `Card`/`Entry`/`CardStyle` (типы и оформление) | `Libs/Feed/feed/feed_types.h` | лента |
| `Markdown::parse` (markdown в блоки) | `Libs/Engine/scripting/parser/markdown/` | движок |
| `IFeedCardFormat` / `MarkdownCardFormat` (формат данных карточки наружу) | `Libs/Feed/formats/` (`feed_card_format.h`, `markdown/markdown_card_format.h`) | лента |
| `ChatWidget` (лента + строка ввода) | `Content/CollabModule/chat/chat_widget.*` | модуль |
| `ChatInput` (многострочная строка ввода) | `Content/CollabModule/chat/chat_input.*` | модуль |
| `ChatFeedView` (лента сообщений) | `Content/CollabModule/chat/chat_feed_view.*` | модуль |
| `buildEntry` (сообщение → шапка + тело) | `Content/CollabModule/chat/chat_entry_builder.*` | модуль |
| `CollabChatStorage` (журнал базы) | `Content/CollabModule/storage/collab_chat_storage.*` | модуль |
| `CollabChatWidget` (сеть и тема) | `Content/CollabModule/widgets/collab_chat_widget.*` | модуль |
| `CollabChatDocument` (документ `collab-chat`) | `Content/CollabModule/documents/collab_chat_document.*` | модуль |

- **Порядок.** История рисуется снизу вверх: новые сообщения ближе к строке
  ввода. В модели порядок обратный — от старых к новым, чтобы ограничение
  глубины отбрасывало начало.
- **Глубина.** `CollabChatStorage::kHistoryLimit` = 1000 сообщений.
  `Feed::Model` грузит страницу (`pageSize`) сразу при `reload()` и
  `loadOlder()` только когда лента сообщила `reachedStart`; пока история не
  закончилась, прокрутка вглубь добавляет предыдущую страницу.
- **Строка ввода.** `PagedTextEditor` с подсветкой markdown: без
  автоформатирования, с переносом строк, без подсветки блока и курсора,
  без номеров строк. Высота — одна строка, растёт по числу строк до предела.
  Enter отправляет сообщение, Shift+Enter и Ctrl+Enter переносят строку:
  редактор вставляет строку сам, а отправку решает строка ввода.
  Меню «＋» содержит «Изображение…», «Видео…», «Эмодзи и стикеры», «Вставить»,
  «Редактировать» и «Очистить». Медиафайлы вставляются и перетаскиванием (DnD
  поддерживаемых файлов картинок и видео в редактор или на viewport), картинка
  из буфера — по `Ctrl+V`/`Shift+Insert` и пунктом «Вставить» контекстного
  меню редактора (пункт активен и при картинке без текста в буфере). Кнопка
  `😊` рядом с полем открывает пикер с вкладками «Эмодзи» (вставляются
  unicode-символы в позицию курсора) и «Стикеры» (выбор пака и вставка токена
  `:пак/имя:`). Сам `ChatInput` не знает про БД и сеть: импорт выполняют
  обработчики `FileMediaHandler`/`ClipboardImageHandler`, которые подключает
  `CollabChatWidget` через `CollabMediaStore` и возвращают markdown со
  ссылкой `media:<sha256>`.
- **Цвета участников.** Ведущий назначает участнику номер в палитре темы при
  первом сообщении и хранит его в `collab_participant_colors` (база `collab`),
  поэтому после переподключения цвет тот же. Гость не выбирает номер сам —
  иначе он разошёлся бы с профилем узла. Сообщение без номера (старое или
  чужое) получает цвет по хешу автора. Палитра и цвета пузырей — в
  `chat.yaml` (`participantColors`, `ownBubble`, `otherBubble`, `ownAccent`).
- **Глиф-меню.** Кнопка слева от строки ввода открывает меню вверх;
  «Редактировать» открывает документ `text-editor` с теми же параметрами, но
  с линейкой номеров строк. Текст правится в общем буфере контекста `data`
  (`text/markdown`, контракт `buffer-editor`), язык подсветки `markdown`
  передаётся переменной `language`, а после сохранения текст возвращается
  в строку ввода.
- **Элементы сообщения.** Сообщение собирается `buildEntry`: сначала карточка
  шапки (время и ник), затем карточка тела. Тело — блоки markdown сверху
  вниз: текст (жирный, курсив, зачёркнутый, подчёркнутый, цвет), заголовки,
  списки (маркированные, нумерованные, вложенные деревом, чек-листы),
  таблица, блок кода в `PagedTextEditor` (read-only, перенос, номера строк),
  картинка (`media:<hash>` через `BlockContext::media`, масштабирование под
  ширину без обрезки), gif, видео-карточка `VideoBlock` (`!video[...](...)`) и
  стикер `:пак/имя:` или `:имя:`. Стикер-паки — одна база типа `stickers` на
  все паки.
- **Тема.** Оформление чата — `assets/themes/<тема>/chat.yaml` (`chat.colors`
  и `chat.metrics`), содержимое карточек — соседний `feed.yaml`; если его нет,
  цвета блоков берутся у чата. Отсутствующие ключи берутся из тёмной темы по
  умолчанию.
  Карточка по умолчанию прозрачна и обведена тонкой линией (`bubbleBorder`,
  `bubbleBorderWidth`); заливку возвращает `bubbleFilled` (тогда
  `ownBubble`/`otherBubble`) или явный `bubbleBackground`. Шапка карточки
  оформляется отдельно: `headerBackground`, `headerBorder` / `headerBorderWidth`
  (линия-разделитель снизу) и `headerStripeWidth` — утолщённая полоса цвета
  автора по левому краю (`headerPadding` — её отступ).
  **Секция `chat.cards`** настраивает шапку и тело по сторонам и важнее
  плоских ключей выше: у `cards.bubble` и `cards.header` задаются `filled`,
  `background` / `ownBackground` / `otherBackground` (заливка своих и чужих
  сообщений), `borders.{top,bottom,left,right}` с полями `enabled`, `color`,
  `width`, `style` (`solid`, `dash`, `dot`, `dashdot`, `dashdotdot`, `none`),
  `startInset`/`endInset`, а также свои `padding` и `radius`; сторона
  сокращается до `bottom: false` или `bottom: "#3c3c3c"`, цвет `accent`
  берёт цвет участника. Выключенная сторона не рисуется вовсе — тема может
  оставить карточке только нижнюю линию. Незаданная сторона берёт старое
  значение `bubbleBorder`/`headerBorder` и его толщину, поэтому прежние
  `chat.yaml` работают без правок. Чтение секции — `ChatTheme::ChatLine` и
  `ChatTheme::ChatCard` в `src/Content/CollabModule/chat/chat_theme.h`,
  линии рисует `Feed::CardWidget` (`BorderLine::pen`).
- **Раскладка ленты.** Высота записи зависит от ширины (заголовки h1–h6,
  перенос текста, блоки кода, кадры gif), поэтому `Feed::View` пересчитывает
  раскладку отложенно по показу, смене размера области и сигналу
  `heightChanged` блока. Если лента стояла в конце (`isPinnedToEnd()`), она
  остаётся в конце и после пересчёта.
- **Тема ленты.** Содержимое карточек (текст, код, таблицы, списки, маркеры) —
  `feed.yaml`; рамки, заливка и отступы карточки — `chat.yaml`, потому что их
  задаёт потребитель ленты.

### Стикер-паки

- Все паки лежат в одной БД типа `stickers` (`packs` + `stickers`), картинки — в
  общем медиа-хранилище `collab_media` по `media_hash`. В текст стикер
  вставляется токеном `:имяПака/имя:` (одиночный `:имя:` тоже поддерживается),
  картинку рисует `StickerProvider` ленты через `stickerPixmap`. Если пак не
  установлен локально, `CollabChatWidget` берёт хеш картинки из поля `name`
  в `attachments` сообщения; пока байт нет в кеше, виден текст `:имя:`, а после
  сигнала `mediaAvailable` лента перерисовывается с картинкой.
- Документ `StickerPackDocument` (`xtype collab-sticker-pack`) работает через
  `DocumentRibbon`: «Новый пак» (диалог параметров пака), «Открыть» (любая файловая
  база типа `stickers` или стандартная через меню), «Сохранить», комбо паков открытой
  базы; группа «Стикеры» — «Добавить» (меню «Добавить…»), «Вставить» (меню «Вставить из буфера»),
  «Удалить»; группа «Обмен» — «Экспорт» (выделенные стикеры, а при пустом выделении все) и
  «Импорт». Базы типа `stickers` не шифруются. Чат всегда читает стандартную базу `stickers`:
  документ держит собственный `StickerPackService` с путём открытого файла.
  Правки накапливаются в рабочей модели до `save()` и ставят `modified`: закрытие изменённого
  документа предлагает сохранить через `maybeClose()`. Выделение — Ctrl или рамка мыши,
  удаление — Del, Backspace, Ctrl+X (вырезание в буфер) или контекстное меню; переименование
  стикера — диалогом по двойному щелчку мыши, пункту «Переименовать» контекстного меню или
  кнопке «Переименовать» группы «Стикеры» риббона (`RenameStickerDialog`, правка в рабочей
  модели до сохранения). Вставка — Ctrl+V,
  Shift+Insert или меню «Вставить» / «Вставить…» (диалог файлов). Предупреждения и информация
  выводятся через `controller->print*`. Превью после перезапуска/входа подгружаются повторно
  по `mediaAvailable`, `openDatabasesChanged`, `showEvent` и отложенным таймерам.
  Открывается из пикера стикеров кнопкой «Стикер-паки…» или командой
  `documents action=create, target=collab-sticker-pack` (необязательно `sticker.pack=<id>`).

### Дорожная карта

**Сейчас, до активного сетевого запуска:**

1. App-level E2E: **1а pair-wise v1** (парный X25519, `seq`, replay,
   покрытие всех сообщений) — реализовано; **1б `roomKey`/AEAD/ротация**
   реализовано: хост-авторитет выдаёт ключ pair-wise, группа идёт
   XSalsa20-Poly1305 с `epoch`/`channel`/`seq`; при подключении/отключении
   пира ключ и эпоха меняются, старые сообщения отклоняются.
2. `collab.db → encrypted: true`, SQLCipher-миграция plaintext-файла, запрет
   `default` на сеть — реализовано.
3. Роли owner/admin/moderator/member/guest, таблица ролей, аудит; `all` —
   owner/admin; moderator без `all`.
4. Инвайт-ссылка v1: подпись, TTL, одноразовость, отзыв.
5. TOFU-режимы и гостевая комната; по умолчанию `guest-room`.
6. Разделить `collab.maxPeers` и `service.maxParticipants`, зафиксировать
   пороги в документации.

**Следующий этап:**

7. Автоматический `relay-tree` и метрики; ручной дашборд только для долгих
   сессий.
8. Chat v1: host-relayed, локальная зашифрованная история — реализовано;
   медиа-хранилище `collab_media` с квотами, передачей медиа чанками с проверкой
   `sha256` и вставкой картинки/видео в чат — реализовано (2026-12-25).
9. Стикер-паки как документ/БД — реализовано (2026-12-25): тип БД `stickers`,
   сервис `StickerPackService` с ZIP-экспортом/импортом, документ
   `StickerPackDocument` (`collab-sticker-pack`) и кнопка эмодзи/стикеров в чате.

**Позже / эксперименты:**

10. `CollabRoom` и интернет-режим.
11. Gossip-чат.
12. LOD курсоров при уменьшении доски.
13. `dedicated`-порт как opt-in.

## Контекст и силы

- Приложение на C++20/Qt6, Windows-first (clang-cl, vcpkg). Сборка статическая,
  зависимости ставятся через vcpkg.
- `Libs/Net` не должен тянуть `DocumentsUI`, `Engine` или `Content`: его будут
  использовать и GUI-приложение, и headless-сервер, и игра.
- Медиа (голос/видео/экран) требует ненадёжной доставки с малыми задержками;
  документы — надёжной упорядоченной; игра — и того, и другого.
- GNS уже проверен в индустрии, vcpkg-порт `gamenetworkingsockets` 1.6.1
  (зависимости: `openssl`, `protobuf`; фича `ice` — STUN/TURN).
- Альтернативы (см. ниже) либо не дают нужного, либо тянут слишком много.

## Границы `Libs/Net`

| Входит в `Libs/Net` | Не входит |
|---|---|
| Обнаружение пиров в LAN (мультикаст-маяк) | Поиск в интернете, matchmaking, лобби |
| Соединение/разъединение, идентичность пира | Аккаунты, профили пользователей, токены |
| Логические каналы, надёжность, фрагментация | Семантика документов, CRDT/OT, права |
| Рукопожатие, версии протокола, пароль комнаты | Кодеки, захват экрана, jitter buffer |
| Проверка карточки идентичности (через `Libs/Identity`) | Вывод ключей из seed и их хранение (это `Libs/Identity` и профиль) |
| Шифрование и аутентификация канала (GNS + подпись) | Хранение контактов и TOFU-решений |
| Keepalive, RTT, backpressure, статистика | Метрики бизнес-логики |
| Интеграция с `Libs/Diag` (счётчики `redcomplex.net.*`) | UI, консольные команды, документы |

Зависимости библиотеки:

```text
Qt6::Core, Qt6::Network (адреса, таймеры, мультикаст)
GameNetworkingSockets (vcpkg, ICE)
OpenSSL (транзитивно через GNS)
RedComplexIdentity (карточка, подпись, отпечаток ключа)
RedComplexDiag (планируется: метрики redcomplex.net.*)
```

Метрики транспорта (планируются через `Libs/Diag`): `redcomplex.net.rtt_ms`,
`redcomplex.net.bytes_sent`, `redcomplex.net.bytes_received`,
`redcomplex.net.messages_dropped`, `redcomplex.net.peers`.

Правила:

- Никаких `QWidget`, `DocumentsUI`, `Engine`, `Resources`, `Content`.
- Публичные заголовки — только интерфейсы и типы значений; реализация GNS — в
  `gns/` и не протекает наружу (в заголовках нет `steam/...`).
- Колбэки вызываются в сетевом потоке `Libs/Net`; потребитель обязан
  маршалить в свой поток (в GUI — через `QMetaObject::invokeMethod`).
- `send` потокобезопасен и неблокирующий; копирует полезную нагрузку.
- Один экземпляр транспорта на процесс; создаётся фабрикой
  `createPeerTransport()`; в тестах подменяется `FakePeerTransport`.

## Контракт

### Типы

```cpp
// Libs/Net/net_types.h
using PeerId = QByteArray;      // 16 байт отпечатка ключа подписи, hex
using ChannelId = quint16;

enum class PeerRole { Host, Guest };

enum class Reliability {
	Unreliable,          // как есть; потеря — норма
	UnreliableOrdered,   // порядок в пределах канала, потери допустимы
	Reliable,            // доставка, порядок не гарантирован
	ReliableOrdered,     // доставка и порядок
};

enum class SendStatus {
	Ok,
	Backpressure,   // очередь переполнена, повторите позже
	TooLarge,       // больше maxPayloadBytes канала
	ChannelClosed,
	PeerGone,
};

enum class DisconnectReason {
	LocalRequest,
	RemoteRequest,
	Timeout,
	HandshakeFailed,
	TransportError,
	ProtocolError,
};

struct PeerInfo {
	PeerId id;
	QString displayName;
	QHostAddress address;
	quint16 port = 0;
	QByteArray appId;
	QString version;
};

struct ChannelSpec {
	ChannelId id = 0;
	QString name;
	Reliability defaultReliability = Reliability::ReliableOrdered;
	quint32 maxPayloadBytes = 256 * 1024;
};

struct TransportConfig {
	QByteArray appId;              // "redcomplex.tools" | "redcomplex.game.looter"
	QString displayName;
	quint16 listenPort = 0;        // 0 — выбрать свободный
	bool lanDiscovery = true;
	QHostAddress discoveryGroup;   // по умолчанию 239.255.77.77
	quint16 discoveryPort = 48610;
	int discoveryIntervalMs = 2000;
	int discoveryTimeoutMs = 6000;

	// Интернет.
	bool enableP2P = false;        // GNS ConnectP2P + P2P-listen
	quint16 p2pVirtualPort = 0;
	QHostAddress relayAddress;     // TCP-релей, 0 — выключен
	quint16 relayPort = 0;

	QByteArray roomPassword;       // пусто — без пароля комнаты
	QVector<ChannelSpec> channels;
	quint32 maxPeers = 16;

	// Идентичность: публичная карточка и подпись транскрипта ключом
	// пользователя (ключи остаются в Libs/Identity / UsersService).
	IdentityCard identity;
	std::function<QByteArray(const QByteArray&)> signTranscript;
};

struct PeerSessionInfo {
	PeerId id;
	QString displayName;
	PeerRole role = PeerRole::Guest;
	QStringList features;          // пересечение возможностей
	qint64 rttMs = 0;
	qint64 connectedAtMs = 0;
};

struct TransportStats {
	qint64 bytesSent = 0;
	qint64 bytesReceived = 0;
	qint64 messagesSent = 0;
	qint64 messagesReceived = 0;
	qint64 messagesDropped = 0;
	int peers = 0;
};

struct ChannelStats {
	qint64 messagesSent = 0;
	qint64 messagesReceived = 0;
	qint64 bytesSent = 0;
	qint64 bytesReceived = 0;
	qint64 messagesDropped = 0;
	QString lastError;
};
```

### `IPeerTransport`

```cpp
class IPeerTransportListener;
class IPeerChannel;

class IPeerTransport {
public:
	virtual ~IPeerTransport() = default;

	virtual bool start(const TransportConfig& config) = 0;
	virtual void stop() = 0;
	virtual bool isRunning() const = 0;
	/// Фактический порт прослушивания узла; 0 — не слушает или неизвестен.
	virtual quint16 localPort() const = 0;
	virtual PeerId localPeerId() const = 0;

	// Обнаружение в локальной сети.
	virtual void setLanDiscoveryEnabled(bool enabled) = 0;
	virtual QVector<PeerInfo> discoveredPeers() const = 0;

	// Соединения. Для LAN — прямой адрес; для интернета позже появится
	// connectToPeer(identity) с сигналингом/ICE.
	virtual bool connectTo(const PeerInfo& peer,
		const QString& roomPassword = {}) = 0;
	virtual void disconnect(const PeerId& peer, DisconnectReason reason) = 0;
	virtual QVector<PeerSessionInfo> peers() const = 0;

	// Каналы открываются после рукопожатия по согласованному плану.
	virtual IPeerChannel* channel(const PeerId& peer, ChannelId id) = 0;
	virtual const IPeerChannel* channel(const PeerId& peer, ChannelId id) const = 0;

	virtual void setListener(IPeerTransportListener* listener) = 0;
	virtual TransportStats stats() const = 0;
};
```

### `IPeerChannel`

```cpp
class IPeerChannel {
public:
	virtual ~IPeerChannel() = default;

	virtual ChannelId id() const = 0;
	virtual QString name() const = 0;
	virtual bool isOpen() const = 0;

	// Неблокирующая отправка. payload копируется.
	virtual SendStatus send(const QByteArray& payload,
		Reliability reliability) = 0;
	virtual SendStatus send(const QByteArray& payload) = 0; // defaultReliability

	// Байты, ждущие отправки: для backpressure и адаптивного битрейта.
	virtual qint64 pendingBytes() const = 0;
	// Ограничение полезной нагрузки, согласованное в рукопожатии.
	virtual quint32 maxPayloadBytes() const = 0;

	virtual ChannelStats stats() const = 0;
};
```

`ChannelStats`: `messagesSent`, `messagesReceived`, `bytesSent`,
`bytesReceived`, `messagesDropped`, `lastError` (поля — в `net_types.h` выше).

### Слушатель

```cpp
class IPeerTransportListener {
public:
	virtual ~IPeerTransportListener() = default;

	virtual void onPeerDiscovered(const PeerInfo& peer) { Q_UNUSED(peer); }
	virtual void onPeerLost(const PeerId& peer) { Q_UNUSED(peer); }
	virtual void onPeerConnected(const PeerSessionInfo& session) { Q_UNUSED(session); }
	virtual void onPeerDisconnected(const PeerId& peer, DisconnectReason reason) {
		Q_UNUSED(peer); Q_UNUSED(reason);
	}
	virtual void onChannelOpened(const PeerId& peer, const ChannelSpec& channel) {
		Q_UNUSED(peer); Q_UNUSED(channel);
	}
	virtual void onMessage(const PeerId& peer, ChannelId channel,
		const QByteArray& payload) = 0;
	virtual void onTransportError(const QString& context, const QString& message) {
		Q_UNUSED(context); Q_UNUSED(message);
	}
};
```

Правила контракта:

- `start` идемпотентен: повторный вызов возвращает `true`, если уже запущен.
- `connectTo` асинхронен: результат приходит в `onPeerConnected` или
  `onPeerDisconnected` (`HandshakeFailed`/`TransportError`).
- `disconnect` идемпотентен; после `onPeerDisconnected` каналы пира считаются
  закрытыми, указатели `IPeerChannel*` недействительны.
- `channel()` возвращает `nullptr` для незапущенного пира, неизвестного канала
  или до завершения рукопожатия. Указатель живёт до разъединения пира.
- `onMessage` вызывается в сетевом потоке; полезная нагрузка — ровно то, что
  отправил `send`, без заголовков транспорта.
- `send` при `Backpressure` не ставит в очередь: вызывающий сам решает
  (подождать, отбросить кадр, снизить битрейт).
- Максимальный размер сообщения — `min(maxPayloadBytes канала,
  512 КиБ)` (ограничение GNS); больше — `TooLarge`.

### Каналы

| Id | Имя | Надёжность по умолчанию | Назначение |
|----|-----|--------------------------|------------|
| 0 | `control` | `ReliableOrdered` | рукопожатие, ping, presence, ошибки |
| 1 | `document` | `ReliableOrdered` | операции и снапшоты документов |
| 2 | `assets` | `Reliable` | картинки, видеофайлы, вложения (чанки) |
| 3 | `voice` | `Unreliable` | кадры Opus |
| 4 | `video` | `Unreliable` | кадры камеры (ключевые — надёжно) |
| 5 | `screen` | `Unreliable` | кадры экрана (ключевые — надёжно) |
| 6 | `game` | `Unreliable` | снапшоты, ввод игры |
| 7 | `presence` | `Unreliable` | курсоры, набор текста, «кто где» |

Канал `control` (0) существует всегда и не требует согласования — по нему идёт
рукопожатие; остальные каналы открываются после `HelloAck`. Каналы
`document`/`assets` использует приложение инструментов, `game` — игра;
неиспользуемые каналы не открываются. Игра и инструменты не соединяются:
разные `appId` отвергаются рукопожатием.

## Формат рукопожатия

```text
A → B: GNS: подключение по IP:порт
A → B: control: Hello      (карточка, подпись, nonce, версия, каналы, auth)
B → A: control: HelloAck    (карточка, подпись, nonce, согласованный план)
A ↔ B: открыты каналы плана; control: Ping каждые 2 с
```

Рукопожатие идёт поверх GNS-сообщений канала `control` (`ReliableOrdered`),
после того как GNS сообщил `Connected`. Каждое сообщение — кадр:

| Смещение | Размер | Поле |
|----------|--------|------|
| 0 | 4 | magic `RCN1` |
| 4 | 2 | major, `uint16` little-endian |
| 6 | 2 | minor, `uint16` little-endian |
| 8 | 1 | тип: `1` Hello, `2` HelloAck, `3` Error, `4` Ping, `5` Pong, `6` Bye |
| 9 | 1 | флаги: бит 0 — тело в JSON; остальные биты зарезервированы и в v1 равны 0 |
| 10 | 4 | длина тела, `uint32` little-endian |
| 14 | N | тело (JSON UTF-8), не больше 64 КиБ |

Тип `7` — `ChannelData`: тело канала, а не JSON. Формат тела:
`[channel u16 LE][reliability u8][flags u8][payload]`. Кадры данных идут только
после успешного рукопожатия; `payload.size()` не больше согласованного
`maxPayload` канала.

`Hello` отправляет инициатор; `HelloAck` — принимающий; до `HelloAck` другие
каналы не открываются. Тело `Hello`:

```json
{
	"protocol": { "major": 1, "minor": 3 },
	"appId": "redcomplex.tools",
	"appVersion": "0.4.0",
	"peerId": "5c3f0e5b9d2a4c2f8b1d8f0a1e2b3c4d",
	"sessionId": "0f8e7d6c5b4a39281706f5e4d3c2b1a0",
	"displayName": "Анна",
	"role": "host",
	"nonce": "0pX6...b64url",
	"identity": {
		"version": 1,
		"userHash": "6edf...d61a",
		"displayName": "Анна",
		"signPublicKey": "sFi-...z0k",
		"boxPublicKey": "RFJP...uUo",
		"issuedAtMs": 1796913707020,
		"signature": "4GKg...RnAw"
	},
	"features": [ "doc.text", "doc.whiteboard", "doc.chat",
		"media.voice", "media.video", "media.screen" ],
	"channels": [
		{ "id": 0, "name": "control", "reliability": "reliable-ordered",
			"maxPayload": 65536 },
		{ "id": 1, "name": "document", "reliability": "reliable-ordered",
			"maxPayload": 262144 },
		{ "id": 2, "name": "assets", "reliability": "reliable",
			"maxPayload": 262144 }
	],
	"capabilities": {
		"codecs": [ "opus", "vp8" ],
		"maxSendRateKbps": 4000,
		"screens": 1
	},
	"signature": "kL9...b64url",
	"auth": { "type": "none" },
	"resume": ""
}
```

- `peerId` — отпечаток `identity.signPublicKey` (16 байт BLAKE2b, hex),
  проверяется по карточке.
- `signature` — Ed25519 по `helloTranscript` (ниже), доказывает владение
  ключом подписи.
- `auth` — необязательный пароль комнаты; `type` = `none` или
  `room-password` с `mac`.
- `identity` — публичная карточка из `Libs/Identity`; секретов в ней нет.

`HelloAck` — та же структура; значимые отличия:

```json
{
	"accepted": { "major": 1, "minor": 3 },
	"peerId": "9a8b...",
	"sessionId": "0f8e...",
	"role": "guest",
	"nonce": "7aQ1...b64url",
	"identity": {
		"version": 1,
		"userHash": "9a8b...",
		"displayName": "Борис",
		"signPublicKey": "Qm1...",
		"boxPublicKey": "Zx4...",
		"issuedAtMs": 1796913709000,
		"signature": "..."
	},
	"features": [ "doc.text", "media.voice" ],
	"channels": [ /* согласованный план */ ],
	"signature": "...",
	"auth": { "type": "none" }
}
```

Правила согласования:

1. `major` должен совпасть, иначе `Error` с `unsupported-version`.
2. `appId` должен совпасть, иначе `bad-app-id` (инструменты и игра не смешиваются).
3. `peerId` обязан совпасть с отпечатком `identity.signPublicKey`
   (`Identity::peerId`), иначе `identity-mismatch`.
4. Подпись карточки (`Identity::verifyCard`) и подпись транскрипта должны быть
   верны, иначе `auth-failed`.
5. `minor` — берётся минимум; неизвестные поля игнорируются.
6. `features` — пересечение; отсутствие нужной возможности не ошибка, документ
   покажет, что она недоступна.
7. Канал `0` обязателен; каналы с одинаковым `id` должны совпасть по имени и
   надёжности, иначе `channel-mismatch`. `maxPayload` = минимум из двух.
8. `capabilities` — уточняющие данные (кодеки, битрейт); пересечение множеств.

Аутентификация:

```text
helloTranscript = "RCN1\n" + appId + "\n" + peerId + "\n" + nonce + "\n" +
                  join(sorted(features), ",")
hello.signature = Ed25519(signSecretKey, helloTranscript)

ackTranscript   = helloTranscript + "\n" + peerIdAck + "\n" + nonceAck
ack.signature   = Ed25519(ackSignSecretKey, ackTranscript)

roomMac         = base64url(HMAC-SHA256(psk, ackTranscript))
```

- `nonce` — 16 случайных байт, base64url без паддинга; `features` сортируются
  лексикографически, чтобы транскрипт не зависел от порядка массива.
- Инициатор доказывает владение ключом подписи в `Hello`; принимающий — в
  `HelloAck`, причём его транскрипт включает `nonce` и `peerId` инициатора:
  подмена карточки или переигровка в середине рукопожатия не проходят.
- `peerId` — отпечаток ключа подписи, поэтому принять чужую карточку под чужим
  `peerId` нельзя.
- Пароль комнаты (если задан) проверяется по `roomMac`; без пароля `auth.type` =
  `"none"`: канал всё равно шифруется GNS и подписывается, но подключиться
  может любой пир в локальной сети.
- Карточка — это и есть публичная идентичность; серверы её не хранят и не
  проверяют. Контакты и TOFU-решения — на стороне приложения (см.
  [docs/identity/README.md](../identity/README.md)).

Ошибки:

```json
{ "code": "auth-failed", "message": "Неверный пароль сессии" }
```

| `code` | Когда |
|--------|-------|
| `unsupported-version` | несовпадение major |
| `bad-app-id` | чужое приложение |
| `identity-mismatch` | `peerId` не совпал с отпечатком ключа подписи |
| `auth-failed` | неверная подпись, карточка или пароль комнаты |
| `too-many-peers` | превышен `maxPeers` |
| `channel-mismatch` | несовместимый план каналов |
| `payload-too-large` | тело Hello больше 64 КиБ |
| `busy` | уже идёт другое рукопожатие |
| `internal` | ошибка транспорта |

Таймауты: рукопожатие — 5 с, ping — 2 с, простой — 15 с. После `HelloAck`
обе стороны считают соединение установленным и открывают каналы из плана.
`resume` зарезервирован под переподключение (пока пустой).

## Раскладка целей

```text
src/
  Libs/
    Identity/             RedComplexIdentity   ключи из seed, карточка, подпись, seal/open
    Net/                  RedComplexNet        Qt Core/Network + Identity (+ GNS позже)
      net_types.h         PeerId, ChannelId, Reliability, PeerInfo, TransportConfig
      i_peer_transport.h  IPeerTransport, IPeerChannel, IPeerTransportListener
      protocol/           кадр RCN1, Hello/HelloAck, транскрипт и проверка
      session/            PeerConnection: рукопожатие, каналы, ping, таймауты
      discovery/          LanDiscovery: UDP-мультикаст, маяк RCD1, потеря пиров
      loopback/           LoopbackNetwork/Transport/Link — эталон и тесты
      gns/                GNS: IP + P2P/ICE/SDR, callbacks, poll, linger
      relay/              RelayServer/RelayTransport: резервный TCP-релей
    Collab/               RedComplexCollab     реплики документов, операции
    Media/                RedComplexMedia      Opus/VP8, захват, jitter (этап 2)
  Content/
    UsersModule/          RedComplexUsersModule  вход, auth.enc, identity.json
    CollabModule/         RedComplexCollabModule
      services/collab_service.*
      commands/collab_command.*
      documents/*.h/.cpp
      widgets/
  Games/
    LooterShooter/        LooterShooter.exe    Net + игровые библиотеки
  Servers/
    GameServer/           GameServer.exe       Net, headless
    CollabRoom/           CollabRoom.exe       Net + Collab, headless (этап 3)
    Rendezvous/           Rendezvous.exe       RelayServer + сигналинг (этап 3)
tests/
  identity/               TestIdentity
  net/                    TestNet
  collab/                 TestCollab
```

Зависимости:

```text
Content/UsersModule ──► Libs/Identity ──► libsodium
        │
        └────► Libs/DocumentsUI

Content/CollabModule ──► Libs/Collab ──► Libs/Net ──► Qt Core/Network + GNS
        │                                   │
        └────► Libs/DocumentsUI             ├────► Libs/Identity
                                            └────► Libs/Diag

Games/*     ──► Libs/Net (+ свои игровые библиотеки)
Servers/*   ──► Libs/Net (+ Libs/Collab для комнат документов)
```

`src/Games` и `src/Servers` добавляются в корневой `CMakeLists.txt` отдельными
`add_subdirectory`; каждый каталог — отдельная исполняемая цель. Они не линкуют
`DocumentsUI` и `Content`, поэтому сервер запускается без экрана.

Каталоги живут под `src/`, а не в корне репозитория: все include-пути проекта
относительны `src`, и цели игр/серверов ведут себя как `Launcher` — отдельный
исполняемый файл, собираемый из общего дерева.

### Серверы и идентичность

- Серверы не хранят seed, ключи, карточки, контакты и содержимое документов.
- Рандеву и релей работают только с `peerId` и адресами; карточка и полезная
  нагрузка идут между пирами. Канал GNS шифруется его встроенным crypto;
  сервисные сообщения `CollabModule` дополнительно закрываются pair-wise
  `Identity::seal` (`CollabE2E`, фича `collab.e2e.v1`), а после выдачи
  `roomKey` — групповым XSalsa20-Poly1305. TCP-релей без TLS, но его полезная
  нагрузка уже является шифротекстом.
- Игровой сервер может проверять карточку пира (подпись), но не сохраняет её;
  права и роли живут в сессии и в подписанных сообщениях.
- Если серверу нужен счёт (лобби, матчмейкинг), он получает только
  `peerId`/`sessionId` и результат расчёта; это не пользовательские данные.

### Путь документа: от библиотеки до документа

```text
Libs/Collab
  Replica (модель документа: операции, снапшоты, разрешение конфликтов)
  Session (набор реплик на пира, presence, права)
        │
        ▼
Content/CollabModule/services/collab_service.*
  связывает транспорт с репликами: кто хост, кто гость,
  какой документ какой реплике соответствует
        │
        ▼
Content/CollabModule/documents/
  collab_text_document.*      xtype collab-text      (текст, картинки, видео)
  collab_whiteboard_document.* xtype collab-whiteboard
  chat_document.*             xtype collab-chat      (сообщения, вложения, звонок)
  call_document.*             xtype collab-call      (голос/видео/экран)
        │
        ▼
WidgetsBuilder::registerFactory(...) + documents.yaml (цвет и глиф)
```

Документы открываются как любые другие:

```text
documents action=create, target=collab-text, id=notes
documents action=create, target=collab-whiteboard, id=board
documents action=create, target=collab-chat, id=team
```

Для каждого нового класса документа обязательны записи в
`src/Configurations/assets/themes/<тема>/documents.yaml` — по полному имени
класса и по `xtype` (см. [соглашения о коде](../development/style.md)), иначе вкладка потеряется среди
остальных.

Теги документов Collab в базе `documents`: `collab` — весь модуль,
`collab-settings` — документы настроек/аудита/гостевой комнаты,
`collab-shared-doc` — документы, которые можно расшарить сервисом
(`collab-text`, `collab-whiteboard`, `collab-chat`). Диалог создания сервиса
фильтрует классы по `collab-shared-doc`.

Команда модуля (план):

```text
collab action=host, port=7777, password=secret
collab action=join, address=192.168.1.10:7777, password=secret
collab action=leave
collab action=status
```

## Документы и медиа поверх каналов

| Сценарий | Каналы | Что делает библиотека |
|---|---|---|
| Текстовый документ (текст, картинки, видео) | `document` + `assets` | CRDT-операции текста; картинки и видео — чанками с SHA-256 и докачкой |
| Доска | `document` + `presence` + `assets` | операции фигур/штрихов; курсоры — ненадёжно |
| Чат | `document` + `assets` + `voice`/`video`/`screen` | сообщения надёжно, вложения чанками, медиа покадрово |
| Голос | `voice` | Opus 48 кГц, 20 мс, 32–64 кбит/с, jitter buffer 60–120 мс |
| Видео | `video` | VP8 (libvpx) как базовый кодек, H.264 через Media Foundation — оптимизация; 640×360@15 для камеры |
| Демонстрация экрана | `screen` | DXGI Desktop Duplication, 1280×720@10, адаптивный битрейт 0.5–4 Мбит/с |

Правила медиа (в `Libs/Media`, не в `Libs/Net`):

- Кадр режется на чанки ≤ 1200 байт, у каждого чанка 8-байтовый заголовок
  (`frameId`, `index`, `count`, флаги). Ключевые кадры повторяются надёжно,
  дельта-кадры — ненадёжно; потеря чанка отбрасывает кадр.
- Запрос ключевого кадра (PLI/NACK) идёт по `control` или `document`.
- `pendingBytes()` канала — сигнал для снижения битрейта; при
  `Backpressure` кадр пропускается, а не копится.

Игра использует собственные каналы:

| Поток | Надёжность | Пример |
|---|---|---|
| Ввод игрока | `UnreliableOrdered` | нажатия, позиция мыши |
| Снапшоты мира | `Unreliable` | состояние сущностей |
| События | `ReliableOrdered` | подбор предмета, урон, лут |
| Чат/лобби | `ReliableOrdered` | сообщения, готовность |

Формат игровых сообщений — внутреннее дело игры; `Libs/Net` передаёт байты.

## Обнаружение в локальной сети

- UDP-мультикаст `239.255.77.77:48610` (группа и порт настраиваются в
  `TransportConfig`), TTL 1, loopback включён для тестов и двух экземпляров на
  одной машине.
- Маяк — `RCD1` + JSON `{app, peer, name, port, version}`; отправляется сразу
  при старте и далее раз в 2 с. Пир считается потерянным, если маяков не было
  6 с; `onPeerLost` приходит по истечении.
- Пакет отбрасывается, если `appId` не совпадает, `peerId` свой или не является
  32 hex-символами, порт равен 0 или пакет больше 2 КиБ. Адрес берётся из
  IP-отправителя, а не из JSON: подменить его содержимым нельзя.
- В маяке нет ключей, карточки идентичности и пароля комнаты — карточка
  проверяется уже в рукопожатии. Имя и `peerId` видны в локальной сети; это
  осознанный компромисс, `lanDiscovery=false` отключает объявления.
- `IPeerTransport::discoveredPeers()` отдаёт живых пиров, `onPeerDiscovered` /
  `onPeerLost` уведомляют подписчика. `GnsPeerTransport` поднимает обнаружение
  после listen-сокета и использует его же порт.

## Интернет: P2P, ICE и релей

- **GNS P2P.** Локальная идентичность GNS — это `peerId`, упакованный в 16 байт
  `GenericBytes`; она задаётся при первом `GameNetworkingSockets_Init`.
  При `enableP2P=true` транспорт создаёт `CreateListenSocketP2P(p2pVirtualPort)`,
  а `connectTo(PeerInfo)` без адреса вызывает `ConnectP2P` по идентичности пира.
  `InitRelayNetworkAccess()` включает SDR; GNS сам выбирает прямой путь, ICE
  (STUN/TURN) или зашифрованный SDR-релей. Порт и адрес пира для интернета не
  нужны — достаточно `peerId`; LAN-обнаружение по-прежнему даёт прямой адрес и
  используется первым.
- **Ограничение P2P.** GNS-рантайм один на процесс, идентичность фиксируется при
  старте; для двух P2P-пиров нужны два процесса. В тестах проверены вывод
  идентичности и P2P-listen; полноценное интернет-соединение требует двух
  хостов и доступного SDR/ICE.
- **TCP-релей.** `RelayServer` + `RelayTransport` — резервный путь, когда
  прямой адрес, ICE и SDR недоступны. Кадры `RCR1`: `Hello`, `Connect`,
  `Incoming`, `Connected`, `Data`, `Close`, `Error`. Сервер хранит только
  `peerId`, `appId` и пару соединений, полезную нагрузку пересылает сразу и не
  сохраняет. Клиент подключается по `relayAddress:relayPort` и вызывает
  `connectTo` только с `peerId`.
- **Безопасность релея.** Текущий TCP-релей не добавляет TLS и предназначен для
  доверенной сети/разработки; для недоверенного интернета используйте GNS
  SDR/ICE или разверните релей за TLS/VPN. Верхний слой закрывает полезную
  нагрузку pair-wise `Identity::seal` и групповым `roomKey` с ротацией.

## Libs/Collab и документы

- **`TextReplica`** — RGA-подобная CRDT: символ имеет `(counter, replica)` и
  ссылку на предка; одновременные вставки после одного предка сортируются по
  идентификатору, удаления — tombstone. `insertLocal`/`removeLocal` возвращают
  операции для рассылки, `applyInsert`/`applyDelete` идемпотентны,
  `snapshot`/`applySnapshot` синхронизируют состояние при подключении.
- **`WhiteboardReplica`** — фигуры-штрихи с LWW по `(lamport, author)` и
  tombstone-удалением; операции `addLocal`/`removeLocal`/`upsertRemote`.
  Оставлен для низкоуровневых штрихов; карточки доски синхронизируются
  отдельным снимком `BoardReplica`/`board-state`.
- **`CollabSession`** — сессия с одним пиром: JSON-сообщения `sync-request`,
  `snapshot`, `text-insert`, `text-delete`, `board-upsert`, `board-remove`,
  `presence`; документ — канал 1, presence — канал 7.
- **`Content/CollabModule`**:
  - `CollabService` — host/join/leave, транспорт `GnsPeerTransport`, сессии
    пиров, общие реплики и presence; требует авторизованный `UsersService`,
    карточку и `signMessage`;
  - команда `collab action=host|join|leave|status`;
  - `CollabTextDocument` (`xtype collab-text`) — `QPlainTextEdit`, который
    превращает непрерывный diff в CRDT-операции;
  - `CollabWhiteboardDocument` (`xtype collab-whiteboard`) — доска `Libs/Board`:
    карточки, линии, связи, выделение, undo/redo. При переменных
    `collab.service`/`collab.document` она подключается к `CollabHostService`:
    локальные правки уходят операциями CRDT (`add`, `move`, `remove`,
    `order`, `connection-add`, `connection-remove`) через
    `broadcastReplicaOperation`, входящие применяются к `BoardCrdtState`;
    полный снимок `boardStateChanged` остаётся резервом для первой загрузки.
    Z-порядок в состоянии — порядок массива `items`, поэтому перестановка
    из контекстного меню уходит отдельной операцией `order`. Захват
    выделения передаётся арендой `lock` и виден визуально, права карточек
    проверяются API `canBoardCard`;
  - документы регистрируются в `WidgetsBuilder`, цвета и глифы — в
    `documents.yaml`.
- Поддерживаются текст, сервисная доска поэлементными операциями снимком,
  presence, блокировки и авторитет; картинки/видео, звонки и суперпиры —
  следующие шаги. Состояние сервисных документов живёт в памяти
  сессии; `collab.db` хранит каталог, права и псевдонимы.

## Реализация этапа 1

Что уже есть в `Libs/Net`:

- `net_types.h` и интерфейсы `IPeerTransport`/`IPeerChannel`/`IPeerTransportListener`
  — контракт из этой ADR, без GNS в публичных заголовках.
- `protocol/` — кадр `RCN1`, сборка и разбор `Hello`/`HelloAck`, транскрипты,
  проверка карточки, `peerId`, подписи и пароля комнаты.
- `session/PeerConnection` — состояние рукопожатия, каналы, `ChannelData`,
  ping/pong, таймауты рукопожатия и простоя, backpressure через `maxPayload`.
- `discovery/` — `LanDiscovery`: UDP-мультикаст-маяк, фильтр по `appId`,
  собственный `peerId`, срок жизни пиров, события обнаружения/потери.
  `GnsPeerTransport` запускает его после listen-сокета, поэтому
  `discoveredPeers()` отдаёт живых пиров, а не пустой список.
- `loopback/` — `LoopbackNetwork`, `LoopbackTransport`, `LoopbackLink`: тот же
  контракт и рукопожатие, байты ходят через event loop. Используется в
  `tests/net` и как эталон поведения.
- `gns/` — `GnsRuntime` (глобальный callback GNS, опрос сообщений раз в 10 мс,
  идентичность из `peerId`), `GnsPeerLink` (очередь до Connected, надёжная
  отправка, linger при закрытии) и `GnsPeerTransport` (`CreateListenSocketIP`,
  `CreateListenSocketP2P`, `ConnectByIPAddress`, `ConnectP2P`, `AcceptConnection`).
  Контракт и рукопожатие те же, что у loopback.
- `relay/` — `RelayServer` (TCP, только `peerId`/`appId`, пересылка без
  хранения) и `RelayTransport` (`IPeerTransport`/`IPeerLink` поверх TCP) —
  резервный интернет-путь без ICE/SDR. `Servers/Rendezvous` — исполняемый файл
  `Rendezvous.exe`, который поднимает `RelayServer`.
- `tests/net` (`TestNet`): кадры, подпись транскрипта, `peerId`, успешное
  соединение и обмен сообщениями (loopback, GNS на localhost, TCP-релей),
  пересечение фич, чужой `appId`, пароль комнаты, слишком большое сообщение,
  удалённое отключение, обнаружение пиров, отсев чужого `appId`, вывод
  GNS-идентичности из `peerId` и P2P-listen.
- `Libs/Collab` + `Content/CollabModule`: CRDT текста/доски, сессия поверх
  каналов рукопожатия, команда `collab`, документы `collab-text` /
  `collab-whiteboard`.
- `tests/collab` (`TestCollab`): сходимость одновременных вставок/удалений,
  снапшоты, LWW доски и сессия текста/доски поверх loopback-рукопожатия.

GNS-адаптер реализован для прямого IPv4 и P2P: `ConnectByIPAddress` +
`CreateListenSocketIP` для LAN, `ConnectP2P` + `CreateListenSocketP2P` для
интернета; ICE/STUN/TURN и SDR-релей — внутри GNS. TCP-релей остаётся
резервным путём для сетей без ICE/SDR. Ограничения: GNS-рантайм один на
процесс, для двух P2P-пиров нужны два процесса; TCP-релей без TLS — только
для доверенной сети.

## Этапы

1. **Сеть и документы (LAN).** `Libs/Net` + `Libs/Collab`: контракт,
   рукопожатие, обнаружение, совместный текст и CRDT штрихов доски реализованы;
   UI доски пока оффлайн. Следующий шаг — синхронизация карточек доски, чат
   сообщениями и вложения, затем тесты на двух процессах в localhost.
2. **Медиа.** `Libs/Media`: голос → видео → экран; `call_document`; адаптивный
   битрейт; метрики задержки/потерь.
3. **Интернет и серверы.** Транспорт P2P/ICE/SDR, `Rendezvous.exe`
   (TCP-релей и основа для сигналинга), `Servers/CollabRoom`
   (headless-комната документов), `Servers/GameServer` (авторитетная игра);
   аутентификация по токенам вместо пароля сессии.

## Альтернативы

| Вариант | Почему нет |
|---|---|
| **netcode.io** | Нет фрагментации больших сообщений, NAT-пробива и релея; только клиент-сервер; проект менее активен. Для документов и медиа неудобен. |
| **Централизованные аккаунты (OAuth/LDAP)** | Противоречит требованию: сервер хранил бы идентичность и знал, кто с кем соединяется. Локальная seed-фраза и карточка дают тот же результат без сервера. |
| **ENet** | Хорош для игр, но нет шифрования и готового P2P/ICE; пришлось бы писать криптографию и обход NAT. |
| **Собственный UDP + reliability** | Дорого в разработке и сопровождении; GNS уже закрывает доставку, шифрование, фрагментацию и ICE. |
| **WebRTC (libwebrtc)** | Лучший выбор для медиа в интернете, но огромная сборка и сложная интеграция с Qt/MSVC; для LAN и документов избыточен. Медиа на LAN закрывается Opus/VP8 напрямую. |
| **Qt Network (TCP/UDP)** | TCP даёт head-of-line blocking, UDP — без надёжности и шифрования; годится только для обнаружения (мультикаст) и HTTP-выгрузок. |

## Последствия и риски

- Плюс: одна проверенная транспортная библиотека на игру, документы и серверы;
  шифрование и P2P «из коробки»; `Libs/Net` можно тестировать без сокетов.
- Минус: +`protobuf` и `openssl` (уже есть) и `libsodium` (уже используется
  `Libs/Base` и `UsersModule`) в зависимостях; GNS статически линкуется в каждый
  исполняемый файл — размер бинарника растёт.
- Минус: GNS-специфика (соединения, poll groups, сообщения) должна остаться
  внутри `gns/`; при замене транспорта меняется только реализация.
- Риск: интернет-этап потребует сигналинга и релея; интерфейсы
  `connectTo(PeerInfo)` под это расширяются, но публичный контракт каналов
  остаётся.
- Риск: медиа на LAN без WebRTC потребует своего jitter buffer и адаптации
  битрейта — это `Libs/Media`, а не `Libs/Net`.
- Идентичность: seed-фраза — корень всех ключей. Потеря фразы означает потерю
  идентичности, компрометация — компрометацию ключей и приватных баз. Ротации,
  отзыва и нескольких устройств пока нет.
- Argon2id в `auth.enc` версионирован: по умолчанию 64 МиБ/2 прохода,
  при регистрации доступны 256 МиБ/3 и 1 ГиБ/4. Вход выполняет KDF в
  фоновом потоке; максимальный пресет остаётся медленным намеренно.
- Безопасность: карточка подписана, `peerId` — отпечаток ключа подписи, серверы
  не хранят пользовательские данные. Контакты и TOFU-решения — на стороне
  приложения; в локальной сети без пароля комнаты подключиться может любой.

## Открытые вопросы

### Закрытые вопросы

- **CRDT**: текст — RGA-подобная `TextReplica`, доска — LWW по
  `(lamport, author)`; OT не используется.
- **AEAD и групповой ключ**: XSalsa20-Poly1305, `roomKey` + `epoch`,
  ротация при смене состава; старые сообщения отклоняются.
- **Роли/`all`, TOFU, гостевая комната, приглашения, лимит комнаты** —
  закрыты реализацией; `approve` в серверной гостевой комнате допускает в
  лобби и hosted-комнаты.
- **Формат снапшота** — JSON; тело кадра и сжатие больших снапшотов остаются
  вопросом оптимизации, не блокером.
- **Диагностика подключений** — журнал в `collab-network`, GNS loopback/IPv6,
  разрешение встречных подключений по `collab.server`.
- **`auth.enc`/KDF** — формат `RCA1` с версией и параметрами; быстрый пресет
  по умолчанию, выбор при регистрации, KDF вне UI-потока.

### Открытые вопросы

- Выбор кодеков видео (VP8/H.264) и аппаратный захват.
- Ротация ключей и несколько устройств на один аккаунт; отзыв устройства.
- LOD курсоров: с какого масштаба упрощать presence.
- Gossip-чат: анти-энтропия и модерация без ведущего.
- Точная калибровка `star → relay-tree` и `CollabRoom` по RTT/отдаче/потерям.
- Шифрование медиа-кеша (AES-GCM или opt-in) и лимиты вложений.
- Нужен ли `dedicated`-порт на практике; сейчас opt-in.
- Семантика `approve`: допускать во все комнаты или выдавать отдельный
  lobby-доступ с последующим выбором комнат.

## Ссылки

- [Документы](../documents/README.md) — документы и их контексты.
- [Контексты](../contexts/README.md) — контексты и буферы, которыми обмениваются документы.
- [Метрики](../metrics/README.md) — метрики `redcomplex.net.*` (RTT, потери, байты).
- [Диагностика](../../src/Content/DiagnosticsModule/README.md) — как устроена диагностика.
