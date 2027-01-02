# CollabModule

Совместная работа поверх `CollabNetworkService` и `CollabService`: сетевой
режим узла, текст и доска. Сетевой слой общий, локальное состояние документов
хранится отдельно.

## Состав

- `CollabNetworkService` вынесен в cross-platform non-UI библиотеку
  `RedComplexCollabNet` (`src/Libs/CollabNet/collab_network_service.*`, без
  зависимости от `UsersModule` и `DocumentsUI`). Конструктора от `UsersService`
  в классе больше нет: связывание с `UsersService` (`TransportFactory`,
  `ConfigFactory` с карточкой пользователя, `UsersCollabCrypto`) выполняется в
  точке композиции — `registerFactory<CollabNetworkService>` в
  `src/Executable/RedComplexLauncher/services.cpp` (`ServicesFactory`). Файл
  `services/collab_network_service_users.cpp` (определявший часть класса вне
  библиотеки) удалён, лишние `list(FILTER ...)` исключения несуществующих
  `collab_network_service.cpp`/`collab_options.cpp` убраны из CMake. Транспорт по умолчанию на desktop — `GnsPeerTransport`
  (`collab.transport = gns`); явный выбор `collab.transport = tcp` (комбо
  «Транспорт сети» в документе «Сеть») создаёт клиентский `TcpPeerTransport`
  для подключения к серверу комнаты по `host:port`. В TCP-режиме GNS-only
  настройки P2P/ICE/NAT и ручного сигналинга в `collab_network_widget`
  отключены с пояснением. В сборке с `RedComplex_ENABLE_GNS=OFF` GNS не
  компилируется и GNS-only методы возвращают понятный отказ. Выключатель
  `collab.enabled`, сетевой старт выключенным и сохранённое поведение профиля
  не изменились.
- `Libs/Collab/e2e/collab_e2e.*` — app-level E2E v1/1б: `ICollabCrypto`,
  `IdentityCollabCrypto`, pair-wise конверт `[version][seq][payload]`,
  `ReplayGuard`, групповые `generateRoomKey`/`sealGroup`/`openGroup`
  (XSalsa20-Poly1305, `epoch`, опциональный `extraAad` через блок `AAD1` в
  plaintext). Адаптер `UsersCollabCrypto` над `UsersService` остаётся в модуле
  (`services/users_collab_crypto.*`).
- `Libs/Collab/e2e/collab_e2e_session.*` — общий QtCore-класс `CollabE2ESession`
  (pimpl `Private`, колбэк `sendRaw`): парные сессии, групповой `roomKey`/`epoch`,
  `groupReplay` и отдельный `innerGroupReplay`, ротация ключа. `CollabNetworkService`
  делегирует шифрование/расшифровку, групповые ключи и replay-guard этому классу;
  тот же класс использует headless-сервер `Servers/CollabRoom` (`CollabRoomServer`).
- `services/collab_service.*` — общие `TextReplica`/`WhiteboardReplica`, сессии
  пиров и presence; транспорт берёт у `CollabNetworkService`, сам его не создаёт.
- `collab_options.*` — перенесены в `src/Libs/CollabNet/` (`RedComplexCollabNet`):
  регистрация системных параметров `collab.*` (порт, `maxPeers`, presence,
  топология и `collab.transport` `gns|tcp`).
- Чистый UI чата (`ChatWidget`, `ChatInput`, `ChatFeedView`, `ChatTheme`,
  `chat_entry_builder`, `collab_chat_message.h`) перенесён в
  `src/Libs/ChatWidgets/` (цель `RedComplexChatWidgets`, capability
  `ChatFeatures::textOnlyMvp()` для мобильного text-only MVP). Модуль больше не
  компилирует эти файлы сам, а линкует `RedComplexChatWidgets` и
  `RedComplexCollabNet` публично; `CollabChatWidget` и хранилища чата остаются в
  модуле.
