#include "Libs/Board/model/board.h"
#include "Libs/Board/board_json.h"
#include "Libs/Board/item/board_card.h"
#include "Libs/Board/item/board_header_card.h"
#include "Libs/Board/item/board_item.h"
#include "Libs/Board/item/board_line.h"
#include "Libs/Board/item/board_text_card.h"
#include "Libs/Board/model/board_connection_path.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace {

constexpr qreal kPasteOffset = 24.0;
constexpr int kBoardFormatVersion = 1;

quint64 counterAfterId(const QString& id, const QString& prefix) {
	if (!id.startsWith(prefix)) {
		return 0;
	}
	bool ok = false;
	const qulonglong value = id.mid(prefix.size()).toULongLong(&ok);
	return ok ? static_cast<quint64>(value) + 1 : 0;
}

void assignError(QString* error, const QString& message) {
	if (error) {
		*error = message;
	}
}

/// Снимок состояния доски: элементы, связи, счётчики id и выделение. Снимок
/// используется и для undo/redo, и для отмены незавершённой группы правок.
struct BoardSnapshot {
	std::vector<std::unique_ptr<BoardItem>> items;
	QList<BoardConnection> connections;
	quint64 nextItemNumber = 0;
	quint64 nextConnectionNumber = 0;
	quint64 revision = 0;
};

} // namespace

struct Board::Private {
	explicit Private(Board* owner)
		: owner(owner) {
	}

	Board* owner;
	std::vector<std::unique_ptr<BoardItem>> items;
	QList<BoardConnection> connections;
	quint64 nextItemNumber = 0;
	quint64 nextConnectionNumber = 0;
	BoardOptions options;
	quint64 revision = 0;
	QColor defaultCardBackground{47, 54, 64};
	QString selectedConnectionId;
	BoardConnectionRouting defaultConnectionRouting =
		BoardConnectionRouting::Curved;

	int batchDepth = 0;
	bool batchCaptured = false;
	BoardSnapshot batchSnapshot;
	quint64 batchRevision = 0;

	bool restoring = false;
	std::vector<BoardSnapshot> undoStack;
	std::vector<BoardSnapshot> redoStack;

	std::vector<std::unique_ptr<BoardItem>> clipboardItems;
	QList<BoardConnection> clipboardConnections;
	int pasteCount = 0;

	QString nextItemId() {
		// id должны быть уникальны между узлами: локальный счётчик у двух
		// участников совпадает и приводил к замене чужой карточки.
		Q_UNUSED(nextItemNumber);
		return QStringLiteral("item-%1").arg(
			QUuid::createUuid().toString(QUuid::WithoutBraces));
	}

	QString nextConnectionId() {
		Q_UNUSED(nextConnectionNumber);
		return QStringLiteral("connection-%1").arg(
			QUuid::createUuid().toString(QUuid::WithoutBraces));
	}

	int indexOf(const BoardItem* item) const {
		for (std::size_t index = 0; index < items.size(); index++) {
			if (items[index].get() == item) {
				return static_cast<int>(index);
			}
		}
		return -1;
	}

	BoardItem* findById(const QString& id) const {
		for (const auto& item : items) {
			if (item->id() == id) {
				return item.get();
			}
		}
		return nullptr;
	}

	BoardCard* cardById(const QString& id) const {
		return dynamic_cast<BoardCard*>(findById(id));
	}

	void assignCallbacks(BoardItem* item) {
		item->setChangeCallbacks(
			[this] { recordUndo(); },
			[this] { notifyChanged(); });
	}

	BoardSnapshot capture() const {
		BoardSnapshot snapshot;
		snapshot.items.reserve(items.size());
		for (const auto& item : items) {
			snapshot.items.push_back(item->clone());
		}
		snapshot.connections = connections;
		snapshot.nextItemNumber = nextItemNumber;
		snapshot.nextConnectionNumber = nextConnectionNumber;
		snapshot.revision = revision;
		return snapshot;
	}

	void restore(const BoardSnapshot& snapshot) {
		items.clear();
		items.reserve(snapshot.items.size());
		for (const auto& source : snapshot.items) {
			auto item = source->clone();
			assignCallbacks(item.get());
			items.push_back(std::move(item));
		}
		connections = snapshot.connections;
		nextItemNumber = snapshot.nextItemNumber;
		nextConnectionNumber = snapshot.nextConnectionNumber;
		selectedConnectionId.clear();
		revision++;
	}

