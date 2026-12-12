#include "Libs/Board/item/board_card.h"
#include "Libs/Board/board_json.h"
#include "Libs/Board/board_theme.h"

#include <QFontMetricsF>
#include <QJsonObject>
#include <QPainter>

namespace {

constexpr qreal kContentPadding = 8.0;
constexpr qreal kCaptionPadding = 6.0;
constexpr qreal kCaptionGap = 4.0;
constexpr qreal kCornerRadius = 6.0;

} // namespace

BoardCard::BoardCard(Kind kind, const QRectF& rect)
	: BoardItem(kind)
	, _rect(rect.normalized()) {
}

BoardCard::BoardCard(const BoardCard& other)
	: BoardItem(other)
	, _rect(other._rect)
	, _background(other._background)
	, _scaleMode(other._scaleMode)
	, _caption(other._caption)
	, _captionPlacement(other._captionPlacement)
	, _captionFontSize(other._captionFontSize) {
}

QRectF BoardCard::rect() const {
	return _rect;
}

void BoardCard::setRect(const QRectF& rect) {
	const QRectF normalized = rect.normalized();
	if (_rect == normalized) {
		return;
	}
	beginChange();
	_rect = normalized;
	onRectChanged();
	endChange();
}

void BoardCard::moveBy(const QPointF& delta) {
	if (delta.isNull()) {
		return;
	}
	setRect(_rect.translated(delta));
}

QRectF BoardCard::visualBounds() const {
	QRectF bounds = _rect;
	const QRectF caption = captionRect();
	if (!caption.isEmpty()) {
		bounds = bounds.united(caption);
	}
	return bounds;
}

bool BoardCard::hitTest(const QPointF& point, qreal tolerance) const {
	if (_rect.adjusted(-tolerance, -tolerance, tolerance, tolerance).contains(point)) {
		return true;
	}
	const QRectF caption = captionRect();
	return !caption.isEmpty()
		&& caption.adjusted(-tolerance, -tolerance, tolerance, tolerance).contains(point);
}

QColor BoardCard::background() const {
	return _background;
}

void BoardCard::setBackground(const QColor& color) {
	if (_background == color) {
		return;
	}
	beginChange();
	_background = color;
	endChange();
}

BoardScaleMode BoardCard::scaleMode() const {
	return _scaleMode.value_or(defaultScaleMode());
}

void BoardCard::setScaleMode(BoardScaleMode mode) {
	if (_scaleMode.has_value() && *_scaleMode == mode) {
		return;
	}
	// Даже совпадающее с умолчанием значение храним как переопределение:
	// будущая смена умолчания типа не должна менять настроенную карточку.
	beginChange();
	_scaleMode = mode;
	endChange();
}

void BoardCard::resetScaleMode() {
	if (!_scaleMode.has_value()) {
		return;
	}
	beginChange();
	_scaleMode.reset();
	endChange();
}

std::optional<BoardScaleMode> BoardCard::scaleModeOverride() const {
	return _scaleMode;
}

bool BoardCard::connectionsAllowed() const {
	return _connectionsAllowed;
}

void BoardCard::setConnectionsAllowed(bool allowed) {
	if (_connectionsAllowed == allowed) {
		return;
	}
	beginChange();
	_connectionsAllowed = allowed;
	endChange();
}

bool BoardCard::verticalResizeAllowed() const {
	return true;
}

QString BoardCard::caption() const {
	return _caption;
}

void BoardCard::setCaption(const QString& caption) {
	if (_caption == caption) {
		return;
	}
	beginChange();
	_caption = caption;
	onContentLayoutChanged();
	endChange();
}

BoardCaptionPlacement BoardCard::captionPlacement() const {
	return _captionPlacement;
}

void BoardCard::setCaptionPlacement(BoardCaptionPlacement placement) {
	if (_captionPlacement == placement) {
		return;
	}
	beginChange();
	_captionPlacement = placement;
	onContentLayoutChanged();
	endChange();
}

