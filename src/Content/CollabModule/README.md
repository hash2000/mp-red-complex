# CollabModule

Совместная работа поверх `CollabNetworkService` и `CollabService`: сетевой
режим узла, текст и доска. Сетевой слой общий, локальное состояние документов
хранится отдельно.

## Состав

- `services/collab_network_service.*` — единственный транспорт узла
  (`GnsPeerTransport`), выключатель `collab.enabled`, порт, обнаружение и
  доставка сигналов `peerConnected`/`messageReceived` сервисам. Сеть стартует
  выключенной; сохранённое `collab.enabled = true` транспорт не поднимает.
- `services/collab_e2e.*` — app-level E2E v1/1б: `ICollabCrypto`,
  `IdentityCollabCrypto`/`UsersCollabCrypto`, pair-wise конверт
  `[version][seq][payload]`, `ReplayGuard`, а также групповые
  `generateRoomKey`/`sealGroup`/`openGroup` (XSalsa20-Poly1305, `epoch`).
  `CollabNetworkService::send` использует групповой ключ, когда хост-авторитет
  его выдал и пир подтвердил ack; иначе — pair-wise. При смене состава ключ
  ротируется, старые epoch отклоняются.
- `services/collab_service.*` — общие `TextReplica`/`WhiteboardReplica`, сессии
  пиров и presence; транспорт берёт у `CollabNetworkService`, сам его не создаёт.
- `services/collab_options.*` — регистрация системных параметров `collab.*`
  (порт, `maxPeers`, presence, топология).
- `documents/collab_network_document.*` — документ `collab-network` («Сеть»):
  выключатель, peerId, порт и список соседей; `widgets/collab_network_widget.*`
  — его виджет с вкладками «Сеть» и «Рядом». Список соседей сохраняет
  выделение и обновляется только при изменении статуса; двойной щелчок
  подключается к узлу, показывает «в гостевой комнате»/«в лобби» и глиф-кнопку
  «В лобби»; отключённый узел остаётся строкой со статусом «отключен».
  В шапке — кнопки «Сервисы», «Лобби», «Гостевая комната», «Аудит».
  «Рядом» имеет журнал подключений, справку по причинам отключения и
  глиф-кнопку обновления. Автообнаружение в LAN независимо от сетевого режима:
  системный параметр и глобальная переменная `collab.discovery` по умолчанию
  `false`, управляется чекбоксом «Автообнаружение (LAN)» в шапке и командой
  `collab-network action=discovery, value=true|false` (переключается на ходу
  без перезапуска транспорта и сохраняется в `options.yaml`; ручное подключение
  по `host:port` работает при выключенном автообнаружении). Открытые из лобби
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
Изменения доски передаются как операции `add`/`move`/`remove` через
`ReplicaEngine` + `BoardCrdtState`/`CrdtStrategy`; связи — как
`connection-add`/`connection-remove`, а перестановка по z — как `order`
(у элемента нет поля `z`, порядок — это порядок массива `items`).
Полный JSON доски остаётся только
локальным состоянием и снапшотом, а не сетевым сообщением.
Для сервисной доски автоматически используется `storageRef` сервиса:
  файл загружается при открытии из лобби, сохраняется раз в минуту и при
  закрытии документа.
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
  `authority-transfer`, `authority-handback`, `standby-apply` (конверт v1).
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
- `CollabHostService` рассылает heartbeat локальных сервисов каждые 2 с и при
  подключении гостя; гость обновляет `AuthorityState` по heartbeat/changed,
  проверяет fencing по эпохе и peerId, при пропуске heartbeat переводит сервис
  в `degraded`, отвечает на claim через ack; смена эпохи сбрасывает аренды.
  Ведущий при подключении присылает `standby-apply` с дескриптором и политикой;
  при потере ведущего первый hot-заместитель поднимает сервис из резервного
  дескриптора с эпохой +1, восстанавливает политику доступа, сохраняет сервис
  в базу, включает `hosting`, публикует каталог и снимает старые аренды.
- `commands/collab_authority_command.*` — `collab-authority`:
  `status` (ведущий, эпоха, состав, заместители), `standby` (добавить
  заместителя; пока только hot) и `promote` (поднять сервис из резерва).
- `commands/collab_diagnostics_command.*` — `collab-diagnostics`: состояние
  сети, порт/peerId, число пиров и сервисов, каталог, аренды, presence и
  снимок метрик `redcomplex.collab.*`.
- `CollabHostService` публикует метрики `redcomplex.collab.services`, `.peers`,
  `.denied`, `.failover.count`, `.locks.held`, `.policy.revision`,
  `.presence.messages`, `.presence.dropped`, `.fanout.relays`,
  `.fanout.copies` через `Libs/Diag`.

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
- `CollabGuestRoomDocument` (`collab-guest-room`) — серверная гостевая
  комната: все подключения к серверу, ожидающие решения, с глиф-кнопками
  чата, принять/отклонить. При принятии запрашивается локальное имя с
  подставленным ником гостя; имя сохраняется в `collab_aliases`. Принятый
  участник получает доступ в лобби. Документ-синглтон, не привязан к сервису;
  открывается из «Сервисов» и «Сети».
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
  - глобальные параметры (`services/collab_options.*`, константы в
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

- Синхронизация элементов доски с пирами пока не реализована: сетевые штрихи
  `WhiteboardReplica` сохранены в сервисе, но `Board` их не передаёт.
- Доска хранится локально; общий доступ к документам — следующий этап.
- Реплики сервисных документов работают в памяти: `collab-text` и
  `collab-whiteboard` пока не отображают их как сервисные документы, а
  содержимое реплик не сохраняется в файл/буфер до синхронизации доски.
- Старый общий `CollabService` (текст/доска без сервисов) остаётся для
  прежнего режима; сервисные сообщения с полем `service` он игнорирует.
- Права применяются на уровне сервисного документа: разрешение на просмотр
  отсекает снимки, разрешение на редактирование проверяется до применения
  операций. Разделение заголовков и контента карточек (например, «гость видит
  только заголовки») появится вместе с синхронизацией доски.
- Оверлей курсоров готов как отдельный виджет, но ещё не встроен в `BoardView`:
  это произойдёт вместе с сервисной синхронизацией доски. В документе «Сервис»
  уже видны участники и их локальные имена.
- `BoardView` синхронизируется целым снимком (LWW), а не отдельными
  элементами; API прав карточек и администраторов готов и проверен, но сам
  `BoardView` пока не блокирует операции по `board.card.title.read`/
  `content.read` и не показывает встроенный оверлей presence.
- E2E работает в двух режимах: pair-wise fallback и групповой `roomKey`
  (XSalsa20-Poly1305). Хост-авторитет рассылает ключ pair-wise, гости
  подтверждают ack; при подключении/отключении пира ключ и epoch ротируются,
  старые сообщения отклоняются. Релей содержимого не читает.
- Автоматический подъём резерва использует первого hot-заместителя без сетевых
  выборов с кворумом. Cold-резерв и полноценная оркестрация transfer/handback
  ещё не подключены.
- Суперпиры/`relay-tree`, `CollabRoom` и нагрузочный тест presence на 50+
  пиров ещё не реализованы; `collab.fanout` зарегистрирован, но топология
  пока звезда.