- `services/collab_room_host_service.*` — `CollabRoomHostService`: встроенный
  в Launcher сервер комнат стека `CollabRoom` (`TcpPeerTransport(true)` +
  `CollabE2ESession` с `groupAuthority=true` + `CollabRoomCore` +
  `SqlCipherRoomStore`) на **отдельном TCP/TLS порту**, параллельно с транспортом
  узла (GNS остаётся прежним и не подменяется). Сервис регистрируется в
  `ServicesFactory`/`ServicesRegistry` (`unique_ptr` без `QObject`-родителя) и
  открывает сеть/БД только по явному `start()` — закрытие вкладки «Сеть» сервер
  не останавливает. Идентичность сервера берётся из `server.seed` каталога данных
  (поэтому `serverPeerId` не меняется между перезапусками), БД — `room.db` с
  ключом `db.key` в каталоге данных (по умолчанию в профиле `path.databases/collab-room-host`).
  По умолчанию поднимается TLS с встроенным **dev-only** самоподписанным сертификатом
  из `.qrc` (`:/collab/dev-room-tls/server.pem`, SAN `localhost`/`127.0.0.1`/`::1`),
  извлекаемым в `<dataDir>/tls/`; SHA-256 pin DER-сертификата, `serverPeerId` и
  endpoint выводятся в UI. Либо указываются свои `tlsCertFile`/`tlsKeyFile`, либо
  явно включается `insecurePlainTcp` (plain TCP для dev LAN с `qWarning`).
  События пишутся в общий аудит через `CollabHostService::recordAuditEntry()`
  с `serviceId=""` (видны в `auditServer()` и документе «Аудит» без фильтра
  сервиса) под действиями `roomhost.start|stop|client.connect|client.disconnect|client.denied|chat.join|chat.error|access.denied|room.save`,
  а расшифрованные JSON-пакеты публикуются сигналом `debugEvent` и попадают в
  `CollabDevToolsWidget` («Отладка Collab») наравне с событиями `CollabHostService`.
  Пароль комнаты хранится только в памяти процесса и в аудит/devtools/лог не пишется.
  Хранилище `SqlCipherRoomStore` вынесено в общую библиотеку
  `RedComplexCollabRoomStore` (`src/Libs/CollabRoomStore/`) и линкуется и модулем,
  и `CollabRoomServerCore` (одна реализация store, без дублирования символов).
  Модель входа по умолчанию (`CollabRoomHostConfig::lobbyApprovalRequired = true`,
  только для встроенного Launcher-сервера — headless `CollabRoom` не менялся):
  - автосоздание «Общего чата» отключено (`defaultRoomId` по умолчанию пуст);
    существующие в `room.db` комнаты остаются, лишние можно удалить кнопкой
    «Удалить выбранную» (`removeChatRoom`). Вместо «Общего чата» всегда поднимается
    открытая гостевая комната `guest-lobby` («Гостевая комната», `trustMode=Open`,
    `chat.read`/`chat.send` для всех).
  - Первый подключившийся пользователь считается гостем: в `catalogForPeer` он
    видит **только** `guest-lobby`, `chat-join`/`chat-sync-request` в другие
    сервисы отклоняются (`chat-error` `code="approval-pending"` или
    `"access-denied"`, `retryable=false` — без разрыва TCP-сессии). `CollabRoomCore`
    шлёт пиру `lobby-state` (`approved`, `guestRoom`).
  - Список чат-сервисов пользователя берётся из его `CollabHostService` (то же, что
    в «Сервисах»/`collab-services`): `syncHostChatServices()` синхронизирует в
    сервер комнат только сервисы с чатовым `document.documentClass` (доски
    исключены и на сервере, и фильтром на клиенте) вместе с их `AccessPolicy` и
    `serviceRoles` (`serviceRoleName`); подписан на `servicesChanged`,
    `accessChanged`, `rolesChanged` хоста. Поле `removeRole` добавлено в
    `ICollabRoomStore` и `SqlCipherRoomStore` (`DELETE FROM room_roles`), чтобы
    удалённые роли не воскресали после перезапуска. Сообщения TCP-клиентов пишутся
    в серверную `room.db` (`serverSeq`, `chat-ack`), а не переносятся в локальный
    журнал `collab.db` владельца.
  - В лобби гостя пускает только владелец/модератор/администратор сервера:
    `approveLobbyGuest(peerIdHex, approverSubject, error)` (пустой
    `approverSubject` — локальный оператор машины сервера; непустой проверяется
    через `canModerateSubject`: владелец сервиса или роль `owner`/`admin`/
    `moderator`) и `denyLobbyGuest`. Одобрения субъектов `user:<hash>` хранятся в
    `lobby-access.json` (публичные хэши, без секретов) и переживают перезапуск
    сервера. При одобрении ядро снимает пира с гостевой комнаты, шлёт ему
    `lobby-approved`, `lobby-state` и персональный `catalogForPeer` — список
    включённых чат-сервисов, для которых у субъекта проходит `RoomBoardRules::canView`
    (`chat.read`), без повторной проверки `trustMode`/`knownRole` (как допуск в
    лобби `CollabHostService`). Дальнейший вход в чат проверяет `chat.read` на
    `chat-join` и `chat-sync-request`, отправка — `chat.send`, live-рассылка
    `chat-message` дополнительно фильтруется по актуальному `canView` получателя.
    Внутренний гостевой чат `CollabRoomCore` при этом работает на общем протоколе
    `chat-join`/`chat-sync-page`/`chat-ack` (`ChatClientSession` без особых веток
    хранения для гостевой комнаты).
  - UI очереди гостей находится прямо на вкладке «TCP/TLS Room» (`CollabRoomHostGuestsList`,
    «✓ Одобрить в лобби», «✕ Отклонить»); аудит пишет `roomhost.lobby.approve` и
    `roomhost.lobby.deny`.
