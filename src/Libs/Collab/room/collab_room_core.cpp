#include "Libs/Collab/room/collab_room_core.h"

#include "Libs/Collab/access/access_messages.h"
#include "Libs/Collab/access/document_rights.h"
#include "Libs/Collab/access/room_board_rules.h"
#include "Libs/Collab/board/board_crdt_state.h"
#include "Libs/Collab/board/board_messages.h"
#include "Libs/Collab/board/board_replica.h"
#include "Libs/Collab/catalog/catalog_messages.h"
#include "Libs/Collab/chat/chat_journal.h"
#include "Libs/Collab/chat/chat_sync_messages.h"
#include "Libs/Collab/collab_messages.h"
#include "Libs/Collab/locks/lock_messages.h"
#include "Libs/Collab/locks/lock_registry.h"
#include "Libs/Collab/text_replica.h"
#include "Libs/Collab/whiteboard_replica.h"
#include "Libs/Net/net_types.h"
#include "Libs/Replica/in_memory/in_memory_stores.h"

#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QMap>
#include <QSet>
#include <QUuid>

#include <algorithm>

namespace {

constexpr ChannelId kChannelControl = 0;
constexpr ChannelId kChannelDocument = 1;
constexpr ChannelId kChannelPresence = 7;

QString normalizeSubjectForPeer(const PeerId& peer,
  const std::function<QString(const PeerId&)>& subjectFn) {
  QString subject = subjectFn ? subjectFn(peer) : QString();
  if (subject.isEmpty()) {
    return QStringLiteral("all");
  }
  return subject;
}

bool ownsAuthorSubject(const QString& subject, const QString& author) {
  if (subject.isEmpty() || author.isEmpty()) {
    return false;
  }
  return subject == author || subject == QStringLiteral("user:") + author
    || (subject.startsWith(QLatin1String("user:"))
      && subject.mid(5) == author);
}

} // namespace

struct CollabRoomCore::Private {
  struct DocRuntime {
    std::unique_ptr<TextReplica> text;
    std::unique_ptr<WhiteboardReplica> board;
    std::unique_ptr<BoardReplica> boardState;

    DocRuntime() {
      const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
      text = std::make_unique<TextReplica>(id);
      board = std::make_unique<WhiteboardReplica>(id);
      boardState = std::make_unique<BoardReplica>();
    }
  };

  struct Room {
    ServiceDescriptor descriptor;
    AccessPolicy policy;
    QHash<QString, QString> roles;
    QSet<PeerId> peers;
    QSet<PeerId> chatSubscribers;
    QHash<QString, std::shared_ptr<DocRuntime>> docs;
    QHash<QString, quint64> personalRevisions;
    QHash<QString, QHash<PeerId, quint64>> presenceSeq;
    bool dirty = false;
  };

  CollabRoomCoreConfig config;
  ICollabRoomStore* store = nullptr;
  CollabRoomCallbacks cb;
  QMap<QString, Room> rooms;
  QHash<QString, std::shared_ptr<ChatJournal>> journals;
  QHash<PeerId, QString> sessionDisplayNames;
  QSet<PeerId> connectedPeers;
  QSet<QString> lobbyApprovedSubjects;
  QSet<QString> bridgeIds;
  QSet<QString> bridgeRemoteIds;
  QHash<QString, QHash<PeerId, EffectiveRights>> bridgeRights;
  LockRegistry locks;
  QElapsedTimer clock;
  qint64 lastFlushMs = 0;

  Private(const CollabRoomCoreConfig& c, ICollabRoomStore* s,
    const CollabRoomCallbacks& callbacks)
    : config(c), store(s), cb(callbacks) {
    clock.start();
  }

  qint64 nowMs() const {
    return clock.isValid() ? clock.elapsed() + 1 : 1;
  }

  QString serverHex() const {
    return normalizePeerId(config.serverPeerIdHex.toLatin1()).isEmpty()
      ? config.serverPeerIdHex.trimmed().toLower()
      : QString::fromLatin1(normalizePeerId(config.serverPeerIdHex.toLatin1()));
  }

  QString subjectFor(const PeerId& peer) const {
    return normalizeSubjectForPeer(peer, cb.subjectForPeer);
  }

  bool sendTo(const PeerId& peer, ChannelId channel, const QByteArray& bytes) const {
    if (!cb.sendToPeer || bytes.isEmpty()) {
      return false;
    }
    cb.sendToPeer(peer, channel, bytes);
    return true;
  }

  void sendAccessDenied(const PeerId& peer, const QString& serviceId,
    const QString& key, const QString& documentId, const QString& reason) {
    AccessMessages::AccessDenied denied;
    denied.service = serviceId;
    denied.key = key;
    denied.scope = documentId.isEmpty()
      ? QStringLiteral("service") : QStringLiteral("doc:%1").arg(documentId);
    const auto it = rooms.constFind(serviceId);
    denied.revision = it == rooms.constEnd() ? 0 : it->policy.revision();
    denied.reason = reason;
    sendTo(peer, kChannelControl, AccessMessages::encodeAccessDenied(denied));
  }

  Room* findRoom(const QString& serviceId) {
    auto it = rooms.find(serviceId);
    return it == rooms.end() ? nullptr : &it.value();
  }

  std::shared_ptr<DocRuntime> docFor(Room& room, const QString& documentId) {
    const QString docId = documentId.isEmpty()
      ? room.descriptor.document.id : documentId;
    auto it = room.docs.constFind(docId);
    if (it != room.docs.constEnd()) {
      return it.value();
    }
    auto created = std::make_shared<DocRuntime>();
    room.docs.insert(docId, created);
    return created;
  }

  ChatJournal* journalFor(Room& room) {
    const QString serviceId = room.descriptor.id;
    auto it = journals.find(serviceId);
    if (it != journals.end()) {
      return it.value().get();
    }
    auto created = std::make_shared<ChatJournal>(
      QStringLiteral("chat:") + serviceId, serverHex(),
      std::make_unique<InMemoryOperationStore>(),
      std::make_unique<InMemorySnapshotStore>());
    created->load(nullptr);
    auto* raw = created.get();
    journals.insert(serviceId, std::move(created));
    return raw;
  }

  QJsonObject packState(const Room& room) const {
    QJsonObject documents;
    for (auto it = room.docs.constBegin(); it != room.docs.constEnd(); ++it) {
      if (!it.value()) {
        continue;
      }
      QJsonObject entry;
      entry.insert(QStringLiteral("boardState"), it.value()->boardState->state());
      entry.insert(QStringLiteral("boardRevision"),
        QJsonValue(static_cast<qint64>(it.value()->boardState->revision())));
      entry.insert(QStringLiteral("text"), it.value()->text->snapshot());
      entry.insert(QStringLiteral("board"), it.value()->board->snapshot());
      documents.insert(it.key(), entry);
    }
    QJsonObject state;
    state.insert(QStringLiteral("documents"), documents);
    return state;
  }

  bool saveRoomToStore(Room& room, QString* error) {
    if (!store) {
      room.dirty = false;
      return true;
    }
    if (!store->saveService(room.descriptor, error)
      || !store->saveAccessPolicy(room.descriptor.id, room.policy, error)) {
      return false;
    }
    for (auto rit = room.roles.constBegin(); rit != room.roles.constEnd(); ++rit) {
      if (!store->saveRole(room.descriptor.id, rit.key(), rit.value(), error)) {
        return false;
      }
    }
    CollabRoomPersistedState persisted;
    persisted.epoch = room.descriptor.authority.epoch;
    persisted.leaderPeerId = serverHex();
    persisted.documentsState = packState(room);
    if (!store->saveRoomState(room.descriptor.id, persisted, error)) {
      return false;
    }
    room.dirty = false;
    return true;
  }

  void rebuildCatalog(ServiceCatalog& out) const {
    out = ServiceCatalog();
    for (auto it = rooms.constBegin(); it != rooms.constEnd(); ++it) {
      if (it->descriptor.enabled) {
        ServiceDescriptor descriptor = it->descriptor;
        descriptor.authority.leader = serverHex();
        descriptor.authority.endpoint.clear();
        out.addOrUpdate(descriptor);
      }
    }
  }

