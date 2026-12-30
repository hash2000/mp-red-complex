#include "Libs/Collab/access/room_board_rules.h"

#include "Libs/Collab/access/document_rights.h"

#include <QJsonArray>

namespace {

const ServiceDocument* findDoc(const ServiceDescriptor& descriptor,
	const QString& documentId) {
	if (descriptor.document.id.isEmpty()) {
		return nullptr;
	}
	if (documentId.isEmpty() || descriptor.document.id == documentId) {
		return &descriptor.document;
	}
	return nullptr;
}

} // namespace

QString RoomBoardRules::canonicalSubject(const QString& subject) {
	QString effectiveSubject = subject.trimmed();
	if (effectiveSubject.isEmpty()) {
		return QStringLiteral("all");
	}
	if (effectiveSubject != QLatin1String("all")
		&& !effectiveSubject.startsWith(QLatin1String("user:"))
		&& !effectiveSubject.startsWith(QLatin1String("peer:"))
		&& !effectiveSubject.startsWith(QLatin1String("role:"))) {
		return QStringLiteral("user:") + effectiveSubject;
	}
	return effectiveSubject;
}

QString RoomBoardRules::bareSubject(const QString& subject) {
	return subject.startsWith(QStringLiteral("user:"))
		? subject.mid(5) : subject;
}

bool RoomBoardRules::isOwnerSubject(const ServiceDescriptor& descriptor,
	const QString& subject) {
	if (descriptor.owner.isEmpty()) {
		return false;
	}
	return descriptor.owner == subject || descriptor.owner == bareSubject(subject);
}

EffectiveRights RoomBoardRules::ownerRights(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QVector<RightDeclaration>& declarations) {
	EffectiveRights rights;
	rights.revision = policy.revision();
	rights.epoch = descriptor.authority.epoch;
	for (const auto& declaration : declarations) {
		rights.values.insert(declaration.key,
			declaration.type == RightType::Bool
				? QVariant(true) : declaration.defaultValue);
	}
	return rights;
}

std::optional<EffectiveRights> RoomBoardRules::rightsForSubject(
	const ServiceDescriptor& descriptor, const AccessPolicy& policy,
	const QString& subject, const QString& documentId, const QString& itemId) {
	const QString effectiveSubject = canonicalSubject(subject);
	const ServiceDocument* document = findDoc(descriptor, documentId);
	const QString documentClass = document ? document->documentClass : QString();
	const QString documentKey = document ? document->id : documentId;
	const QVector<RightDeclaration> declarations =
		DocumentRights::declarationsFor(documentClass);
	if (isOwnerSubject(descriptor, effectiveSubject)) {
		return ownerRights(descriptor, policy, declarations);
	}
	if (!itemId.isEmpty()) {
		return policy.effective(effectiveSubject, declarations, documentClass,
			documentKey, itemId);
	}
	return policy.effectiveForDocument(effectiveSubject, declarations,
		documentClass, documentKey);
}

bool RoomBoardRules::allowedByRights(const EffectiveRights& rights,
	const QString& key, const QString& itemId) {
	if (!itemId.isEmpty()) {
		const QVariant item = rights.itemValue(itemId, key, QVariant());
		if (item.isValid()) {
			return item.toBool();
		}
	}
	return rights.allowed(key, false);
}

bool RoomBoardRules::canItemKey(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	const QString& key, const QString& itemId) {
	const auto rights = rightsForSubject(descriptor, policy,
		subject.isEmpty() ? QStringLiteral("all") : subject, documentId, itemId);
	return rights && allowedByRights(*rights, key, itemId);
}

bool RoomBoardRules::canView(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId) {
	const ServiceDocument* document = findDoc(descriptor, documentId);
	const QString key = DocumentRights::viewKey(
		document ? document->documentClass : QString());
	const auto rights = rightsForSubject(descriptor, policy,
		subject.isEmpty() ? QStringLiteral("all") : subject, documentId);
	return rights && allowedByRights(*rights, key, QString());
}

QString RoomBoardRules::editKey(const ServiceDescriptor& descriptor,
	const QString& documentId) {
	const ServiceDocument* document = findDoc(descriptor, documentId);
	return DocumentRights::editKey(document ? document->documentClass : QString());
}

