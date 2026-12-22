#include "Content/CollabModule/services/board_crdt_state.h"

#include <QJsonArray>

namespace {

int itemIndex(const QJsonArray& items, const QString& id) {
	for (int i = 0; i < items.size(); i++) {
		if (items.at(i).toObject().value(QStringLiteral("id")).toString() == id) {
			return i;
		}
	}
	return -1;
}

} // namespace

BoardCrdtState::BoardCrdtState(QJsonObject initialState)
	: state(std::move(initialState)) {
}

bool BoardCrdtState::validate(const ReplicaOp& op, bool remote,
	QString* error) const {
	if (op.type != QStringLiteral("add")
		&& op.type != QStringLiteral("remove")
		&& op.type != QStringLiteral("move")
		&& op.type != QStringLiteral("order")
		&& op.type != QStringLiteral("connection-add")
		&& op.type != QStringLiteral("connection-remove")) {
		if (error) {
			*error = QStringLiteral("Неизвестная операция доски: %1").arg(op.type);
		}
		return false;
	}
	if (remote && op.serverSeq == 0) {
		if (error) {
			*error = QStringLiteral("Операция доски без serverSeq.");
		}
		return false;
	}
	const QString id = op.payload.value(QStringLiteral("id")).toString();
	if (id.isEmpty() && op.type != QStringLiteral("connection-add")
		&& op.type != QStringLiteral("order")) {
		if (error) {
			*error = QStringLiteral("Операция доски без id.");
		}
		return false;
	}
	if (op.type == QStringLiteral("order")
		&& !op.payload.value(QStringLiteral("ids")).isArray()) {
		if (error) {
			*error = QStringLiteral("Операция порядка без списка id.");
		}
		return false;
	}
	return true;
}

bool BoardCrdtState::apply(const ReplicaOp& op, QString*) {
	QJsonArray items = state.value(QStringLiteral("items")).toArray();
	QJsonArray connections = state.value(QStringLiteral("connections")).toArray();
	const QString id = op.payload.value(QStringLiteral("id")).toString();

	if (op.type == QStringLiteral("add")) {
		const QJsonObject item = op.payload.value(QStringLiteral("item")).toObject();
		const QString itemId = item.value(QStringLiteral("id")).toString();
		const int index = itemIndex(items, itemId);
		if (index >= 0) {
			items.replace(index, item);
		}
		else {
			items.append(item);
		}
	}
	else if (op.type == QStringLiteral("remove")) {
		for (int i = items.size() - 1; i >= 0; i--) {
			if (items.at(i).toObject().value(QStringLiteral("id")).toString()
				== id) {
				items.removeAt(i);
			}
		}
		for (int i = connections.size() - 1; i >= 0; i--) {
			const QJsonObject connection = connections.at(i).toObject();
			if (connection.value(QStringLiteral("from")).toString() == id
				|| connection.value(QStringLiteral("to")).toString() == id) {
				connections.removeAt(i);
			}
		}
	}
	else if (op.type == QStringLiteral("move")) {
		const int index = itemIndex(items, id);
		if (index >= 0) {
			QJsonObject item = items.at(index).toObject();
			item.insert(QStringLiteral("rect"),
				op.payload.value(QStringLiteral("rect")).toObject());
			items.replace(index, item);
		}
	}
	else if (op.type == QStringLiteral("order")) {
		// Z-порядок — это порядок массива items, отдельного поля у элемента
		// нет. Видимые границы, части элементов и связи от перестановки не
		// меняются, поэтому набор остальных операций её не публикует: без
		// этой операции перестановка остаётся только на своей доске.
		const QJsonArray ids = op.payload.value(QStringLiteral("ids")).toArray();
		QJsonArray ordered;
		QSet<QString> placed;
		for (const auto& value : ids) {
			const QString itemId = value.toString();
			if (itemId.isEmpty() || placed.contains(itemId)) {
				continue;
			}
			const int index = itemIndex(items, itemId);
			if (index >= 0) {
				ordered.append(items.at(index));
				placed.insert(itemId);
			}
		}
		// Элементы, о которых операция не знает, остаются на месте: порядок
		// после прихода запоздавших add не должен ломаться.
		for (const auto& value : items) {
			const QString itemId =
				value.toObject().value(QStringLiteral("id")).toString();
			if (!placed.contains(itemId)) {
				ordered.append(value);
			}
		}
		items = ordered;
	}
	else if (op.type == QStringLiteral("connection-add")) {
		const QJsonObject connection =
			op.payload.value(QStringLiteral("connection")).toObject();
		const QString connectionId =
			connection.value(QStringLiteral("id")).toString();
		int existing = -1;
		for (int i = 0; i < connections.size(); i++) {
			if (connections.at(i).toObject().value(QStringLiteral("id"))
				.toString() == connectionId) {
				existing = i;
				break;
			}
		}
		// Повторный id связи делает снимок неразбираемым для Board::fromJson,
		// и доска зависает на старом состоянии навсегда. Поэтому связь
		// заменяется, как и элемент в операции add.
		if (existing >= 0) {
			connections.replace(existing, connection);
		}
		else {
			connections.append(connection);
		}
	}
	else if (op.type == QStringLiteral("connection-remove")) {
		for (int i = connections.size() - 1; i >= 0; i--) {
			if (connections.at(i).toObject().value(QStringLiteral("id")).toString()
				== id) {
				connections.removeAt(i);
			}
		}
	}
	state.insert(QStringLiteral("items"), items);
	state.insert(QStringLiteral("connections"), connections);
	version++;
	return true;
}

QJsonObject BoardCrdtState::snapshot() const {
	return state;
}

bool BoardCrdtState::restore(const QJsonObject& snapshot, QString*) {
	state = snapshot;
	version++;
	return true;
}

quint64 BoardCrdtState::revision() const {
	return version;
}