  ServiceCatalog advertisedCatalog() const {
    ServiceCatalog result;
    rebuildCatalog(result);
    return result;
  }

  void sendLobbyState(const PeerId& peer) const {
    if (!config.lobbyRequired) {
      return;
    }
    const QJsonObject obj{
      { QStringLiteral("v"), 1 },
      { QStringLiteral("type"), QStringLiteral("lobby-state") },
      { QStringLiteral("approved"), lobbyApprovedSubjects.contains(subjectFor(peer)) },
      { QStringLiteral("guestRoom"), config.guestRoomId },
    };
    sendTo(peer, kChannelControl, QJsonDocument(obj).toJson(QJsonDocument::Compact));
  }

  ServiceCatalog catalogForPeer(const PeerId& peer) const {
    if (!config.lobbyRequired) {
      return advertisedCatalog();
    }
    ServiceCatalog result;
    const bool approved = lobbyApprovedSubjects.contains(subjectFor(peer));
    for (auto it = rooms.constBegin(); it != rooms.constEnd(); ++it) {
      const Room& room = it.value();
      if (!room.descriptor.enabled) {
        continue;
      }
      if (!approved && room.descriptor.id != config.guestRoomId) {
        continue;
      }
      if (approved && room.descriptor.id == config.guestRoomId) {
        continue;
      }
      if (approved) {
        bool canView = false;
        if (bridgeIds.contains(room.descriptor.id)) {
          canView = bridgeRightsFor(peer, room.descriptor.id).has_value()
            ? viewAllowed(room, peer)
            : (bridgeRemoteIds.contains(room.descriptor.id)
              ? true : viewAllowed(room, peer));
        }
        else {
          canView = RoomBoardRules::canView(room.descriptor, room.policy,
            subjectFor(peer), room.descriptor.document.id);
        }
        if (!canView) {
          continue;
        }
      }
      ServiceDescriptor descriptor = room.descriptor;
      descriptor.authority.leader = serverHex();
      descriptor.authority.endpoint.clear();
      result.addOrUpdate(descriptor);
    }
    return result;
  }

  int participantLimit(const Room& room) const {
    int limit = config.maxParticipants > 0 ? config.maxParticipants : 128;
    if (room.descriptor.maxParticipants > 0) {
      limit = qMin(limit, static_cast<int>(room.descriptor.maxParticipants));
    }
    if (config.maxPeers > 0) {
      limit = qMin(limit, config.maxPeers);
    }
    return qMax(1, limit);
  }

  QString userHashFor(const PeerId& peer) const {
    return cb.userHashForPeer ? cb.userHashForPeer(peer) : QString();
  }

  int participantColor(const QString& subject) const {
    if (subject.isEmpty()) {
      return -1;
    }
    return static_cast<int>(qHash(subject.toLower()) % 12u);
  }

  void sendBoardToPeer(Room& room, const QString& docId,
    const std::shared_ptr<DocRuntime>& doc, const PeerId& target) {
    const QString subject = subjectFor(target);
    const QJsonObject state = RoomBoardRules::projectBoardState(room.descriptor,
      room.policy, subject, docId, doc->boardState->state());
    const quint64 personalRev = doc->boardState->revision()
      + (++room.personalRevisions[docId + QLatin1Char('\n')
        + QString::fromLatin1(normalizePeerId(target))]);
    QByteArray bytes = BoardMessages::encodeState(room.descriptor.id, docId,
      personalRev, serverHex(), state);
    QJsonObject obj = QJsonDocument::fromJson(bytes).object();
    obj.insert(QStringLiteral("epoch"),
      QJsonValue(static_cast<qint64>(room.descriptor.authority.epoch)));
    bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    sendTo(target, kChannelDocument, bytes);
  }

  void broadcastBoard(Room& room, const QString& docId,
    const std::shared_ptr<DocRuntime>& doc, const PeerId& exclude) {
    for (const PeerId& target : room.peers) {
      if (target == exclude || !RoomBoardRules::canView(room.descriptor,
        room.policy, subjectFor(target), docId)) {
        continue;
      }
      sendBoardToPeer(room, docId, doc, target);
    }
  }

  std::optional<EffectiveRights> bridgeRightsFor(const PeerId& peer,
    const QString& serviceId) const {
    const auto roomIt = bridgeRights.constFind(serviceId);
    if (roomIt == bridgeRights.constEnd()) {
      return std::nullopt;
    }
    const auto peerIt = roomIt->constFind(peer);
    return peerIt == roomIt->constEnd()
      ? std::nullopt : std::optional<EffectiveRights>(peerIt.value());
  }

  bool viewAllowed(const Room& room, const PeerId& peer) const {
    const auto overrideRights = bridgeRightsFor(peer, room.descriptor.id);
    if (overrideRights) {
      const QString key = DocumentRights::viewKey(
        room.descriptor.document.documentClass);
      return RoomBoardRules::allowedByRights(*overrideRights, key);
    }
    return RoomBoardRules::canView(room.descriptor, room.policy,
      subjectFor(peer), room.descriptor.document.id);
  }

  void broadcastLiveChat(Room& room, const ChatMessage& message) const {
    const QByteArray encoded = ChatMessages::encode(message);
    QSet<PeerId> recipients = room.peers;
    recipients.unite(room.chatSubscribers);
    QVector<PeerId> targets = recipients.values();
    std::sort(targets.begin(), targets.end());
    for (const PeerId& target : targets) {
      if (!viewAllowed(room, target)) {
        continue;
      }
      sendTo(target, kChannelControl, encoded);
    }
  }

  bool checkMembershipAccess(Room* room, const PeerId& peer,
    const QString& docId, QString* deniedKey, QString* deniedReason) const {
    const QString subject = subjectFor(peer);
    if (config.lobbyRequired) {
      if (room->descriptor.id != config.guestRoomId
        && !lobbyApprovedSubjects.contains(subject)) {
        if (deniedKey) {
          *deniedKey = QStringLiteral("service.join");
        }
        if (deniedReason) {
          *deniedReason = QStringLiteral("Вы в гостевой комнате: вход в сервисные чаты будет доступен после одобрения администратором или модератором сервера.");
        }
        return false;
      }
      if (bridgeIds.contains(room->descriptor.id)
        && bridgeRightsFor(peer, room->descriptor.id).has_value()) {
        if (!viewAllowed(*room, peer)) {
          if (deniedKey) {
            *deniedKey = DocumentRights::viewKey(room->descriptor.document.documentClass);
          }
          if (deniedReason) {
            *deniedReason = QStringLiteral("Нет права на просмотр документа.");
          }
          return false;
        }
        return true;
      }
      if (!RoomBoardRules::canView(room->descriptor, room->policy, subject, docId)) {
        if (deniedKey) {
          *deniedKey = DocumentRights::viewKey(room->descriptor.document.documentClass);
        }
        if (deniedReason) {
          *deniedReason = QStringLiteral("Нет права на просмотр документа.");
        }
        return false;
      }
      return true;
    }
    if (bridgeIds.contains(room->descriptor.id)
      && bridgeRightsFor(peer, room->descriptor.id).has_value()) {
      if (!viewAllowed(*room, peer)) {
        if (deniedKey) {
          *deniedKey = DocumentRights::viewKey(room->descriptor.document.documentClass);
        }
        if (deniedReason) {
          *deniedReason = QStringLiteral("Нет права на просмотр документа.");
        }
        return false;
      }
      return true;
    }
    const bool isOwner = RoomBoardRules::isOwnerSubject(room->descriptor, subject);
    const auto& roles = room->roles;
    const bool knownRole = roles.contains(subject)
      || roles.contains(RoomBoardRules::bareSubject(subject))
      || roles.contains(QStringLiteral("user:") + subject);
    if (room->descriptor.trustMode != ServiceTrustMode::Open && !isOwner
      && !knownRole) {
      if (deniedKey) {
        *deniedKey = QStringLiteral("service.join");
      }
      if (deniedReason) {
        *deniedReason = QStringLiteral("Комната принимает участников по ролям из конфигурации сервера.");
      }
      return false;
    }
    if (!RoomBoardRules::canView(room->descriptor, room->policy, subject, docId)) {
      if (deniedKey) {
        *deniedKey = DocumentRights::viewKey(room->descriptor.document.documentClass);
      }
      if (deniedReason) {
        *deniedReason = QStringLiteral("Нет права на просмотр документа.");
      }
      return false;
    }
    return true;
  }