	void pushUndo(BoardSnapshot&& snapshot) {
		redoStack.clear();
		undoStack.push_back(std::move(snapshot));
		const std::size_t limit = static_cast<std::size_t>(qMax(1, options.undoLimit));
		while (undoStack.size() > limit) {
			undoStack.erase(undoStack.begin());
		}
	}

	void recordUndo() {
		if (restoring || !options.undoEnabled || batchDepth > 0) {
			return;
		}
		pushUndo(capture());
	}

	void notifyChanged() {
		revision++;
		if (restoring) {
			return;
		}
		emit owner->changed();
	}

	void notifySelectionChanged() {
		emit owner->selectionChanged();
		emit owner->changed();
	}

	/// Удалить связи, один конец которых указывает на удалённую карточку.
	void dropConnectionsFor(const QSet<QString>& removedIds) {
		if (removedIds.isEmpty()) {
			return;
		}
		QList<BoardConnection> kept;
		kept.reserve(connections.size());
		for (const auto& connection : connections) {
			if (removedIds.contains(connection.fromCardId)
				|| removedIds.contains(connection.toCardId)) {
				continue;
			}
			kept.append(connection);
		}
		connections = kept;
		if (!selectedConnectionId.isEmpty()
			&& !std::any_of(connections.cbegin(), connections.cend(),
				[this](const BoardConnection& connection) {
					return connection.id == selectedConnectionId;
				})) {
			selectedConnectionId.clear();
		}
	}
};

Board::Board(QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>(this)) {
}

Board::~Board() = default;

BoardTextCard* Board::addTextCard(const QRectF& rect, const QString& text) {
	d->recordUndo();
	auto item = std::make_unique<BoardTextCard>(rect, text);
	item->setBackground(d->defaultCardBackground);
	item->setId(d->nextItemId());
	d->assignCallbacks(item.get());
	auto* raw = item.get();
	d->items.push_back(std::move(item));
	d->notifyChanged();
	return raw;
}

BoardHeaderCard* Board::addHeaderCard(const QRectF& rect,
	const QString& title) {
	d->recordUndo();
	auto item = std::make_unique<BoardHeaderCard>(rect, title);
	item->setBackground(d->defaultCardBackground);
	item->setId(d->nextItemId());
	d->assignCallbacks(item.get());
	auto* raw = item.get();
	d->items.push_back(std::move(item));
	d->notifyChanged();
	return raw;
}

BoardLine* Board::addLine(const QPointF& start, const QPointF& end) {
	d->recordUndo();
	auto item = std::make_unique<BoardLine>(start, end);
	item->setId(d->nextItemId());
	d->assignCallbacks(item.get());
	auto* raw = item.get();
	d->items.push_back(std::move(item));
	d->notifyChanged();
	return raw;
}

bool Board::removeItem(BoardItem* item) {
	return removeItems(QList<BoardItem*>{ item });
}

bool Board::removeItems(const QList<BoardItem*>& input) {
	QSet<BoardItem*> unique;
	for (auto* item : input) {
		if (item && d->indexOf(item) >= 0) {
			unique.insert(item);
		}
	}
	if (unique.isEmpty()) {
		return false;
	}

	QSet<QString> removedIds;
	for (auto* item : unique) {
		removedIds.insert(item->id());
	}

	d->recordUndo();
	d->dropConnectionsFor(removedIds);
	d->items.erase(std::remove_if(d->items.begin(), d->items.end(),
		[&unique](const std::unique_ptr<BoardItem>& item) {
			return unique.contains(item.get());
		}), d->items.end());

	d->notifyChanged();
	d->notifySelectionChanged();
	return true;
}

bool Board::removeSelected() {
	const QList<BoardItem*> selected = selectedItems();
	if (!selected.isEmpty()) {
		return removeItems(selected);
	}
	if (!d->selectedConnectionId.isEmpty()) {
		return removeConnection(d->selectedConnectionId);
	}
	return false;
}

void Board::clear() {
	if (d->items.empty() && d->connections.isEmpty()
		&& d->selectedConnectionId.isEmpty()) {
		return;
	}
	d->recordUndo();
	d->items.clear();
	d->connections.clear();
	d->selectedConnectionId.clear();
	d->notifyChanged();
	d->notifySelectionChanged();
}

const std::vector<std::unique_ptr<BoardItem>>& Board::items() const {
	return d->items;
}

int Board::itemCount() const {
	return static_cast<int>(d->items.size());
}

BoardItem* Board::itemById(const QString& id) const {
	return d->findById(id);
}

