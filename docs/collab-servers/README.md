# План: сетевые сервисы и управление подключениями в CollabModule

- **Статус:** реализация мастер-плана завершена по коду и автотестам (шаги 1–14,
  16–18, 20–24 и код шага 19); фактическое состояние сверено с кодом 2026-12-30.
  Шаг 19 остаётся 🟡 только по ручным полевым проверкам за реальным NAT провайдера
  (в коде есть UPnP IGD/NAT-PMP, STUN из `collab.stunServers`, ручной внешний
  адрес `collab.externalAddress` и ICE custom signaling). Ручные проверки на
  двух физических сетях и двух ноутбуках здесь не выполнялись. Осознанно
  оставленный за пределами MVP объём (подэтап 23.3, голосовые звонки `Libs/Media`,
  страницы старой истории чата по запросу, PCP, позиционный AOI на ретрансляторах
  веток `relay-tree` v1, бинарный компактный формат курсора) перечислен в разделах
  18.2 и 28–29. Мастер-таблица шагов — раздел 20, детальные статусные блоки и
  выбранные решения — разделы 21–29.
- **Дата:** 2026-12-15, дополнение — 2026-12-16, ревизия UI/тегов — 2026-12-17,
  ревизия фактического состояния — 2026-12-30 (шаг 24).
- **Область:** `Content/CollabModule`, `Libs/Collab`, `Libs/Net`,
  точечные правки `Libs/Diag`, `Content/DiagnosticsModule`,
  `src/Executable/RedComplexLauncher` (бывший `src/Launcher`)
  и `src/Servers` (по плану шагов 16–24).
- **Опирается на:** [ADR сетевого слоя](../networking/README.md),
  [Board](../board/README.md), [Документы](../documents/README.md),
  [Контексты](../contexts/README.md), [Идентичность](../identity/README.md).

> **Как читать этот документ.** Раздел «Фактическое состояние на 2026-12-30», таблица шагов в разделе 20 и разделы 21–29 описывают реальный код и согласованный план (для уже выполненных шагов статусный блок в начале каждого раздела фиксирует итог). Разделы 1–13, 16–18 и критерии этапов в разделе 14 частично сохраняют исходную проектную спецификацию 2026-12-15/17: формулировки «сейчас», «уже», «нужно» внутри них описывают проект, если статус не исправлен явно в статусном блоке/таблице. Разделы 21–29 завершены; подэтап 23.3 описан отдельно в разделе 28.
> таблица шагов в разделе 20 и разделы 21–29 описывают реальный код и согласованный
> план. Разделы 1–13, 16–18 и критерии этапов в разделе 14 сохраняют исходную
> проектную спецификацию 2026-12-15/17: формулировки «сейчас», «уже», «нужно»
> внутри них описывают проект, если статус не исправлен явно в этой ревизии.

## Фактическое состояние на 2026-12-30

> **Итоговая ревизия шага 24 (2026-12-30).** Реализованы шаги 20, 21, 22, 23 и 24
> мастер-плана (и ранее шаги 16–19 на уровне кода/тестов):
> - Шаг 20 — покарточные ключи в CRDT и снимках, проекция контента/заголовка по
>   правам чтения (`restricted`), `board.card.delete`, read-only `BoardView` с
>   панорамой/зумом, `CollabPresenceOverlay` на сервисной доске и отправка своего
>   курсора, защита `origin`/`peer` (раздел 25).
> - Шаг 21 — подписанные сессионным ключом `authority-*` и `standby-*`, журнал
>   голосов `AuthorityVoter` в SQLCipher, выборы `AuthorityElection` с кворумом,
>   fencing по эпохе, hot/cold standby с согласием `collab.autoStandby`, transfer/
>   handback и `collab.handbackPolicy`, переподключение клиентов `RebindState`,
>   `collab.authority.<id>` (не в `options.yaml`), `CollabAuthorityBanner` и
>   секция «Резерв и ведущий» (раздел 26).
> - Шаг 22 — `FanoutRouter` и `relay-tree` для presence (канал 7): согласие
>   `collab.fanoutRelayAllowed` (дефолт `false`), прямые сессии ребёнок↔релей,
>   вложенный `CGRP` с привязкой `origin` через `AAD1` и `innerGroupReplay`,
>   безсбоевый перенос ветвей, живые метрики `fanout.relays`/`fanout.copies`
>   (раздел 27). На ветках `relay-tree` v1 курсоры идут детям ветви без
>   позиционного AOI на промежуточных релеях.
> - Шаг 23 — headless `CollabRoom.exe` на `QCoreApplication` без Qt Widgets/Gui:
>   `BoardCrdtState`, `ChatJournal`, E2E и `CollabE2ESession` перенесены в
>   `Libs/Collab`; серверные правила прав/проекции вынесены в общий `RoomBoardRules`
>   и делегируются и `CollabHostService`, и `CollabRoomCore`; SQLCipher `room.db`
>   через `SqlCipherRoomStore`, обязательный E2E и пароль комнаты, stdin
>   `status`/`reload`/`quit`, `--upnp`, `collab-service join` с `address` (раздел 28).
>   Оставшийся объём подэтапа 23.3 перечислен в разделе 28.
> - Шаг 24 — метрики `failover.duration_ms` (и `failover.duration_sum` counter),
>   реальные NAT-метрики (`nat.mapped`/`nat.mappings`/`nat.failures`/`nat.cgnat`)
>   и gauge `net.relayed` (число GNS-сессий с флагом `Relayed`); `fanout.relays`
>   и `fanout.copies` больше не жёстко нулевые. Команда `collab-diagnostics`
>   получила `format=table|json` и расширенные поля. В `DiagnosticsService`
>   добавлены безопасные `BundleContributor` с изоляцией ошибок и защитой
>   штатных ключей манифеста; `CollabHostService` регистрирует секцию `collab`
>   через фабрику в `ServicesFactory` (`ServicesFactory` не будит сеть, пока
>   `CollabHostService` не создан), секция записывается в `manifest.json` под
>   ключом `extra.collab` без токенов, содержимого документов и полного ACL.
>   Нагрузочные проверки presence: детерминированная модель на 60 и 120 узлах
>   (30 с модельного времени при 10 Гц, отдача корня `relay-tree` в >= 5 раз ниже
>   звезды, AOI в `star`, latest-wins на медленном узле и TTL 5000 мс) и живой
>   поток 16 клиентов на 16 реальных `LoopbackTransport` с `QTimer` 10 Гц и
>   очисткой курсоров отключённых пиров (`testFanoutLoad_Model60And120Nodes` и
>   `testPresence_Load16NodesLiveLoopback`). Поле-стенд из 50 реальных процессов
>   на нескольких машинах здесь не поднимался — процедура и ожидаемые числа
>   описаны ниже в разделе 29.


> **Обновление 2026-12-29:** выполнены **шаг 16** (независимое автообнаружение:
> `collab.discovery` по умолчанию `false`, чекбокс «Автообнаружение (LAN)» в
> `collab-network`, живое переключение без рестарта транспорта, команда
> `action=discovery`, удалён тестовый чекбокс «Принудительное обнаружение»),
> **шаг 17** (`sharedServiceDescriptor` и синхронизация `title`/`location` и
> шапки чата с `ServiceDescriptor::name` у владельца и гостя, обновление по
> `catalog-changed`) и **шаг 18** (документ-синглтон `collab-invites` с таблицей
> выданных приглашений и статусами, миграция `20261229120000` хранения токена и
> `collab_invite_uses`, сигнал `invitesChanged`, атомарный `consumeInvite`,
> неблокирующий `acceptInviteAsync` с выбором сервера по `host:port` и исправленный
> синхронный `acceptInvite`, поля `address`/`port` в `PeerSessionInfo`, кнопки
> входа из «Сети» и «Сервиса», теги без `collab-shared-doc`, `collab-invite
> action=open`). Прогон на 2026-12-29: наборы `collab` (3 исполняемых теста, в
> `TestCollabNetwork` 70 функций), `net`, `ui` (7 исполняемых тестов) и `engine`
> — 100% зелёные; цель `RedComplexLauncher` (тогда `Launcher`) собирается. В коде также реализована серверная
> и автотестовая часть **шага 19** (NAT/ICE: см. статус в строке 19 таблицы
> раздела 20 и блок «Статус реализации» в разделе 24; ручной полевой стенд в
> двух реальных сетях ещё не выполнялся). Ниже в этом разделе сохранён текст среза на
> 2026-12-28 — формулировки «сейчас не сделано» про discovery и имена вкладок
> относятся к дате среза, актуальный статус см. в строках 16–17 таблицы раздела 20.

Легенда: ✅ реализовано, 🟡 частично (модель или серверная часть есть, интеграция
не завершена), ❌ не реализовано. Сборка и тесты при этой ревизии не запускались
(меняется только документация); выводы сделаны по исходникам, миграциям,
CMake/manifest-файлам и тестовым слотам.

### Что осталось — проверка предположения

> **Исторический срез на 2026-12-28.** Весь подраздел ниже (включая пункты про
> отсутствие `CollabRoom` в `src/Servers`, отсутствие `standby` колонок, старые
> `authority-*` и т. п.) сохранён как снимок проекта до шагов 20–24 и дополнения
> TCP/TLS от 2026-12-30. Актуальное состояние см. в блоках статуса выше и в
> разделах «Фактическое состояние на 2026-12-30», «Актуальное дополнение
> (2026-12-30)» и статусных шапках разделов 25–29.

Перечисленные в запросе остатки шагов 9–10 действительно не завершены, но
предположение «остались только они» неполное:

1. **Внутри шага 9 открыто больше, чем «выборы и cold»:**
   - Сетевой `authority-heartbeat` каждые 2 с и обработка `heartbeat`/`changed`
     на клиенте **уже есть**. Но `AuthorityElection` не используется
     `CollabHostService`: на `authority-claim` узел сразу отвечает одиночным
     `authority-ack` (если `state.acceptEpoch(epoch)`), а входящие
     `authority-ack` никто не обрабатывает. В кодеке `encodeClaim` нет подписи,
     `users->signMessage` не применяется. Журнала «я уже голосовал в этой эпохе»
     нет, поэтому один голосующий может подтвердить двух кандидатов.
   - `shouldPromote` сравнивает `successors.first()` с `localSubject()`
     (`user:<hash>`), а `leader` хранится как hex `peerId` (`localHolder()`):
     идентификаторы участника и узла в протоколе авторитета смешаны.
   - `promoteStandby` повышает эпоху на `standby->authority.epoch + 1` (не на
     фактической последней эпохе heartbeat) и меняет локальное состояние, но
     **не рассылает `authority-changed` по сети** и **не переводит клиентов на
     нового лидера**: у остальных гостей `runtime->hostPeer` остаётся мёртвым
     пиром, `connectTo` к новому ведущему не вызывается. Старый ведущий
     (`runtime->hosting == true`) игнорирует `heartbeat`/`changed` другого
     лидера — fencing при разделении/слиянии сети на нём не работает.
   - `standby-apply` отправляется **каждому** вошедшему в сервис пиру вне
     зависимости от `successors` и `collab.autoStandby` (`ask`/`always`/`never`
     зарегистрирован, но в рантайме не читается), содержит только дескриптор
     и политику. Сообщения и кодека `standby-offer` нет. Колонки `mode` и
     `accepted` таблицы `collab_deputies` при сохранении жёстко равны `'hot'` и
     `0`, при чтении игнорируются (`ServiceAuthority::successors` — просто
     `QStringList`); `standby` из `collab-authority` принимает только `hot`.
     Резервные дескрипторы/политики хранятся только в памяти и переживают
     перезапуск лишь после `promoteStandby` (когда сохраняются как свой сервис).
   - Методы `AuthorityState::prepareTransfer`/`commitTransfer`/`handback` и
     кодеки `encodeTransfer`/`encodeHandback` написаны, но `handleAuthorityMessage`
     их не вызывает, команда `collab-authority` для `transfer`/`handback` возвращает
     «действие пока не реализовано», кнопок передачи/возврата в UI нет.
   - Уведомлений нет: `authorityChanged(serviceId)` эмитится, но **не имеет ни
     одного подписчика**; глобальная переменная `collab.authority.<serviceId>`
     не записывается; баннеров «Ведущий…/Нет ведущего» в документах нет.
2. **Внутри шага 10:**
   - Маршрутизация `presence` (канал 7) поддерживает `star` и `relay-tree`
     (`FanoutRouter` в `Libs/Collab/fanout`, `fanout-offer/accept/decline/assign/
     attach/attached/detach/capability`, суперпиры только с согласия
     `collab.fanoutRelayAllowed`, прямые сессии ребёнок↔релей, гибридная звезда
     для недостижимых детей; раздел 27). Документные мутации и управление
     остаются звездой через ведущего.
   - Метрики `redcomplex.collab.services`, `.peers`, `.denied`, `.failover.count`,
     `.locks.held`, `.policy.revision`, `.presence.messages`, `.presence.dropped`
     реально обновляются; `.fanout.relays` — реальный gauge активных релеев,
     `.fanout.copies` — counter пересланных копий. Остаётся
     `redcomplex.collab.failover.duration_ms` (шаг 24).
   - `collab-diagnostics` печатает таблицы в консоль и снимок метрик
     `redcomplex.collab.*`. В `DiagnosticsService::buildBundle` состояние
     Collab не попадает (`DiagnosticsBundleRequest` заполняется только
     стандартными полями и `profile`/`previousCrash`). Нагрузочного теста
     presence на 50+ пиров нет.
   - `src/Servers` содержит только `Rendezvous` (`Rendezvous.exe` — запуск
     TCP `RelayServer`, не комнатный сервер). `src/Servers/CMakeLists.txt`
     подключает только `Rendezvous`. `CollabHostService` и `BoardCrdtState`
     живут в `Content/CollabModule` (`RedComplexCollabModule` линкует Qt Widgets
     и `DocumentsUI`) и не могут напрямую использоваться консольным
     `QCoreApplication`-сервером.
3. **Остатки шагов 6–8 (вне перечисленных в запросе двух групп):**
   - `CollabPresenceOverlay` написан, но **нигде в `src` не создаётся**.
     `CollabHostService::sendPresence` вызывается только в тестах; из UI
     `CollabWhiteboardDocument` курсоры не отправляются (отправка из
     `CollabService::sendPresence` тоже не вызывается виджетами). Замки
     карточек при этом работают и отображаются через `BoardItem::remoteLocked`.
   - `canBoardCard` вызывается только из тестов. Приём операций доски на
     сервере (`board-upsert`/`board-remove` и CRDT-операции реплики) проверяет
     общий `canPeerEdit` (ключ редактирования класса документа), а не ключи
     `board.card.move`/`content.edit`/`title.edit` конкретного `itemId`.
     `canPeerEditItem` для блокировок тоже передаёт общий ключ редактирования,
     а не ключ конкретного действия. Скрытия `board.card.content` по праву
     `board.card.content.read` при рассылке снимков/состояния нет.
   - В `CollabWhiteboardDocument::applyRights` наблюдателю ставится
     `view->setAttribute(Qt::WA_TransparentForMouseEvents, true)` — это
     отключает и панораму/зум, хотя по контракту `board.view` их разрешает.
4. **Прочие пункты проекта, которые ещё не реализованы (не все обязательны для
   ближайшего плана):**
   - `instanceId` отсутствует в `TransportConfig`, `PeerInfo`, `Hello` и маяке.
     Два процесса одного пользователя имеют один `peerId`: маяк соседа
     отбрасывается по совпадению `peerId` (`instanceId` в `collab_network` БД
     существует, но таблица `collab_network` `CollabStorage` вообще не читает
     и не пишет).
   - Формат маяка — `RCD1` с полями `app`, `peer`, `name`, `port`, `version`
     (не `RCD2` с `instance`/`rev`/`flags`), принимаются только UDP/IPv4-маяки;
     rate-limit «5 пакетов/с» и внеочередной `announceNow` при смене каталога
     не подключены.
   - Один сервис = один `ServiceDescriptor::document` (вход в сервис проверяет
     `document.id == targetDocument`). Интерфейса `IServiceKind` и обработчиков
     `media`/`game`/`stream` нет; отдельного сокета `dedicated` и фаз `Draining`
     до 30 с / `goingAway` / `service-status` нет. `fixed`/`auto` сохраняются
     в дескрипторе, но слушающий сокет узла остаётся один (`collab.listenPort`).
   - Живых звонков (`Libs/Media`: голос, видео, экран) нет — реализованы только
     файловые/медиа-вложения и стикеры чата. Подписки на каналы/ветки чата,
     gossip-чат и deep link `redcomplex://join/...` не реализованы.

### Сводная таблица компонентов

| Компонент | Статус | Что есть в коде | Чего не хватает |
|---|---|---|---|
| Сетевой режим и транспорт | ✅ | `CollabNetworkService` (`collab.enabled`, порт, `maxPeers`, общий `GnsPeerTransport`, старт всегда выключенным), `ConnectByIPAddress` IPv4/IPv6, E2E и `roomKey` через общий `CollabE2ESession`, `transportStats()` и `relayedSessionCount()` | `dedicated`-сокет на сервис не открывается (один слушающий сокет узла) |
| Автообнаружение LAN | ✅ | Независимый `collab.discovery` (дефолт `false`, глобальная переменная и `options.yaml`), живое off→on/off без рестарта транспорта, чекбокс `CollabNetworkDiscoveryCheck` в `collab-network` и `network.discovery`, команда `collab-network action=discovery` (шаг 16, раздел 21) | — |
| Каталог, сервисы, права сервиса | ✅ | `ServiceCatalog`, `catalog-request/response/changed`, `collab.db` (SQLCipher), CRUD/жизненный цикл в `CollabHostService`, `AccessPolicy`, `CollabAccessService`/редактор матрицы | `Draining`/`goingAway`, `dedicated`-сокет, `IServiceKind` |
| Права карточек и presence в доске | ✅ | Общие `RoomBoardRules` (`RoomBoardRules::rightsForSubject`/дифф/проекция) на сервере, `board.card.*` + `item:<id>`, `board.card.delete`, скрытие `text`/`content`/`title` с `restricted` и персональные ревизии, `BoardView::setReadOnly` (панорама и зум работают) и `setItemEditPredicate`, смонтированный click-through `CollabPresenceOverlay` и отправка курсора по `collab.presence.cursorHz`, канонический `peerId` и доверие `peer` только от хоста (шаг 20, раздел 25) | — |
| Приглашения и `collab-invites` | ✅ | Токен с подписью/TTL/uses, миграция `20261229120000` (`token` + `collab_invite_uses`), `collab-invites` документ-таблица статусов и виджет без вывода токена в колонках, `invitesChanged`, атомарный `consumeInvite`, неблокирующий `acceptInviteAsync` по точному `address` (шаг 18, раздел 23) | — |
| Названия вкладок и заголовков | ✅ | `sharedServiceDescriptor`, синхронизация `title`/`location` и шапки чата с `ServiceDescriptor::name` у владельца (в т.ч. из лобби) и гостя, обновление при переименовании/`catalog-changed`, канонический `collab.host` (шаг 17, раздел 22) | — |
| NAT / выход в интернет | 🟡 код и тесты готовы, ручной стенд за NAT провайдера не выполнен | UPnP IGD + NAT-PMP (`NatPortMapper`), детект двойного NAT/CGNAT, `collab.natMode` (`off` по умолчанию), `collab.stunServers` + собственный `StunClient` (RFC 5389), ручной внешний адрес `collab.externalAddress`, GNS ICE `ConnectP2PCustomSignaling` и ручной код `RCSI1`/JSON, кнопка копирования внешнего `host:port` и объяснённый диалог ICE-кода (шаг 19, раздел 24) | Полевой стенд «Wi-Fi провайдера + мобильный интернет»; PCP не реализован; TURN параметры профиля не выведены (есть резервный TCP `RelayTransport`) |
| Отказоустойчивость | ✅ (в пределах кворума) | Подписанные сессионным ключом `authority-*`, `AuthorityVoter` с персистентным журналом, `AuthorityElection` в сети с кворумом `floor(n/2)+1`, fencing мутаций по эпохе и активному лидеру, hot/cold standby с согласием и снапшотами, двухфазный transfer/handback, переподключение клиентов, `collab.authority.<id>` и баннеры/UI (шаг 21, раздел 26) | Изолированная пара из 2 узлов не набирает кворум (`noQuorum` — честное ограничение большинства); полевой 2-процессный стенд здесь не выполнялся |
| Суперпиры / `relay-tree` | ✅ | `FanoutRouter`/`fanout_messages`/`RCF1` в `Libs/Collab/fanout`, `collab.fanout` + `fanoutRelayAllowed`/`Width`/`Threshold`, согласие и гибридная звезда, прямые сессии, слепая пересылка `CGRP` с защищённым `origin`, дедуп и перепривязка без смены лидера/эпохи, живые метрики и сетевой тест (шаг 22, раздел 27) | Без позиционного AOI на промежуточных релеях v1 (см. раздел 27) |
| `CollabRoom` | ✅ MVP | `CollabRoom.exe` (`QCoreApplication` без Widgets/Gui в линковке), `CollabE2ESession`, `CollabRoomCore` + общие `RoomBoardRules`, `SqlCipherRoomStore` (`room.db`), CLI и stdin `status`/`reload`/`quit`, `--upnp`, проверенные рестарт/ACL/чат/пароль (шаг 23, раздел 28) | Подэтап 23.3: GUI-инвайты по токену на сервере, `room-admin` на лету, медиа-чанки на сервере и полный фасад `CollabHostService` над `CollabRoomCore` с выборами между несколькими `CollabRoom` |
| Метрики, диагностика, нагрузка, доки | ✅ (автотесты; ручной стенд 50 процессов — инструкция) | `collab-diagnostics format=table\|json`, живые метрики включая `failover.duration_ms`, реальные `fanout.relays`/`fanout.copies` и NAT/`net.relayed`; `BundleContributor` в `DiagnosticsService` и секция `extra.collab` через `ServicesFactory`; модель нагрузки 60/120 и живой поток 16 клиентов на LoopbackTransport (шаг 24, раздел 29) | Многомашинный ручной стенд 50 процессов не запускался здесь (процедура в разделе 29) |

### Подтверждённые причины четырёх ранее заявленных проблем (архив диагностики 2026-12-28 — все четыре устранены в шагах 16–18 и 20)

1. **Включение сервера включает автообнаружение.** В `collab-network` сейчас два
   чекбокса: «Сетевой режим» (`collab.enabled`) и тестовое «Принудительное
   обнаружение» (`collab.forceDiscovery`, не зарегистрировано в
   `SystemOptionsRegistry`, не сохраняется в `options.yaml`). При этом
   `CollabNetworkService` считает `config.lanDiscovery = readBool("collab.discovery", true)`
   (дефолт `true` и в `collab_options.cpp`, и fallback в `startTransport`), а
   `config.discoveryAnnounce = (collab.server || collab.forceDiscovery)`.
   Переменную `collab.server` сам `CollabHostService` выставляет в `true`, как
   только у узла есть сервисы (`rebuildAdvertisedCatalog` и конструктор).
   Поэтому сеть + любой сервис сразу объявляют узел мультикаст-маяком, хотя
   `collab.discovery` в UI вообще не выведен. Дополнительно в
   `GnsPeerTransport::setLanDiscoveryEnabled` поле `config.lanDiscovery` не
   обновляется, а `startDiscovery()` проверяет `!config.lanDiscovery`: если
   транспорт стартовал с выключенным discovery, включить его на ходу без
   рестарта транспорта нельзя. План исправления — раздел 21 (шаг 16).
2. **Вкладки чата/доски не получают имя сервиса.** Поток открытия из лобби:
   `CollabLobbyWidget::enter` → `enterLobbyService` → сигнал
   `enterServiceRequested` → `CollabLobbyDocument::openRoom` → команда
   `documents action=create` без `title`. `WidgetZoneCommand` подставляет
   `typeInfo->title` («Чат»/«Доска»), а `MainWindow::createWidget` вызывает
   `document->setTitle(title)` **после** `setContext()`/`onContextAttached()`,
   перезаписывая любой заголовок, поставленный в `onContextAttached`.
   Дальше:
   - `CollabChatDocument::onContextAttached` пишет `location`, но не `title`.
     `CollabChatWidget::updateTitle` ищет имя через `host->service(serviceId)`,
     а `CollabHostService::service()` возвращает только `localCatalog`. Поэтому
     владелец через лобби видит имя в шапке чата (`channelTitle`), но не во
     вкладке; удалённый гость не находит дескриптор и получает «Чат» и там,
     и там. При переименовании сервиса шапка тоже обновляется только по
     `Feed::Model::appended` или ручному `refresh()`.
   - `CollabWhiteboardDocument` берёт заголовок из `state.title` файла/буфера
     (`applyBytes`, `openFile`, `openBuffer`, `bindSharedStorage` →
     `setPathVariable`, где `location` перезаписывается путём к файлу) или
     оставляет «Доска». Для сервисной доски и у владельца, и у гостя он не
     синхронизируется с `ServiceDescriptor::name`, а `bindSharedStorage` тоже
     ищет дескриптор через локальный `service()`. План исправления — раздел 22
     (шаг 17).
3. **Приглашения есть только сервисно и в консоли, без документа статусов.**
   `collab-invite` реализует `create`/`list`/`revoke`/`verify`/`accept`; UI
   выпуска, списка и отзыва приглашений нет (`CollabServiceWidget` знает только
   visibility `invite` и кнопки гостевой комнаты/аудита). В базе `collab_invites`
   хранятся `jti`, `service_id`, `role`, `issuer`, `issued_at`, `expires_at`,
   `max_uses`, `uses`, `revoked` — **сам токен не сохраняется**, поэтому после
   создания его нельзя скопировать повторно. Статус в таблице нигде не
   вычисляется: команда `list` показывает сырые поля. Сигнала `invitesChanged`
   нет (`createInvite`/`revokeInvite` не эмитят сигналов изменения приглашений,
   `redeemInvite` эмитит только `rolesChanged`); `loadInvites` требует точного
   `service_id` и при пустом id возвращает пустой список. История принявших
   есть только косвенно в `collab_audit` (`action='invite.redeem'`,
   `details=<jti>`). Дополнительные дефекты `acceptInvite`:
   - если узел уже подключён хоть к одному пиру, берётся `connected.first().id`
     независимо от переданного `address` — redeem уйдёт не тому серверу;
   - ожидание подключения и ответа сделано через вложенные `QEventLoop` до 5 с
     каждое на потоке вызывающего (при вызове из UI замораживает окно).
   Также `sendInvite(peer, token)` на самом деле отправляет не «оффер
   приглашения», а сразу `invite-redeem` получателю — название метода вводит в
   заблуждение, отдельного протокола доставки/ожидания принятия нет. Поэтому
   базовые статусы таблицы — жизненный цикл токена (активно/исчерпано/истекло/
   отозвано), а сведения о факте принятия выводятся отдельной колонкой.
   План — раздел 23 (шаг 18).
4. **NAT сейчас не пробивается и интернет-P2P не включён.** В `buildUserConfig`
   и `startTransport` `enableP2P` остаётся `false`, поэтому `CreateListenSocketP2P`
   и ветка `ConnectP2P` в `CollabNetworkService` никогда не используются.
   Ручной `connect` принимает только числовой `host:port` (`parseAddress` через
   `QHostAddress::setAddress` — доменные имена не резолвятся). В GNS:
   - vcpkg-фича `ice` включена (`vcpkg.json`), нативный ICE-клиент скомпилирован;
     но `P2P_STUN_ServerList` по умолчанию равен `""` — без явной настройки
     STUN серверов reflexive-кандидаты не собираются;
   - `ConnectP2P` без Steamworks требует signaling-сервис; open-source GNS не
     поставляет signaling — нужен `ConnectP2PCustomSignaling` +
     `ReceivedP2PCustomSignal` и транспорт сигнальных кадров между пирами;
   - комментарии в `GnsPeerTransport` и `docs/networking/README.md` обещают
     отказоустойчивый SDR-релей через `InitRelayNetworkAccess()`, но в open-source
     сборке SDR-код Valve закрыт и не входит в библиотеку (`README_P2P.md`
     GameNetworkingSockets прямо это указывает) — рассчитывать на SDR нельзя.

План вариантов и выбранная стратегия без обязательного сервиса — раздел 24
(шаг 19).

UI-модель, фактически присутствующая в дереве:

- **`collab-services`** — таблица сервисов: статус, глиф/цвет документа,
  название; включение/выключение и удаление в строке; открытие — двойной щелчок;
  кнопки «Лобби»/«Гостевая комната» (см. `CollabServicesDocument`).
- **`collab-service`** — один сервис = один документ. Имя/порт/видимость/
  доверие/`visibleInLobby`, участники и права, сохранение общих настроек и
  настроек с правами раздельно; кнопки гостевой комнаты и аудита, «Выгнать всех».
  Вкладок «Заместители» с передачей/возвратом и «Журнал» в том виде, как в
  разделе 11.1, нет.
- **`collab-network`** — «Сеть» с чекбоксами «Сетевой режим» и «Принудительное
  обнаружение», полями состояния/`peerId`/порта и кнопками «Сервисы», «Лобби»,
  «Гостевая комната», «Аудит», DevTools; «Рядом» со списком узлов, журналом
  подключений и кнопками лобби/чата с гостем до входа.
- **`collab-lobby`**, список гостей на вкладке «GNS Node»/`TCP/TLS Room` документа
  `collab-network` и **`collab-audit`** — лобби всех комнат, подтверждение гостей
  (`✓`/`✕`; отдельный документ `collab-guest-room` удалён) и серверный/сервисный аудит
  с копированием JSON (`collab-audit` не-синглтон, открывается и с параметром
  `collab.service`, и без него).
- **`collab-chat`** — чат v1 (отдельный `collab_chat` файл на историю/сервис),
  редактирование/удаление своих сообщений, файловые и медиа-вложения, стикеры;
  можно публиковать как сервис.
- **`collab-text`**, **`collab-whiteboard`**, **`collab-sticker-pack`**,
  **`collab-devtools`** — совместный текст, сервисная/локальная доска, пакеты
  стикеров и отладка событий Collab.
- Теги хранятся в таблице `document_tags` базы `documents` и задаются миграциями
  `src/Configurations/database_types/migrations/documents/`: `collab`,
  `collab-settings`, `collab-shared-doc` (только text/whiteboard/chat; диалог
  создания сервиса фильтрует по `collab-shared-doc`). Новый документ
  `collab-invites` должен получить `collab` и `collab-settings`, но **не**
  `collab-shared-doc`.

Приложение — сервер с сервисами: пользователь включает сетевой режим, публикует
документы как сервисы и выдаёт другим пользователям права. Ниже сохранена
проектная спецификация управления этим хозяйством; фактические отличия и порядок
доработки зафиксированы в разделах 20–29.

Коротко о решениях:

- обнаружение двухфазное: маяк отвечает «кто рядом», каталог — «что есть»,
  права — «что можно мне»; в маяке нет ни прав, ни карточки;
- сервис — публикация документа внутри узла; по умолчанию один порт на узел,
  сервисы различаются `serviceId`;
- права — объявленные классом документа ключи, наследование по ключам от `all`
  к пользователю и от сервиса к карточке, явный `deny` важнее;
- блокировка — аренда на намерение редактировать, а не на клик;
- presence — эфирный поток latest-wins с курсорами и локальными именами;
  псевдоним никогда не уходит в сеть;
- масштаб: звезда — 16 пиров по умолчанию (`collab.maxPeers` настраивается),
  дальше суперпиры или сервер; топология перераспределяет нагрузку, а объём
  уменьшают подписки, AOI и коалесинг;
- заместители — упорядоченный список, эпоха и кворум; автовозврата власти нет;
- управление — «Сеть», «Сервисы», «Сервис», дополненные «Лобби», «Гостевая
  комната», «Аудит» и «Приглашениями» (`collab-invites`, шаг 18 реализован).

## Актуальное дополнение (2026-12-30): TCP/TLS транспорт `CollabRoom` и надёжный sync чата

Этот раздел описывает **текущее** поведение `CollabRoom`/`CollabRoomServer` и
приоритетнее одноимённых пунктов ниже, где `CollabRoom` описан как работающий
только на GNS или только с `syncHistory(500)`. Подробности мобильного клиента —
в [документе мобильного чата](../mobile-chat/README.md).

### Транспорт сервера: `gns` по умолчанию, `tcp` по выбору

`CollabRoomServer` больше не создаёт `GnsPeerTransport` безусловно:

- `--transport gns|tcp` (по умолчанию `gns` — текущее поведение не ломается).
  На сервер можно передать внешний `CollabRoomServer::TransportFactory`
  (`setTransportFactory` до `start()`), что используют интеграционные тесты и
  специальная композиция.
- `tcp` поднимает новый многоклиентский `TcpPeerTransport` (`src/Libs/Net/tcp/`)
  в серверном режиме (`IPeerTransport`) на `QTcpServer`/`QSslSocket` поверх
  стандартного `PeerConnection` handshake и `CollabE2ESession`. Старый парный
  `RelayServer` (`paired`) здесь не используется. У **headless** `CollabRoom.exe`
  моста в GNS mesh нет: клиенты, желающие попасть в эту отдельную TCP-комнату,
  подключаются к ней в TCP-режиме (desktop — явным выбором `collab.transport = tcp`
  + адрес `host:port`, мобильный клиент — режимом TCP/TLS по умолчанию).
  У **встроенного в Launcher** `CollabRoomHostService` поверх той же `CollabRoomCore`
  работает мост `CollabRoomChatBridge` в общее пространство сервисов узла
  `CollabHostService` — см. ниже раздел «Мост общего пространства чатов узла».
- `CollabNetworkService` тоже выносится из монолитного UI-модуля в non-UI цель
  `RedComplexCollabNet` (`src/Libs/CollabNet/`) и может работать без GNS: все
  обращения к `GnsPeerTransport`/`dynamic_cast`/P2P custom signaling защищены
  `#if defined(REDCOMPLEX_WITH_GNS)`. При выключенном `RedComplex_ENABLE_GNS`
  GNS-only операции клиента возвращают понятный отказ, а `--transport gns` на
  сервере — отказ старта с подсказкой переключиться на `--transport tcp`.
  Общий набор каналов и features берётся из `CollabDefaults::defaultChannelSpecs()` /
  `CollabDefaults::defaultCollabFeatures()` (`Libs/Collab/collab_channels.h`).

### Параметры запуска `CollabRoom.exe`

| Параметр | Значение по умолчанию | Назначение |
|---|---|---|
| `--transport gns\|tcp` | `gns` | Выбор транспорта сервера комнат |
| `--port <порт>` | `0` (эфемерный) | TCP-порт `TcpPeerTransport` (или listen port GNS); фактический порт — в `COLLAB_ROOM_READY port=<p>` и `<data-dir>/port` |
| `--bind <адрес>` | `0.0.0.0` / `Any` (все интерфейсы) | Адрес привязки TCP-слушателя (ранее парсился, но игнорировался; для эмулятора/других машин сервер должен слушать доступный интерфейс, а не только `127.0.0.1`) |
| `--tls-cert <путь PEM>` | — | Сертификат сервера для `--transport tcp` (при включённом TLS) |
| `--tls-key <путь PEM>` | — | Закрытый ключ сервера (PEM) |
| `--insecure-dev` | выключен | Явный dev-only режим **открытого TCP без TLS** на LAN. По умолчанию выключен: без `--insecure-dev` TCP-сервер требует TLS и файлы `--tls-cert`/`--tls-key`, иначе отказывается стартовать. При включении печатает громкое `qWarning()` предупреждение и помечает `insecureTcp`/`transport` в статусе |
| `--room-password-file <путь>` | — | Файл пароля комнаты, проверяемого handshake (`PeerConnection`) |
| `--data-dir`, `--key-file`, `--db-key-file`, `--config`, `--import-room`, `--name`, `--max-participants`, `--max-peers` | прежние | Без изменений (`server.seed`, `db.key`, `room.db` — как раньше) |

`--upnp` применяется только к GNS-режиму. В `status`/`status.json` добавлены поля
транспорта; ключ TLS, `dbKeyHex`, пароли комнаты, seed-фразы и содержимое
`server.seed` **никогда не пишутся в лог, stdout или `status.json`**. Параметра
`--password` в argv по-прежнему нет (секрет не попадает в командную строку и
список процессов).

Пример dev-запуска для эмулятора Android (TLS отключён **только** для теста LAN):

```powershell
./build/x64-Clang-Debug/CollabRoom.exe --transport tcp --insecure-dev --bind 0.0.0.0 --port 49000 --data-dir D:/temp/chat-room --room-password-file D:/temp/room.pass --config D:/temp/chat-room.json
```

Из эмулятора Android хост машины разработчика доступен как `10.0.2.2` (не
`127.0.0.1`); сервер при этом слушает `0.0.0.0`. На физическом телефоне указывается
реальный сетевой адрес сервера. Пример production TLS:

```powershell
CollabRoom.exe --transport tcp --bind 0.0.0.0 --port 49000 --tls-cert server.pem --tls-key server.key --data-dir /srv/redcomplex-room --room-password-file /srv/room.pass --config rooms.json
```

### Протокол чата: старый и новый одновременно

Сервер сохраняет прежний протокол (`catalog-request`, `sync-request` →
`room->peers` + `access-effective` + снапшоты + `journal->syncHistory(500)` отдельными
сообщениями `chat-message` с `sync=true`, `service-leave`, `chat-message` на
канале 0). Старые desktop-клиенты (`CollabHostService` и прямой старый
протокольный клиент) продолжают работать как раньше; новые поля JSON
(`serverSeq`) игнорируются старым `ChatMessage::fromJson`, а неизвестные типы
сообщений (`chat-joined`, `chat-ack`, `chat-error` и др.) старыми клиентами
молча пропускаются.

Новый протокол (кодеки `ChatSyncMessages` в `Libs/Collab/chat/chat_sync_messages.*`,
конверт `"v": 1`, `"type"`, передача на канале 0 через E2E `network->send`):

- **`chat-join`** (`service`) — вход в конкретную chat room по `serviceId` без
  снимков доски/текста. Проверяет существование комнаты, её `enabled`,
  trustMode/членство (`owner` или `roles` для `trustMode != open`, как в
  `syncToMember`) и право `canView` через общие `RoomBoardRules`. Успешные
  пиры добавляются в `room.chatSubscribers` (онлайн-подписка, отдельную от
  `room->peers`).
- **`chat-joined`** (`service`, `role`, `canSend`, `latestSeq`,
  `oldestAvailableSeq`) — подтверждение входа, роль, право отправки и границы
  серверной последовательности.
- **`chat-sync-request`** (`service`, `afterSeq`, `limit`) — запрос страницы.
  Каждый запрос **повторно проверяет** существование и включённость комнаты,
  членство/роли и `canView`: однажды угаданный `serviceId` не даёт бесконечного
  доступа к чужому чату. Сервер зажимает `limit` в `1..500` (по умолчанию 200).
- **`chat-sync-page`** (`service`, `messages[]`, `nextCursor`, `hasMore`,
  `oldestAvailableSeq`) — записи упорядочены по возрастанию `serverSeq`, каждая
  несёт свой `serverSeq`. Помимо `limit` сервер ограничивает страницу байтовым
  бюджетом (`kMaxChatSyncPageBytes` ≈ 48 КиБ, всегда хотя бы 1 запись), чтобы
  JSON страницы никогда не превысил лимит кадра `ChannelData` (65532 байта).
  `nextCursor` — `serverSeq` последней записи страницы (или входной `afterSeq`
  для пустой страницы).
- **`chat-ack`** (`service`, `messageId`, `serverSeq`, `duplicate`) — отправляется
  автору **только после commit** в `room.db` (либо сразу при дубликате).
- **`chat-error`** (`service`, `code`, `reason`, `retryable`, опциональный
  `messageId`) — отказ входа/синхронизации или nack конкретного сообщения:
  `room-not-found`, `room-disabled`, `access-denied`, `invalid-message` — с
  `retryable: false`; `store-error` — с `retryable: true`. Поле `messageId`
  позволяет клиенту связать ошибку с конкретной записью своего outbox и не
  зациклить повторы постоянных ошибок.

Правила рассылки и подписок:

- live `chat-message` рассылается на канале 0 объединению `room->peers` и
  `room->chatSubscribers` **без дублей получателю** (если пир входит в оба набора,
  он получает ровно одну копию), с серверными `fromAuthor=true`, `sync=false` и
  `serverSeq`. Это значит, что новый `ChatClientSession` и старый клиент,
  подключённые к одной комнате, видят общие live text-сообщения в обе стороны.
- `service-leave` удаляет пира из обоих наборов активных подписок;
  `onPeerDisconnected` тоже очищает пира из обоих наборов. Членство в сервисе и
  роли в `room_roles` (БД) **не удаляются**: офлайн-пользователь просто offline,
  а не исключённый участник.
- Потеря TCP-сокета/таймаут `PeerConnection` означает только конец текущей
  транспортной сессии; при повторном подключении клиент проходит handshake и
  догружает историю с последнего сохранённого локального курсора.

### Мост общего пространства чатов узла (встроенный в Launcher TCP/TLS Room + GNS)

Относится только к desktop `CollabRoomHostService` в составе `RedComplexCollabModule`
(не к headless `CollabRoom.exe`, где `CollabHostService` нет и `lobbyRequired`
по-прежнему выключен по умолчанию).

- **Состав комнат и общий журнал.** `syncHostChatServices()` синхронизирует в
  `CollabRoomCore` локальные чат-сервисы узла и чат-сервисы из `lobby()` узла
  (включая удалённые чаты соседних GNS-узлов в их каталогах); все эти комнаты
  помечаются через `CollabRoomCore::setBridgeServiceIds(ids, remoteIds)`.
  Локальные комнаты обслуживаются через `CollabRoomChatBridge`: сообщения
  телефонов из `CollabRoomCore` (`onLocalChat`) передаются в
  `CollabHostService::ingestLocalBridgedChat` (запись в общий `ChatJournal`,
  GNS-рассылка `runtime->peers`, сигнал `chatMessageReceived`), а сообщения из
  `CollabHostService` — через `CollabRoomCore::ingestBridgedChatMessage` (вставка
  в `room.db` с локальным монотонным `serverSeq` и live-рассылка подписчикам TCP с
  локальным `serverSeq` в кадре). На старте моста история `ChatJournal` и `room.db`
  взаимно дозаливается с дедупликацией по `messageId`.
- **Межузловой протокол моста (desktop ↔ desktop поверх `CollabNetworkService`,
  канал `0` control, E2E `network->send`):**
  - Пересылка сообщения телефона ведущему — обычный `chat-message` с полем
    `"bridge": {"subject": "user:<hash>", "authorName": ..., "peer": "<hex>"}`.
    Ведущий принимает такой `bridge` только от пира, который входит в
    `runtime->peers` комнаты (или `lobbyApproved`/доверен по `trustMode`), и
    проверяет `chat.send` для `bridge.subject` по своей `AccessPolicy`.
    `author` ставится равным субъекту телефона, затем обычная GNS-рассылка ведущего
    возвращает кадр всем участникам, включая узел-мост. Дедупликация по
    `messageId` в `ChatJournal` (`journal->message(id)`) и в `room.db`
    (`(service_id, message_id)`) исключает повторы и петли.
  - `chat-bridge-access-request` `{requestId, service, subject, peer, authorName}`
    → ответ ведущего `chat-bridge-access-response` `{requestId, service, subject,
    canView, canSend, role, rights}` (`rights` — `EffectiveRights::toJson()` по
    `AccessPolicy` владельца для субъекта телефона). Мост посредника кэширует
    права 30 с (`CollabRoomCore::setBridgePeerRights` override), а до получения
    свежих прав ставит `chat-join`/`chat-sync-request`/`chat-message` телефона в
    очередь (таймаут 6.5 с → `chat-error` `bridge-timeout`; повторные сообщения в
    ожидании схлопываются в один запрос на `(peer, service)` с FIFO-очередью
    кадров для сохранения порядка). Ответ принимается только от того
    `PeerId` ведущего, которому уходил запрос.
  - `chat-bridge-history-request` `{requestId, service, afterSeq}` →
    `chat-bridge-history-page` `{requestId, service, messages, nextCursor,
    hasMore}` из `room.db` ведущего (`loadStoredChatPage`, бюджет пакета ~45 КиБ).
    Первичная выгрузка истории удалённого сервиса идёт последовательными
    запросами (таймаут 8 с); `chat-sync-request` телефонов на время первичной
    выгрузки удерживается в очереди моста, чтобы телефон сразу синхронизировал
    уже полный локальный `room.db`.
- **Топология и пределы моста.** Пересылка строится звездой вокруг ведущего
  сервиса (`hostPeer` гостевого `ServiceRuntime` в `CollabHostService`); общего
  gossip между мостами нет, мульти-хоп через цепочку чужих посредников при смене
  ведущего не строится — мост пересылает напрямую узлу-ведущему. Мост переносит
  только текстовые сообщения чата (`ChatMessage` с непустым текстом); доски,
  whiteboard, реплики CRDT и стикеры/медиа между `CollabRoomCore` и
  `CollabHostService` мостом не переносятся (на телефоне их и нет). Редактирование/
  удаление сообщений из моста не разворачивается (MVP телефона текстовый).
- **Отказ при недоступном ведущем.** При выключенной сети узла или отсутствии
  ведущего в подключённых пирах мост не пропускает сообщение телефона в локальную
  запись `room.db` без пересылки: шлёт `chat-error` `bridge-unavailable` (для
  `chat-message` `retryable=true` с `messageId` — outbox сохраняется; для
  `chat-join` `retryable=false` — клиент остаётся в лобби сервера Online).

### Персистентный `serverSeq`, транзакции и дедупликация в `room.db`

`room.db` по-прежнему открывается только через прямой `sqlite3` C API SQLCipher
(`SqlCipherRoomStore`), **без `QSqlDatabase`/`QSQLITE`**. Схема версионируется
(`room_schema_version` и `PRAGMA user_version`): версия 1 → **2** миграцией в
одной транзакции (`BEGIN IMMEDIATE` … `COMMIT`, при ошибке `ROLLBACK`):

- в `room_chat` добавляется колонка `server_seq INTEGER NOT NULL DEFAULT 0`;
  существующие строки получают монотонный `server_seq = id` (`id` —
  AUTOINCREMENT rowid, поэтому старые сообщения получают строго возрастающие
  `serverSeq` и не теряются); создаётся уникальный индекс
  `(service_id, server_seq)` (плюс прежний `(service_id, message_id)`);
- создаётся таблица счётчика `room_chat_seq(service_id PRIMARY KEY, last_seq)`
  и инициализируется по `MAX(server_seq)` существующих записей.

Приём `chat-message` на сервере (`CollabRoomCore`):

1. Проверка `ChatMessage::fromJson` (непустые `id`/`service`/`author` в исходном
   JSON, непустой текст ≤ `ChatMessages::kMaxTextLength` = 4096), членства в
   активных наборах комнаты, `chat.send` и включённости комнаты.
2. Сервер назначает окончательные `author` (subject сессии — клиентский `author`
   подделать нельзя), `serviceId`, `timestampMs`, `storageId`, `color`,
   `version = 1`, `deleted = false`, `fromAuthor = true`, `sync = false`.
3. В одной транзакции SQLite (`appendChatMessageWithSeq`):
   - если `(serviceId, messageId)` уже есть — строка не вставляется, читается
     существующий `serverSeq`, транзакция завершается без новой записи;
   - иначе инкрементируется `room_chat_seq` комнаты, запись вставляется с
     `server_seq` и полным `payload_json`, `COMMIT`.
4. При дубликате: клиенту возвращается `chat-ack` с **прежним** `serverSeq` и
   `duplicate=true`, повторная рассылка live-сообщения **не выполняется**.
5. При новой записи: только после `COMMIT` обновляется in-memory `ChatJournal`,
   выполняется live-рассылка объединению подписчиков с `serverSeq` и автору
   отправляется `chat-ack`.

Так сценарий «запись закоммичена в БД, сервер упал или ACK потерян до клиента →
клиент повторил тот же `messageId`» оставляет в `room.db` ровно одну запись с
одним `serverSeq` и даёт клиенту подтверждение при повторе.

`chat-sync-request` читает страницы **напрямую из `room.db`** через
`SqlCipherRoomStore::loadChatPage` (`WHERE service_id=? AND server_seq > ? ORDER BY
server_seq ASC LIMIT n+1` и проверка остатка), а **не** из `ChatJournal`. Поэтому
история глубже 1000 последних записей (срез `loadRecentChat(..., 1000)` при
старте) и глубже снимка `syncHistory(500)` полностью доступна новому клиенту.
При отсутствии скрытой ретенции сообщения на сервере не удаляются; если когда-либо
будет включена квота и `oldestAvailableSeq` окажется больше клиентского курсора
(или возникнет дыра в `serverSeq`), клиент явно сообщает в UI, что часть старой
истории недоступна на сервере, а не выдаёт синхронизацию за полную.

### Реальная модель шифрования (важно для формулировок)

Между клиентом и сервером комнаты действует `CollabE2ESession` поверх транспорта
плюс TLS на `TcpPeerTransport`. Сервер расшифровывает сообщения для проверки ACL,
валидации, назначения автора и `serverSeq` и хранит их в **своём** SQLCipher
`room.db` (`--db-key-file` / `COLLAB_ROOM_DB_KEY`). Это **не** сквозной E2E
«от клиента до клиента без доступа сервера»: сервер комнаты доверенный в
пределах своей БД и процесса. Полная модель защиты клиентского кэша — в
[мобильном чате](../mobile-chat/README.md).

### Статус старых пунктов раздела 28

- Упоминания ниже, что сервер «собирает только `GnsPeerTransport`» и что
  `--bind` ничего не делает — исторические формулировки среза до 2026-12-30;
  актуальный выбор транспорта, `--bind` и TLS описаны выше.
- Пункт подэтапа 23.3 «страницы старой истории по запросу» закрыт для
  text-сообщений протоколом `chat-sync-request`/`chat-sync-page` поверх
  `room.db`. Для **старого** `sync-request` поведение `syncHistory(500)` при
  входе намеренно сохранено для обратной совместимости (старый клиент может
  дополнительно догрузить более старое от нового сервера только если сам
  поддержит новый запрос — текущий старый `CollabHostService` использует
  прежний входной срез 500 и ограниченную локальную ленту 1000). Медиа-вложения
  на выделенном сервере по-прежнему вне MVP; text-only мобильный клиент их не
  отправляет.

## 1. Что уже есть

Актуальная таблица стартовых компонентов на 2026-12-28:

| Компонент | Что уже даёт | Чего не хватает |
|---|---|---|
| `Libs/Net` | `GnsPeerTransport` (GNS, рукопожатие с карточкой и подписью, каналы с разной надёжностью, ICE custom signaling `ConnectP2PCustomSignaling`, `relayedConnectionCount`), `Libs/Net/nat` (UPnP IGD + NAT-PMP `NatPortMapper`, `StunClient`), `LanDiscovery` (`RCD1`), loopback для тестов, TCP `RelayServer`/`RelayTransport` | `instanceId` в маяке; PCP и TURN-профиль как отдельные настройки; проверка маппинга на физическом роутере провайдера |
| `Libs/Collab` | `TextReplica`, `WhiteboardReplica`, `BoardReplica`, `BoardCrdtState`, `ChatJournal`, `catalog/*`, `access/*` (включая общие серверные `RoomBoardRules`), `authority/*` (`AuthorityVoter`, `AuthorityElection`, `AuthorityState`, подписанные сообщения), `fanout/*` (`FanoutRouter`, `fanout_messages`, `RCF1`), `room/*` (`CollabRoomCore`, `ICollabRoomStore`), `e2e/*` (`CollabE2E`, `CollabE2ESession`, `ICollabCrypto`) | Дальнейшие этапы 23.3 (полный фасад `CollabHostService` над `CollabRoomCore`) |
| `CollabService` / `CollabNetworkService` / `CollabHostService` | Общий транспорт и `CollabE2ESession` из `CollabNetworkService`; `CollabHostService` держит реплики без окна, делегирует серверные проверки доски `RoomBoardRules`, содержит сетевые выборы/резерв/transfer/handback и `relay-tree` presence, отдаёт `diagnosticSummary()` | Один независимый сокет узла (dedicated не реализован) |
| `collab-text`, `collab-whiteboard`, `collab-chat`, `collab-invites` | Редакторы сервисов и документы; доска синхронизируется CRDT и `board-state` с покарточными правами и read-only режимом, оверлей курсоров смонтирован, чат — историей/журналом/медиа, имена вкладок/шапки по имени сервиса; `collab-invites` — таблица приглашений | — |
| `Libs/Board` + `BoardCrdtState` (`Libs/Collab/board/`) | Модель карточек, связей, линий, undo/redo; `BoardView` поддерживает `setReadOnly` и `setItemEditPredicate` (панорама правой кнопкой и зум сохраняются); `BoardCrdtState` применяет CRDT-операции с проверкой прав на сервере и скрытием контента по правам чтения | — |
| `UsersModule`/`Libs/Identity` | `userHash`, `peerId`, подписанная карточка, `Identity::sign`/`verify` и `signMessage` — подпись всех `authority-*` и `standby-*` сообщений с проверкой по карточке сессии, SQLCipher-ключ профиля | — |
| `DatabasesService` и миграции | Типы `collab` (SQLCipher, миграции до `20261229160000` с `authority_leader`/`authority_endpoint`, `collab_authority_votes`, `collab_standby_snapshots`), `collab_chat`, `collab_media`, `documents` (теги/сессии включая `collab-invites`); отдельно SQLCipher `room.db` у автономного `CollabRoom` | — |

## 2. Термины

| Термин | Значение |
|---|---|
| **Узел** (node, сервер) | процесс приложения с одной сетевой личностью `peerId` и одним транспортом |
| **Сервис** | опубликованный ресурс узла: набор документов, вид, порт, правила, владелец, заместители |
| **Каталог** | список сервисов узла с ревизией; отдаётся после рукопожатия |
| **Сессия** | соединение узла с пиром; в ней сервисы, роли, presence |
| **Полномочия** (authority) | право быть источником истины для сервиса; нумеруется эпохой |
| **Эпоха** | монотонный номер правления; все операции несут эпоху, старая эпоха отвергается |
| **Заместитель** | пользователь из упорядоченного списка, держащий копию сервиса и готовый принять полномочия |
| **Политика доступа** | набор правил `(субъект, область, ключ) → значение` |
| **Субъект** | `all` (все) или `user:<userHash>` |
| **Область** | `service`, `docclass:<класс>`, `doc:<id>`, `item:<id>` |
| **Эффективные права** | вычисленный для конкретного пользователя набор `ключ → значение` |
| **Аренда блокировки** | выданное на время право менять объект (карточку, связь) |

## 3. Инварианты

1. **Сеть и автообнаружение выключены по умолчанию.** Пока пользователь не
   включит сетевой режим, нет ни сокета, ни таймера, ни маяка; автостарта при
   запуске приложения нет (реализовано). Включение сети и наличие серверов не
   включают автообнаружение: `collab.discovery` по умолчанию `false`
   (реализовано в шаге 16).
2. **Один транспорт на процесс.** Сокет, личность и маяк — на узел, а не на
   сервис. Сервисы мультиплексируются по `serviceId`.
3. **В маяке нет прав, карточки и паролей.** Только идентификатор, адрес, порт,
   версия каталога и флаги.
4. **Права проверяет узел-владелец.** Скрытие кнопок в UI — удобство, а не
   защита.
5. **Эпоха монотонна.** Операция с меньшей эпохой отвергается; два ведущих с
   разными эпохами сходятся к большей.
6. **Владелец не может потерять доступ** к своему сервису: его права не
   отзываются и не перекрываются правилами `all`.
7. **Политика версионируется.** Любое изменение поднимает ревизию; клиент
   с устаревшей ревизией получает отказ и запрос на обновление.
8. **Пиру уходят только его эффективные права**, а не полный ACL.
9. **Любой сетевой документ проектируется с учётом удалённого доступа**:
   объявляет свои ключи прав, умеет работать в режиме «только чтение» и
   корректно отпускать блокировки при потере связи.
10. **Presence — не операция и не право.** Курсоры, выделение и «печатает…» не
    сохраняются, не заказываются надёжно и не попадают в undo/снапшот.
11. **Имя не является идентичностью.** В presence и операциях имени нет;
    личность берётся из сессии и карточки. Локальный псевдоним не покидает
    узел и не влияет на права.
12. **Топология не меняет авторитет.** Ведущий один; ретрансляторы и серверы
    только пересылают, а валидация идёт в рамках той же модели прав.
13. **Независимость автообнаружения (шаг 16).** `collab.discovery` не зависит
    от `collab.enabled` и `collab.server`. Выключенное автообнаружение не
    создаёт `LanDiscovery` и не отправляет мультикаст, но не мешает слушающему
    сокету GNS и ручному подключению по `host:port`/известному адресу.

## 4. Архитектура

```text
Content/CollabModule

  CollabNetworkService ──► IPeerTransport (единственный на процесс)
        │                   ├─ LanDiscovery: маяк RCD2
        │                   ├─ кэш каталогов пиров
        │                   └─ системные параметры collab.*
        ▼
  CollabHostService ──► ServiceDescriptor / ServiceRuntime / ServiceCatalog
        │                   ├─ реплики документов (TextReplica, BoardReplica)
        │                   ├─ AuthorityState → AuthorityElection
        │                   └─ LockRegistry
        ▼
  CollabAccessService ──► AccessPolicy → EffectiveRights, аудит отказов
        ▼
  документы: collab-network, collab-services, collab-service

Libs/Collab
  catalog/    ServiceDescriptor, ServiceCatalog, сообщения каталога
  access/     IAccessRules, AccessPolicy, EffectiveRights
  authority/  AuthorityState (эпоха, состав, заместители), AuthorityElection
  locks/      LockRegistry (аренды, TTL, LWW)
```

Новые файлы:

| Путь | Содержимое |
|---|---|
| `src/Libs/Collab/catalog/service_descriptor.h/.cpp` | описание сервиса, JSON, валидация |
| `src/Libs/Collab/catalog/service_catalog.h/.cpp` | каталог узла, ревизии, диффы |
| `src/Libs/Collab/catalog/catalog_messages.h/.cpp` | `catalog-request`, `catalog-response`, `catalog-changed` |
| `src/Libs/Collab/access/i_access_rules.h` | объявление прав классом документа |
| `src/Libs/Collab/access/access_policy.h/.cpp` | правила, наследование, `effective()` |
| `src/Libs/Collab/access/access_messages.h/.cpp` | `access-effective`, `access-updated`, `access-denied` |
| `src/Libs/Collab/authority/authority_state.h/.cpp` | эпоха, владелец, состав, заместители |
| `src/Libs/Collab/authority/authority_election.h/.cpp` | claim/ack, кворум, таймауты (тестируется с фейковыми часами) |
| `src/Libs/Collab/locks/lock_registry.h/.cpp` | аренды блокировок, LWW, TTL |
| `src/Libs/Collab/collab_presence.h/.cpp` (расширение) | курсор, выделение, область видимости, `seq`, TTL, latest-wins |
| `src/Libs/Collab/presence/fanout_router.*` (этап 5) | суперпир-ретранслятор: привязка детей, пересылка, дедупликация |
| `src/Libs/CollabNet/collab_network_service.*` | режим сети, транспорт, обнаружение, каталоги пиров |
| `src/Content/CollabModule/services/collab_host_service.*` | рантайм сервисов, маршрутизация, резерв, передача |
| `src/Content/CollabModule/services/collab_access_service.*` | политики, проверки, аудит |
| `src/Content/CollabModule/services/collab_names_service.*` | локальные псевдонимы, порядок отображения имени |
| `src/Content/CollabModule/storage/collab_storage.*` | доступ к базе типа `collab` |
| `src/Content/CollabModule/documents/collab_network_document.*` | xtype `collab-network` |
| `src/Content/CollabModule/documents/collab_services_document.*` | xtype `collab-services` |
| `src/Content/CollabModule/documents/collab_service_document.*` | xtype `collab-service` |
| `src/Content/CollabModule/widgets/collab_network_widget.*` | вкладки «Сеть», «Подключения», «Рядом» |
| `src/Content/CollabModule/widgets/collab_services_widget.*` | таблица своих сервисов |
| `src/Content/CollabModule/widgets/collab_service_widget.*` | параметры, доступ, заместители, журнал |
| `src/Content/CollabModule/widgets/access_rules_editor.*` | редактор матрицы прав (общий для документов) |
| `src/Content/CollabModule/widgets/collab_presence_overlay.*` | удалённые курсоры, выделение, подписи поверх `BoardView` |
| `src/Content/CollabModule/commands/collab_network_command.*` | `collab-network` |
| `src/Content/CollabModule/commands/collab_service_command.*` | `collab-service` |
| `src/Content/CollabModule/commands/collab_access_command.*` | `collab-access` |
| `src/Content/CollabModule/commands/collab_authority_command.*` | `collab-authority` |
| `src/Configurations/database_types/collab.yaml` + миграция | схема настроек и сервисов |

Рефакторинг `CollabService` выполнен: общий транспорт живёт в
`CollabNetworkService`, сервисные реплики — в `CollabHostService`, `CollabService`
остаётся фасадом старого пути (`collab`, `collab-text` и локального режима
`collab-whiteboard`) и получает транспорт снаружи. Команда
`collab action=host|join|leave|status` сохранена.

Таблица «Новые файлы» выше — первоначальный проект путей. Фактические отличия:
тесты собраны в `tests/collab/test_collab.cpp`, `test_collab_network.cpp` и
`tests/collab_whiteboard/test_collab_whiteboard.cpp` (отдельных
`test_access_policy.cpp`/`test_fanout.cpp` нет); начиная с шагов 22–23
`BoardCrdtState` (`Libs/Collab/board/`), `ChatJournal` (`Libs/Collab/chat/`),
кодеки и классы E2E (`Libs/Collab/e2e/`) и `fanout_router.*`
(`Libs/Collab/fanout/`) живут в `Libs/Collab`; в модуле остались
`CollabMediaStore`, адаптер `UsersCollabCrypto` (`users_collab_crypto.*`) и
обёртки `CollabNetworkService`/`CollabHostService`. Новые пути шагов 16–24
перечислены в разделах 21–29.

## 5. Сетевой режим

Состояние — в системных параметрах (`SystemOptionsRegistry`, `options.yaml`
профиля):

| Параметр | По умолчанию | Смысл |
|---|---|---|
| `collab.enabled` | `false` | главный выключатель |
| `collab.listenPort` | `0` | порт узла; `0` — эфемерный (49152–65000). Старое значение 48620 автоматически заменяется на эфемерный, чтобы две копии на одной машине не занимали один UDP-порт |
| `collab.discovery` | `false` (реализовано в шаге 16) | включать `LanDiscovery` (автообнаружение соседей и объявление маяка); не зависит от `collab.enabled` и `collab.server` |
| `collab.natMode` | `off` (шаг 19) | `off`/`auto`: UPnP IGD / NAT-PMP маппинг UDP `collab.listenPort` и P2P-listen сокет GNS для ICE custom signaling; не включает автообнаружение LAN |
| `collab.stunServers` | `""` (пусто, шаг 19) | список STUN-серверов через запятую (`host:port` или `stun:host:port`, напр. `stun:stun.l.google.com:19302`) для GNS `P2P_STUN_ServerList` и собственного запроса внешнего `ip:port` (`StunClient`, RFC 5389); пустой список не обращается к скрытым внешним серверам. Отдельные TURN-опции GNS (`P2P_TURN_*`) через этот параметр не задаются |
| `collab.externalAddress` | `""` (пусто, шаг 19) | внешний адрес вручную `host:port` или `[IPv6]:port` (при ручном пробросе порта, публичном IP или адресе, узнанном через не-STUN сервис); приоритет над UPnP/NAT-PMP и STUN в `nat.endpoint` и кнопке копирования |
| `collab.maxPeers` | `16` | предел одновременных пиров узла; диапазон 2–64; глобальная переменная |
| `collab.defaultNamePattern` | `{user} · {document}` | шаблон имени нового сервиса |
| `collab.autoStandby` | `ask` | согласие на роль заместителя: `ask` (ненавязчивая плашка в «Сервисе» «Сейчас»/«Всегда»/«Нет») / `always` / `never`; не включается автоматически ни у одного гостя |
| `collab.handbackPolicy` | `confirm` (шаг 21) | `confirm`/`always`: подтверждение текущим ведущим возврата полномочий владельцу (при `confirm` — плашка с кнопками в «Сервисе», команда `collab-authority action=handback, accept=true|false` или таймаут 30 с) |
| `collab.presence.show` | `true` | показывать мой курсор другим |
| `collab.presence.showObservers` | `true` | показывать курсоры наблюдателей (глобально) |
| `collab.presence.cursorHz` | `12` | частота курсора, Гц (10–15) |
| `collab.presence.aoi` | `true` | фильтровать курсоры по области видимости |
| `collab.fanout` | `star` | `star` (с AOI на ведущем) или `relay-tree` (presence канала 7 деревом при `>= fanoutThreshold` зрителей; на ветках v1 без позиционного AOI на релеях, кадры доставляются детям с `board.view`; на клиентах режим назначает `fanout-assign` ведущего) |
| `collab.fanoutRelayAllowed` | `false` | согласие моего узла быть ретранслятором/суперпиром (раздавать чужие кадры через свой канал); без согласия узел получает только `fanout-assign` листом |
| `collab.fanoutWidth` | `8` | целевое число детей на ретранслятор и верхнее число прямых релеев корня (2–32) |
| `collab.fanoutThreshold` | `16` | минимальное число зрителей сервиса с `board.view` для перехода в дерево (3–64); ниже порога — `star` |
| `collab.policyRevision` | — | служебная, не редактируется |

Все параметры — переменные глобального контекста (`SystemOptionsRegistry`),
доступные из консоли и скриптов. Для `collab.maxPeers` заданы границы 2–64 и
значение по умолчанию 16; значение вне диапазона зажимается с предупреждением.
Выше 24 для звезды нужны AOI и запас исходящего канала; для `relay-tree` лимит
остаётся на узел, а не на комнату. `maxPeers` — узел, не сервис: отдельного
лимита у сервиса нет.

Границы `SystemOption::minimum/maximum` реализованы (шаг 1): `CommandController`
зажимает `Integer` при загрузке и при записи переменной с предупреждением, а
`SystemOptionsRegistry::applyDefaults` + `SystemOptionsStore::load/save`
автоматически кладут зарегистрированные параметры в глобальный контекст и
сохраняют любое изменение в `options.yaml` профиля. Незарегистрированная
переменная (как сейчас `collab.forceDiscovery`) этим механизмом не сохраняется.

Уточнение по реализации на 2026-12-28: машина состояний в коде сводится к
`isNetworkEnabled()`/`isRunning()` и сигналам `statusChanged`/`errorOccurred`;
фаз `Draining` до 30 с и публикации `goingAway`/`service-status` при остановке
пока нет — `applyEnabled(false)` сразу останавливает транспорт. Смена порта
на ходу действительно перезапускает транспорт (`restartTransport`), но
переподключения клиентов по новому адресу из маяка при выключенном
автообнаружении не происходит — нужен ручной новый адрес или уже установленный
канал.

Машина состояний: `Off → Starting → On → Stopping → Off`, ошибки — `Error`
(причина и порт в тексте). Включение идемпотентно.

Порядок включения:

1. прочитать сервисы из базы типа `collab`;
2. поднять транспорт (`listenPort`, карточка, `signTranscript`);
3. перевести включённые сервисы в `Running` (или `Standby`, если роль
   заместителя уже согласована);
4. поднять `LanDiscovery`, только если `collab.discovery = true` (шаг 16;
   сейчас `LanDiscovery` стартует при любом `collab.discovery = true`, а
   отправка маяка зависит от `discoveryAnnounce`);
5. состояние хранится в переменной `collab.enabled` (отдельная переменная
   `collab.network.enabled` в коде не публикуется).

Порядок выключения:

1. опубликовать в каталоге `goingAway`, разослать `service-status`;
2. перевести сервисы в `Draining` (до 30 с), затем `Stopped`;
3. остановить маяк и транспорт — сокеты закрываются, таймеры
   (`authority-heartbeat`, обновление каталога) снимаются;
4. `collab.enabled` остаётся `false` (`collab.network.enabled` не используется).

Детали:

- смена порта на ходу = остановка и запуск транспорта; сервисы не трогаются,
  клиенты переподключаются по новому адресу из маяка;
- занятый порт (`EADDRINUSE`) — `Error` с предложением эфемерного порта;
- Windows Firewall спрашивает правило один раз на порт; один порт на узел —
  одно правило;
- сетевой режим выключен — сервисы хранят конфигурацию, но не держат реплики в
  памяти; документы показывают «Локальный режим», кнопку «Поделиться» можно
  нажать, но она предложит включить сеть;
- проверка «сеть правда выключена»: в `Get-NetTCPConnection`/`netstat` нет
  слушающих портов процесса, маяк не виден соседям.

## 6. Обнаружение

### 6.1 Ответ коротко

Обнаружение двухфазное, и это главное правило:

1. **Кто есть** — UDP-мультикаст-маяк: `peerId`, `instanceId`, имя, адрес и
   порт узла, версия каталога, флаги. Без прав, карточки и пароля.
2. **Что предлагает** — после рукопожатия по каналу `control`: `catalog-request`
   → `catalog-response`. Каталог подписан, привязан к `peerId` и сессии.
3. **Что можно мне** — `access-effective` на конкретный сервис; считается на
   узле-владельце по уже проверенной личности.

Маяк отвечает на вопрос «кто рядом», каталог — «что у него есть», права — «что
разрешено мне». Смешивать нельзя: мультикаст не аутентифицирован, виден всей
сети, ограничен 2 КиБ и легко подделывается.

### 6.2 Почему так

- Мультикаст принимает любой в подсети и подделать источник несложно; адрес
  берётся из IP-отправителя, но содержимое всё равно не доверенное. Поэтому
  имя из маяка — подсказка, а подтверждённое имя — из карточки в рукопожатии.
- Права зависят от личности: до рукопожатия узел не знает, кто спрашивает,
  и не может посчитать `all` + `user:<hash>`.
- Каталог меняется (сервис включили, переименовали, сменился ведущий), поэтому
  он версионируется и распространяется push-сообщением, а не опросом.
- Полный ACL нельзя отдавать всем: это утечка состава пользователей и правил.

Альтернативы:

| Вариант | Пригодность |
|---|---|
| Свой мультикаст RCD (сейчас) | основной: нулевая настройка, без зависимостей, уже реализован |
| mDNS/DNS-SD (RFC 6762/6763) | стандарт и межпрограммная совместимость, но нужна поддержка в Qt (сторонний `QMdnsEngine`) и служба Bonjour в Windows; избыточно для своей экосистемы |
| SSDP/WS-Discovery | болтливо, HTTP-ориентировано, плохо для игровых UDP-потоков |
| Центральный рандеву-сервер | нужен интернет; для LAN противоречит P2P-модели |

Рекомендация: оставить RCD, при необходимости совместимости добавить в этап 5
параллельную DNS-SD-запись `_redcomplex._udp`, не меняя основной протокол.

### 6.3 Маяк: фактический `RCD1` и целевой `RCD2`

**В коде сейчас (`LanDiscovery`)** отправляется `RCD1` + компактный JSON только
с пятью полями:

```json
{
  "app": "redcomplex.tools",
  "peer": "5c3f0e5b9d2a4c2f8b1d8f0a1e2b3c4d",
  "name": "Анна",
  "port": 48620,
  "version": "0.5.0"
}
```

Фактические правила `LanDiscovery`: отправка сразу при `start` и далее каждые
2 с, потеря пира после 6 с (`onPeerLost`); фильтры — размер (≤ `kMaxBeaconSize`),
магия `RCD1`, совпадение `app`, `peer` по шаблону и не равен своему `peerId`,
порт 1–65535, отправитель **только IPv4**. Rate-limit по пакетам/с нет; `rev`,
`flags`, `instance` нет; `announceNow()` вызывается только из `start()`, при
смене каталога внеочередной маяк не шлётся. `discoveryAnnounce=false` отключает
исходящие маяки, но оставляет прослушивание соседей (если создан `LanDiscovery`);
`setLanDiscoveryEnabled(false)` останавливает `LanDiscovery` целиком.

**Целевой формат `RCD2`** (опциональная эволюция, не введена):

```json
{
  "app": "redcomplex.tools",
  "peer": "5c3f0e5b9d2a4c2f8b1d8f0a1e2b3c4d",
  "instance": "0f8e7d6c5b4a39281706f5e4d3c2b1a0",
  "name": "Анна",
  "port": 48620,
  "version": "0.5.0",
  "rev": 12,
  "flags": { "services": true, "standby": false, "private": false }
}
```

Правила целевого маяка и режима «скрытый сервер»:

- внеочередная отправка при старте, смене каталога и смене ведущего, далее 2 с;
- `collab.discovery=false` (дефолт после шага 16) — `LanDiscovery` не
  запускается вовсе: ни маяка, ни авто-списка «Рядом»; ручное подключение по
  `address:port` и известные узлы работают («скрытый сервер»);
- `instanceId` нужен, чтобы различать два экземпляра одного пользователя
  (см. риск 17.2), и должен входить в ключ сессии `(peerId, instanceId)` —
  сейчас это не сделано.

### 6.4 Каталог после рукопожатия

```text
обнаружение → connectTo(peer) → Hello/HelloAck → control:
catalog-request {knownRevision: 0} → catalog-response {revision, services[]}
catalog-subscribe → catalog-changed {revision, servicesAdded/Removed/Updated}
```

Каталог кэшируется по `(peerId, instanceId)` с ревизией и TTL 60 с. Запись
содержит только публичные поля: `id`, `kind`, `name`, `state`, `portMode`,
`documents[]` (id, класс, заголовок), `authority.epoch`,
`authority.owner` (короткий отпечаток), `accessRevision`, `visibility`.
Прав в каталоге нет.

Видимость: `listed` — в каталоге и на витрине; `private` — не публикуется,
подключение только по прямой ссылке/адресу с `serviceId`; `invite` — по
приглашению (этап 5).

Ручной ввод `address:port` и список известных узлов (`collab_peers`) — обязательный
запасной путь: мультикаст не проходит между подсетями, через VPN и в части
корпоративных сетей.

### 6.5 Что видит пользователь

В документе «Сеть» — список рядом: подтверждённое имя и короткий `peerId`
(после рукопожатия), адрес, версия, задержка, сервисы с состоянием. Права
показываются только после подключения и только свои. Неподтверждённое имя
помечается «не проверено».

## 7. Сервис

### 7.1 Модель

Сервис — опубликованный ресурс узла. Обычный случай: сервис = один документ
(«расшаренный документ»). Модель сразу допускает несколько документов в сервисе
(комната) и другие виды, чтобы позже не переделывать протокол.

```json
{
  "id": "6f1d2c3b-…",
  "kind": "document-room",
  "name": "Анна · Доска проекта",
  "enabled": true,
  "owner": "6edf…d61a",
  "portMode": "inherit",
  "port": 0,
  "visibility": "listed",
  "documents": [
    {
      "id": "board-1",
      "class": "collab-whiteboard",
      "title": "Доска проекта",
      "storage": { "kind": "file", "ref": "boards/project.db" }
    }
  ],
  "policy": { "revision": 7 },
  "authority": { "epoch": 3, "owner": "6edf…d61a",
                 "successors": ["9a8b…", "b2c3…"] },
  "revision": 12
}
```

Виды (`kind`) и обработчики:

| `kind` | Что делает узел | Когда |
|---|---|---|
| `document-room` | реплики документов, операции, presence, блокировки | этап 1 |
| `media` | каналы `voice`/`video`/`screen` | после `Libs/Media` |
| `game` | снапшоты и ввод, авторитетная логика | позже |
| `stream` | потоковые сервисы (видео/аудио) | позже |

Регистрация вида в целевом проекте — интерфейс `IServiceKind` (`start`, `stop`,
`handleMessage`, `snapshot`, `applySnapshot`). Фактически `IServiceKind` не
создан: обработка встроена в `CollabHostService` и поддерживает только
`document-room` с одним `ServiceDescriptor::document` на сервис.

Владелец — `userHash` создателя. Владелец полный, не отзывается, передаётся
только явной передачей владения (этап 5).

### 7.2 Порт: главное решение

**По умолчанию сервис не открывает свой сокет.** Транспорт слушает один порт
узла, а сервис адресуется парой `(узел, serviceId)`; сообщения несут
`service` в конверте.

Причины:

- `GnsRuntime` — синглтон процесса, личность фиксирована; второй транспорт
  технически возможен, но это второй набор сессий, второй маяк с тем же
  `peerId` (карта пиров соседа затирается) и раздвоение presence;
- одно правило брандмауэра вместо N;
- отказоустойчивость не требует смены порта: сервис «переезжает» на другой
  узел, клиент идёт по каталогу на его порт;
- один каталог и один авторитет на узел.

Поле порта всё равно есть:

| `portMode` | Смысл |
|---|---|
| `inherit` (по умолчанию) | порт узла (`collab.listenPort`) |
| `auto` | эфемерный порт узла, если основной занят |
| `fixed` | закреплённый порт узла для этого узла |
| `dedicated` | отдельный сокет под сервис — этап 5, только для изоляции трафика |

`dedicated` реализуется отдельным `GnsPeerTransport` с выключенным
обнаружением (иначе два маяка), порт публикуется в каталоге; до этапа 5
поле в UI показывается, но недоступно с пояснением. Так требование «свой или
дефолтный порт» выполняется без потери целостности узла.

### 7.3 Имя

- по умолчанию `{user} · {document}` (`collab.defaultNamePattern`), например
  «Анна · Доска проекта»;
- допустимо любое имя: обрезка пробелов, до 64 символов, без управляющих
  символов; пустое — заменяется шаблоном;
- уникальность в пределах узла: при совпадении добавляется ` (2)`;
- переименование на ходу — `catalog-changed`, у клиентов обновляется витрина.

### 7.4 Жизненный цикл

| Состояние | Что означает |
|---|---|
| `Draft` | создан, сеть выключена или сервис ещё не включали |
| `Starting` | загружаются реплики из хранилища, применяется политика |
| `Running` | принимает подключения, публикуется в каталоге |
| `Standby` | держит копию как заместитель, клиентов не принимает |
| `Draining` | новые подключения отклоняются, текущим даётся до 30 с |
| `Stopped` | выключен пользователем; конфигурация сохранена |
| `Error` | причина в журнале сервиса; конфигурация сохранена |

Включение/выключение идемпотентно. Выключение не удаляет сервис и не закрывает
локальный документ — документ переходит в локальный режим с баннером.

### 7.5 Документы сервиса

- сервис создаётся из открытого документа («Поделиться») или из документа
  «Сервисы»;
- документ, расшаренный на узле, принадлежит не более чем одному сервису;
  повторная попытка предлагает открыть существующий сервис;
- реплики живут в `CollabHostService`, поэтому сервис работает без открытого
  окна; документ — присоединяемое представление (`attach`/`detach`);
- закрытие документа не останавливает сервис; остановка сервиса не закрывает
  документ;
- хранилище документа указывается в дескрипторе (`file` — путь базы доски,
  `buffer` — именованный буфер контекста).

### 7.6 Хранение

Настройки узла, сервисы, права, заместители и известные пиры — в базе типа
`collab` (раздел «Данные»). Это профильные данные: они переживают перезапуск,
участвуют в резервном копировании, мигрируют вместе с профилем. Каталог и
реплики в базе не хранятся (кроме снапшота документа в его собственном
хранилище).

## 8. Права

### 8.1 Субъекты, области, ключи

- **Субъект:** `all` — правило для всех; `user:<userHash>` — конкретный
  пользователь. Позже — `role:`/`group:`.
- **Область:** `service` (весь сервис), `docclass:<класс>` (все документы
  класса), `doc:<id>` (конкретный документ), `item:<id>` (объект: карточка).
- **Ключ** объявляет класс документа; значение — `allow`, `deny` или типизированное
  значение (`bool`, число, набор).

### 8.2 Наследование: правка к исходной формулировке

Исходно: «правила от `all` применяются, пока правила не указаны для
конкретного пользователя отдельно». Предлагаю наследование **по ключам**, а не
всем набором:

1. Для каждого ключа отдельно берётся ближайшее правило; отсутствие правила —
   наследование, а не «выключено».
2. Порядок от общего к частному: `all` → `user`; `service` → `docclass` →
   `doc` → `item`. Более частное перекрывает более общее.
3. На одном уровне `deny` сильнее `allow` (явный запрет).
4. Явный `allow` на более частном уровне снимает `deny` более общего —
   иначе нельзя выдать исключение на одну карточку.
5. Если правил нет вовсе — значение по умолчанию из объявления класса.
6. Владелец сервиса — исключение: его права не отзываются и не перекрываются.

Почему так: иначе, чтобы разрешить одному пользователю контент одной карточки,
пришлось бы копировать весь набор правил, и любое изменение `all` перестало бы
до него доходить. Наследование по ключам — обычная практика ACL (Windows,
NTFS, AWS IAM): «явный запрет сильнее, частное сильнее общего».

Пример:

| Субъект | Область | Ключ | Значение |
|---|---|---|---|
| `all` | `service` | `board.view` | `allow` |
| `all` | `service` | `board.card.title.read` | `allow` |
| `all` | `service` | `board.card.content.read` | `deny` |
| `user:9a8b…` | `doc:board-1` | `board.card.content.read` | `allow` |
| `user:9a8b…` | `item:card-42` | `board.card.title.edit` | `deny` |
| `user:9a8b…` | `service` | `board.card.move` | `allow` |

### 8.3 Класс документа объявляет свои права

Класс документа реализует `IAccessRules`:

```cpp
struct RightDeclaration {
  QString key;          // "board.card.content.read"
  QString type;         // "bool" | "int" | "set"
  QVariant defaultValue;
  QString title;        // для UI
  bool itemScoped = false;  // допустим ли в области item:<id>
};

class IAccessRules {
public:
  virtual ~IAccessRules() = default;
  virtual QVector<RightDeclaration> rights() const = 0;
  virtual bool applyEffective(const EffectiveRights& rights) = 0;
};
```

Правила:

- узел проверяет ключ по объявлению класса: неизвестный ключ отвергается
  (`unknown-right`), а не сохраняется «на всякий случай»;
- ключи типизированы, значения валидируются при записи;
- UI редактора прав строится из объявления: подписи, типы, значения по
  умолчанию;
- версия объявления входит в ревизию политики: старый клиент, не знающий
  ключа, получает его как неизвестный и не применяет.

Так сохраняется исходная идея «класс документа + `key=value`», но появляется
схема, без которой сервер не может ни проверить, ни показать права.

### 8.4 Права доски

Объявление `collab-whiteboard`:

| Ключ | Тип | По умолчанию для `all` | Область `item` |
|---|---|---|---|
| `board.view` | bool | `allow` | нет |
| `board.card.title.read` | bool | `allow` | да |
| `board.card.content.read` | bool | `deny` | да |
| `board.card.move` | bool | `deny` | да |
| `board.card.resize` | bool | `deny` | да |
| `board.card.title.edit` | bool | `deny` | да |
| `board.card.content.edit` | bool | `deny` | да |
| `board.card.delete` | bool (добавлен в шаге 20) | `deny` | да |
| `board.card.create` | set | `[]` | нет |
| `board.connection.edit` | bool | `deny` | нет |
| `board.line.edit` | bool | `deny` | нет |
| `board.lock.steal` | bool | `deny` | нет |
| `board.admin` | bool | `deny` | нет |
| `board.undo.others` | bool | `deny` | нет |

Соответствие исходному списку:

- «только чтение — смотреть карточки и двигать доску» — `board.view`
  (панорама и зум не являются правкой);
- «чтение контента карточек» — `board.card.content.read`; без него видны
  только заголовки (`board.card.title.read`);
- «редактирование карточек» — `board.card.move`/`resize`/`title.edit`/
  `content.edit`, каждое можно выдать отдельно и переопределить на карточку;
- «редактирование заголовков» — `board.card.title.edit` (поля `title` и `caption`);
  «редактирование контента» — `board.card.content.edit` (поля `text`, `content`,
  `contentType`, `contentMimeTypes`, `contentDocumentId`). Шаг 20 закрепил
  **независимость** этих двух прав (по проверке «разрешён заголовок — запрещён
  контент и наоборот»); чтение заголовка — `board.card.title.read`, чтение
  контента — `board.card.content.read`. При чтении карточки-заголовка поле
  `title` покрывается `title.read`, а тело `content` — `content.read`;
- «редактирование стрелок, изменение позиции» — `board.connection.edit`;
  независимые линии — `board.line.edit`;
- «добавление разного вида карточек» — `board.card.create` как набор
  (`text`, `header`, `line`), по умолчанию пусто.

Правила на карточку (`item:<cardId>`) допустимы только для ключей с
`itemScoped=true`; это дёшево по размеру и не ломает наследование.

### 8.5 Проверка и распространение

- эффективные права считает узел-владелец (он же ведущий сервиса) по
  проверенной карточке пира;
- пиру уходит `access-effective {service, revision, epoch, rights[], items{}}`;
  полный ACL не покидает узел;
- любая операция несёт `revision`; при расхождении — `access-denied` +
  `access-effective` с новой ревизией, клиент переспрашивает;
- проверка на узле обязательна для каждой операции: правка карточки, связи,
  добавление, удаление, смена прав, `lock-steal`;
- отказы пишутся в журнал сервиса и в диагностику
  (`redcomplex.collab.denied`), с ключом и коротким `userHash` — без содержимого
  документа;
- менять политику может владелец и `board.admin`/`service.admin`; выдать
  больше, чем есть у тебя, нельзя; `all` правит только администратор; владельца
  нельзя ограничить;
- при смене политики — `access-updated` всем затронутым, поднятие ревизии,
  повторная выдача прав; операции в полёте отвергаются по старой ревизии.

### 8.6 Когда прав ещё нет

До получения `access-effective` документ работает в режиме «только чтение» и
показывает «Права уточняются». Если связи нет — последние известные права
(с отметкой «могут быть устаревшими»). Молчаливое «разрешено всё» запрещено.

## 9. Многопользовательский режим документов

### 9.1 Блокировки

Аренда: `(service, item, holder, seq, ttl)`.

- блокировка берётся **на намерение редактировать** (первое изменение,
  перетаскивание, открытие редактора контента), а не на простой клик; в
  свойствах доски — опция «блокировать по выделению» для тех, кому привычнее
  (по умолчанию выключена, иначе доска «залипает» на каждом клике);
- продление — каждые 2 с, TTL 10 с; отпускание — снятие выделения, закрытие
  редактора, отключение, истечение аренды;
- отказ приходит с держателем и остатком аренды: «Карточку правит Борис»;
- `board.lock.steal` — принудительный отбор с уведомлением держателя;
- смена эпохи (новый ведущий) аннулирует все аренды: клиенты перезапрашивают;
- блокировка карточки не мешает читать её по правам `read`.

### 9.2 Presence: курсоры, выделение, имена

Presence — отдельный эфирный поток, а не операция документа: канал 7,
ненадёжно, без сохранения, в снапшот и undo не попадает, прав не даёт.
Наблюдатель с `board.view` тоже может показывать курсор — это не правка.

Проектная таблица полей кадра (в целевом виде — бинарная 40–80 байт).
**Фактически в коде сейчас кадр — JSON** `CollabMessages::encodePresence` на
канале 7: `CollabPresence` сериализует `toJson()`, ключи `"boardCursor"`,
`"selectionFrame"` и др., поле `"peer"` сериализуется (строка hex), а `name` и
`color` перед отправкой очищаются в `sendPresence`/`handlePresenceMessage`
(см. также конец раздела 12):

| Поле | Смысл |
|---|---|
| `doc` | документ сервиса |
| `seq` | монотонный номер кадра присутствия |
| `cursor` | точка в координатах документа (не экрана) |
| `selection` | выделенные карточки/связи или рамка |
| `view` | прямоугольник видимой области — для фильтрации по AOI |
| `tool` | режим (выбор, связь, перо) — подсказка «что делает» |
| `visible` | показывать ли курсор (локальная настройка) |

Личность в presence не передаётся: пир берётся из сессии (`peerId` +
`instanceId`), привязка к пользователю — из проверенной карточки. Ни имени,
ни псевдонима, ни прав в пакете нет.

Частота и экономия:

- позиция — 10–15 Гц и только при смещении больше порога (~2 пикселя экрана),
  плюс heartbeat раз в 1 с, пока пользователь на доске;
- latest-wins: если предыдущая позиция ещё не ушла, она заменяется новой,
  очередь не растёт; при backpressure кадр отбрасывается, а не копится;
- выделение и смена инструмента — немедленно, но не чаще 10 Гц;
- `view` — 1 Гц и после окончания панорамы/зума;
- вкладка неактивна — отправка прекращается; через 5 с без обновлений
  присутствие считается истёкшим, и курсор скрывается;
- кадр не подтверждается и не повторяется: потеря части позиций — норма.

Кому пересылается: участникам с `board.view`; если включён AOI (по умолчанию
включён), ведущий пересылает курсор только тем, чья область видимости
пересекает курсор. У кого `view` ещё не пришёл — получает всё, как в малой
комнате. Наблюдатели показываются по умолчанию; отключить их курсоры можно
глобальной переменной `collab.presence.showObservers` (раздел 5).

Отрисовка:

- цвет — детерминированно из `userHash` (оттенок), одинаковый у курсора,
  выделения, подписи и замка карточки; при совпадении цветов помогает подпись;
- подпись — локальное имя (раздел 9.5), иначе подтверждённое имя из карточки,
  иначе короткий `peerId`; клик по подписи открывает локальное переименование;
- удалённый курсор интерполируется на 100–150 мс, чтобы 10–15 Гц не выглядели
  рывками; отставание больше 300 мс — прыжок без интерполяции;
- скрывается за пределами экрана, растворяется через 3–5 с без обновления;
- при сильном уменьшении доски подписи и чужие выделения упрощаются (LOD);
- чужой курсор — только отображение: он не перетаскивает объекты и не держит
  блокировку.

В документах, где курсор не имеет смысла (чат, текст), тем же каналом идут
более дешёвые сигналы: «печатает…» (1 Гц), позиция в тексте, видимая строка —
если документ это поддерживает.

### 9.3 Администраторы доски

- `board.admin` — управление правами карточки, отбор блокировок, исключение
  участника из сессии доски;
- список администраторов доски хранится в её состоянии и виден в свойствах;
- при исчезновении ведущего сервиса полномочия переходят по общему механизму
  (раздел 10); администраторы доски входят в очередь заместителей с высшим
  приоритетом, если у них есть `service.admin`;
- владелец доски может назначить администраторов и снять их; себя снять
  нельзя.

### 9.4 Оффлайн и переподключение

- правки в оффлайне разрешены, если есть права и известно, что документ
  CRDT: при восстановлении связи операции сливаются;
- для документов без CRDT (будущие файловые) оффлайн-правка запрещена, пока
  ведущий неизвестен;
- после переподключения — `access-effective`, снапшот, затем операции;
- undo/redo — только свои операции; чужие в локальный стек не попадают.

### 9.5 Локальные имена (псевдонимы)

Пользователь может назвать любого участника по-своему, независимо от того,
что тот прислал в карточке или рукопожатии. Псевдоним — только отображение:
он не уходит в сеть, не меняет `userHash`, права и подписи и не виден
отправителю.

- Субъект псевдонима — `user:<userHash>`, если личность подтверждена; иначе
  `peer:<peerId>`.
- Порядок разрешения имени: псевдоним по `user:<hash>` → псевдоним по
  `peer:<id>` (если он был задан до подтверждения личности) → подтверждённое
  имя из карточки → имя из `Hello` с пометкой «не проверено» → «Участник
  9a8b…» (короткий хэш).
- Хранение — таблица `collab_aliases` базы `collab` (раздел 13), локально в
  профиле. В каталог, `Hello`, presence, операции и на удалённую сторону
  псевдоним не попадает.
- Где применяется: список подключений, узлы рядом, участники сервиса, матрица
  доступа, подписи курсоров, держатели замков, чат, уведомления, журнал
  сервиса. Везде одно имя — через `CollabNamesService::displayName()`.
- UI: двойной щелчок или F2 в списке участников; щелчок по подписи курсора →
  «Переименовать у себя…»; контекстное меню — «Сбросить к исходному».
  Подсказка показывает исходное имя, короткий `userHash` и пометку «локальное
  имя». Пустая строка сбрасывает псевдоним.
- Один пользователь на двух устройствах получает один псевдоним по
  `userHash`; различать устройства можно в подсказке по `instanceId`.
- Псевдонимы могут совпадать — это не ошибка: цвет и подсказка различают
  участников. Смена удалённого имени псевдоним не сбрасывает.
- Псевдоним не является идентичностью: права, блокировки и аудит всегда
  привязаны к `userHash`/`peerId`. Смена псевдонима в сеть не уходит и никаких
  событий у других не вызывает.
- Один псевдоним на пользователя действует во всех сервисах и документах;
  отдельные псевдонимы на сервис или документ не вводятся.

## 10. Отказоустойчивость

> **Статус раздела:** целевая спецификация. Что из неё реально работает в сети и
> почему текущий `promoteStandby` ещё не является failover с кворумом — в
> «Фактическом состоянии на 2026-12-28» и плане шага 21 (раздел 26).

### 10.1 Роли и что реплицируется

| Роль | Что делает |
|---|---|
| `owner` | владелец: полный доступ, назначает администраторов и заместителей |
| `admin` | управляет сервисом и правами, кандидат в заместители |
| `successor` | заместитель: держит копию, принимает полномочия при отказе |
| `member` | обычный участник |

Реплицируется: дескриптор сервиса, политика доступа, состояние документов
(снапшот + операции), список заместителей. Не реплицируется: presence,
локальные настройки вида, кэш каталога.

Режимы заместителя:

- `hot` (по умолчанию) — подключён, получает операции, сервис в `Standby`;
  переключение почти мгновенное;
- `cold` — только конфигурация, сервис стартует при отказе; переключение
  дольше (секунды), и без снапшота документ остаётся `Degraded` (только
  чтение), пока владелец не вернётся.

### 10.2 Обнаружение отказа

Актуализировано шагом 21 (`AuthorityTimings`, дефолты подобраны под бюджет ≤ 10 с):
- активный ведущий (`isLeader`, только при штатном ведении сервиса) шлёт подписанный
  `authority-heartbeat {service, epoch, revision, members, endpoints, signature}`
  каждые **1 с** по каналу `control` (`heartbeatIntervalMs = 1000`); `leader` и
  `members` — канонические 32-hex `peerId`;
- `suspicionMs = 4000` (подозрение после 4 с без heartbeat), `failureMs = 5000`
  (отказ и запуск выборов по таймауту; старые 6 с / 10 с заменены);
- разрыв транспортной сессии ведущего (`peerDisconnected` от текущего `hostPeer`)
  ставит досрочный запуск выборов после `disconnectGraceMs = 300` мс (защита от
  мгновенного reconnect-glare, вместо ожидания 5 с);
- `electionTimeoutMs = 2500`, `maxAttempts = 3` у одной кампании кандидата;
  повторный цикл при полном отсутствии кворума — не чаще `retryCooldownMs = 20000` мс;
  `cold` кандидаты стартуют с дополнительной задержкой `coldDelayMs = 2000` мс и
  ранжированием через `campaignStaggerMs = 250` мс (hot раньше cold);
- внутри `CollabHostService` таймауты авторитета считаются по **монотонному**
  `QElapsedTimer` (не от `QDateTime` настенных часов); модели получают `nowMs`
  параметром. Таймауты переопределяются `setAuthorityTimings` (используется тестами).
- Пока сервис в `NoLeader`/`Degraded` или переподключается к новому лидеру,
  `CollabHostService::isServiceWritable` возвращает `false`: локальные правки
  текста, фигур, `board-state`, `replica-op` и чата блокируются (клиент в read-only).

### 10.3 Выборы

1. Список заместителей упорядочен явно (приоритет задаёт владелец), а не по
   времени подключения.
2. Кандидат — первый подключённый `hot`-заместитель; `cold` — только если
   других нет, с задержкой.
3. Кандидат (`AuthorityElection::startCampaign` — кампания только за самого
   себя) рассылает подписанный `authority-claim {service, epoch, candidatePeerId,
   termNonce, members, signature}`; подпись — сессионным ключом транспорта
   (`Identity::sign`, проверяется `Identity::verify` по карточке сессии
   `PeerSessionInfo::identity` отправителя, а `candidate` обязан равняться
   транспортному отправителю сокета — чужой `candidate` с одного сокета не пройдёт).
4. Подтверждают голосующие из снимка `members` последнего валидного heartbeat
   (`AuthorityVoter`): один голос на эпоху на узел (тот же claim получает
   идемпотентный повтор `ack`, другой кандидат/`termNonce` — `already-voted`),
   кандидат обязан входить в `successors`, узел-голосующий обязан входить в
   `members`; голос и `maxSeenEpoch` сохраняются синхронно в `collab_authority_votes`
   ДО отправки подписанного `ack` и восстанавливаются после перезапуска.
   `voter` в `ack` сверяется с отправителем сокета. Кворум — `N/2 + 1` от состава
   последнего heartbeat (при пустом `members` кворум 0 — кампания не стартует).
5. Нет кворума за `electionTimeoutMs` — повтор с большей эпохой и новым `termNonce`
   до `maxAttempts` (3). При отсутствии кворума статус `no-leader`/`no-quorum`,
   режим только чтения и повтор цикла не чаще `retryCooldownMs` (20 с). Гонка
   разрешается детерминированным backoff по приоритету заместителей (hot раньше cold,
   затем `priority`/`peerId`) и правилом «не менять уже отданный голос в эпохе»;
   `claimBeats` используется только как вспомогательное сравнение, а не повод для
   переголосования.
6. Решение о новом лидере — подписанный новым лидером `authority-changed {owner,
   leader, epoch, endpoint, reason, termNonce, signature}` (owner не меняется!).
   Старый ведущий при получении `authority-changed` или валидного heartbeat с
   бОльшей эпохой переводит `isLeader = false` (прекращает heartbeat и приём правок
   старой эпохи). Мутации несут `epoch` и отвергаются при несовпадении эпохи
   ведущего.
7. Fencing: каждая операция несёт эпоху; ведущий отвергает меньшую. После
   слияния разделённых сетей побеждает большая эпоха, CRDT сливает состояние,
   конфликт пишется в журнал.

### 10.4 Продвижение

```text
отказ ведущего
  → выборы (6–10 с)
  → новый ведущий: состояние Standby → Running
  → рассылка authority-changed {epoch, owner, endpoint, reason}
  → catalog-changed, access-effective
  → клиенты обновляют адрес и переподключаются
  → аренды старой эпохи аннулируются, клиенты перезапрашивают блокировки
```

Цель: правки недоступны не дольше 5–10 с; после переключения — обычный режим.
Документы показывают баннер «Ведущий: Борис (эпоха 4)».

Если `hot`-заместителя нет и `cold` не имеет снапшота — сервис поднимается как
координатор (`Degraded`), документы доступны только на чтение; владелец при
возвращении может передать полное состояние.

### 10.5 Автопредложение резерва

- при подключении пользователя из списка заместителей владелец шлёт
  `standby-offer {service, mode, snapshotBytes}`;
- диалог: «Вы назначены заместителем сервера X. Держать резервную копию?»
  с вариантами «Сейчас», «Всегда», «Нет»; ответ хранится в
  `collab.autoStandby` и в записи заместителя;
- согласие → `standby-apply {descriptor, policy, snapshot}`; без согласия
  заместитель остаётся `cold` и помечается в документе сервиса как
  «копии нет»;
- вариант «только в момент отключения» — это `cold`: допустим, но с
  предупреждением о длительности переключения.

### 10.6 Уведомления

- `authority-changed` обновляет системную переменную
  `collab.authority.<serviceId>`; открытые документы показывают баннер;
- в документе «Сеть» и «Сервис» — состояние, ведущий, эпоха, состав, резерв;
- уведомление при переключении: «Сервер недоступен. Ведущий — Борис;
  резерв — Анна»;
- причина указывается: `timeout`, `handback`, `transfer`, `owner-left`.

### 10.7 Передача и возврат полномочий

- **Принудительная передача** (`authority-transfer`): владелец выбирает
  заместителя; две фазы — `prepare` (цель загружает состояние и отвечает
  `ready`) и `commit` (эпоха+1, рассылка `authority-changed`); старый ведущий
  остаётся репликой. Сценарий: владелец уходит, сессия продолжается.
- **Возврат** (`handback`): вернувшийся владелец подключается как гость и
  просит вернуть управление; текущий ведущий подтверждает, эпоха+1, владелец
  снова ведущий. Отказ возможен: сила не применяется, иначе раскол.
- **Автоматического возврата нет** — иначе «мигание» при каждом
  переподключении.
- Владелец может снять заместителя и назначить нового в любой момент.

### 10.8 Топология, presence и цена при большом числе клиентов

#### Модель стоимости

N участников, R событий в секунду на участника (операции и presence), S байт
на событие. В комнате каждое событие по замыслу должно дойти до всех, поэтому
суммарный трафик сети близок к N²·R·S при любой топологии: топология не
уменьшает объём, а перераспределяет, кто и сколько отдаёт.

| Топология | Соединений у клиента | Отдача клиента | Отдача верхнего узла | Где уместна |
|---|---|---|---|---|
| Звезда (сейчас) | 1 | R·S | N²·R·S (ведущий) | 16 по умолчанию; до ~50 с AOI при поднятом лимите |
| Полная сетка | N−1 | (N−1)·R·S | нет, распределена | ≤ 8–12, малая задержка |
| Звезда + суперпиры | 1–2 | R·S | суперпир ~N^{3/2}·R·S, корень ~√N·N·R·S | 16–200 |
| Дерево глубины d | 1–2 | R·S | корень ~N^{1+1/d}·R·S | большие комнаты |
| Выделенный сервер | 1 | R·S | сервер ~N²·R·S, но это его канал | > 100 или интернет |
| Gossip | k | k·R·S | суммарно N·k·R·S | чат без ведущего, offline |

Пример: presence 10 Гц по 60 байт, 50 участников — каждый получает
~49·10·60 ≈ 29 КБ/с, а отдача ведущего 50·49·10·60 ≈ 1,4 МБ/с (~12 Мбит/с).
Для 16 участников это ~1,2 Мбит/с — значение по умолчанию `maxPeers = 16`
выбрано удачно. Для 200 участников отдача ведущего — уже ~24 МБ/с
(~190 Мбит/с): звезда упирается в канал ведущего.

#### Что уменьшает объём (по эффекту)

1. **Подписки.** Клиент получает только открытые у него сервисы, документы и
   каналы чата; не подписан — не получает ничего.
2. **AOI (область интереса).** Доска знает видимый прямоугольник каждого
   клиента (`view` из presence): ведущий не пересылает курсоры вне его, а при
   включённом AOI для операций — и правки невидимых карточек (досинхронизация
   области при панораме — отдельным снапшотом).
3. **Latest-wins и коалесинг.** Новые позиции присутствия заменяют не
   отправленные старые; операции копятся 50 мс и уходят одним кадром; при
   backpressure не копится очередь, а отбрасывается устаревшее.
4. **Упаковка.** Presence и операции — бинарные (varint/фиксированные поля),
   JSON остаётся для управления; снапшоты — со сжатием.
5. **По требованию.** Снапшот — только при входе; контент карточки — по
   запросу и праву `board.card.content.read`, а не пушем; вложения — по
   хэшу у владельца или любого держателя; история чата — страницами (последние
   N сообщений, старые по прокрутке).
6. **Частота.** Курсор 10–15 Гц и только при движении; `view` 1 Гц; «печатает»
   1 Гц; неактивное окно и свёрнутый клиент молчат.
7. **Получатели.** Не шлём тому, у кого нет `board.view`; наблюдатели с
   отключённым показом курсора не транслируют свой.
8. **Дедупликация.** Ключ `(author, seq)` — одно событие не обрабатывается
   дважды при суперпирах и повторной доставке.

#### Чат и доска отдельно

**Чат.** Сообщения мелкие и редкие, но история и вложения быстро растут.
Комната из 200 всё равно рассылает каждое сообщение 199 получателям, поэтому
нужны: подписка на каналы/ветки, страницы истории (последние N), вложения по
требованию и по хэшу, а для больших комнат — суперпиры или `CollabRoom`.
«Печатает…» — 1 Гц, latest-wins. Вариант без ведущего — gossip (этап 5).

**Доска.** Основной трафик — не карточки, а курсоры и выделение; их режут
AOI, частота, коалесинг и интерполяция. Операции карточек мелкие и уходят
пакетами; контент карточек и вложения — по требованию и с правом
`board.card.content.read`. Полный снапшот — только при входе (и при
досинхронизации области, если включён AOI для операций).

#### Топологии подробнее

**Звезда (сейчас).** Ведущий — единственный, кто валидирует и рассылает.
Заместитель тоже подключается к ведущему и получает операции; при отказе
клиенты переподключаются к новому ведущему по каталогу (0.5–2 с). Предел —
исходящий канал и CPU ведущего; плохой Wi-Fi ведущего тормозит всех. Для
LAN-комнат это нормально до 16 участников; при поднятом `collab.maxPeers` и с
AOI, подписками и коалесингом — до ~50.

**Полная сетка.** Все со всеми: presence идёт напрямую, задержка минимальна,
ведущий не тратит канал на пересылку. Но соединений N·(N−1)/2, а отдача
каждого — (N−1)·R·S. Годится для маленьких комнат (≤ 8–12) и, скорее, только
для presence: операции и блокировки всё равно валидирует ведущий, иначе
пропадает единый авторитет.

**Звезда + суперпиры (дерево глубины 2).** Ведущий назначает K ретрансляторов
из участников (по RTT и запасу канала; можно вручную), каждый клиент привязан
к одному. Ретранслятор пересылает события своих детей вверх и рассылку вниз.
Ведущий остаётся единственным авторитетом, ретранслятор — не заместитель: у
него нет полномочий, его можно снять, при обрыве дети переподключаются к
другому или к ведущему. При N = 200 и K = M ≈ 14 отдача ведущего и каждого
ретранслятора ~13–14 Мбит/с (вместо ~190 Мбит/с у звезды), а клиент получает
~1 Мбит/с. Ретранслятор — полноценный участник с правами на документ, поэтому
назначать можно только доверенных.

**Дерево большей глубины.** Ведущий → K → K² → …; корень отдаёт
~N^{1+1/d}·R·S, ниже нагрузка падает. Нужно много ретрансляторов и
поддержание дерева; для LAN обычно хватает глубины 2.

**Выделенный сервер (`Servers/CollabRoom`).** Та же звезда, но на узле
владельца или доверенной машине: хороший канал, без GUI, клиенты держат
O(1) соединений. Нужен для > 100 участников и интернета; сервер либо ведущий,
либо чистый ретранслятор. Чужой сервер без согласия владельца документы не
видит.

**Gossip для чата без ведущего.** Подписанные сообщения `(author, seq)`,
рассылка k соседям, дедупликация по хэшу, анти-энтропия по векторам версий.
Плюсы: нет ведущего, устойчиво к обрывам; минусы: без авторитета нет модерации
и банов, история живёт только у участников, порядок — на CRDT. Для доски с
правами и блокировками не подходит; для чата — отдельный эксперимент этапа 5.

#### Почему «просто P2P» не масштабируется

P2P не уменьшает суммарный broadcast: всё равно каждое событие доходит до
каждого. P2P лишь размазывает нагрузку по участникам и убирает единую точку
отдачи. Для большой комнаты выбор такой: сузить поток (подписки, AOI,
коалесинг, загрузка по требованию), раздать отдачу (суперпиры) или вынести
ведущего на сервер с хорошим каналом. Чат дополнительно экономит на
подписках и страницах истории; доска — на AOI и загрузке контента.

#### Рекомендуемый порядок

1. Этап 3: звезда + presence с курсорами, именами и AOI, коалесинг, бинарный
   presence, локальные псевдонимы. `collab.maxPeers` остаётся 16 по умолчанию
   и доступен как глобальная переменная с диапазоном 2–64 для тонкой
   настройки; выше 24 для звезды нужны AOI и запас канала.
2. Этап 5: суперпиры (`collab.fanout = star|relay-tree`) с порогом по числу
   пиров; метрики отдачи и копий.
3. `CollabRoom` — для > 100 участников и интернета.
4. Полная сетка — только для малых комнат и только presence.
5. Gossip-чат без ведущего — отдельный эксперимент.

## 11. Документы и команды

### 11.1 Документы

Фактически зарегистрированные в `WidgetsBuilder` документы Collab (все цвета и
глифы записаны в `src/Configurations/assets/themes/dark/documents.yaml` по
полному имени класса и по xtype в `tabs.colors` и `tabs.glyphs`):

| xtype | Класс | Синглтон | Назначение |
|---|---|---|---|
| `collab-network` | `Content.Collab.CollabNetworkDocument` | да | выключатель сети, порт/`peerId`, «Автообнаружение (LAN)», группа «Доступ из интернета (NAT / ICE)», список рядом, журнал, вход в лобби/сервисы/гостевую/аудит/DevTools/приглашения |
| `collab-services` | `Content.Collab.CollabServicesDocument` | да | свои сервисы: таблица, создание, включение/удаление, открытие `collab-service` |
| `collab-service` | `Content.Collab.CollabServiceDocument` | нет | параметры, доступ, участники, гостевая/аудит, «Выгнать всех»; id = `serviceId`, `title` = имя сервиса |
| `collab-lobby` | `Content.Collab.CollabLobbyDocument` | да | все комнаты (локальные и из каталогов пиров), видимость, участники, вход в комнату |
| ~~`collab-guest-room`~~ (удалён) | — | — | перенесено списком во вкладку «GNS Node» (GNS-гости) и «TCP/TLS Room» (TCP-гости) документа `collab-network` |
| `collab-audit` | `Content.Collab.CollabAuditDocument` | нет | аудит сервера (`collab.service` пуст) или сервиса; копирование JSON |
| `collab-chat` | `Content.Collab.CollabChatDocument` | нет | чат (личный или сервисный по `collab.service`/`chat.id`), история, вложения и стикеры |
| `collab-whiteboard` | `Content.Collab.CollabWhiteboardDocument` | нет | локальная/файловая/буферная доска или сервисная (`collab.service` + `collab.document`) |
| `collab-text` | `Content.Collab.CollabTextDocument` | нет | совместный текст старого фасада `CollabService` |
| `collab-sticker-pack` | `Content.Collab.StickerPackDocument` | нет | пакеты стикеров |
| `collab-devtools` | `Content.Collab.CollabDevToolsDocument` | да | отладка сетевых событий Collab |
| `collab-invites` | `Content.Collab.CollabInvitesDocument` | да | таблица выданных приглашений и их статусов (`active`/`exhausted`/`expired`/`revoked`); фильтр `collab.service`, выпуск, копирование токена, отзыв и принятие приглашения |

Фактическая структура вкладок:

- **`collab-network`** имеет вкладки **«Сеть»** и **«Рядом»**. Вкладок
  «Подключения», «Перезапустить порт», ручного адреса внутри UI и «Скрытый
  режим» в виджете нет (ручной адрес доступен через команду
  `collab-network action=connect, address=...`).
- **`collab-service`** — форма параметров (`PropertiesListWidget` прав,
  настройки сервиса и видимость, замки/участники, кнопки действий), а не
  описанный в старом проекте набор из четырёх вкладок «Параметры/Доступ/
  Заместители/Журнал». Вкладки «Заместители» с кнопками передачи/возврата и
  «Журнал» сервиса — план шага 21 (раздел 26).

Состояние — в переменных контекста документа (см. [правила документов](../documents/README.md)).
Проверенные значения, которые публикуются в коде:

| Документ | Переменные |
|---|---|
| `collab-network` | `network.enabled`, `network.port`, `network.peerId`, `network.peers` (число обнаруженных пиров), `network.connections` (число сессий), `network.discovery`; переменные шага 19: `nat.mode`, `nat.mapped`, `nat.externalAddress`, `nat.externalPort`, `nat.endpoint` (`host:port` внешнего маппинга или пусто), `nat.method` (`upnp`/`nat-pmp`), `nat.status` (`off`/`probing`/`mapped`/`double-nat`/`failed`), `nat.cgnat`, `nat.manualEndpoint` (ручной адрес или пусто); `nat.endpoint` возвращает приоритетно ручной адрес, затем маппинг, затем наблюдение STUN; `network.instanceId` нет |
| `collab-services` | `services.count`, `services.running`, `services.joined` (`service.selection` не публикуется) |
| `collab-service` | `service.id`, `service.name`, `service.enabled`, `service.portMode`, `service.port`, `service.accessRevision`, `service.state`, `location`, `title` |

Глобальные переменные: реально публикуются `collab.server` (признак «на узле
есть сервисы», используется также как capability при glare) и, начиная с шага 21,
`collab.authority.<serviceId>` — `QVariantMap` полей `service`, `owner` (неизменный
владелец), `leader` (канонический 32-hex `peerId` ведущего), `epoch`, `status`
(`running`/`standby`/`degraded`/`no-leader`), `reason`, `endpoint`. Запись в
`globalContext` выполняется **только при изменении мапы** (дедупликация
`publishedAuthorityMaps` — heartbeat раз в секунду не порождает лишних сигналов).
Переменная `collab.authority.*` **не зарегистрирована** в `SystemOptionsRegistry`,
поэтому `SystemOptionsStore` не сохраняет её в `options.yaml`. Переменные
`collab.network.enabled` и `collab.access.revision.<serviceId>` по-прежнему
не публикуются (для сети используйте зарегистрированную `collab.enabled`).

Правило регистрации нового документа: фабрика в `WidgetsBuilder` через
`WidgetRegistry::registerFactory` с `className`, `xtype`, `singletone` и
заголовком; записи **в обе секции** `tabs.colors` и `tabs.glyphs` в
`dark/documents.yaml` и по классу, и по xtype; теги `document_tags` отдельной
миграцией базы `documents` (для `collab-invites` — `collab`, `collab-settings`,
без `collab-shared-doc`). Ориентиры цвета/глифа: `collab-network` —
`#61afef`/`🖧`, `collab-services` — `#c678dd`/`🧩`, `collab-service` —
`#56b6c2`/`🔌`, `collab-audit` — `#d19a66`/`🧾`.

### 11.2 Команды

Реально реализованные действия команд (сверены с `execute()` команд модуля):

```text
# Сеть
collab-network action=status|refresh
collab-network action=enable|disable
collab-network action=discovery, value=true|false                     # автообнаружение LAN (дефолт false)
collab-network action=nat[, mode=off|auto][, external=<host:port>|""]     # статус NAT; mode — режим; external — ручной адрес ("" — сброс)
collab-network action=connect, address=<host:port|p2p:peerId>, [password=...] # IPv4:port, [IPv6]:port, домен:port или p2p:<32 hex>
collab-network action=disconnect, [peer=<peerIdHex>]                  # без peer — отключить всех

# Сервисы
collab-service action=list|status|remote|joined
collab-service action=create, name=..., class=collab-whiteboard|collab-chat|..., document=<id>, title=..., storage-kind=file|buffer, storage-ref=<путь или буфер>
collab-service action=enable|disable|remove, id=<serviceId>
collab-service action=rename, id=..., name=...
collab-service action=port, id=..., mode=inherit|fixed|auto, [port=...]  # меняет поля дескриптора, не открывает отдельный сокет
collab-service action=join, peer=<hex>, service=<id>, [document=<id>]
collab-service action=join, address=<host:port>, service=<id>, [document=<id>]  # сам подключается, ждёт каталог без QEventLoop и входит (шаг 23)
collab-service action=leave, service=<id>

# Права, роли, TOFU, аудит
collab-access action=list, service=<id>
collab-access action=set, service=..., subject=all|user:<hash>, scope=service|docclass:<c>|doc:<id>|item:<id>, key=..., value=...
collab-access action=remove, service=..., subject=..., scope=..., key=...
collab-access action=effective, service=..., [subject=...], [document=<id>], [item=<id>]
collab-access action=roles, service=<id>
collab-access action=role, service=<id>, subject=user:<hash>, role=admin|moderator|member|guest
collab-access action=audit, service=<id>, [limit=100]
collab-access action=trust, service=<id>, mode=open|guest-room|approval
collab-access action=guests, service=<id>
collab-access action=approve, service=<id>, guest=<peerHex>[, role=...]   # либо deny

# Авторитет — фактический поднабор
collab-authority action=status, service=<id>
collab-authority action=standby, service=<id>, subject=user:<hash>, [priority=0], [mode=hot|cold]  # hot|cold
collab-authority action=unstandby, service=<id>, subject=user:<hash>  # также action=remove
collab-authority action=promote, service=<id>, [force=false]   # без force — только при недоступном ведущем/NoLeader
collab-authority action=transfer, service=<id>, to=<user:<hash>|peer:<hex>>   # prepare → ready → commit
collab-authority action=handback, service=<id>, [accept=true|false]  # владелец шлёт запрос; ведущий с accept отвечает

# Приглашения
collab-invite action=create, service=<id>, role=guest|member|moderator, [ttl=3600], [uses=1]
collab-invite action=list, [service=<id>]        # при пустом service выводит все (реализовано)
collab-invite action=open, [service=<id>]        # открывает документ collab-invites (реализовано)
collab-invite action=revoke, jti=<id>
collab-invite action=verify, token=<base64url>
collab-invite action=accept, address=<host:port>, token=<base64url>

# Диагностика и старый фасад
collab-diagnostics [format=table|json]   # table — таблицы в консоль; json — одна строка компактного JSON без секретов (шаг 24)
collab action=host|join|leave|status   # фасад CollabService (port по умолчанию 48630), не публикует сервисы каталога
```

Действия из старого плана, которые **не** реализованы (не вызывать как
существующие): `collab-network action=hidden|alias|alias-reset` (`action=discovery`
уже реализован в шаге 16); `collab-service action=share`; `collab-access
action=grant|revoke` (вместо них `set|remove`). В `collab-authority` уже работают
`action=transfer` (`to`/`target`), `action=handback` (`accept`), `mode=cold` и
`promote force=true` (шаг 21, раздел 26). У `collab-invite` действие `open`
уже реализовано.

Все значения проверяются теми же сервисами, что и UI: команда не даёт обойти
права.

## 12. Протокол

Конверт поверх существующих каналов (канал 0 — управление, 1 — документы,
2 — `assets` для медиа/стикеров, 7 — presence). В коде версия конверта
сообщений Collab — **`v: 1`** (не `2`); поля лежат в одном плоском объекте:

```json
{ "v": 1, "type": "board-state", "service": "6f1d2c3b-…", "doc": "board-1", "…": "…" }
```

`CollabMessages::decode` кладёт в `Message::body` этот же плоский JSON-объект
целиком (вложенного ключа `"body"` на проводе нет). Сообщения без `service`
относятся к сервису по умолчанию — совместимость со старыми
`collab-text`/`collab-whiteboard`.

| Сообщение | Канал | Кто шлёт | Смысл |
|---|---|---|---|
| `catalog-request` / `catalog-response` | 0 | любой | каталог по ревизии |
| `catalog-changed` | 0 | узел | сервис добавлен/изменён/убран |
| `service-status` | 0 | узел | **не реализовано** (планируемое состояние/`goingAway`; в коде не передаётся) |
| `access-effective` / `access-updated` | 0 | ведущий | права адресата, ревизия |
| `access-denied` | 0 | ведущий | отказ, ключ, ревизия |
| `authority-heartbeat` | 0 | ведущий | эпоха, ревизия, состав |
| `authority-claim` / `authority-ack` | 0 | заместитель | выборы |
| `authority-changed` | 0 | новый ведущий | эпоха, владелец, адрес, причина |
| `standby-offer` / `standby-response` / `standby-apply` | 0 | ведущий ↔ заместитель | предложение роли и согласие/отказ, передача копии и `memberSubjects` (подписаны) |
| `authority-transfer` / `authority-handback` | 0 | ведущий / владелец | двухфазные transfer и handback (подписаны) |
| `lock-request`/`granted`/`denied`/`released`/`heartbeat` | 1 | клиенты | аренды |
| операции документов (`text-*`, `board-*`) | 1 | клиенты | операции документов |
| `presence` (`presence-view` не используется — `view` внутри `presence`) | 7 | клиенты/ретрансляторы | JSON курсор, выделение, область видимости; `cursorHz` Гц, latest-wins |
| `replica-op` | 0 | клиенты ↔ ведущий | CRDT `ReplicaOp` в поле `op` и `epoch` сервиса |
| `chat-message` / `chat-update` | 0 | клиенты ↔ ведущий | сообщения и их версии (`ChatMessages`, `ChatJournal`) |
| `p2p-signal` | 0 | пиры (с TTL и маршрутизацией через общих пиров) | сигнал ICE custom signaling (`data` base64url, `from`/`to`, `ttl`), E2E на транспортном слое |
| `fanout-capability` / `fanout-offer` / `fanout-accept` / `fanout-decline` / `fanout-assign` / `fanout-attach` / `fanout-attached` / `fanout-detach` | 0 | ведущий ↔ участники | топология `relay-tree` (`v:1`, `epoch`, `topologyRevision`); принимаются только от текущего ведущего (шаг 22) |
| Бинарный `RCF1` (`FanoutFrameCodec`) | 7 | лист ↔ релей ↔ ведущий | слепой перенос неизменного `CGRP` с внешним `origin` (32 hex, защищён внутри `AAD1` CGRP), `seq` presence, `hops <= 2` (шаг 22) |

Фактический статус протокола на 2026-12-30:
- обрабатываются `catalog-request`/`catalog-response`/`catalog-changed`, `sync-request`/
  `snapshot`, операции текста/доски, CRDT `replica-op` и `board-state` с общими
  серверными правилами `RoomBoardRules` (используются и `CollabHostService`, и
  `CollabRoomCore`), `access-*`, `lock-*`, `presence` и слепые fanout-кадры `RCF1`
  на канале 7, чат (`chat-message`/`chat-update` через общий `ChatJournal`) и
  `invite-redeem`/`invite-accepted`/`invite-denied` (в т.ч. сетевой redeem);
- `fanout-*` JSON управления принимаются только от текущего ведущего сервиса и при
  совпадении `epoch` и не меньшем `topologyRevision`; `fanout-assign` с `isRelay=true`
  требует локального согласия `collab.fanoutRelayAllowed`;
- все `authority-*` и `standby-offer`/`standby-response`/`standby-apply` сообщения
  подписываются ключом подписи узла сессии (`CollabNetworkService::signTranscriptData`
  → `Identity::sign`), транскрипт домена `redcomplex-collab-authority-v1` с
  длина-префиксами полей и отсортированными членами (`AuthorityMessages::signatureTranscript`).
  Проверка — `Identity::verify` по карточке сессии (`sessionCardFor`) со сверкой
  `candidate`/`voter`/`leader` с транспортным отправителем. Обрабатываются все
  типы: `authority-heartbeat`, `authority-claim`/`authority-ack` (с кворумом и
  журналом `AuthorityVoter`), `authority-changed`, `authority-transfer` (фазы
  prepare/ready/commit/abort) и `authority-handback` (запрос/ответ).

Ограничения в коде: управление и операции документов — JSON (лимит канала 0 —
`maxPayloadBytes = 64 КиБ`, канала 1 — `256 КиБ` в `buildUserConfig`); presence
тоже передаётся **JSON** в `CollabMessages` (не бинарные 40–80 байт); специальной
нарезки снапшотов документа с SHA-256 и докачкой нет (чанкинг и сверка хэша
реализованы для медиа-объектов канала `assets`, а не для JSON-снимков доски);
лимит правил политики проверяется `AccessPolicy`.

Подпись и шифрование: парные/групповые кадры транспорта закрываются общим
`CollabE2ESession` (`Libs/Collab/e2e/`), используемым и GUI `CollabNetworkService`,
и сервером `CollabRoomServer`. Внутри `relay-tree` используется вложенный `CGRP`
с `extraAad = originPeerId` (в реализации libsodium этого окружения блок `AAD1`
помещается внутрь шифруемого plaintext под тот же Poly1305 MAC; при пустом
`extraAad` байтовый формат прежний) и отдельный `innerGroupReplay`.

Фактическое presence на проводе (`CollabMessages` → `CollabPresence::toJson`,
после очистки `name`/`color` отправителем):

```json
{ "v": 1, "type": "presence", "service": "6f1d2c3b-…", "doc": "board-1",
  "peer": "…", "seq": 17, "boardCursor": { "x": 120.5, "y": 80.0 },
  "selection": ["card-42"], "view": { "x": 0, "y": 0, "w": 1600, "h": 900 },
  "tool": "select", "visible": true }
```

Идентификаторы `peerId` унифицированы (шаги 17, 20, 21): канонический `PeerId` —
**32 строчных ASCII hex-символа** (`normalizePeerId` приводит и 64-hex строку
повторного hex). В авторитете (`leader`, `candidate`, `voter`, `members`), поле
`collab.host` и presence (`peerId`/`peer`) используется канонический 32-hex
формат. Для аренд блокировок `localHolder()` — внутренний строковый токен держателя
(`localPeerId().toHex()`), сравниваемый единообразно по держателю; сетевые ключи
прав привязаны к `subject` (`user:<userHash>` или `all`), а не к формату строки холдера.

Права и личность presence (шаги 20 и 22): `name` и `color` в сети очищаются;
на клиенте кадр в звезде принимается по транспортному `sender` сессии, поле
`peer` из JSON доверяется только в кадрах от `hostPeer` (ведущего). В дереве
`relay-tree` идентичность автора берётся из внешнего `origin` только после
проверки внутреннего `CGRP` с AAD `origin` и совпадения внутреннего
`peerId`/`seq` с внешними (и `canPeerView`/`isViewer` на ведущем); на слепом
релее ветки вверх дополнительно проверяется совпадение транспортного отправителя
с `origin` и членство в назначенных детях.

## 13. Данные

Схемы определяются миграциями в `src/Configurations/database_types/migrations/`
и списком миграций в yaml каждого типа (все типы включены в
`src/Configurations/bootstrap.yaml`, секция `database-types.items`). История
`collab` сведена к одной начальной миграции `20261218200000` плюс миграции
`20261223120000` — это зафиксировано комментарием в самом SQL («релиз с Collab
ещё не выходил»). Поэтому дальнейшие изменения схемы оформляются новыми
инкрементными миграциями, а не переписыванием уже применённой `20261218200000`.

### Тип `collab` (`data/collab.db`, `encrypted: true`, SQLCipher)

Файл `src/Configurations/database_types/collab.yaml` содержит миграции (актуальная — 20261229160000):

1. `20261218200000` — создаёт 11 таблиц:
   - `collab_network` (`id=1`, `enabled`, `listen_port`, `discovery`,
     `display_name`, `instance_id`) — **в коде сейчас не используется**
     (`CollabStorage` не имеет методов чтения/записи этой таблицы; настройки
     сети живут в `options.yaml` через системные параметры);
   - `collab_services` (с полями `visible_in_lobby`, `trust_mode`,
     `max_participants`, `policy_revision`, `authority_epoch`, `authority_owner`,
     `authority_leader`, `authority_endpoint`, `revision` и др. — по фактическому SQL);
   - `collab_service_documents` — таблица документов есть, но модель дескриптора
     использует одно поле `ServiceDescriptor::document`;
   - `collab_deputies` — начиная с шага 21 `saveService` пишет реальные
     `priority`, `mode` (`hot`/`cold`) и `accepted` (0/1), а `loadServices` читает
     их в `authority.deputies` и упорядоченный `successors`;
   - `collab_access`, `collab_peers`, `collab_aliases`, `collab_roles`,
     `collab_audit` (`action`, `actor`, `target`, `details`, `created_at`);
   - `collab_invites` — `jti` PK, `service_id`, `role`, `issuer`, `issued_at`,
     `expires_at`, `max_uses`, `uses`, `revoked` (+ колонка `token` из миграции
     `20261229120000`);
   - `collab_peer_access` — решения доступа узла для пиров.
2. `20261223120000` — `collab_participant_colors` (`subject` PK, `color`,
   `updated_at`): цвет участника чата закрепляется ведущим и переживает
   переподключение;
3. `20261229120000` (шаг 18) — токен инвайта в `collab_invites` и таблица
   `collab_invite_uses` (см. раздел 23);
4. `20261229160000` (шаг 21) — колонки `authority_leader`/`authority_endpoint`
   в `collab_services`, журнал голосов `collab_authority_votes`
   (`service_id` PK, `max_seen_epoch`, `last_voted_epoch`, `voted_candidate`,
   `voted_term_nonce`) и чекпоинты резерва `collab_standby_snapshots`
   (`service_id` PK, `mode`, `epoch`, `revision`, `state_json`).

### Серверная база `CollabRoom` (`room.db`, SQLCipher, отдельный автономный exe)

`src/Servers/CollabRoom/sqlcipher_room_store.*` не использует профильный реестр
`DatabasesService` и не описывается в `bootstrap.yaml` (автономный сервер без
рабочего стола). Файл `<data-dir>/room.db` открывается напрямую `sqlite3_open_v2`
через библиотеку `sqlcipher` с ключом из `--db-key-file`/`COLLAB_ROOM_DB_KEY`
(`PRAGMA key`), WAL и `room_schema_version` версии 1. Таблицы: `room_services`
(`descriptor_json` + `enabled`), `room_access` (`AccessPolicy` JSON), `room_states`
(эпоха, лидер, JSON снимков документов `boardState`/`text`/`board`), `room_chat`
(последние сообщения с уникальным `message_id` на комнату), `room_roles`
(`subject` → `role`).

### Соседние типы баз Collab

- `collab_chat` (`encrypted: true`, миграция `20261220100000`) — отдельный файл
  базы на чат (`storageRef`/`chat.id`), сообщения и `ChatJournal`.
- `collab_media` (`encrypted: false`, миграция `20261225120000` и далее по
  `collab_media.yaml`) — общий открытый content-addressed кеш медиа-вложений и
  стикеров по sha256 с дедупликацией, квотами и LRU-очисткой; намеренно не
  шифруется, чтобы быть доступным и в профиле `default` (старое файловое
  SQLCipher-хранилище медиа конвертируется в открытое). Секреты и приглашения
  там не хранятся.

Профиль `default` не допускается к сети и зашифрованным базам: это проверяется
и через `Resources::allowsEncryptedStores()`, и явной проверкой авторизации
`UsersService` в `CollabNetworkService::buildUserConfig`/`shareDocument`.

### Планируемые изменения схемы

- **Шаг 18 (`collab-invites`):** новая миграция типа `collab` (по правилам
  [типов БД](../database-types/README.md), с `up`/`down` SQL и записью в
  `collab.yaml`):
  - `ALTER TABLE collab_invites ADD COLUMN token TEXT NOT NULL DEFAULT ''`
    (база шифруется SQLCipher, поэтому хранение токена допустимо; пустой
    `token` у старых строк означает «токен не сохранён» — кнопка копирования
    недоступна, доступны отзыв и выпуск нового);
  - таблица `collab_invite_uses` (`id` PK AUTOINCREMENT, `jti`, `subject`,
    `used_at`) и индекс по `jti` — кто и когда погасил использование, вместо
    разбора строк `details` в аудите (старые принятия по желанию бэкфиллятся из
    `collab_audit` с `action='invite.redeem'`, `details=jti`).
- **Шаг 21 (hot/cold заместители):** отдельная миграция для `mode`/`accepted`
  не обязательна — колонки уже есть; нужно писать и читать их реальные значения
  и расширить представление заместителя (например, `ServiceSuccessor { subject,
  mode, priority, accepted }` в дескрипторе/модели вместо одного
  `QStringList`, с JSON-совместимостью для старых строк `successors`).
  Персистентный кеш `cold`-резерва на диске — отдельное решение шага 21.

## 14. Этапы

Фактическое состояние на 2026-12-28: этапы 0–2 и security/UI/лобби/гостевая/
аудит выполнены; этап 3 (доска и presence в UI) и этапы 4–5 выполнены частично.
Дополнительно к старой сводке реализованы операции CRDT доски, вложения и
стикеры чата с типом БД `collab_media`, журнал редактирования/удаления чата,
стикер-паки и `collab-devtools`. Полная сверка по шагам — в таблице раздела 20;
ниже критерии этапов сохранены как исходная проектная спецификация.

### Этап 0. Транспорт, режим сети, документ «Сеть»

- `CollabNetworkService`: выключатель, транспорт, обнаружение, параметры
  `collab.*`; `CollabService` получает транспорт извне (рефакторинг).
- Документ `collab-network` (синглтон): вкладка «Сеть» и список рядом.
- Команда `collab-network`.

Критерии: сеть выключена после установки; включение показывает соседей за 6 с;
выключение закрывает порты (проверка `netstat`); повторное включение не плодит
транспорты.

### Этап 1. Сервисы, каталог, маршрутизация

- `ServiceDescriptor`, `ServiceCatalog`, каталог-сообщения, кэш;
- база `collab` + миграции + `CollabStorage`;
- `CollabHostService`: CRUD, жизненный цикл, реплики без документа;
- `serviceId` в конверте; `collab-services` и `collab-service` (параметры);
- создание сервиса из документа и по команде.

Критерии: два сервиса на одном порту видны в каталоге; второй экземпляр
подключается к сервису и получает документ; выключение сервиса убирает его из
каталога и отключает клиентов с понятной причиной; перезапуск приложения
восстанавливает включённые сервисы.

### Этап 2. Права

- `IAccessRules` в `collab-whiteboard`; `AccessPolicy` с наследованием;
- `CollabAccessService`, проверка каждой операции, `access-effective`,
  аудит;
- вкладка «Доступ» и редактор матрицы, права на карточку;
- команда `collab-access`.

Критерии: гость видит только заголовки; выдача `content.read` применяется без
перезапуска; запрет на карточку перекрывает общее разрешение; неизвестный ключ
отвергается; владельца нельзя ограничить; полный ACL не уходит гостю.

### Этап 3. Совместная правка доски

- блокировки-аренды, presence: курсоры, выделение, подписи имён, интерполяция,
  коалесинг, фильтр по области видимости;
- локальные псевдонимы (раздел 9.5): хранение, порядок отображения, UI;
- синхронизация элементов доски (закрывает текущее ограничение `docs/board`);
- undo только своих операций;
- администраторы доски, отбор блокировки.

Критерии: двое двигают карточки; вторая сторона видит блокировку и не может
двигать; отключение отпускает аренду за ≤ 10 с; перезапуск ведущего не теряет
изменения; undo не отменяет чужое; курсоры с именами видны всем участникам;
переименование у себя не меняет имя у других и не уходит в сеть.

### Этап 4. Отказоустойчивость

- `AuthorityState`/`AuthorityElection` (фейковые часы в тестах);
- heartbeat, claim/ack, кворум, fencing;
- `hot`/`cold` резерв, `standby-offer`/`standby-apply`, снапшоты;
- передача и возврат полномочий, уведомления, баннеры;
- документы «Сервис»: заместители и журнал.

Критерии: убитый ведущий — новый за ≤ 10 с; клиенты видят нового ведущего и
продолжают править; два разделённых сегмента не создают двух ведущих с одной
эпохой; возврат владельца — только по подтверждению; принудительная передача
на ходу не теряет операции.

### Этап 5. Доводка и опции

- метрики, раздел диагностики, лимиты политики и каталога;
- суперпиры-ретрансляторы (`fanout = relay-tree`), порог по числу пиров;
- `CollabRoom` как ведущий/хаб для больших комнат и интернета;
- `dedicated`-порт, полная сетка для малых комнат, приглашения, блокировки
  пользователей;
- AOI для операций доски, страницы истории чата и загрузка вложений по
  требованию;
- два процесса в LAN-тесте, совместимость с DNS-SD при необходимости;
- перенос правил и сервисов между профилями.

## 15. Тесты и метрики

### Фактические тестовые файлы

Набор `collab` (`scripts/run-tests.ps1 -Suite collab`) запускает три
исполняемых файла (`scripts/_common.ps1`): `TestCollab`, `TestCollabNetwork`,
`TestCollabWhiteboard`. Отдельных файлов `test_access_policy.cpp`,
`test_authority.cpp`, `test_locks.cpp` и т.п. **не существует** — тесты
собраны в двух больших файлах `tests/collab/` и тестах доски:

- `tests/collab/test_collab.cpp` (`TestCollab`) — текст CRDT, LWW доски,
  сессия поверх loopback, JSON дескриптора и валидация, `ServiceCatalog`,
  матрица `AccessPolicy`, проверка объявлений ключей, `AccessMessages`.
- `tests/collab/test_collab_network.cpp` (`TestCollabNetwork`) — старт сети
  выключенным и игнор сохранённого `enabled`, поиск/подключение на loopback,
  гостевая комната (`ServerGuestApproval`, `Tofu_GuestRoomApprove`), CRUD и
  персистентность сервисов, каталог, репликация и CRDT доски (`BoardCrdt_*`,
  `BoardReplica_*`, `Board_ServiceSync`), `AccessRules` и права админов/карточек
  на уровне API (`BoardRights_AdministratorsAndCards`), presence-модель и
  имена, блокировки (`Locks_*`), авторитет (`Authority_HeartbeatFailureFencing`,
  `Authority_ElectionQuorumAndRetries`,
  `Authority_HostStatusAndSuccessors`, `Authority_MessagesRoundTrip`,
  `AuthorityHost_HeartbeatAndChanged`, `AuthorityHost_StandbyPromotion`),
  `MaxParticipants`, приглашения (`Invite_TokenSignAndVerify`,
  `Invite_RedeemOnce`, `Invite_NetworkRedeem`), роли, чат и `ChatJournal`
  (edit/delete, конфликты, подписи), E2E и групповой `roomKey`, хранилище и
  plaintext-миграция, тема чата, медиа и стикеры (квоты, ZIP, миграция медиа,
  DnD/paste, групповая отправка, скачивание по сети с хэшем и чанками),
  `testPresence_GnsUnreliableChannelDelivery`. Обрати внимание:
  С шагов 16–24 сюда добавлены `testNetwork_Discovery*`, `testDocuments_SharedTitle*`,
  `testInvite_*`, `testNat_*`, `testGns_P2PCustomSignalingOverStreamRelay`,
  `testBoardRights_*`, `testAuthority_ThreeNodeAutoFailoverAndRejoin` и другие сетевые
  тесты авторитета, `testFanout_*` (модель, AAD1/RCF1 и сетевое дерево на Loopback),
  `testRoomCore_*`, `testRoomStore_*`, `testRoomServer_*` (в т.ч. дочерний процесс
  `CollabRoom.exe` на GNS с перезапуском из SQLCipher), `testServiceJoinCommandByAddressAndPeerHex`,
  `testDiagnostics_CollabSummaryJsonAndMetrics` и `testPresence_Load16NodesLiveLoopback`.
- `tests/collab_whiteboard/test_collab_whiteboard.cpp` (`TestCollabWhiteboard`)
  — файловое/буферное хранилище доски, lifecycle и `modified`, заголовок и
  view в состоянии, редактор свойств, внешний редактор сообщения чата через
  буфер и Markdown.
- Смежные наборы: `net` (`TestNet` — маяк `RCD1` и фильтры, GNS localhost,
  TCP-релей, P2P-listen идентичности), `engine` (`TestEngine` — границы и
  хранилище системных параметров), `ui` (`TestUiZones` — инвариант
  `documentContentDoesNotStretchWindow`).

Актуальный прогон приёмки шагов 16–24 (2026-12-30) выполнен штатными скриптами
(`powershell -NoProfile -ExecutionPolicy Bypass -File ./scripts/run-tests.ps1 -Suite <имя>`,
которые сами задают `QT_PLUGIN_PATH`). Целевые наборы на 2026-12-30 — **100% passed**
(`0 failed`): `collab` (3/3 exe: `TestCollab` — 13 уникальных тестовых функций,
`TestCollabNetwork` — 86, `TestCollabWhiteboard` — 8), `net` (1/1: `TestNet` — 27),
`ui` (7/7 exe, включая `TestUiZones` — 37 функций с `documentContentDoesNotStretchWindow`),
`engine` (1/1: `TestEngine` — 112 функций, 132 кейса с учётом data-строк),
`board` (1/1: `TestBoard` — 59), `diag` (2/2: `TestDiag` — 34 и `TestDiagnostics` —
11 функций с новым тестом bundle-contributors), `replica` (1/1: `TestReplica` — 7) и
`identity` (1/1). Числа функций получены из `-functions` без `initTestCase`/
`cleanupTestCase` (уникальные имена слотов; QtTest `Totals` учитывает data-строки
отдельными кейсами). Смежный полный прогон всех наборов репозитория (37
исполняемых файлов) выполнялся при закрытии шага 24 — результат записан в
мастер-таблице (строка 24) и статусном блоке раздела 29.

### Покрытие тестами по шагам (выполнено)

Все пункты списка ниже реализованы в существующих исполняемых файлах тестов
(`test_collab.cpp`, `test_collab_network.cpp`, `test_collab_whiteboard.cpp`,
`src/Content/DiagnosticsModule/tests/test_diagnostics.cpp`):

- шаг 16: дефолт `collab.discovery=false` в глобальном контексте; включение
  `collab.enabled` и `collab.server` не поднимает `LanDiscovery` и не шлёт
  мультикаст; живое переключение `false→true→false` без рестарта транспорта
  (регрессия на `config.lanDiscovery` в `GnsPeerTransport`); сохранение в
  `options.yaml` и перезагрузка через `SystemOptionsStore`;
- шаг 17: через `MainWindow` + `documents action=create` / вход владельца из
  лобби и гостя из чужого лобби `document->title()` (текст вкладки) и шапка чата
  равны `ServiceDescriptor::name`, для доски `title` и `location` не
  перетираются путём файла; переименование сервиса и `catalog-changed`
  обновляют открытую вкладку; прогон `TestUiZones::documentContentDoesNotStretchWindow`;
- шаг 18: миграция `collab_invites` с прежней схемы (старые строки получают
  `token=''`), приоритет статусов на фиксированном `nowMs` (отозвано важнее
  истёкшего и исчерпанного; исчерпано важнее активного), `invitesChanged` на
  create/revoke/consume, чтение всех приглашений при пустом фильтре сервиса,
  таблица/колонки виджета, выбор правильного пира `address` в `acceptInvite`
  при нескольких соединениях и отсутствие вложенного `QEventLoop`;
- шаг 19: парсеры/построители SSDP+SOAP (UPnP IGD) и пакетов NAT-PMP/PCP,
  выбор шлюза, ответ с занятым портом/renew/удалением маппинга при выключении,
  распознавание двойного NAT/CGNAT по сравнению внешних адресов; custom
  signaling ICE двух пиров через промежуточный loopback-пир (без Steam/SDR);
- шаг 21: сетевые выборы на 3–4 узлах `LoopbackNetwork` (кворум, двойное
  голосование одного пира запрещено, подпись claim/ack проверяется, нет
  кворума → только чтение, tie-break), hot→почти мгновенный и cold→подъём
  со снапшотом, fencing старого ведущего после split-brain, двухфазный
  transfer/handback, переподключение гостей к новому ведущему за ≤ 10 с,
  переменная `collab.authority.<serviceId>` и баннер в документе;
- шаг 22: `FanoutRouter` (назначение ретрансляторов, отсутствие полномочий у
  суперпира, дедупликация по `(origin, seq)`, перепривязка детей при потере
  ретранслятора) и многопировый прогон на loopback; шаг 23: headless
  `CollabRoom` с двумя клиентами, ACL и восстановление после перезапуска;
- шаг 24: нагрузочный presence на 50+ пиров с AOI и latest-wins (loopback/
  виртуальное время для детерминизма + выборочный реальный GNS-прогон),
  наличие Collab-секции в собранном `DiagnosticsService::buildBundle` без
  токенов/тела документов/полного ACL.

UI-проверки: документы и их контексты, редактор прав, баннеры авторитета,
`collab-invites` и обновление вкладок должны работать без растягивания окна.

### Метрики (`Libs/Diag`) — фактический статус на 2026-12-30

Все метрики ниже пишутся через `MetricsService::active()` (если активный реестр
не создан, вызов безопасно ничего не делает; в профиле GUI метрики запускаются
приложением и доступны для OTLP-экспорта — см. [метрики](../metrics/README.md)).
Секция `metrics` в `diagnosticSummary()` и `collab-diagnostics format=json`
возвращает точки с префиксом `redcomplex.collab.*` из `MetricsService::snapshot()`.

| Метрика `redcomplex.collab.*` | Тип | Статус и смысл |
|---|---|---|
| `services`, `peers`, `locks.held`, `policy.revision` | gauge | ✅ число локальных сервисов, сетевых сессий пиров узла, активных аренд, максимум ревизии политики |
| `denied`, `presence.messages`, `presence.dropped` | counter | ✅ отказы прав/эпохи/подписи/топологии и принятые/отброшенные кадры presence |
| `failover.count` | counter | ✅ число локальных подъёмов нового ведущего (`promoteLocalToLeader`) |
| `failover.duration_ms` | gauge | ✅ длительность последнего failover (мс, по монотонному `QElapsedTimer` `authorityNowMs`): старт — первая фиксация отказа ведущего (`fastElection`/`suspicion`/`failure`), конец — коммит нового лидера или завершение перепривязки клиента (`maybeFinishRebind`); фоновым `refreshMetricGauges` не сбрасывается |
| `failover.duration_sum` | counter | ✅ накопленная сумма длительностей failover в мс (средняя = `duration_sum` / `failover.count` либо сумма завершённых измерений — `duration_ms` хранит последнюю) |
| `fanout.relays` | gauge | ✅ реальное число активных ретрансляторов в дереве на ведущем (0 в `star`; не константа) |
| `fanout.copies` | counter | ✅ суммарно отправленных/пересланных узлом копий fanout-кадров (up/down через ветви) |
| `nat.mapped` | gauge | ✅ активен ли маппинг порта шлюза UPnP/NAT-PMP (1/0) |
| `nat.mappings` | counter | ✅ успешные переходы маппинга в `mapped` (`mappingChanged`) |
| `nat.failures` | counter | ✅ ошибки маппинга (уникальное сообщение ошибки `NatMappingInfo::error`, дедуп повторных сигналов той же ошибки) |
| `nat.cgnat` | gauge | ✅ признак двойного NAT/CGNAT (`cgnatOrDoubleNat`, 1/0) |
| `net.relayed` | gauge | ✅ число подключённых GNS-сессий с флагом `k_nSteamNetworkConnectionInfoFlags_Relayed` (`GnsPeerTransport::relayedConnectionCount()`; на Loopback — 0) |

## 16. Где предлагаю иначе

1. **Права наследуются по ключам, а не набором целиком.** Иначе одно
   исключение требует копии всей матрицы и ломает изменения `all`.
2. **Явный `deny` и приоритет частного правила.** Без этого нельзя запретить
   одну карточку, не запретив все.
3. **Права объявляет класс документа, узел их проверяет.** Свободные
   `key=value` от клиента — способ обойти проверку и невозможность построить
   UI; объявление даёт типы, подписи и валидацию.
4. **Порт — у узла, а не у сервиса, по умолчанию.** Мультиплексирование по
   `serviceId`: один сокет, один маяк, одно правило брандмауэра, мгновенный
   «переезд» сервиса. Отдельный порт (`dedicated`) — опция, не основа.
5. **Блокировка по намерению редактировать, а не по выделению.** Иначе
   доска залипает: клик — уже блокировка. Опция «по выделению» остаётся.
6. **Заместители — упорядоченный список с эпохой и кворумом**, а не «любой
   администратор, который первым заметил». Иначе два ведущих и расхождение.
7. **Автоматического возврата власти владельцу нет** — только `handback` по
   подтверждению; иначе переподключение вызывает «мигание».
8. **Горячий резерв по умолчанию.** Холодный допустим, но переключение дольше
   и требует снапшота, иначе документ деградирует до чтения.
9. **Эффективные права считает узел и отдаёт только адресату.** Полный ACL не
   рассылается — это и приватность, и размер.
10. **`all` — правило, а не пользователь.** Владельцу оно не может запретить
    ничего; список администраторов ведётся отдельно.
11. **Presence — отдельный эфирный поток, а не операция документа.** Надёжная
    доставка курсоров даёт очереди, лаги и лишний трафик; latest-wins и
    ненадёжный канал — норма для онлайн-досок.
12. **Курсоры — по области видимости и по подписке, а не всем подряд.** Это
    главный рычаг стоимости; топология лишь размазывает ту же нагрузку.
13. **В presence и операциях нет имени** — личность из сессии; локальное
    переименование только у себя и не влияет на права.
14. **Большая комната в чистом P2P не масштабируется**: звезда упирается в
    отдачу ведущего, поэтому дальше — суперпиры или сервер владельца.

## 17. Риски

1. **Синхронизация доски сделана, но не полностью защищена и не дополнена
   presence UI.** Операции CRDT доски, `board-state` и резервная репликация
   работают; открытый риск — обход покарточных прав через общий `canPeerEdit`
   и отсутствие применения прав в UI (шаг 20). Без закрытия этих проверок
   hot-резерв доски наследует те же дыры в правах.
2. **Один пользователь на двух машинах/процессах** — один `peerId`: текущее
   обнаружение отбрасывает «свой» `peerId`, и два экземпляра не видят друг друга
   маяком (прямое подключение по `host:port` и glare-правило отчасти сглаживают
   это, но роль `peerId` в рукопожатии/сессии единая). Для полноценного различия
   устройств нужен `instanceId` в `TransportConfig`/`Hello` и ключ сессии
   `(peerId, instanceId)`. Для тестов резерва на одной машине сейчас удобнее
   два разных тестовых профиля с разными ключами.
3. **Мультикаст не везде**: VPN, гостевые сети, IGMP snooping, брандмауэр —
   обязателен ручной адрес и список известных узлов.
4. **Размер политики**: JSON на 256 правил и `item`-исключения могут вырасти;
   нужен лимит и сжатие снапшота.
5. **Раскол сети**: две эпохи, затем слияние; CRDT сходится, но блокировки и
   не-CRDT документы требуют fencing и явного правила «проигравший — чтение».
6. **Рефакторинг `CollabService`** затрагивает существующие документы и
   команду `collab`; нужна совместимость и тесты на оба пути.
7. ~~**База `collab` не шифруется**~~ — **закрыто**: `collab.yaml` имеет
   `encrypted: true`, используется SQLCipher, а профиль `default` к сети и
   зашифрованной базе не допускается. (Медиа-кеш `collab_media` сознательно
   открыт и не должен содержать приватных токенов.)
8. **Порт по умолчанию занят** другим приложением; нужен понятный `Error` и
   автоподбор.
9. **Windows Firewall** спрашивает при первом включении; без правила соседи
   не увидят узел — подсказка в UI.
10. **Часы и аренды**: TTL считается по монотонному времени получателя, а не
    по стенным часам; иначе расхождения между машинами.
11. **Presence съедает канал первым.** 50 участников с курсорами — ~12 Мбит/с
    отдачи ведущего; без AOI, коалесинга и интерполяции Wi-Fi ведущего не
    выдержит.
12. **Ретранслятор видит трафик своих детей** (он полноценный участник с
    правами). Назначать только доверенных; не путать с ведущим и заместителем.
13. **История чата и вложения** растут; без страниц, лимитов и загрузки по
    требованию комната утонет в трафике и памяти.
14. **Локальные имена** в зашифрованной `collab.db` доступны только профилю
    владельца, не экспортируются вместе с сервисами и не должны использоваться
    как идентичность в правилах.
15. **Интернет-P2P и релей в документации переоценены.** В standalone GNS нет
    Valve SDR, `ConnectP2P` без Steam требует custom signaling, а
    `P2P_STUN_ServerList` пуст. Кроме того, `relay-tree` предполагает прямую
    достижимость клиентов до суперпиров: если суперпир или дети за NAT, сначала
    нужна достижимость (шаг 19), иначе дерево поверх звезды не сработает для
    удалённых веток. Готовность NAT/релея проверяется до включения `relay-tree`
    для таких веток.
16. **Открытие порта через UPnP расширяет периметр доверия до интернета.**
    Маппинг обязан отзываться при выключении сети и иметь TTL с продлением;
    наружу публикуется только уже авторизованный GNS-узел с обязательным E2E,
    проверкой ролей/`maxParticipants` и лимитом `collab.maxPeers`. Адрес
    внешнего маппинга не вставляется в маяк и не уходит пирам без явного
    включения интернет-доступа пользователем.
17. **Симметричный NAT и CGNAT не пробиваются гарантированно.** Как и у
    торрент-клиентов, для части пар NAT остаётся только IPv6, прямой публичный
    адрес или релей. UI обязан честно показывать фактический путь соединения
    (`local`/`mapped`/`ice-direct`/`relay`), а не сообщать «подключено P2P» при
    трафике через релей.

## 18. Открытые вопросы

> **Актуализация 2026-12-30.** Многие вопросы ниже закрыты шагами 16–24: автообнаружение независимо (`collab.discovery=false`), имена вкладок/шапки по сервису, документ `collab-invites`, код доступа из-за NAT (`collab.natMode`, STUN из `collab.stunServers`, ручной `collab.externalAddress`, ICE custom signaling), покарточные права/проекция контента, read-only камера и оверлей presence, выборы с кворумом и hot/cold/transfer/handback, `relay-tree` (порог `fanoutThreshold` = 16 по умолчанию, ширина `fanoutWidth` = 8, суперпиры только из узлов с `collab.fanoutRelayAllowed=true` и достижимым endpoint — автоматический выбор среди согласившихся по RTT), сервер `CollabRoom` как постоянный авторитет. Ниже они оставлены как исторический список проектных вопросов; реально открытыми остаются только пункты 18.1/23.3 ниже и явные ограничения в разделах 28–29 (включая AOI на релеях `relay-tree` v1, страницы истории чата, PCP/TURN профиль и полевые стенды).

### 18.1 Закрытые вопросы и принятые решения

Реализованные решения:

- **Шифрование `collab.db`** — SQLCipher, `encrypted: true`; профиль `default`
  не имеет доступа к сети и зашифрованным базам.
- **Роли** — owner/admin/moderator/member/guest; `all` — только owner/admin,
  moderator без `all`. Правила и аудит реализованы.
- **Кто правит `all`** — владелец и администраторы; moderator не получает `all`.
- **Токен приглашения и сетевой redeem** — подписанный токен с TTL, `maxUses` и
  `jti`; передаётся текстом/base64url с копированием; сетевой `invite-redeem` →
  `invite-accepted`/`invite-denied` реализован (UI таблицы и хранение самого
  токена вынесены в шаг 18).
- **TOFU и гостевая комната** — TOFU-режимы, серверная гостевая комната,
  `approve`/`deny`, допуск в лобби и hosted-комнаты.
- **Лимит комнаты** — `service.maxParticipants`; `collab.maxPeers` остаётся
  лимитом узла.
- **Групповой E2E** — `roomKey`, XSalsa20-Poly1305, `epoch`, ротация при смене
  состава; старые сообщения отклоняются.
- **Чат и вложения** — история по `collab_chat`/`storageRef`, редактирование и
  удаление своих сообщений, файловые/медиа-вложения и стикеры (`collab_media`
  по sha256, квоты и LRU) уже реализованы. Не реализованы живые голос/видео/
  экран (`Libs/Media`) и пагинация старой истории с клиента.
- **Отображение имён участников** — псевдонимы только локально, в сеть уходят
  `userHash`/`peerId` (не путать с именем сервиса — оно общее для комнаты).
- **Видимость комнаты** — `visibleInLobby`, управляют владелец/администраторы;
  скрытие не отключает уже подключённых.

Решения, принятые 2026-12-28 (реализация — шаги 16–19, код пока старый):

- **Автообнаружение независимо от сервера.** В `collab-network` добавляется
  отдельный переключатель, привязанный к зарегистрированной глобальной
  переменной контекста `collab.discovery` (`SystemOptionsRegistry`, Boolean,
  значение по умолчанию `false`, автосохранение в `options.yaml`). Включение
  сети или наличие сервисов не включает автообнаружение. Шаг 16.
- **Имя расшаренной вкладки и заголовка.** Вкладка `collab-chat` и сервисная
  вкладка `collab-whiteboard` называются по `ServiceDescriptor::name` (имени
  расшаренного сервиса на сервере) — и у владельца (вход через лобби или
  карточку сервиса), и у гостя; шапка чата показывает то же имя, а не только
  локальный каталог. Шаг 17.
- **Документ `collab-invites`.** Новый документ с таблицей выданных узлом
  приглашений и их статусами (`active`/`exhausted`/`expired`/`revoked` по
  детерминированному приоритету) плюс сведения о принятиях, выпуском, копированием
  и отзывом. Шаг 18.
- **Выход сервера из-за NAT без обязательного своего сервиса.** Приоритет:
  (1) маппинг порта на роутере (UPnP IGD, fallback NAT-PMP/PCP) и прямой IPv6;
  (2) нативный ICE GNS с явным списком STUN и **собственным custom signaling**
  через уже соединённых пиров / существующий канал / ручной код встречи;
  (3) последний fallback — релей через взаимного пира или собственный
  `Rendezvous`/`RelayServer`. На Steam SDR в standalone-сборке не рассчитываем.
  Политика STUN-списка по умолчанию и режим релея уточняются в 18.2. Шаг 19.

### 18.2 Открытые вопросы

- **Политика STUN/relay по умолчанию (шаг 19).** Оставить ли список публичных
  STUN пустым до явного включения интернет-режима (тогда reflexive-адрес
  берётся из UPnP/peer-observed, а ICE использует host-кандидаты и внешние
  наблюдения) или задать дефолтный список публичных STUN с возможностью
  очистить его в `options.yaml`. Разрешать ли ретрансляцию сигналов/трафика
  через друзей-участников по умолчанию и как явно показывать в UI, что
  соединение идёт через релей.
- **Публикация mapped endpoint.** Публиковать ли открытый через UPnP внешний
  адрес автоматически в каталоге соседям или только в выданном пользователем
  приглашении/строке подключения. Рекомендация — только явно по действию
  пользователя («Скопировать внешний адрес / приглашение»), чтобы включение
  локального маппинга само по себе не светило публичный IP всем пирам.
- **Кворум в комнате из двух узлов (шаг 21 — решение принято и реализовано).**
  Используется строгий кворум `N/2 + 1` **без witness**: пара «ведущий + один
  заместитель» после потери ведущего автоматически не перезапускает власть
  (одному оставшемуся голосу не набрать 2 голоса из 2 — защита от split-brain).
  Для 2-узлового случая предусмотрен явный ручной `promote` (команда
  `collab-authority action=promote`, `promoteStandby` разрешён когда сессия
  ведущего недоступна/статус `NoLeader`/`Degraded` или `force=true`). Для полного
  автоматического failover требуется ≥ 3 голосующих узла в `members` (клиенты
  комнаты тоже входят в `members` и голосуют, хотя кандидатами могут быть только
  назначенные заместители с принятой репликой). Ограничение 2-узловой конфигурации
  явно упомянуто в баннере `no-quorum` и в справке `collab-authority`.
- Передача владения сервисом (не полномочий): нужна ли и по какому правилу.
- Точный порог автоперехода `star → relay-tree` и критерии выбора суперпиров
  (RTT, отдача канала, ручное закрепление; авто-выбор только среди участников,
  достижимых для клиентов с учётом шага 19).
- Политика `CollabRoom` (решено и реализовано в шаге 23, раздел 28): сервер —
  постоянный авторитет-ведущий комнат (не слепой TCP-хаб). `roomKey` сервера
  генерируется `CollabE2ESession` (сервер — `groupAuthority`) и раздаётся пирам
  парным E2E после проверки `collab.e2e.v1` с ротацией при смене состава.
  Политика MVP: комнаты задаются `--config`/`--import-room` и хранятся в SQLCipher
  `room.db`, вход — по `policy` и `roles` (или `trustMode=open` с `board.view`);
  проверка GUI-инвайтов по токенам на headless-сервере оставлена в 23.3.
- Нужен ли `dedicated`-порт на практике, `instanceId` в маяке/Hello для двух
  экземпляров одного пользователя и IPv6-маяк (сейчас `LanDiscovery` только IPv4).
- UX скрытия контента карточки при `board.card.content.read=deny` (что видит
  пользователь вместо текста и как обновляется доступная область без утечки
  в локальные кэши/автосохранение).
- Упрощать ли курсоры и выделения при уменьшении доски (LOD) и с какого масштаба.
- Нужен ли gossip-чат без ведущего и как в нём модерировать/удалять сообщения.
- Страницы старой истории чата по запросу с клиента (хранение и экспорт уже
  локальные, нужен протокол подгрузки страниц) и звонки `Libs/Media`.
- Точная семантика серверного approve: сейчас `approve` допускает гостя в лобби
  и hosted-комнаты — нужна ли отдельная политика «лобби ≠ все комнаты», если
  роль выдана приглашением.
- Хранение токенов в `collab_invites` и очистка старых записей: нужен ли срок
  удаления записей с пустым `token` и ручная очистка истории.
- Deep link `redcomplex://join/...` против текущего токена + `host:port`:
  нужен ли формат ссылки с подписанным/проверяемым адресом сервера (сейчас
  ADR описывает его, но обработчика схемы в коде нет).
- Срок хранения и экспорт серверного аудита; несколько устройств на аккаунт
  и ротация/отзыв ключей устройства.

## 19. Что обновить в документации

> **Статус на 2026-12-30: все пункты этого списка выполнены в шаге 24** (ниже сохранён исходный чек-лист). См. статусный блок раздела 29 и актуальные файлы: `docs/networking/README.md` (якорь «Дополнение к ADR от 2026-12-16» сохранён), `src/Content/CollabModule/README.md`, `docs/board/README.md`, `docs/database-types/README.md`, `docs/README.md`, `docs/documents/README.md` и `docs/metrics/README.md`. Корневой `AGENTS.md` не менялся (проверка размера `check-agents-size.ps1` прошла).

В этой ревизии (2026-12-28) обновлён **этот файл**. Остальные документы нужно
синхронизировать по ходу выполнения шагов 16–24, а часть из них уже содержит
устаревшие формулировки:

- **Сразу при ближайшем кодовом шаге (не ждать конца проекта):**
  [ADR сетевого слоя](../networking/README.md) — исправить описание интернета
  (раздел «Интернет: P2P, ICE и релей» и этапы 3/5): в standalone GNS нет Valve
  SDR, `ConnectP2P` без Steam нуждается в custom signaling, `P2P_STUN_ServerList`
  по умолчанию пуст, а в `CollabNetworkService` `enableP2P` сейчас `false`.
  Там же убрать устаревшее «картинки/видео — следующий шаг» (вложения уже
  работают, звонки `Libs/Media` — отдельно).
- **`src/Content/CollabModule/README.md` — исправить расхождения с кодом:**
  - утверждение «Полный JSON доски остаётся только локальным состоянием и
    снапшотом, а не сетевым сообщением» неверно: `board-state` передаётся по
    сети (`BoardMessages` / `setBoardState`);
  - раздел про presence-оверлей подаёт `CollabPresenceOverlay` как работающий
    на доске, хотя класс не инстанцируется и `sendPresence` из UI не вызывается;
  - раздел приглашений не упоминает `accept` и проблему сети по умолчанию;
  - после шага 16 обновить описание `collab-network` (чекбокс автообнаружения,
    `collab.discovery = false` вместо «Принудительного обнаружения»), после
    шага 18 добавить `collab-invites`, после шагов 20–24 — права/presence в
    доске, реальные выборы/резерв, `relay-tree` и `CollabRoom`.
- [Board](../board/README.md) — фактическая сетевая модель (`BoardCrdtState`
  операции + `board-state`), статус блокировок, что осталось по покарточным
  правам и оверлею до шага 20 (и обновить после шага 20).
- [Типы БД](../database-types/README.md) — новая миграция `collab` для
  `token` и `collab_invite_uses` (шаг 18), миграция тегов `documents` для
  `collab-invites`; отметить неиспользуемую таблицу `collab_network` и
  нешифруемый кеш `collab_media` (если ещё не описано).
- [Индекс документации](../README.md) и [документы](../documents/README.md) —
  обновить строку «Серверы и сервисы» (сейчас описывает только старый план) и
  добавить `collab-invites` в перечень документов Collab после шага 18.
- Тема `src/Configurations/assets/themes/dark/documents.yaml` — 4 новые записи
  (класс и xtype × `tabs.colors` и `tabs.glyphs`) для `collab-invites` на шаге 18,
  стили виджета в `src/Configurations/assets/themes/dark/stylesheets/collab.css`
  (и fallback-механизм стилей темы, если используется).
- При правке корневого `AGENTS.md` (обычно не требуется) — прогон
  `scripts/check-agents-size.ps1` (лимит 32 768 байт UTF-8).

## 20. Пошаговый план реализации

Строки 1–14 — исторический план, в колонке результата указано фактическое
состояние на 2026-12-28. Активный фронт работ — строки 16–24 (строка 15 старого
плана распределена между ними). Порядок шагов 16–24 выбран по стоимости и
зависимостям: сначала три изолированные задачи пользовательского контура (16–18)
и NAT-доступность (19), затем безопасность/корректность доски (20), отказоустойчивость
(21), дерево ретрансляции (22), headless-комната (23) и общая приёмка метрик,
архива и нагрузки (24). Шаги 16, 17 и 18 друг от друга не зависят; шаг 20
желательно завершить до нагрузочного теста и `relay-tree` (шаги 22, 24), чтобы
не нагружать сеть неиспользуемым/неправильно отфильтрованным трафиком.

| № | Шаг | Что делается | Фактический результат / критерий готовности |
|---|---|---|---|
| 1 | Границы системных параметров | `SystemOption::minimum/maximum`, зажим, `collab.*` | ✅ `SystemOption` границы есть, `CommandController` зажимает Integer и автосохраняет в `options.yaml` |
| 2 | Модели каталога | `ServiceDescriptor`, `ServiceCatalog`, `catalog-*` | ✅ `ServiceDescriptor`/`ServiceCatalog` и JSON/ревизии в `TestCollab`; поле `document` одно на сервис |
| 3 | Политика доступа | `IAccessRules`, `AccessPolicy`, `EffectiveRights`, права доски | ✅ инфраструктура и матрица наследования (`TestCollab`) |
| 4 | Сетевой режим и транспорт | `CollabNetworkService`, общий транспорт, `collab-network` | ✅ сеть выключена при старте, порты закрываются при выключении, `TestCollabNetwork` есть; `collab.discovery` по умолчанию `false` и не включается сервером/маяком `collab.server` (исправлено шагом 16, раздел 21); `CollabE2ESession` в `Libs/Collab` |
| 5 | Сервисы и база | тип `collab` (SQLCipher), `CollabStorage`, `CollabHostService`, `join`/`leave`, «Сервисы»/«Сервис» | ✅ реплики живут в службе без окна, каталог и вход в сервис работают (`TestCollabNetwork`) |
| 6 | Права в документах | проверка на узле, `access-*`, матрица прав, права карточек | ✅ 2026-12-29 (шаг 20): конкретные ключи и `item:` на всех серверных путях (CRDT `replica-op`, legacy `board-upsert`/`board-remove`, дифф `board-state`), `board.card.delete`, серверная проекция контента/заголовка и персональных операций по правам чтения, обновление снимков при `access-updated`, `readOnly` `BoardView` с панорамой/зумом и запретом мутаций/локов |
| 7 | Presence и имена | курсоры/выделение/`view`, AOI, оверлей, псевдонимы | ✅ 2026-12-29 (шаг 20): `CollabPresenceOverlay` создаётся на сервисной доске поверх `BoardView` с `toScreen` transform и `showObservers`, доска шлёт курсор/выделение/`view` по `collab.presence.cursorHz` с heartbeat и порогом движения, `peerId` канонический 32 hex, подделка `peer` от прямого не-хоста игнорируется; кадр остаётся JSON (бинарный формат не делался) |
| 8 | Блокировки и доска | `LockRegistry`, синхронизация доски, администраторы | ✅ 2026-12-29 (шаги 8/20): аренды/TTL/steal, `remoteLocked`, `BoardCrdtState` операции + `board-state`, `board.admin`, блокировки выделения по конкретным ключам намерения `board.card.*` и только при наличии прав, покарточные ключи в CRDT/UI |
| 9 | Авторитет и резерв | heartbeat, выборы с эпохой и кворумом, hot/cold standby, передача/возврат, уведомления | ✅ 2026-12-29 (шаг 21, раздел 26): подписанные сессионным ключом `authority-*` сообщения, `AuthorityVoter` с журналом в `collab_authority_votes` (1 эпоха — 1 голос, кворум `floor(n/2)+1`), `AuthorityElection` в `CollabHostService` с ретраями и приоритетом hot перед cold, fencing мутаций по эпохе и `isLocalActiveLeader`/`draining`, hot/cold standby с `standby-offer` и `collab.autoStandby` + снапшоты в `collab_standby_snapshots`, двухфазный transfer и handback (`collab.handbackPolicy`), автоматический rebind клиентов к новому ведущему, `collab.authority.<id>` в глобальном контексте, `CollabAuthorityBanner` и секция «Резерв и ведущий» в «Сервисе» |
| 10 | Доводка | суперпиры/`relay-tree`, `CollabRoom`, метрики, диагностика, доки | ✅ 2026-12-30 (MVP по спецификации): `relay-tree` presence (`FanoutRouter`, согласие `collab.fanoutRelayAllowed`), `CollabRoom.exe` headless-сервер с SQLCipher, общим `CollabE2ESession` и `RoomBoardRules`, `collab-diagnostics format=table\|json`, полный набор живых метрик `redcomplex.collab.*` (включая `failover.duration_ms` и реальные fanout/NAT/relayed), секция `extra.collab` в bundle `DiagnosticsService` через contributors и `ServicesFactory`, модельная нагрузка 60/120 и живой поток 16 клиентов (шаги 22–24, разделы 27–29). Ограничения MVP и невыполненные ручные стенды честно перечислены в 18.2, 28 и 29 |
| 11 | Security baseline | E2E 1а/1б, `roomKey`, SQLCipher, роли/аудит, инвайты, TOFU, лимит комнаты | ✅ реализовано (`TestCollabNetwork`), профиль `default` изолирован; доработки инвайт-UI/хранения токена — шаг 18 |
| 12 | UI-документы Collab | сервисы, сервис, гостевая, аудит, чат, лобби, теги/тема | ✅ реализовано (плюс стикер-паки и DevTools); имена вкладок чата/доски — отдельный шаг 17 |
| 13 | Лобби и видимость | комнаты, вход, `visibleInLobby`, «выгнать всех» | ✅ `CollabLobbyDocument`, миграция `visible_in_lobby`, серверный eject (при approve гостя уточнить политику «лобби ≠ все комнаты» — 18.2) |
| 14 | Диагностика подключений | журнал GNS, loopback/IPv6, glare | ✅ журнал в «Рядом», `collab.server` для glare, детерминированный выбор сессии (`TestCollabNetwork`) |
| 15 | Старое «следующая доводка» | ранее объединяло всё несделанное | Заменена конкретными шагами 16–24 ниже (медиа-вложения из неё уже сделаны) |
| 16 | **Независимое автообнаружение** | `collab.discovery` в глобальном контексте, дефолт `false`, чекбокс в `collab-network`, отвязка от `collab.server`, живой toggle | ✅ 2026-12-29 (раздел 21): `kCollabDiscoveryDefault = false`, `isDiscoveryEnabled`/`setDiscoveryEnabled`, `GnsPeerTransport` обновляет `config.lanDiscovery` (живой off→on), чекбокс `CollabNetworkDiscoveryCheck` и `network.discovery`, `collab-network action=discovery, value=true\|false`, удалён `forceDiscovery`; тесты `testNetwork_Discovery*` и `testGns_LanDiscoveryLiveToggle` |
| 17 | **Имя вкладки и заголовка по ресурсу** | резолвер локального+удалённого дескриптора, `title`/`location` и шапка чата = `ServiceDescriptor::name` | ✅ 2026-12-29 (раздел 22): `CollabHostService::sharedServiceDescriptor`, `normalizePeerId`, `CollabChatDocument`/`CollabChatWidget`/`CollabWhiteboardDocument` синхронизируют имя с сервисом (в т.ч. после `MainWindow::setTitle` и переименования по `catalog-changed`); `collab.host` передаётся каноническим hex; тесты `testDocuments_SharedTitleOwnerLobbyAndRename` и `testDocuments_SharedTitleGuestRemoteCatalog` |
| 18 | **Документ `collab-invites`** | таблица выданных приглашений со статусами, хранение токена/принявших, сигнал изменений, выпуск/копия/отзыв и безопасный accept | ✅ 2026-12-29 (раздел 23): `CollabInvitesDocument`/`CollabInvitesWidget` (синглтон с `collab.service`, колонки без вывода самого токена), `InviteStatus` и `inviteStatus*` в `Libs/Collab/invite`, миграции `collab/20261229120000` (`token` + `collab_invite_uses`) и `documents/20261229120000` (теги `collab`/`collab-settings`), атомарный `consumeInvite`, `invitesChanged`, `acceptInviteAsync` без `QEventLoop` и по точному `address` (сессии несут `address`/`port`), кнопки в «Сети» и «Сервисе», тема и `collab-invite open/list`; тесты `testInvite_StatusPriorityAndStorageMigration`, `testInvite_HostSignalsAndWidgetTable`, `testInvite_SingletonDocumentAndThemeAndTags`, `testInvite_AsyncAcceptTargetsAddressWithoutBlocking` |
| 19 | **Сервер из-за NAT без обязательного сервиса** | UPnP IGD + NAT-PMP маппинг порта, детект двойного NAT/CGNAT, GNS ICE через `ConnectP2PCustomSignaling` (сигнал через существующие сессии/общего пира, ручной код `RCSI1` или STUN из `collab.stunServers`), IPv6/DNS адреса | 🟡 код и автотесты реализованы 2026-12-29 (раздел 24): `Libs/Net/nat` (`NatPortMapper`, `UpnpCodec`, `NatPmpCodec`, `P2pSignalCodec`), `GnsPeerTransport::connectP2PByIdentity`/`receiveCustomSignal`, `collab.natMode` (`off` по умолчанию) и `collab.stunServers` (`""`), группа NAT в UI, команда `action=nat`, конверт `p2p-signal` с TTL и маршрутизацией через общих пиров, ручной JSON-код с `peerId`; тесты `testNat_*` и `testGns_P2PCustomSignalingOverStreamRelay` (2 дочерних процесса через TCP-релей сигналов) зелёные. **Осталось ручное закрытие:** PCP не реализован (UPnP + NAT-PMP), физический стенд «Wi-Fi провайдера + мобильный интернет» в двух реальных сетях не выполнялся (чек-лист 1–3 раздела 24), тип пути `direct`/`p2p-ice` в `PeerSessionInfo` не выведен, кнопка «Скопировать приглашение» с токеном не добавлена (есть копия внешнего `host:port`) |
| 20 | **Права, presence и доска (доводка 6–8)** | покарточные ключи в серверных операциях и UI, скрытие контента на сервере, панорама/зум в read-only, отправка курсоров и монтирование `CollabPresenceOverlay`, защита `peer` в presence | ✅ 2026-12-29 — раздел 25 (статусный блок со всеми деталями и выбранными решениями): `board.card.delete` в `whiteboardDeclarations`, `canPeerPerformBoardOp`/`canPeerItemKey`/`canPeerCreateKind` во всех путях (`replica-op`, `board-upsert`/`remove`, дифф `board-state` + приём снимка только от `hostPeer`), метрика `redcomplex.collab.denied` и аудит без контента, проекция состояния и CRDT `add` по правам чтения с `restricted` и персональными ревизиями, обновление снимков при `broadcastAccess`, запрет записи гостем `storageRef` сервиса, `BoardView::setReadOnly`/`setItemEditPredicate` с работающими камерой/зумом, подключённый `CollabPresenceOverlay` (click-through) и отправка курсора по `cursorHz`, канонический 32-hex `peerId` и защита `origin`. Тесты `testBoardRights_ItemPathsProjectionAndRevocation` и `testBoardRights_ReadOnlyBoardViewAndLivePresence` добавлены |
| 21 | **Отказоустойчивость (доводка 9)** | подписанные claim/ack и `AuthorityElection` в `CollabHostService`, журнал голосов, fencing ведущего, hot/cold + согласие + снапшот, transfer/handback, reconnect клиентов, уведомления и баннеры | ✅ 2026-12-29 — раздел 26 (статусный блок с решениями): `AuthorityVoter`/`AuthorityElection` интегрированы в `CollabHostService`, голоса персистятся до `ack`, подписи сессионным ключом (`signTranscriptData`/`sessionCardFor`), монотонный `QElapsedTimer`, настраиваемые `AuthorityTimings`, `standby-offer`/`standby-response`/`standby-apply` с режимами hot/cold и `collab.autoStandby`, полный резервный снимок идёт принятому заместителю без проекции чтения, transfer/handback двухфазные с `collab.handbackPolicy`, клиенты переподключаются к новому лидеру по `authority-changed`/heartbeat и синхронизируют права и состояние, переменная `collab.authority.<id>` (не пишется в `options.yaml`), `CollabAuthorityBanner` в чате и доске, UI в `CollabServiceWidget` и команды `collab-authority`. Автотесты `testAuthority_*` зелёные |
| 22 | **Суперпиры / `relay-tree` (часть 10)** | `FanoutRouter` в `Libs/Collab`, `fanout-*` сообщения, выбор/перепривязка ретрансляторов, дедупликация, `collab.fanout` | ✅ 2026-12-29 — раздел 27: `FanoutRouter` + `fanout_messages` + бинарный `RCF1` в `Libs/Collab/fanout/`, вложенный `CGRP` с `extraAad=origin` (привязка `origin` внутри Poly1305 plaintext + отдельный `innerGroupReplay`), прямые сессии ребёнок↔релей, согласие `collab.fanoutRelayAllowed` (`fanout-capability` + `fanout-offer/accept/decline`), `fanout-assign` только от ведущего и текущей `epoch` с монотонным `topologyRevision`, гибридная звезда и `fanout-detach` при потере прав/пороге/возврате в `star`, дедуп по `(origin, channel, seq, direction)` (4096 LRU / 30 с) и `maxHops=2`, безсбоевой переход ребёнка к релею через `fanout-attach`/`fanout-attached` (`movedChildren`), потеря релея перестраивает дерево без смены `leader`/`authority.epoch`, метрики `fanout.relays` gauge и `fanout.copies` counter. Тесты `testFanout_*` зелёные |
| 23 | **`CollabRoom` (часть 10)** | вынос комнатного/E2E-ядра из Qt Widgets-модуля в `Libs/Collab`, цель `Servers/CollabRoom` (`QCoreApplication`), подключение GUI-клиентов | ✅ 2026-12-30 — раздел 28: `BoardCrdtState`, `ChatJournal`, E2E и `CollabE2ESession` в `Libs/Collab` (`RedComplexCollab` без Qt Widgets/Engine/DocumentsUI/Board), общие серверные правила ACL/диффа/проекции `RoomBoardRules` используются и `CollabHostService`, и `CollabRoomCore`; цель `Servers/CollabRoom` (`QCoreApplication`, без `Qt6Widgets`/`Qt6Gui` в линковке) с `GnsPeerTransport`, обязательным E2E и паролем комнаты, SQLCipher `room.db` через C API и `sqlcipher::sqlcipher`, CLI ключей без пароля в argv, stdin `status`/`reload`/`quit`, `--upnp` через `NatPortMapper`; `collab-service join` получил `address=<host:port>` и исправленный разбор `peer=<hex>`. Автотесты `testRoom*` и `testServiceJoinCommandByAddressAndPeerHex` зелёные. Честный объём MVP и подэтап 23.3 (полный перевод `CollabHostService` на фасад над `CollabRoomCore` и GUI-инвайты на сервере) описаны в статусном блоке раздела 28 |
| 24 | **Метрики, диагностика, нагрузка, доки (часть 10)** | `failover.duration_ms`, реальные fanout/NAT-метрики, секция `collab` в `DiagnosticsService` bundle, нагрузочный тест 50+, синхронизация README | ✅ 2026-12-30 — раздел 29: `failover.duration_ms` gauge + `failover.duration_sum` counter (не сбрасываются фоновым refresh), реальные `fanout.relays`/`fanout.copies` (с шага 22) и `nat.mapped`/`nat.mappings`/`nat.failures`/`nat.cgnat`/`net.relayed`; `collab-diagnostics format=table\|json` и безопасный `diagnosticSummary()` без токенов/матрицы ACL/содержимого; `DiagnosticsService::BundleContributor` (защита `profile`/`previousCrash`, изоляция исключений) и регистрация `collab` в `ServicesFactory` через `QPointer` → `manifest.json` ключ `extra.collab`; модельная нагрузка 60 и 120 узлов (отдача корня в дереве в ≥ 5 раз ниже звезды, дедуп/очереди/TTL/AOI модели) и живой поток 16 клиентов на реальных `LoopbackTransport` с `QTimer` 10 Гц (`testFanoutLoad_Model60And120Nodes`, `testPresence_Load16NodesLiveLoopback`). Все целевые наборы (`collab`, `net`, `ui` включая `documentContentDoesNotStretchWindow`, `engine`, `board`, `diag`, `replica`, `identity`) 100% зелёные; перечисленные README синхронизированы, ссылки и якорь проверены. Многомашинный ручной стенд 50 процессов здесь не поднимался (процедура и ожидаемые числа в разделе 29). Полный прогон репозитория (37 exe) дал 36/37 зелёных из-за одиночного флака `TestDiag::testCrash_HelperProcessCrashProducesDump` (`hasDump()`), который прошёл 2× отдельно и при повторном прогоне всего набора `diag` |

Детальные планы шагов 16–24 находятся в разделах 21–29 по правилу простого
соответствия: шаг `N` описан в разделе `N + 5` (шаг 16 → раздел 21, шаг 20 →
раздел 25, шаг 21 → раздел 26 и т.д.). В заголовке каждого раздела указан и
номер шага, и его содержание.

---

## 21. Шаг 16. Независимое автообнаружение (`collab.discovery = false`)

### Цель и контракт

В документе `collab-network` два независимых переключателя:

1. «Сетевой режим» — системный параметр и переменная глобального контекста
   `collab.enabled` (Boolean, дефолт `false`, уже существует).
2. **«Автообнаружение в локальной сети»** — зарегистрированный системный
   параметр и **глобальная переменная контекста `collab.discovery`** (Boolean,
   дефолт **`false`**).

Правила поведения:

- `collab.discovery=false` (и до включения сети, и после её включения): сокет
  GNS при `collab.enabled=true` слушает свой порт, ручное подключение
  `collab-network action=connect, address=...` и `connectTo` работают, но
  объект `LanDiscovery` не создаётся — ни отправки UDP-мультикаст-маяков, ни
  автоматического наполнения списка «Рядом» соседями.
- Создание первого сервиса, `rebuildAdvertisedCatalog`, переменная
  `collab.server` и команда `collab-service action=create` **никогда** не
  меняют `collab.discovery` и не запускают `LanDiscovery`.
- Переключение `collab.discovery` `false→true` при включённой сети сразу
  запускает `LanDiscovery` (обнаруживает соседей), `true→false` — сразу
  останавливает и очищает его, **без перезапуска транспорта и разрыва текущих
  GNS-сессий**.
- Значение хранится как полноценный системный параметр: `SystemOptionsRegistry`
  сама кладёт его в `globalContext` через `applyDefaults`,
  `SystemOptionsStore::load` читает `options.yaml`, а `CommandController`
  автоматически вызывает `SystemOptionsStore::save` на `variableChanged`.
  Отдельной самодельной записи в базу `collab` не нужно.
- Учесть существующие профили: `SystemOptionsStore::save` пишет все
  зарегистрированные параметры, поэтому в `options.yaml` уже поработавших
  пользователей может лежать `collab.discovery: true`. Мы не затираем явно
  сохранённое значение в файле, но меняем дефолт реестра для новых/пустых
  профилей; это отметить в примечании к релизу.

### Изменения по файлам

1. `src/Libs/Engine/scripting/system_options/system_option.h`:
   - рядом с `kCollabDiscovery` добавить
     `constexpr bool kCollabDiscoveryDefault = false;` (по образцу остальных
     `kCollab*Default` констант).
2. `src/Libs/CollabNet/collab_options.cpp`:
   - в `registerCollabSystemOptions` зарегистрировать `kCollabDiscovery` с
     `defaultValue = SystemOptions::kCollabDiscoveryDefault` (сейчас `true`
     захардкожен строкой `SystemOptionType::Boolean, true`);
   - заголовок «Автообнаружение в локальной сети», описание — «Автоматически
     искать узлы рядом и отвечать на их маяки. По умолчанию выключено и не
     включается вместе с сервером».
3. `src/Libs/CollabNet/collab_network_service.h/.cpp`:
   - в `Private::startTransport` заменить `readBool(SystemOptions::kCollabDiscovery, true)`
     на `readBool(SystemOptions::kCollabDiscovery, SystemOptions::kCollabDiscoveryDefault)` —
     безопасный fallback даже в тестовом контексте без `applyDefaults`;
   - добавить методы `bool isDiscoveryEnabled() const` (читает
     `globalContext` `collab.discovery` с дефолтом
     `SystemOptions::kCollabDiscoveryDefault`) и
     `bool setDiscoveryEnabled(bool enabled, QString* error = nullptr)`:
     пишет переменную в `globalContext` (это же вызовет `variableChanged`
     обработчик применения), при необходимости явно применяет
     `transport->setLanDiscoveryEnabled` без рестарта транспорта и эмитит
     `statusChanged`/`peersChanged`;
   - в обработчике `CommandContext::variableChanged` (сейчас ветка
     `kCollabDiscovery` вызывает `transport->setLanDiscoveryEnabled`) оставить
     живое применение при `enabled == true`, добавить `emit q->peersChanged()`
     и убедиться, что при выключенной сети ветка просто сохраняет переменную;
     не трогать при этом `collab.server`;
   - в `ConfigFactory` по умолчанию сохранить `config.discoveryAnnounce = server || force`
     **только как политику объявления внутри уже разрешённого `LanDiscovery`**:
     `config.lanDiscovery` берётся исключительно из `collab.discovery`, а
     `collab.server` влияет на `discoveryAnnounce` только если пользователь
     сам включил `collab.discovery`. Альтернатива ещё проще — при включённом
     `collab.discovery` всегда `config.discoveryAnnounce = true`, чтобы
     включивший автообнаружение узел и сам был виден соседям; выбрать этот
     вариант как более предсказуемый для пользователя и описать в коде.
   - `collab.forceDiscovery` («Принудительное обнаружение» — тестовая
     переменная вне реестра): убрать чекбокс из основной вкладки «Сеть».
     Методы `isForceDiscovery`/`setForceDiscovery` либо удалить (в тестах
     они не используются — проверено поиском по `tests`), либо перенести
     управление в `collab-devtools` как отладочную принудительную рассылку
     маяка поверх включённого `collab.discovery`. В основном потоке UI их
     быть не должно.
4. `src/Libs/Net/gns/gns_peer_transport.cpp`:
   - в `setLanDiscoveryEnabled(bool enabled)` обновлять **оба** поля:
     `discoveryEnabled = enabled; config.lanDiscovery = enabled;` — иначе
     `startDiscovery()` навсегда отсекает старт условием `!config.lanDiscovery`
     после запуска транспорта с выключенным discovery (найденный дефект);
   - при `enabled == false` останавливать и сбрасывать `discovery` (уже делает),
     при `true` вызывать `startDiscovery()` (идемпотентно по `if (!discovery)`);
   - при желании обновить `TransportConfig::lanDiscovery` комментарий: поле
     задаёт начальное состояние, `setLanDiscoveryEnabled` меняет его на лету.
5. `src/Content/CollabModule/widgets/collab_network_widget.h/.cpp`:
   - вместо `forceDiscoveryCheck` в `networkHeader` добавить
     `QCheckBox* discoveryCheck` с текстом «Автообнаружение (LAN)»,
     `setObjectName(QStringLiteral("CollabNetworkDiscoveryCheck"))` и
     tooltip про ручное подключение и выключенный дефолт;
   - чекбокс доступен всегда (можно включить заранее, пока сеть выключена);
   - `toggled` вызывает `service->setDiscoveryEnabled(checked)`;
   - `refresh()` выставляет `setChecked(service->isDiscoveryEnabled())`
     под флагом `updating`.
6. `src/Content/CollabModule/documents/collab_network_document.cpp`:
   - в `publishVariables` добавлять `network.discovery` (Boolean);
   - подписаться в `onContextAttached` на `variableChanged` контекста (или
     вызывать `publishVariables()` из сигнала сервиса `statusChanged`, который
     `setDiscoveryEnabled` эмитит) — сейчас `publishVariables` вызывается
     только по `statusChanged`/`peersChanged`, этого достаточно при эмите обоих
     сигналов в `setDiscoveryEnabled`.
7. `src/Content/CollabModule/commands/collab_network_command.cpp`:
   - поддержать `collab-network action=discovery, value=true|false` (вызов
     `setDiscoveryEnabled`, печать итогового состояния и `status`);
   - добавить строку `discovery` в таблицу `status` и строку команды в `help()`;
   - `action=enable` не меняет `collab.discovery`.

### Тесты и критерий готовности

- `TestCollabNetwork`: значение по умолчанию `globalContext->variable("collab.discovery")`
  равно `false`; после `setEnabled(true)` `LanDiscovery`/обнаружение не
  активны; добавление локального сервиса и установка `collab.server = true`
  не включают discovery; `setDiscoveryEnabled(true)` → `false` → `true` на
  живом loopback-транспорте переключает `discoveredPeers()`/видимость без
  смены указателя/порта транспорта; перезагрузка через `SystemOptionsStore`
  сохраняет явно выбранное значение, а новый контекст без `options.yaml`
  получает `false`.
- `TestNet` / `TestCollabNetwork` (для GNS `LanDiscovery` на реальном сокете
  со свободным `discoveryPort`): повторное включение `setLanDiscoveryEnabled`
  после старта с `lanDiscovery=false` реально запускает обмен маяками.
- Критерий ручной проверки: включён сервер в `collab-network`, второй узел в
  той же LAN не появляется в «Рядом» и не видит сервер сам; включаем чекбокс —
  узлы находят друг друга за ~2 с; снимаем — список «Рядом» пустеет, уже
  установленные соединения не рвутся.

## 22. Шаг 17. Имя вкладки и заголовка по имени расшаренного ресурса

### Целевое правило

- Для сервисного чата (`collab-chat` с непустым `collab.service`) и сервисной
  доски (`collab-whiteboard` с непустым `collab.service` + `collab.document`)
  источник истины имени — **`ServiceDescriptor::name`** («название на сервере» /
  имя расшаренного ресурса, то же, что видно в лобби).
- `title` (его показывает вкладка через `DocumentWidget::title()`/`tabText()` и
  на него подписана панель вкладок по сигналу `titleChanged`) и шапка чата
  (`CollabChatWidget` `channelTitle`, objectName `CollabChatChannel`) всегда
  равны этому имени.
- `location` (подсказка вкладки) — тоже имя сервиса (или `<имя сервиса>` без
  пути к локальному файлу сервера); путь файла остаётся только в `path` для
  локального/сервисного владельца.
- Локальный/личный чат (`serviceId` пуст) и локальная доска без
  `collab.service` сохраняют текущее поведение («Чат», `state.title`, имя
  файла, `Буфер: <имя>`).
- Если дескриптор ещё не пришёл по сети (гонка открытия окна и каталога), до
  получения дескриптора показываем безопасный fallback (`title` текста типа или
  `document.title` из аргументов), а как только дескриптор появляется —
  обязательно перезаписываем именем сервиса. Не затираем имя сервиса обратно
  на имя файла при загрузке JSON доски.

### Причины и точки перехвата

1. **Перезапись в `MainWindow::createWidget`** (`main_window.cpp:820-822`):
   `setContext` вызывает `onContextAttached`, и только потом выполняется
   `document->setTitle(title)` с типовым «Чат»/«Доска» из `WidgetZoneCommand`.
   В проекте уже есть проверенный образец решения —
   `CollabServiceDocument` (`collab_service_document.cpp:91-93`): он вызывает
   `publishVariables()` сразу в `onContextAttached` и повторно через
   `QTimer::singleShot(0, this, ...)`. Используем тот же приём, а не передачу
   `title=...` в строке `documents action=create` (так не нужно экранировать
   кавычки и спецсимволы в названии сервиса для парсера команд).
2. **Локальный-only `CollabHostService::service()`**: возвращает только
   `d->localCatalog.service(id)`. Менять смысл `service()` нельзя — его
   используют административные методы (`createInvite`, `updateService`,
   `CollabServiceDocument` и др.), которым нужен именно локальный сервис.
   Добавляем **отдельный** метод чтения представления ресурса:
   - в `collab_host_service.h/.cpp`:
     `std::optional<ServiceDescriptor> sharedServiceDescriptor(const QString& serviceId, const PeerId& hostPeer = {}) const;`
   - порядок поиска внутри:
     a) если `hostPeer` непуст — `remoteCatalogs.value(hostPeer).service(serviceId)`;
     b) `localCatalog.service(serviceId)` (владелец или свой сервис);
     c) по `runtimeFor(serviceId)` — если это подключённый (`!hosting`) сервис,
        каталог его `runtime->hostPeer` в `remoteCatalogs`;
     d) запасной поиск по `remoteCatalogs` (для окна, открытого раньше, чем
        создался runtime) — при совпадении нескольких пиров с тем же
        `serviceId` приоритет каталогу из `collab.host`/`hostPeer`.
3. **Формат `PeerId` и `collab.host`** (исправить заодно в рамках шага, но
   без большого рефакторинга протокола):
   - `PeerId` (`QByteArray`) в транспорте уже содержит 32 ASCII hex-символа.
     Вводим маленькие чистые функции нормализации (локально в модуле или в
     `Libs/Net/net_types.h`), например `normalizePeerId(QByteArray)`:
     принимает строку из 32 hex (оставляет как Latin1) или 64 hex при
     повторном hex (декодирует один раз через `fromHex` и сверяет длину 32);
     некорректное значение → пустой `PeerId`.
   - `CollabLobbyDocument::openRoom` передаёт в `collab.host` строку
     `QString::fromLatin1(hostPeer)` (а для старых вызовов с двойным hex
     `normalizePeerId` всё равно справится). Переменная `collab.host` раньше
     нигде не читалась — начинаем читать её в фабрике/документе как
     `hostPeer` для резолвера (`WidgetsBuilder` читает её и для `collab-chat`,
     и для `collab-whiteboard`, передавая в конструктор или оставляя в
     контексте документа — во втором случае конструктор читает из контекста
     в `onContextAttached`, а до этого `hostPeer` может быть пуст, что
     покрывается `QTimer::singleShot(0)`).

### Изменения в документах и виджетах

1. **`CollabChatDocument` (`collab_chat_document.h/.cpp`):**
   - добавить приватный метод `void Private::syncSharedTitle()`:
     при непустом `serviceId` получить
     `host->sharedServiceDescriptor(serviceId, hostPeer)`; если найден и имя
     непусто — `q->setTitle(descriptor->name)` (само обновляет переменную
     `"title"` в контексте и эмитит `titleChanged`) и
     `q->setVariable("location", descriptor->name)`. Для личного чата —
     `q->setTitle(tr("Чат"))` / `location` = «Чат»;
   - вызывать `syncSharedTitle()` из `onContextAttached()` и через
     `QTimer::singleShot(0, this, ...)`;
   - подписаться на `CollabHostService::servicesChanged`,
     `remoteCatalogChanged(const PeerId&)` (фильтровать по совпадению с
     `hostPeer` или пустым `hostPeer`) и `joinedServicesChanged` — каждый
     сигнал вызывает `syncSharedTitle()` (и `widget->refresh()` только при
     смене имени/наличия, чтобы не перезагружать модель чата на каждый
     heartbeat: `remoteCatalogChanged` может приходить часто — сравнивать
     новое имя с предыдущим `lastSharedTitle` и не дергать модель, если имя
     не изменилось).
2. **`CollabChatWidget` (`collab_chat_widget.cpp`):**
   - `Private::updateTitle()` использует
     `host->sharedServiceDescriptor(serviceId, hostPeer)` вместо
     `host->service(serviceId)` (для `hostPeer` добавить в виджет сеттер или
     читать `collab.host` из контекста документа — виджет создаётся с
     `serviceId` в конструкторе, проще добавить необязательный параметр или
     `setCollabHostPeer` до первого `refresh()`);
   - подключить в конструкторе `servicesChanged` и `remoteCatalogChanged`
     хоста напрямую к `updateTitle()` (не ко всему `refresh()` модели), чтобы
     шапка чата менялась сразу при переименовании сервиса, а не только после
     нового сообщения (`appended`) или полного `refresh()`.
3. **`CollabWhiteboardDocument` (`collab_whiteboard_document.cpp`):**
   - добавить `void Private::syncSharedTitle()` (с запоминанием
     `lastSharedTitle`): для `!collabServiceId.isEmpty()` и найденного
     `sharedServiceDescriptor` ставит `q->setTitle(descriptor->name)` и
     `location`, не трогая `path` (см. алиас ниже);
   - **учесть алиас `location` → `path`** в `onContextAttached` (строка 2052
     `setVariableAlias("location", kPathVariable)`): для сервисной доски
     (`!d->collabServiceId.isEmpty()`) не ставить этот алиас, а писать
     `location` отдельно именем сервиса, иначе установка `location` изменит
     `path` или от `path` перезапишется `location` при следующей загрузке;
   - вызывать `syncSharedTitle()` в конце `bindSharedStorage`, после
     `applyBytes` / `openFile` / `openBuffer` / `reloadCurrent` (если
     `!collabServiceId.isEmpty()`, после установки `state.title` сразу
     перекрывать его сервисным именем), в `onContextAttached` и через
     `QTimer::singleShot(0)`;
   - подписаться на `servicesChanged`, `remoteCatalogChanged` и
     `joinedServicesChanged` — обновлять `title` только при изменении
     `descriptor->name` (без переустановки `Board` и без выставления
     `modified`);
   - **важная защита `bindSharedStorage`:** не заменять слепо в нём
     `collabHost->service(collabServiceId)` на резолвер удалённого дескриптора.
     Для удалённого гостя `descriptor.document.storageRef` — путь к файлу на
     компьютере владельца; попытка открыть/автосохранять его на машине гостя
     создаст мусорный файл или перезапишет чужие данные. Локальный файл из
     `storageRef` открываем только для локально хостящегося сервиса
     (`host->isServiceHostedLocally(collabServiceId)`), удалённый гость
     получает содержимое через снапшоты/CRDT операции и `board-state`, а имя
     берёт из `sharedServiceDescriptor`. Сейчас именно локальность `service()`
     случайно защищала гостя от открытия чужого `storageRef`.

### Тесты и критерий готовности

- Интеграционный тест с `MainWindow` (образец создания `MainWindow` и
  `createWidget` уже есть в `tests/collab_whiteboard/test_collab_whiteboard.cpp`):
  1. Владелец: сервис с `name = "План релиза"` и документом доски с именем
     файла/внутренним `title = "board-1"` → вход из `CollabLobbyDocument` →
     `window->widget(...)` `DocumentWidget::title()` и переменная `title` в
     контексте равны `"План релиза"`, а не «Доска» и не имени файла.
  2. Владелец открывает сервисный чат через `CollabLobbyDocument` → и
     `DocumentWidget::title()`, и `label` `CollabChatChannel` равны имени
     сервиса.
  3. Гость: два узла на `LoopbackNetwork` (или подготовленный
     `remoteCatalog` через `CollabHostService`), `joinService` + открытие
     `collab-chat` и `collab-whiteboard` с `collab.service` (без локального
     дескриптора!) → вкладка и шапка показывают `ServiceDescriptor::name`
     сервера, а не «Чат»/«Доска».
  4. `updateService` с новым `name` / приход `catalog-changed` → открытая
     вкладка и шапка чата меняются без перезагрузки чата и без появления `*`
     (modified) у доски.
  5. Персональный чат и локальная доска вне сервиса не меняют своё поведение.
- Инвариант размера окна: прогон
  `TestUiZones::documentContentDoesNotStretchWindow` (изменение текста
  вкладки/шапки не растягивает и не сдвигает окно).

## 23. Шаг 18. Документ `collab-invites` — таблица выданных приглашений

### Модель документа

- Класс `Content.Collab.CollabInvitesDocument` (`documents/collab_invites_document.*`),
  xtype `collab-invites`, заголовок типа «Приглашения», **синглтон**
  (`singletone: true`, `WidgetRegistry::documentId` даёт id = `collab-invites`).
- Фильтр таблицы — переменная контекста **`collab.service`**:
  - пустая/не задана — все приглашения, выданные на этом узле, с колонкой
    «Сервис»;
  - конкретный `serviceId` — приглашения только этого сервиса.
- Почему синглтон с `collab.service` удобен: `MainWindow::createWidget`
  (`main_window.cpp:731-744`) при повторном создании синглтона **применяет
  переданные `variables` к контексту уже открытого документа** и активирует
  его, а `WidgetZoneCommand` кладёт `collab.service` в `documentVariables`
  (оно не входит в `reserved`). Поэтому и кнопка в «Сети» (без сервиса →
  фильтр сбрасывается/ставится в «Все»), и кнопка в конкретном «Сервисе»
  (`collab.service=<id>`) открывают один и тот же документ с правильным
  фильтром. Обязательно: в `onContextAttached` прочитать `collab.service` и
  далее слушать изменение этой переменной в контексте (`variableChanged`),
  синхронизируя комбо фильтра в виджете без рекурсивного перезаписывания.
- Переменные контекста документа: `location` = «Приглашения» или
  «Приглашения · <имя сервиса>», `title` = «Приглашения» (имя вкладки),
  дополнительно полезно публиковать `invites.count` (число строк в текущем
  фильтре) и `invites.active` (число активных).

### Статусы приглашений

В `Libs/Collab/invite/` (например, в `invite_token.h` или новом
`invite_status.h` — логика без Qt Widgets, чтобы тестировалась в `TestCollab`):

```cpp
enum class InviteStatus {
  Active,      // активно
  Exhausted,   // исчерпано по числу использований
  Expired,     // истёк срок
  Revoked      // отозвано
};

InviteStatus inviteStatus(const InviteRecord& record, qint64 nowMs);
QString inviteStatusName(InviteStatus status);      // active|exhausted|expired|revoked
QString inviteStatusTitle(InviteStatus status);     // Активно|Исчерпано|Истекло|Отозвано
```

Детерминированный приоритет (не зависит от порядка if в UI):

1. `record.revoked` → `Revoked` (отозванное и истёкшее приглашение всё равно
   является отозванным администратором).
2. Иначе `record.uses >= record.maxUses` → `Exhausted`.
3. Иначе `nowMs > record.expiresAtMs` → `Expired` — тот же оператор `>`,
   что в `CollabStorage::consumeInvite` (`nowMs > expires_at`), чтобы строка
   таблицы и серверный отказ при redeem не расходились на миллисекунде границы.
4. Иначе → `Active`.

Статус **принятия конкретным человеком** (кому выдали, кто погасил, когда) —
не отдельный статус токена, а данные рядом: колонка «Использований»
(`uses / maxUses`) и колонка/подсказка «Кто принял» (`subject` и время из
`collab_invite_uses`). Статуса «доставлено» в протоколе сейчас нет и не
выдумываем: токен передаётся вне сети (копированием текста), а `sendInvite`
отправляет сразу redeem, а не оффер (см. ниже). Если позже захотим состояние
«отправлено пиру, ждёт решения», потребуется новый тип сообщения
`invite-offer` — в рамки этого шага не входит, но явно отмечаем границу.

### Хранилище, сигналы и дефекты сервисного слоя

1. **Миграция типа `collab`** (новая версия `version` в
   `src/Configurations/database_types/collab.yaml`, пара up/down SQL в
   `migrations/collab/`):
   - `ALTER TABLE "collab_invites" ADD COLUMN "token" TEXT NOT NULL DEFAULT '';`
   - `CREATE TABLE IF NOT EXISTS "collab_invite_uses" ("id" INTEGER PRIMARY KEY AUTOINCREMENT, "jti" TEXT NOT NULL, "subject" TEXT NOT NULL, "used_at" INTEGER NOT NULL);`
     + индекс по `jti` (FK на `jti` можно не ставить жёстко, чтобы удаление
     записей не ломало аудит, либо `ON DELETE CASCADE` — выбрать CASCADE для
     согласованности с сервисом);
   - down-миграция удаляет `collab_invite_uses`; удаление колонки `token` для
     SQLite/SQLCipher — либо поддерживаемый `ALTER TABLE ... DROP COLUMN`
     (проверить версию SQLite в SQLCipher сборки — современный SQLite умеет),
     либо стандартный rebuild таблицы в down-миграции.
   - База зашифрована SQLCipher, поэтому сохранять `token` в `collab.db`
     допустимо и безопасно для цели «скопировать токен позже». Не класть токен
     в `collab_audit`, журнал подключений, открытый `collab_media` или
     диагностический архив.
2. **Модели и `IStorage`/`CollabStorage`:**
   - в `InviteRecord` добавить `QString token;`;
   - структура `InviteRedemption { QString subject; qint64 usedAtMs = 0; }`
     (или `InviteUse`) и метод чтения по списку `jti` / по сервису, чтобы не
     делать N+1 SQL-запросов на каждую строку таблицы: либо `loadInviteUses`
     одним запросом для всех jti фильтра, либо заполнение мапы в хранилище;
   - `loadInvites`: при `serviceId.isEmpty()` выбирать все записи
     (`WHERE (:service_id = '' OR service_id = :service_id) ORDER BY issued_at DESC`),
     при непустом — как раньше;
   - `saveInvite`: включить `token` в `INSERT` и в `ON CONFLICT(jti) DO UPDATE`
     обновлять токен только если `excluded.token` непуст (чтобы повторное
     сохранение структуры без токена не стёрло уже сохранённый);
   - `consumeInvite`: сейчас это раздельные `SELECT` и `UPDATE` без
     транзакции — два одновременных redeem последней квоты могут пройти оба.
     Сделать атомарно в транзакции и передавать `subject` принявшего
     (расширить сигнатуру `consumeInvite(jti, subject, nowMs, error)` в
     `ICollabStorage` и реализациях/тестовых фейках):
     атомарный `UPDATE collab_invites SET uses = uses + 1 WHERE jti = :jti AND revoked = 0 AND expires_at >= :now AND uses < max_uses`,
     проверка `numRowsAffected == 1` (иначе откат и ошибка «отозвано/исчерпано/
     истекло») и вставка строки в `collab_invite_uses` в той же транзакции;
     текст ошибки различать для отзыва, истечения срока и исчерпания, читая
     строку при неудаче.
3. **`CollabHostService`:**
   - `invites(const QString& serviceId = {})` — по умолчанию возвращает все;
     добавить метод чтения принятий (или `InviteListEntry` = `record` +
     `QVector<InviteRedemption> redemptions`) для заполнения таблицы одним
     вызовом;
   - `createInvite`: передать `record.token = QString::fromLatin1(encoded)`
     в `saveInvite` (сейчас `token` возвращается вызывающему и теряется).
     Проверять право выдачи: владелец или роль `admin` этого сервиса (и не
     выдавать роль выше собственной — как минимум не `owner`, что уже есть);
   - `revokeInvite`: узнать `serviceId` приглашения (метод хранилища или поиск
     по записям) и проверить право отзыва (владелец/админ сервиса либо сам
     издатель);
   - `redeemInvite`: вычислить `subject = subjectForPeer(peer)` **до** вызова
     атомарного `consumeInvite`, передать `subject` в хранилище, остальное
     (`saveRole`, `roles` map, аудит `invite.redeem`, `rolesChanged`) сохранить;
   - добавить сигнал **`void invitesChanged(const QString& serviceId);`**
     (с пустым `serviceId` можно эмитить только при массовом сбросе; для
     точечных операций эмитить реальный `serviceId` — виджет сравнивает
     `signalServiceId` с текущим фильтром и `row.serviceId`) и эмитить его
     после успешных `createInvite`, `revokeInvite` и `redeemInvite`;
   - **безопасность логов/DevTools:** проверено при реализации — маскирование
     **уже работает** в `Private::redactDebugObject` (ключи, содержащие `token`,
     `password`, `secret`, заменяются на `"[secret]"`). Изменение кода не
     потребовалось; добавлен регрессионный тест, что в `debugEvent` для
     `invite-redeem` уходит `"[secret]"`, а не значение токена.
4. **Исправление `acceptInvite` и команды принятия:**
   - Причина выбора `connected.first()` — в `PeerSessionInfo` нет адреса пира
     (структура хранит только `id`, имя, роль, features, RTT, `connectedAtMs`,
     `IdentityCard`). Добавить в `PeerSessionInfo` поля удалённого адреса
     `QHostAddress address; quint16 port = 0;` и заполнять их в
     `PeerConnection::session()` из GNS (`SteamNetworkingSockets()->GetConnectionInfo`
     → `m_addrRemote`) и из `connectTo` для исходящих (либо отдельный метод
     сопоставления endpoint → `PeerId` в `CollabNetworkService` по
     инициированным подключениям). Тогда можно точно проверить, подключён ли
     уже именно сервер `address:port`, а не «первый попавшийся» пир.
   - Ввести неблокирующий метод
     `void acceptInviteAsync(const QString& address, const QString& token, std::function<void(bool, const QString&)> callback)`
     (или небольшой `QObject`-джоб с сигналом `finished(bool, QString, QString)`,
     `QPointer` защитой и одним `QTimer` таймаута ~10 с вместо двух вложенных
     `QEventLoop::exec()`): если сетевой режим выключен — включить его
     (для профиля `default` он честно не включится с понятной ошибкой) или
     вернуть явную ошибку с предложением включить сеть (выбрать автовключение
     в UI-диалоге принятия с уведомлением пользователя); подключиться к
     **указанному** `address` (а не к уже открытому чужому пиру); дождаться
     `peerConnected` конкретного целевого узла и затем отправить
     `invite-redeem`; принять только тот `invite-accepted`/`invite-denied`,
     который относится к `jti`/`serviceId` этой операции (текущие сигналы
     `inviteRedeemed(serviceId, role)` и `inviteDenied(serviceId, reason)` не
     несут `jti` и `peer` — расширить сигнал `inviteRedeemed` либо проверять
     `serviceId` ответа и отслеживать соответствие `peer` адресу джоба, чтобы
     параллельные/чужие ответы не закрывали чужое ожидание).
   - Синхронный `CollabHostService::acceptInvite` оставить как тонкую
     совместимую обёртку только для консоли/тестов (тоже с исправленным
     выбором цели и таймаутом), но UI обязан вызывать только
     `acceptInviteAsync` — окно не должно вставать на `QEventLoop`.
   - Убедиться сквозным тестом, что после `invite-accepted` выданная роль
     (`collab_roles`) действительно позволяет гостю войти в `serviceId` и
     получить `access-effective`, даже если сервис `visibility=invite` или
     TOFU `guest-room`/`approval` (сейчас `redeemInvite` пишет роль, но
     `invite` visibility и связь роли с допуском в комнату нужно проверить
     тестом; если пуск блокируется последующим `joinService` — на сервере в
     ветке проверки допуска учитывать действующую выданную роль от invite или
     факт погашенного приглашения для этого `userHash`/`peerId`).

### Виджет, документ и регистрация

1. Новый виджет `src/Content/CollabModule/widgets/collab_invites_widget.h/.cpp`
   (`CollabInvitesWidget`, самостоятельный виджет в стиле
   `CollabServicesWidget`: `QWidget`, pimpl `Private`, `QTableWidget`):
   - Верхняя панель:
     - комбобокс «Сервис» (`objectName` `CollabInvitesServiceFilter`): пункт
       «Все мои сервисы» (`data = ""`) + сервисы `host->services()`;
     - кнопка «Выдать…» — диалог (небольшой `QDialog` в
       `widgets/collab_invites_widget.cpp` или отдельном файле по правилу
       подкаталога владельца) с полями: сервис (по умолчанию текущий фильтр),
       роль `guest`/`member`/`moderator` (текстом с понятными подписями),
       срок жизни (минуты/часы → `ttl` секунд, допустимый диапазон 60 с –
       7 суток), число использований (1–100). После `createInvite` — строка
       появляется в таблице, токен можно сразу скопировать (и автоматически
       предложить «Скопировать токен» без модального навязчивого окна — через
       `statusMessage` и копирование в буфер обмена по кнопке);
     - кнопки «Копировать токен» (активна для `Active`, если `token` сохранён;
       для старых строк с пустым `token` — disabled с tooltip «Токен выпущен
       до появления таблицы и не сохранён; выпустите новое»), «Отозвать»
       (подтверждение через `QMessageBox::question`, активна для не
       `Revoked` строк), «Обновить», «Открыть сервис» (открывает
       `collab-service` по `serviceId`);
     - кнопка «Принять приглашение…» — диалог ввода `token` (многострочное
       поле) и `address` (`host:port`, необязательно если уже известен узел,
       но по умолчанию обязательный для надёжного выбора пира) → вызывает
       `acceptInviteAsync`, показывает индикатор ожидания без блокировки UI,
       по результату выдаёт `statusMessage` (и при успехе предлагает
       перейти в «Лобби» сервера).
   - Колонки таблицы: «Сервис», «Роль», «Статус», «Использовано»
     (`uses/maxUses`), «Выдано», «Истекает», «Приняли» (первые имена через
     `CollabNamesService::displayName` + tooltip полного списка с временем),
     «JTI» (короткий префикс, полный в `Qt::UserRole` и tooltip). Данные
     строки хранят `jti` и `serviceId` в `Qt::UserRole`/`Qt::UserRole+1`.
   - Сортировка: свежие `issued_at` сверху; автообновление отображаемых
     «Истекло» по таймеру раз в 30–60 с (только для строк, где изменился
     статус `Active → Expired`, без перерисовки всей таблицы и без сброса
     выделения строки); подписка на `invitesChanged`, `servicesChanged` и
     `rolesChanged`. Обновление таблицы сохраняет текущее выделение по `jti`
     (как `refreshPeers` в `CollabNetworkWidget` бережёт выделение).
   - Оформление по стандартам модулей: не раздувать minimumSize окна длинным
     токеном (сам токен **не выводим в колонку таблицы целиком** — иначе
     ширина таблицы раздует контент; показываем только короткий JTI, токен
     живёт в буфере обмена по кнопке). Соблюдение инварианта размера окна.
2. Новый документ `src/Content/CollabModule/documents/collab_invites_document.h/.cpp`
   (`CollabInvitesDocument : public DocumentWidget`):
   - pimpl, компоновка `QVBoxLayout` без margins (как `CollabServicesDocument`);
   - `onContextAttached()` читает `collab.service` в фильтр, ставит `location`
     и `title`, публикует `invites.count`/`invites.active`; подписка на
     `variableChanged` своего контекста на имя `collab.service` (для
     повторного открытия существующего синглтона с новым фильтром);
   - проброс сигналов `statusMessage` в `CommandController::printError`/
     `printSuccess` (как в других документах модуля), открытие сервиса через
     `controller->execute("documents action=create, target=collab-service, id=...")`
     (id — hex/UUID без пробелов, либо безопасное экранирование кавычками).
3. `src/Executable/RedComplexLauncher/widgets_builder.cpp`:
   - `registry->registerFactory({ "Content.Collab.CollabInvitesDocument",
     "collab-invites", /*singletone*/ true, QStringLiteral("Приглашения") }, ...)`
     с `requiredService<CollabHostService>`; конструктор принимает `(host, parent)`
     и читает `collab.service` из `context()` при присоединении.
4. `src/Configurations/assets/themes/dark/documents.yaml` — **4 строки**:
   - в `tabs.colors`: `Content.Collab.CollabInvitesDocument: "#e5c07b"` и
     `collab-invites: "#e5c07b"` (либо выбранный цвет из палитры темы,
     отличимый от соседних документов);
   - в `tabs.glyphs`: `Content.Collab.CollabInvitesDocument: "✉"` и
     `collab-invites: "✉"`.
5. Миграция тегов базы `documents`:
   - новые SQL-файлы в `src/Configurations/database_types/migrations/documents/`
     (`<новая_дата_версия>-up-Add-collab-invites-tags.sql` и
     `<новая_дата_версия>-down.sql`) и запись в
     `src/Configurations/database_types/documents.yaml` по образцу
     `20261225122000`;
   - `INSERT OR IGNORE INTO "document_tags" ("class_name", "tag") VALUES
     ('Content.Collab.CollabInvitesDocument', 'collab'),
     ('Content.Collab.CollabInvitesDocument', 'collab-settings');`
     (при желании добавить тег `'collab-invites'` по образцу `collab-chat`);
     down удаляет ровно эти строки `WHERE "class_name" = ... AND "tag" IN (...)`.
     Тег `collab-shared-doc` **не добавлять**, чтобы документ приглашений не
     предлагался в диалоге «Поделиться» как публикуемый ресурс.
6. Точки входа из существующего UI:
   - `CollabNetworkWidget`: кнопка «Приглашения» в ряд кнопок «Гостевая
     комната»/«Аудит», сигнал `openInvitesRequested()` и подключение в
     `CollabNetworkDocument` к `documents action=create, target=collab-invites`
     (для явного перехода «все приглашения» передавать пустой фильтр — при
     необходимости отдельный сброс через параметр или установку
     `collab.service` в пустое значение после активации);
   - `CollabServiceWidget` + `CollabServiceDocument`: кнопка «Приглашения»
     рядом с гостевой комнатой/аудитом и сигнал `openInvitesRequested(serviceId)`,
     открывающий `documents action=create, target=collab-invites, collab.service=<id>`.
7. Команда `src/Content/CollabModule/commands/collab_invite_command.cpp`:
   - `action=list` при пустом `service` выводит все приглашения; в `ConsoleTable`
     добавить колонки «Сервис» и «Статус» (через `inviteStatus`/`inviteStatusTitle`)
     вместо одного сырого «Отозвано»;
   - добавить `action=open` (`[service=<id>]`) — открывает документ через
     `controller->execute("documents action=create, target=collab-invites...")`
     и возвращает `true`; обновить `help()` и `description()`.

### Тесты и критерий готовности

- Юнит статусов (`TestCollab` или `TestCollabNetwork`): чистая функция
  `inviteStatus` на фиксированном `nowMs` проверяет приоритет `Revoked` над
  `Expired` и `Exhausted`, `Exhausted` над `Expired`/`Active`, точную границу
  `expiresAtMs`.
- Миграция и хранилище (`TestCollabNetwork`): база со старой миграцией
  `20261223120000` открывается и накатывает новую миграцию — старые строки
  видны с `token=""`; новый `createInvite` сохраняет токен, который затем
  читается и проходит `verifyInvite`; `loadInvites("")` возвращает записи всех
  сервисов; `revoke`/`consume` эмитят `invitesChanged`; `consumeInvite`
  увеличивает `uses` и пишет `subject` в `collab_invite_uses`, повторное
  исчерпание квоты возвращает `false`; конкурентный тест на двух потоках/сессиях
  не превышает `maxUses` (если SQLite-коннекшн потоко-ограничен — проверить
  атомарность хотя бы последовательными попытками после истечения/исчерпания).
- Приглашение реально работает end-to-end на двух `CollabHostService` через
  loopback: владелец выдаёт `createInvite` (например `member`, `uses=1`),
  гость через `acceptInviteAsync` с указанным `address` при наличии другого
  уже открытого подключения redeem-ит **именно сервер приглашения**, получает
  роль, входит в сервис и получает `access-effective`; повторное использование
  одноразового токена вторым узлом отклоняется (`invite-denied`), строка в
  таблице становится «Исчерпано».
- UI документа и регистрация: `WidgetRegistry` строит `collab-invites` как
  синглтон; таблица заполняется строками `host->invites()` со статусами и
  безопасным (без самого токена) текстом ячеек; кнопка «Отозвать» меняет
  статус на «Отозвано»; открытие через `documents action=create` с
  `collab.service` и повторное открытие с другим `collab.service` обновляют
  фильтр; проверка наличия всех 4 ключей в `dark/documents.yaml` и
  отсутствия тега `collab-shared-doc` после миграции; в `collab-devtools`
  debug-событиях поле `token` замаскировано.

## 24. Шаг 19. Открытие сервера из-за NAT без обязательного сервиса

> **Статус реализации на 2026-12-29 (код + автотесты готовы, полевой стенд вручную ещё нет):**
> - Реализовано в коде и покрыто автотестами: собственный асинхронный клиент UPnP IGD
>   (SSDP → описание `WANIPConnection`/`WANPPPConnection` → SOAP `AddPortMapping` с
>   повтором до 8 внешних портов при ошибке 718 без удаления чужих маппингов, затем
>   `GetExternalIPAddress`, продление аренды и асинхронный `DeletePortMapping` при
>   выключении/смене режима) и NAT-PMP (`op 0` внешний адрес, `op 2` маппинг, аренда 0
>   при удалении) в `src/Libs/Net/nat/nat_port_mapper.*` — чистый Qt/`iphlpapi`, **без
>   новых зависимостей vcpkg**. Маппится UDP-порт транспорта (`localPort`); у GNS
>   `ConnectByIPAddress` также UDP.
> - GNS ICE переведён на `ConnectP2PCustomSignaling` + `CreateListenSocketP2P` +
>   `ReceivedP2PCustomSignal` (`GnsPeerTransport`). `SendSignal` маршалится в поток
>   Qt через `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` и
>   `aliveToken` (защита от вызова после разрушения транспорта). Обычный `ConnectP2P`
>   и ожидание Valve SDR не используются.
> - Сигнальные кадры передаются в E2E-конверте `p2p-signal` (`from`, `to`, `ttl`
>   0..16, base64url до 64 КиБ) каналом 0 через уже открытые сессии или общего пира
>   (`signalNextHop` по `origin`, пересылка с `ttl-1` без петель дальше 3 переходов).
> - Ручной режим (`setManualSignalingEnabled`) кладёт исходящие пакеты в очередь и
>   выдаёт JSON-код `{type:"rcsi1-manual", v:1, peer:<peerId>, data:<RCSI1>}`
>   (пакеты внутри `data` — `P2pSignalCodec`, магия `RCSI1`); при приёме `peer`
>   передаётся в `receiveCustomSignal` как отправитель. В диалоге «ICE-код» есть
>   поле `peerId` для инициации с нуля, «Обновить мой код», «Скопировать»,
>   «Принять код» и автообновление кода раз в 0,5 с.
> - Системные параметры `collab.natMode` (`off`/`auto`, дефолт `off`) и
>   `collab.stunServers` (дефолт `""` — скрытых внешних STUN нет) зарегистрированы,
>   переключаются вживую без рестарта транспорта; P2P-listen сокет GNS включается
>   в `auto` и удаляется маппинг в `off`. `parseAddress` принимает `p2p:<peerId>`,
>   `[IPv6]:port` и доменное имя (`QHostInfo::lookupHost`).
> - UI `collab-network`: группа «Доступ из интернета (NAT / ICE)»
>   (`CollabNetworkNatMode`, `CollabNetworkNatStatus` с `QSizePolicy::Ignored` и
>   `wordWrap`, кнопки `CollabNetworkNatRefresh`, `CollabNetworkNatCopyEndpoint`,
>   `CollabNetworkManualCode`); переменные `nat.*` публикуются в контексте
>   документа; команда `collab-network action=nat[, mode=off|auto]` и статус в
>   `printStatus` работают.
> - Дополнение по итогам ручной проверки (2026-12-29):
>   - `collab.stunServers` используется не только GNS ICE, но и собственным
>     `StunClient` (`src/Libs/Net/nat/stun_client.*`, RFC 5389 `Binding Request`
>     → `XOR-MAPPED-ADDRESS`/`MAPPED-ADDRESS`, поддержка `stun:host:port` и DNS):
>     внешний `ip:port` по STUN опрашивается сразу при непустом списке STUN,
>     обновляется кнопкой «↻» и раз в 30 с и показывается в статусе, активируя
>     кнопку копирования даже без UPnP/NAT-PMP. Скрытых STUN по умолчанию нет.
>   - Ручной внешний адрес: параметр `collab.externalAddress`, поле «Вручную» в
>     группе «Доступ из интернета (NAT / ICE)» и `collab-network action=nat,
>     external=<host:port>` (`external=""` — сброс). Приоритет в
>     `externalEndpointText()`/`nat.endpoint`: ручной адрес → маппинг UPnP/NAT-PMP
>     → STUN-адрес. При сбое NAT-PMP теперь видна и исходная причина сбоя UPnP.
>   - UPnP надёжность: SSDP-сокет привязан к IPv4 (`AnyIPv4`), отправляется 3 серии
>     M-SEARCH (по 2 цели: `InternetGatewayDevice:1` и `WANIPConnection:1`) вместо
>     одного датаграммного запроса, `ssdpTimeoutMs` по умолчанию 2500 мс; шлюз
>     NAT-PMP ищется через `GetBestRoute2` к `8.8.8.8` с резервом по таблице
>     маршрутов `GetIpForwardTable`.
>   - Ручной диалог «ICE-код»: показывает «Мой peerId» с копированием, подробную
>     инструкцию и внутренний статус действий (`CollabManualDialogStatus`), не
>     затирает поле кода неизменным текстом и восстанавливает предыдущий режим
>     `manualSignaling` при закрытии (раньше режим ручного сигналинга оставался
>     включён после закрытия окна и перехватывал сигналы в `manualOutbox`).
>     Пустое поле «Мой код» при открытии — норма: GNS формирует сигнальные пакеты
>     только после «Начать к peerId» или после «Принять код» чужого пакета.
>   - Автотесты (`tests/net/test_net.cpp`, `tests/collab/test_collab_network.cpp`):
>   `testNat_ProtocolCodecs`, `testNat_SignalCodec`,
>   `testNat_UpnpMappingRetriesAndRemoves` (фейковый HTTP/SOAP роутер с 718 и
>   `DeletePortMapping`), `testNat_NatPmpMappingAndLeaseRemoval` (фейковый
>   `QUdpSocket` шлюз, проверка lifetime 0), `testGns_P2PCustomSignalingOverStreamRelay`
>   (два дочерних процесса `TestNet --gns-p2p-child` через чистый TCP-релей потока:
>   ICE custom signaling, рукопожатие `PeerConnection` и обмен ping/pong по каналу 0)
>   и `testNetwork_NatOptionsEnvelopeAndCommand`, а также `testStun_CodecAndClient`
>   и проверки ручного адреса и живого STUN в сервисе и виджете.
> - Отличия от исходного плана ниже: **PCP не реализован** (только UPnP IGD и
>   NAT-PMP — этого покрывает большинство домашних/провайдерских роутеров без
>   новых библиотек); внешние мини-библиотеки не подключались. В GNS
>   `P2P_STUN_ServerList` задаёт только STUN, а TURN требует отдельных опций
>   `P2P_TURN_ServerList`/`UserList`/`PassList` и флага ICE `Relay` — в шаге 19
>   они не подключались. Поэтому при симметричном NAT / CGNAT, когда ICE без TURN
>   не пробивается, резервом остаются явный TCP-релей
>   (`RelayServer`/`RelayTransport`) или ручной проброс порта.
>   Кнопка «Скопировать приглашение» с токеном и колонка типа пути
>   `direct`/`p2p-ice` (`k_nSteamNetworkingConnectionInfoFlags_Relayed`) не делались.
>   Ниже сохранена исходная спецификация шага; не закрытые вручную пункты — полевой
>   стенд 1–3 (между двумя разными сетями, например Wi-Fi провайдера и мобильный
>   интернет, с проверкой правила Windows Firewall для UDP).

### Как это делает BitTorrent и где физический предел

«Без сервера, как в торренте» на практике означает не «магию без какой-либо
внешней инфраструктуры», а три разных механизма, которые торрент-клиенты
комбинируют и ни один из которых не требует **нашего** облачного сервера:

1. **Проброс порта на домашнем/Wi-Fi роутере без ручного входа в админку** —
   UPnP IGD и NAT-PMP/PCP. Торрент-клиент просит роутер открыть внешний порт
   на свой внутренний `ip:port`, узнаёт внешний адрес и принимает входящие
   соединения напрямую. Работает без интернета-сервисов вообще.
2. **Пробивание NAT («hole punching») для P2P-соединения, когда входящий порт
   не открыт.** Одновременный исходящий UDP-обмен к одному и тому же внешнему
   адресу открывает трансляцию в NAT. Но сторонам заранее нужно узнать **свой
   внешний IP:порт** (STUN или сообщение от уже подключённого пира) и
   **обменяться кандидатами одновременно** (канал встречи/сигналинга). У
   торрента роль встречи играют трекер, DHT (децентрализованная таблица, но с
   публичными bootstrap-узлами для входа в неё) и PEX (обмен пирами через
   уже соединённых соседей). Поэтому «совсем без точки встречи при двух NAT»
   невозможно — но точкой встречи может быть **не сервер**, а уже соединённый
   общий пир или ручной короткий код, переданный через мессенджер.
3. **Релей для непробиваемых пар NAT** (симметричный NAT у обоих, жёсткий
   CGNAT, запрещённый исходящий UDP на нестандартные порты). У торрента это
   uTP-ретрансляции/другие пиры либо просто невозможность связаться с частью
   роя. Без каких-либо релей-ресурсов (чужого пира с хорошим каналом, своего
   TURN или своей VPS) симметричный NAT + CGNAT физически не обходится.

### Сравнение вариантов без нашего обязательного сервиса

| Вариант | Нужен сервис? | Работает за Wi-Fi AP провайдера | Двойной NAT / CGNAT | Симметричный NAT | Сложность | Итог для нас |
|---|---|---|---|---|---|---|
| **UPnP IGD** (SSDP + SOAP `AddPortMapping` на роутере) | Нет | Да, если у шлюза публичный WAN IP и UPnP включён | Только маппинг на локальном AP; при провайдерском CGNAT внешний IP не совпадёт | Да, маппинг входящий | Низкая–средняя (`miniupnpc` из vcpkg или Qt-клиент) | **Вариант № 1 (первый этап)** — ровно механизм торрент-клиентов |
| **NAT-PMP / PCP** (UDP 5351 на шлюз, RFC 6886 / RFC 6887) | Нет | Да, если роутер поддерживает (меньше роутеров, чем UPnP, зато быстрее и без HTTP/SOAP) | Аналогично UPnP | Да | Низкая | Второй локальный маппер после UPnP (или параллельная проба); PCP заодно умеет IPv6 firewall pinhole |
| **Прямой IPv6 + firewall** | Нет | Если провайдер выдаёт IPv6 | Не нужен IPv4 NAT вообще | Не нужен | Низкая | Проверять параллельно: GNS `ConnectByIPAddress` IPv6 уже умеет, надо проверить listen IPv6, `parseAddress` и firewall |
| **Нативный ICE GNS + custom signaling через взаимного пира или текущую сессию** | Нет своего сервера (нужен общий пир или уже открытая сессия) | Да, если NAT не симметричный жёстко | Часто да | Зависит от типа NAT; на симметричном может не пробить | Средняя–высокая (адаптер custom signaling + доработка `GnsRuntime`) | **Вариант № 2 — «как торрент без своего трекера»**: ICE из GNS уже собран, встреча через общих пиров |
| **Ручной код встречи (offer/answer строка через мессенджер)** | Нет вообще | Да, если NAT пробивается | Иногда | Иногда | Средняя (обёртка кодирования списка сигнальных кадров) | Полезный serverless-резерв без единого внешнего узла, но требует ручного обмена 1–2 строками |
| **Настройка публичного/своего STUN (`P2P_STUN_ServerList`)** | Публичный stateless STUN (без аккаунта, короткий UDP-запрос) или свой `stun` на VPS | Помогает узнать внешний `ip:port` и тип NAT | Не заменяет hole punching | Не гарантирует | Низкая | Дополнение к ICE и диагностике; не отдельный транспорт и не постоянный сервис |
| **Релей данных через TURN пользователя или свой `Rendezvous`/`RelayServer` на своей машине** | Только опциональный сервер, развёрнутый самим пользователем/доверенным лицом | Да | Да | Да, почти всегда | Средняя (серверный код частично есть: `Rendezvous` TCP-релей; TURN требует `coturn` или сторонний сервер) | Опциональный честный fallback, не обязательный «наш сервис» |
| Valve SDR через `InitRelayNetworkAccess()` / голый `ConnectP2P` | Предполагает закрытую инфраструктуру Steam | Ненадёжно/недоступно в standalone | — | — | Не работает вне Steam без custom signaling | **Не выбирать**: SDR закрыт и в open-source сборке отсутствует, `ConnectP2P` без signaling не работает |

Дополнительно не рекомендуем писать свой сырой UDP punch поверх нового
UDP-сокета в обход ICE GNS: в GNS уже скомпилирован его собственный нативный
ICE-клиент (`ENABLE_ICE`/`ice` в `vcpkg.json`), который умеет host/srflx
кандидаты, приоритеты маршрутов, проверку связности и удержание NAT-сессий
(`README_P2P.md` GameNetworkingSockets). Наша задача — дать ему signaling и
STUN/endpoint-информацию, а не дублировать протокол.

### Рекомендуемая стратегия — 4 подэтапа (шаг 19)

Все маппинги и интернет-объявления управляются отдельно от `collab.discovery`
(LAN-маяк) и выключены по умолчанию: сеть выключена по умолчанию, а включение
сети само по себе не должно автоматически открывать порт наружу без явной
политики пользователя. Вводим системный параметр `collab.natMode`
(Enum `off`/`auto`, **дефолт `off`**) и `collab.stunServers` (Text — список
STUN `host:port` через запятую; дефолт определяется вопросом 18.2, пустой
список безопасен по приватности).

#### 19.1. Маппинг порта на роутере: UPnP IGD + NAT-PMP (и PCP)

- Новый модуль `src/Libs/Net/nat/` (`nat_port_mapper.h/.cpp` — фасад и
  `INatPortMapper`, реализации рядом или в этом же pimpl):
  - структура `NatMappingInfo { bool mapped = false; QString method; QHostAddress gateway; QHostAddress externalAddress; quint16 externalPort = 0; quint16 internalPort = 0; int leaseSeconds = 0; qint64 expiresAtMs = 0; QString error; }`;
  - интерфейс `INatPortMapper` с асинхронными методами (или QObject-джобами с
    сигналами `mappingChanged`) `ensureMapping(internalPort, leaseSeconds)` и
    `removeMapping()` — никаких синхронных блокирующих HTTP-запросов в
    GUI-потоке;
  - фасад пробует: **UPnP IGD → NAT-PMP** (PCP — по желанию расширения, если
    NAT-PMP отвечает неподдержкой или для IPv6 pinhole).
- Зависимости (правило AGENTS — предпочитать vcpkg):
  - первым действием проверить в текущем pinned baseline vcpkg порты
    `miniupnpc` (и при необходимости `libnatpmp` — отдельных портов или
    библиотека уже внутри `miniupnpc`) и добавить их в `vcpkg.json` +
    `find_package`/target link в `src/Libs/Net/CMakeLists.txt`; публичные
    заголовки miniupnpc/libnatpmp держать **только в `.cpp`** (pimpl/обёртка
    `Libs/Net`), чтобы не тащить C-заголовки и лишние сетевые блокировки
    потребителей `Libs/Net`;
  - вызовы `miniupnpc`/`libnatpmp` синхронные — выполнять в рабочем потоке
    (`QtConcurrent::run` или собственный worker QObject в потоке) с жёсткими
    таймаутами discovery (1–2 с, повтор 2–3 раза) и возвратом результата в
    поток владельца; ни один `QObject` UI не трогается из worker-потока;
  - альтернатива без новых зависимостей (если порты недоступны/не собираются):
    собственный клиент на Qt + WinAPI (`iphlpapi.h` `GetBestRoute2` для
    default gateway, `QUdpSocket` SSDP `239.255.255.250:1900`, SOAP XML через
    `QXmlStreamReader`/`QXmlStreamWriter` и `QNetworkAccessManager`), спрятанный
    за тем же `INatPortMapper`. Это хорошо тестируется инжекцией транспорта.
- Логика маппинга:
  - внутренний порт — фактический `network->localPort()` GNS (не старый
    `collab.listenPort`, если он был `0` или заменён эфемерным из-за занятости);
    протокол — **UDP** (GNS `CreateListenSocketIP` — UDP; TCP-релей к нему не
    относится). При перезапуске транспорта с новым `localPort()` старый
    маппинг сначала удалить/перенести, затем создать новый;
  - внешний порт по умолчанию пытаемся равным внутреннему (или случайному в
    `49152–65000`); на `ConflictInMappingEntry`/занятом порте — несколько
    попыток со случайным портом; на занятости маппинга другим устройством в
    локальной сети выбираем другой внешний порт, не трогая чужой маппинг
    (удалять через `DeletePortMapping` можно только собственный маппинг,
    созданный этим узлом — запоминать `(externalPort, method)`);
  - срок аренды `leaseSeconds` — например 3600 с (не «бесконечный»), таймер
    продления на `leaseSeconds / 2`; при ошибке продления — повторная полная
    проба и переход в статус ошибки/недоступности с текстом;
  - `CollabNetworkService::Private::stopTransport()` (и `~CollabNetworkService`)
    инициирует снятие маппинга (`removeMapping`) **до или параллельно** закрытию
    транспорта, чтобы выключение сети не оставляло открытый порт на роутере;
    таймер продления останавливается сразу (сейчас таймеры транспорта живут
    внутри `GnsPeerTransport` — менеджер маппинга хранится в `CollabNetworkService`
    и останавливается вместе с сетью);
  - внешний IP — из `GetExternalIPAddress` (UPnP) или ответа NAT-PMP (для
    NAT-PMP поле external IP приходит в ответе на маппинг, и отдельный запрос
    public address op 0 уточняет его). Этот публичный адрес **не требует STUN**
    в простом случае одного NAT.
- Детект двойного NAT / CGNAT:
  - проверяем WAN IP шлюза на частные диапазоны (`10/8`, `172.16/12`,
    `192.168/16`, CGNAT `100.64/10`, link-local `169.254/16`);
  - сверяем WAN IP с внешним адресом, который видит нас уже подключённый
    внешний пир (через `m_addrRemote` этой сессии — см. 19.2) или с ответом
    настроенного STUN (если список задан и ответил). Для корректной проверки
    «увидит ли нас интернет» важно, чтобы пир сравнивал адрес, откуда пришло
    наше UDP-обращение, с нашим mapped `externalPort` (или шёл отдельный
    probe-пакет к пиру с нашего GNS-сокета — известный приём проверки того,
    какой внешний порт реально открыт снаружи: отправляем probe с нашего
    listen-сокета к доверенному внешнему узлу, он сообщает увиденный `ip:port`,
    и мы сравниваем его с mapped `externalPort`). Если порты/адреса не
    совпадают или WAN IP приватный — статус `double-nat` / `cgnat`, честная
    подсказка в UI и переход к ICE (19.3), а не показ ложного «доступен».
- IPv6 (параллельная быстрая ветка):
  - проверить тестом поведение `address.Clear()` в `GnsPeerTransport::start`
    (слушает ли `CreateListenSocketIP` IPv4 только или dual-stack IPv6) и при
    необходимости явно слушать IPv6 `::` или второй listen socket с
    регистрацией в `GnsRuntime` (учесть инвариант одного `listenSocket` в
    текущем классе — если слушаем два сокета, `GnsPeerTransport` расширяется
    аккуратно с одним `LanDiscovery` по IPv4);
  - поправить `parseAddress` в `collab_network_service.cpp` для IPv6 в
    квадратных скобках `[2001:db8::1]:12345` и для DNS-имён `host:port`
    (резолв через `QHostInfo` до вызова `transport->connectTo` — для GNS нужен
    готовый IP);
  - для IPv6 проверить Windows Firewall и, если поддерживается, PCP NAT-PMP/PCP
    для открытия входящего доступа на шлюзе.

#### 19.2. Адресная информация сессии и наблюдение внешнего адреса

- В `PeerSessionInfo` добавить `QHostAddress address` и `quint16 port`
  (удалённый адрес и порт, увиденные транспортом для этого пира): заполнять в
  `PeerConnection::session()`/`GnsPeerTransport::peers()` через
  `SteamNetworkingSockets()->GetConnectionInfo` (`m_addrRemote` — конвертация
  `SteamNetworkingIPAddr` в `QHostAddress` + порт). Это же поле нужно шагу 18
  для сопоставления `acceptInvite` по адресу — реализовать **один раз**, в том
  шаге, который пойдёт раньше, и переиспользовать.
- Опциональное лёгкое control-сообщение `endpoint-observe` (запрос/ответ):
  пир по запросу возвращает наблюдаемый им внешний адрес запросившего. Для
  безопасности ответ считается подсказкой о маршруте, а не идентичностью —
  личность и так подтверждена рукопожатием/E2E. Используется для диагностики
  типа NAT и сверки CGNAT; для входящего сервера с UPnP авторитетен именно
  mapped внешний порт.

#### 19.3. GNS ICE через `ConnectP2PCustomSignaling` (без Steam и без своего сервера)

- **Конфигурация ICE/STUN на соединение:**
  - в параметрах создания P2P-подключения (`SteamNetworkingConfigValue_t`
    массив в `pOptions` для `ConnectP2PCustomSignaling` и конфигурации
    входящего listen/P2P, где поддерживается) задавать:
    `k_ESteamNetworkingConfig_P2P_STUN_ServerList` = `collab.stunServers`
    (сейчас в GNS дефолт `""` — без этой настройки srflx не работает);
    `k_ESteamNetworkingConfig_P2P_Transport_ICE_Enable` — битмаска
    `Public | Private` (`4 | 2 = 6`), если TURN не задан (не включать
    `Relay` без настроенных `P2P_TURN_*`), и `All` — только если пользователь
    явно задал `P2P_TURN_ServerList`/`UserList`/`PassList`;
  - `InitRelayNetworkAccess()` в `GnsRuntime` больше не считать источником
    fallback для standalone — оставить вызов безвредным или убрать ложное
    ожидание SDR из комментариев, логов и статуса доступности.
- **Новые файлы в `src/Libs/Net/gns/`:**
  - `gns_custom_signaling.h/.cpp` — реализации
    `ISteamNetworkingConnectionSignaling` (`SendSignal`, `Release`) и
    `ISteamNetworkingSignalingRecvContext` (`OnConnectRequest`,
    `SendRejectionReply` — проверить точный список чисто виртуальных методов
    по установленному заголовку `steamnetworkingcustomsignaling.h`);
  - требования заголовка GNS строгие: методы signaling могут вызываться **из
    чужого потока** и до возврата из `ConnectP2PCustomSignaling`. Поэтому
    `SendSignal` обязан быть потокобезопасным и быстро ставить QByteArray-копию
    кадра в очередь, а фактическая отправка в Qt/транспорт и вызов
    `ReceivedP2PCustomSignal` выполняются в потоке владельца GNS через
    `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`. Владение объектом
    строго по контракту `Release()` GNS, без двойного удаления и без
    использования `this` после `Release` внутри вызова GNS.
- **Каналы встречи (сигналинга) без нашего сервера** — сообщение верхнего
  уровня `p2p-signal` на control-канале (или внутри `Libs/Net` поверх прямого
  `IPeerChannel`, если signaling используется до `CollabHostService` — выбрать
  размещение по зависимостям: сам GNS signaling удобно маршрутизировать через
  `CollabNetworkService` control-сообщения, потому что там уже есть E2E и
  `peerId` пиров; `Libs/Net` предоставляет только примитив отправки сигнала
  заданному `PeerId` и приём callback):
  1. **Взаимный пир («друг-посредник», декентрализованный PEX/трекер):**
     узлы A и B оба уже соединены с узлом R (например, R — взаимный друг в LAN
     или по открытому адресу, или узел уже состоит в общей комнате).
     `p2p-signal { from, to, sessionNonce, payload }` летит A → R по
     существующему E2E control-каналу, R проверяет лимит размера (несколько
     КиБ, до ~16 КиБ на кадр; потолок channel 0 — 64 КиБ с учётом E2E-обёртки),
     TTL прыжков `1` (не дальше одного посредника — защита от петель и DDoS),
     отсутствие `to == R` и приёмлемую частоту пакетов от одного `from`, и
     пересылает B (где `network->send` снова запечатывает сообщение для B E2E —
     R видит только служебный конверт пересылки, если маршрутизация доверенная,
     либо слепой контейнер — в v1 допустимо видеть ICE-кандидаты доверенному
     другу, отметить это явно). Если R = будущий/текущий сервер — это его
     штатная роль, отдельного сервиса не поднимается.
  2. **Прямая существующая сессия:** если A и B уже связаны (например, через
     медленный публичный/гостевой вход или `RelayServer`), сигнальные кадры
     идут напрямую между ними без `R` и помогают перейти на прямой ICE-маршрут
     (или стабилизировать сессию, если прямой путь уже есть).
  3. **Ручной код встречи (serverless fallback без посредника вообще):**
     компактный base64url-блок `RCSI1` с `sessionNonce`, `peerId`, списком
     накопленных signaling-датаграмм (с разделителями длин). Пользователь
     вставляет «код приглашения к соединению» в диалог и копирует ответный код.
     Поскольку GNS шлёт серию сигналов асинхронно и допускает потери, код
     содержит дельту новых датаграмм по `sessionNonce` (можно обновлять код
     кнопкой или автоматически копировать обновлённый пакет после короткого
     окна тишины ~300 мс). Это гарантированно работает без сети встречи, если
     сам NAT пробивается, хотя и требует 2–4 ручных пересылок при живом ICE.
- **Приём входящих custom-signaling соединений в GNS-адаптере (главная
  доработка `GnsRuntime`/`GnsPeerTransport`):**
  - `SteamNetworkingSockets()->ConnectP2PCustomSignaling(signaling, identity, virtualPort, options)`
    возвращает `HSteamNetConnection` сразу. Создаём `GnsPeerLink` +
    `PeerConnection` (как в `GnsPeerTransport::connectTo`), регистрируем link
    в `GnsRuntime::registerLink` и `connections`/`pending` транспорта до первого
    `RunCallbacks` (колбеки идут из `GnsRuntime::poll` по таймеру, поэтому
    синхронная регистрация успевает до `Connected`); `PeerConnection` затем
    запускает стандартный `startInitiator` и штатное `Hello`/каналы/E2E.
  - На принимающей стороне `ReceivedP2PCustomSignal` вызывает
    `ISteamNetworkingSignalingRecvContext::OnConnectRequest(hConn, identityPeer, virtualPort)`.
    Наш контекст проверяет `running`, лимит `maxPeers` (общий для всех типов
    подключений: `connections.size() + pending.size() < config.maxPeers`) и
    вызывает `SteamNetworkingSockets()->AcceptConnection(hConn)` **до**
    возврата `signaling` из `OnConnectRequest` (требование комментария
    заголовка `isteamnetworkingsockets.h`), а также сразу регистрирует `hConn`
    в `GnsRuntime` и транспорте-получателе как входящую custom-сессию с
    `GnsPeerLink`, чтобы при переходе в `Connected` сработал штатный
    `createIncoming`/handshake responder.
  - Сейчас `GnsRuntime::handleStatus` опирается на `m_hListenSocket` из
    `listeners` (`Connecting` без listen socket игнорируется, на `Connected`
    транспорт ищется по `m_hListenSocket`). У custom-signaling входящего
    соединения `m_hListenSocket` может быть невалидным (`CreateListenSocketP2P`
    здесь не является обязательным транспортом приёма — приём идёт через
    `OnConnectRequest`). Поэтому добавляем в `GnsRuntime` карту принадлежности
    custom-коннекций конкретному `GnsPeerTransport` (или регистрируем их в
    `pending` и проверяем `links`/`pendingByConnection` в `handleStatus` перед
    обращением к `m_hListenSocket`), чтобы ни входящие, ни исходящие
    custom-коннекции не терялись на статусах `Connecting`/`Connected`/
    `ClosedByPeer`/`ProblemDetectedLocally`.
  - В `GnsPeerTransport::connectTo` добавить ветку подключения по `peerId` без
    IP-адреса через custom signaling (когда задан канал сигналинга), сохранив
    приоритет прямого `host:port` (`ConnectByIPAddress`), как сейчас. Поле
    `PeerInfo` можно дополнить опциональным режимом подключения или
    `TransportConfig` — выбрать путь, где `GnsPeerTransport` не знает о
    `CollabHostService`, а только получает интерфейс транспорта сигналинга
    (callback send-to-`PeerId` и входящие сигналы от `CollabNetworkService`),
    чтобы `Libs/Net` не зависела от `Content/CollabModule` (инвариант слоёв!).
- **`CollabNetworkService`:** прокидывает control-сообщения `p2p-signal`
  между транспортным signaling-мостом и пирами (используя уже существующий
  `network->send(peer, kControlChannel, ...)` с E2E, когда сессия к посреднику
  поднята; для ручного кода обмена отправку через сеть делает пользователь).
  На уровне `CollabHostService` после установки `GnsPeerLink` всё остальное
  (карточка, роли, каталог, `serviceId`, E2E, комнаты) идёт без изменений.

#### 19.4. Честный fallback релея данных (опциональный, не наш облачный сервис)

Когда ни маппинг, ни ICE не дали прямого маршрута:
- **Вариант A — свой TURN пользователя:** пользователь задаёт `P2P_TURN_*`
  (свой `coturn` на домашней/арендованной машине) — ICE сам включает
  relay-кандидаты (маску `ICE_Enable` расширяем флагом `Relay` только при
  непустом TURN-списке). Стандартно и независимо от нашего кода.
- **Вариант B — уже написанный TCP `Rendezvous.exe` (`RelayServer` + `RelayTransport`):**
  пользователь запускает `Rendezvous.exe` на своей машине с публичным адресом.
  Проблема интеграции: сейчас `CollabNetworkService` держит один транспорт
  (`GnsPeerTransport`), а `RelayTransport` — отдельный `IPeerTransport` со
  своими `relayAddress/relayPort`, причём комментарии предупреждают, что TCP
  поток надёжный и без TLS (app-level E2E закрывает содержимое, но канал 7
  Unreliable поверх него станет надёжным и получит head-of-line blocking).
  Поэтому для `CollabNetworkService` использовать его только как явный
  «режим подключения через релей» на стороне клиента (отдельный выбор при
  ручном подключении: `relay host:port` + `peer` целевого сервера, если сервер
  тоже подключён к тому же релею — требуется мультиплексор/композитный
  транспорт, которого сейчас нет), **либо не включать в обязательный MVP шага
  19** и честно оставить TURN как основной путь релея данных. Решение для MVP:
  **не строить композитный мульти-транспорт в этом шаге** — сделать релей
  сигналов через взаимого пира (19.3, дёшево и работает) + прямой ICE + UPnP/
  NAT-PMP/IPv6, а для крайних случаев документировать и поддержать настройку
  своего TURN; `Rendezvous` оставить отдельной существующей утилитой. Это
  избавляет шаг 19 от расползания архитектуры.

### UI, переменные и приглашения в `collab-network`

- В `collab-network` вкладка «Сеть» (или отдельная группа «Доступ из
  интернета» под формой состояния): комбобокс режима `collab.natMode`
  («Выключено» / «Автоматически: UPnP → NAT-PMP → P2P ICE»), статус маппинга,
  внешний `ip:port` (только если пользователь включил маппинг), пометка о
  двойном NAT/CGNAT, кнопки «Обновить маппинг», «Скопировать внешний адрес»
  и «Скопировать приглашение для подключения» (текст с `host:port`,
  `peerId` сервера и при необходимости токеном приглашения — в токене или
  ссылке не смешивать поля без явного формата). Кнопка «Проверить доступ» —
  запускает проверку соединения с внешним контрольным узлом, если он задан
  пользователем (не захардкоживать скрытый сервер RedComplex).
- Во вкладке «Рядом»/диагностике и в `PeerSessionInfo` отображать/показывать
  тип пути соединения (`direct` / `p2p-ice` / `relayed` по флагу
  `k_nSteamNetworkingConnectionInfoFlags_Relayed` из `SteamNetConnectionInfo_t`
  и `m_addrRemote`).
- Системные параметры `collab.natMode` (Enum, default `off`) и
  `collab.stunServers` (Text) регистрируются в `registerCollabSystemOptions`,
  поэтому автоматически попадают в глобальный контекст и `options.yaml`.
- Команда `collab-network`:
  - `action=nat` (статус маппинга, NAT-тип, внешний адрес, активный путь)
    и `action=nat-mode, value=off|auto` (или единый `action=discovery` стиля
    `action=nat, mode=...` — выбрать `action=nat` со статусом по умолчанию и
    `mode=...` для смены, обновить `help()`);
  - `parseAddress` — IPv6 `[addr]:port` и DNS-имена через `QHostInfo`.

### Тесты и критерий готовности

- Модульные тесты маппинга (`TestNet` или `TestCollabNetwork` — логика
  `Libs/Net` тестируется в `TestNet` без Qt Widgets):
  - через инжектируемый `INatPortMapper`/транспорт ответов проверить разбор
    SSDP-ответа (включая относительный/абсолютный `LOCATION` и `WANPPPConnection`),
    формирование SOAP `AddPortMapping`/`DeletePortMapping` (UDP, правильный
    `controlURL`), код ошибки конфликта внешнего порта (повтор с другим
    внешним портом без удаления чужого маппинга), пакеты NAT-PMP op 0/op 2,
    продление аренды по таймеру и удаление маппинга при выключении сети;
  - детект CGNAT/double-NAT на тестовых адресах `100.64.x.x` и `192.168.x.x`
    при внешнем наблюдаемом публичном IP;
  - `parseAddress` для `1.2.3.4:5000`, `[2001:db8::1]:5000` и домена;
  - `PeerSessionInfo.address/port` заполняются в GNS-сессии на localhost.
- Модульные/интеграционные тесты custom signaling (`TestNet` с двумя процессами
  или двумя независимыми transport-контекстами — помним, что `GnsRuntime`
  singleton на процесс с одной фиксированной `identity` при первом init! Это
  важное ограничение: `GnsRuntime` держит одну `localIdentity` на весь процесс,
  поэтому тест двух разных `peerId` через GNS custom signaling надо запускать
  **в двух отдельных процессах** (helper exe или `TestNet` child-process
  режим, как делают для GNS P2P тестов с разными ключами) либо проверять на
  двух процессах вручную, а unit-логику `SendSignal`/очередей тестировать на
  одном экземпляре без коллизии идентичности):
  - проверить, что `GnsRuntime` корректно принимает и регистрирует входящий
    custom-signaling `hConn` (не отбрасывает его из-за пустого `m_hListenSocket`),
    проходит рукопожатие `Hello`/`HelloAck` и E2E, открывает каналы и
    отклоняет лишнее соединение по `maxPeers`;
  - проверить потокобезопасную доставку `SendSignal` из фонового потока и
    отсутствие утечек/двойного free при разрыве в середине signaling.
- Ручной полевой стенд (обязателен для закрытия шага, не автотест):
  1. Узел S на Wi-Fi точке доступа провайдера (`collab.discovery=false`),
     включён `collab.natMode=auto` → маппинг найден, внешний адрес показан;
     клиент C на мобильном интернете другого оператора подключается по
     внешнему `host:port` и получает снапшот комнаты (при включённом
     международном/входящем доступе Windows Firewall).
  2. Выключение сети на S → порт на роутере закрыт/маппинг удалён (проверка
     `GetSpecificPortMappingEntry` и недоступностью с C). Повторное включение
     → маппинг восстановлен, текущие сессии не ломаются.
  3. На роутере S выключен UPnP/NAT-PMP, но задан `collab.stunServers` →
     подключение через ICE custom signaling (сигнал через взаимного пира
     R или ручной код `RCSI1`) устанавливается напрямую, если NAT допускает;
     в статусе видно `direct`/`p2p-ice`, а не ложный «публичный порт».

## 25. Шаг 20. Права карточек, presence и оверлей на доске (доводка шагов 6–8)

> **Статус на 2026-12-29: реализовано в коде, покрыто автотестами.** Сделанные решения
> и уточнения к спецификации ниже:
> - Добавлен отдельный ключ `board.card.delete` (bool, дефолт `deny`, `itemScoped`)
>   в `DocumentRights::whiteboardDeclarations()` — удаление не использует общий
>   edit-ключ. Правило для карточек-заголовков зафиксировано явно: `title`/`caption`
>   покрываются `title.read`/`title.edit`, `content`/`text` — `content.read`/`content.edit`
>   (право на заголовок и на контент проверяются независимо).
> - Единый серверный предикат `canPeerPerformBoardOp` + `canPeerItemKey` и
>   `canPeerCreateKind` применены во всех путях: CRDT `replica-op` в `onMessage`
>   (атомарно одна операция до эмита сигнала; серверный `boardState` снимок
>   обновляется сразу, даже без открытого окна документа на headless-хосте),
>   legacy `board-upsert`/`board-remove` над старыми фигурами `WhiteboardReplica`
>   (`CollabShape` штрихи/фигуры, которые не содержат текста карточек `boardState`):
>   разрешаются также при наличии `board.card.content.edit` или `board.line.edit`
>   (обратная совместимость редакторов штрихов), иначе проверяют `board.card.create`
>   по виду / `board.card.delete` (remove) и входящий `board-state` (дифф-валидация по
>   добавлениям/удалениям/изменениям с атомарным отказом; у гостя `board-state`
>   принимается только от `hostPeer`). Каждый отказ инкрементирует
>   `redcomplex.collab.denied`, отправляет `access-denied` и пишет `recordAudit`
>   без содержимого карточки.
> - Проекция по правам чтения (`projectBoardStateForPeer`/`projectBoardItemForPeer`)
>   удаляет запрещённые поля из JSON и добавляет `restricted: ["content", "title"]`
>   до отправки. Применяется в персональном `sendBoardState` (с монотонным
>   персональным счётчиком ревизии `personalBoardRevisions`, чтобы
>   `BoardReplica::applyRemote` не отбрасывал новую проекцию при равной ревизии),
>   в пересылке `board-state` между пирами и в ретрансляции CRDT-операций
>   (`relayBoardReplicaOperation` проецирует `item` в операции `add` по
>   получателю; `move`/`remove`/`connection-*` не несут текста карточки).
>   `CollabWhiteboardDocument` больше не ретранслирует CRDT-операции сам.
> - На гостевой доске `storage` к `storageRef` сервиса не привязывается,
>   автосохранение не запускается, `saveCurrent()`/`save()`/`closeEvent` на
>   не-хосте не пишут сервисный `storageRef`. Карточки из `maskedContentItems`
>   исключаются из `add`-диффов и `order` — локальная маска никогда не уходит
>   обратно как «пользователь очистил текст». По `accessChanged` (`access-updated`)
>   клиент сразу переприменяет права, при потере `board.view` очищает локальную
>   модель доски, сервер шлёт свежие персональные проекции `board-state`.
> - `BoardView`: добавлены `setReadOnly` (панорама правой кнопкой, колесо, зум и
>   локальное выделение работают; `WA_TransparentForMouseEvents` снят, фокус
>   `StrongFocus`, инструменты `ToolBox` не получают левые клики и редакторы/меню/
>   горячие клавиши заблокированы) и `setItemEditPredicate` (перевод в `applyRights`
>   конкретных `board.card.*` ключей с item-переопределениями через исправленный
>   `CollabHostService::canBoardCard`, который на госте читает `guestRights`).
>   `syncSelectionLocks` не шлёт `lock-request` без конкретного права редактирования
>   на элемент; сервер `lock-request` проверяет переданный `key` намерения либо
>   набор конкретных ключей `board.card.*` (не общий `editKey`).
> - Оверлей `CollabPresenceOverlay` создаётся для сервисной доски поверх `BoardView`,
>   геометрия синхронизируется по `Resize`/`Move`, `setTransform` вызывает
>   `view->toScreen`. Выбрана **полная мышиная прозрачность** оверлея
>   (`WA_TransparentForMouseEvents = true`), чтобы курсоры не перехватывали жесты
>   холста; оверлей не рисует собственный курсор и берёт `subject` через
>   `subjectForPeer(normalizePeerId(peerId))`. Переименование по подписи в таком
>   режиме не вызывается (псевдонимы задаются через `CollabNamesService`).
>   Отправка курсора — таймер `collab.presence.cursorHz` (зажат 5–30 Гц),
>   порог движения 2 экранных px, heartbeat ~1 с, `view` ≤ 1 Гц, только при
>   видимом документе и курсоре над холстом; ошибки `sendPresence` не логируются
>   в спаме. `collab.presence.showObservers` и `cursorHz` применяются живьём по
>   `variableChanged`. В JSON `peerId` — 32 hex (`normalizePeerId`), имя/цвет
>   по-прежнему очищаются; поле `peer` из JSON доверяется только в кадрах от
>   `hostPeer`, при прямом кадре от участника берётся транспортный `peer` сессии.
> - Автотесты: `testBoardRights_ItemPathsProjectionAndRevocation` (серверные
>   проверки всех путей, сырые байты `messageReceived` без `SECRET_ALPHA` и с
>   разрешённым контентом, `title.edit` vs `content.edit`, ключ блокировки,
>   отзыв/возврат `content.read`) и `testBoardRights_ReadOnlyBoardViewAndLivePresence`
>   (readOnly камера/отсутствие lock-request, оверлей, курсор Алисы у Боба,
>   канонический 32-hex `peerId`, псевдоним локально, защита от подмены `peer`
>   через прямой кадр от третьего пира, отзыв `board.view`).

Этот шаг закрывает дыры, найденные при ревизии: сервер проверяет общий ключ
редактирования вместо конкретного ключа действия над карточкой, снимок
отправляется без маскирования контента, `readOnly` отключает мышь целиком
(вместе с панорамой/зумом), а оверлей и отправка курсоров написаны, но не
подключены к сервисной доске.

### 1. Серверная проверка прав по операциям доски (два сетевых пути!)

В `CollabHostService` до сих пор сосуществуют **два** пути передачи правок:

1. Старые сообщения `board-upsert`/`board-remove` (ветка `isOperation` в
   `handleServiceMessage`, около строки 2440) — проверяют
   `canPeerEdit(peer, serviceId, documentId)` (общий `editKey` класса).
2. Новые CRDT/реплика-операции доски через `ReplicaOp` / `replicaOperationReceived`
   (обработка около строки 1584) — тоже проверяются общим `canPeerEdit`, а
   снимок/состояние доски передаётся через `board-state`/`setBoardState`.

Если закрыть только UI или только один путь, второй останется обходом прав.
Что делаем:

- Ввести единый серверный предикат
  `bool canPeerPerformBoardOp(const PeerId& peer, const QString& serviceId, const QString& documentId, const BoardOpDescriptor& op, QString* deniedKey)`:
  - из типа и payload операции определяется **конкретный ключ** из таблицы
    раздела 8.4 (`board.card.create` с проверкой нужного вида карточки в
    множестве значений `set`, `board.card.move`, `board.card.resize`,
    `board.card.title.edit`, `board.card.content.edit`, `board.connection.edit`,
    `board.line.edit`, `board.card.delete`/удаление — проверить соответствие
    объявленным в `Libs/Collab/access/document_rights.*` ключам; если для
    удаления карточки отдельного ключа нет — либо добавить объявление с
    согласованным дефолтом, либо явно связать с `board.card.content.edit` и
    задокументировать выбор, не оставлять удаление проверяемым «общим» правом);
  - идентификатор элемента `itemId` (`cardId`/`connectionId`) извлекается из
    операции и передаётся в `rightsForSubject(serviceId, subject, documentId, itemId)`;
    проверка идёт через существующий `allowedByRights(*rights, key, itemId)`,
    который учитывает `item:`-исключение;
  - исправить `Private::canPeerEditItem` (строка ~775): сейчас внутри он
    вычисляет `key = DocumentRights::editKey(...)` — общий ключ документа,
    игнорируя конкретное действие. Передавать в него проверяемый `key`
    параметром (или завести `canPeerItemKey(peer, serviceId, documentId, key, itemId)`
    и перевести на него и проверку прав карточки, и выдачу/продление
    блокировок, и `steal` с ключом `board.lock.steal`);
  - применить проверку **ко всем трём путям**: legacy `board-upsert/remove`,
    CRDT-операции `ReplicaOp` (каждую операцию в батче — одна запрещённая
    операция отвергается без применения, либо весь батч атомарно отклоняется
    с `access-denied` — выбрать атомарный отказ батча, чтобы порядок CRDT
    не ломался частичным применением) и `board-state` от клиента;
  - для `board-state` от гостя: не принимать LWW-снимок целиком как замену
    чужих карточек — ведущий рассылает авторитетный `board-state` снимок сам,
    а правки гостей идут операциями с правами. Если полный `board-state` от
    клиента нужен только как локальный кэш у отправителя, сервер его не
    применяет к чужому runtime (`hosting` принимает `board-state` только от
    уполномоченного ведущего или дифф-валидирует). Тест должен попытаться
    отправить поддельный `board-state` напрямую с чужой изменённой карточкой.
- Метрика `redcomplex.collab.denied` и запись отказа (без содержимого карточки)
  сохраняются на каждом серверном отказе.

### 2. Скрытие контента и заголовков по праву чтения на стороне сервера

Правило 8.5 («пиру уходят только его эффективные права и данные, которые ему
разрешено читать») нельзя выполнить отрисовкой поверх уже полученного JSON:

- Ввести проекцию сериализованного состояния доски для конкретного получателя:
  `QJsonObject projectBoardStateForSubject(const QJsonObject& state, const EffectiveRights& rights, const QString& serviceId, const QString& documentId)`:
  - если `board.view` не разрешён — состояние не отправляется (уже есть
    `canPeerView`);
  - для каждой карточки проверяется `canBoardCard`/проекция `EffectiveRights`
    по `board.card.content.read` (с учётом `item:<id>`) и
    `board.card.title.read`: запрещённый контент **удаляется из JSON или
    заменяется фиксированной заглушкой-маской до сериализации** (`content`
    не содержит исходных байт; удалить лучше, чтобы размер/схема поля не
    различались, а клиент помечал карточку флагом/признаком «нет права» —
    служебное поле `restricted: ["content"]`, не дающее обратной
    расшифровки); для карточек-заголовков учесть согласованное правило
    раздела 8.4 (заголовок карточки-заголовка покрывается title-правом);
  - применять проекцию в точках **индивидуальной отправки** (`sendBoardState(peer, ...)` —
    он уже получает конкретного `peer`, а не рассылает один буфер всем) и при
    формировании персонального `snapshot` при входе (`canPeerView` рядом);
  - операции изменения контента/заголовка, которые ведущий пересылает гостям
    (`fanout`/ретрансляция операций), тоже должны фильтроваться по получателю:
    пиру без `content.read` уходит операция с заменой содержимого на пустое/
    маску и флагом `restricted` (либо служебная операция `invalidate-item` с
    последующим персональным снимком этой карточки — проще второй вариант для
    сложных операций: пиру с ограничением не пересылается содержательная
    операция, а шлётся `board-item-refresh` без контента и персональный снимок
    замаскированной карточки; для операций `move` контент и не меняется, но
    операции с JSON карточки целиком должны чиститься от полей контента).
- На гостевой стороне:
  - не применять `board.card.*` маскированную карточку как «пользователь очистил
    текст и сохранил» (флаг `restricted` подавляет правку и локальную
    перезапись поля контента при merge CRDT);
  - убедиться, что `autosaveTimer`/`saveCurrent` гостевого окна не пишет
    замаскированное или полное чужое сервисное содержимое в общий `storageRef`
    и не заливает его обратно на сервер при автосохранении (сейчас
    `autosaveTimer` тикает при `d->storage && !d->restoring`; сервисная
    доска гостя не должна автосохранять серверный `storageRef` — запретить
    автосохранение в сервисный путь для гостя и проверить обычный `save()`).
- При смене политики (`accessChanged`/`broadcastAccess` → `access-updated`)
  ведущий пересылает каждому затронутому гостю **новый персональный снимок**
  (с учётом нового права), а не только новые права без данных — иначе уже
  полученный контент останется у гостя в памяти/JSON. Тест должен проверить и
  это: отозвали `content.read` → в следующем снимке контента нет, документ
  заменяет отображаемый контент маской; полный отзыв `board.view` убирает
  доступ к комнате.

### 3. Права в UI `CollabWhiteboardDocument` и панорама/зум наблюдателя

- Убрать `view->setAttribute(Qt::WA_TransparentForMouseEvents, readOnly)` из
  `Private::applyRights` (строки 869–872) — из-за него наблюдатель не может
  даже смотреть доску панорамой/зумом.
- Ввести явный режим «только чтение» в `BoardView` (или пропуск прав на
  действия через `BoardView`/инструменты `Libs/Board`, если там уже есть
  интерфейс): разрешены выбор для просмотра (без захвата блокировки),
  панорама, зум, открытие разрешённого просмотра карточки; запрещены
  создание/перемещение/изменение размера/редактирование/удаление карточек и
  связей, вставка и undo/redo чужих правок. Если дешевле и безопаснее на
  ближайший шаг — проверять `canBoardCard` в точках входа действий
  `CollabWhiteboardDocument` (`updateEditButtons`, контекстные меню,
  команды панели, обработчики `Board::changed` не должны пропускать локальную
  мутацию без права) **плюс** глотать попытки drag/resize/edit на уровне
  инструментов `BoardView`. Наличие серверной проверки из п.1 обязательно в
  любом случае — UI-запрет лишь удобство.
- `syncSelectionLocks()` вызывать только если у пользователя есть хотя бы
  одно право редактирования (иначе простой клик/выделение наблюдателем шлёт
  `lock-request`, получает отказ и спамит `lockDenied`/журнал). Для ключа
  запрашиваемой блокировки использовать ключ конкретного намерения (например
  `board.card.move`/`content.edit`), а не общий edit key.
- Для виджета доски при `!canBoardCard(..., itemId, ...)` блокировать
  пункты контекстного меню и ручки resize конкретной карточки (через
  существующие механизмы `BoardView` или минимальный callback-предикат
  `isItemEditable` в `BoardView` — публичный контракт `Libs/Board` меняется
  аккуратно и документируется в `docs/board/README.md`).
- Клиентская фильтрация presence-получателей на сервере уже проверяет
  `canPeerView` и AOI (`relayPresence`) — оставить.

### 4. Подключение presence-курсоров и `CollabPresenceOverlay`

- **Монтирование оверлея:** в `CollabWhiteboardDocument` (только для сервисной
  доски `!d->collabServiceId.isEmpty()`, для локальной оверлей не нужен)
  создать по точной сигнатуре из `collab_presence_overlay.h`:
  `new CollabPresenceOverlay(d->collabHost, d->collabHost->names(), d->collabServiceId, d->collabDocumentId, parent)`
  поверх viewport `BoardView` (`parent` = viewport или окно с корректной
  геометрией поверх `view`, затем `raise()`; чтобы не мешать рисованию и
  перетаскиванию, решить поведение мыши явно — сам оверлей получает клик
  только на подписи курсора, остальную область пропускает: проверить
  `mousePressEvent` в `collab_presence_overlay.cpp:257`, если он не проверяет
  попадание по подписи, добавить проверку и `WA_TransparentForMouseEvents`
  для пустых мест или установку событий только под подписями).
  - Синхронизировать `setGeometry` оверлея с viewport `BoardView` (через
    `eventFilter` `Resize`/`Move`) и `setTransform(std::function<QPointF(const QPointF&)>)`
    оверлея (метод принимает именно функцию перевода координат документа в
    экранные координаты виджета, не матрицу — передать лямбду, вызывающую
    конвертер координат `BoardView`); пересчитывать лямбду/преобразование
    при панораме и зуме.
  - Обновлять данные по сигналу `CollabHostService::presenceChanged(serviceId, documentId)`
    и периодически (например раз в 250 мс, только пока вкладка видима) для
    интерполяции и затухания по TTL (`collab_presence_overlay` уже делает
    `refresh()` — проверить наличие своего таймера в конструкторе, чтобы не
    плодить лишние). Подпись — через `CollabNamesService` (в оверлее уже
    заложено, проверить `displayName` по `user:<hash>`/`peer:<id>` с
    каноническим `PeerId` из п.5 ниже).
  - Показ курсоров наблюдателей — из глобальной переменной
    `collab.presence.showObservers` (`setShowObservers`), изменение переменной
    применяется на лету через `variableChanged` глобального контекста.
- **Отправка своих курсоров:** в `CollabWhiteboardDocument` (или логике его
  виджета доски):
  - отслеживать позицию курсора мыши на `BoardView` (через `eventFilter`
    `QEvent::MouseMove` с переводом screen → board координаты через метод
    трансформации `BoardView`), текущее `selection` карточек/рамку,
    видимый прямоугольник `view` и инструмент (`tool`), если доступен;
  - таймер отправки с интервалом из `collab.presence.cursorHz` (по умолчанию
    12 Гц, зажат системным параметром 5–30 Гц) и latest-wins: отправляется
    только последний собранный кадр, если курсор сместился больше порога
    (~2 экранных px в координатах доски) или изменились `selection`/`tool`,
    иначе раз в ~1 с heartbeat кадр, пока курсор над доской и вкладка активна;
    `view` обновляется не чаще 1 Гц и после окончания панорамы;
  - неактивная/скрытая вкладка или закрытое окно — отправка прекращается
    (проверять `isVisible()` и активность документа `MainWindow` или хотя бы
    `isVisible()` виджета); при выключении/закрытии/потере связи кадры у других
    истекают по существующему TTL.
  - отправка через `collabHost->sendPresence(collabServiceId, collabDocumentId, presence)`:
    сервис сам выставляет монотонный `seq`, очищает `name`/`color` и учитывает
    `collab.presence.show`; при `!canPeerView` сервис вернёт `false` (не
    логировать ошибку спамом каждые 80 мс — подавить повторы одинаковой
    ошибки до смены прав).

### 5. Исправление доверия к `peer` в presence и кодировки `peerId`

Сейчас в `handlePresenceMessage` на гостевой ветке (строки 654–657)
`origin` вычисляется из `incoming.peerId` JSON, если он непуст, а не из
транспортного отправителя `peer` — пир может подставить чужой `peer` в кадр
и рисовать «чужой курсор». А `sendPresence`/`handlePresenceMessage`
записывают `"peer"` через двойной `.toHex()` (64 символа).

План исправления с обратной совместимостью в пределах переходного релиза:

- Ввести каноническое представление `PeerId` (32 hex ASCII в `PeerId`/
  `QByteArray`, `QString::fromLatin1(peerId)` в JSON) и единый helper
  нормализации (переиспользовать `normalizePeerId` из шага 17, если шаг 17
  уже выполнен — поэтому хорошо, чтобы этот helper жил в одном общем месте,
  например `Libs/Net` или модульный `collab_peer_id.*`).
- Для сервисного presence авторитетным отправителем кадра на клиенте считать
  **транспортный `peer`**, когда кадр пришёл напрямую от ведущего и `peer`
  равен `runtime->hostPeer` (ведущий ретранслирует чужие кадры): в кадрах,
  которые ведущий пересылает от других участников, ведущий записывает поле
  `origin` (или `"peer"`) из доверенного ключа своей таблицы `presences`
  (`QHash<PeerId, PresenceEntry>` ключ — настоящий `PeerId` сессии), а клиент
  принимает ретрансляцию от ведущего и берёт `peer` из этого подтверждённого
  ведущим поля; если кадр пришёл напрямую не от текущего ведущего, а от
  участника — брать только транспортный `peer` сессии, полностью игнорируя
  `"peer"` внутри JSON. Никакого двойного `.toHex()` при формировании новых
  полей; на приёме `normalizePeerId` понимает и старые 64-значные строки.
- Права и AOI на сервере не меняются: проверка `canPeerView` по отправителю
  сессии уже корректна и остаётся.

### Тесты и критерий готовности

- `TestCollabNetwork` (серверные проверки):
  - сервисная `all` право `board.card.move=allow` + `item:<card1>` deny:
    `move` для `card1` пакетом операции отвергается сервером с `access-denied`
    и карточка не меняется у остальных; `move` другой карточки проходит;
  - обход через второй путь (legacy `board-upsert` и поддельный `board-state`
    с секретным текстом) тоже отвергается/не применяется; проверка
    `content.edit` и `title.edit` по отдельности (разрешено заголовком —
    запрещён контент и наоборот); `canPeerEditItem` для lock использует
    конкретный ключ;
  - снимок для пира без `content.read`: **исходная сетевая JSON-строка
    снапшота/операции, отправленная этому пиру, не содержит маркерного секретного
    текста карточки** (проверка по перехваченным байтам `LoopbackTransport`,
    а не только по виджету); аналогично для `title.read` там, где право
    скрывает заголовок; при отзыве права (`access-updated`) новый снимок
    очищает уже показанный контент; гость не пишет сервисный `storageRef`
    владельца.
- UI и presence:
  - при `readOnly` у `BoardView` снят `WA_TransparentForMouseEvents`, панорама
    и зум доступны (программная эмуляция/вызов view-методов), мутации и
    `lock-request` на простое выделение не отправляются;
  - два `CollabWhiteboardDocument` сервисной доски (или интеграционный
    стенд `MainWindow` с loopback) шлют `sendPresence` при движении курсора,
    у второго на `BoardView` смонтирован `CollabPresenceOverlay` и видит
    кадр с подписью из `CollabNamesService`, имя не присутствует в JSON на
    проводе; локальный псевдоним виден только у себя; попытка пира подделать
    поле `"peer"` при прямом сообщении не создаёт курсор другого участника.
- Регрессии существующих `Locks_*`, `BoardCrdt_*`, `Board_ServiceSync`,
  `Presence_*` проходят, инвариант размера окна не нарушается.

## 26. Шаг 21. Сетевые выборы, hot/cold резерв, transfer/handback и уведомления

> **Статус на 2026-12-29: реализовано в коде и покрыто автотестами.**
> Ключевые решения реализации:
> - Модели живут в `Libs/Collab/authority/`: `authority_voter.*`
>   (`AuthorityVoter` — одна эпоха = один голос, повтор той же кандидатуры
>   идемпотентен, пустой `termNonce` отклоняется; кворум `floor(n/2)+1`),
>   `authority_election.*` (`AuthorityElection` — кампания за себя с приоритетом
>   hot перед cold и backoff по `priority`/peerId, ретраи `maxAttempts`,
>   остановка при чужом claim с большей эпохой), `authority_util.h`
>   (канонический hex `peerKey` и `successorSubject`), расширенный
>   `authority_messages.*` (поля `signature`, `termNonce`, `endpoint`, `mode`,
>   `endpoints`, `memberSubjects` + `standby-offer`/`standby-response`).
> - Подпись всех `authority-*` и `standby-*` сообщений — `Identity::sign`
>   ключом сессии (`CollabNetworkService::signTranscriptData` по транскрипту
>   `redcomplex-collab-authority-v1` с сортировкой членов и длина-префиксами),
>   проверка `Identity::verify` по карточке сессии и сверка
>   `candidate`/`voter`/`leader` с транспортным `peer`. Без валидной подписи
>   сообщение отбрасывается со счётчиком `redcomplex.collab.denied`.
> - Голос сохраняется в `collab_authority_votes` через `CollabStorage`
>   **до** отправки `authority-ack` (восстановление `AuthorityVoter` при старте).
>   Часы — монотонный `QElapsedTimer` (`authorityTimings` настраиваются
>   `setAuthorityTimings` для тестов и профилей).
> - В `ServiceRuntime` поле `isLeader` отделено от `hosting`; запись и ретрансляция
>   принимаются только активным лидером (`isLocalActiveLeader`) вне `draining`
>   и с совпадающим `epoch` (иначе fencing + `access-denied` с ключом
>   `authority.epoch` и свежим heartbeat). `isServiceWritable` отражает это в UI
>   (`setBoardState`, `sendChat`, редактирование/удаление чата, `BoardView::setReadOnly`).
> - Назначение и согласие: `addSuccessor` (с `mode` hot/cold) шлёт `standby-offer`;
>   решение по `collab.autoStandby` (`ask` — плашка в «Сервисе» с «Сейчас»/«Всегда»/«Нет»,
>   `always` — авто-принятие, `never` — отказ). Методы `respondToStandbyOffer`
>   (с флагом `always` → пишет `collab.autoStandby=always` в globalContext) и
>   сигнал `standbyOffered`. Принявшему заместителю шлётся `standby-apply` с
>   дескриптором, политикой и `memberSubjects` (предодобренные участники при
>   переподключении к новому лидеру). Чекпоинт `collab_standby_snapshots`
>   обновляется и при входящих `board-state` на заместителе; принявшему
>   заместителю `sendBoardState` отдаёт полный снимок без проекции чтения
>   (резерв должен уметь стать полноценным лидером).
> - `promoteStandby(id, error, force)`: без `force` допускается только при
>   недоступном ведущем / `no-leader` / `degraded`; cold поднимается из снапшота
>   (`collab_standby_snapshots`), а при его отсутствии — в режим `degraded`
>   «только чтение до возвращения владельца». 2-узловая конфигурация без
>   третьего голосующего кворума не набирает (`noQuorum`).
> - Transfer (`startTwoPhaseTransfer`) и handback двухфазные: согласованная
>   передача с эпохой+1 (старый ведущий становится репликой, без авто-handback),
>   handback владельцу по `collab.handbackPolicy` (`confirm` — плашка/команда
>   `collab-authority action=handback, accept=true|false`, таймаут
>   `handbackOfferTimeoutMs`; `always` — авто-принятие), сигнал
>   `handbackRequested` и методы `requestHandback`/`respondToHandback`/
>   `pendingHandbackInfo`.
> - Переподключение клиентов (`RebindState`): по `authority-changed` или
>   heartbeat новой эпохи клиент находит endpoint нового лидера в
>   `endpoints`/`leader` heartbeat, переподключается (`connectToPeer`),
>   заново запрашивает права (`sync-request` с `listenPort` и
>   `preApprovedMemberSubjects`) и дожидается снимка `board-state`/`snapshot`.
> - Наблюдаемость: переменная глобального контекста `collab.authority.<serviceId>`
>   (`QVariantMap`, не регистрируется в `SystemOptionsRegistry` и не пишется в
>   `options.yaml`, дедуплицируется по карте), `CollabAuthorityBanner` в
>   `CollabChatDocument` и `CollabWhiteboardDocument`, секция «Резерв и ведущий»
>   (`CollabAuthorityBox`) в `CollabServiceWidget` (список заместителей с
>   mode/priority, добавление/удаление/порядок, transfer и handback, плашки
>   standby и handback). Команда `collab-authority` поддерживает
>   `status|standby|unstandby|promote|transfer|handback` и `force`.
> - Тесты: `testAuthority_ThreeNodeAutoFailoverAndRejoin`,
>   `testAuthority_NoQuorumAndForgedMessages`,
>   `testAuthority_TransferAndHandbackTwoPhase`,
>   `testAuthority_ElectionQuorumAndRetries`,
>   `testAuthority_HostStatusAndSuccessors`,
>   `testAuthority_HotColdStandbyConsentModes` в `TestCollabNetwork`.
>   Ограничение: ручной стенд «два физических узла + убитый третий» здесь не
>   проводился; автотесты проверяют 3 узла на LoopbackNetwork. Временные параметры
>   `heartbeatIntervalMs=1000`, `suspicionMs=4000`, `failureMs=5000`,
>   `electionTimeoutMs=2500`, `maxAttempts=3` — подробнее в таблицах ниже.

Первоначальный план доводки шага 9 (сохранён как спецификация; всё перечисленное
в плане реализовано, отличия зафиксированы в статусном блоке выше).

### 1. Единые идентификаторы участников, владельцев и узлов

Сейчас в авторитете смешаны три вида строк:
- `PeerId` транспорта — 32 ASCII hex-символа;
- `localHolder()` и `"peer"` presence — `QString::fromLatin1(peerId.toHex())`
  (64 символа — повторный hex);
- `localSubject()` — `user:<userHash>` (либо `peer:<peerId>` без `users`),
  а `successors` хранят строки, которые команда `standby` получила как
  `subject` (может быть `user:<hash>`).

Прежде чем сводить `leader` и `successors`, фиксируем правило:

- В дескрипторе владелец сервиса (`descriptor.owner` / `authority.owner`) —
  это **`userHash`** (или стабильный `subject` пользователя) и он не меняется
  при переезде ведущего. Полномочия владения ≠ текущий ведущий процесса.
- Ведущий и заместители в сетевом авторитете адресуются **двумя явно названными
  полями**, а не одним перегруженным `leader`:
  - `leaderPeerId` / `candidatePeerId` / `voterPeerId` — канонический hex
    `peerId` (32 символа), нужен для маршрутизации `send`/`connectTo` и
    fencing по tie-break;
  - `ownerUserHash` (и при необходимости `candidateUserHash`/`subject` для
    проверки, что этот узел вообще назначен в список заместителей) — привязка
    к списку прав `descriptor.authority.successors`.
- Заместители в `ServiceDescriptor` должны задаваться единообразно:
  `subject` = `user:<userHash>` (как уже принимает `addSuccessor` и
  `localSubject()` для авторизованных узлов) или короткий `userHash` с
  нормализацией в одну форму — выбрать одну каноническую форму (`user:<hash>`)
  и проверять членство `subject` в `successors` (при сопоставлении с пиром
  брать `userHash` из проверенной `PeerSessionInfo.identity` / `subjectForPeer(peer)`).
  Внутри сравнений `leader`/`candidate`/`voter`/`members` использовать только
  канонический `peerId` (32 hex), без повторного `.toHex()`. Для старых 64-char
  строк при чтении — нормализация через helper `normalizePeerId` из шага 17.

### 2. Подписи, защита от подделки `voter`/`candidate` и персистентность эпохи

Сейчас `handleAuthorityMessage(peer, ...)` получает настоящего отправителя
`peer` транспорта, но для `authority-claim` доверяет JSON-полям `candidate` и
`members`, а ack с `voter` вообще не обрабатывает. При доработке обязательно:

- **Все authority-сообщения, влияющие на власть, подписываются ключом
  отправителя** через `UsersService::signMessage` и проверяются
  `Identity::verify(card.signPublicKey, transcript, signature)` по карточке
  **из проверенной сессии** (`PeerSessionInfo::identity` этого `peer` — карта
  `peerCard[peer]` накапливается из `network->peers()`), а НЕ по публичному
  ключу, присланному внутри самого сообщения (иначе атакующий подставит свой
  ключ). Поле `signature` добавить в JSON `AuthorityMessage` и кодеки
  `encodeClaim`/`encodeAck`/`encodeChanged`/`encodeTransfer`/`encodeHandback`/
  `encodeStandbyApply` (новые перегрузки/параметры без поломки старых unit-тестов
  `Authority_MessagesRoundTrip` — расширить тесты новыми полями).
- Транскрипт подписи канонический (фиксированный порядок полей, отсортированный
  список голосующих `members`, явный домен строки-контекста
  `"redcomplex-collab-authority-v1"` + тип сообщения), чтобы подпись одного
  типа сообщения нельзя было подставить в другой тип:
  - `claim`: `service`, `epoch`, `candidatePeerId`, отсортированные
    голосующие `members`, `termNonce` (случайный hex на попытку, чтобы
    claim идентифицировался однозначно при повторах);
  - `ack`: `service`, `epoch`, `candidatePeerId`, `termNonce`,
    `accepted` (`1`/`0`), `voterPeerId`;
  - `authority-changed`: `service`, `epoch`, `ownerUserHash`, `leaderPeerId`,
    `endpoint`, `reason`, `termNonce` (при подтверждённых выборах `authority-changed`
    подписан новым ведущим; клиент дополнительно проверяет, что `leaderPeerId`
    входит в `members`/кворумное решение — см. ниже приём решения о выборах).
- **Привязка к сессии:** `voterPeerId` из `ack` обязан совпадать с
  транспортным `peer` (или с каноническим `peerId` карточки `peer`), от которого
  пришло сообщение, иначе пакет отбрасывается — ни один кандидат не сможет
  прислать с одного сокета 10 «голосов» с разными `voter` в JSON.
  Аналогично `candidatePeerId` в `claim` сверяется с отправителем (или
  владельцем делегированной роли — в v1 кандидат шлёт claim сам от своего
  узла, поэтому просто `candidatePeerId == transportPeerId` — надёжно и
  просто; суперпир/сервер `CollabRoom` позже имеет свой зарегистрированный
  `peerId`/`userHash` узла-сервера, которому делегировано право кандидата).
- **Кворум и журнал голосования на каждом узле:**
  - `AuthorityState` расширяется (или рядом ведётся `AuthorityTermState` в
    `CollabHostService::Private` на каждый `serviceId`) полями `maxSeenEpoch`,
    `lastVotedEpoch`, `votedCandidatePeerId`, `votedTermNonce`, а список
    голосующих — снимок `members` последнего валидного heartbeat/коммита
    (уникальные `peerId`, детерминированный порядок). `quorumSize()` —
    `members.size() / 2 + 1` (строгое большинство; `0` членов — недопустимый
    состав для выборов, если `members` пусто, кворум считать от известного
    состава дескриптора/подключённых + ведущий до потери, а при совсем
    неизвестном составе не выбирать никого — fail-safe).
  - Правила голосования (одинаковые у всех узлов в одной чистой функции/классе
    `AuthorityVoter` в `Libs/Collab/authority/` — удобно тестировать без
    сети и с фейковыми часами):
    1. `epoch < maxSeenEpoch` → `accepted=false, reason="stale-epoch"`.
    2. Уже голосовал в этом `epoch` (`lastVotedEpoch == epoch`) за **другой**
       `candidate`/`termNonce` → `accepted=false, reason="already-voted"` —
       повторный `claim` того же кандидата с тем же `termNonce` в рамках
       таймаута может получить повторный идентичный `ack` (идемпотентность
       доставки), новый `termNonce`/другой кандидат — отказ.
    3. Кандидат (`candidateSubject`/`candidateUserHash`) должен входить в
       `descriptor.authority.successors` (кроме явного владельца при
       `handback` — владелец уже разрешён владением) и запрашивающий `peer`
       обязан быть связан с этим заместителем через сессию/карточку.
    4. Собственный узел-голосующий должен входить в `members` последнего
       heartbeat (иначе это внешний к нам сервис и мы не голосуем за него).
    5. При согласии узел записывает `maxSeenEpoch = epoch`,
       `lastVotedEpoch = epoch`, `votedCandidatePeerId`, `votedTermNonce`,
       шлёт подписанный `ack` и **запоминает время последнего полученного
       валидного голоса/heartbeat**; на время идущих выборов (пока не пришёл
       валидный `authority-changed` с подтверждённым кворумом или собственный
       кандидат не собрал кворум) клиент переводит сервис в состояние выборов/
       `NoLeader` (или `Standby` для кандидата) с **запретом локальных правок**
       («Нет ведущего»), чтобы клиенты не писали в мёртвый/старый эпох-контекст.
  - **Персистентность `maxSeenEpoch`/`lastVotedEpoch` при перезапуске:** в
    `collab_services` уже есть колонка `authority_epoch`. Дополнительно
    хранить последний виденный/проголосованный `maxSeenEpoch` для подключённого
    чужого сервиса (локальный журнал в `collab.db`, например маленькая таблица
    или JSON-переменная в хранилище — проще добавить таблицу/колонку в той же
    новой миграции шага 18/21, обновляя запись синхронно с записью голоса
    до отправки `ack`). Иначе узел после перезапуска с `epoch=0` проголосует
    за старую/малую эпоху. Для локального ведущего `authority.epoch` и так
    сохраняется в дескрипторе при изменении — проверить, что каждый новый
    лидер сразу делает `saveService` с новой эпохой **до** рассылки
    `authority-changed`.

### 3. Модель `AuthorityElection` и интеграция в `CollabHostService`

Класс `AuthorityElection` сейчас написан как координатор, который при `start`
сам выбирает `eligible.first()` в `candidateName` и стартует `voteList` с
`candidateName`. Это не подходит напрямую для распределённых узлов, где
каждый кандидат выдвигает **сам себя** и не должен считать голоса за чужой
`candidateName`. Варианты:

- Переработать `AuthorityElection` в кандидатский движок кампании
  (`startCampaign(service, selfCandidate, members, currentEpoch, nowMs)`:
  `candidateName` всегда локальный кандидат, `voteList` начинается с
  собственного голоса кандидата, `onAck(voter, epoch, accepted)` учитывает
  только неизвестных ранее голосующих из `members`, `tick(nowMs)` по
  `electionTimeoutMs` поднимает `epoch` и `attempt` до `maxAttempts`,
  после исчерпания возвращает исход `NoQuorum`/уступает следующему), а
  порядок «сначала hot, потом cold» и переход к следующему заместителю при
  отказе координируется **приоритетным backoff** (кандидат индекса `i` в
  отсортированном списке доступных заместителей начинает кампанию не сразу,
  а через `electionDelay + i * candidateStaggerMs`, и сразу стартует, если
  предыдущий кандидат уже известен недостижимым и не голосует — стартер
  backoff тоже сбрасывается при получении чужого `claim` с большей эпохой).
  Детерминированный tie-break `claimBeats` (большая `epoch`, при равной —
  меньший канонический `candidatePeerId`) остаётся запасным разрешением гонки:
  при равной эпохе побеждает меньший `peerId`, узел с проигравшим `claim`
  (не победивший `claimBeats`) прекращает свою кампанию и голосует/принимает
  победителя. Учесть, что при равной эпохе узел уже проголосовал за себя —
  тогда соседний кандидат с меньшим `peerId` не соберёт кворум при таком
  правиле! Поэтому правило tie-break и повторной попытки должно быть
  согласованным: либо `claim` сравнивается **до** голосования с фиксацией
  `votedCandidate` (при равной эпохе, если ещё не голосовал — голосует за
  меньший `peerId`, а проголосовавший за больший `peerId` меняет выбор при
  `claim` меньшего `peerId` **только в течение короткого окна раннего выбора**
  до `electionTimeoutMs` и **только если тот же `termNonce`/для переголосования
  открыто отдельное правило** — но смена голоса в той же эпохе нарушает
  стандартную одноразовость и при пакетных потерях может расколоть кворум!).
  **Рекомендованное простое и безопасное решение:** не менять голос внутри
  эпохи. Разделение гонки равной эпохи обеспечивается **детерминированной
  задержкой старта по приоритету и `peerId`** (`i` в упорядоченном списке
  заместителей + меньший `peerId` раньше → на практике кампанию начинает
  первый доступный заместитель, остальные видят его `claim` на `epoch+1`
  до истечения своего backoff и **не начинают** параллельную кампанию на
  той же эпохе), а `claimBeats` используется только для отбрасывания
  конфликтующего `claim` на уже устаревшую эпоху, не как повод менять голос.
  Если за `maxAttempts` (3) попытки с возрастающей эпохой никто не набрал
  кворум — все узлы фиксируют `NoLeader` и **только чтение**, ждут следующей
  попытки со следующим по списку заместителем после нового тайм-аут-цикла
  (ограниченного интервала с backoff, без бесконечного плодения эпох каждые
  3 с при полном отсутствии сети — например повторный цикл не чаще раза в
  15–30 с, настраивается `AuthorityTimings`). Обновить unit-тесты
  `AuthorityElection` под этот однозначный контракт, чтобы и код, и тесты не
  обещали невозможного.
- `AuthoritySuccessor` в `Libs/Collab/authority/authority_state.h` уже имеет
  `id`, `hot`, `connected` — использовать его в переработанном
  `AuthorityElection`, но `id` определить единообразно (канонический
  `peerId` кандидата + отдельное поле `subject`/`userHash` для проверки в
  `successors` дескриптора).

### 4. Время: монотонные часы и таймауты

- В `CollabHostService` таймеры `authorityHeartbeatTimer` (2 с) и
  `authorityFailureTimer` (1 с) уже есть, но внутри используется
  `QDateTime::currentMSecsSinceEpoch()` (стенные часы — скачок NTP/timezone
  ломает подозрение/отказ и TTL, риск 10). Перевести таймауты heartbeat,
  `suspected`, `failed`, дедлайны кампании и выборов на монотонный источник
  (`QElapsedTimer` от старта службы, а в моделях `Libs/Collab` время как и
  раньше передаётся параметром `nowMs` снаружи — тесты подают фейковое `nowMs`).
- Причины отказа для протокола и баннера: `timeout` (3 пропущенных heartbeat
  → подозрение, `failureMs` 10 с → отказ; транспортный `peerDisconnected`
  хоста сервиса сразу инициирует подозрение/досрочную проверку без ожидания
  лишних секунд, но выборы стартуют по настроенному `suspicion/failure` или
  быстрому триггеру разрыва сессии — выбрать явную константу, чтобы цель
  ≤ 10 с выполнялась: сейчас `heartbeat` 2 с, `suspicion` 6 с, `failure` 10 с
  + до 3 с на кампанию может превысить 10 с (10 + 3 = 13 с!). Сократить
  runtime-дефолты под критерий ≤ 10 с: например `suspicion = 4 с` (2
  пропущенных), `failure = 5 с` (или немедленный старт кампании при потере
  TCP/GNS сессии ведущего — это мгновенно и безопаснее ожидания UDP-таймаута,
  с защитой от краткого reconnect-glare), `electionTimeout = 2–3 с`, бюджет
  `failure + electionTimeout + переподключение ≤ 10 с` проверить тестом
  фейкового времени и на loopback с укороченными таймингами. Обновить
  `AuthorityTimings` и раздел 10.2 синхронно, не оставляя в доке «6 с / 10 с»,
  если код получил другие пороги.)

### 5. Hot/cold standby, согласие пользователя и снапшот

- **Структура заместителя и хранение:** расширить модель (сохранив JSON
  совместимость со старым `authority.successors: string[]`) структурированным
  списком `ServiceSuccessor { QString subject; QString mode = "hot"; int priority = 0; bool accepted = false; }`
  (при сериализации писать как новый массив `successorsDetailed` или расширенные
  объекты и продолжать читать старый `QStringList successors`, отдавая наружу
  согласованный порядок `priority`). В `CollabStorage`:
  - `saveService` вставляет в `collab_deputies` реальные `priority`, `mode`
    (`hot`/`cold`) и `accepted` вместо констант `'hot'`/`0` (строка 352);
  - `loadService` читает `priority, mode, accepted, user_hash` (строка 223)
    и восстанавливает и список, и режимы;
  - команда `collab-authority action=standby, mode=cold` перестаёт отвергать
    `cold` и передаёт `mode` в `addSuccessor` (расширить сигнатуру параметром
    `mode`/`QString*`, добавить снятие заместителя `action=unstandby` или
    `remove` по решению API — если добавляется, записать в `help()` и раздел 11.2).
- **`standby-offer` и уважение `collab.autoStandby`:**
  - добавить кодек `encodeStandbyOffer(service, mode, epoch)` в
    `AuthorityMessages` и тип в `isAuthorityType` (и ответ
    `standby-response` с `accepted`/`mode` или повторное использование
    `standby-apply` только после согласия);
  - убрать безусловные `sendStandbyApply(peer, serviceId)` для каждого
    вошедшего (`collab_host_service.cpp:2423`) и безусловный
    `d->standbyDescriptors.insert(serviceId, *descriptor)` при каждом
    `joinService` (строка 3126): обычный гость комнаты и хранитель резервной
    копии — разные роли, иначе `hasStandbyCopy()` возвращает `true` у всех.
  - При подключении пира, чей `subject` входит в заместители, и при добавлении
    заместителя через `addSuccessor` (если он сейчас подключён) владелец/ведущий
    шлёт `standby-offer {service, mode, epoch}`.
  - На стороне заместителя решение принимается по `collab.autoStandby`:
    - `always` — сразу согласие и запрос копии (`standby-apply` от ведущего
      с подписью ведущего, дескриптором, политикой, `epoch` и инициирующей
      ревизией документов/снапшотов);
    - `never` — отказ (`standby-response` с `accepted=false`), локальная
      `hot`-копия удаляется, узел может остаться обычным `member` без
      обязанности резерва; `cold`-заместитель без согласия считается
      «копии нет»;
    - `ask` — ненавязчивый запрос в документе «Сервис»/системном уведомлении
      (НЕ модальный `QMessageBox` из сетевого потока на каждое переподключение!):
      плашка/карточка запроса «Вы назначены заместителем сервера X. Держать
      резервную копию?» с кнопками «Сейчас», «Всегда», «Нет». «Всегда» пишет
      `globalContext->setVariable("collab.autoStandby", "always")` (оно само
      сохранится в `options.yaml` через `SystemOptionsStore`), «Сейчас»
      принимает для текущего `mode` этого сервиса (и записывает `accepted=1`
      в его дескрипторе заместителя), «Нет» отвечает отказом без смены глобального
      дефолта.
- **Что лежит в `hot`-резерве:**
  - дескриптор, `AccessPolicy`, список заместителей и актуальные `epoch`/
    `revision` обновляются не только разово при подключении (`standby-apply`
    при входе сейчас шлётся один раз!), а и при изменении политики/дескриптора
    (ведущий шлёт обновлённый `standby-apply` подключённым принявшим
    `hot`-заместителям или помечает их участниками служебной группы резерва);
  - состояние документов в `hot` подключается как служебная реплика
    (`runtime` этого сервиса уже наполняется снапшотами и операциями как у
    гостя — но нужно гарантировать, что резерв, который не открыл окно
    документа, действительно получает снапшоты/операции **всех** документов
    сервиса сразу при `standby-apply`, независимо от открытия UI, и что
    `boardState`/`TextReplica` обновляются в runtime в памяти, а не ждут окна);
  - `promoteStandby` обязан брать `epoch = max(lastHeartbeatEpoch, state.epoch(), standby->authority.epoch) + 1` (не просто `standby->authority.epoch + 1`, который мог протухнуть с прошлого `standby-apply`), сохранять в `collab.db` самую свежую реплику/состояние документов, а не только дескриптор, чтобы сервис после перехода работал без окна владельца и с правильным содержимым.
- **Что делает `cold`-резерв:**
  - при согласии `cold` получает и персистентно сохраняет (например, отдельные
    записи/JSON-снапшот в зашифрованной `collab.db` через миграцию или файлы
    снапшотов в профильной папке с привязкой к `serviceId` — предпочесть
    запись в `collab.db` новой таблицей `collab_standby_snapshots` с JSON
    документа/ревизией/эпохой и `updated_at`, чтобы шифрование и очистка шли
    стандартными средствами БД профиля) последний полученный снимок, но **не**
    держит постоянного активного стриминга правок и не принимает клиентов
    сервиса (`Standby`, клиентов нет);
  - при отказе ведущего `cold` стартует позже `hot` (`AuthoritySuccessor.hot == false`,
    задержка `coldDelayMs` в `AuthorityTimings`); при старте подтягивает
    сохранённый снимок в локальный runtime и помечает `enabled`/состояние.
    Если снимка нет (только конфигурация) — поднимается как `Degraded`
    (только чтение, `status` и баннер «Резерв без снимка — только чтение до
    возвращения владельца»), при получении снимка от вернувшегося владельца
    или другого держателя с правами переходит в обычный режим.

### 6. Переход власти, fencing и переподключение клиентов

- **Разделить «локальный дескриптор сервиса» и «я активный ведущий»:**
  сейчас `runtime->hosting == true` означает одновременно «сервис в моём
  `localCatalog`» и «я принимаю правки как ведущий». После `promoteStandby`
  резервный сервис попадает в `localCatalog` с `hosting=true` навсегда, а
  вернувшийся владелец тоже продолжает считать себя ведущим. Ввести явное
  состояние роли узла для сервиса (`localRole`: `owner-leader`, `leader`
  (избранный/переданный лидер, не обязательно owner), `standby-replica`
  (бывший/будущий лидер, но сейчас не ведёт), `guest` (просто подключённый
  клиент)), и в проверках:
  - рассылка `authority-heartbeat` — только если узел **реально текущий ведущий**
    этого `serviceId` в актуальной эпохе;
  - приём `canPeerEdit` / применение операций записи от клиентов — только если
    узел текущий ведущий (проигравший/прежний ведущий не принимает правки
    старой эпохи и отвечает `access-denied` с причиной «сменился ведущий» или
    пересылает `authority-changed`);
  - операции документов и блокировок несут (или проверяются против) `epoch`:
    если в текущем конверте `CollabMessages` поля `epoch` нет — добавить его
    в конверт/обработчик мутаций сервиса (или использовать внутренний счётчик
    эпохи сессии привязки к ведущему: пакеты, отправленные клиентом старому
    `hostPeer` после того, как клиент узнал новую эпоху, и пакеты со старой
    эпохой на новом ведущем отвергаются). Проще и надёжнее явно добавить
    `epoch` в сервисный конверт мутаций и проверять `epoch == currentEpoch`
    на ведущем; клиент шлёт мутацию только с эпохой ведущего из последнего
    `access-effective`/`authority` (`rights.epoch` уже частично есть — сверить
    с `EffectiveRights::epoch` и требовать совпадения и на транспортном
    сообщении, и в `access-effective`).
- **`fencing` старого ведущего:** в `handleAuthorityMessage` убрать безусловный
  ранний `if (runtime->hosting) return;` для валидного `authority-changed`
  (и для валидного heartbeat с бОльшей эпохой от узла, чьи полномочия
  подтверждены) — если узел получает `authority-changed` с `epoch` строго
  больше его текущей эпохи, корректно подписанное легитимным избранным
  лидером (с проверкой подписи и, где требуется, proof кворума/коммит-транскриптом):
  1. прекращает слать `authority-heartbeat`;
  2. переводит свой сервис в `Standby`/реплику (или режим только чтения, пока
     не синхронизирует состояние с новым лидером — важно: если у старого
     ведущего были оффлайн-правки в разделении, его правки должны слиться
     через CRDT к новому ведущему как реплике, а не автоматически перезаписать
     весь снимок старой веткой — использовать существующие CRDT-операции
     вместо слепого LWW-затирания и логировать конфликт epoch merge);
  3. очищает аренды старой эпохи (`clearLocks`), обновляет `authorityStates`
     и дескриптор `authority.epoch`/`authority.owner` (owner остаётся
     первоначальным `ownerUserHash` — не путать `authority.owner` и
     `authority.leader`! Сейчас `AuthorityState::applyChanged` принимает
     `owner` и `leader` — проверить, что в `authority-changed` от избранного
     заместителя `owner` НЕ переписывается на userHash заместителя: в коде
     `promoteStandby` оставляет `promoted.authority.owner` прежним, что
     верно — сохранить это, `authority.owner` = владелец сервиса, лидер =
     `authority.leader`/`leaderPeerId`). Разобраться с текущим полем
     `ServiceAuthority`, где есть только `owner`, `epoch`, `successors`
     (отдельного `leader` в `ServiceAuthority` нет — `AuthorityState` хранит
     `leader` отдельно в `authorityStates` в памяти!). При failover лидер и
     эпоха должны персистентно сохраняться и попадать в сериализуемый
     дескриптор/каталог (добавить поле `leader`/`endpoint` в `ServiceAuthority`
     JSON или явную структуру каталога `authority` — иначе клиент, получив
     только `catalog-changed` после перезапуска приложения, не знает, кто
     сейчас ведущий). Добавить `leader` (канонический `peerId`) и `endpoint`
     (необязательно `host:port`) в `ServiceAuthority` с дефолтом пусто
     (для старого JSON `leader` пуст → считается ведущим владелец/сам узел
     каталога, как сейчас).
- **Приём `authority-changed` клиентом и переподключение (главный недостающий
  кусок шага 9):**
  - `authority-changed` должен содержать `leaderPeerId`, `epoch`, `owner`
    (неизменный владелец), `endpoint` (`ip:port` нового ведущего, если известен
    и он прямо достижим — из `network->localPort()` и адреса/интерфейса нового
    ведущего), `reason` (`timeout`/`transfer`/`handback`/`owner-left`).
  - Новый ведущий сразу после коммита:
    - обновляет свой дескриптор и вызывает `rebuildAdvertisedCatalog()`:
      этот метод уже считает `ServiceCatalogChange` diff (added/removed/updated
      по JSON дескрипторов) и при непустом diff вызывает
      `sendCatalogChangedToPeers` (проверено в `collab_host_service.cpp:5391-5448`),
      поэтому важно, чтобы изменённый `authority.leader`/`epoch`/`leader` в
      JSON дескриптора реально отличался от `previous` и попал в `toJson()` —
      иначе diff сочтёт дескриптор неизменным и `catalog-changed` не уйдёт;
    - рассылает `authority-changed` всем живым участникам сервиса (которых
      видит по сессиям) и сохраняет эпоху в `collab.db`.
  - На каждом клиенте при `authority-changed` с `epoch` больше текущей (или
    равной эпохой с победителем `claimBeats` и иным `leaderPeerId`):
    - обновляет `AuthorityState`, `globalContext` `collab.authority.<serviceId>`,
      очищает аренды и `guestRights` старой эпохи;
    - меняет `runtime->hostPeer` на `newLeaderPeerId` **и переподключается**:
      если сессия с `newLeaderPeerId` уже открыта (например, бывший hot-
      заместитель был подключён к нам как пир или мы к нему — в звезде обычно
      клиент был подключён только к старому ведущему, а новый лидер подключён
      к старому ведущему, так что после смерти старого ведущего прямой сессии
      клиент↔новый лидер может ещё не быть!):
      a) вызываем подключение транспорта к `endpoint` нового ведущего через
         `CollabNetworkService` — добавить в `CollabNetworkService` метод
         `connectToPeer(const PeerInfo& peer, const QString& password, QString* error)`
         (обёртка над `transport->connectTo`, чтобы передать `peer.id` и
         существующий room password узла из `d->roomPassword`, чего текущий
         публичный `connectTo(address, password)` требует отдельно);
      b) ждём `peerConnected` от `newLeaderPeerId` (с таймаутом вне UI) и
         автоматически повторно выполняем внутренний вход в сервис
         (`joinService(newLeaderPeerId, serviceId, documentId)` через
         приватный helper без защит `if (isServiceJoined) ...` — сейчас
         `joinService` отказывает «Сервис уже подключён к другому пиру» при
         непустом старом `hostPeer` на строке 3136! Значит перед повторным
         входом при смене ведущего нужно сбросить старую привязку
         `runtime->hostPeer` / отсоединиться от старого ведущего штатным
         `leaveService`/внутренним переходом, сохранив `runtimes` кэш, или
         реализовать метод `rebindServiceToPeer(serviceId, newLeaderPeer)`);
      c) после `access-effective` и свежего снимка `snapshot`/`board-state`
         от нового ведущего восстанавливает режим редактирования согласно
         новым правам, сбрасывает `Degraded`/`NoLeader` → `Running` и эмитит
         `authorityChanged`/`servicesChanged`. Клиентский `runtime->hostPeer`
         **всегда** становится реальным `PeerId` нового лидера из сессии, а
         не строкой из `endpoint`, чтобы маршрутизация `send` шла в существующий
         канал. Эту последовательность необходимо покрыть интеграционным
         тестом «3 узла на loopback: убит ведущий → избран заместитель →
         клиент С (не заместитель) переподключился и его правка дошла до нового
         ведущего и второго клиента» — именно этого сейчас не делает код.
- **Transfer и handback (двухфазные, только по явному запросу):**
  - `authority-transfer` (`phase`: `prepare` / `ready` / `commit` / `abort`,
    поля `service`, `targetPeerId`, `epoch`, `owner`, подпись текущего лидера
    на prepare/commit):
    - команда/UI `transfer` доступна только владельцу сервиса или текущему
      ведущему с правом администрирования (по контракту — владелец выбирает
      заместителя; текущий лидер, если он не owner, может инициировать
      передачу владельцу — правило зафиксировать явно: инициатор — owner
      либо текущий ведущий при согласии цели); инициатор проверяет, что
      `target` — принявший `hot` заместитель с актуальной репликой;
    - фаза `prepare` → цель применяет/сверяет снапшот на эпоху `E`, отвечает
      `ready` с подписью цели и последним `revision`/`commitSeq`, который она
      видела; старый ведущий в этот короткий момент помечает переходный период
      (`Draining` для новых операций от других клиентов на десятки мс — без
      полного 30-секундного выключения: блокирует новые мутации только на окно
      между `prepare` и `commit`, буферизуя или отклоняя их с коротким повтором);
    - фаза `commit` → цель повышает эпоху до `max(E_target_ready, E_current)+1`
      (проверка согласования эпохи в `ready`), становится ведущим, сохраняет
      эпоху в базу до рассылки, рассылает `authority-changed` (`reason="transfer"`),
      старый ведущий получает `commit`/`changed` и становится репликой. При
      таймауте `prepare`/`ready` — `abort`, эпоха и ведущий остаются прежними,
      операции не теряются.
  - `authority-handback` (`phase`/`accepted`/`reason`, `epoch`, `ownerPeerId`,
    подпись запроса владельца ключом, чей `userHash` равен неизменному
    `descriptor.owner`):
    - вернувшийся владелец подключается как обычный гость/реплика к текущему
      ведущему (не приходит с принудительной эпохой) и отправляет запрос
      handback; его право на handback проверяется по `ownerUserHash` из
      подписи и карточки сессии, а не по IP;
    - текущий ведущий при получении проверяет подпись владельца и может
      подтвердить (на стороне сервера владельца/политики — по спецификации
      «текущий ведущий подтверждает, отказ возможен, сила не применяется»):
      если подтверждено (в MVP — автоматическое подтверждение владельцу по
      настройке `collab.handbackPolicy` = `confirm`/`always` или кнопка владельца
      «Принять возврат» у текущего ведущего — выбрать безопасный дефолт:
      `confirm` через UI текущего ведущего с кнопками «Вернуть владельцу» /
      «Оставить как есть» и таймаутом предложения ~30 с, плюс действие
      `collab-authority action=handback` от текущего ведущего/владельца
      с явным `accept=true` для консоли), выполняется тот же двухфазный
      `prepare`/`commit` с `reason="handback"`, эпоха +1; отказ ничего не
      меняет и причина уходит просителю;
    - **автоматического handback при переподключении владельца нет** — ни один
      `onPeerConnected` не вызывает handback сам по себе.
- **`collab-authority` команда и UI «Сервиса»:**
  - команда: поддержать `standby` с `mode=hot|cold` и `priority`, `transfer`
    (`service`, `to` = `user:<hash>` или `peer:<hex>` — нормализовать и найти
    `targetPeerId`), `handback` (`service`, при необходимости `accept`), оставить
    `status`/`promote` (`promote` вручную в обход кворума — явно опасное
    действие только когда текущий ведущий недоступен: проверять `failed()`/
    `NoLeader` или требовать параметр `force=true`, чтобы `promote` не создавал
    параллельного ведущего на живом сервисе). Обновить `help()` и раздел 11.2.
  - UI документа `collab-service`: секция/вкладка «Заместители» (в текущем
    виджете есть форма; добавить группу «Резерв и ведущий» с таблицей/списком
    заместителей: порядок `priority` (кнопки ↑/↓), субъект, `hot`/`cold`,
    согласие `accepted` и состояние копии («копия есть»/«копии нет»/«готов»),
    кнопки «Добавить из участников…», «Удалить», «Передать полномочия…»,
    «Запросить возврат» (для владельца/текущего лидера, с проверкой прав) и
    журнал последних событий авторитета (`timeout`, `transfer`, `handback`,
    отказы). Ограничить минимальные размеры контролов, чтобы соблюсти
    инвариант окна.

### 7. Уведомления, переменная глобального контекста и баннеры

- В `CollabHostService::notifyAuthorityChanged` (и при расчёте свежего
  `authority()`):
  - писать в `globalContext` (через `d->network->globalContext()`) переменную
    `collab.authority.<serviceId>` со значением `QVariantMap` (или компактной
    JSON-строкой — `QVariantMap` удобнее в скриптах) полей `service`, `owner`,
    `leader`, `epoch`, `status` (`running`/`standby`/`degraded`/`no-leader`),
    `reason`, `endpoint`; записывать **только при изменении** содержимого
    (сравнивать с предыдущим `QVariant` в мапе `publishedAuthority`), чтобы
    heartbeat каждые 2 с не порождал сотни лишних `variableChanged` и записей
    `options.yaml` (помнить: `collab.authority.*` НЕ зарегистрирован в
    `SystemOptionsRegistry`, поэтому `CommandController` его в `options.yaml`
    не сохраняет — проверить это в тесте или отдельно не регистрировать!).
  - эмитить `authorityChanged(serviceId)` при реальном изменении (как сейчас,
    добавив дедупликацию от повторных heartbeat с тем же epoch/leader/status,
    чтобы баннеры и `collab-diagnostics` не перерисовывались дважды в секунду).
- Подписчики UI (сейчас их ноль):
  - общий небольшой виджет баннера авторитета (или `QLabel` с `objectName`
    `CollabAuthorityBanner` и стилем из `collab.css`, скрываемый в обычном
    `Running`, когда локальный узел владелец-ведущий и всё штатно — чтобы не
    занимать высоту зря): в `CollabWhiteboardDocument` (сервисная доска) и
    `CollabChatDocument` (сервисный чат) показывает:
    - `NoLeader`/выборы: «Нет ведущего — режим только чтения, идут выборы…»
      (и переводит документ в read-only до новой эпохи);
    - `Degraded`: «Ведущий недоступен — только чтение» (или «Резерв без
      снимка — только чтение»);
    - `Running` на удалённом сервисе: краткая неблокирующая строка «Ведущий:
      <имя из CollabNamesService> (эпоха N)» (по возможности сворачиваемая
      в свойства/подсказку после первых секунд или ненавязчивый label в
      верхней панели документа — не `QMessageBox`);
  - при переключении ведущего — одно сообщение в консоль/статусную строку
    через `CommandController` (не modal popup и не аудио-спам) с локализованным
    текстом «Сервер недоступен. Новый ведущий — … (эпоха N)» / «Полномочия
    переданы …» / «Управление возвращено владельцу» и `reason` в лог сервиса/
    аудит (`recordAudit` с `action="authority.changed"`, без секретов).
- Синхронно исправить текст раздела 10.2 (`AuthorityTimings` порогов) и
  раздела 11.1 (переменная `collab.authority.<serviceId>` станет реальной) в
  момент реализации шага.

### Тесты и критерий готовности

- `Libs/Collab` unit-тесты с фейковым `nowMs` (в `TestCollab` или
  `TestCollabNetwork`):
  - подпись `claim`/`ack`/`changed`/`standby-apply` верифицируется карточкой
    сессии, чужой ключ или изменённое поле подписи отвергаются; `voterPeerId`
    из `ack` не совпадает с отправителем сессии → отброшено;
  - `AuthorityVoter` не выдаёт два голоса за разных кандидатов в одной эпохе
    (повторный тот же claim получает тот же ответ), отвергает старую эпоху и
    не-заместителя; `maxSeenEpoch`/`lastVotedEpoch` восстанавливаются после
    «перезапуска» (повторной загрузки из тестового хранилища);
  - кампания `AuthorityElection`: первый доступный hot раньше cold, повторы
    с большей эпохой до `maxAttempts`, кворум `floor(N/2)+1`, отсутствие
    кворума → `NoLeader`/only-read, разрешение одновременного старта
    детерминированным backoff/tie-break без смены уже отданного голоса.
- Сетевые интеграционные тесты на `LoopbackNetwork` (3 узла = владелец +
  hot-заместитель 1 + hot-заместитель 2/наблюдатель-клиент с укороченными
  `AuthorityTimings`):
  1. **Авто-failover и продолжение правок:** у владельца включён сервис доски,
     два заместителя приняли `hot`-копию (`always`/`ask` → «Сейчас»), оба
     получили актуальный снимок; клиент (третий/четвёртый узел или владелец-
     клиент) подключён к ведущему. Ведущий уничтожается/отключается →
     выбирается первый доступный кандидат с кворумом, эпоха выросла ровно
     по правилам, `authority-changed` доставлен, клиент переподключился к
     новому `hostPeer`, получил права/снимок и его правка карточки применена
     на новом ведущем. Общая длительность простоя ≤ 10 с на штатных
     настройках (в тесте с укороченными таймингами ≤ пропорционального
     бюджета, отдельная проверка `AuthorityTimings` дефолта ≤ 10 с).
  2. **Split-brain / старый ведущий вернулся:** узел-старый лидер был изолирован
     и продолжал считать себя ведущим старой эпохи; после выборов нового
     лидера при слиянии получает `authority-changed` с бОльшей эпохой →
     перестаёт слать heartbeat и принимать записи по старой эпохе, мутация
     клиента со старой эпохой отвергается (`epoch` fencing), состояние не
     откатывается назад.
  3. **Нет кворума:** 2 голосующих из 4 недостижимы → ни один кандидат не
     становится ведущим, `status = no-leader`, клиенты в read-only с баннером,
     `collab.authority.<serviceId>` содержит `no-leader`; `options.yaml` от
     записей `collab.authority.*` не растёт. Отдельно проверить поведение
     2-узловой конфигурации (по принятому решению 18.2).
  4. **Подделка голоса:** вредоносный пир с одного сокета присылает `ack` с
     чужим `voterPeerId` и невалидной подписью → кворум не набирается.
  5. **Hot/cold и согласие:** обычный участник вне `successors` НЕ получает
     `standby-apply` (`hasStandbyCopy() == false`); при `collab.autoStandby=never`
     `hot`-заместитель отказывается от копии; при `ask` без ответа копия не
     применяется, после «Сейчас» применяется; `cold`-заместитель поднимается
     из сохранённого снимка с ожидаемой задержкой и восстанавливает карточки
     доски; перезапуск дескриптора сохраняет `mode` и `accepted` из
     `collab_deputies`.
  6. **Transfer и handback:** двухфазный `transfer` владельца на hot-цель на
     ходу не теряет последнюю подтверждённую правку, эпоха +1, старый лидер
     стал репликой, новый лидер шлёт heartbeat; отказ цели в `prepare`
     оставляет прежнего лидера без смены эпохи. Владелец подключается позже —
     автоматического возврата НЕ происходит; `handback` проходит только при
     подтверждении текущего лидера с валидной подписью владельца, `reason="handback"`,
     отказ ничего не меняет. `collab-authority transfer/handback` и `mode=cold`
     выполняют то же, что UI.
- Все существующие `Authority_*` тесты обновлены под новый согласованный
  контракт и проходят вместе с набором `collab`; проверка инварианта
  размера окна на UI с баннером и таблицей заместителей.

## 27. Шаг 22. Суперпиры и `relay-tree` (доводка шага 10)

> **Статус на 2026-12-29: реализовано в коде и покрыто автотестами.**
> Решения и отличия от черновика спецификации ниже:
> - `Libs/Collab/fanout/`: `fanout_router.*` (`FanoutRouter` — чистая модель без
>   `QObject`: пересчёт топологии с `topologyRevision`, шириной `fanoutWidth` и
>   порогом `fanoutThreshold`, кандидаты по `(rttMs, peerId)` только из
>   `relayConsent && relayCapable`, локальное назначение с отбросом старых
>   `topologyRevision`, проверка `fanout-attach` по назначенным детям и эпохе,
>   дедуп `(origin, channel, seq, direction)` кольцом 4096 и TTL 30 с) и
>   `fanout_messages.*` (JSON `v=1` типы `fanout-offer`, `fanout-accept`,
>   `fanout-decline`, `fanout-assign`, `fanout-attach`, `fanout-attached`,
>   `fanout-detach`, `fanout-capability` с полем `epoch` и бинарный конверт
>   `RCF1`: `magic`, `flags(down)`, `hops`, `serviceLen+service`, `origin` 32 hex,
>   `seq` 8 BE, сырые байты `CGRP`; лимит 16 КиБ, `maxHops=2`).
> - Связь `extraAad` в `CollabE2E::sealGroup`/`openGroup`: в этой сборке libsodium
>   минимальный (без `crypto_aead_*`), поэтому непустой `extraAad` кодируется
>   блоком `AAD1` + длина 2 BE + байты внутри plaintext после 19-байтного
>   заголовка `CGRP` — под защитой того же MAC XSalsa20-Poly1305. При пустом
>   `extraAad` байтовый формат прежний; смешанное открытие (с/без AAD)
>   отклоняется. Подмена `origin` во внешнем `RCF1` релеем ломает проверку
>   `openRelayedGroup` на получателе/лидере (тестом проверено).
> - В `CollabNetworkService` добавлены `hasGroupRoomKey()`,
>   `sealGroupForOrigin(channel, origin, payload)` и `openRelayedGroup(...)`.
>   Для внутренних кадров выделен отдельный `innerGroupReplay` (очищается при
>   ротации/смене `roomKey` и выключении сети), не смешивающийся с внешним
>   `groupReplay` по транспортному `peer`. Перед дедупликацией на лидере и
>   конечном узле проверяется AEAD-тег и совпадение `origin`/`seq` с plaintext
>   (отравление дедуп-кэша чужими ключами невозможно). На слепом релее `up`
>   проверяются только транспортный отправитель == `origin`, членство в
>   назначенных детях и дедуп направления `up` — `CGRP` не расшифровывается.
> - Локальные сессии комнаты к ведущему и `roomKey` не рвутся при переходе в
>   дерево; для веток создаются дополнительные прямые сессии ребёнок↔релей
>   через `connectPeerEndpoint`/`connectToPeer` (`listenPort` из
>   `fanout-capability`). Клиенты принимают `fanout-offer`/`fanout-assign`
>   только от текущего транспортного лидера (`runtime->hostPeer`) и при
>   `epoch == currentServiceEpoch`; роль `isRelay=true` требует локального
>   `collab.fanoutRelayAllowed=true` (иначе `fanout-decline`).
> - Отсутствие «чёрной дыры» при построении/перестроении веток: пока лидер не
>   получил подтверждение `fanout-attached` от релея R (R включает ребёнка в
>   `attachedChildren` только после валидного `fanout-attach` и сообщает об
>   этом лидеру), лидер продолжает слать ребёнку прямые down-копии
>   (`movedChildren` учитывается в `relayPresenceTree`). До установки прямой
>   сессии с релеем ребёнок шлёт `up` напрямую ведущему. При смене эпохи,
>   падении ниже `fanoutThreshold`, переводе `collab.fanout` в `star` или
>   отзыве `board.view` локальные деревные роли сбрасываются, ролям снимаются
>   `fanout-detach`/`fanout-assign`. Потеря релея перестраивает дерево сразу в
>   `onPeerDisconnected` без выборов и без смены `authority.epoch`.
> - Права и безопасность: в дерево входят только зрители с `board.view`
>   (`canPeerView` при перестроении; заодно исправлена нормализация голого
>   `userHash` в `user:<hash>` внутри `rightsForSubject`, из-за которой
>   `canPeerView`/`canPeerEdit` раньше не применяли правила конкретного
>   `user:<hash>` и видели только `all`). На лидере `up` дополнительно
>   проверяется `isViewer`/`canPeerView` по `origin` из проверенного AAD.
> - Направление `fanout` на клиентах задаёт ведущий через `fanout-assign`
>   (необязательно ставить `collab.fanout=relay-tree` каждому гостю — параметр
>   управляет построением дерева на ведущем). AOI: ветки `relay-tree`
>   доставляют курсоры детям ветви без позиционного AOI на релеях (описание
>   параметра `collab.fanout` обновлено); звезда сохраняет прежний AOI.
> - Метрики: `redcomplex.collab.fanout.relays` — gauge активных релеев
>   (0 в `star`, без захардкоженного нуля в `refreshMetricGauges`);
>   `redcomplex.collab.fanout.copies` — counter отправленных/пересланных
>   копий кадров fanout. Для проверки нагрузки корня добавлен публичный счётчик
>   `rootPresenceCopiesSent(serviceId)` (считает исходящие presence-копии
>   лидера в обоих режимах) и геттеры `isFanoutTreeActive`,
>   `fanoutActiveRelayCount`, `fanoutLocalParent`.
> - Автотесты `TestCollabNetwork`: `testFanout_RouterTopologyConsentAndDedupe`,
>   `testFanout_ExtraAadAndFrameCodec`,
>   `testFanout_RelayTreeNetworkDeliveryRebindAndSecurity` (E2E-узлы на
>   `LoopbackNetwork`: лидер + 13 клиентов, 4 согласия из 13, реальный порог
>   `fanoutThreshold` и ширина, отзыв `board.view`, доставка между ветками без
>   лишних копий, `treeCopies < starCopies` на корне, отброс подмены `origin` и
>   ложного `fanout-assign`, потеря релея без смены ведущего/эпохи и продолжение
>   доставки, возврат в `star` с нулём релеев). Поле-стенд двух физических NAT
>   для `relay-tree` не проводился (использован общий сетевой стенд Loopback).

### Цель и границы первого этапа

- `relay-tree` меняет только **маршрут рассылки**, а не полномочия
  (инвариант 12): валидирует права, блокировки и мутации по-прежнему ведущий.
  Ретранслятор (суперпир) не получает ни `authority`, ни кворума, ни права
  раздавать `access-effective` или выдавать себя за ведущий. Потеря ретранслятора
  **не** запускает `AuthorityElection` — это просто перепривязка ветки дерева.
- Первый этап — **канал 7 (`presence`)**: он доминирует по исходящим байтам
  ведущего (расчёт модели стоимости в 10.8: 50 участников × курсоры = десятки
  Мбит/с отдачи у корня), терпит потери и latest-wins и не требует строгого
  глобального порядка операций. Управление (`catalog-*`, `access-*`, `lock-*`,
  `authority-*`) и мутации документов/доски/чата на первом этапе остаются
  звездой через ведущего — так исключается риск рассинхрона CRDT/потери
  относительно порядка надёжных операций. После доказанной работы presence
  можно расширять на чат/медиа-сигналы с тем же конвертом дедупликации.
- **Реальное дерево требует прямых сессий ретранслятор ↔ дети.** Сейчас в
  звезде клиенты физически соединены только с ведущим. Если пересылать
  «ветки» сообщениями через ведущего (`ребёнок → ведущий → ретранслятор →
  ведущий → ребёнок`), отдача ведущего не уменьшится вообще. Поэтому ветка
  дерева строится поверх реального `IPeerTransport` соединения между ребёнком
  и ретранслятором (`GnsPeerTransport` на каждом узле уже слушает порт и
  принимает входящие сессии; ограничение одного `collab.maxPeers` на узел
  сохраняется).

### Выбор ретрансляторов, согласие и гибридная топология

- Параметры `SystemOptionsRegistry` (добавить/задействовать в
  `registerCollabSystemOptions` и таблице раздела 5):
  - `collab.fanout` — уже зарегистрирован (`star` по умолчанию, `relay-tree`);
    начать **читать** его в `CollabHostService` и реагировать на
    `variableChanged` глобального контекста перестроением/снятием дерева
    на ходу без разрыва самой комнаты;
  - новый `collab.fanoutRelayAllowed` (Boolean, **дефолт `false`**) — «Разрешить
    мой узел как ретранслятор/суперпир»: мой клиент по умолчанию не раздаёт
    чужой трафик через свой канал без моего согласия (аналогично приватности
    `collab.discovery`); ведущий назначает ретрансляторами только участников
    с этим признанным согласием (`capabilities` сессии/ответ `fanout-offer`);
  - новый `collab.fanoutWidth` (Integer, дефолт `8`, границы 2–32) — целевое
    число детей на ретранслятор/ветвь и верхнее число прямых ретрансляторов
    у корня (по оценке 10.8 для больших групп порядка √N — формула выбора
    `K = clamp(round(sqrt(N)), minWidth, maxWidth)` или настроенная ширина;
    зафиксировать один простой вариант: ширина дерева `K = qBound(min, sqrt(N), max)`
    при `fanoutWidth` как верхней границе, либо просто целевая ширина
    `fanoutWidth` — выбрать целевую ширину `K = fanoutWidth` как самое
    предсказуемое и легко проверяемое в тестах поведение);
  - новый `collab.fanoutThreshold` (Integer, дефолт `16`, границы 3–64) —
    минимальное число активных участников сервиса для включения дерева при
    `relay-tree` (ниже порога используется `star` даже при `collab.fanout =
    relay-tree` — это и есть честная реализация порога из раздела 10.8).
- **Гибридность — обязательная часть модели, а не поздняя заплатка:**
  - ретранслятором можно назначать только узел, достижимый для привязки его
    детей (есть прямой/публичный адрес либо маппинг шага 19, и ретранслятор
    сам подтвердил роль); выбор кандидатов по возрастанию `rttMs` до
    ведущего (`PeerSessionInfo::rttMs`) и достаточному запасу
    `maxPeers` (`подключено + назначаемые дети < collab.maxPeers`);
  - дети, которые не смогли установить прямую сессию с назначенным
    ретранслятором (NAT, firewall), остаются **прямыми детьми ведущего**
    (`directChildren` в звезде ведущего). Ведущий шлёт им копии напрямую
    и по одной копии каждому активному ретранслятору. Так `relay-tree`
    никогда не ухудшает достижимость относительно `star`.

### Модель `FanoutRouter` в `Libs/Collab`

- Новые файлы `src/Libs/Collab/fanout/fanout_router.h/.cpp` и
  `fanout_messages.h/.cpp` (подкаталог `fanout/`, классы `PascalCase`, без
  `QObject`/сокетов — чистая детерминированная логика, как `LockRegistry` и
  `AuthorityElection`; `src/Libs/Collab/CMakeLists.txt` использует
  `file(GLOB_RECURSE SRCS ...)`, поэтому при новой папке/файлах не забыть
  переконфигурировать CMake, иначе новые `.cpp` не попадут в сборку).
- Состояние на ведущем:
  - `topologyRevision` (`quint64`, монотонно растёт при каждом пересчёте);
  - `relays` (набор `relayPeerId` → назначенный список `childPeerIds`),
    `directChildren` (канонические `peerId` клиентов ведущего напрямую),
    карта `parentOf(peerId)`; ведущий (`leaderPeerId`) — корень, детей-узлов
    вне активного сервиса там нет;
  - методы чистой модели: пересчёт состава по списку активных зрителей сервиса
    (только с `board.view` — никто без права просмотра не получает presence,
    и участники с `board.view=deny` в дерево не назначаются), обработка
    отказа/таймаута `fanout-offer`, `attach` ребёнка к релею, `detach`/
    потери релея или ребёнка (`reassign` детей с отказавшего релея на другой
    реле с запасом или в `directChildren` без смены `leader`), порог
    перехода `star ↔ tree` (при падении ниже `fanoutThreshold` отдаёт
    плоскую звезду `directChildren` = все зрители и закрывает ветки).
- Состояние на узле-ретрансляторе и клиенте:
  - локальный `parentPeerId` (пустой/равный лидеру для `directChildren`) и
    `childPeerIds` (только для назначенного ретранслятора), `topologyRevision`
    последнего применённого `fanout-assign`; любые сообщения с меньшим
    `topologyRevision` для того же `serviceId` игнорируются (защита от
    переупорядочивания старых переназначений на control-канале — даже на
    одном канале после переподключения сессии старая сессия могла слать
    кадры в пути).
  - Дедупликация пересланных кадров: кольцевой/LRU журнал последних ключей
    `(originPeerId, channel, seq)` (например, до 4096 записей или TTL 30 с —
    что раньше ограничит память; старые записи не растут бесконечно при
    миллионах курсоров) + `maxHops = 2` в заголовке. Повтор уже обработанного
    ключа отбрасывается до передачи дальше и до выдачи документу.
- Правило запрета петель: кадры от детей идут **только вверх** (ребёнок →
  его `parentPeerId` → ведущий), обратно в ту же дочернюю ветвь не возвращаются
  (ретранслятор при пересылке `up`-кадра от одного ребёнка не шлёт его
  обратно ни отправителю, ни вверх повторно, а после валидации и решения
  ведущего ведущий шлёт итоговый `down`-кадр всем ветвям, кроме необязательного
  отдельного правила исключения автора — ведущий уже сейчас в `relayPresence`
  исключает `sender` строкой `peer != sender`, поэтому в дереве для `down`
  ветви автора лидер может либо слать кадр и в ветвь автора (дедуп у автора
  по `(origin, seq)` его подавит — простой и надёжный вариант!), либо
  исключать ветвь по `origin` в дереве. Первый вариант — без передачи
  дерева исключений и с надёжным дедупом на клиенте — рекомендован для v1).

### Протокол управления и слепая пересылка с защищённым `origin`

1. Управляющие сообщения (канал `control` = 0, новый
   `Libs/Collab/fanout/fanout_messages.*`, JSON с `"v": 1`, проверка
   отправителя по транспортному `peer`):
   - `fanout-offer {service, topologyRevision, children[]}` — лидер →
     кандидату: просит стать ретранслятором; ответ `fanout-accept` /
     `fanout-decline {reason}` (при `collab.fanoutRelayAllowed=false` узел
     сразу отвечает `decline` с `reason="disabled"`). Лидер при отказе
     выбирает следующего кандидата по RTT/запасу.
   - `fanout-assign {service, topologyRevision, leaderPeerId, parentPeerId, parentEndpoint, isRelay, children[]}` —
     лидер → участнику: если `parentPeerId` пуст или равен `leaderPeerId` —
     узел в прямой ветви ведущего; иначе узел цепляется к ретранслятору
     `parentPeerId` по адресу `parentEndpoint` (`host:port`). Поле `children`
     заполняется только когда `isRelay=true` (и клиент дополнительно сверяет
     свой `peerId` с `isRelay` у лидера — ложный `assign` от чужого узла
     отклоняется: принимать `fanout-offer`/`fanout-assign` о `serviceId`
     можно **только от текущего ведущего** `authority`/`runtime->hostPeer`
     этого сервиса или от `leaderPeerId` самого узла!).
   - `fanout-attach {service, topologyRevision, childPeerId}` — ребёнок →
     новому ретранслятору после установления прямой сессии GNS;
     ретранслятор проверяет, что отправитель `peer == childPeerId` входит в
     `children` его последнего принятого `fanout-offer` для этой
     `topologyRevision` — тогда включает ребёнка в живой список своей
     ветви (не принимает детей «с улицы», которых не назначил лидер).
   - `fanout-detach {service, topologyRevision}` — снятие роли/ребёнка;
     при выключении сети, выходе из комнаты (`leaveService`) или переходе
     в `star` все деревные `parentPeerId`/`childPeerIds` и дедуп-кэш для
     этого `serviceId` очищаются.
2. Прямые сессии и влияние на `CollabHostService`:
   - для установления сессии с `parentPeerId` нужен `CollabNetworkService`
     метод подключения по `PeerInfo`/`peerId` + endpoint: добавить
     `connectToPeer(const PeerInfo& peer, QString* error = nullptr)` (или
     перегрузку с `password` — переиспользовать шаг 19, если он уже сделал
     такой overload; `roomPassword` взять из `d->roomPassword`, как сейчас
     `startTransport`, а не переспрашивать). Транспортный `connectTo` уже
     умеет `ConnectByIPAddress` по `peer.address`/`peer.port`.
   - Входящее GNS-соединение от нового соседа по дереву проходит обычное
     рукопожатие `PeerConnection` с подписанной карточкой и E2E; в
     `CollabHostService::onPeerConnected` сосед по дереву без своего каталога
     сервисов просто не даёт `catalog-changed` полезных сервисов, а
     `fanout-*` сообщения для сервиса обрабатываются сразу по каналу 0.
     Не закрывать деревную сессию с пиром при выходе из одного дерева, если
     с этим `peerId` остаются другие общие сервисы/`joinedServices` или
     `fanout`-роли других сервисов — ввести небольшой подсчёт «нужен ли прямой
     пир для активных сервисов» или оставлять уже открытую сессию жить
     до `peerDisconnected` (на первом этапе безопаснее второе — не рвать
     транспортные сессии по ложному поводу).
3. **Слепой перенос `CGRP` с криптографически защищённым `origin` (важно для
   `CollabNetworkService` и приватности ретранслятора):**
   - Сейчас при `roomKey` `CollabNetworkService::send` шифрует кадр и
     `groupReplay` на приёмнике проверяет `ReplayGuard::accept(peer, channel, seq)`
     по ключу транспортного отправителя `peer` (ключа map сессии), а
     `groupSeq` — единый локальный счётчик исходящих `CGRP` узла. Если просто
     переслать `CGRP` через ретрансляторы, каждый получатель увидит разного
     транспортного отправителя (R1, R2...), а ретранслятору придётся либо
     расшифровывать и перешифровывать кадры для каждого ребёнка (тратит CPU
     и видит все позиции), либо пересылать как есть с неправильным ключом
     replay. Решение:
     - вынести seal/open одного group-кадра и его `groupReplay` в переиспользуемую
       часть (или добавить два маленьких метода в `CollabNetworkService`):
       `sealGroupForOrigin(...)` / приём ретранслированного group-кадра с
       явным `originPeerId` для replay-ключа и AAD;
     - в `CollabE2E::sealGroup` и `openGroup` добавить **опциональный параметр
       в конец сигнатуры** `const QByteArray& extraAad = {}` (старые вызовы
       продолжают компилироваться и давать тот же байт-в-байт результат с
       пустым `extraAad`), включая `extraAad` в аутентифицированные данные
       XSalsa20-Poly1305. При исходном шифровании кадра его создатель кладёт
       в `extraAad` свой канонический `originPeerId` (и при необходимости
       `serviceId`/`doc` — если кадр уже привязан к сервису внутри plaintext,
       достаточно `originPeerId`). Ретранслятор пересылает неизменный `CGRP`
       байт-в-байт; принимающий клиент вызывает `openGroup` с `extraAad` из
       внешнего заголовка маршрута — если ретранслятор подменил `origin` в
       открытом заголовке, проверка тега Poly1305 падает и кадр отбрасывается.
     - `groupReplay.accept` для такого кадра вызывается с **каноническим
       `originPeerId`** вместо транспортного `peer` ретранслятора (и
       `channel`, `groupSeq` из `CGRP` заголовка — как и раньше). Поскольку
       `origin` стоит в `extraAad`, подменить его нельзя; исходный
       `groupSeq` инкрементируется на узле-источнике и не меняется при
       пересылке, поэтому replay/dedupe видит один и тот же `(origin, seq)`
       у всех детей и у лидера. Перед вызовом `openGroup` внешний
       дедуп-фильтр `FanoutRouter` по `(origin, seq)` отсекает дубликаты
       раньше криптографии, экономя CPU.
     - Внешний маршрутный конверт для кадра канала 7 — компактный бинарный
       заголовок `RCF1` (`magic` 4 байта, version/hops/flags байт, длина и
       UTF-8 `service`, `doc`, 16 байт распарсенного `originPeerId` или его
       строка фиксированной длины 32 ASCII, `groupSeq` в заголовке НЕ дублируем
       как источник доверия — `groupSeq` берётся из проверенного заголовка
       `CGRP` после `openGroup`, либо при разборе фрейма заранее читается из
       `CGRP` и проверяется после расшифровки; проще передавать дедуп-ключ
       `(origin, presence.seq)` по `origin` + `seq` из заголовка с дальнейшей
       сверкой расшифрованного `CollabPresence.seq` внутри plaintext — после
       `openGroup` ведущий/клиент проверяет, что внешний `seq` равен внутреннему
       `CollabPresence.seq`, и несовпадение отбрасывает). Затем идёт исходный
       `CGRP` массив байтов без base64 (+0% криптоперекодирования). На канале 7
       (`Reliability::Unreliable`) кадр не должен превышать `maxPayloadBytes`
       канала 7 (`16 КиБ` в `buildUserConfig`) — размер JSON presence далёк
       от этого порога, но проверка лимита перед `send` обязательна.
     - Обратный маршрут ребёнок → лидер (`up`): кадр от ребёнка зашифрован
       его `roomKey` с `extraAad = childPeerId` (и внешним `RCF1 origin`);
       ретранслятор видит открытый `origin` в `RCF1`, проверяет только
       `origin` совпадает с тем, кого он принял как ребёнка этой ветви (либо
       `origin == транспортный отправитель последнего звена` — если кадр от
       ребёнка самого ретранслятора), и пересылает неизменный `CGRP` ведущему;
       ведущий выполняет `openGroup(..., extraAad = origin)` →
       `groupReplay` по `(origin, groupSeq)` → декодирует `CollabPresence`,
       проверяет `canPeerView(originPeer, ...)` **по сессии/таблице
       соответствия `peerId` и `subject` сервиса**, а не по доверию к тексту
       внутри (ведущий знает `peerId` участников из `subjectForPeer`/runtime
       подключений; если узел-ретранслятор переслал кадр от ребёнка, у
       ведущего может не быть прямой `IPeerChannel` сессии с этим ребёнком
       для `canPeerView(peer)` — поэтому вести таблицу проверенных
       `originPeerId → subject` участников комнаты из последних
       `Hello`/карточек участников либо хранить членство по `peerId`
       в `fanout`-подписке, выданной ведущим: ведущий при `fanout-assign`
       составил список участников, и `origin` должен входить в `members`/
       `children` этой `topologyRevision` с проверенным на ведущем при
       назначении `canPeerView` — этого достаточно, поскольку `origin` в AAD
       подлинно от того `peerId`, и проверка `board.view` на момент выдачи
       `assign` уже сделана ведущим; при отзыве `board.view` ведущий сразу
       перестраивает дерево/убирает участника из `children` через новый
       `topologyRevision`). Затем ведущий применяет TTL/AOI на своих
       прямых получателей и рассылает исходное проверенное presence вниз по
       дереву одним `CGRP` на ветвь (новый исходящий group-кадр от лидера с
       `extraAad = originPeerId` — один раз шифруется ведущим и дальше
       слепо копируется релеями). Так ведущий шлёт вниз ровно **по одной
       копии на каждого активного ретранслятора + своим `directChildren`**, а
       не N копий — реальное снижение отдачи корня из таблицы 10.8.

### Интеграция с AOI, правами и топологией ведущего

- На ведущем перед отправкой вниз в дерево право `board.view` проверяется по
  `children` назначения (каждый `child` в `fanout-assign` прошёл проверку
  `canPeerView` при построении топологии; `assign` ретранслятору содержит
  только `childPeerIds`, которым ведущий разрешил этот `serviceId`). Полный
  список ACL никуда не рассылается.
- **AOI на ретрансляторах v1:** в слепом `CGRP` поле `view` зашифровано, и
  ретранслятор без расшифровки не знает AOI каждого ребёнка. Зафиксировать
  для v1 честно:
  - на ветках `relay-tree` ретранслятор пересылает полученные `down`-кадры
    всем своим назначенным детям (без AOI-фильтрации на релее; проверка права
    `board.view` уже учтена составом `children`); локальные `view` детей
    ретранслятору не нужны;
  - либо, если `collab.presence.aoi=true` остаётся критичным для комнаты,
    в `RCF1` помещать только **коарс-координаты точки курсора** (не весь
    кадр) в открытую служебную подсказку? Это противоречит идее слепого
    сжатия приватности координат. Поэтому для v1 принять явное правило и
    записать его в описание параметра `collab.fanout`:
    `relay-tree` доставляет курсоры по дереву всем участникам ветви с
    правом `board.view` (без позиционного AOI на промежуточных релеях), а
    `star` сохраняет AOI на ведущем. Это осознанный tradeoff ради
    разгрузки канала ведущего; более тонкий AOI через публичный хинт —
    отдельная оптимизация позже (внести одной строкой в 18.2 при желании).
- Прямые `directChildren` ведущего (недостижимые для релея) получают кадры от
  ведущего как в `star`, включая ведущий AOI для них, если удобно — или тоже
  единообразно; главное — `directChildren` не получают чужие закрытые сервисы.
- При смене эпохи ведущего (`authority-changed` шага 21): старое дерево
  немедленно инвалидируется (его `leaderPeerId` и `topologyRevision` относятся
  к старой эпохе); новый ведущий строит дерево заново от своей эпохи и
  нового `topologyRevision` (`fanout-epoch` или включить `authority.epoch`
  в сообщения `fanout-*` — включить поле `epoch` во все `fanout-*` сообщения,
  принимать только `epoch == текущая authority.epoch`!). Это жёстко
  связывает дерево маршрутизации с выбранным ведущим (инвариант 12).

### Метрики и интеграция с `CollabHostService`

- В `CollabHostService::Private::fanout` (и отдельном пути отправки presence,
  не ломая документные операции):
  - для `star` оставить текущую логику;
  - для `relay-tree` при `participants >= fanoutThreshold` маршрут
    управляется `FanoutRouter`: `sendPresence` от локального клиента идёт
    на `parentPeerId` (ретранслятору или ведущему), приём `fanout-frame` от
    соседа передаётся в `FanoutRouter` (up/down по заголовку) с проверкой
    источника и дедупликацией, а на ведущем после проверки вызывается
    рассылка вниз по ветвям.
- Подписка на `variableChanged` глобального контекста для `collab.fanout`:
  перестроить топологию для активных сервисов; при смене `fanoutWidth`/
  `fanoutThreshold` пересчитать с новым `topologyRevision` (не чаще чем
  раз в несколько секунд, с дебаунсом `QTimer` 500 мс — иначе серия изменений
  прав за секунду создаст 20 перестроений дерева).
- Метрики:
  - `redcomplex.collab.fanout.relays` — реальный gauge числа активных
    ретрансляторов, назначенных этим узлом-ведущим (и `0` в режиме `star` —
    честный ноль, а не заглушка «всегда 0»); убрать безусловный
    `metricGauge(..., 0)` из `updateMetrics` (строки 302–303) и заменить
    публикацией текущего значения модели;
  - `redcomplex.collab.fanout.copies` — зафиксировать смысл: счётчик
    (counter через `metricCounter`) суммарно пересланных/отправленных
    fanout-копий кадров этого узла (или оставить gauge «число активных
    пересылок в секунду» — предпочесть counter инкремента на каждую
    отправленную копию и рядом `fanout.rootCopies` если хотим различать
    нагрузку корня; в минимальном объёме `relays` gauge и `copies` counter,
    имя и тип описать в `src/Content/CollabModule/README.md`). Сейчас обе
    вызываются через `metricGauge` — тип выбрать одинаково с документацией.

### Тесты и критерий готовности

- Модульные (`TestCollab` или `TestCollabNetwork` — чистый `FanoutRouter` и
  кодеки сообщений без Qt Widgets):
  - дерево строится с шириной не выше `fanoutWidth` у каждого узла, порядок
    смены ролей стабилен, `star` при числе участников ниже `fanoutThreshold`;
  - недостижимые/отказавшиеся дети попадают в `directChildren` ведущего;
    ретранслятор только из согласившихся (`collab.fanoutRelayAllowed`);
  - сообщение `fanout-assign` принимается только от текущего ведущего и с
    `epoch` текущей эпохи; старый `topologyRevision` отбрасывается;
    `fanout-attach` от неназначенного пира отклоняется ретранслятором;
  - дедупликация `(origin, seq)` не пропускает кадр дважды при двух путях
    и ограничивает размер памяти кэша при 100k уникальных ключей;
  - `extraAad` в `CollabE2E::sealGroup`/`openGroup` совместим со старым
    вызовом с пустым `extraAad` (round-trip без изменений) и ломает
    расшифровку при изменении переданного `origin` на приёме.
- Сетевой интеграционный тест на `LoopbackNetwork` (ведущий + 3 согласившихся
  ретранслятора + 6–9 детей с прямыми loopback-линками между ретрансляторами
  и их детьми — `LoopbackNetwork` поддерживает множественные пары `connectTo`,
  проверить в его API `connectTo` по `PeerInfo`; если `LoopbackTransport`
  ограничивает топологию пар, использовать несколько `LoopbackNetwork`
  областей сети или реальные `GnsPeerTransport` на localhost в двух
  процессах/нескольких `IPeerTransport` в разных тестовых контекстах — выбрать
  рабочий вариант тестового стенда, но тест обязан проверять доставку именно
  без прохождения каждого down-кадра через корень):
  - курсор от ребёнка ветви A доходит до ребёнка ветви B один раз и **не**
    доходит пирам без `board.view`;
  - счётчик исходящих presence-кадров на транспорте корня в режиме
    `relay-tree` при N=12 участниках строго меньше, чем в режиме `star` для
    того же числа исходных кадров (корень отдал K копий релеям + прямым
    детям вместо N);
  - попытка ретранслятора изменить `origin` в заголовке → клиент отбрасывает
    кадр по тегу `openGroup` (ни одного ложного курсора у `presenceChanged`);
  - отключение одного ретранслятора: его дети получают новый `fanout-assign`
    (или переходят в `directChildren`) и получают следующие кадры; ведущий
    остаётся прежним, `authority.epoch` НЕ меняется, `AuthorityElection`
    не стартует; повторная доставка старым релеем старого `topologyRevision`
    игнорируется;
  - метрика `fanout.relays` равна реальному числу активных ретрансляторов
    на ведущем, после отключения всех релеев и возврата в `star` — снова `0`.

## 28. Шаг 23. `CollabRoom` — headless-сервер комнат

> **Статус на 2026-12-30: реализовано в коде и покрыто автотестами (режим
> сервера-ведущего `authority` с общим кодом E2E, кодеков и серверных правил ACL).**
> Что сделано:
> - Перенесено без изменения логики и проверено существующими тестами: `BoardCrdtState`
>   → `src/Libs/Collab/board/`, `ChatJournal` → `src/Libs/Collab/chat/`, `ICollabCrypto`,
>   `IdentityCollabCrypto` и `CollabE2E` → `src/Libs/Collab/e2e/collab_e2e.*`
>   (включая `extraAad` шага 22). В модуле остался только адаптер `UsersCollabCrypto`
>   (`services/users_collab_crypto.h/.cpp`). В `RedComplexCollab` добавлены публичная
>   ссылка `RedComplexReplica` и приватная `unofficial-sodium::sodium` — цель по-прежнему
>   без `Qt6::Widgets`, `RedComplexEngine`, `DocumentsUI` и `Libs/Board`.
> - E2E-сессия вынесена в `CollabE2ESession` (`Libs/Collab/e2e/collab_e2e_session.*`,
>   QtCore-класс с pimpl `Private` и колбэком `sendRaw`): парные ключи/потоковые seq,
>   групповой `roomKey`/`roomEpoch`/`groupSeq`, `groupReplay` и отдельный
>   `innerGroupReplay`, ротация ключа при смене состава, `sealGroupForOrigin`/
>   `openRelayedGroup`, `send`/`sendPairwise`/`decryptIncoming`. `CollabNetworkService`
>   делегирует этому классу групповые/парные ключи, replay-guard, шифрование/отправку
>   и расшифровку — тесты `testE2E_*`, `testGroup_*`, `testInvite_NetworkRedeem`
>   прошли без изменения ожиданий, wire-формат не менялся.
> - Общие серверные правила прав доски и проекции вынесены в
>   `RoomBoardRules` (`Libs/Collab/access/room_board_rules.h/.cpp`):
>   `canonicalSubject` (голый `userHash` → `user:<hash>`), `ownerRights`,
>   `rightsForSubject`, `canView`/`canEdit`/`canItemKey`/`canCreateKind`,
>   `canModifyBoardItem`, `canPerformBoardOp`, `validateBoardStateDiff`,
>   `projectBoardItem`/`projectBoardState`. И `CollabHostService` (обёртки
>   делегируют им), и `CollabRoomCore` вызывают одни и те же функции — ACL доски
>   не дублируется и дыры ACL чинятся в одном месте.
> - `CollabRoomCore` (`Libs/Collab/room/collab_room_core.*`, QtCore-only) и узкий
>   контракт `ICollabRoomStore` (`i_collab_room_store.h`): каталог `ServiceCatalog`,
>   `sync-request`/`service-leave`, выдача `access-effective` и `access-denied`,
>   снапшоты `snapshot` и персональные `board-state` с проекцией, валидация
>   `board-state` диффом и CRDT `replica-op` с ретрансляцией проекций `add`, текстовые
>   `text-insert`/`text-delete` и legacy `board-upsert`/`board-remove`, проверка `epoch`
>   ведущего, чат через общий `ChatJournal` (синхронная запись в `store` до рассылки
>   `chat-message` участникам, история `sync=true` при входе), базовые аренды
>   `LockRegistry` (`lock-*`) и presence на канале 7. Снапшоты документов сбрасываются
>   в хранилище с дебаунсом 2 с в `tick()` и принудительно в `flushAll()` при
>   остановке/`quit`; сообщения чата и роли пишутся синхронно.
> - Цель `src/Servers/CollabRoom/` (`CollabRoomServerCore` статическая библиотека и
>   `CollabRoom.exe` на `QCoreApplication`, тонкий `main.cpp`): транспорт выбирается
>   `--transport gns|tcp` (`GnsPeerTransport` по умолчанию или новый
>   `TcpPeerTransport`; см. «Актуальное дополнение (2026-12-30)» выше), `CollabE2ESession` с `IdentityCollabCrypto`
>   (сервер — `groupAuthority`, пиры без `collab.e2e.v1` отключаются) и `CollabRoomCore`.
>   `LINK_LIBRARIES` цели проверен по `build.ninja`: нет ни `Qt6Widgets`, ни `Qt6Gui`,
>   ни `DocumentsUI`, ни `Engine`, ни `Board`.
> - Хранилище `SqlCipherRoomStore` (`sqlcipher_room_store.*`) — прямой C API `sqlite3`
>   через `sqlcipher::sqlcipher` (`PRAGMA key = "x'<hex>'"`, WAL, `synchronous=NORMAL`,
>   проверка чтения `sqlite_master` сразу при `open`, неверный ключ отвергается по
>   HMAC страницы — проверено тестом с реальной ошибкой `hmac check failed`).
>   Своя таблица `room_schema_version` (версия 1) и таблицы `room_services`
>   (полный `descriptor.toJson()` + `enabled`), `room_access`, `room_states`,
>   `room_chat` (уникальный `message_id` на сервис, выборка последних N с переворотом
>   в хронологический порядок), `room_roles`. База отдельная от пользовательской
>   `collab.db` профиля, миграции профильных БД не смешиваются с ней.
> - Ключи и CLI: `IdentityKeys` сервера выводятся из 32-байтного `Identity` master-seed
>   (`Identity::fromMasterSeed`), хранятся в `--key-file` (или `<data-dir>/server.seed`,
>   бинарные 32 байта либо 64 hex) с правами `ReadOwner|WriteOwner`, при отсутствии
>   генерируются CSPRNG. Ключ SQLCipher передаётся только `--db-key-file` или
>   `COLLAB_ROOM_DB_KEY` (hex), при первом старте генерируется 32 байта CSPRNG и
>   сохраняется hex с правами только владельца. Параметра `--password` в argv нет.
>   Пароль комнаты транспорта задаётся `--room-password-file` и проверяется самим
>   `PeerConnection`. Флаги: `--port` (`0` — эфемерный; фактический пишется строкой
>   `COLLAB_ROOM_READY port=<p> peerId=<hex> pid=<pid>` в stdout, в `<data-dir>/port` и
>   `status.json`), `--name`, `--bind` (для TCP адрес привязки слушателя; с 2026-12-30
>   действительно используется), `--transport gns|tcp` (по умолчанию `gns`),
>   `--tls-cert`/`--tls-key` и dev-only `--insecure-dev` (см. актуальный раздел выше), `--data-dir`, `--config`, `--import-room`,
>   `--discovery` (`false` по умолчанию), `--upnp` (`NatPortMapper` маппинг с
>   повтором каждые 20 минут), `--max-participants`, `--max-peers` (2–256, без
>   профильного зажима 64, с предупреждением в help про модель отдачи). Сервисы
>   создаются из `--config`/`--import-room` или перечитываются командой `reload`;
>   `boardState` из конфига служит начальным сидом и не затирает сохранённое в БД
>   состояние при повторном старте. Stdin-команды `status` (печатает `STATUS {json}`
>   без ключей/паролей), `reload` (атомарно перечитывает config, сохраняет и шлёт
>   `broadcastCatalog` клиентам), `quit` (`flushAll` → остановка транспорта/БД →
>   `QCoreApplication::quit`) читаются потоком `std::thread` и исполняются в
>   главном потоке через `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`
>   (блокирующего чтения в event loop нет, `QSocketNotifier` на Windows pipe не
>   используется; EOF stdin игнорируется, сервер продолжает работу). `main.cpp` и
>   сервер используют только `QCoreApplication` (проверено прогоном `QProcess` с
>   `QT_QPA_PLATFORM=offscreen`).
> - Клиентский UX: `collab-service action=join` теперь принимает `address=<host:port>`
>   (неблокирующий `QTimer` 50 мс до 5 с ищет сессию и `remoteCatalog`, затем вызывает
>   `joinService`, без вложенного `QEventLoop`), а `peer=<hex>` приводится через
>   `normalizePeerId` (исправлена ошибка `QByteArray::fromHex`, дававшего 16 сырых
>   байт вместо ASCII `PeerId` 32 hex). Комнаты `CollabRoom` видны в «Лобби» пира
>   сервера после подключения по `host:port`.
> - Автотесты (в `TestCollabNetwork`, цель теста линкует `CollabRoomServerCore`,
>   зависит от `CollabRoom` и получает путь `COLLAB_ROOM_EXE`):
>   `testRoomCore_SharedAclChatAndInMemoryStore` (общий `RoomBoardRules` ACL,
>   `access-effective`/`access-denied`, ретрансляция `board-state` и чата, fencing
>   `authority.epoch`, пересоздание ядра на хранилище), `testRoomStore_SqlCipherPersistenceAndWrongKey`
>   (SQLCipher round-trip и отказ по неверному ключу), `testRoomServer_ProcessEndToEndAndRestart`
>   (реальный `CollabRoom.exe` дочерним `QProcess` на GNS: два клиента входят по
>   `host:port`, видят комнаты в каталоге, доска синхронизируется в обе стороны,
>   чат доставляется, read-only комната возвращает `access-denied` на сырую
>   сетевую `board-state`, `status`/`quit` через stdin, повторный запуск **без**
>   `--config` на том же порту с тем же `--data-dir` восстанавливает доску с правкой
>   и историю чата из SQLCipher), `testRoomServer_PasswordStatusAndHeadless`
>   (неверный пароль комнаты отклоняется handshake, верный принимается, JSON
>   `status` без секретов, чистый код выхода 0) и
>   `testServiceJoinCommandByAddressAndPeerHex` (команда `join` по `peer` и `address`).
> - **Что осознанно оставлено в подэтап 23.3 (не входит в критерии MVP):**
>   - Полная переписывка `CollabHostService` в тонкий фасад над `CollabRoomCore` со
>     всеми механизмами шага 21 (перенос `AuthorityVoter`/`AuthorityElection`,
>     transfer/handback и `fanout` внутрь `CollabRoomCore`): сейчас комнатный
>     серверный протокол вынесен в `CollabRoomCore` и разделяет с `CollabHostService`
>     `RoomBoardRules` (ACL/проекции/дифф), `CollabE2ESession`, `ChatJournal`,
>     `BoardCrdtState`, `LockRegistry` и wire-кодеки. `CollabRoom` сам является
>     постоянным ведущим комнат (`authority.leader` = `peerId` сервера из ключа
>     `--key-file`), переживает перезапуск с той же личностью сервера. Полевая
>     выборы между несколькими `CollabRoom` за одну комнату в MVP не проводятся.
>   - Проверка GUI-инвайтов по токенам и удалённое админ-управление `room-admin` на
>     лету (`set-access`/`set-role` с проверкой `owner`) — в MVP роли/политики
>     правятся `--config`/`--import-room` и `reload` (или `open` комнаты). Гостевая
>     комната/approve на сервере в MVP заменена правилом `trustMode != open`
>     допускать только `roles`/`owner` из конфига (нет очереди approve в UI сервера).
>   - Редактирование/удаление чужих сообщений `chat-update` администратором на
>     сервере (MVP — сообщения `chat-message` с версиями журнала), страницы старой
>     истории по запросу, медиа-чанки файлов/стикеров на выделенном сервере
>     (сервисные `media.assets` каналы объявлены для совместимости handshake, но
>     чат с текстом работает; передача бинарных вложений через сервер требует
>     медиа-хранилища в `CollabRoomCore` — подэтап 23.3).
>   - Ручная полевая приёмка «`CollabRoom.exe` на отдельной машине с хорошим каналом
>     после закрытия ноутбука владельца» и стенд `--upnp` за реальным роутером не
>     выполнялись в этой среде (код `--upnp` использует проверенный `NatPortMapper`,
>     интеграционные тесты шли через loopback GNS на `127.0.0.1`).

### Что выбираем: сервер-ведущий (`authority`), а не пустой TCP-релей

`Rendezvous.exe`, который уже лежит в `src/Servers/Rendezvous`, — это только
`RelayServer` (TCP пересыльщик потоков по `peerId`, без реплик, каталога,
прав и комнат). Настоящий `CollabRoom` — постоянная комната документов на
выделенной машине без окон (`QCoreApplication`), к которой обычные клиенты
приложения подключаются **по существующему протоколу** `host:port` →
рукопожатие → каталог → `joinService` → снапшоты/операции/чат/права.

Альтернатива — «слепой транспортный хаб» (`relay`), который лишь пересылает
запечатанные `CGRP` кадры между клиентами, не зная `roomKey`:
- плюс: чужой хаб не видит содержимого документов;
- минус: требует нового протокола маршрутизации кадров через хаб и правок в
  каждом клиентском `CollabHostService` (сейчас клиент не умеет подключаться
  к «комнате без каталога»), не снимает с ведущего-человека работу CPU по
  валидации каждой операции и хранение реплик.
Поэтому для `CollabRoom` как цели шага 10 (комната для > 100 участников и
интернета на машине с хорошим каналом) **рекомендуется режим `authority`
(headless ведущий комнаты)**: протокол клиентов уже готов и не меняется, а
вся сложность изолирована на сервере. Чистый `relay`-режим можно позже
добавить как опцию поверх `fanout`/хаб-релея (отразить итоговый выбор в
разделе 18.2 при реализации шага).

### Главный архитектурный барьер и как его обойти

Факты по зависимостям CMake (проверены в `CMakeLists.txt` библиотек):

- `RedComplexCollab` (`src/Libs/Collab`) сейчас линкует только
  `Qt6::Core`, `RedComplexNet`, `RedComplexIdentity` — она чистая для
  консольного сервера.
- `RedComplexReplica` (`src/Libs/Replica`) линкует только `Qt6::Core`, а
  `BoardCrdtState` (`Content/CollabModule/services/board_crdt_state.h`)
  работает исключительно с `QJsonObject` и `ICrdtState` и **не зависит**
  от `Libs/Board` или Qt Widgets. Его перенос в `Libs/Collab/board` чист.
- `RedComplexBoard` линкует `Qt6::Gui`/`Qt6::Widgets` и
  `RedComplexInteraction` — на headless-сервер её тащить не нужно.
- `RedComplexCollabModule` (`Content/CollabModule`) линкует `Qt6::Widgets`,
  `RedComplexDocumentsUI`, `RedComplexBoard`, `RedComplexDatabaseModule` и
  др. — **консольный `QCoreApplication` сервер не должен линковать
  `RedComplexCollabModule`**. Значит `CollabHostService` (который сейчас
  монолит на ~5.4 тыс. строк в этом модуле) нельзя просто прилинковать к
  `Servers/CollabRoom`: его общая серверная часть выделяется в `Libs/Collab`,
  чтобы **один и тот же код протокола комнаты использовался и GUI-модулем,
  и headless-сервером** (никакого копипаста `handleMessage` в новый exe,
  иначе дыры ACL придётся чинить дважды).
- Доказательство линкуемости GNS в консоли: `Rendezvous.exe` уже собирается
  как `QCoreApplication` с линковкой только `Qt6::Core`, `Qt6::Network` и
  `RedComplexNet` (`src/Servers/Rendezvous/CMakeLists.txt`). `GnsRuntime`
  крутит свой `QTimer` (10 мс) и колбеки через event loop Qt — `QCoreApplication::exec()`
  достаточен.

### План 23.1 — подготовка `Libs/Collab` и рефакторинг без смены поведения

Делать отдельным коммитом/подшагом с зелёным существующим `TestCollabNetwork`,
прежде чем добавлять новый сервер:

1. **Перенос чистых модулей в `Libs/Collab` (без изменения логики):**
   - `BoardCrdtState` → `src/Libs/Collab/board/board_crdt_state.h/.cpp`;
     в `src/Libs/Collab/CMakeLists.txt` добавить `RedComplexReplica` в
     `target_link_libraries(RedComplexCollab PUBLIC Qt6::Core RedComplexNet
     RedComplexIdentity RedComplexReplica)`; во всех `.cpp/.h` модуля
     заменить `#include "Content/CollabModule/services/board_crdt_state.h"`
     на `"Libs/Collab/board/board_crdt_state.h"` и проверить поиском, что
     старого файла в модуле больше нет (`file(GLOB_RECURSE)` подхватит после
     переконфигурации CMake);
   - E2E-криптография: из `Content/CollabModule/services/collab_e2e.*`
     перенести в `src/Libs/Collab/e2e/` интерфейс `ICollabCrypto`,
     `IdentityCollabCrypto` (не зависит от `UsersService` — использует
     `IdentityKeys`/libsodium) и кодек `CollabE2E` (`seal`, `open`,
     `sealGroup` с `extraAad` из шага 22, `openGroup`, `ReplayGuard`).
     `UsersCollabCrypto` (зависит от `UsersService` и `UsersModule`) оставить
     в модуле как небольшой класс-адаптер к `ICollabCrypto`;
   - групповое E2E-состояние и E2E транспортной обёртки (сейчас приватные
     поля `roomKey`, `roomEpoch`, `groupSeq`, `groupReplay`, `peerGroupReady`,
     методы `rotateRoomKey`, `sendPairwise` и ветки `send`/`onMessage` в
     `CollabNetworkService::Private`) выделить в QtCore-класс
     `src/Libs/Collab/e2e/collab_e2e_session.h/.cpp` (pimpl `Private`),
     который через callback `sendRaw(peerId, channel, bytes, error)`
     отправляет в любой `IPeerTransport` (GUI `CollabNetworkService` или
     прямой `GnsPeerTransport` сервера). `CollabNetworkService` переводится
     на делегирование этому классу — существующие тесты `E2E_CodecReplayAndTamper`,
     `E2E_NetworkEncryptsAndDropsPlaintext`, `Group_CodecAndRotation`,
     `Invite_NetworkRedeem` должны пройти **без изменения их ожиданий**
     (это докажет, что wire-формат и поведение ключей не поплыли).
2. **Интерфейсы хранилища и транспорта комнаты (`Libs/Collab/room/`):**
   - `ICollabRoomStore` (`i_collab_room_store.h`): узкий контракт хранения
     комнаты — CRUD `ServiceDescriptor`, `saveAccessPolicy`/`accessPolicy`
     (`AccessPolicy` JSON), `saveRole`/`roles` (`ServiceRole`), персистентная
     эпоха и лидер (`authority` — шаг 21), снапшоты/состояние доски и текста
     (`boardState`/`saveBoardSnapshot`, `TextReplica` snapshot), записи
     чата/журнала чата (страница последних N и append — сначала простой
     набор последних сообщений с лимитом, страницы запроса из 18.2 не
     требуются для MVP), запись аудита (`AuditEntry` JSON — структуру
     `AuditEntry` при необходимости перенести в заголовок `Libs/Collab`
     из модуля, если она определена в модуле; проверить, где объявлен
     `AuditEntry` — если в `i_collab_storage.h` модуля, вынести чистый
     struct в `Libs/Collab` и использовать в обоих местах), таблица
     `collab_invites` при необходимости на сервере (токены в headless-сервере
     проверяются владельцем/подписью — приглашения можно оставить шагом
     последующего улучшения, MVP-сервер принимает пользователей из
     `roles`/allowlist и TOFU-правил, о чём сказать честно в help сервера);
   - `ICollabRoomTransport` или прямая работа через интерфейс `IPeerTransport`
     + secure-E2E-сессию из п.1: `CollabRoomCore` получает на вход уже
     расшифрованные `(PeerId sender, ChannelId channel, QByteArray payload)`
     и отправляет через callback `sendSecure(peer, channel, payload)` — так
     ядро вообще не знает, GUI ли окружение или консоль;
   - часы `std::function<qint64()>` (в проде монотонные мс через `QElapsedTimer`
     из ядра, в тестах фейковые часы), чтобы все таймауты аренд/присутствия/
     выборов внутри ядра были детерминированными.
3. **Выделение `CollabRoomCore` (`src/Libs/Collab/room/collab_room_core.h/.cpp`):**
   - перенести в него чистую серверную обработку комнатного протокола:
     каталог (`ServiceCatalog`, `CatalogMessages` — request/response/changed),
     присоединение `joinService`/`sync-request`/`service-leave`, проверки
     `canPeerView`/`canPeerEdit` и права карточек из шага 20 (реализовать
     серверные права сразу на ядре, чтобы шаг 20 доделывал один серверный
     код, а не два!), выдачу `AccessMessages` (`access-effective`/`updated`/
     `denied`) и per-recipient проекцию контента, аренды `LockRegistry`,
     реплики `TextReplica` и `BoardCrdtState` (операции CRDT, снапшоты,
     `board-state` валидированный), чат (`ChatMessage`, журнал и раздача
     истории с `maxParticipants`), авторитет шага 21 (`AuthorityState` и
     выборы/transfer/handback, если шаг 21 уже выполнен — тогда выносить
     авторитет в ядро вместе с ним или делать шаг 23 после шага 21 и
     изначально переносить новый серверный код авторитета сразу в
     `CollabRoomCore`). Зависимости от шагов 20/21 учесть в порядке работ:
     шаг 23 выгоднее начинать **после** шагов 20 и 21, тогда серверная
     логика выносится уже исправленная, а не переносит с собой дыры.
   - `CollabHostService` в модуле становится **обёрткой/фасадом** над
     `CollabRoomCore` для локальных сервисов: сохраняет Qt-сигналы
     (`servicesChanged`, `boardStateChanged`, `accessChanged`, `chatMessageReceived`
     и т.д. — подписывается на колбеки ядра и переэмитит их, чтобы существующие
     виджеты `CollabWhiteboardDocument`, `CollabChatWidget`, `CollabServiceWidget`
     продолжили работать без переписывания), интеграцию с `DatabasesService`
     для открытия локального файла `board` по `storageRef` владельца (через
     реализацию `ICollabRoomStore`/callback в модуле), `UsersService` для
     локальной подписи (через `ICollabCrypto` и callback `subjectForPeer`),
     локальный список псевдонимов `CollabNamesService` для UI и хранение
     `ICollabStorage` через адаптер к `ICollabRoomStore`.
   - Объём переноса контролировать по приёмке: все существующие методы и
     сигналы публичного API `CollabHostService` (`collab_host_service.h`)
     **сохраняют сигнатуры** (кроме явно изменяемых в шагах 17–22), поэтому
     внешние виджеты, команды и тесты компилируются и проходят без массовой
     переписи вызовов. При слишком большом объёме делить 23.1 на два этапа:
     сначала перенести `board`/ACL/snapshot-путь и покрыть его тестами, затем
     чат/локи/authority (серверный `CollabRoom` требует всего их набора к
     моменту подшага 23.2).

### План 23.2 — цель `Servers/CollabRoom` и SQLCipher-хранилище

- **Файлы и CMake:**
  - новый каталог `src/Servers/CollabRoom/`:
    - `main.cpp` — `QCoreApplication`, `QCommandLineParser`, запуск `CollabRoom` (
      класс-сборщик `CollabRoom` сервера можно назвать `CollabRoomServer`,
      чтобы не конфликтовать с целью/namespace — цель CMake `CollabRoom`,
      исполняемый файл `CollabRoom.exe`, основной класс сервера `CollabRoomServer`
      в `collab_room_server.h/.cpp` внутри каталога цели, по конвенции имени
      файлов под класс);
    - `collab_room_server.h/.cpp` — собирает `GnsPeerTransport` (создаёт
      напрямую, не требует `CollabNetworkService` из модуля), E2E-сессию
      `Libs/Collab/e2e`, `CollabRoomCore` и SQLCipher `ICollabRoomStore`;
      проброс `TransportConfig` и проводка сигналов транспорта → E2E-сессии →
      ядро и обратно;
    - `sqlcipher_room_store.h/.cpp` — реализация `ICollabRoomStore` через
      прямой C API SQLCipher (`sqlite3_open_v2`, `sqlite3_key`/`PRAGMA key`,
      `sqlite3_exec`/prepared statements, WAL `PRAGMA journal_mode=WAL`) —
      **без** `DatabasesService` и `RedComplexDatabaseModule` (не поднимать
      профильную инфраструктуру рабочего стола в консольном процессе);
      свой минимальный номер версии схемы в таблице `room_schema_version`
      и применение миграций из встроенных SQL-строк или файлов рядом с exe
      (для серверного отдельного файла БД допустимы собственные миграции
      цели, не смешиваемые с пользовательской `collab.db`).
    - `CMakeLists.txt` по образцу `Rendezvous/CMakeLists.txt` (`qt_add_executable(CollabRoom ...)`):
      `find_package(ZLIB REQUIRED)` при необходимости (сжатие снапшотов, если
      используется) и `target_link_libraries(CollabRoom PRIVATE Qt6::Core
      Qt6::Network RedComplexCollab RedComplexNet RedComplexReplica
      RedComplexIdentity)` + `unofficial-sodium::sodium` (если нужна прямая
      линковка для символов E2E — проверить публичные ссылки `RedComplexCollab`)
      + SQLCipher библиотека (использовать тот же CMake target/`find_package`,
      которым слинкован код SQLCipher в модуле баз данных — найти точное имя
      в CMake файлах `CollabStorage`/модуля БД при реализации, не угадывать).
  - В `src/Servers/CMakeLists.txt` добавить `add_subdirectory(CollabRoom)`.
  - Каталог сценариев `bootstrap.yaml` и пользовательский реестр профилей
    Launcher для standalone `CollabRoom` **не нужны** — он автономный exe.

- **CLI и безопасность конфигурации `main.cpp`:**
  - `--port=<0..65535>` (`0` — эфемерный порт; фактический слушающий порт
    выводится в stdout одной строкой статуса и сохраняется в `--data-dir`
    конфигурации, чтобы сервис мог привязать постоянный внешний порт);
  - `--name="<имя сервера>"`, `--bind=<адрес>` (по умолчанию все IPv4;
    `GnsPeerTransport` сам делает `CreateListenSocketIP`);
  - `--data-dir=<каталог>` (обязательный или дефолт `./data/collab-room` —
    хранилище SQLCipher `room.db`, файл ключа, конфиг комнат, лог);
  - `--key-file=<путь>` — `IdentityKeys` сервера (для `peerId` в
    `GnsPeerTransport` и подписи handshake `signTranscript` через
    `Identity::sign`). Если файла нет — при первом старте сгенерировать новую
    пару `Identity`/`IdentityKeys` и сохранить с правами только владельца
    (`QFile::setPermissions(ReadOwner|WriteOwner)` + проверка на Windows
    ограниченного ACL; рекомендовать также шифрование ключа seed фразой
    пользователя через существующий `Identity` KDF, если в проекте уже
    есть метод сохранения ключей в `Libs/Identity` — проверить API и
    переиспользовать его, а не писать свой формат плоского seed);
  - ключ шифрования SQLCipher БД сервера: передавать файлом `--db-key-file`
    или переменной окружения (`COLLAB_ROOM_DB_KEY`), **не параметром
    `--password=...` в командной
    строке** (виден в списке процессов); при первом запуске, если ключа нет,
    генерировать 32 байта случайных из CSPRNG, сохранять hex в
    `--db-key-file` с правами только владельца и открывать БД ключом;
  - `--config=<файл комнат JSON или YAML>` — начальное описание одной или
    нескольких комнат/сервисов на сервере: массив `{ id, name, enabled,
    document: { id, class, title }, maxParticipants, visibility, trustMode,
    policy: [...], roles: { "user:<hash>": "owner|admin|..." }, boardState? }`
    (для `board` внешний `storageRef` файла владельца на сервере не
    используется: сервер хранит актуальную доску в своём `room.db` — при
    создании из `boardState` или пустой схемы доски с тем же `id`/`documentClass`
    формат `Board` JSON берётся из модели доски/тестового fixture без вызова
    `BoardView`; проверить, что базовый `fromJson` каркаса доски в `Libs/Board`
    для чистого JSON не нужен — серверу достаточно `BoardCrdtState(QJsonObject)`
    с валидным пустым каркасом `{"items":[],"connections":[],"lines":[]}`
    или сохранённым экспортированным JSON состояния);
  - флаг `--discovery=true|false` (дефолт `false` — даже у выделенного
    сервера LAN-обнаружение по умолчанию выключено согласно общему правилу);
  - флаг `--upnp` (после шага 19, использует headless `Libs/Net/nat` для
    домашнего размещения `CollabRoom` за роутером; на VPS с белым IP не
    нужен), параметр `--max-participants` общий потолок и глобальный
    `--max-peers` (диапазон `collab.maxPeers` 2–64 или повышенный на
    выделенном сервере — проверить: сейчас `collab.maxPeers` зажат максимумом
    64 в `SystemOption`; для «> 100 участников» у `CollabRoom` нет этого
    зажима, если сервер задаёт свой `TransportConfig.maxPeers` напрямую
    CLI-параметром, например `--max-peers` до 256 — не ограничивать сервер
    лимитом профиля настольного звена, но помнить модель отдачи 10.8: выше
    ~50–64 активных источников presence звезда `CollabRoom` упирается в его
    исходящий канал — для >100 активных курсоров серверу тоже нужны AOI
    и подписки/`fanout`, а не только широкий линк; честно указать в help);
  - режим конфигурации `--import-room=<файл экспорта>` — одноразовый импорт
    из GUI владельца: экспорт локального сервиса в файл JSON (дескриптор без
    локальных `storageRef` или с `board-state` снимком вложенным в экспорт,
    `AccessPolicy` JSON, `collab_roles` мапа ролей, `authority` owner,
    снапшоты чата последних N) выполняется небольшим методом/командой в GUI
    (можно добавить `collab-service action=export, id=<serviceId>, file=<path>` —
    запись через `QSaveFile` вне сети; тогда сервер `CollabRoom` поднимает
    комнату с полным содержимым и политиками, а владелец входит в неё по
    сети уже со своей ролью `owner`). Это снимает вопрос «как перенести
    существующий сервис пользователя на выделенную машину» без ручного SQL.

- **`TransportConfig` сервера и протокол с клиентами:**
  - собрать `TransportConfig` по образцу `buildUserConfig` в
    `collab_network_service.cpp` (обязательно скопировать точные
    `ChannelSpec`: `0 control` 64 КиБ, `1 document` 256 КиБ, `2 assets`
    64 КиБ, `7 presence` 16 КиБ — надёжности как там: каналы 0,1
    `ReliableOrdered`, канал 2 `Reliable`, канал 7 `Unreliable`), `appId`
    `"redcomplex.tools"`, `features` включая `"doc.text"`, `"doc.whiteboard"`,
    `"doc.chat"`, `"media.assets"`, `"collab.e2e.v1"` (иначе клиенты
    `CollabNetworkService::onPeerConnected` отключат сервер за отсутствие
    `collab.e2e.v1`!), `capabilities["collab.server"] = true`, `identity`
    сервера и `signTranscript` для подписи handshake;
  - прогон входящего `PeerConnection` внутри `GnsPeerTransport` сам выполняет
    handshake и каналы; сервер получает `onPeerConnected`/`onChannelOpened`/
    `onMessage` от транспорта и проводит их через E2E-сессию сервера в
    `CollabRoomCore`. Обязательный E2E `collab.e2e.v1` обеспечивается на
    сервере так же строго, как в `CollabNetworkService::onPeerConnected`
    (пир без E2E отключается), групповой `roomKey` и ротация при смене
    состава — через вынесенный в п.1 `CollabE2EGroup`/сессионный класс;
  - проверки `service.maxParticipants` (итог лимита комнаты
    `min(collab.maxPeers сервера, service.maxParticipants)`), `visibility`
    (`listed`/`private`/`invite`), `trustMode` (`open`/`guest-room`/`approval`)
    и ролей применяются тем же `CollabRoomCore` — `owner` из `roles` имеет
    полные права на свой сервис и не режется правилами `all` (инвариант 6);
  - клиент GUI подключается штатным способом, которого уже хватает:
    `collab-network action=connect, address=<IP сервера>:<порт>` → после
    рукопожатия и E2E клиент запрашивает каталог (`requestCatalog`) и видит
    комнаты `CollabRoom` в своём «Лобби» (`remoteCatalogs` уже заполняются
    для любого подключённого пира с каталогом), нажимает вход в `collab-lobby`
    и открывает сервисный чат/доску (после шага 17 вкладка сразу называется
    именем сервиса на сервере). Документ `collab-services` показывает только
    локальные сервисы клиента, а удалённые видны в «Лобби» — отметить в
    подсказке пользователям, что сервисы `CollabRoom` ищутся через «Лобби»
    узла `CollabRoom` или прямой `joinService` (`collab-service action=join,
    peer=<peerId сервера>, service=<id>`). При желании сделать короткий
    помощник `collab-service action=join, address=<host:port>, service=<id>`:
    сейчас `collab-service action=join` требует `peer=<hex>` и уже полученный
    каталог — добавить поддержку `address=<host:port>` (сначала
    `network->connectTo(address)`, затем после `peerConnected` и прихода
    `remoteCatalog` автоматический `joinService`) — это небольшое, очень
    полезное улучшение UX для `CollabRoom`, можно включить в шаг 23.

- **CRUD и администрирование сервисов на `CollabRoom` в MVP:**
  - редактирование содержимого документов, чат, курсоры, аренды, права на
    просмотр/редактирование работают через штатный протокол сразу;
  - создание/удаление **сервисов-комнат** на сервере в MVP — через файл
    `--config`/`--import-room` и перезапуск/команду перечитывания конфига
    (процесс сам себя может перечитать config атомарно по локальной консольной
    команде stdin: чтение строк `QTextStream` из `stdin` в `QCoreApplication`
    с `QSocketNotifier` на stdin или консольного потока чтения: поддержать
    команды `status`, `reload`, `quit` — это простой headless-интерфейс
    управления без сокетов RPC и без новых портов);
  - выдача ролей/прав на уже работающий сервис владельцем удалённо — опция
    следующего расширения (`collab-access` с `remote-peer` или админ-канал
    с проверкой `owner` `userHash`), в MVP при желании минимально добавить
    админ-операции `room-admin` только владельцу (`userHash` сессии равен
    `descriptor.owner`) для `set-role` и `set-access` — протокол `AccessPolicy`
    и `saveRole` уже есть в `CollabRoomCore`, если это вписывается в время
    шага; иначе честно оставить в плане подэтапом 23.3 и не обещать в критерии
    MVP. Полное владение политикой `room-admin` подписанной `owner` сессией
    полезнее для сценария «владелец управляет сервером из своего UI», поэтому
    предложить его в 23.3, а в критерии MVP ниже проверять CRUD/ACL через
    конфигурацию и права владельца на сам документ.

- **Персистентность, автосохранение и отказ сервера:**
  - `CollabRoomCore` при каждой применённой мутации доски/текста не обязан
    синхронно переписывать весь файл на диск на каждое движение мыши:
    изменения накапливаются в runtime-памяти и сбрасываются в SQLCipher
    снапшотом с дебаунсом (например раз в 2–5 с при наличии изменений +
    немедленный flush на `quit`/остановке через `QCoreApplication::aboutToQuit`
    и обработку корректного завершения, как `main.cpp` в `Rendezvous` +
    `QTimer` проверки внезапного закрытия — graceful shutdown через
    stdin `quit` / Windows console Ctrl handler или `QCoreApplication`
    close signal). Журнал чата пишется сразу append-операцией (мелкие
    сообщения, SQLite транзакция — копеечно), а также `uses`/роли пишутся
    синхронно до подтверждения клиенту;
  - при перезапуске `CollabRoom` загружает из SQLCipher включённые сервисы,
    `AccessPolicy`, `roles`, сохранённые эпохи/authority и последние снапшоты
    доски/текста → поднимает `GnsPeerTransport` на том же порту → сервисы
    доступны в каталоге без какого-либо открытого окна и без человека у экрана.

### Тесты и критерий готовности

- Подшаг 23.1 проверяется **существующими** тестами без их ослабления:
  полный набор `collab` и `TestEngine` зелёный после переноса
  `BoardCrdtState` и E2E в `Libs/Collab` и перевода `CollabHostService`/
  `CollabNetworkService` на общие классы; в CMake графе `RedComplexCollab`
  по-прежнему нет зависимости от `Qt6::Widgets`/`DocumentsUI`/`Libs/Board`
  (проверить `cmake --graphviz` или файл свойств линковки цели).
- Модульные тесты `CollabRoomCore` с тестовым `ICollabRoomStore` (in-memory
  `QHash`/структуры в памяти) и фейковой отправкой транспорта:
  два пира запрашивают сервис, получают `access-effective` и снапшот, права
  `deny` отклоняются ядром одинаково для вызова из GUI-обёртки и напрямую.
- Интеграционный тест `Servers/CollabRoom` (тестовый `.cpp` внутри
  `src/Servers/CollabRoom/tests/` или цель в `tests/collab` — по структуре
  проекта тесты живут в `tests/`, либо тест headless-класса `CollabRoomServer`
  из `Servers/CollabRoom` с библиотечной целью `CollabRoomCoreLib` без `main.cpp`
  и тонким `main.cpp` для exe; рекомендуется выделить статическую цель
  `CollabRoomServerCore` внутри каталога `src/Servers/CollabRoom` или тестировать
  `CollabRoomCore` напрямую в `TestCollabNetwork`, а exe проверить smoke-тестом
  процесса):
  - процесс `CollabRoom.exe` (или тестовый запуск `CollabRoomServer` в
    отдельном потоке с `QCoreApplication` event loop теста — `GnsRuntime`
    singleton позволяет только одну идентичность на процесс, поэтому для
    реального GNS-прогона клиента и сервера запускаем **`CollabRoom.exe`
    дочерним процессом через `QProcess`**, а клиент — в процессе теста
    `TestCollabNetwork`/`TestNet` со своей идентичностью);
  - `QProcess` поднимает сервер на свободном `--port` и временном `--data-dir`
    с тестовым ключом, клиент на loopback/localhost подключается через
    `CollabNetworkService` (E2E обязателен), получает каталог, видит сервис
    `CollabRoom`, делает `joinService` и получает доску; правка карточки
    клиентом применяется на сервере;
  - гость без права `content.edit` получает `access-denied` и на прямой
    операции; неавторизованный узел с пустым/неправильным паролем комнаты
    (если задан `--room-password-file`) отклоняется handshake;
  - `CollabRoom.exe` корректно завершается (`quit` через stdin или сигнал
    завершения процесса через тестовый метод), затем запускается **второй раз**
    с тем же `--data-dir` на том же порту → сервис снова в каталоге и доска
    содержит карточку, добавленную перед перезапуском;
  - smoke-проверка headless: в процессе сервера нет окон `QWidget` (в коде
    `main.cpp` и `CollabRoomServer` вообще не создаётся `QApplication`, только
    `QCoreApplication` — проверка компиляцией и запуском exe без дисплея/
    с `QT_QPA_PLATFORM=offscreen` или без GUI вообще).
- Критерий ручной приёмки: `CollabRoom.exe` на отдельной машине с хорошим
  каналом держит комнату после закрытия ноутбука владельца (ведущий — сам
  `CollabRoom`); владелец с другого ноутбука подключается по `IP:port` и
  продолжает работу без переноса состояния вручную.

## 29. Шаг 24. Метрики, диагностика, нагрузочный тест и финальная синхронизация документации

> **Статус на 2026-12-30: реализовано в коде и проверено автотестами (с уточнениями
> о границах ручных проверок ниже).**
> - Метрики: добавлены `failover.duration_ms` (gauge последнего значения,
>   не обнуляется периодическим `refreshMetricGauges`) и `failover.duration_sum`
>   (counter суммы мс), реальные `nat.mapped` (gauge), `nat.mappings` и
>   `nat.failures` (counters, считаются по переходам `mappingChanged`), `nat.cgnat`
>   (gauge) и `net.relayed` (gauge активных GNS-сессий с флагом
>   `k_nSteamNetworkConnectionInfoFlags_Relayed` через новый
>   `GnsPeerTransport::relayedConnectionCount()` и `CollabNetworkService::relayedSessionCount()`).
>   Имена плоские (в `MetricsService` нет label-map) — параметр `nat.cgnat` вынесен
>   в отдельную плоскую метрику gauge, как и предписывал план. Таблица всех метрик —
>   в разделе 15 и краткая сводка `redcomplex.collab.*` добавлена в
>   `docs/metrics/README.md`.
> - Команда `collab-diagnostics`: по умолчанию прежние таблицы `ConsoleTable`
>   (плюс строки `collab.discovery`, NAT, relayed и сервисные строки статуса
>   авторитета, копии резерва и fanout). Новый параметр `format=json` печатает
>   ровно один компактный JSON-объект (`CollabHostService::diagnosticSummary()`)
>   через `controller->print(QString)` — без токенов, ключей подписи, матрицы
>   ACL (`policy`/`rules`), содержимого карточек/чата (`text`/`content`/`payload`)
>   (проверено рекурсивным тестом по ключам JSON).
> - `DiagnosticsService` и связка без нарушения слоёв:
>   `DiagnosticsService` (модуль `DiagnosticsModule`, без знания о Collab) получил
>   `BundleContributor` (`std::function<QJsonObject()>`), `registerBundleContributor`
>   и `unregisterBundleContributor` с хранением в `QMap` под `QMutex`. Пустые
>   ключи и зарезервированные `profile`/`previousCrash` отклоняются. `buildBundle`
>   копирует список contributors под замком, вызывает каждого вне замка в
>   `try/catch (std::exception) / catch (...)` и складывает результат в `extra`
>   (ошибка одного contributor пишется как `{ "error": ... }` в его ключ и не
>   ломает архив; формат ZIP и `DiagnosticsBundle` не менялся). В манифесте секция
>   лежит по пути `extra.collab` (`manifest["extra"]["collab"]`).
>   Регистрация — в `ServicesFactory` (`src/Executable/RedComplexLauncher/services.cpp`) в фабрике
>   `CollabHostService`: до первого создания `CollabHostService` contributor не
>   регистрируется и сеть ради диагностики не создаётся; после создания
>   регистрируется лямбда с `QPointer<CollabHostService>` (при разрушении хоста
>   `unregisterBundleContributor("collab")` и `QPointer` становится `nullptr`).
> - Тесты шага 24: `testBuildBundle_ContributorsAreSafeAndNamespaced` в
>   `TestDiagnostics` (независимое чтение ZIP через zlib — секции `extra.collab`,
>   изоляция `std` и не-`std` исключений, защита `profile`/`previousCrash` и
>   unregister), `testDiagnostics_CollabSummaryJsonAndMetrics` (снимок без
>   запрещённых ключей и `format=json` через сигнал `outputRequested`, табличный
>   режим не сломан), `failover.duration_ms > 0` и сохранение значения после
>   `qWait(1300)` добавлены в `testAuthority_ThreeNodeAutoFailoverAndRejoin`.
> - Нагрузочные тесты (три уровня плана):
>   1. Модельный `TestCollab::testFanoutLoad_Model60And120Nodes`: 60 и 120 зрителей
>      на чистом `FanoutRouter` (ширина 8 и 14, все с согласием на роль в модели):
>      проверены отсутствие петель (`parentOf` доходит до leader за ≤ 4 шагов),
>      ширина ветви ≤ `fanoutWidth`, отдача корня в `relay-tree` в ≥ 5 раз ниже
>      звезды (фактически около 8× на 60 и ~15× на 120); 300 модельных шагов по
>      100 мс (30 с модельного времени при 10 Гц) с дедупликацией повторной
>      доставки и памятью дедупа ≤ 4096 ключей; AOI в `star` отсекает дальние
>      области; latest-wins на медленном узле ограничивает очередь числом
>      источников; TTL 5000 мс удаляет молчащий узел.
>   2. Живой `TestCollabNetwork::testPresence_Load16NodesLiveLoopback`: лидер и
>      16 клиентов на реальных `LoopbackTransport` (`maxPeers=64`,
>      `maxParticipants=64`, `aoi=false`) шлют курсоры настоящими `QTimer` с
>      интервалом 100 мс (10 Гц) в общем Qt event loop до дедлайна 12 с.
>      Проверяются доставка ≥ 12 получателям по ≥ 10 курсоров и полный набор
>      курсоров у ведущего, рост counter `presence.messages` и монотонность
>      `presence.dropped`, удаление курсоров отключённых пиров у ведущего по
>      `peerDisconnected`. Тест выполняется быстро (~1,5–2 с реального времени).
>   3. Ручной многопроцессный стенд 50+ клиентов на нескольких машинах здесь **не
>      выполнялся**. Процедура ручной приёмки: поднять `CollabRoom.exe`
>      (`--port=<порт> --data-dir=<каталог> --config=rooms.json` с комнатой
>      `trustMode=open` и широким лимитом `maxParticipants`) на машине с хорошим
>      каналом; с нескольких машин (или тестовым генератором на `LoopbackTransport`
>      в отдельном процессе, где каждый клиент имеет свои ключи и `maxPeers` достаточен)
>      подключить ≥ 50 клиентов, открыть сервис и отправлять presence 10–12 Гц
>      30–60 с; сравнить `TransportStats` сервера (`bytesSent`/`bytesReceived`/
>      `messagesDropped`) и снимок `redcomplex.collab.*` (`collab-diagnostics
>      format=json` у клиентов/оператора) в режимах `star` и `relay-tree` с
>      включённым `collab.fanoutRelayAllowed` на части клиентов. Для `star`
>      ожидается отдача корня ~N копий на курсор и уменьшение при AOI; для
>      `relay-tree` отдача корня падает до числа релеев + прямых детей без роста
>      `messagesDropped` и памяти очередей.
> - Документация синхронизирована: этот файл (шапка, фактическое состояние,
>   сводная таблица, разделы 1, 5, 11.1–11.2, 12, 13, 15, 19, 20, 18.2 и статусные
>   блоки 21–29), [ADR сети](../networking/README.md) (якорь «Дополнение к ADR от
>   2026-12-16» сохранён без изменения текста заголовка), README CollabModule,
>   `docs/board/README.md`, `docs/database-types/README.md`, `docs/README.md`,
>   `docs/documents/README.md` и `docs/metrics/README.md`.
> - Результат приёмочного прогона на 2026-12-30: наборы `collab` (3/3 exe),
>   `net` (1/1), `ui` (7/7, включая отдельный запуск
>   `TestUiZones::documentContentDoesNotStretchWindow` — 3 passed, 0 failed),
>   `engine` (1/1), `board` (1/1), `diag` (2/2: `TestDiag` и `TestDiagnostics`),
>   `replica` (1/1), `identity` (1/1) — все **100% tests passed**. Сборка
>   `RedComplexLauncher.exe` и `CollabRoom.exe` проходит. Полный прогон всех 37 тестовых
>   исполняемых файлов репозитория в одной команде дал 36/37 passed
>   (`TestCollabNetwork` — 45 с, passed): единственное падение — внешний тест
>   записи минидампа `TestDiag::testCrash_HelperProcessCrashProducesDump`
>   (`report.hasDump()` false, `Libs/Diag` crash-код этим планом не менялся);
>   слот сразу прошёл дважды подряд при одиночных повторах (~0,2 с) и прошёл при
>   повторном полном прогоне набора `diag` (2/2). Других падений нет.


### 1. Метрики `redcomplex.collab.*`

Обёртки `metricCounter` и `metricGauge` уже есть в `CollabHostService::Private`
(используют `MetricsService::active()`, которая при отсутствии просто
пропускает запись без падения). Публичный API `MetricsService` включает
`addCounter(name, delta, unit, ...)` и `addGaugeProvider(...)` — оставить
существующие локальные обёртки, не плодить параллельные способы записи.

Проверить и довести набор:

- **Уже работающие 8:** `.services`, `.peers`, `.locks.held`, `.policy.revision`
  (gauges) и `.denied`, `.failover.count`, `.presence.messages`,
  `.presence.dropped` (counters). В шаге 20 при добавлении серверных
  `denied` новых типов проверок счётчик `.denied` растёт и на них.
- **`redcomplex.collab.failover.duration_ms`** (шаг 21/24):
  - публиковать длительность последнего failover в миллисекундах (и при
    желании накопительную сумму через `failover.duration_sum` counter +
    `failover.count`, чтобы внешний агент мог считать среднее — выбрать
    согласованный набор и описать в `docs/metrics/README.md` либо профильном
    README Collab; проверить, есть ли `docs/metrics/README.md` — в AGENTS
    карта есть, значит при изменении набора метрик обновить и его при
    наличии описания имён метрик там);
  - точка старта — монотонная отметка начала отказа ведущего (`failed(now)`/
    потеря сессии ведущего, время фиксации сохраняется в `failureDetectedAt`
    на сервисе); точка конца — локальное подтверждение нового ведущего и
    применение перепривязки (`Running` и `hostPeer` уже новый, получены
    `access-effective`/начальный снимок у клиента; на самом новом лидере —
    момент коммита и готовности принимать правки). Считать через `QElapsedTimer`,
    а не разницу стенных часов; если failover не был (обычная работа) —
    значение не перезаписывается нулями (не сбрасывать на `0` на каждом
    `updateMetrics`, иначе график всегда ноль).
- **`fanout.relays` и `fanout.copies`** — после шага 22 отражают реальную
  модель дерева (не константный `0` при активном дереве), тип каждой метрики
  (gauge vs counter) зафиксирован в описании и соответствует коду вызова.
- **Метрики NAT / интернет-пути (шаг 19):**
  - `redcomplex.collab.nat.mapped` (gauge `0`/`1` — активен ли маппинг
    порта шлюза), `redcomplex.collab.nat.mappings` (счётчик успешно созданных
    маппингов), `redcomplex.collab.nat.failures` (счётчик ошибок UPnP/NAT-PMP
    и `cgnat/double-nat` состояний по отдельному лейблу? В `MetricsService`
    сигнатура без label-map — имена метрик плоские, поэтому не вводить
    сложные лейблы, а плоские имена `.failures` и `.cgnat` gauge состояния);
  - счётчик активных relayed-коннекций `redcomplex.collab.net.relayed`
    (gauge по `k_nSteamNetworkingConnectionInfoFlags_Relayed` в
    `GetConnectionInfo` подключённых пиров) — пользователь видит, сколько
    сессий сейчас идёт через релей, а не напрямую. Метрики NAT можно
    реализовать в шаге 19 и здесь только сверить их присутствие в сводке.
- Все метрики перечислены в описании `collab-diagnostics` и в разделе 15
  этого файла (обновить таблицу раздела 15 при закрытии шага — убрать ❌/🟡).

### 2. Диагностика: `collab-diagnostics` и архив `DiagnosticsService`

**Команда `collab-diagnostics`:**

- Сейчас печатает общую сводку, по сервису — имя/enabled/epoch/политику/
  presence/leader и таблицу всех метрик `redcomplex.collab.*`. Расширить:
  - строки глобального автообнаружения: `collab.discovery` значение и
    фактический ли `LanDiscovery` активен (не путать с `collab.enabled`);
    NAT-режим, статус маппинга, внешний `host:port` (если открыт), признак
    `double-nat/cgnat`, число сессий через relay;
  - в строках сервиса добавить `status` авторитета (`running`/`standby`/
    `degraded`/`no-leader`), `mode`/`hot`/`cold` резерва и
    `hasStandbyCopy`, активный `fanout` и `topologyRevision`;
  - параметр `format=table|json` (по умолчанию `table`, текущее поведение
    сохраняется): `format=json` выводит один компактный JSON-объект
    `controller->print(QString::fromUtf8(QJsonDocument(summary).toJson(QJsonDocument::Compact)))`
    с теми же полями (удобно скриптам и проверке тестом без парсинга
    `ConsoleTable`), `help()` обновить. В JSON не включать токены, ключи,
    содержимое документов и полный ACL.

**Попадание Collab в `DiagnosticsService::buildBundle` без нарушения слоёв:**

- Проверено: `DiagnosticsService::buildBundle` (`Content/DiagnosticsModule/services/diagnostics_service.cpp:116-144`)
  собирает `DiagnosticsBundleRequest` и пишет `extraManifest` в манифест через
  `DiagnosticsBundle::write` (`src/Libs/Diag/bundle/diagnostics_bundle.h` —
  `extraManifest` уже поддерживается записью ZIP). При этом
  `DiagnosticsService` ничего не знает о `CollabHostService` (и знать не
  должно: не вводить зависимость `DiagnosticsModule` → `CollabModule`).
- Связать их в **`Launcher`**, который уже знает оба сервиса и отвечает за
  композицию (`src/Executable/RedComplexLauncher/services.cpp` `ServicesFactory` / `app_controller.cpp`):
  1. В `DiagnosticsService` (`diagnostics_service.h/.cpp`) добавить:
     - `using BundleContributor = std::function<QJsonObject()>;`
     - `void registerBundleContributor(const QString& key, const BundleContributor& contributor);`
     - `void unregisterBundleContributor(const QString& key);`
     - хранить `QMap<QString, BundleContributor>` в `Private` (поток один —
       GUI/основной, вызов `buildBundle` тоже из основного потока; если
       `buildBundle` когда-нибудь вызывается в фоне, защитить `QMutex` или
       выполнять сбор contributor на потоке GUI перед передачей в worker —
       для текущего синхронного `buildBundle` в потоке вызывающего достаточно
       защиты от гонки `QMutexLocker` при копировании списка contributors).
  2. В `buildBundle` после заполнения `extra` скопировать список ключей и
     функций и для каждого ключа выполнить `contributor()` под
     `try { ... } catch (const std::exception& e) { ... } catch (...) { ... }`
     (ошибка одного источника записывает в `manifest[key] = { "error": "..." }`
     и не мешает остальным полям архива). Результат объединять в `extra` под
     безопасным именем ключа (`key = "collab"`, проверка непустого key и
     защита от перезаписи штатного `profile`/`previousCrash` — namespace
     ключей contributors вроде `sections` не нужен, но запретить ключи
     `profile`/`previousCrash`). Затем `request.extraManifest = extra;` и
     существующий `DiagnosticsBundle::write` — **формат `Libs/Diag` и код
     записи ZIP менять не нужно вообще**.
  3. Регистрация в `Launcher` (при инициализации сервисов после того, как
     `ServicesRegistry` готов создавать оба сервиса — не создавать тяжёлый
     `CollabHostService` на старте только ради регистрации, если он ещё не
     нужен! Использовать ленивый доступ или проверить: `ServicesRegistry::get<T>()`
     создаёт сервис при первом обращении — если `DiagnosticsService`
     регистрируется при старте и тут же вызвать `get<CollabHostService>()`
     только для захвата указателя в `QPointer`, `CollabHostService` создастся
     на старте. Это допустимо? В текущем приложении `CollabHostService`
     и так создаётся `WidgetsBuilder` при регистрации фабрик или при первом
     открытии сети — проверить `services.cpp`. Чтобы точно не менять
     ленивость старта, регистрировать contributor из самого `CollabModule`
     при создании `CollabHostService` или регистрировать лямбду с
     `LazyPtr<CollabHostService>`/`ServicesRegistry*` — но `ServicesRegistry`
     в `Libs/Engine` не должен линковаться к `DiagnosticsService` модуля.
     Лучший путь без смены ленивости: `ServicesFactory` регистрирует фабрику
     `DiagnosticsService`, в которую после создания передаётся
     `ServicesRegistry*` (или `std::function<void()>`), а сам contributor
     регистрируется при первом создании `CollabHostService` в его фабрике
     `ServicesFactory` (`registerFactory<CollabHostService>([this] {
        auto host = std::make_unique<...>();
        if (auto* diag = get<DiagnosticsService>()) { ... QPointer ... }
        return host;
     })`) — тогда до первого создания `CollabHostService` contributor просто
     отсутствует в bundle (сеть/Collab никогда не использовались — секция
     `collab` в манифесте отсутствует или содержит `{ "initialized": false }`
     через заранее зарегистрированную лямбду с `QPointer` на `QObject`
     реестра, что ещё чище). Выбрать простой и безопасный вариант:
     зарегистрировать лямбду один раз в конструкторе/фабрике сервисов с
     указателем на `ServicesRegistry` и `QPointer<CollabHostService>`?
     Проще: регистрация в фабрике создания `CollabHostService` с `QPointer`
     на созданный `host` — когда Collab не создавался, в манифесте нет
     секции `collab` (или пишется статическая ленивая заглушка без создания
     сервиса), что корректно и не будит сеть). При разрушении `host`
     `QPointer` сам становится `nullptr` — лямбда возвращает `{}` и не
     обращается к мёртвому объекту даже до `unregister`.
  4. Содержимое секции `collab` (`host->diagnosticSummary()` — новый метод
     возвращает `QJsonObject` без зависимости от UI):
     - состояние сети (bool enabled/running, порт, peerId короткий, E2E
       активен, `discovery` настройка/фактический статус, NAT status без
       лишнего публичного адреса? Внешний адрес маппинга полезен для
       диагностики NAT — он принадлежит самому пользователю профиля, и
       архив отправляется пользователем вручную; включить внешний адрес
       только в `collab.nat` секцию, не в маяки);
     - транспортные счётчики `network->stats` (если доступны через
       `TransportStats`: байты/сообщения/отброшенные) и число пиров, список
       подключённых пиров сокращённо (`peerId` первые 8–12 hex, RTT, тип
       пути `direct`/`relayed`, время сессии, без полного ACL и без `box`
       ключей);
     - массив сервисов: `id`, `name`, `enabled`, `state`, `maxParticipants`,
       `trustMode`, `authority` (`epoch`, `owner` укороченно, `leader`,
       `status`, `successors` count/режимы), число подключённых к сервису
       пиров, число удерживаемых locks и `policy.revision` (не сама матрица
       `AccessPolicy` и не список `user:<hash>` политики — количество
       правил достаточно; если для диагностики прав нужны субъекты — только
       короткие префиксы хэшей и только с явной отметкой, лучше в v1
       не включать полный ACL совсем);
     - снимок численных метрик `redcomplex.collab.*` и последние N (например
       50) записей аудита/соединений только уровня события, причины отказа и
       времени — предварительно пропущенные через тот же фильтр маскирования
       `token` (из шага 18) и **без `text`/`content`/`payload`** сообщений
       чата и карточек.

### 3. Нагрузочный тест presence 50+ и проверка масштаба

Важно сделать тест детерминированным и не сделать CI нестабильным из-за
сотен настоящих таймеров/сокетов в одном процессе (плюс ограничение
`GnsRuntime` — один `identity` на процесс, поэтому 50 разных реальных GNS-пиров
в одном процессе с разными ключами не создать без сетевого транспорта loopback
или child-процессов!).

Трёхуровневый подход:

1. **Модельный детерминированный тест 50–200 узлов (в обычном наборе `collab`):**
   - реализовать тест на чистой модели маршрутизации (`FanoutRouter` + модель
     presence-очередей/AOI, либо лёгком интерфейсе `IPresenceFanoutEndpoint`,
     через который `LoopbackTransport` заменяется очередью в памяти без
     `QTimer` реального времени — передавать `nowMs` вручную циклом
     шагов по 100 мс). На `LoopbackNetwork` с инъекцией фейковых часов или
     модельном симуляторе 50–200 участников, каждый шлёт курсор 10–12 Гц
     в течение модельных 30 секунд (300 кадров на участника, с реальными
     перемещениями и прямоугольниками `view`);
   - проверить метрики модели: отсутствие бесконечного роста очередей и
     памяти (при искусственном backpressure у медленного узла устаревшие
     кадры отбрасываются latest-wins, а не копятся), корректность TTL
     исчезновения молчащих узлов за ≤ TTL+дельта, доля AOI-исключённых
     доставок (при включённом AOI в `star` кадры не идут тем, чей `view`
     далеко от курсора), и сравнение суммы исходящих кадров/байт **ведущего**
     в `star` против `relay-tree` (для 60–100 участников отдача ведущего
     падает на порядок величины по расчёту модели).
2. **Интеграционный сокетный тест умеренного размера (8–16 узлов, набор `net`
   или `collab` с жёстким общим таймаутом теста ~15–20 с):**
   - несколько реальных `LoopbackTransport` узлов (они могут иметь разные
     `PeerId`, потому что `LoopbackNetwork` не использует `GnsRuntime`
     singleton!) с реальным `QTimer` отправки ~10 Гц в течение 1–2 секунд
     реального event loop (используя `QTRY_VERIFY` с дедлайном, а не
     `QThread::msleep` фиксированного ожидания); проверка, что кадры дошли,
     метрики `presence.messages` и `presence.dropped` монотонны и
     корректны, `presence` ушедших пиров удалён за TTL. Это проверяет
     реальный Qt event loop и сигналы без хрупких 50 процессов.
3. **Ручной многопроцессный стенд (выполняется на приёмке шага, инструкция и
   ожидаемые числа фиксируются в отчёте шага):**
   - два режима: (a) два процесса `RedComplexLauncher.exe` на двух реальных машинах
     (или два процесса на одной машине с разными профилями и разными
     `userHash` — не одним аккаунтом, см. риск 2) для проверки failover
     и NAT, и (b) 50+ клиентских соединений к `CollabRoom` через тестовый
     генератор нагрузки (отдельная функция/режим `CollabRoom --bench` или
     небольшой скрипт/утилита, создающая 50 loopback-подключений с разными
     ключами — loopback `IPeerTransport` к одному серверу на `LoopbackNetwork`
     не ограничен одним GNS `identity` на процесс, поэтому можно поднять один
     сервер `CollabRoom` на `LoopbackTransport` и 50–100 клиентов на
     `LoopbackTransport` в отдельном тестовом процессе нагрузки без GUI! Это
     отличный способ получить реальные `IPeerTransport` 50+ пиров и настоящие
     сетевые сообщения JSON presence, не требуя 50 процессов и не упираясь
     в `GnsRuntime` — описать этот путь как основной способ настоящего
     транспортного нагрузочного теста). Снимать `TransportStats`
     (`bytesSent`/`bytesReceived`, `messagesDropped`) у сервера и
     `MetricsService::snapshot()` до/после прогона.

### 4. Обновление документации (закрытие шага 24 и документной части шага 10)

Выполнить все пункты раздела 19 (проверка по факту реализации):

- Этот `docs/collab-servers/README.md`:
  - обновить шапку статуса и раздел «Фактическое состояние» (или написать
    «Ревизия N: выполнено …» с реальной датой), заменить 🟡/❌ на ✅ только
    для пунктов, по которым действительно пройдены тесты, а не «код написан»;
  - убрать устаревшие пометки «план шага 16/17/18», синхронизировать разделы
    5 (таблица всех новых параметров `collab.*` — `discovery`, `natMode`,
    `stunServers`, `fanoutRelayAllowed`, `fanoutWidth`, `fanoutThreshold`,
    дефолты и границы), 6, 9.2/12 (формат presence — если остался JSON,
    честно оставить JSON в описании реализации, не обещать бинарный 40–80 Б),
    10.2 (фактические таймауты `AuthorityTimings` и кворум-правило для 2 узлов),
    11.1 (список документов с `collab-invites` и реальные переменные контекста),
    11.2 (актуальные команды, включая `action=discovery`, `action=nat`,
    `collab-invite action=open`, `collab-service action=join` с `address` и
    `collab-authority transfer|handback`/`mode=cold`), 12 (новые сообщения
    `p2p-signal`, `standby-offer`/ответы, `fanout-*` и их каналы/поля/подписи),
    13 (миграции `collab` и тегов `documents` и БД сервера), 15 (тесты и
    метрики со ссылкой на реальные прогоны с датой, числом функций в каждом
    исполняемом файле и командой запуска).
- [ADR сетевого слоя](../networking/README.md) — интернет P2P: реальная
  поддержка UPnP/NAT-PMP/IPv6 и ICE custom signaling, честный статус SDR
  (недоступен в open-source сборке), TURN/relay настройки пользователя,
  исправленный статус вложений и серверов.
- `src/Content/CollabModule/README.md` — актуальный состав классов и путей
  (перенесённые в `Libs/Collab` `BoardCrdtState` и E2E), поведение `collab-network`
  (`collab.discovery` и NAT), `collab-invites`, имена вкладок, покарточные
  права и presence на доске, отказоустойчивость и заместители, `relay-tree`,
  команда `collab-diagnostics format=json` и секция `collab` в диагностическом
  архиве. Убрать там старые ошибочные утверждения про `board-state` и
  неработающий оверлей.
- [Board](../board/README.md) — завершённая серверная проверка прав карточек
  и read-only панорама/зум, сетевая модель доски.
- [Типы БД](../database-types/README.md) и `src/Configurations/database_types/*.yaml`
  — схемы и миграции совпадают с документом; теги `collab-invites`.
- [Индекс документации](../README.md), [документы](../documents/README.md) и
  [метрики](../metrics/README.md) (если файл описывает имена метрик —
  проверить содержимое перед правкой, не дублировать описание) — строки
  `collab-servers`, `collab-invites`, новые метрики и параметры диагностики.
- Проверка внутренних Markdown-ссылок: убедиться, что относительные пути
  (`../networking/README.md`, `../database-types/README.md`, `../metrics/README.md`,
  `../documents/README.md` и якорь дополнения ADR в шапке) существуют в
  рабочем дереве; якорь дополнения в `docs/networking/README.md` не менялся
  (проверить поиском заголовок «Дополнение к ADR от 2026-12-16» при правке
  этого файла).

### 5. Команды проверки для приёмки шага

Все команды — из корня репозитория в PowerShell (штатные скрипты сами выставляют
`QT_PLUGIN_PATH` и окружение):

```powershell
# Целевые наборы с пересборкой
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-tests.ps1 -Suite collab
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-tests.ps1 -Suite net
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-tests.ps1 -Suite ui
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-tests.ps1 -Suite engine
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-tests.ps1 -Suite diag

# Критический инвариант ширины/размера окна отдельно, на уже собранном наборе
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-test.ps1 TestUiZones -NoBuild -TestFunction documentContentDoesNotStretchWindow

# Если в шаге затронуты общие службы/команды Launcher — полный прогон
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-tests.ps1
```

Дополнительные ручные проверки, которые автотест не заменяет:

- `netstat` / `Get-NetUDPEndpoint -OwningProcess <pid>`: при выключенной
  сети нет UDP-сокета узла и маяка; при включённой сети и `collab.discovery=false`
  нет мультикаст-группы `239.255.77.77:48610` и исходящих маяков, но порт
  GNS слушается и принимает ручное подключение.
- Реальный роутер за NAT провайдера (шаг 24 полевой стенд из раздела 24) и
  реальный двухпроцессный сценарий failover (шаг 21) с наблюдением баннеров,
  названий вкладок и восстановления работы без растягивания окна.
- Ручная распаковка/просмотр `manifest.json` созданного через «Диагностику»
  архива: секция `collab` есть, токенов приглашений, полного ACL и текста
  карточек/сообщений в ней нет.

Правило каждого шага (16–24): минимальное изменение по стандартам
`AGENTS.md` и `docs/development/style.md` → код + поведенческие тесты на
изменяемый контракт → зелёный целевой набор тестов и инвариант окна для UI →
короткая запись с фактическим результатом прогона в разделе 20 этого файла и
обновление затронутых разделов здесь и в `src/Content/CollabModule/README.md`.
Не помечать шаг ✅ по одному факту написанного кода без прогона тестов и
проверки критерия «Готово, когда».