  bool checkRoomAccess(Room* room, const PeerId& peer, QString* deniedKey,
    QString* deniedReason) const {
    return checkMembershipAccess(room, peer, room->descriptor.document.id,
      deniedKey, deniedReason);
  }

  QString chatRoleFor(const Room& room, const PeerId& peer) const {
    const QString subject = subjectFor(peer);
    const QString bare = RoomBoardRules::bareSubject(subject);
    QString role = room.roles.value(subject);
    if (role.isEmpty()) {
      role = room.roles.value(bare);
    }
    if (role.isEmpty()) {
      role = room.roles.value(QStringLiteral("user:") + bare);
    }
    if (role.isEmpty()) {
      role = RoomBoardRules::isOwnerSubject(room.descriptor, subject)
        ? QStringLiteral("owner") : QStringLiteral("member");
    }
    return role;
  }

  bool peerCanSendChat(Room* room, const PeerId& peer,
    EffectiveRights* rightsOut = nullptr) const {
    const auto overrideRights = bridgeRightsFor(peer, room->descriptor.id);
    if (overrideRights) {
      if (rightsOut) {
        *rightsOut = *overrideRights;
      }
      return overrideRights->allowed(QStringLiteral("chat.send"), true);
    }
    const auto rights = RoomBoardRules::rightsForSubject(room->descriptor,
      room->policy, subjectFor(peer));
    if (rightsOut && rights) {
      *rightsOut = *rights;
    }
    return !rights || rights->allowed(QStringLiteral("chat.send"), true);
  }

  void sendChatError(const PeerId& peer, const QString& serviceId,
    const QString& code, const QString& reason, bool retryable,
    const QString& messageId = {}) {
    sendTo(peer, kChannelControl, ChatSyncMessages::encodeChatError(serviceId,
      code, reason, retryable, messageId));
  }

  void handleChatJoin(const PeerId& peer, const QJsonObject& body) {
    QString serviceId;
    QString error;
    if (!ChatSyncMessages::decodeChatJoin(body, &serviceId, &error)) {
      sendChatError(peer, body.value(QStringLiteral("service")).toString(),
        QStringLiteral("invalid-request"), error, false);
      return;
    }
    Room* room = findRoom(serviceId);
    if (!room) {
      sendChatError(peer, serviceId, QStringLiteral("room-not-found"),
        QStringLiteral("Комната не найдена."), false);
      return;
    }
    if (!room->descriptor.enabled) {
      sendChatError(peer, serviceId, QStringLiteral("room-disabled"),
        QStringLiteral("Комната отключена."), false);
      return;
    }
    QString deniedKey, deniedReason;
    if (!checkRoomAccess(room, peer, &deniedKey, &deniedReason)) {
      const QString code = (config.lobbyRequired
        && deniedKey == QLatin1String("service.join"))
        ? QStringLiteral("approval-pending") : QStringLiteral("access-denied");
      sendChatError(peer, serviceId, code, deniedReason, false);
      return;
    }
    room->chatSubscribers.insert(peer);
    qint64 latestSeq = 0, oldestSeq = 0;
    if (store) {
      store->loadChatSeqBounds(serviceId, &oldestSeq, &latestSeq, nullptr);
    }
    sendTo(peer, kChannelControl, ChatSyncMessages::encodeChatJoined(
      serviceId, chatRoleFor(*room, peer),
      peerCanSendChat(room, peer), latestSeq, oldestSeq));
  }

  void handleChatSyncRequest(const PeerId& peer, const QJsonObject& body) {
    ChatSyncMessages::ChatSyncRequest request;
    QString error;
    if (!ChatSyncMessages::decodeChatSyncRequest(body, &request, &error)) {
      sendChatError(peer, body.value(QStringLiteral("service")).toString(),
        QStringLiteral("invalid-request"), error, false);
      return;
    }
    Room* room = findRoom(request.serviceId);
    if (!room) {
      sendChatError(peer, request.serviceId, QStringLiteral("room-not-found"),
        QStringLiteral("Комната не найдена."), false);
      return;
    }
    if (!room->descriptor.enabled) {
      sendChatError(peer, request.serviceId, QStringLiteral("room-disabled"),
        QStringLiteral("Комната отключена."), false);
      return;
    }
    QString deniedKey, deniedReason;
    if (!checkRoomAccess(room, peer, &deniedKey, &deniedReason)) {
      room->chatSubscribers.remove(peer);
      sendChatError(peer, request.serviceId, QStringLiteral("access-denied"),
        deniedReason, false);
      return;
    }
    request.limit = qBound(1, request.limit, ChatSyncMessages::kMaxSyncPageLimit);
    ChatSyncStorePage page;
    if (!store || !store->loadChatPage(request.serviceId, request.afterSeq,
      request.limit, &page, &error)) {
      sendChatError(peer, request.serviceId, QStringLiteral("store-error"),
        error.isEmpty() ? QStringLiteral("Ошибка хранилища чата.") : error,
        true);
      return;
    }
    // Защитный потолок размера пакета и количества элементов — даже если
    // сторонний store вернул слишком большую страницу, wire не превысит лимит.
    QVector<ChatMessage> messages;
    qint64 nextCursor = qMax<qint64>(request.afterSeq, page.nextCursor);
    bool hasMore = page.hasMore;
    bool trimmed = false;
    for (const ChatMessage& item : page.messages) {
      if (messages.size() >= request.limit) {
        trimmed = true;
        break;
      }
      QVector<ChatMessage> candidate = messages;
      candidate.append(item);
      const QByteArray probe = ChatSyncMessages::encodeChatSyncPage(
        request.serviceId, candidate, item.serverSeq, true, page.oldestAvailableSeq);
      if (!messages.isEmpty()
          && probe.size() > ChatSyncMessages::kMaxChatSyncPageBytes - 16) {
        trimmed = true;
        break;
      }
      messages.append(item);
      nextCursor = item.serverSeq;
    }
    if (trimmed) {
      hasMore = true;
      if (!messages.isEmpty()) {
        nextCursor = messages.last().serverSeq;
      }
      else {
        nextCursor = qMax<qint64>(0, request.afterSeq);
      }
    }
    if (messages.isEmpty()) {
      nextCursor = qMax<qint64>(0, request.afterSeq);
    }
    sendTo(peer, kChannelControl, ChatSyncMessages::encodeChatSyncPage(
      request.serviceId, messages, nextCursor, hasMore,
      page.oldestAvailableSeq));
  }

  bool syncToMember(Room& room, const PeerId& peer, const QString& requestedDoc) {
    const QString serviceId = room.descriptor.id;
    const QString subject = subjectFor(peer);
    const QString docId = requestedDoc.isEmpty()
      ? room.descriptor.document.id : requestedDoc;
    QString deniedKey, deniedReason;
    const bool memberOk = checkMembershipAccess(&room, peer, docId,
      &deniedKey, &deniedReason);
    if (!memberOk && deniedKey == QLatin1String("service.join")) {
      sendAccessDenied(peer, serviceId, deniedKey, docId, deniedReason);
      return false;
    }
    if (!room.peers.contains(peer)
      && room.peers.size() >= participantLimit(room)) {
      sendAccessDenied(peer, serviceId, QStringLiteral("service.maxParticipants"),
        docId, QStringLiteral("Достигнут лимит участников комнаты."));
      return false;
    }
    if (!memberOk) {
      sendAccessDenied(peer, serviceId, deniedKey, docId, deniedReason);
      return false;
    }

    room.peers.insert(peer);
    const auto rights = RoomBoardRules::rightsForSubject(room.descriptor,
      room.policy, subject);
    if (rights) {
      sendTo(peer, kChannelControl,
        AccessMessages::encodeAccessEffective(serviceId, *rights));
    }
    const QString mainDocId = room.descriptor.document.id.isEmpty()
      ? docId : room.descriptor.document.id;
    for (auto it = room.docs.constBegin(); it != room.docs.constEnd(); ++it) {
      const QString targetDoc = it.key().isEmpty() ? mainDocId : it.key();
      if (!RoomBoardRules::canView(room.descriptor, room.policy, subject, targetDoc)) {
        continue;
      }
      sendTo(peer, kChannelDocument, CollabMessages::encodeSnapshot(
        *it.value()->text, *it.value()->board, serviceId, targetDoc));
      sendBoardToPeer(room, targetDoc, it.value(), peer);
    }
    ChatJournal* journal = journalFor(room);
    const auto history = journal->syncHistory(500);
    for (const auto& item : history) {
      ChatMessage snapshot = item;
      snapshot.fromAuthor = false;
      snapshot.sync = true;
      sendTo(peer, kChannelControl, ChatMessages::encode(snapshot));
    }
    return true;
  }