BoardCard* Board::cardById(const QString& id) const {
	return d->cardById(id);
}

BoardItem* Board::itemAt(const QPointF& point, qreal tolerance) const {
	for (auto iterator = d->items.rbegin(); iterator != d->items.rend(); iterator++) {
		if ((*iterator)->hitTest(point, tolerance)) {
			return iterator->get();
		}
	}
	return nullptr;
}

BoardItem* Board::selectableItemAt(const QPointF& point, qreal tolerance) const {
	for (auto iterator = d->items.rbegin(); iterator != d->items.rend(); iterator++) {
		BoardItem* item = iterator->get();
		if (!item->locked() && item->hitTest(point, tolerance)) {
			return item;
		}
	}
	return nullptr;
}

QList<BoardItem*> Board::itemsInRect(const QRectF& rect) const {
	QList<BoardItem*> result;
	const QRectF normalized = rect.normalized();
	for (const auto& item : d->items) {
		if (item->locked()) {
			continue;
		}
		if (normalized.contains(item->visualBounds())) {
			result.append(item.get());
		}
	}
	return result;
}

QRectF Board::contentBounds() const {
	QRectF bounds;
	bool hasBounds = false;
	for (const auto& item : d->items) {
		const QRectF itemBounds = item->visualBounds();
		if (!hasBounds) {
			bounds = itemBounds;
			hasBounds = true;
		}
		else {
			bounds = bounds.united(itemBounds);
		}
	}
	return bounds;
}

void Board::selectItem(BoardItem* item, bool additive) {
	if (!item || item->locked() || d->indexOf(item) < 0) {
		return;
	}

	bool changed = !d->selectedConnectionId.isEmpty();
	d->selectedConnectionId.clear();
	if (!additive) {
		for (const auto& candidate : d->items) {
			if (candidate.get() != item && candidate->selected()) {
				candidate->setSelected(false);
				changed = true;
			}
		}
	}
	if (!item->selected()) {
		item->setSelected(true);
		changed = true;
	}
	if (changed) {
		d->notifySelectionChanged();
	}
}

void Board::deselectItem(BoardItem* item) {
	if (!item || !item->selected()) {
		return;
	}
	item->setSelected(false);
	d->selectedConnectionId.clear();
	d->notifySelectionChanged();
}

void Board::toggleSelected(BoardItem* item) {
	if (!item || item->locked() || d->indexOf(item) < 0) {
		return;
	}
	d->selectedConnectionId.clear();
	item->setSelected(!item->selected());
	d->notifySelectionChanged();
}

void Board::selectOnly(const QList<BoardItem*>& selection) {
	QSet<BoardItem*> wanted;
	for (auto* item : selection) {
		if (item && !item->locked() && d->indexOf(item) >= 0) {
			wanted.insert(item);
		}
	}

	bool changed = !d->selectedConnectionId.isEmpty();
	d->selectedConnectionId.clear();
	for (const auto& item : d->items) {
		const bool selected = wanted.contains(item.get());
		if (item->selected() != selected) {
			item->setSelected(selected);
			changed = true;
		}
	}
	if (changed) {
		d->notifySelectionChanged();
	}
}

void Board::selectAll() {
	bool changed = !d->selectedConnectionId.isEmpty();
	d->selectedConnectionId.clear();
	for (const auto& item : d->items) {
		if (!item->locked() && !item->selected()) {
			item->setSelected(true);
			changed = true;
		}
	}
	if (changed) {
		d->notifySelectionChanged();
	}
}

void Board::clearSelection() {
	bool changed = !d->selectedConnectionId.isEmpty();
	d->selectedConnectionId.clear();
	for (const auto& item : d->items) {
		if (item->selected()) {
			item->setSelected(false);
			changed = true;
		}
	}
	if (changed) {
		d->notifySelectionChanged();
	}
}

bool Board::isSelected(const BoardItem* item) const {
	return item && item->selected();
}

QList<BoardItem*> Board::selectedItems() const {
	QList<BoardItem*> selected;
	for (const auto& item : d->items) {
		if (item->selected()) {
			selected.append(item.get());
		}
	}
	return selected;
}

int Board::selectedCount() const {
	int count = 0;
	for (const auto& item : d->items) {
		if (item->selected()) {
			count++;
		}
	}
	return count;
}

QString Board::selectedConnectionId() const {
	return d->selectedConnectionId;
}

const BoardConnection* Board::selectedConnection() const {
	for (const auto& connection : d->connections) {
		if (connection.id == d->selectedConnectionId) {
			return &connection;
		}
	}
	return nullptr;
}