- `documents/collab_network_document.*` — документ `collab-network` («Сеть»):
  `widgets/collab_network_widget.*` — его виджет с двумя внешними вкладками
  «Сеть» и «Рядом» («Рядом» без изменений). Внутри «Сеть» находятся вложенный
  `QTabWidget` `CollabNetworkModeTabs` с двумя вкладками: «GNS Node» (настройки
  режима узла: включение, объявление в LAN, транспорт/адрес, NAT/ICE и группа
  «Гостевая комната GNS Node» списком `CollabGnsGuestsList` с кнопками «💬 Чат»,
  «✓ Одобрить» — через `approveServerGuest` без модального диалога, «✕ Отклонить»)
  и «TCP/TLS Room» (`CollabRoomHostService` без своих кнопок «Аудит»/«DevTools»).
  Контент «GNS Node» лежит внутри своего `QScrollArea` (`CollabGnsScrollArea`):
  вертикальный скролл и минимальная ширина контента 360 px (не сжимается до нечитаемой
  ширины). Под вложенными вкладками по нижнему краю общая для обоих режимов группа
  «Разделы и отладка» (`CollabNetworkSectionsGroup`, сетка 3×2): «Сервисы», «Лобби»,
  «Гостевая комната» (переключает вложенные вкладки на «GNS Node», документ
  `collab-guest-room` больше не существует), «Аудит», «Приглашения», «DevTools».
  Включение сети узла (`CollabNetworkEnabledToggle`, «🌐 Сеть узла») и сервера
  комнат (`CollabRoomHostToggleButton`, «🗄 Сервер комнат») сделаны единообразно:
  `QToolButton` `checkable` без autoRaise с глифом и выделением `:checked`
  (акцентная заливка + `QSignalBlocker` при синхронизации с реальным состоянием).
  На «TCP/TLS Room» показаны гостевая очередь, параметры сервера («Ключ сети» —
  `roomPassword`), параметры для клиента (`host:port`, `ID сервера`, pin и
  подпись доступности `CollabRoomHostBindScopeLabel` с LAN/loopback/`10.0.2.2`
  адресами и предупреждением при bind только на `127.0.0.1`), список комнат с
  добавлением (`addOrUpdateChatRoom` без затирания существующего ACL ролей) и
  удалением (`removeChatRoom`), журнал сервера — всё внутри `QScrollArea`. Если
  виджет создан без сервиса из реестра, он создаёт локальный `CollabRoomHostService`
  на время жизни виджета.
  Список соседей сохраняет выделение и обновляется только при изменении статуса;
  двойной щелчок подключается к узлу, показывает «в гостевой комнате»/«в лобби» и
  кнопку «В лобби»; отключённый узел остаётся строкой со статусом «отключен».
  «Рядом» имеет журнал подключений, справку по причинам отключения и
  глиф-кнопку обновления. В GNS-сети прослушивание чужих маяков LAN работает
  всегда, пока включена сама GNS-сеть: системный параметр `collab.discovery`
  (по умолчанию `false`) и чекбокс «Автообнаружение (LAN)» / команда
  `collab-network action=discovery, value=true|false` управляют **объявлением
  собственного узла** (отправкой своего маяка через `LanDiscovery::setAnnounceEnabled`).
  Поэтому сервер с включённым флажком виден клиенту, у которого включён GNS и даже
  выключен флажок объявления о себе; пассивный клиент не рассылает свой маяк и
  исчезает из списков других узлов по таймауту. Loopback-транспорт сохраняет прежний
  контракт `setLanDiscoveryEnabled`. Ручное подключение по `host:port` работает всегда. Открытые из лобби
  или карточки сервиса сервисные чат и доска берут имя вкладки (`title`) и
  шапку чата из `ServiceDescriptor::name` и обновляют его при переименовании.
  Доступ из интернета (шаг 19) независим от `collab.discovery`: системный параметр
  `collab.natMode` (`off`/`auto`, по умолчанию `off`) управляется группой
  «Доступ из интернета (NAT / ICE)» на вкладке «Сеть» и командой
  `collab-network action=nat[, mode=off|auto]`. В `auto` при запущенной сети
  `NatPortMapper` (`Libs/Net/nat`) пробует UPnP IGD (SSDP + SOAP `AddPortMapping`
  UDP `localPort`, перебор до 8 внешних портов при конфликте 718, продление аренды),
  при недоступности UPnP — NAT-PMP шлюза по умолчанию и удаляет маппинг при
  выключении сети/смене режима в `off` (или штатной остановке транспорта).
  Внешний адрес и сравнение с публичным IP показывают статус и признак
  двойного NAT/CGNAT (`cgnatOrDoubleNat`). Параметр `collab.stunServers` (список
  STUN `host:port` через запятую, по умолчанию пуст — скрытых внешних STUN нет)
  подаётся в GNS `P2P_STUN_ServerList`, а также используется собственным `StunClient`
  (`Libs/Net/nat/stun_client.*`, RFC 5389): если список непустой, внешний `ip:port`
  опрашивается у STUN сразу и раз в 30 с (и кнопкой «↻»), показывается в статусе и
  доступен кнопке копирования даже при неудачном UPnP/NAT-PMP. Внешний адрес можно
  задать и вручную (поле «Вручную», `collab.externalAddress` или
  `collab-network action=nat, external=<host:port>`, `external=""` — сброс): у
  него высший приоритет в `nat.endpoint` и кнопке копирования, затем идут маппинг
  роутера и STUN-адрес. P2P-соединение по `peerId` идёт через
  `ConnectP2PCustomSignaling` (Valve SDR и голый `ConnectP2P` не используются):
  сигнальные пакеты едут в E2E-конверте `p2p-signal` (`from`/`to`/`ttl`, канал 0)
  напрямую через сессию с пиром или через общего пира/соседа (`signalNextHop`),
  либо вручную кодом `RCSI1` (кнопка «ICE-код» — обмен без общего сервера, в JSON-код
  встроен `peerId` отправителя; поле «Мой код» пусто до старта подключения или
  приёма чужого кода, в диалоге показан «Мой peerId» с копированием и внутренний
  статус шагов; закрытие диалога возвращает прежнее значение `manualSignaling`).
  `connectTo` понимает `p2p:<peerId>`, `[IPv6]:port` и доменные имена. Состояние
  публикуется в переменных `nat.mode`, `nat.mapped`, `nat.externalAddress`,
  `nat.externalPort`, `nat.endpoint`, `nat.method`, `nat.status`, `nat.cgnat`.
  Ограничения: Valve SDR в open-source GNS отсутствует, PCP и `P2P_TURN_*` не
  подключены, при симметричном NAT/CGNAT без внешнего TURN/релея ICE не гарантирован.
- `storage/collab_storage.*` — сервисы узла в зашифрованной базе типа `collab`
  (data/collab.db, SQLCipher):
  `collab_services`, `collab_service_documents`, `collab_deputies`, `collab_access`;
  также локальные псевдонимы `collab_aliases`; интерфейс
  `storage/i_collab_storage.h` позволяет подменить хранилище в тестах.
  Сервисная доска (`collab-whiteboard` через сервис) защищена шагом 20: сервер
  проверяет конкретные ключи операций (`board.card.move`/`resize`/`title.edit`/
  `content.edit`/`delete`, `board.card.create` по набору видов, `board.connection.edit`,
  `board.line.edit`) на путях `replica-op`, legacy `board-upsert`/`board-remove` и
  входного `board-state` (с дифф-валидацией снимка от клиента), а гость принимает
  `board-state` только от `hostPeer`. Перед отправкой клиенту сервер маскирует
  запрещённые чтением поля карточек (удаляет `text`/`content`/`title`/`caption` и
  ставит `restricted`); маскированные элементы не перезаписываются локальными
  `add`-диффами. Гость не привязывает `storage` к сервисному `storageRef` и не
  автосохраняет чужой файл. Наблюдатель (`BoardView::setReadOnly` +
  `setItemEditPredicate`) сохраняет панораму, зум и выделение без `lock-request`,
  получает курсоры участников через смонтированный `CollabPresenceOverlay` и сам
  отправляет свой курсор по `collab.presence.cursorHz`/`showObservers`.