  void handleReplicaOp(const PeerId& peer, const QJsonObject& body) {
    const ReplicaOp op = ReplicaOp::fromJson(body.value(QStringLiteral("op")).toObject());
    if (op.streamId.isEmpty() || op.type.isEmpty()) {
      return;
    }
    QString serviceId = op.streamId;
    if (serviceId.startsWith(QLatin1String("board:"))) {
      serviceId = serviceId.mid(6);
      const int colon = serviceId.indexOf(QLatin1Char(':'));
      if (colon > 0) {
        serviceId = serviceId.left(colon);
      }
    }
    Room* room = findRoom(serviceId);
    if (!room || !room->peers.contains(peer)) {
      return;
    }
    const QString docId = room->descriptor.document.id;
    const quint64 epoch = room->descriptor.authority.epoch;
    const quint64 msgEpoch = static_cast<quint64>(body.value(QStringLiteral("epoch")).toInteger(0));
    if (msgEpoch != 0 && msgEpoch != epoch) {
      sendAccessDenied(peer, serviceId, QStringLiteral("authority.epoch"), docId,
        QStringLiteral("Устаревшая эпоха ведущего."));
      return;
    }
    const QString subject = subjectFor(peer);
    QString deniedKey = QStringLiteral("board.card.content.edit");
    auto doc = docFor(*room, docId);
    if (!RoomBoardRules::canView(room->descriptor, room->policy, subject, docId)
      || !RoomBoardRules::canPerformBoardOp(room->descriptor, room->policy,
        subject, docId, doc->boardState->state(), false, op.type, op.payload, &deniedKey)) {
      sendAccessDenied(peer, serviceId, deniedKey, docId,
        QStringLiteral("Нет права на эту операцию доски."));
      return;
    }
    BoardCrdtState nextState(doc->boardState->state());
    QString applyError;
    if (!nextState.apply(op, &applyError)) {
      return;
    }
    doc->boardState->applyLocal(nextState.snapshot(),
      doc->boardState->revision() + 1, serverHex());
    room->dirty = true;

    QJsonObject envelope;
    envelope.insert(QStringLiteral("v"), 1);
    envelope.insert(QStringLiteral("type"), QStringLiteral("replica-op"));
    envelope.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(epoch)));
    for (const PeerId& target : room->peers) {
      if (target == peer || !RoomBoardRules::canView(room->descriptor,
        room->policy, subjectFor(target), docId)) {
        continue;
      }
      ReplicaOp outOp = op;
      if (outOp.type == QLatin1String("add")) {
        QJsonObject payloadObj = outOp.payload;
        QJsonObject item = payloadObj.value(QStringLiteral("item")).toObject();
        if (!item.isEmpty()) {
          item = RoomBoardRules::projectBoardItem(room->descriptor,
            room->policy, subjectFor(target), docId, item);
          payloadObj.insert(QStringLiteral("item"), item);
          outOp.payload = payloadObj;
        }
      }
      envelope.insert(QStringLiteral("op"), outOp.toJson());
      sendTo(target, kChannelControl,
        QJsonDocument(envelope).toJson(QJsonDocument::Compact));
    }
  }

  void handleBoardState(const PeerId& peer, const QJsonObject& body) {
    QString error;
    const auto message = BoardMessages::fromDecoded(
      QStringLiteral("board-state"), body, &error);
    if (!message) {
      return;
    }
    Room* room = findRoom(message->service);
    if (!room || !room->peers.contains(peer)) {
      return;
    }
    const QString subject = subjectFor(peer);
    const quint64 msgEpoch = static_cast<quint64>(body.value(QStringLiteral("epoch")).toInteger(0));
    if (msgEpoch != 0 && msgEpoch != room->descriptor.authority.epoch) {
      sendAccessDenied(peer, message->service, QStringLiteral("authority.epoch"),
        message->document, QStringLiteral("Устаревшая эпоха ведущего."));
      return;
    }
    if (!RoomBoardRules::canView(room->descriptor, room->policy, subject, message->document)) {
      sendAccessDenied(peer, message->service,
        DocumentRights::viewKey(room->descriptor.document.documentClass),
        message->document, QStringLiteral("Нет права на просмотр."));
      return;
    }
    auto doc = docFor(*room, message->document);
    QString deniedKey = RoomBoardRules::editKey(room->descriptor, message->document);
    bool allowed = false;
    if (!message->state.contains(QStringLiteral("items"))) {
      allowed = RoomBoardRules::canEdit(room->descriptor, room->policy, subject,
        message->document);
    }
    else {
      allowed = RoomBoardRules::validateBoardStateDiff(room->descriptor,
        room->policy, subject, message->document, doc->boardState->state(),
        message->state, &deniedKey);
    }
    if (!allowed) {
      if (deniedKey.isEmpty()) {
        deniedKey = QStringLiteral("board.card.content.edit");
      }
      sendAccessDenied(peer, message->service, deniedKey, message->document,
        QStringLiteral("Снимок содержит операции без права."));
      return;
    }
    doc->boardState->applyLocal(message->state, doc->boardState->revision() + 1,
      serverHex());
    room->dirty = true;
    broadcastBoard(*room, message->document, doc, peer);
  }

  void handleSimpleOperation(const PeerId& peer, const QString& type,
    const QJsonObject& body) {
    const QString serviceId = body.value(QStringLiteral("service")).toString();
    const QString documentId = body.value(QStringLiteral("doc")).toString();
    Room* room = findRoom(serviceId);
    if (!room || !room->peers.contains(peer) || documentId.isEmpty()) {
      return;
    }
    const quint64 msgEpoch = static_cast<quint64>(body.value(QStringLiteral("epoch")).toInteger(0));
    if (msgEpoch != 0 && msgEpoch != room->descriptor.authority.epoch) {
      sendAccessDenied(peer, serviceId, QStringLiteral("authority.epoch"),
        documentId, QStringLiteral("Устаревшая эпоха ведущего."));
      return;
    }
    const QString subject = subjectFor(peer);
    QString deniedKey = RoomBoardRules::editKey(room->descriptor, documentId);
    bool allowed = true;
    if (type == QLatin1String("board-upsert") || type == QLatin1String("board-remove")) {
      auto doc = docFor(*room, documentId);
      bool shapeExists = false;
      const QJsonObject shape = body.value(QStringLiteral("shape")).toObject();
      const QString sid = type == QLatin1String("board-remove")
        ? body.value(QStringLiteral("id")).toString() : shape.value(QStringLiteral("id")).toString();
      for (const auto& s : doc->board->shapes()) {
        if (s.id == sid) {
          shapeExists = true;
          break;
        }
      }
      allowed = RoomBoardRules::canPerformBoardOp(room->descriptor, room->policy,
        subject, documentId, doc->boardState->state(), shapeExists, type,
        body, &deniedKey);
    }
    else {
      allowed = RoomBoardRules::canEdit(room->descriptor, room->policy, subject, documentId);
    }
    if (!allowed) {
      sendAccessDenied(peer, serviceId, deniedKey, documentId,
        QStringLiteral("Нет права на операцию."));
      return;
    }
    auto doc = docFor(*room, documentId);
    if (type == QLatin1String("text-insert")) {
      const auto character = CollabTextChar::fromJson(
        body.value(QStringLiteral("char")).toObject());
      if (!character) {
        return;
      }
      doc->text->applyInsert(*character);
    }
    else if (type == QLatin1String("text-delete")) {
      const auto id = CollabCharId::fromJson(
        body.value(QStringLiteral("id")).toObject());
      if (!id) {
        return;
      }
      doc->text->applyDelete(*id);
    }
    else if (type == QLatin1String("board-upsert")) {
      const auto shape = CollabShape::fromJson(body.value(QStringLiteral("shape")).toObject());
      if (!shape) {
        return;
      }
      doc->board->upsertRemote(*shape);
    }
    else if (type == QLatin1String("board-remove")) {
      doc->board->removeRemote(body.value(QStringLiteral("id")).toString());
    }
    room->dirty = true;
    QJsonObject copy = body;
    copy.insert(QStringLiteral("epoch"),
      QJsonValue(static_cast<qint64>(room->descriptor.authority.epoch)));
    const QByteArray out = QJsonDocument(copy).toJson(QJsonDocument::Compact);
    for (const PeerId& target : room->peers) {
      if (target != peer) {
        sendTo(target, kChannelDocument, out);
      }
    }
  }

  void handleChat(const PeerId& peer, const QJsonObject& body) {
    QString error;
    auto message = ChatMessage::fromJson(body, &error);
    if (!message) {
      const QString serviceId = body.value(QStringLiteral("service")).toString();
      const QString messageId = body.value(QStringLiteral("id")).toString();
      Room* room = serviceId.isEmpty() ? nullptr : findRoom(serviceId);
      if (room && !messageId.isEmpty() && (room->peers.contains(peer)
        || room->chatSubscribers.contains(peer))) {
        sendChatError(peer, serviceId, QStringLiteral("invalid-message"),
          error, false, messageId);
      }
      return;
    }
    if (message->sync || message->deleted) {
      return;
    }
    Room* room = findRoom(message->serviceId);
    if (!room || (!room->peers.contains(peer)
      && !room->chatSubscribers.contains(peer))) {
      return;
    }
    if (!peerCanSendChat(room, peer)) {
      sendAccessDenied(peer, room->descriptor.id, QStringLiteral("chat.send"),
        room->descriptor.document.id, QStringLiteral("Нет права писать в чат."));
      sendChatError(peer, room->descriptor.id, QStringLiteral("access-denied"),
        QStringLiteral("Нет права писать в чат."), false, message->id);
      return;
    }
    const QString subject = subjectFor(peer);
    ChatJournal* journal = journalFor(*room);
    QString author = subject;
    if (author == QLatin1String("all")) {
      author = QStringLiteral("peer:") + QString::fromLatin1(normalizePeerId(peer));
    }
    message->author = author;
    if (message->authorName.isEmpty()) {
      const auto namesIt = sessionDisplayNames.constFind(peer);
      if (namesIt != sessionDisplayNames.constEnd()) {
        message->authorName = namesIt.value();
      }
    }
    message->timestampMs = QDateTime::currentMSecsSinceEpoch();
    message->storageId = QStringLiteral("room:") + room->descriptor.id;
    message->color = participantColor(author);
    message->version = 1;
    message->deleted = false;
    message->fromAuthor = true;
    message->sync = false;
    message->serverSeq = 0;

    qint64 seq = 0;
    if (store) {
      bool inserted = false;
      if (!store->appendChatMessageWithSeq(*message, &seq, &inserted, &error)) {
        qWarning() << "CollabRoomCore: failed to persist chat message:" << error;
        sendChatError(peer, room->descriptor.id, QStringLiteral("store-error"),
          error.isEmpty() ? QStringLiteral("Не удалось сохранить сообщение чата.") : error,
          true, message->id);
        return;
      }
      message->serverSeq = seq;
      if (!inserted) {
        if (cb.onLocalChat) {
          cb.onLocalChat(peer, *message);
        }
        sendTo(peer, kChannelControl, ChatSyncMessages::encodeChatAck(
          room->descriptor.id, message->id, seq, true));
        return;
      }
    }

    bool changed = false;
    journal->receiveState(*message, true, false, &changed, &error);
    broadcastLiveChat(*room, *message);
    sendTo(peer, kChannelControl, ChatSyncMessages::encodeChatAck(
      room->descriptor.id, message->id, seq, false));
    if (cb.onLocalChat) {
      cb.onLocalChat(peer, *message);
    }
  }

  void handleLock(const PeerId& peer, const QString& type, const QJsonObject& body) {
    QString error;
    const auto message = LockMessages::fromDecoded(type, body, &error);
    if (!message) {
      return;
    }
    Room* room = findRoom(message->service);
    if (!room || !room->peers.contains(peer)) {
      return;
    }
    const QString subject = subjectFor(peer);
    const QString holder = subject == QLatin1String("all")
      ? QString::fromLatin1(normalizePeerId(peer)) : subject;
    const qint64 now = nowMs();
    const qint64 ttl = locks.ttlMs();

    if (type == QLatin1String("lock-request") || type == QLatin1String("lock-steal")) {
      const bool steal = type == QLatin1String("lock-steal");
      if (steal && !RoomBoardRules::canItemKey(room->descriptor, room->policy,
        subject, message->document, QStringLiteral("board.lock.steal"))) {
        sendAccessDenied(peer, room->descriptor.id, QStringLiteral("board.lock.steal"),
          message->document, QStringLiteral("Нет права отбора блокировок."));
        return;
      }
      const LockOutcome outcome = steal
        ? locks.steal(message->service, message->item, holder, message->seq, now)
        : locks.acquire(message->service, message->item, holder, message->seq, now);
      if (outcome.status == LockStatus::Granted) {
        const QByteArray granted = LockMessages::encodeGranted(message->service,
          message->document, message->item, holder, message->seq, outcome.remainingMs);
        for (const PeerId& target : room->peers) {
          sendTo(target, kChannelControl, granted);
        }
      }
      else {
        sendTo(peer, kChannelControl, LockMessages::encodeDenied(message->service,
          message->document, message->item, outcome.lease.holder,
          outcome.remainingMs, QStringLiteral("locked")));
      }
    }
    else if (type == QLatin1String("lock-released")) {
      locks.release(message->service, message->item, holder);
      const QByteArray released = LockMessages::encodeReleased(message->service,
        message->document, message->item, holder);
      for (const PeerId& target : room->peers) {
        sendTo(target, kChannelControl, released);
      }
    }
    else if (type == QLatin1String("lock-heartbeat")) {
      const LockOutcome outcome = locks.renew(message->service, message->item,
        holder, message->seq, now);
      if (outcome.status == LockStatus::Granted) {
        const QByteArray beat = LockMessages::encodeHeartbeat(message->service,
          message->document, message->item, holder, qMin(ttl, outcome.remainingMs));
        for (const PeerId& target : room->peers) {
          if (target != peer) {
            sendTo(target, kChannelControl, beat);
          }
        }
      }
    }
  }

  void handlePresence(const PeerId& peer, const QJsonObject& body) {
    const QString serviceId = body.value(QStringLiteral("service")).toString();
    const QString documentId = body.value(QStringLiteral("doc")).toString();
    Room* room = findRoom(serviceId);
    if (!room || !room->peers.contains(peer) || documentId.isEmpty()) {
      return;
    }
    const QString subject = subjectFor(peer);
    if (!RoomBoardRules::canView(room->descriptor, room->policy, subject, documentId)) {
      return;
    }
    const QByteArray origin = normalizePeerId(peer);
    const auto presence = CollabPresence::fromJson(body);
    auto& seqs = room->presenceSeq[documentId];
    if (presence.seq != 0 && seqs.value(origin, 0) >= presence.seq) {
      return;
    }
    if (presence.seq != 0) {
      seqs.insert(origin, presence.seq);
    }
    QJsonObject forwarded = presence.toJson();
    forwarded.insert(QStringLiteral("peer"), QString::fromLatin1(origin));
    forwarded.insert(QStringLiteral("peerId"), QString::fromLatin1(origin));
    QJsonObject obj = body;
    for (auto fit = forwarded.constBegin(); fit != forwarded.constEnd(); ++fit) {
      obj.insert(fit.key(), fit.value());
    }
    obj.insert(QStringLiteral("v"), 1);
    obj.insert(QStringLiteral("type"), QStringLiteral("presence"));
    const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    for (const PeerId& target : room->peers) {
      if (target != peer && RoomBoardRules::canView(room->descriptor,
        room->policy, subjectFor(target), documentId)) {
        sendTo(target, kChannelPresence, payload);
      }
    }
  }
};