void Board::selectConnection(const QString& connectionId) {
	const bool exists = std::any_of(d->connections.cbegin(),
		d->connections.cend(), [&connectionId](const BoardConnection& connection) {
			return connection.id == connectionId;
		});
	if (!exists) {
		return;
	}

	bool changed = d->selectedConnectionId != connectionId;
	if (changed) {
		d->selectedConnectionId = connectionId;
	}
	for (const auto& item : d->items) {
		if (item->selected()) {
			item->setSelected(false);
			changed = true;
		}
	}
	if (changed) {
		d->notifySelectionChanged();
	}
}

void Board::clearConnectionSelection() {
	if (d->selectedConnectionId.isEmpty()) {
		return;
	}
	d->selectedConnectionId.clear();
	d->notifySelectionChanged();
}

void Board::moveSelection(const QPointF& delta) {
	if (delta.isNull()) {
		return;
	}
	const QList<BoardItem*> selected = selectedItems();
	if (selected.isEmpty()) {
		return;
	}

	beginBatch();
	for (auto* item : selected) {
		item->moveBy(delta);
	}
	endBatch();
}

void Board::bringToFront(BoardItem* item) {
	const int index = d->indexOf(item);
	if (index < 0 || index == static_cast<int>(d->items.size()) - 1) {
		return;
	}
	d->recordUndo();
	auto owned = std::move(d->items[static_cast<std::size_t>(index)]);
	d->items.erase(d->items.begin() + index);
	d->items.push_back(std::move(owned));
	d->notifyChanged();
}

void Board::sendToBack(BoardItem* item) {
	const int index = d->indexOf(item);
	if (index <= 0) {
		return;
	}
	d->recordUndo();
	auto owned = std::move(d->items[static_cast<std::size_t>(index)]);
	d->items.erase(d->items.begin() + index);
	d->items.insert(d->items.begin(), std::move(owned));
	d->notifyChanged();
}

void Board::bringForward(BoardItem* item) {
	const int index = d->indexOf(item);
	if (index < 0 || index >= static_cast<int>(d->items.size()) - 1) {
		return;
	}
	d->recordUndo();
	std::swap(d->items[static_cast<std::size_t>(index)],
		d->items[static_cast<std::size_t>(index) + 1]);
	d->notifyChanged();
}

void Board::sendBackward(BoardItem* item) {
	const int index = d->indexOf(item);
	if (index <= 0) {
		return;
	}
	d->recordUndo();
	std::swap(d->items[static_cast<std::size_t>(index)],
		d->items[static_cast<std::size_t>(index) - 1]);
	d->notifyChanged();
}

void Board::setLocked(BoardItem* item, bool locked) {
	if (!item || d->indexOf(item) < 0 || item->locked() == locked) {
		return;
	}
	const bool wasSelected = item->selected();
	d->recordUndo();
	item->setLocked(locked);
	d->notifyChanged();
	if (wasSelected) {
		d->notifySelectionChanged();
	}
}

void Board::toggleLocked(BoardItem* item) {
	if (!item) {
		return;
	}
	setLocked(item, !item->locked());
}

QString Board::connectCards(BoardCard* from, BoardCardHandle fromHandle,
	BoardCard* to, BoardCardHandle toHandle,
	std::optional<BoardConnectionRouting> routing) {
	if (!from || !to || from == to) {
		return {};
	}
	if (d->indexOf(from) < 0 || d->indexOf(to) < 0) {
		return {};
	}
	if (!boardIsConnectionHandle(fromHandle) || !boardIsConnectionHandle(toHandle)) {
		return {};
	}
	if (!from->connectionsAllowed() || !to->connectionsAllowed()) {
		return {};
	}

	for (const auto& connection : d->connections) {
		const bool sameDirection = connection.fromCardId == from->id()
			&& connection.toCardId == to->id()
			&& connection.fromHandle == fromHandle
			&& connection.toHandle == toHandle;
		const bool reverseDirection = connection.fromCardId == to->id()
			&& connection.toCardId == from->id()
			&& connection.fromHandle == toHandle
			&& connection.toHandle == fromHandle;
		if (sameDirection || reverseDirection) {
			return connection.id;
		}
	}

	d->recordUndo();
	BoardConnection connection;
	connection.id = d->nextConnectionId();
	connection.fromCardId = from->id();
	connection.toCardId = to->id();
	connection.fromHandle = fromHandle;
	connection.toHandle = toHandle;
	connection.routing = routing.value_or(d->defaultConnectionRouting);
	d->connections.append(connection);
	d->notifyChanged();
	return connection.id;
}