- `services/collab_host_service.*` — CRUD сервисов, включение/выключение,
  публикация каталога (только включённые сервисы), кэш каталогов соседей и
  обмен `catalog-request`/`catalog-response`/`catalog-changed`. Держит реплики
  документов (`TextReplica` и `WhiteboardReplica`) для своих сервисов и
  гостевые реплики после `joinService`; сообщения получают поля `service` и
  `doc`, локальные правки рассылаются подключённым пирам, чужие — гостям;
  хозяин пересылает операции остальным участникам.
  Политика доступа хранится по сервису (`AccessPolicy`), проверяется при
  подключении и перед операциями; хозяин рассылает `access-effective` /
  `access-updated`, а `access-denied` сообщает об отказе.
  Presence идёт каналом 7 (`Reliability::Unreliable` — доведён до GNS флагом
  `Unreliable` с отбрасыванием при перегрузке, без очереди повторов; хозяин
  учитывает пропуски в монотонном `seq`): хозяин хранит кадры участников с монотонным `seq`,
  отбрасывает устаревшие, рассылает их с учётом `board.view` и AOI
  (`collab.presence.aoi`), удаляет по TTL/отключению и при выключении сети.
- `Libs/Collab/access/document_rights.*` — объявления прав для
  `collab-whiteboard` (ключи `board.*`), `collab-text` и общих документов;
  `WhiteboardAccessRules` реализует `IAccessRules` для доски.
- `documents/collab_services_document.*` — документ «Сервисы» (синглтон):
  таблица сервисов, создание, включение/выключение и удаление в строке;
  открытие сервиса — двойным щелчком.
- `documents/collab_service_document.*` — документ «Сервис» (id = serviceId):
  имя, порт, видимость, доверие, участники и права; один расшаренный документ.
- `documents/collab_text_document.*` — документ `collab-text`; внутри
  `CollabTextWidget` превращает непрерывный diff в CRDT-операции.
- `documents/collab_whiteboard_document.*` — документ `collab-whiteboard`.
Содержит ленту, сохранение в отдельную базу типа `board` или буфер,
`CollabWhiteboardWidget` с `BoardView`. Карточки, заголовки, связи,
undo/redo и контент карточек реализованы в `Libs/Board` и этом модуле.
Изменения сервисной доски передаются как CRDT-операции (`replica-op` через общий
`BoardCrdtState` из `Libs/Collab/board/`) и снимки `board-state` (`BoardReplica`
LWW, передаётся по сети); сервер валидирует покарточные права общими функциями
`RoomBoardRules` (`Libs/Collab/access/room_board_rules.*`), а итоговый `board-state`
от гостя применяется клиентом только от `hostPeer`. Для каждого получателя снимок
проецируется по правам чтения (`board.card.content.read`/`title.read` снимают
`text`/`title` и добавляют `restricted`), ревизии персональные. На клиенте
`BoardView` работает в `setReadOnly` при отсутствии прав/ведущего (панорама правой
кнопкой и зум доступны, мутации и локи запрещены) и `setItemEditPredicate`, а
поверх него смонтирован click-through `CollabPresenceOverlay` с отправкой своего
курсора по `collab.presence.cursorHz` и каноническим 32-hex `peerId`. Имя вкладки
и `location` синхронизируются с именем сервиса (`ServiceDescriptor::name`) и при
переименовании. `storageRef` сервисного файла используется только ведущим/
владельцем: гость работает с сервисной репликой в памяти и **не пишет** файл
`storageRef` сервиса (шаги 17, 20).
- `widgets/collab_whiteboard_widget.*` — виджет доски: `BoardView` плюс
  подписка на `CollabService::boardChanged`. Кнопка «контент» карточки-заголовка
  открывает стандартный `NewDocumentDialog` с тегом `buffer-editor`; редактор работает
  через общий `ContextBuffer` `data`, и при сохранении текст возвращается в
  карточку.
- `widgets/board_card_dialog.*` — создание простой карточки, карточки-заголовка
  и линии.
- `storage/board_*` — `IBoardStorage`, база на доску и буфер контекста.
- `services/board_recent_files_service.*` — недавние доски.
- `commands/collab_command.*` — команда `collab`.
- `commands/collab_network_command.*` — команда `collab-network`
  (`enable`/`disable`/`status`/`refresh`, `connect`/`disconnect`).
- `commands/collab_service_command.*` — команда `collab-service`
  (`list`/`status`, `create`, `enable`/`disable`, `remove`, `rename`, `port`,
  `remote`/`joined`, `join`/`leave`).
- `commands/collab_access_command.*` — команда `collab-access`
  (`list`, `set`, `remove`, `effective`).
- `widgets/access_rules_editor.*` — редактор матрицы прав сервиса; открывается
  кнопкой «Права доступа…» в документе «Сервис».
- `services/collab_names_service.*` — `CollabNamesService`: предметы
  `user:<hash>`/`peer:<id>`, локальные псевдонимы из `collab_aliases`,
  разрешение имени (псевдоним → подтверждённое имя → fallback), детерминированный
  цвет из субъекта. Псевдоним не уходит в сеть.
- `widgets/collab_presence_overlay.*` — слой удалённых курсоров с подписями,
  интерполяцией и локальным переименованием по щелчку; список участников
  сервиса также выводится в документе «Сервис» (двойной щелчок — локальное имя).
- `Libs/Collab/locks/lock_registry.*` — `LockRegistry`: аренды
  `(service, item, holder, seq, expiry)`, TTL 10 с, latest-wins по `seq`,
  принудительный `steal`, очистка по эпохе/сервису; время передаётся снаружи.
- `Libs/Collab/locks/lock_messages.*` — `lock-request`, `lock-granted`,
  `lock-denied`, `lock-released`, `lock-heartbeat`, `lock-steal` (конверт v1).
- В `CollabHostService` добавлены `acquireLock`/`releaseLock`/`stealLock`,
  `lock`/`locks`/`isLockHeldByOther`/`clearLocks`/`lockHolderName`: хозяин
  ведёт аренды, рассылает granted/released/heartbeat, отказывает с держателем
  и остатком, пересылает отбор; при отключении пира его аренды снимаются,
  таймер продлевает свои аренды каждые 2 с и чистит истёкшие.
- `Libs/Collab/authority/authority_state.*` — `AuthorityState`: владелец,
  ведущий, эпоха, состав, heartbeat с порогами suspicion/failure, fencing по
  эпохе и peerId, prepare/commit transfer и handback.