CollabRoomCore::CollabRoomCore(const CollabRoomCoreConfig& config,
  ICollabRoomStore* store, const CollabRoomCallbacks& callbacks)
  : d(std::make_unique<Private>(config, store, callbacks)) {
}

CollabRoomCore::~CollabRoomCore() = default;

bool CollabRoomCore::initialize(QString* error) {
  if (!d->store) {
    return true;
  }
  QVector<ServiceDescriptor> descriptors;
  if (!d->store->loadServices(&descriptors, error)) {
    return false;
  }
  for (const auto& descriptor : descriptors) {
    if (descriptor.id.isEmpty()) {
      continue;
    }
    Private::Room room;
    room.descriptor = descriptor;
    if (room.descriptor.authority.owner.isEmpty()) {
      room.descriptor.authority.owner = room.descriptor.owner;
    }
    room.descriptor.authority.leader = d->serverHex();
    if (room.descriptor.authority.epoch == 0) {
      room.descriptor.authority.epoch = 1;
    }
    if (d->store->loadAccessPolicy(descriptor.id, &room.policy, nullptr)) {
      room.policy.validate(DocumentRights::declarationsFor(
        descriptor.document.documentClass), nullptr);
    }
    d->store->loadRoles(descriptor.id, &room.roles, nullptr);
    room.docs.insert(descriptor.document.id,
      std::make_shared<Private::DocRuntime>());

    CollabRoomPersistedState persisted;
    if (d->store->loadRoomState(descriptor.id, &persisted, nullptr)
      && !persisted.documentsState.isEmpty()) {
      const QJsonObject documents = persisted.documentsState.value(
        QStringLiteral("documents")).toObject();
      for (auto dit = documents.constBegin(); dit != documents.constEnd(); ++dit) {
        const QJsonObject entry = dit.value().toObject();
        auto doc = std::make_shared<Private::DocRuntime>();
        const QJsonObject bs = entry.value(QStringLiteral("boardState")).toObject();
        if (!bs.isEmpty()) {
          doc->boardState->applyLocal(bs, static_cast<quint64>(
            qMax<qint64>(1, entry.value(QStringLiteral("boardRevision")).toInteger(1))),
            d->serverHex());
        }
        if (!entry.value(QStringLiteral("text")).toObject().isEmpty()) {
          doc->text->applySnapshot(entry.value(QStringLiteral("text")).toObject(), nullptr);
        }
        if (!entry.value(QStringLiteral("board")).toObject().isEmpty()) {
          doc->board->applySnapshot(entry.value(QStringLiteral("board")).toObject(), nullptr);
        }
        room.docs.insert(dit.key(), doc);
      }
    }
    ChatJournal* journal = d->journalFor(room);
    QVector<ChatMessage> chatHistory;
    if (d->store->loadRecentChat(descriptor.id, 1000, &chatHistory, nullptr)) {
      for (const auto& msg : chatHistory) {
        bool changed = false;
        journal->receiveState(msg, true, false, &changed, nullptr);
      }
    }
    d->rooms.insert(descriptor.id, room);
  }
  return true;
}