bool Board::removeConnection(const QString& connectionId) {
	for (int index = 0; index < d->connections.size(); index++) {
		if (d->connections[index].id != connectionId) {
			continue;
		}
		d->recordUndo();
		d->connections.removeAt(index);
		if (d->selectedConnectionId == connectionId) {
			d->selectedConnectionId.clear();
		}
		d->notifyChanged();
		d->notifySelectionChanged();
		return true;
	}
	return false;
}

const BoardConnection* Board::connectionAt(const QPointF& point,
	qreal tolerance) const {
	for (auto iterator = d->connections.crbegin();
		iterator != d->connections.crend(); iterator++) {
		const BoardCard* from = d->cardById(iterator->fromCardId);
		const BoardCard* to = d->cardById(iterator->toCardId);
		if (!from || !to) {
			continue;
		}
		if (boardConnectionHitTest(*iterator, from->rect(), to->rect(), point,
			tolerance)) {
			return &(*iterator);
		}
	}
	return nullptr;
}

void Board::setConnectionRouting(const QString& connectionId,
	BoardConnectionRouting routing) {
	for (auto& connection : d->connections) {
		if (connection.id != connectionId || connection.routing == routing) {
			continue;
		}
		d->recordUndo();
		connection.routing = routing;
		d->notifyChanged();
		return;
	}
}

BoardConnectionRouting Board::defaultConnectionRouting() const {
	return d->defaultConnectionRouting;
}

void Board::setDefaultConnectionRouting(BoardConnectionRouting routing) {
	d->defaultConnectionRouting = routing;
}

const QList<BoardConnection>& Board::connections() const {
	return d->connections;
}

QPointF Board::connectionStart(const BoardConnection& connection) const {
	const BoardCard* from = d->cardById(connection.fromCardId);
	return from ? from->connectionPoint(connection.fromHandle) : QPointF();
}

QPointF Board::connectionEnd(const BoardConnection& connection) const {
	const BoardCard* to = d->cardById(connection.toCardId);
	return to ? to->connectionPoint(connection.toHandle) : QPointF();
}

QColor Board::defaultCardBackground() const {
	return d->defaultCardBackground;
}

void Board::setDefaultCardBackground(const QColor& color) {
	if (!color.isValid()) {
		return;
	}
	d->defaultCardBackground = color;
}

quint64 Board::revision() const {
	return d->revision;
}

QJsonObject Board::toJson() const {
	QJsonObject root;
	root.insert(QStringLiteral("version"), kBoardFormatVersion);
	root.insert(QStringLiteral("revision"),
		static_cast<qint64>(d->revision));

	QJsonObject options;
	options.insert(QStringLiteral("showGrid"), d->options.showGrid);
	options.insert(QStringLiteral("undoEnabled"), d->options.undoEnabled);
	options.insert(QStringLiteral("gridSize"), d->options.gridSize);
	options.insert(QStringLiteral("undoLimit"), d->options.undoLimit);
	root.insert(QStringLiteral("options"), options);
	root.insert(QStringLiteral("defaultConnectionRouting"),
		BoardJson::connectionRoutingName(d->defaultConnectionRouting));

	QJsonArray items;
	for (const auto& item : d->items) {
		items.append(item->toJson());
	}
	root.insert(QStringLiteral("items"), items);

	QJsonArray connections;
	for (const auto& connection : d->connections) {
		QJsonObject object;
		object.insert(QStringLiteral("id"), connection.id);
		object.insert(QStringLiteral("from"), connection.fromCardId);
		object.insert(QStringLiteral("to"), connection.toCardId);
		object.insert(QStringLiteral("fromHandle"),
			BoardJson::handleName(connection.fromHandle));
		object.insert(QStringLiteral("toHandle"),
			BoardJson::handleName(connection.toHandle));
		object.insert(QStringLiteral("routing"),
			BoardJson::connectionRoutingName(connection.routing));
		connections.append(object);
	}
	root.insert(QStringLiteral("connections"), connections);
	return root;
}