bool RoomBoardRules::canEdit(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId) {
	const auto rights = rightsForSubject(descriptor, policy,
		subject.isEmpty() ? QStringLiteral("all") : subject, documentId);
	return rights && allowedByRights(*rights, editKey(descriptor, documentId), QString());
}

bool RoomBoardRules::canCreateKind(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	const QString& kind) {
	const auto rights = rightsForSubject(descriptor, policy,
		subject.isEmpty() ? QStringLiteral("all") : subject, documentId);
	if (!rights) {
		return false;
	}
	QString normalizedKind = kind;
	if (normalizedKind == QLatin1String("rich-text")) {
		normalizedKind = QStringLiteral("header");
	}
	return rights->value(QStringLiteral("board.card.create"))
		.toStringList().contains(normalizedKind);
}

QHash<QString, QJsonObject> RoomBoardRules::boardItemsById(
	const QJsonObject& state) {
	QHash<QString, QJsonObject> result;
	const QJsonArray items = state.value(QStringLiteral("items")).toArray();
	for (const auto& value : items) {
		const QJsonObject item = value.toObject();
		const QString id = item.value(QStringLiteral("id")).toString();
		if (!id.isEmpty()) {
			result.insert(id, item);
		}
	}
	return result;
}

bool RoomBoardRules::canModifyBoardItem(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	const QJsonObject& oldItem, const QJsonObject& newItem, QString* deniedKey) {
	const QString itemId = newItem.value(QStringLiteral("id")).toString();
	const auto deny = [deniedKey](const QString& key) {
		if (deniedKey) {
			*deniedKey = key;
		}
		return false;
	};
	const QJsonObject oldRect = oldItem.value(QStringLiteral("rect")).toObject();
	const QJsonObject newRect = newItem.value(QStringLiteral("rect")).toObject();
	if (oldRect != newRect) {
		if ((oldRect.value(QStringLiteral("width")) != newRect.value(QStringLiteral("width"))
			|| oldRect.value(QStringLiteral("height")) != newRect.value(QStringLiteral("height")))
			&& !canItemKey(descriptor, policy, subject, documentId,
				QStringLiteral("board.card.resize"), itemId)) {
			return deny(QStringLiteral("board.card.resize"));
		}
		if ((oldRect.value(QStringLiteral("x")) != newRect.value(QStringLiteral("x"))
			|| oldRect.value(QStringLiteral("y")) != newRect.value(QStringLiteral("y")))
			&& !canItemKey(descriptor, policy, subject, documentId,
				QStringLiteral("board.card.move"), itemId)) {
			return deny(QStringLiteral("board.card.move"));
		}
	}
	static const QStringList titleFields = {
		QStringLiteral("title"), QStringLiteral("caption") };
	for (const QString& field : titleFields) {
		if (oldItem.value(field).toString() != newItem.value(field).toString()
			&& !canItemKey(descriptor, policy, subject, documentId,
				QStringLiteral("board.card.title.edit"), itemId)) {
			return deny(QStringLiteral("board.card.title.edit"));
		}
	}
	static const QStringList contentFields = {
		QStringLiteral("text"), QStringLiteral("content"),
		QStringLiteral("contentType"), QStringLiteral("contentMimeTypes"),
		QStringLiteral("contentDocumentId") };
	for (const QString& field : contentFields) {
		const bool changed = field == QLatin1String("contentMimeTypes")
			? oldItem.value(field).toArray().toVariantList()
				!= newItem.value(field).toArray().toVariantList()
			: oldItem.value(field).toString() != newItem.value(field).toString();
		if (changed && !canItemKey(descriptor, policy, subject, documentId,
			QStringLiteral("board.card.content.edit"), itemId)) {
			return deny(QStringLiteral("board.card.content.edit"));
		}
	}
	for (auto it = newItem.constBegin(); it != newItem.constEnd(); ++it) {
		const QString key = it.key();
		if (key == QLatin1String("id") || key == QLatin1String("kind")
			|| key == QLatin1String("rect") || key == QLatin1String("restricted")
			|| titleFields.contains(key) || contentFields.contains(key)) {
			continue;
		}
		if (oldItem.value(key) != it.value()
			&& !canItemKey(descriptor, policy, subject, documentId,
				key == QLatin1String("locked")
					? QStringLiteral("board.card.move") : QStringLiteral("board.card.content.edit"),
				itemId)) {
			return deny(key == QLatin1String("locked")
				? QStringLiteral("board.card.move") : QStringLiteral("board.card.content.edit"));
		}
	}
	return true;
}