bool CollabRoomCore::addOrUpdateService(const ServiceDescriptor& descriptor,
  const AccessPolicy& policy, const QHash<QString, QString>& roles, QString* error) {
  if (descriptor.id.isEmpty() || descriptor.document.id.isEmpty()) {
    if (error) {
      *error = QStringLiteral("Комната должна иметь id и document.id.");
    }
    return false;
  }
  auto& room = d->rooms[descriptor.id];
  room.descriptor = descriptor;
  if (room.descriptor.kind.isEmpty()) {
    room.descriptor.kind = QStringLiteral("document-room");
  }
  room.descriptor.maxParticipants = qBound(2, static_cast<int>(room.descriptor.maxParticipants), 64);
  if (room.descriptor.document.storageKind != QLatin1String("file")
    && room.descriptor.document.storageKind != QLatin1String("buffer")) {
    room.descriptor.document.storageKind = QStringLiteral("buffer");
  }
  if (room.descriptor.document.storageRef.isEmpty()) {
    room.descriptor.document.storageRef = QStringLiteral("room:") + descriptor.id;
  }
  if (room.descriptor.authority.owner.isEmpty()) {
    room.descriptor.authority.owner = room.descriptor.owner;
  }
  room.descriptor.authority.leader = d->serverHex();
  if (room.descriptor.authority.epoch == 0) {
    room.descriptor.authority.epoch = 1;
  }
  room.policy = policy;
  room.roles = roles;
  if (!room.docs.contains(descriptor.document.id)) {
    room.docs.insert(descriptor.document.id, std::make_shared<Private::DocRuntime>());
  }
  room.dirty = true;
  return d->saveRoomToStore(room, error);
}