bool Board::fromJson(const QJsonObject& json, QString* error) {
	if (error) {
		error->clear();
	}
	if (json.isEmpty()) {
		assignError(error, QStringLiteral("Пустое состояние доски"));
		return false;
	}

	const int version = json.value(QStringLiteral("version")).toInt(kBoardFormatVersion);
	if (version <= 0 || version > kBoardFormatVersion) {
		assignError(error, QStringLiteral("Неподдерживаемая версия доски: %1")
			.arg(version));
		return false;
	}
	const quint64 parsedRevision = static_cast<quint64>(
		json.value(QStringLiteral("revision")).toInteger());

	const QJsonValue itemsValue = json.value(QStringLiteral("items"));
	if (!itemsValue.isArray()) {
		assignError(error, QStringLiteral("В состоянии доски нет списка элементов"));
		return false;
	}

	std::vector<std::unique_ptr<BoardItem>> parsedItems;
	QSet<QString> itemIds;
	parsedItems.reserve(static_cast<std::size_t>(itemsValue.toArray().size()));

	for (const QJsonValue& value : itemsValue.toArray()) {
		if (!value.isObject()) {
			assignError(error, QStringLiteral("Элемент доски должен быть объектом"));
			return false;
		}
		const QJsonObject object = value.toObject();
		const auto kind = BoardItem::kindFromName(
			object.value(QStringLiteral("kind")).toString());
		if (!kind.has_value()) {
			assignError(error, QStringLiteral("Неизвестный тип элемента доски"));
			return false;
		}

		std::unique_ptr<BoardItem> item;
		switch (*kind) {
		case BoardItem::Kind::TextCard:
			item = std::make_unique<BoardTextCard>();
			break;
		case BoardItem::Kind::HeaderCard:
			item = std::make_unique<BoardHeaderCard>();
			break;
		case BoardItem::Kind::Line:
			item = std::make_unique<BoardLine>();
			break;
		}

		if (!item->fromJson(object, error)) {
			return false;
		}
		if (itemIds.contains(item->id())) {
			assignError(error, QStringLiteral("Повторяющийся id элемента доски: %1")
				.arg(item->id()));
			return false;
		}
		itemIds.insert(item->id());
		parsedItems.push_back(std::move(item));
	}

	QList<BoardConnection> parsedConnections;
	QSet<QString> connectionIds;
	const QJsonValue connectionsValue = json.value(QStringLiteral("connections"));
	if (!connectionsValue.isUndefined() && !connectionsValue.isArray()) {
		assignError(error, QStringLiteral("Связи доски должны быть списком"));
		return false;
	}
	for (const QJsonValue& value : connectionsValue.toArray()) {
		if (!value.isObject()) {
			assignError(error, QStringLiteral("Связь доски должна быть объектом"));
			return false;
		}
		const QJsonObject object = value.toObject();
		BoardConnection connection;
		connection.id = object.value(QStringLiteral("id")).toString();
		connection.fromCardId = object.value(QStringLiteral("from")).toString();
		connection.toCardId = object.value(QStringLiteral("to")).toString();
		const auto fromHandle = BoardJson::handleFromName(
			object.value(QStringLiteral("fromHandle")).toString());
		const auto toHandle = BoardJson::handleFromName(
			object.value(QStringLiteral("toHandle")).toString());
		if (connection.id.isEmpty() || connection.fromCardId.isEmpty()
			|| connection.toCardId.isEmpty() || !fromHandle.has_value()
			|| !toHandle.has_value()) {
			assignError(error, QStringLiteral("Некорректная связь доски"));
			return false;
		}
		if (!boardIsConnectionHandle(*fromHandle)
			|| !boardIsConnectionHandle(*toHandle)) {
			assignError(error, QStringLiteral("Связь должна соединять точки соединения"));
			return false;
		}
		if (!itemIds.contains(connection.fromCardId)
			|| !itemIds.contains(connection.toCardId)) {
			assignError(error, QStringLiteral("Связь ссылается на отсутствующую карточку"));
			return false;
		}
		if (connectionIds.contains(connection.id)) {
			assignError(error, QStringLiteral("Повторяющийся id связи: %1")
				.arg(connection.id));
			return false;
		}
		connection.fromHandle = *fromHandle;
		connection.toHandle = *toHandle;
		const QString routingName = object.value(QStringLiteral("routing")).toString();
		if (!routingName.isEmpty()) {
			const auto routing = BoardJson::connectionRoutingFromName(routingName);
			if (!routing.has_value()) {
				assignError(error, QStringLiteral("Неизвестный тип линии связи"));
				return false;
			}
			connection.routing = *routing;
		}
		connectionIds.insert(connection.id);
		parsedConnections.append(connection);
	}

	BoardOptions parsedOptions = d->options;
	BoardConnectionRouting parsedDefaultRouting = d->defaultConnectionRouting;
	const QJsonValue routingValue = json.value(
		QStringLiteral("defaultConnectionRouting"));
	if (routingValue.isString()) {
		const auto routing = BoardJson::connectionRoutingFromName(
			routingValue.toString());
		if (!routing.has_value()) {
			assignError(error, QStringLiteral("Неизвестный тип линии по умолчанию"));
			return false;
		}
		parsedDefaultRouting = *routing;
	}
	const QJsonValue optionsValue = json.value(QStringLiteral("options"));
	if (optionsValue.isObject()) {
		const QJsonObject options = optionsValue.toObject();
		BoardJson::readBool(options, QStringLiteral("showGrid"),
			parsedOptions.showGrid, parsedOptions.showGrid);
		BoardJson::readBool(options, QStringLiteral("undoEnabled"),
			parsedOptions.undoEnabled, parsedOptions.undoEnabled);
		double gridSize = parsedOptions.gridSize;
		BoardJson::readDouble(options, QStringLiteral("gridSize"), gridSize,
			parsedOptions.gridSize);
		parsedOptions.gridSize = qMax(4.0, gridSize);
		double undoLimit = parsedOptions.undoLimit;
		BoardJson::readDouble(options, QStringLiteral("undoLimit"), undoLimit,
			parsedOptions.undoLimit);
		parsedOptions.undoLimit = qMax(1, static_cast<int>(undoLimit));
	}

	const bool wasRestoring = d->restoring;
	QSet<QString> selectedIds;
	for (const auto& item : d->items) {
		if (item->selected()) {
			selectedIds.insert(item->id());
		}
	}
	const QString selectedConnection = d->selectedConnectionId;
	d->restoring = true;
	d->items = std::move(parsedItems);
	d->connections = parsedConnections;
	d->options = parsedOptions;
	d->defaultConnectionRouting = parsedDefaultRouting;
	for (const auto& item : d->items) {
		if (selectedIds.contains(item->id())) {
			item->setSelected(true);
		}
	}
	d->selectedConnectionId = selectedConnection;
	if (!d->selectedConnectionId.isEmpty()
		&& std::none_of(d->connections.begin(), d->connections.end(),
			[&selectedConnection](const BoardConnection& connection) {
				return connection.id == selectedConnection;
			})) {
		d->selectedConnectionId.clear();
	}
	d->nextItemNumber = 0;
	for (const auto& item : d->items) {
		d->nextItemNumber = qMax(d->nextItemNumber,
			counterAfterId(item->id(), QStringLiteral("item-")));
	}
	d->nextConnectionNumber = 0;
	for (const auto& connection : d->connections) {
		d->nextConnectionNumber = qMax(d->nextConnectionNumber,
			counterAfterId(connection.id, QStringLiteral("connection-")));
	}
	d->revision = qMax(d->revision + 1, parsedRevision);
	d->undoStack.clear();
	d->redoStack.clear();
	d->restoring = wasRestoring;

	emit changed();
	emit selectionChanged();
	emit optionsChanged();
	return true;
}

