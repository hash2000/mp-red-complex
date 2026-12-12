#include "Libs/Board/item/board_header_card.h"
#include "Libs/Board/board_json.h"
#include "Libs/Board/board_theme.h"

#include <QFontMetricsF>
#include <QJsonArray>
#include <QJsonObject>
#include <QPainter>

namespace {

constexpr qreal kContentButtonSize = 22.0;
constexpr qreal kContentButtonInset = 8.0;
constexpr qreal kTitleFontSize = 13.0;

} // namespace

BoardHeaderCard::BoardHeaderCard()
	: BoardHeaderCard(QRectF(0.0, 0.0, 260.0, 56.0)) {
}

BoardHeaderCard::BoardHeaderCard(const QRectF& rect)
	: BoardCard(Kind::HeaderCard, rect) {
}

BoardHeaderCard::BoardHeaderCard(const QRectF& rect, const QString& title)
	: BoardCard(Kind::HeaderCard, rect)
	, _title(title) {
}

BoardScaleMode BoardHeaderCard::defaultScaleMode() const {
	return BoardScaleMode::PreserveAspect;
}

bool BoardHeaderCard::verticalResizeAllowed() const {
	return false;
}

QString BoardHeaderCard::title() const {
	return _title;
}

void BoardHeaderCard::setTitle(const QString& title) {
	if (_title == title) {
		return;
	}
	beginChange();
	_title = title;
	endChange();
}

bool BoardHeaderCard::titleEditing() const {
	return _titleEditing;
}

void BoardHeaderCard::setTitleEditing(bool editing) {
	if (_titleEditing == editing) {
		return;
	}
	_titleEditing = editing;
}

QString BoardHeaderCard::content() const {
	return _content;
}

QStringList BoardHeaderCard::contentMimeTypes() const {
	return _contentMimeTypes;
}

QString BoardHeaderCard::contentType() const {
	return _contentType;
}

void BoardHeaderCard::setContent(const QString& content,
	const QStringList& mimeTypes, const QString& contentType) {
	QStringList normalized;
	for (const QString& mimeType : mimeTypes) {
		const QString trimmed = mimeType.trimmed();
		if (!trimmed.isEmpty() && !normalized.contains(trimmed)) {
			normalized.append(trimmed);
		}
	}
	QString type = contentType.trimmed();
	if (type.isEmpty() && !mimeTypes.isEmpty()) {
		type = mimeTypes.first().trimmed();
	}
	if (type.isEmpty()) {
		type = QStringLiteral("text/plane");
	}
	if (normalized.isEmpty()) {
		normalized.append(type);
	}
	if (!normalized.contains(type)) {
		normalized.prepend(type);
	}
	if (_content == content && _contentMimeTypes == normalized
		&& _contentType == type) {
		return;
	}
	beginChange();
	_content = content;
	_contentMimeTypes = normalized;
	_contentType = type;
	endChange();
}

void BoardHeaderCard::setContentType(const QString& contentType) {
	QString type = contentType.trimmed();
	if (type.isEmpty()) {
		type = QStringLiteral("text/plane");
	}
	QStringList normalized = _contentMimeTypes;
	if (!normalized.contains(type)) {
		normalized.prepend(type);
	}
	if (_contentType == type && _contentMimeTypes == normalized) {
		return;
	}
	beginChange();
	_contentType = type;
	_contentMimeTypes = normalized;
	endChange();
}

QString BoardHeaderCard::contentDocumentId() const {
	return _contentDocumentId;
}

void BoardHeaderCard::setContentDocumentId(const QString& documentId) {
	if (_contentDocumentId == documentId) {
		return;
	}
	beginChange();
	_contentDocumentId = documentId;
	endChange();
}

QRectF BoardHeaderCard::contentButtonRect() const {
	const QRectF bounds = rect();
	return QRectF(bounds.right() - kContentButtonInset - kContentButtonSize,
		bounds.top() + kContentButtonInset, kContentButtonSize,
		kContentButtonSize);
}

