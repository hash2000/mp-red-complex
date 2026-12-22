#include "Libs/Board/item/board_text_card.h"
#include "Libs/Board/board_json.h"
#include "Libs/Board/board_theme.h"

#include <QAbstractTextDocumentLayout>
#include <QJsonObject>
#include <QPainter>
#include <QTextDocument>

namespace {

constexpr qreal kDefaultFontSize = 12.0;
constexpr qreal kMinAutoFontSize = 4.0;

} // namespace

BoardTextCard::BoardTextCard()
	: BoardTextCard(QRectF(0.0, 0.0, 240.0, 120.0)) {
}

BoardTextCard::BoardTextCard(const QRectF& rect)
	: BoardCard(Kind::TextCard, rect) {
}

BoardTextCard::BoardTextCard(const QRectF& rect, const QString& text)
	: BoardCard(Kind::TextCard, rect)
	, _text(text) {
}

BoardScaleMode BoardTextCard::defaultScaleMode() const {
	return BoardScaleMode::PreserveAspect;
}

QString BoardTextCard::text() const {
	return _text;
}

void BoardTextCard::setText(const QString& text) {
	if (_text == text) {
		return;
	}
	beginChange();
	_text = text;
	invalidateTextLayout();
	endChange();
}

QColor BoardTextCard::textColor() const {
	return _textColor;
}

void BoardTextCard::setTextColor(const QColor& color) {
	if (_textColor == color) {
		return;
	}
	beginChange();
	_textColor = color;
	endChange();
}

QColor BoardTextCard::resolvedTextColor(const BoardTheme& theme) const {
	if (_textColor.isValid()) {
		return _textColor;
	}
	return boardContrastText(background(), theme.text, theme.background);
}

qreal BoardTextCard::fontSize() const {
	return _fontSize;
}

void BoardTextCard::setFontSize(qreal pointSize) {
	const qreal clamped = qMax(1.0, pointSize);
	if (!_autoFontSize && qFuzzyCompare(_fontSize, clamped)) {
		return;
	}
	beginChange();
	_fontSize = clamped;
	_autoFontSize = false;
	invalidateTextLayout();
	endChange();
}

bool BoardTextCard::autoFontSize() const {
	return _autoFontSize;
}

void BoardTextCard::setAutoFontSize(bool enabled) {
	if (_autoFontSize == enabled) {
		return;
	}
	beginChange();
	_autoFontSize = enabled;
	if (enabled) {
		_fontSize = kDefaultFontSize;
	}
	invalidateTextLayout();
	endChange();
}

qreal BoardTextCard::effectiveFontSize() const {
	if (_effectiveFontSize < 0.0) {
		_effectiveFontSize = computeEffectiveFontSize();
	}
	return _effectiveFontSize;
}

QFont BoardTextCard::font() const {
	return fontForSize(effectiveFontSize());
}

bool BoardTextCard::bold() const {
	return _bold;
}

void BoardTextCard::setBold(bool bold) {
	if (_bold == bold) {
		return;
	}
	beginChange();
	_bold = bold;
	invalidateTextLayout();
	endChange();
}

bool BoardTextCard::italic() const {
	return _italic;
}

void BoardTextCard::setItalic(bool italic) {
	if (_italic == italic) {
		return;
	}
	beginChange();
	_italic = italic;
	invalidateTextLayout();
	endChange();
}

bool BoardTextCard::strikeOut() const {
	return _strikeOut;
}

void BoardTextCard::setStrikeOut(bool strikeOut) {
	if (_strikeOut == strikeOut) {
		return;
	}
	beginChange();
	_strikeOut = strikeOut;
	invalidateTextLayout();
	endChange();
}

BoardTextAlign BoardTextCard::horizontalAlign() const {
	return _horizontalAlign;
}

void BoardTextCard::setHorizontalAlign(BoardTextAlign align) {
	if (_horizontalAlign == align) {
		return;
	}
	beginChange();
	_horizontalAlign = align;
	endChange();
}

BoardVerticalAlign BoardTextCard::verticalAlign() const {
	return _verticalAlign;
}

void BoardTextCard::setVerticalAlign(BoardVerticalAlign align) {
	if (_verticalAlign == align) {
		return;
	}
	beginChange();
	_verticalAlign = align;
	endChange();
}

std::unique_ptr<BoardItem> BoardTextCard::clone() const {
	return std::make_unique<BoardTextCard>(*this);
}

QJsonObject BoardTextCard::toJson() const {
	QJsonObject object = BoardCard::toJson();
	object.insert(QStringLiteral("text"), _text);
	object.insert(QStringLiteral("fontSize"), _fontSize);
	object.insert(QStringLiteral("autoFontSize"), _autoFontSize);
	object.insert(QStringLiteral("bold"), _bold);
	object.insert(QStringLiteral("italic"), _italic);
	object.insert(QStringLiteral("strikeOut"), _strikeOut);
	object.insert(QStringLiteral("horizontalAlign"),
		BoardJson::textAlignName(_horizontalAlign));
	object.insert(QStringLiteral("verticalAlign"),
		BoardJson::verticalAlignName(_verticalAlign));
	if (_textColor.isValid()) {
		object.insert(QStringLiteral("textColor"),
			BoardJson::colorToString(_textColor));
	}
	return object;
}