void Board::copySelection() {
	const QList<BoardItem*> selected = selectedItems();
	if (selected.isEmpty()) {
		// Пустое выделение не должно стирать прежний буфер обмена.
		return;
	}

	d->clipboardItems.clear();
	d->clipboardConnections.clear();
	d->pasteCount = 0;

	QSet<QString> selectedIds;
	for (auto* item : selected) {
		selectedIds.insert(item->id());
		d->clipboardItems.push_back(item->clone());
	}

	for (const auto& connection : d->connections) {
		if (selectedIds.contains(connection.fromCardId)
			&& selectedIds.contains(connection.toCardId)) {
			d->clipboardConnections.append(connection);
		}
	}
}

void Board::cutSelection() {
	if (selectedCount() == 0) {
		return;
	}
	copySelection();
	beginBatch();
	removeSelected();
	endBatch();
}

bool Board::paste() {
	if (d->clipboardItems.empty()) {
		return false;
	}

	beginBatch();
	clearSelection();

	const QPointF offset(kPasteOffset * (d->pasteCount + 1),
		kPasteOffset * (d->pasteCount + 1));
	QHash<QString, QString> idMap;
	QList<BoardItem*> pasted;

	for (const auto& source : d->clipboardItems) {
		auto item = source->clone();
		const QString oldId = item->id();
		const QString newId = d->nextItemId();
		idMap.insert(oldId, newId);
		item->setId(newId);
		item->setSelected(false);
		d->assignCallbacks(item.get());
		item->moveBy(offset);
		pasted.append(item.get());
		d->items.push_back(std::move(item));
	}

	for (const auto& source : d->clipboardConnections) {
		if (!idMap.contains(source.fromCardId) || !idMap.contains(source.toCardId)) {
			continue;
		}
		BoardConnection connection;
		connection.id = d->nextConnectionId();
		connection.fromCardId = idMap.value(source.fromCardId);
		connection.toCardId = idMap.value(source.toCardId);
		connection.fromHandle = source.fromHandle;
		connection.toHandle = source.toHandle;
		d->connections.append(connection);
	}

	d->pasteCount++;
	selectOnly(pasted);
	d->notifyChanged();
	endBatch();
	return true;
}