bool RoomBoardRules::canPerformBoardOp(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	const QJsonObject& currentBoardState, bool legacyShapeExists,
	const QString& type, const QJsonObject& payload, QString* deniedKey) {
	const auto deny = [deniedKey](const QString& key) {
		if (deniedKey) {
			*deniedKey = key;
		}
		return false;
	};
	if (type == QLatin1String("board-upsert")) {
		const QJsonObject shape = payload.value(QStringLiteral("shape")).toObject();
		const QString id = shape.value(QStringLiteral("id")).toString();
		const QString shapeType = shape.value(QStringLiteral("type")).toString();
		if (canItemKey(descriptor, policy, subject, documentId,
			QStringLiteral("board.card.content.edit"), id)
			|| canItemKey(descriptor, policy, subject, documentId,
				QStringLiteral("board.line.edit"), QString())) {
			return true;
		}
		if (!legacyShapeExists) {
			const QString kind = shapeType == QLatin1String("text")
				? QStringLiteral("text") : QStringLiteral("line");
			if (!canCreateKind(descriptor, policy, subject, documentId, kind)) {
				return deny(QStringLiteral("board.card.create"));
			}
			return true;
		}
		const QString key = shapeType == QLatin1String("text")
			? QStringLiteral("board.card.content.edit") : QStringLiteral("board.line.edit");
		if (!canItemKey(descriptor, policy, subject, documentId, key, id)) {
			return deny(key);
		}
		return true;
	}
	if (type == QLatin1String("board-remove")) {
		const QString id = payload.value(QStringLiteral("id")).toString();
		if (!canItemKey(descriptor, policy, subject, documentId,
				QStringLiteral("board.card.delete"), id)
			&& !canItemKey(descriptor, policy, subject, documentId,
				QStringLiteral("board.card.content.edit"), id)) {
			return deny(QStringLiteral("board.card.delete"));
		}
		return true;
	}

	const QHash<QString, QJsonObject> currentItems = boardItemsById(currentBoardState);
	if (type == QLatin1String("add")) {
		const QJsonObject item = payload.value(QStringLiteral("item")).toObject();
		const QString id = item.value(QStringLiteral("id")).toString();
		const auto oldIt = currentItems.constFind(id);
		if (oldIt == currentItems.constEnd()) {
			const QString kind = item.value(QStringLiteral("kind")).toString();
			if (!canCreateKind(descriptor, policy, subject, documentId, kind)) {
				return deny(QStringLiteral("board.card.create"));
			}
			return true;
		}
		return canModifyBoardItem(descriptor, policy, subject, documentId,
			oldIt.value(), item, deniedKey);
	}
	if (type == QLatin1String("remove")) {
		const QString id = payload.value(QStringLiteral("id")).toString();
		if (!canItemKey(descriptor, policy, subject, documentId,
			QStringLiteral("board.card.delete"), id)) {
			return deny(QStringLiteral("board.card.delete"));
		}
		return true;
	}
	if (type == QLatin1String("move")) {
		const QString id = payload.value(QStringLiteral("id")).toString();
		const QJsonObject newRect = payload.value(QStringLiteral("rect")).toObject();
		const auto oldIt = currentItems.constFind(id);
		if (oldIt != currentItems.constEnd()) {
			const QJsonObject oldRect = oldIt.value().value(QStringLiteral("rect")).toObject();
			if (!newRect.isEmpty() && oldRect != newRect) {
				if ((oldRect.value(QStringLiteral("width")) != newRect.value(QStringLiteral("width"))
					|| oldRect.value(QStringLiteral("height")) != newRect.value(QStringLiteral("height")))
					&& !canItemKey(descriptor, policy, subject, documentId,
						QStringLiteral("board.card.resize"), id)) {
					return deny(QStringLiteral("board.card.resize"));
				}
			}
		}
		if (!canItemKey(descriptor, policy, subject, documentId,
			QStringLiteral("board.card.move"), id)) {
			return deny(QStringLiteral("board.card.move"));
		}
		return true;
	}
	if (type == QLatin1String("order")) {
		const QJsonArray ids = payload.value(QStringLiteral("ids")).toArray();
		if (ids.isEmpty() && !canItemKey(descriptor, policy, subject, documentId,
			QStringLiteral("board.card.move"), QString())) {
			return deny(QStringLiteral("board.card.move"));
		}
		for (const auto& idValue : ids) {
			if (!canItemKey(descriptor, policy, subject, documentId,
				QStringLiteral("board.card.move"), idValue.toString())) {
				return deny(QStringLiteral("board.card.move"));
			}
		}
		return true;
	}
	if (type == QLatin1String("connection-add")
		|| type == QLatin1String("connection-remove")) {
		if (!canItemKey(descriptor, policy, subject, documentId,
			QStringLiteral("board.connection.edit"), QString())) {
			return deny(QStringLiteral("board.connection.edit"));
		}
		return true;
	}
	return deny(QStringLiteral("board.card.content.edit"));
}

