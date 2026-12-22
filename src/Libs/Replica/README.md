# Replica

Общий движок репликации для журналов и CRDT-документов. Библиотека не
знает предметную область: чат, аудит, доска и другие потоки используют
один конверт операций, одно хранилище и один механизм синхронизации,
а правила слияния задаются стратегией.

## Структура

- `README.md` — общее описание.
- `i_operation_store.h` — интерфейс журнала операций.
- `i_snapshot_store.h` — интерфейс снапшотов.
- `i_replica_strategy.h` — интерфейс правил реплики.
- `replica/replica_op.*` — конверт операции.
- `replica/replica_sync.*` — запросы и ответы синхронизации, транспорт.
- `replica/replica_engine.*` — общий движок.
- `in_memory/in_memory_stores.*` — хранилища для тестов и локального режима.
- `journal/journal_strategy.*` — append-only журнал (чат, аудит).
- `crdt/crdt_state.h` — контракт доменного CRDT-состояния.
- `crdt/crdt_strategy.*` — стратегия CRDT для движка.
- `crdt/lww_map_state.*` — готовое LWW-отображение для позиций/размеров.

## Слои

- `ReplicaOp` — операция: `id`, `streamId`, `actor`, `actorSeq`,
  `serverSeq`, `clock`, `type`, `payload`.
- `IOperationStore` — журнал операций и выборка хвоста после
  переподключения.
- `ISnapshotStore` — снапшот материализованного состояния.
- `IReplicaStrategy` — доменные правила:
  - `JournalStrategy` — append-only журнал для чата и событий;
  - `CrdtStrategy` + `ICrdtState` — CRDT-состояние доски.
- `ReplicaEngine` — дедупликация, `serverSeq`, pending-очередь,
  загрузка снапшота и хвоста, применение операций.
- `IReplicaTransport` — отправка операций и запрос синхронизации.

## Пример

```cpp
auto strategy = std::make_unique<JournalStrategy>();
JournalStrategy* journal = strategy.get();

ReplicaEngine chat(
    QStringLiteral("chat:svc-1"),
    QStringLiteral("alice"),
    std::make_unique<InMemoryOperationStore>(),
    std::make_unique<InMemorySnapshotStore>(),
    std::move(strategy),
    /*authoritative*/ true);

ReplicaOp message;
message.type = QStringLiteral("message");
message.payload = QJsonObject{
    { QStringLiteral("text"), QStringLiteral("привет") },
};

QString error;
chat.appendLocal(message, &error);
chat.saveSnapshot(&error);
```

Для доски реализуется `ICrdtState` с LWW/OR-Set правилами, а
`CrdtStrategy` подключает его к тому же движку.

## Синхронизация

Клиент отправляет `ReplicaSyncRequest` с `lastServerSeq`/version vector.
Сервер отвечает `ReplicaSyncResponse` со снапшотом и хвостом операций.
`ReplicaEngine::applySyncResponse()` применяет операции с дедупликацией.

## Ограничения текущего этапа

- В памяти реализованы `InMemoryOperationStore` и `InMemorySnapshotStore`.
- SQLite-хранилище (`collab_ops`/`collab_snapshots`) — следующий слой.
- `IReplicaTransport` пока контракт; адаптер к `CollabNetworkService`
  подключается отдельно.
- Доска продолжает использовать старый снапшотный путь, пока
  `CrdtStrategy` не будет подключена к её операциям.