bool Board::canPaste() const {
	return !d->clipboardItems.empty();
}

bool Board::canUndo() const {
	return d->options.undoEnabled && d->batchDepth == 0 && !d->undoStack.empty();
}

bool Board::canRedo() const {
	return d->options.undoEnabled && d->batchDepth == 0 && !d->redoStack.empty();
}

void Board::undo() {
	if (!canUndo()) {
		return;
	}
	BoardSnapshot current = d->capture();
	BoardSnapshot target = std::move(d->undoStack.back());
	d->undoStack.pop_back();
	d->redoStack.push_back(std::move(current));

	d->restoring = true;
	d->restore(target);
	d->restoring = false;

	emit changed();
	emit selectionChanged();
}

void Board::redo() {
	if (!canRedo()) {
		return;
	}
	BoardSnapshot current = d->capture();
	BoardSnapshot target = std::move(d->redoStack.back());
	d->redoStack.pop_back();
	d->undoStack.push_back(std::move(current));

	d->restoring = true;
	d->restore(target);
	d->restoring = false;

	emit changed();
	emit selectionChanged();
}

void Board::clearUndoStack() {
	d->undoStack.clear();
	d->redoStack.clear();
}

void Board::beginBatch() {
	if (d->batchDepth == 0) {
		d->batchRevision = d->revision;
		d->batchSnapshot = d->capture();
		d->batchCaptured = true;
	}
	d->batchDepth++;
}

void Board::endBatch() {
	if (d->batchDepth <= 0) {
		return;
	}
	d->batchDepth--;
	if (d->batchDepth > 0) {
		return;
	}

	const bool changedDuringBatch = d->revision != d->batchRevision;
	if (d->batchCaptured && changedDuringBatch && d->options.undoEnabled) {
		d->pushUndo(std::move(d->batchSnapshot));
	}
	d->batchCaptured = false;
	d->batchSnapshot = BoardSnapshot{};
}

void Board::abortBatch() {
	if (d->batchDepth <= 0) {
		return;
	}

	BoardSnapshot snapshot = d->batchCaptured
		? std::move(d->batchSnapshot)
		: BoardSnapshot{};
	const bool canRestore = d->batchCaptured;
	d->batchDepth = 0;
	d->batchCaptured = false;
	d->batchSnapshot = BoardSnapshot{};

	if (canRestore) {
		d->restoring = true;
		d->restore(snapshot);
		d->restoring = false;
		emit changed();
		emit selectionChanged();
	}
}

const BoardOptions& Board::options() const {
	return d->options;
}

void Board::setOptions(const BoardOptions& options) {
	BoardOptions normalized = options;
	normalized.gridSize = qMax(4.0, normalized.gridSize);
	normalized.undoLimit = qMax(1, normalized.undoLimit);
	if (d->options == normalized) {
		return;
	}

	const bool undoWasEnabled = d->options.undoEnabled;
	d->options = normalized;
	if (!d->options.undoEnabled || !undoWasEnabled) {
		// Выключение истории очищает накопленное; включение начинает заново.
		d->undoStack.clear();
		d->redoStack.clear();
	}

	emit optionsChanged();
	emit changed();
}

bool Board::gridVisible() const {
	return d->options.showGrid;
}

void Board::setGridVisible(bool visible) {
	BoardOptions options = d->options;
	options.showGrid = visible;
	setOptions(options);
}

bool Board::undoEnabled() const {
	return d->options.undoEnabled;
}

void Board::setUndoEnabled(bool enabled) {
	BoardOptions options = d->options;
	options.undoEnabled = enabled;
	setOptions(options);
}

qreal Board::gridSize() const {
	return d->options.gridSize;
}

void Board::setGridSize(qreal size) {
	BoardOptions options = d->options;
	options.gridSize = size;
	setOptions(options);
}
