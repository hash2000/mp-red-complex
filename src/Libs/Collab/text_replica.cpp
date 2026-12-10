#include "Libs/Collab/text_replica.h"

#include <QJsonArray>
#include <QSet>

#include <algorithm>

TextReplica::TextReplica(const QString& replicaId)
	: replica(replicaId) {
}

void TextReplica::setReplicaId(const QString& replicaId) {
	replica = replicaId;
}

const QString& TextReplica::replicaId() const {
	return replica;
}

QString TextReplica::text() const {
	QString result;
	result.reserve(order.size());
	for (const auto& key : order) {
		const auto it = characters.constFind(key);
		if (it != characters.constEnd() && !it.value().deleted) {
			result.append(it.value().value);
		}
	}
	return result;
}

int TextReplica::length() const {
	int result = 0;
	for (const auto& key : order) {
		const auto it = characters.constFind(key);
		if (it != characters.constEnd() && !it.value().deleted) {
			result++;
		}
	}
	return result;
}

bool TextReplica::isEmpty() const {
	return length() == 0;
}

quint64 TextReplica::lamport() const {
	return nextCounter;
}

QVector<CollabTextChar> TextReplica::insertLocal(int index, const QString& value) {
	QVector<CollabTextChar> result;
	if (value.isEmpty()) {
		return result;
	}

	index = qBound(0, index, length());
	CollabCharId origin;
	if (index > 0) {
		const auto leftKey = visibleKeyAt(index - 1);
		if (!leftKey.isEmpty()) {
			origin = characters.value(leftKey).id;
		}
	}

	for (const auto& symbol : value) {
		CollabTextChar character;
		character.id.counter = ++nextCounter;
		character.id.replica = replica;
		character.origin = origin;
		character.value = QString(symbol);
		characters.insert(character.id.key(), character);
		result.append(character);
		origin = character.id;
	}

	rebuild();
	notifyChanged();
	return result;
}

QVector<CollabCharId> TextReplica::removeLocal(int index, int count) {
	QVector<CollabCharId> result;
	if (count <= 0 || order.isEmpty()) {
		return result;
	}

	index = qBound(0, index, length());
	const int end = qMin(length(), index + count);
	int visibleIndex = -1;
	for (const auto& key : order) {
		auto it = characters.find(key);
		if (it == characters.end() || it.value().deleted) {
			continue;
		}
		visibleIndex++;
		if (visibleIndex < index || visibleIndex >= end) {
			continue;
		}
		it.value().deleted = true;
		result.append(it.value().id);
	}

	if (!result.isEmpty()) {
		rebuild();
		notifyChanged();
	}
	return result;
}

bool TextReplica::applyInsert(const CollabTextChar& character) {
	if (character.id.isRoot() || character.value.isEmpty()) {
		return false;
	}
	if (characters.contains(character.id.key())) {
		return false;
	}

	auto stored = character;
	if (!stored.origin.isRoot() && !characters.contains(stored.origin.key())) {
		// Операция пришла раньше предка: сохраняем в корне, чтобы не потерять
		// текст; при последующем снапшоте/операции порядок восстановится.
		stored.origin = CollabCharId{};
	}

	characters.insert(stored.id.key(), stored);
	nextCounter = qMax(nextCounter, stored.id.counter);
	rebuild();
	notifyChanged();
	return true;
}

bool TextReplica::applyDelete(const CollabCharId& id) {
	if (id.isRoot()) {
		return false;
	}
	const auto it = characters.find(id.key());
	if (it == characters.end()) {
		return false;
	}
	if (it.value().deleted) {
		return false;
	}
	it.value().deleted = true;
	nextCounter = qMax(nextCounter, id.counter);
	rebuild();
	notifyChanged();
	return true;
}

QJsonObject TextReplica::snapshot() const {
	QJsonArray list;
	for (const auto& character : characters) {
		list.append(character.toJson());
	}

	QJsonObject object;
	object.insert(QStringLiteral("replica"), replica);
	object.insert(QStringLiteral("lamport"), static_cast<qint64>(nextCounter));
	object.insert(QStringLiteral("chars"), list);
	return object;
}

bool TextReplica::applySnapshot(const QJsonObject& snapshot, QString* error) {
	const auto list = snapshot.value(QStringLiteral("chars")).toArray();
	if (list.isEmpty() && snapshot.contains(QStringLiteral("chars"))
		&& !snapshot.value(QStringLiteral("chars")).isArray()) {
		if (error) {
			*error = QStringLiteral("Некорректный снапшот текста.");
		}
		return false;
	}

	bool changed = false;
	for (const auto& value : list) {
		const auto character = CollabTextChar::fromJson(value.toObject());
		if (!character) {
			continue;
		}
		const auto existing = characters.find(character->id.key());
		if (existing == characters.end()) {
			characters.insert(character->id.key(), *character);
			changed = true;
		}
		else if (character->deleted && !existing.value().deleted) {
			existing.value().deleted = true;
			changed = true;
		}
		nextCounter = qMax(nextCounter, character->id.counter);
	}

	nextCounter = qMax(nextCounter, static_cast<quint64>(
		snapshot.value(QStringLiteral("lamport")).toVariant().toULongLong()));

	if (changed) {
		rebuild();
		notifyChanged();
	}
	return true;
}

void TextReplica::setChangedCallback(ChangeCallback callback) {
	changed = std::move(callback);
}

QString TextReplica::visibleKeyAt(int index) const {
	int visibleIndex = -1;
	for (const auto& key : order) {
		const auto it = characters.constFind(key);
		if (it == characters.constEnd() || it.value().deleted) {
			continue;
		}
		visibleIndex++;
		if (visibleIndex == index) {
			return key;
		}
	}
	return {};
}

void TextReplica::rebuild() {
	QHash<QString, QVector<QString>> children;
	for (auto it = characters.cbegin(); it != characters.cend(); ++it) {
		QString parent;
		if (!it.value().origin.isRoot()) {
			parent = it.value().origin.key();
			if (!characters.contains(parent)) {
				parent.clear();
			}
		}
		children[parent].append(it.key());
	}

	const auto compareKeys = [this](const QString& left, const QString& right) {
		return characters.value(left).id < characters.value(right).id;
	};
	for (auto it = children.begin(); it != children.end(); ++it) {
		std::sort(it.value().begin(), it.value().end(), compareKeys);
	}

	order.clear();
	QSet<QString> visited;
	const std::function<void(const QString&, int)> visit = [&](const QString& key, int depth) {
		if (depth > characters.size()) {
			return;
		}
		const auto list = children.constFind(key);
		if (list == children.constEnd()) {
			return;
		}
		for (const auto& child : list.value()) {
			if (visited.contains(child)) {
				continue;
			}
			visited.insert(child);
			order.append(child);
			visit(child, depth + 1);
		}
	};
	visit(QString(), 0);

	// Повреждённые/осиротевшие символы не теряем: добавляем в конец.
	QVector<QString> leftovers;
	for (auto it = characters.cbegin(); it != characters.cend(); ++it) {
		if (!visited.contains(it.key())) {
			leftovers.append(it.key());
		}
	}
	std::sort(leftovers.begin(), leftovers.end(), compareKeys);
	for (const auto& key : leftovers) {
		order.append(key);
		visited.insert(key);
	}
}

void TextReplica::notifyChanged() {
	if (changed) {
		changed();
	}
}
