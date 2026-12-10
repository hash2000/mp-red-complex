#pragma once
#include "Libs/Collab/text_types.h"

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QVector>

#include <functional>

/// Текстовая CRDT (RGA): символы ссылаются на символ-предок, вставки после
/// одного предка упорядочиваются по (lamport, replica), удаления — tombstone.
///
/// Модель не зависит от UI и сети: transport/CollabSession передают операции,
/// а документ подписывается на changedCallback().
class TextReplica {
public:
	using ChangeCallback = std::function<void()>;

	explicit TextReplica(const QString& replicaId = {});

	void setReplicaId(const QString& replicaId);
	const QString& replicaId() const;

	QString text() const;
	int length() const;
	bool isEmpty() const;
	quint64 lamport() const;

	/// Локальная вставка; возвращает операции для рассылки.
	QVector<CollabTextChar> insertLocal(int index, const QString& value);
	/// Локальное удаление; возвращает идентификаторы для рассылки.
	QVector<CollabCharId> removeLocal(int index, int count);

	/// Применение удалённой операции. Идемпотентно.
	bool applyInsert(const CollabTextChar& character);
	bool applyDelete(const CollabCharId& id);

	QJsonObject snapshot() const;
	bool applySnapshot(const QJsonObject& snapshot, QString* error = nullptr);

	void setChangedCallback(ChangeCallback callback);

private:
	void rebuild();
	void notifyChanged();
	QString visibleKeyAt(int index) const;

	QString replica;
	quint64 nextCounter = 0;
	QHash<QString, CollabTextChar> characters;
	QVector<QString> order;
	ChangeCallback changed;
};