bool BoardTextCard::fromJson(const QJsonObject& object, QString* error) {
	if (!BoardCard::fromJson(object, error)) {
		return false;
	}

	setText(object.value(QStringLiteral("text")).toString());

	const QString textColor = object.value(QStringLiteral("textColor")).toString();
	setTextColor(textColor.isEmpty()
		? QColor()
		: BoardJson::colorFromString(textColor, QColor()));

	double fontSize = _fontSize;
	BoardJson::readDouble(object, QStringLiteral("fontSize"), fontSize, _fontSize);
	bool autoFontSize = _autoFontSize;
	BoardJson::readBool(object, QStringLiteral("autoFontSize"), autoFontSize, true);
	if (autoFontSize) {
		setAutoFontSize(true);
	}
	else {
		setFontSize(fontSize);
	}

	bool bold = _bold;
	BoardJson::readBool(object, QStringLiteral("bold"), bold, false);
	setBold(bold);
	bool italic = _italic;
	BoardJson::readBool(object, QStringLiteral("italic"), italic, false);
	setItalic(italic);
	bool strikeOut = _strikeOut;
	BoardJson::readBool(object, QStringLiteral("strikeOut"), strikeOut, false);
	setStrikeOut(strikeOut);

	const QString horizontal = object.value(
		QStringLiteral("horizontalAlign")).toString();
	if (!horizontal.isEmpty()) {
		const auto align = BoardJson::textAlignFromName(horizontal);
		if (!align.has_value()) {
			if (error) {
				*error = QStringLiteral("Неизвестное выравнивание текста");
			}
			return false;
		}
		setHorizontalAlign(*align);
	}
	const QString vertical = object.value(
		QStringLiteral("verticalAlign")).toString();
	if (!vertical.isEmpty()) {
		const auto align = BoardJson::verticalAlignFromName(vertical);
		if (!align.has_value()) {
			if (error) {
				*error = QStringLiteral("Неизвестное вертикальное выравнивание");
			}
			return false;
		}
		setVerticalAlign(*align);
	}
	return true;
}

void BoardTextCard::invalidateTextLayout() {
	_effectiveFontSize = -1.0;
}

void BoardTextCard::onContentLayoutChanged() {
	invalidateTextLayout();
}

QFont BoardTextCard::fontForSize(qreal pointSize) const {
	QFont font;
	font.setPointSizeF(qMax(1.0, pointSize));
	font.setBold(_bold);
	font.setItalic(_italic);
	font.setStrikeOut(_strikeOut);
	return font;
}

bool BoardTextCard::textFits(qreal pointSize) const {
	if (_text.isEmpty()) {
		return true;
	}
	const QRectF area = contentRect();
	if (area.width() <= 0.0 || area.height() <= 0.0) {
		return false;
	}

	QTextDocument document;
	document.setDocumentMargin(0.0);
	document.setDefaultFont(fontForSize(pointSize));
	QTextOption option;
	option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
	document.setDefaultTextOption(option);
	document.setPlainText(_text);
	document.setTextWidth(area.width());
	return document.size().height() <= area.height() + 0.5;
}

qreal BoardTextCard::computeEffectiveFontSize() const {
	if (!_autoFontSize) {
		return _fontSize;
	}
	if (_text.isEmpty() || textFits(kDefaultFontSize)) {
		return kDefaultFontSize;
	}
	if (!textFits(kMinAutoFontSize)) {
		return kMinAutoFontSize;
	}

	qreal low = kMinAutoFontSize;
	qreal high = kDefaultFontSize;
	for (int step = 0; step < 12; step++) {
		const qreal middle = (low + high) / 2.0;
		if (textFits(middle)) {
			low = middle;
		}
		else {
			high = middle;
		}
	}
	return low;
}

void BoardTextCard::paintContent(QPainter& painter, const BoardTheme& theme) const {
	if (_text.isEmpty()) {
		return;
	}
	const QRectF area = contentRect();
	if (area.width() <= 0.0 || area.height() <= 0.0) {
		return;
	}

	QTextDocument document;
	document.setDocumentMargin(0.0);
	document.setDefaultFont(fontForSize(effectiveFontSize()));
	QTextOption option;
	option.setAlignment(boardTextAlignment(_horizontalAlign));
	option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
	document.setDefaultTextOption(option);
	document.setPlainText(_text);
	document.setTextWidth(area.width());

	const qreal usedHeight = document.size().height();
	qreal top = area.top();
	if (usedHeight <= area.height()) {
		switch (_verticalAlign) {
		case BoardVerticalAlign::Top:
			break;
		case BoardVerticalAlign::Middle:
			top += (area.height() - usedHeight) / 2.0;
			break;
		case BoardVerticalAlign::Bottom:
			top += area.height() - usedHeight;
			break;
		}
	}

	painter.save();
	painter.setClipRect(area);
	painter.translate(area.left(), top);

	QAbstractTextDocumentLayout::PaintContext context;
	context.palette.setColor(QPalette::Text, resolvedTextColor(theme));
	document.documentLayout()->draw(&painter, context);
	painter.restore();
}