bool CollabRoomCore::applyConfigJson(const QJsonDocument& doc, QString* error) {
  QJsonArray list;
  if (doc.isArray()) {
    list = doc.array();
  }
  else if (doc.isObject()) {
    if (doc.object().contains(QStringLiteral("rooms"))) {
      list = doc.object().value(QStringLiteral("rooms")).toArray();
    }
    else {
      list.append(doc.object());
    }
  }
  else {
    if (error) {
      *error = QStringLiteral("Файл конфигурации должен быть JSON-объектом или массивом.");
    }
    return false;
  }

  for (const auto& value : list) {
    const QJsonObject object = value.toObject();
    QString id = object.value(QStringLiteral("id")).toString().trimmed();
    if (id.isEmpty()) {
      if (error) {
        *error = QStringLiteral("Комната в конфигурации без id.");
      }
      return false;
    }
    const bool exists = d->rooms.contains(id);
    Private::Room room;
    if (exists) {
      room = d->rooms.value(id);
    }
    room.descriptor.id = id;
    room.descriptor.name = object.value(QStringLiteral("name")).toString(
      exists ? room.descriptor.name : id);
    room.descriptor.enabled = object.value(QStringLiteral("enabled")).toBool(true);
    room.descriptor.kind = QStringLiteral("document-room");
    room.descriptor.owner = object.value(QStringLiteral("owner")).toString(
      exists ? room.descriptor.owner : QString());
    room.descriptor.visibility = ServiceVisibility::Listed;
    const QString visibility = object.value(QStringLiteral("visibility")).toString();
    if (visibility == QLatin1String("private")) {
      room.descriptor.visibility = ServiceVisibility::Private;
    }
    else if (visibility == QLatin1String("invite")) {
      room.descriptor.visibility = ServiceVisibility::Invite;
    }
    const QString trust = object.value(QStringLiteral("trustMode")).toString();
    if (trust == QLatin1String("open")) {
      room.descriptor.trustMode = ServiceTrustMode::Open;
    }
    else if (trust == QLatin1String("guest-room") || trust == QLatin1String("guestroom")) {
      room.descriptor.trustMode = ServiceTrustMode::GuestRoom;
    }
    else if (trust == QLatin1String("approval")) {
      room.descriptor.trustMode = ServiceTrustMode::Approval;
    }
    else if (!exists) {
      room.descriptor.trustMode = ServiceTrustMode::Open;
    }
    room.descriptor.maxParticipants = qBound(2, object.value(QStringLiteral("maxParticipants"))
      .toInt(exists ? static_cast<int>(room.descriptor.maxParticipants) : 64), 64);

    const QJsonObject docObj = object.value(QStringLiteral("document")).toObject();
    room.descriptor.document.id = docObj.value(QStringLiteral("id")).toString(
      exists && !room.descriptor.document.id.isEmpty()
        ? room.descriptor.document.id : id + QStringLiteral("-board"));
    room.descriptor.document.documentClass = docObj.value(QStringLiteral("class")).toString(
      exists && !room.descriptor.document.documentClass.isEmpty()
        ? room.descriptor.document.documentClass : QStringLiteral("collab-whiteboard"));
    room.descriptor.document.title = docObj.value(QStringLiteral("title")).toString(
      exists ? room.descriptor.document.title : room.descriptor.name);
    room.descriptor.document.storageKind = QStringLiteral("buffer");
    room.descriptor.document.storageRef = QStringLiteral("room:") + id;

    if (object.contains(QStringLiteral("roles"))) {
      room.roles.clear();
      const QJsonObject rolesObj = object.value(QStringLiteral("roles")).toObject();
      for (auto rit = rolesObj.constBegin(); rit != rolesObj.constEnd(); ++rit) {
        room.roles.insert(rit.key(), rit.value().toString());
      }
    }
    if (room.descriptor.owner.isEmpty()) {
      for (auto rit = room.roles.constBegin(); rit != room.roles.constEnd(); ++rit) {
        if (rit.value() == QLatin1String("owner")) {
          room.descriptor.owner = rit.key();
          break;
        }
      }
    }
    if (room.descriptor.owner.isEmpty()) {
      room.descriptor.owner = QStringLiteral("user:room-owner");
    }
    room.descriptor.authority.owner = room.descriptor.owner;

    AccessPolicy policy = exists ? room.policy : AccessPolicy();
    if (object.contains(QStringLiteral("policy"))) {
      const QJsonValue pv = object.value(QStringLiteral("policy"));
      if (pv.isObject()) {
        const auto parsed = AccessPolicy::fromJson(pv.toObject(), error);
        if (!parsed) {
          return false;
        }
        policy = *parsed;
      }
      else if (pv.isArray()) {
        policy = AccessPolicy();
        const auto declarations = DocumentRights::declarationsFor(
          room.descriptor.document.documentClass);
        for (const auto& rv : pv.toArray()) {
          const auto rule = AccessRule::fromJson(rv.toObject(), error);
          if (!rule || !policy.setRule(*rule, declarations, error)) {
            return false;
          }
        }
      }
    }
    room.policy = policy;
    room.descriptor.authority.leader = d->serverHex();
    if (room.descriptor.authority.epoch == 0) {
      room.descriptor.authority.epoch = 1;
    }
    auto mainDoc = d->docFor(room, room.descriptor.document.id);
    if (!exists || object.contains(QStringLiteral("initialBoardState"))) {
      const QJsonObject initial = object.value(
        exists ? QStringLiteral("initialBoardState") : QStringLiteral("boardState")).toObject();
      if (!initial.isEmpty()) {
        mainDoc->boardState->applyLocal(initial, mainDoc->boardState->revision() + 1,
          d->serverHex());
      }
    }
    d->rooms.insert(id, room);
    auto& storedRoom = d->rooms[id];
    if (!d->saveRoomToStore(storedRoom, error)) {
      return false;
    }
  }
  return true;
}

bool CollabRoomCore::applyConfigFile(const QString& path, QString* error) {
  if (path.trimmed().isEmpty()) {
    return true;
  }
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    if (error) {
      *error = QStringLiteral("Не удалось открыть файл конфигурации: %1").arg(path);
    }
    return false;
  }
  const auto doc = QJsonDocument::fromJson(file.readAll());
  if (doc.isNull()) {
    if (error) {
      *error = QStringLiteral("Файл конфигурации содержит невалидный JSON: %1").arg(path);
    }
    return false;
  }
  return applyConfigJson(doc, error);
}

void CollabRoomCore::onPeerConnected(const PeerSessionInfo& session) {
  d->connectedPeers.insert(session.id);
  d->sessionDisplayNames.insert(session.id, session.displayName);
  const QString hash = session.identity.userHash.isEmpty()
    ? (d->cb.userHashForPeer ? d->cb.userHashForPeer(session.id) : QString())
    : session.identity.userHash;
  Q_UNUSED(hash);
  d->sendLobbyState(session.id);
}

void CollabRoomCore::onPeerDisconnected(const PeerId& peer) {
  clearBridgePeerRights(peer);
  d->connectedPeers.remove(peer);
  d->sessionDisplayNames.remove(peer);
  for (auto it = d->rooms.begin(); it != d->rooms.end(); ++it) {
    it->peers.remove(peer);
    it->chatSubscribers.remove(peer);
  }
}

void CollabRoomCore::handleMessage(const PeerId& peer, ChannelId channel,
  const QByteArray& payload) {
  if (!d->cb.sendToPeer) {
    return;
  }
  if (channel == kChannelPresence) {
    QString error;
    const auto message = CollabMessages::decode(payload, &error);
    if (message && message->type == QLatin1String("presence")) {
      d->handlePresence(peer, message->body);
    }
    return;
  }
  if (channel != kChannelControl && channel != kChannelDocument) {
    return;
  }
  QString error;
  const auto message = CollabMessages::decode(payload, &error);
  if (!message) {
    return;
  }
  const QString& type = message->type;
  const QJsonObject& body = message->body;
  const QString serviceId = body.value(QStringLiteral("service")).toString();

  if (type == QLatin1String("catalog-request")) {
    d->sendTo(peer, kChannelControl, CatalogMessages::encodeCatalogResponse(d->catalogForPeer(peer)));
    return;
  }
  if (type == QLatin1String("sync-request")) {
    Private::Room* room = d->findRoom(serviceId);
    if (!room || !room->descriptor.enabled) {
      return;
    }
    const QString docId = body.value(QStringLiteral("doc")).toString();
    d->syncToMember(*room, peer, docId);
    return;
  }
  if (type == QLatin1String("service-leave")) {
    if (auto* room = d->findRoom(serviceId)) {
      room->peers.remove(peer);
      room->chatSubscribers.remove(peer);
    }
    return;
  }
  if (type == QLatin1String("chat-join")) {
    d->handleChatJoin(peer, body);
    return;
  }
  if (type == QLatin1String("chat-sync-request")) {
    d->handleChatSyncRequest(peer, body);
    return;
  }
  if (type == QLatin1String("board-state")) {
    d->handleBoardState(peer, body);
    return;
  }
  if (type == QLatin1String("replica-op")) {
    d->handleReplicaOp(peer, body);
    return;
  }
  if (type == QLatin1String("text-insert") || type == QLatin1String("text-delete")
    || type == QLatin1String("board-upsert") || type == QLatin1String("board-remove")) {
    d->handleSimpleOperation(peer, type, body);
    return;
  }
  if (type == QLatin1String("chat-message")) {
    d->handleChat(peer, body);
    return;
  }
  if (type.startsWith(QLatin1String("lock-"))) {
    d->handleLock(peer, type, body);
    return;
  }
}

void CollabRoomCore::tick() {
  const qint64 now = d->nowMs();
  const auto expired = d->locks.takeExpired(now);
  for (const auto& lease : expired) {
    const QByteArray released = LockMessages::encodeReleased(lease.service,
      QString(), lease.item, lease.holder);
    auto it = d->rooms.constFind(lease.service);
    if (it != d->rooms.constEnd()) {
      for (const PeerId& target : it->peers) {
        d->sendTo(target, kChannelControl, released);
      }
    }
  }
  if (now - d->lastFlushMs >= 2000) {
    d->lastFlushMs = now;
    flushDirty(nullptr);
  }
}

bool CollabRoomCore::flushDirty(QString* error) {
  bool ok = true;
  for (auto it = d->rooms.begin(); it != d->rooms.end(); ++it) {
    if (it->dirty && d->store) {
      if (!d->saveRoomToStore(it.value(), error)) {
        ok = false;
      }
    }
  }
  return ok;
}