QRectF BoardHeaderCard::titleRect() const {
	const QRectF bounds = rect();
	const QRectF button = contentButtonRect();
	return QRectF(bounds.left() + 12.0, bounds.top(),
		qMax(0.0, button.left() - bounds.left() - 20.0), bounds.height());
}

bool BoardHeaderCard::contentButtonAt(const QPointF& point,
	qreal tolerance) const {
	return contentButtonRect().adjusted(-tolerance, -tolerance, tolerance,
		tolerance).contains(point);
}

std::unique_ptr<BoardItem> BoardHeaderCard::clone() const {
	return std::make_unique<BoardHeaderCard>(*this);
}

void BoardHeaderCard::paintContent(QPainter& painter,
	const BoardTheme& theme) const {
	const QRectF button = contentButtonRect();

	painter.save();
	painter.setRenderHint(QPainter::Antialiasing, true);

	QFont titleFont;
	titleFont.setPointSizeF(kTitleFontSize);
	titleFont.setBold(true);
	painter.setFont(titleFont);
	painter.setPen(boardContrastText(background(), theme.text, theme.background));

	const QRectF titleArea = titleRect();
	const QString title = _title.isEmpty()
		? QStringLiteral("Заголовок") : _title;
	if (!_titleEditing) {
		const QString elided = QFontMetricsF(titleFont).elidedText(title,
			Qt::ElideRight, titleArea.width());
		painter.drawText(titleArea, Qt::AlignLeft | Qt::AlignVCenter, elided);
	}

	painter.setPen(QPen(theme.itemBorder, 1.0));
	painter.setBrush(theme.background.lighter(125));
	painter.drawRoundedRect(button, 4.0, 4.0);

	QFont glyphFont = painter.font();
	glyphFont.setPointSizeF(11.0);
	glyphFont.setBold(true);
	painter.setFont(glyphFont);
	painter.setPen(theme.text);
	painter.drawText(button, Qt::AlignCenter, QStringLiteral("📄"));
	painter.restore();
}

QJsonObject BoardHeaderCard::toJson() const {
	QJsonObject object = BoardCard::toJson();
	object.insert(QStringLiteral("title"), _title);
	object.insert(QStringLiteral("content"), _content);
	object.insert(QStringLiteral("contentType"), _contentType);
	QJsonArray mimeTypes;
	for (const QString& mimeType : _contentMimeTypes) {
		mimeTypes.append(mimeType);
	}
	object.insert(QStringLiteral("contentMimeTypes"), mimeTypes);
	if (!_contentDocumentId.isEmpty()) {
		object.insert(QStringLiteral("contentDocumentId"), _contentDocumentId);
	}
	return object;
}

bool BoardHeaderCard::fromJson(const QJsonObject& object, QString* error) {
	if (!BoardCard::fromJson(object, error)) {
		return false;
	}
	setTitle(object.value(QStringLiteral("title")).toString());

	QStringList mimeTypes;
	for (const QJsonValue& value : object.value(
		QStringLiteral("contentMimeTypes")).toArray()) {
		if (value.isString()) {
			mimeTypes.append(value.toString());
		}
	}
	QString content = object.value(QStringLiteral("content")).toString();
	// Совместимость с удалённым типом rich-text.
	if (content.isEmpty() && object.contains(QStringLiteral("html"))) {
		content = object.value(QStringLiteral("html")).toString();
		if (mimeTypes.isEmpty()) {
			mimeTypes.append(QStringLiteral("text/html"));
		}
	}
	QString contentType = object.value(QStringLiteral("contentType")).toString();
	if (contentType.isEmpty()) {
		contentType = mimeTypes.isEmpty()
			? QStringLiteral("text/plane") : mimeTypes.first();
	}
	setContent(content, mimeTypes, contentType);
	setContentDocumentId(object.value(
		QStringLiteral("contentDocumentId")).toString());
	return true;
}