- `Libs/Collab/authority/authority_election.*` — `AuthorityElection`: hot-
  кандидат раньше cold, кворум большинства состава, повтор с большей эпохой
  (3 попытки), затем следующий заместитель, tie-break по меньшему peerId.
- `Libs/Collab/authority/authority_messages.*` — `authority-heartbeat`,
  `authority-claim`, `authority-ack`, `authority-changed`,
  `authority-transfer`, `authority-handback`, `standby-offer`,
  `standby-response`, `standby-apply` (конверт v1 с полями `signature`,
  `termNonce`, `endpoint`, `mode`, `endpoints`, `memberSubjects`).
- `Libs/Collab/authority/authority_voter.*` — `AuthorityVoter`: журнал голосов
  «одна эпоха — один голос» (`collab_authority_votes` в базе `collab`, запись
  до отправки `authority-ack`), кворум `floor(n/2)+1`, `maxSeenEpoch`.
  `authority_util.h` — канонический `peerKey` (32 hex) и `successorSubject`.
- `Libs/Collab/board/board_replica.*` — LWW-реплика полного JSON доски по
  ревизии и автору; `Libs/Collab/board/board_messages.*` — сообщение
  `board-state`. В `CollabHostService` добавлены `setBoardState`/`boardState`/
  `boardRevision` и сигнал `boardStateChanged`: сервисный документ доски
  передаёт снимок при подключении и рассылает изменения участникам.
- `CollabWhiteboardDocument` при переменных `collab.service` и
  `collab.document` подключается к `CollabHostService`: начальный снимок
  применяется к `Board`, локальные изменения `Board::changed` уходят в
  `setBoardState`, входящие `boardStateChanged` применяются с подавлением
  обратной отправки. Открыть сервисную доску можно командой
  `documents action=create, target=collab-whiteboard, collab.service=<id>,
  collab.document=<doc>`.
- `CollabHostService::canBoardCard(service, document, item, key, subject)` —
  эффективное право конкретной карточки для пользователя (пустой subject —
  текущий); `setBoardAdministrator`/`isBoardAdministrator` хранят
  администратора доски правилом `board.admin` на уровне сервиса.
- Сетевой авторитет в `CollabHostService` (шаг 21, 2026-12-29): ведущий шлёт
  подписанные `authority-heartbeat` (`AuthorityTimings`, по умолчанию 1 с,
  `suspicion` 4 с, `failure` 5 с), подпись проверяется сессионным ключом и
  каноническим `peerId`. Выборы идут через `AuthorityElection` с кворумом
  `floor(n/2)+1` и `AuthorityVoter` (без кворума, например на 2 изолированных
  узлах, лидер не избирается — `noQuorum`). Мутации `replica-op`/`board-state`/
  чата фенсятся по `epoch` и `isLocalActiveLeader`/`draining`.
- Hot/cold standby: `addSuccessor(service, subject, priority, mode)` и
  `standby-offer` с учётом `collab.autoStandby` (`ask`/`always`/`never`);
  `respondToStandbyOffer` («Сейчас»/«Всегда»/«Нет» в секции «Резерв и ведущий»
  документа «Сервис»). Резервный дескриптор, политика и `memberSubjects` приходят
  в `standby-apply`; чекпоинт состояния сохраняется в `collab_standby_snapshots`
  и пополняется при `board-state`. Принятому заместителю ведущий отдаёт полный
  снимок доски без проекции чтения контента. `promoteStandby(id, error, force)`
  без `force` работает только при недоступном ведущем; cold без снапшота
  поднимается в `degraded` (только чтение).
- Transfer и handback двухфазные (`transferAuthority` — эпоха+1, старый лидер
  остаётся репликой; `requestHandback`/`respondToHandback` — политика
  `collab.handbackPolicy` `confirm`/`always`). Клиенты при смене ведущего
  автоматически переподключаются по `endpoint` из heartbeat/`authority-changed`
  (`RebindState`), перезапрашивают права и снимок документа. Состояние публикуется
  в глобальную переменную `collab.authority.<serviceId>` (без записи в
  `options.yaml`); баннер `CollabAuthorityBanner` показывается в сервисном чате
  и на сервисной доске. Команда `collab-authority` поддерживает `status`,
  `standby` (`mode=hot|cold`), `unstandby`, `promote` (`force=true|false`),
  `transfer` (`to`/`target`) и `handback` (`accept=true|false`).
- `commands/collab_diagnostics_command.*` — `collab-diagnostics
  [format=table|json]`: в `table` (по умолчанию) таблицы сети, discovery, NAT,
  сервисов со статусом авторитета/резерва/fanout и метрик; в `format=json` одна
  строка компактного JSON (`CollabHostService::diagnosticSummary()`).
- Метрики `CollabHostService` через `Libs/Diag` (`redcomplex.collab.*`):
  gauges `services`, `peers`, `locks.held`, `policy.revision`, `fanout.relays`
  (реальное число релеев в активном дереве, 0 в `star`), `failover.duration_ms`
  (длительность последнего failover в мс, не сбрасывается фоновым обновлением),
  `nat.mapped`, `nat.cgnat` и `net.relayed` (сессии GNS с флагом `Relayed`);
  counters `denied`, `failover.count`, `failover.duration_sum`,
  `presence.messages`, `presence.dropped`, `fanout.copies`, `nat.mappings`,
  `nat.failures`. `CollabNetworkService` в `publishNatMetrics()` считает переходы
  `mappingChanged` (успешные новые маппинги и новые тексты ошибок без повторного
  счёта той же ошибки).
- Диагностический архив `DiagnosticsService`: сервис имеет универсальные
  `BundleContributor` (`registerBundleContributor`/`unregisterBundleContributor`,
  `QMap` под `QMutex`, защита ключей `profile`/`previousCrash` и `try/catch` на
  каждый вызов). В `ServicesFactory` (`src/Executable/RedComplexLauncher/services.cpp`) фабрика
  `CollabHostService` регистрирует contributor `collab` с `QPointer` (не будит
  `CollabHostService` на старте только ради диагностики). Секция попадает в
  `manifest.json` архива по пути `extra.collab` и содержит сеть, NAT, сервисы без
  матрицы ACL, метрики `redcomplex.collab.*` и последние 50 событий аудита,
  прошедшие маскирование `token=`/`password=`/`key=` и обрезку; токенов инвайтов,
  ключей и текста карточек/сообщений там нет.