bool CollabRoomCore::flushAll(QString* error) {
  bool ok = true;
  for (auto it = d->rooms.begin(); it != d->rooms.end(); ++it) {
    if (!d->saveRoomToStore(it.value(), error)) {
      ok = false;
    }
  }
  return ok;
}

void CollabRoomCore::broadcastCatalog() {
  QVector<PeerId> targets = d->connectedPeers.values();
  std::sort(targets.begin(), targets.end());
  for (const PeerId& peer : targets) {
    const QByteArray payload = CatalogMessages::encodeCatalogResponse(
      d->catalogForPeer(peer));
    d->sendTo(peer, kChannelControl, payload);
  }
}

ServiceCatalog CollabRoomCore::catalog() const {
  return d->advertisedCatalog();
}

ServiceCatalog CollabRoomCore::catalogForPeer(const PeerId& peer) const {
  return d->catalogForPeer(peer);
}

void CollabRoomCore::setLobbyApprovedSubjects(const QSet<QString>& subjects) {
  d->lobbyApprovedSubjects = subjects;
}

bool CollabRoomCore::isPeerLobbyApproved(const PeerId& peer) const {
  return !d->config.lobbyRequired
    || d->lobbyApprovedSubjects.contains(d->subjectFor(peer));
}

void CollabRoomCore::notifyPeerLobbyApproved(const PeerId& peer) {
  if (d->rooms.contains(d->config.guestRoomId)) {
    d->rooms[d->config.guestRoomId].peers.remove(peer);
    d->rooms[d->config.guestRoomId].chatSubscribers.remove(peer);
  }
  const QJsonObject obj{
    { QStringLiteral("v"), 1 },
    { QStringLiteral("type"), QStringLiteral("lobby-approved") },
  };
  d->sendTo(peer, kChannelControl, QJsonDocument(obj).toJson(QJsonDocument::Compact));
  d->sendLobbyState(peer);
  d->sendTo(peer, kChannelControl, CatalogMessages::encodeCatalogResponse(
    d->catalogForPeer(peer)));
}

void CollabRoomCore::notifyPeerLobbyDenied(const PeerId& peer,
  const QString& reason) {
  const QJsonObject obj{
    { QStringLiteral("v"), 1 },
    { QStringLiteral("type"), QStringLiteral("lobby-denied") },
    { QStringLiteral("reason"), reason },
  };
  d->sendTo(peer, kChannelControl, QJsonDocument(obj).toJson(QJsonDocument::Compact));
  d->sendLobbyState(peer);
}

AccessPolicy CollabRoomCore::policyForService(const QString& serviceId) const {
  const auto it = d->rooms.constFind(serviceId);
  return it == d->rooms.constEnd() ? AccessPolicy() : it->policy;
}

QHash<QString, QString> CollabRoomCore::rolesForService(
  const QString& serviceId) const {
  const auto it = d->rooms.constFind(serviceId);
  return it == d->rooms.constEnd() ? QHash<QString, QString>() : it->roles;
}

void CollabRoomCore::setBridgeServiceIds(const QSet<QString>& serviceIds,
  const QSet<QString>& remoteServiceIds) {
  d->bridgeIds = serviceIds;
  d->bridgeRemoteIds = remoteServiceIds;
  for (auto it = d->bridgeRights.begin(); it != d->bridgeRights.end();) {
    if (!serviceIds.contains(it.key())) {
      it = d->bridgeRights.erase(it);
    }
    else {
      ++it;
    }
  }
}

QSet<QString> CollabRoomCore::bridgeServiceIds() const {
  return d->bridgeIds;
}

void CollabRoomCore::setBridgePeerRights(const PeerId& peer,
  const QString& serviceId, const EffectiveRights& rights) {
  if (peer.isEmpty() || serviceId.isEmpty()) {
    return;
  }
  d->bridgeRights[serviceId].insert(peer, rights);
}

bool CollabRoomCore::hasBridgePeerRights(const PeerId& peer,
  const QString& serviceId) const {
  return d->bridgeRightsFor(peer, serviceId).has_value();
}

void CollabRoomCore::clearBridgePeerRights(const PeerId& peer) {
  for (auto it = d->bridgeRights.begin(); it != d->bridgeRights.end(); ++it) {
    it.value().remove(peer);
  }
}

bool CollabRoomCore::ingestBridgedChatMessage(const QString& serviceId,
  const ChatMessage& message) {
  if (!d->cb.sendToPeer || !d->bridgeIds.contains(serviceId)
    || message.id.isEmpty() || message.deleted || message.text.isEmpty()) {
    return false;
  }
  Private::Room* room = d->findRoom(serviceId);
  if (!room || !room->descriptor.enabled || !d->store) {
    return false;
  }
  ChatMessage storedMsg = message;
  storedMsg.serviceId = serviceId;
  storedMsg.sync = false;
  storedMsg.deleted = false;
  storedMsg.fromAuthor = true;
  storedMsg.version = qMax<qint64>(1, storedMsg.version);
  storedMsg.serverSeq = 0;

  QString error;
  qint64 seq = 0;
  bool inserted = false;
  if (!d->store->appendChatMessageWithSeq(storedMsg, &seq, &inserted, &error)) {
    qWarning() << "CollabRoomCore: bridge message persist failed:" << error;
    return false;
  }
  if (!inserted) {
    return false;
  }
  storedMsg.serverSeq = seq;
  ChatJournal* journal = d->journalFor(*room);
  bool journalChanged = false;
  if (journal) {
    journal->receiveState(storedMsg, true, false, &journalChanged, &error);
  }
  d->broadcastLiveChat(*room, storedMsg);
  return true;
}

bool CollabRoomCore::loadStoredChatPage(const QString& serviceId,
  qint64 afterSeq, int limit, ChatSyncStorePage* out) const {
  if (!d->store || !out || serviceId.isEmpty()) {
    return false;
  }
  return d->store->loadChatPage(serviceId, afterSeq, limit, out, nullptr);
}

bool CollabRoomCore::removeService(const QString& serviceId, QString* error) {
  const auto it = d->rooms.constFind(serviceId);
  if (it == d->rooms.constEnd()) {
    return true;
  }
  const QHash<QString, QString> roles = it->roles;
  d->rooms.erase(it);
  if (d->store) {
    for (auto rit = roles.constBegin(); rit != roles.constEnd(); ++rit) {
      d->store->removeRole(serviceId, rit.key(), nullptr);
    }
    if (!d->store->removeService(serviceId, error)) {
      return false;
    }
  }
  d->journals.remove(serviceId);
  return true;
}

QJsonObject CollabRoomCore::statusSummary() const {
  QJsonObject root;
  root.insert(QStringLiteral("server"), d->config.serverName);
  root.insert(QStringLiteral("peerId"), d->serverHex());
  QJsonArray roomsArray;
  for (auto it = d->rooms.constBegin(); it != d->rooms.constEnd(); ++it) {
    QJsonObject entry;
    entry.insert(QStringLiteral("id"), it.key());
    entry.insert(QStringLiteral("name"), it->descriptor.name);
    entry.insert(QStringLiteral("enabled"), it->descriptor.enabled);
    entry.insert(QStringLiteral("epoch"),
      QJsonValue(static_cast<qint64>(it->descriptor.authority.epoch)));
    entry.insert(QStringLiteral("leader"), it->descriptor.authority.leader);
    entry.insert(QStringLiteral("peers"), it->peers.size());
    entry.insert(QStringLiteral("chatSubscribers"), it->chatSubscribers.size());
    entry.insert(QStringLiteral("participantsLimit"), d->participantLimit(it.value()));
    const auto docIt = it->docs.constFind(it->descriptor.document.id);
    if (docIt != it->docs.constEnd() && docIt.value()) {
      entry.insert(QStringLiteral("boardRevision"),
        QJsonValue(static_cast<qint64>(docIt.value()->boardState->revision())));
    }
    const auto jt = d->journals.constFind(it.key());
    entry.insert(QStringLiteral("chatMessages"),
      jt != d->journals.constEnd() ? jt.value()->history(100000).size() : 0);
    roomsArray.append(entry);
  }
  root.insert(QStringLiteral("rooms"), roomsArray);
  return root;
}