qreal BoardCard::captionFontSize() const {
	return _captionFontSize;
}

void BoardCard::setCaptionFontSize(qreal pointSize) {
	const qreal clamped = qMax(1.0, pointSize);
	if (qFuzzyCompare(_captionFontSize, clamped)) {
		return;
	}
	beginChange();
	_captionFontSize = clamped;
	onContentLayoutChanged();
	endChange();
}

QFont BoardCard::captionFont() const {
	QFont font;
	font.setPointSizeF(_captionFontSize);
	return font;
}

QRectF BoardCard::captionRect() const {
	if (_caption.isEmpty()) {
		return {};
	}
	const QFontMetricsF metrics(captionFont());
	const qreal lineHeight = metrics.height();
	const qreal bodyWidth = qMax(0.0, _rect.width());
	switch (_captionPlacement) {
	case BoardCaptionPlacement::Inside: {
		const qreal width = qMax(0.0, bodyWidth - 2.0 * kCaptionPadding);
		return QRectF(_rect.left() + kCaptionPadding, _rect.top() + kCaptionPadding,
			width, lineHeight);
	}
	case BoardCaptionPlacement::Above:
		return QRectF(_rect.left(), _rect.top() - kCaptionGap - lineHeight,
			bodyWidth, lineHeight);
	case BoardCaptionPlacement::Below:
		return QRectF(_rect.left(), _rect.bottom() + kCaptionGap,
			bodyWidth, lineHeight);
	}
	return {};
}

QPointF BoardCard::connectionPoint(BoardCardHandle handle) const {
	return boardCardConnectionPoint(_rect, handle);
}

QJsonObject BoardCard::toJson() const {
	QJsonObject object = baseJson();

	QJsonObject rect;
	rect.insert(QStringLiteral("x"), _rect.x());
	rect.insert(QStringLiteral("y"), _rect.y());
	rect.insert(QStringLiteral("width"), _rect.width());
	rect.insert(QStringLiteral("height"), _rect.height());
	object.insert(QStringLiteral("rect"), rect);

	if (_background.isValid()) {
		object.insert(QStringLiteral("background"),
			BoardJson::colorToString(_background));
	}
	if (_scaleMode.has_value()) {
		object.insert(QStringLiteral("scaleMode"),
			BoardJson::scaleModeName(*_scaleMode));
	}
	if (!_connectionsAllowed) {
		object.insert(QStringLiteral("connectionsAllowed"), false);
	}
	if (!_caption.isEmpty()) {
		object.insert(QStringLiteral("caption"), _caption);
		object.insert(QStringLiteral("captionPlacement"),
			BoardJson::captionPlacementName(_captionPlacement));
	}
	object.insert(QStringLiteral("captionFontSize"), _captionFontSize);
	return object;
}

bool BoardCard::fromJson(const QJsonObject& object, QString* error) {
	if (!readBaseJson(object, error)) {
		return false;
	}

	const QJsonObject rect = object.value(QStringLiteral("rect")).toObject();
	if (rect.isEmpty()) {
		if (error) {
			*error = QStringLiteral("У карточки нет прямоугольника");
		}
		return false;
	}
	const double x = rect.value(QStringLiteral("x")).toDouble();
	const double y = rect.value(QStringLiteral("y")).toDouble();
	const double width = rect.value(QStringLiteral("width")).toDouble();
	const double height = rect.value(QStringLiteral("height")).toDouble();
	setRect(QRectF(x, y, width, height));

	const QString background = object.value(QStringLiteral("background")).toString();
	if (!background.isEmpty()) {
		setBackground(BoardJson::colorFromString(background, _background));
	}

	const QJsonValue scaleMode = object.value(QStringLiteral("scaleMode"));
	if (scaleMode.isString()) {
		const auto mode = BoardJson::scaleModeFromName(scaleMode.toString());
		if (!mode.has_value()) {
			if (error) {
				*error = QStringLiteral("Неизвестное правило масштабирования карточки");
			}
			return false;
		}
		setScaleMode(*mode);
	}
	else {
		resetScaleMode();
	}

	setCaption(object.value(QStringLiteral("caption")).toString());
	bool connectionsAllowed = _connectionsAllowed;
	BoardJson::readBool(object, QStringLiteral("connectionsAllowed"),
		connectionsAllowed, true);
	setConnectionsAllowed(connectionsAllowed);
	const QString placement = object.value(
		QStringLiteral("captionPlacement")).toString();
	if (!placement.isEmpty()) {
		const auto parsed = BoardJson::captionPlacementFromName(placement);
		if (!parsed.has_value()) {
			if (error) {
				*error = QStringLiteral("Неизвестное положение подписи");
			}
			return false;
		}
		setCaptionPlacement(*parsed);
	}

	double captionFontSize = _captionFontSize;
	BoardJson::readDouble(object, QStringLiteral("captionFontSize"),
		captionFontSize, _captionFontSize);
	setCaptionFontSize(captionFontSize);
	return true;
}

