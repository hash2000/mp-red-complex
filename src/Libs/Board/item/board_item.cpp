#include "Libs/Board/item/board_item.h"

BoardItem::BoardItem(Kind kind)
	: _kind(kind) {
}

BoardItem::BoardItem(const BoardItem& other)
	: _kind(other._kind)
	, _id(other._id)
	, _selected(other._selected)
	, _locked(other._locked)
	, _remoteLocked(other._remoteLocked) {
	// Колбэки принадлежат модели-владельцу: копия их не наследует.
}

BoardItem::Kind BoardItem::kind() const {
	return _kind;
}

QString BoardItem::kindName(Kind kind) {
	switch (kind) {
	case Kind::TextCard:
		return QStringLiteral("text");
	case Kind::HeaderCard:
		return QStringLiteral("header");
	case Kind::Line:
		return QStringLiteral("line");
	}
	return {};
}

std::optional<BoardItem::Kind> BoardItem::kindFromName(const QString& name) {
	if (name == QLatin1String("text")) {
		return Kind::TextCard;
	}
	if (name == QLatin1String("header")) {
		return Kind::HeaderCard;
	}
	// Старые доски с rich-карточкой читаются как карточка-заголовок: тип
	// убран, но HTML остаётся контентом.
	if (name == QLatin1String("rich-text")) {
		return Kind::HeaderCard;
	}
	if (name == QLatin1String("line")) {
		return Kind::Line;
	}
	return std::nullopt;
}

QString BoardItem::id() const {
	return _id;
}

void BoardItem::setId(const QString& id) {
	_id = id;
}

bool BoardItem::selected() const {
	return _selected;
}

void BoardItem::setSelected(bool selected) {
	_selected = selected;
}

bool BoardItem::locked() const {
	return _locked || _remoteLocked;
}

bool BoardItem::locallyLocked() const {
	return _locked;
}

void BoardItem::setLocked(bool locked) {
	_locked = locked;
	if (!locked) {
		// Явное снятие лока освобождает и чужой сетевой захват. Иначе
		// «Разблокировать» молча ничего не делает: у элемента с залипшим
		// remote-флагом locked() остаётся true, и он не выделяется.
		// Коллаборационный слой перепроверит аренду и вернёт флаг, если
		// захват действительно ещё жив.
		_remoteLocked = false;
	}
	if (locked) {
		_selected = false;
	}
}

bool BoardItem::remoteLocked() const {
	return _remoteLocked;
}

void BoardItem::setRemoteLocked(bool locked) {
	_remoteLocked = locked;
	if (locked) {
		_selected = false;
	}
}

QRectF BoardItem::visualBounds() const {
	return rect();
}

void BoardItem::setChangeCallbacks(std::function<void()> aboutToChange,
	std::function<void()> changed) {
	_aboutToChange = std::move(aboutToChange);
	_changed = std::move(changed);
}

void BoardItem::beginChange() {
	if (_aboutToChange) {
		_aboutToChange();
	}
}

void BoardItem::endChange() {
	if (_changed) {
		_changed();
	}
}

QJsonObject BoardItem::baseJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("id"), _id);
	object.insert(QStringLiteral("kind"), kindName(_kind));
	object.insert(QStringLiteral("locked"), _locked);
	return object;
}

bool BoardItem::readBaseJson(const QJsonObject& object, QString* error) {
	const QString id = object.value(QStringLiteral("id")).toString();
	if (id.isEmpty()) {
		if (error) {
			*error = QStringLiteral("У элемента доски нет id");
		}
		return false;
	}
	_id = id;
	_locked = object.value(QStringLiteral("locked")).toBool(false);
	if (_locked) {
		_selected = false;
	}
	return true;
}