- `Libs/Collab/access/service_role.*` и таблица `collab_roles` — роли owner/
  admin/moderator/member/guest и capability-функции. `CollabHostService`
  хранит роли через `setServiceRole`/`serviceRole`/`serviceRoles`, проверяет
  `canEditAllRules`/`canModerate`; `collab-access action=roles|role` показывает
  и назначает роли. UI-принуждение и аудит — следующий шаг.
- Таблица `collab_audit` и `CollabHostService::audit`: записи `role.set`,
  `access.set`/`access.remove` с актором, целью, деталями и временем;
  `collab-access action=audit` выводит журнал. UI-принуждение ролей пока не
  включено.
- `Libs/Collab/invite/invite_token.*` — подписанный `InvitePayload`
  (`service`, `role`, `jti`, `iat`/`exp`, `maxUses`) и `InviteToken` с карточкой
  издателя; `InviteRecord` хранит и сам `token` в зашифрованной `collab.db`,
  а статусы считает чистая `inviteStatus` (`Active`/`Exhausted`/`Expired`/
  `Revoked` с приоритетом отзыва и исчерпания над сроком). Миграция
  `20261229120000` добавляет колонку `token` и таблицу `collab_invite_uses`;
  `consumeInvite` атомарно расходует квоту (`uses < max_uses` в SQL) и пишет
  принявшего. Команда `collab-invite` (`create`/`list` всех или сервиса/`open`/
  `revoke`/`verify`/`accept`) и сетевой `invite-redeem`/`accepted`/`denied`
  работают. Документ-синглтон `collab-invites` (`CollabInvitesDocument` +
  `CollabInvitesWidget`) показывает таблицу выданных приглашений со статусами,
  кем приняты и фильтром `collab.service`, позволяет выдать (с копированием
  токена в буфер), скопировать позже, отозвать и принять приглашение через
  неблокирующий `acceptInviteAsync` (выбирает пир по `host:port` из полей
  `PeerSessionInfo::address/port`, а не первого подключённого). Кнопки входа —
  в «Сети» и «Сервисе»; в DevTools токен маскируется `redactDebugObject`.
- TOFU: `ServiceTrustMode` (`open`/`guest-room`/`approval`) в дескрипторе,
  `pendingGuests`, `approveGuest`/`denyGuest`/`setTrustMode`, сигналы
  `guestRequested`/`guestChanged`; команды
  `collab-access action=trust|guests|approve|deny`. Неизвестный гость в
  `guest-room`/`approval` не получает снимки до решения.
- Чат: `Libs/Collab/chat/chat_message.*`, `ChatJournal` поверх
  `ReplicaEngine`/`JournalStrategy`; каждый чат хранится в отдельной
  зашифрованной базе типа `collab_chat`. `collab.db` больше не содержит
  сообщений чата. Свои сообщения правятся и удаляются из контекстного меню
  ленты (`editChatMessage`/`deleteChatMessage`, сигналы `chatMessageReceived`
  и `chatMessageRemoved`); удаление хранится tombstone (`version`, `deleted`)
  и скрывается у всех. При конфликте копия автора и присланное от автора
  состояние (`chat-update` с `sync=true` при `joinService`) главнее локальной
  БД и снимков хоста; чужие правки/удаления отклоняются и локально, и хостом.
- `CollabServiceDocument` — настройки сервиса: участники и полный список прав
  выбранного участника через `PropertiesListWidget`, описание права и
  глиф-кнопки сохранения/отмены справа от области «Участники / права»
  (сохранение применяет и настройки, и права); в списке участников всегда
  есть `all` без выданных прав; кнопка «Открыть документ». Включение, выключение,
  создание и удаление — только в `collab-services` (кнопки в строке).
  Общие настройки выделены рамкой и имеют отдельную глиф-кнопку сохранения;
  вторая кнопка внизу сохраняет настройки вместе с правами.
  `CollabWhiteboardDocument` отключает редактирование доски, если
  `effectiveRights` не дают ни одного права на правку.
- Документ `collab-guest-room` (`CollabGuestRoomDocument` и отдельный
  `CollabGuestRoomWidget`) удалён вместе с регистрацией в `WidgetsBuilder` и
  записями в `documents.yaml`. Гостевая очередь GNS теперь живёт прямо списком на
  вкладке «GNS Node» в `collab-network` (`host->serverGuests()`,
  `approveServerGuest`/`denyServerGuest` и чат с гостем через `GuestChatDialog`);
  очередь TCP/TLS-сервера — списком на вкладке «TCP/TLS Room». Кнопки гостей из
  «Сервисов»/карточки сервиса открывают документ `collab-network`.
- `CollabAuditDocument` (`collab-audit`) — отдельный журнал аудита.
  Без `collab.service` — серверный аудит по всем комнатам.
- `CollabLobbyDocument` (`collab-lobby`, «Лобби») — общий браузер комнат:
  все сервисы сервера, глиф/цвет документа, доступность, число участников и
  список «кто здесь», вход в комнату. Скрытые (`visibleInLobby=false`) не
  показываются; настройка не отключает уже подключённых участников.