qreal BoardCard::contentPadding() const {
	return kContentPadding;
}

QRectF BoardCard::contentRect() const {
	QRectF area = _rect.adjusted(kContentPadding, kContentPadding,
		-kContentPadding, -kContentPadding);
	if (!_caption.isEmpty() && _captionPlacement == BoardCaptionPlacement::Inside) {
		const qreal shift = QFontMetricsF(captionFont()).height() + kCaptionGap;
		area.setTop(area.top() + shift);
	}
	return area;
}

void BoardCard::onRectChanged() {
	onContentLayoutChanged();
}

void BoardCard::onContentLayoutChanged() {
}

void BoardCard::paint(QPainter& painter, const BoardTheme& theme) const {
	paintBackground(painter, theme);
	paintContent(painter, theme);
	paintCaption(painter, theme);
}

void BoardCard::paintBackground(QPainter& painter, const BoardTheme& theme) const {
	painter.save();
	if (_background.alpha() > 0) {
		painter.setPen(Qt::NoPen);
		painter.setBrush(theme.shadow);
		painter.drawRoundedRect(_rect.translated(0.0, 2.0),
			kCornerRadius, kCornerRadius);
		painter.setBrush(_background);
		painter.drawRoundedRect(_rect, kCornerRadius, kCornerRadius);
	}

	QPen border(theme.itemBorder);
	border.setWidthF(1.0);
	if (_background.alpha() == 0) {
		border.setStyle(Qt::DashLine);
	}
	painter.setBrush(Qt::NoBrush);
	painter.setPen(border);
	painter.drawRoundedRect(_rect.adjusted(0.5, 0.5, -0.5, -0.5),
		kCornerRadius, kCornerRadius);
	painter.restore();
}

void BoardCard::paintCaption(QPainter& painter, const BoardTheme& theme) const {
	if (_caption.isEmpty()) {
		return;
	}
	const QRectF area = captionRect();
	if (area.width() <= 0.0 || area.height() <= 0.0) {
		return;
	}

	const QFont font = captionFont();
	const QFontMetricsF metrics(font);
	const QString text = metrics.elidedText(_caption, Qt::ElideRight, area.width());
	if (text.isEmpty()) {
		return;
	}

	const bool inside = _captionPlacement == BoardCaptionPlacement::Inside;
	QColor color = inside
		? boardContrastText(_background, theme.text, theme.background)
		: theme.text;
	color.setAlpha(195);

	painter.save();
	painter.setFont(font);
	const int flags = static_cast<int>(inside
		? (Qt::AlignLeft | Qt::AlignVCenter)
		: (Qt::AlignHCenter | Qt::AlignVCenter));

	painter.setPen(QColor(0, 0, 0, 120));
	painter.drawText(area.translated(1.0, 1.0), flags, text);
	painter.setPen(color);
	painter.drawText(area, flags, text);
	painter.restore();
}