bool RoomBoardRules::validateBoardStateDiff(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	const QJsonObject& currentState, const QJsonObject& incomingState,
	QString* deniedKey) {
	const QHash<QString, QJsonObject> currentItems = boardItemsById(currentState);
	const QHash<QString, QJsonObject> incomingItems = boardItemsById(incomingState);
	bool allowed = incomingState.contains(QStringLiteral("items"));
	for (auto it = incomingItems.constBegin(); allowed && it != incomingItems.constEnd(); ++it) {
		const auto oldIt = currentItems.constFind(it.key());
		if (oldIt == currentItems.constEnd()) {
			const QString kind = it.value().value(QStringLiteral("kind")).toString();
			if (!canCreateKind(descriptor, policy, subject, documentId, kind)) {
				if (deniedKey) {
					*deniedKey = QStringLiteral("board.card.create");
				}
				allowed = false;
			}
		}
		else if (oldIt.value() != it.value()) {
			allowed = canModifyBoardItem(descriptor, policy, subject, documentId,
				oldIt.value(), it.value(), deniedKey);
		}
	}
	for (auto it = currentItems.constBegin(); allowed && it != currentItems.constEnd(); ++it) {
		if (!incomingItems.contains(it.key())) {
			if (!canItemKey(descriptor, policy, subject, documentId,
				QStringLiteral("board.card.delete"), it.key())) {
				if (deniedKey) {
					*deniedKey = QStringLiteral("board.card.delete");
				}
				allowed = false;
			}
		}
	}
	return allowed;
}

QJsonObject RoomBoardRules::projectBoardItem(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	QJsonObject item) {
	const QString itemId = item.value(QStringLiteral("id")).toString();
	QStringList restricted;
	for (const auto& value : item.value(QStringLiteral("restricted")).toArray()) {
		if (!restricted.contains(value.toString())) {
			restricted.append(value.toString());
		}
	}
	if (!canItemKey(descriptor, policy, subject, documentId,
		QStringLiteral("board.card.content.read"), itemId)) {
		item.remove(QStringLiteral("text"));
		item.remove(QStringLiteral("content"));
		item.remove(QStringLiteral("contentType"));
		item.remove(QStringLiteral("contentMimeTypes"));
		item.remove(QStringLiteral("contentDocumentId"));
		if (!restricted.contains(QStringLiteral("content"))) {
			restricted.append(QStringLiteral("content"));
		}
	}
	if (!canItemKey(descriptor, policy, subject, documentId,
		QStringLiteral("board.card.title.read"), itemId)) {
		item.remove(QStringLiteral("title"));
		item.remove(QStringLiteral("caption"));
		if (!restricted.contains(QStringLiteral("title"))) {
			restricted.append(QStringLiteral("title"));
		}
	}
	if (!restricted.isEmpty()) {
		QJsonArray array;
		for (const QString& entry : restricted) {
			array.append(entry);
		}
		item.insert(QStringLiteral("restricted"), array);
	}
	return item;
}

QJsonObject RoomBoardRules::projectBoardState(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	const QJsonObject& state) {
	QJsonObject projected = state;
	QJsonArray items;
	for (const auto& value : state.value(QStringLiteral("items")).toArray()) {
		items.append(projectBoardItem(descriptor, policy, subject, documentId,
			value.toObject()));
	}
	if (state.contains(QStringLiteral("items"))) {
		projected.insert(QStringLiteral("items"), items);
	}
	return projected;
}