- `CollabChatDocument` (`collab-chat`) — отдельный документ чата; чатов может
  быть много, каждый можно опубликовать как сервис. Без боковой панели
  каналов: история, сообщения и поле ввода. Standalone-чат хранит историю по
  `chat.id`, расшаренный — по `storageRef` единственного документа сервиса.
  В меню «＋» строки ввода — «Изображение…», «Видео…» и «Файл…» (произвольный
  файл, множественный выбор). Картинки, видео, любые локальные файлы из DnD и
  ссылки на локальные файлы из буфера обмена, а также картинка буфера по
  `Ctrl+V`/`Shift+Insert` и пунктом «Вставить» не попадают в текст черновика:
  они добавляются карточками в область вложений (`ChatAttachmentsArea`) над
  полем ввода. У каждой карточки есть превью/значок, имя, размер и кнопка `✕`
  (`ChatAttachmentRemoveButton`) для удаления. Отправка объединяет текст и
  markdown вложений в одно сообщение; отправить одни вложения без текста можно
  (Enter или кнопка отправки). После успешной отправки черновик и область
  вложений очищаются, при ошибке остаются. Одиночная картинка и видео рисуются
  своими блоками, произвольный файл — `!file[имя файла](media:<hash>)`; пачка из
  двух и более соседних вложений рисуется единой группой `AttachmentGroupWidget`
  (мозаика медиа и компактные строки файлов). Перетаскивание локальных файлов
  работает в **любой** точке `CollabChatWidget` (шапка, история, viewport ленты,
  редактор, область вложений и новые карточки через `ChildAdded`): сам виджет
  имеет `acceptDrops(true)` вместо ближайшего предка `DocumentArea`, а фильтр
  потомков пакетно добавляет все файлы через `ChatInput::addFileAttachments`
  (без ограничения первым файлом или лимита 20) и поглощает событие до глобального
  открытия документа. Сброс вне чата по-прежнему уходит `DocumentArea`. Открытие
  файла из истории запрашивает байты у пиров, сохраняет их во временный файл с
  исходным именем (`materializeFile(hash, fileName)`) и открывает системным
  приложением. Кнопка `😊` (`ChatInputEmojiButton`) открывает пикер эмодзи и
  стикеров (сетки выровнены слева вверх, заполнение слева направо сверху вниз):
  эмодзи вставляются в строку ввода, а стикер **сразу отправляется** отдельным
  сообщением `:пак/имя:` без изменения черновика в строке ввода. В истории
  такой токен — отдельный `Markdown::StickerBlock` с виджетом
  `StickerBlockWidget` крупным размером без артефактов текстовой строки; размеры
  берутся из `chat.yaml` (`metrics.stickerMaxWidth`, `stickerMaxHeight`,
  `stickerPlaceholderHeight`). Кнопка «Стикер-паки…» открывает `StickerPackDocument`.
- Медиа и стикеры (2026-12-25):
  - тип базы `collab_media` (`encrypted: false`, таблица `media_items`; личный
    медиа-кеш в `path.databases` текущего профиля для пересылаемых в чате
    картинок/видео, которые могут содержать личную информацию; общего пина
    `path.databases.collab_media.file` нет; старый SQLCipher-файл конвертируется
    или откладывается в `.encrypted.bak`) и
    `storage/collab_media_store.*` (`CollabMediaStore`): sha256-хеши,
    `media:<hash>` ссылки, дедупликация, лимит `chat.attachment.maxBytes`,
    квота `chat.media.maxBytes`, срок `chat.media.cacheDays`, LRU-очистка;
    при недоступной БД — сеансовый кеш в памяти. Сервис в `ServicesFactory`.
  - глобальные параметры (`Libs/CollabNet/collab_options.*`, константы в
    `SystemOptions`): `chat.media.maxBytes`, `chat.media.cacheDays`,
    `chat.attachment.maxBytes`, `chat.history.maxBytes`,
    `chat.media.autoDownload`, `chat.media.dbAlias`.
  - передача медиа в `CollabHostService`: `media-request`/`media-chunk` по
    32 КиБ на канале `assets` (2; fallback на `control` 0 только если канал 2
    не согласован). В `GnsPeerLink` есть FIFO-очередь исходящих кадров с
    досылкой на тиках `GnsRuntime` при `LimitExceeded` GNS (буфер GNS 512 КиБ),
    поэтому многокомпонентные пуши не теряют чанки; недостающие запрошенные
    объекты `CollabHostService` перезапрашивает каждые 3.5 с до 120 с. Сборка с проверкой
    `sha256` (`sendMediaToPeer`, `requestMedia`), пуш мелких статичных
    картинок с сообщением и снимком истории; `ChatMessage` хранит `kind` и
    `attachments[]`, журнал сохраняет их и `color`.
  - тип базы `stickers` (`packs`, `stickers`, `encrypted: false`) и
    `services/sticker_pack_service.*` (`StickerPackService`): CRUD паков и
    стикеров, добавление из файла/байтов (картинки, gif и короткие видео),
    токены `:пак/имя:` и `:<UUID пака>/имя:`, экспорт и импорт ZIP
    (`storage/zip_archive.*`, zlib CRC32/deflate). Стикер-паки самодостаточны:
    байты лежат в BLOB `stickers.data` с `mime` и `duration_ms`, от
    `CollabMediaStore` паки не зависят (указатель медиа-магазина нужен сервису
    только для разового бэкфилла строк старого формата с пустым `data`).
    `media_hash` (sha256) считается один раз при добавлении/приёме и хранится
    в строке. Чужие стикеры из сообщений (`kind="sticker"` или вложение
    `kind="sticker"`, байты передаются как обычное медиа через транспортный
    `CollabMediaStore`) получатель сохраняет в специальный пак `downloads`
    (`ensureDownloadsPack`, `saveDownloadedSticker`) с дедупликацией по
    `(pack_id, media_hash)`, обновлением `last_used_at` и LRU-пределом 500
    (`kDownloadsMaxStickers`); собственные стикеры туда не копируются.
    В ленте `CollabChatWidget` подаёт полное медиа через
    `BlockContext::stickerMedia` (gif — `QMovie`, видео — плей-карточка и
    `openStickerMedia` во временный файл для системного плеера).
  - `documents/sticker_pack_document.*` — `StickerPackDocument`
    (`xtype collab-sticker-pack`, класс `Content.Collab.StickerPackDocument`):
    управление через `DocumentRibbon` (новый пак через `NewStickerPackDialog`,
    открытие любой незашифрованной базы `stickers` или стандартной, сохранение в
    открытую или стандартную базу, комбо паков, группа «Стикеры» и «Обмен»).
    Документ владеет отдельным экземпляром `StickerPackService` для открытой БД,
    а чат всегда использует общий сервис стандартной базы `stickers`. Правки
    хранятся в рабочей модели до `save()`, закрытие изменённого документа
    предлагает сохранить; выделение Ctrl/рамкой, удаление Del/Backspace/Ctrl+X/меню,
    вставка Ctrl+V/Shift+Insert/меню («Вставить», «Вставить…»), переименование
    стикера диалогом `RenameStickerDialog` (двойной щелчок, меню или кнопка риббона). Экспорт берёт
    выделенные стикеры или все при пустом выделении. Информация и предупреждения
    выводятся через `controller->print*`, параметры пака также в «Свойствах».
    Теги `collab`, `collab-sticker-pack`, `collab-settings` (миграция `documents`).
