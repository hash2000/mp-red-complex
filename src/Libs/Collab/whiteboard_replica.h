#pragma once
#include <QHash>
#include <QJsonObject>
#include <QPointF>
#include <QString>
#include <QVector>

#include <functional>
#include <optional>

/// Фигура доски. Одна фигура — один штрих/примитив; для изменений используется
/// LWW по (lamport, author), поэтому одновременные правки сходятся.
struct CollabShape {
	QString id;
	QString type;             ///< "stroke" | "rect" | "ellipse" | "text"
	QVector<QPointF> points;
	QString color;            ///< #rrggbb
	double width = 2.0;
	quint64 lamport = 0;
	QString author;
	bool deleted = false;

	QJsonObject toJson() const;
	static std::optional<CollabShape> fromJson(const QJsonObject& object);
};

/// Доска: набор фигур с LWW-разрешением конфликтов и tombstone-удалением.
class WhiteboardReplica {
public:
	using ChangeCallback = std::function<void()>;

	explicit WhiteboardReplica(const QString& replicaId = {});

	void setReplicaId(const QString& replicaId);
	const QString& replicaId() const;
	quint64 lamport() const;

	CollabShape addLocal(const QString& type, const QVector<QPointF>& points,
		const QString& color, double width = 2.0);
	bool removeLocal(const QString& id);
	bool upsertRemote(const CollabShape& shape);
	bool removeRemote(const QString& id);

	QVector<CollabShape> shapes() const;
	QJsonObject snapshot() const;
	bool applySnapshot(const QJsonObject& snapshot, QString* error = nullptr);

	void setChangedCallback(ChangeCallback callback);

private:
	bool applyShape(const CollabShape& shape);
	void notifyChanged();

	QString replica;
	quint64 nextCounter = 0;
	QHash<QString, CollabShape> shapesById;
	ChangeCallback changed;
};