- Видимость комнаты в коридоре — `ServiceDescriptor::visibleInLobby`
  (миграция `visible_in_lobby`). «Выгнать всех» исключает участников, кроме
  owner/admin/moderator, и не трогает их подключения.
- Сервис — ровно один документ (`ServiceDescriptor::document`); старый формат
  массива читается как первый документ. Диалог создания сервиса выбирает
  класс из документов с тегом `collab-shared-doc`, с поиском по классу и
  тегам. В базе `documents` добавлены `collab` для документов модуля,
  `collab-shared-doc` для расшариваемых и `collab-settings` для документов
  настроек.
- `ServiceDescriptor::maxParticipants` (2–64, default 16) и миграция
  `max_participants`: хост проверяет `runtime->peers.size() + 1` при
  `sync-request` и отвечает `access-denied` «Комната заполнена». Это лимит
  комнаты, отдельный от `collab.maxPeers`.

## Ограничения

- Сервисная доска синхронизируется через `BoardCrdtState` (`replica-op`) и
  персональные снимки `board-state` с проверкой покарточных прав
  (`board.card.*` + `item:<id>`), `board.card.delete`, `board.admin` и
  дифф-валидации снимка на сервере; принимаются снимки только от `hostPeer`.
  Гость не пишет сервисный `storageRef`. Проекция по правам чтения убирает
  `text`/`content`/`title` и помечает `restricted` (кроме полного снимка для
  принятого заместителя).
- В сервисной доске работают `BoardView::setReadOnly` (панорама правой кнопкой
  и зум сохраняются, мутации и локи запрещены), `setItemEditPredicate` и
  смонтированный click-through `CollabPresenceOverlay` с отправкой своего
  курсора по `collab.presence.cursorHz` и каноническим 32-hex `peerId`.
- E2E работает в двух режимах: pair-wise fallback и групповой `roomKey`
  (XSalsa20-Poly1305). Хост-авторитет рассылает ключ pair-wise, гости
  подтверждают ack; при подключении/отключении пира ключ и epoch ротируются,
  старые сообщения отклоняются. Релей содержимого не читает.
- Автоматический подъём резерва идёт через выборы с кворумом (`AuthorityElection`
  + `AuthorityVoter`); hot/cold standby, transfer/handback и переподключение
  клиентов подключены (шаг 21). Ограничение: 2 изолированных узла кворума
  не набирают; cold без снапшота стартует в read-only `degraded`.
- Presence (канал 7) поддерживает `star` (по умолчанию, AOI на ведущем) и
  `relay-tree` (шаг 22): чистая модель `Libs/Collab/fanout/fanout_router.*`
  (`FanoutRouter`), протокол `fanout-*` (`fanout_messages.*`) и бинарный
  конверт `RCF1` с неизменным внутренним `CGRP`. Ретранслятором можно назначить
  только узел с `collab.fanoutRelayAllowed=true` (параметр по умолчанию `false`),
  ширина и порог — `collab.fanoutWidth` (8) и `collab.fanoutThreshold` (16).
  Построение и назначение `fanout-assign` идут от ведущего с проверкой
  `epoch` и монотонным `topologyRevision`; релей не получает полномочий ведущего
  и не расшифровывает `CGRP`, подмена `origin` ловится AEAD-AAD внутри
  `CGRP` (блок `AAD1` в plaintext при непустом `extraAad`) и проверкой
  `innerGroupReplay`/`presence.seq`. На ветках `relay-tree` v1 курсоры идут
  всем детям ветви с `board.view` без позиционного AOI на релеях; недостижимые
  и неподтвердившие attach дети получают копии напрямую от лидера. Потеря
  релея перепривязывает детей без выборов и смены эпохи ведущего. Метрика
  `redcomplex.collab.fanout.relays` — gauge активных релеев,
  `redcomplex.collab.fanout.copies` — counter пересланных копий.
- Headless-сервер комнат `CollabRoom.exe` реализован (шаг 23, раздел 28 плана
  `docs/collab-servers/README.md`): цель `Servers/CollabRoom` на `QCoreApplication`
  без Qt Widgets/Gui, транспорт `--transport gns|tcp` (по умолчанию `gns` —
  `GnsPeerTransport`; `tcp` — многоклиентский `TcpPeerTransport` с TLS и
  `--insecure-dev` только для явного LAN теста) + общий `CollabE2ESession` (обязательный
  E2E и пароль комнаты), SQLCipher `room.db` (`SqlCipherRoomStore` через C API
  `sqlite3` и `sqlcipher::sqlcipher`) и QtCore-ядро `CollabRoomCore`
  (`Libs/Collab/room/`) — каталог, вход по `policy`/`roles`/`trustMode`, синхронизация
  доски (`board-state` с общим `RoomBoardRules` диффом/проекцией и `replica-op`
  через `BoardCrdtState`), текста, чата через общий `ChatJournal` (перенесён в
  `Libs/Collab/chat/`), локов, presence, дебаунс-снапшоты 2 с и flush на `quit`.
  `BoardCrdtState` перенесён в `Libs/Collab/board/`. Команда `collab-service join`
  умеет `address=<host:port>` и нормализует `peer=<hex>`. Оставленный объём 23.3
  (GUI-инвайты на сервере, `room-admin` на лету, медиа-чанки и полный фасад
  `CollabHostService` над `CollabRoomCore` с выборами между несколькими
  `CollabRoom`) описан в разделе 28 плана.
- Нагрузочный тест presence на 50+ пиров и сводка метрик в архиве диагностики
  доводятся шагом 24.
