#pragma once
#include "Libs/Board/item/board_card.h"

#include <QStringList>

/// Карточка-заголовок: прямоугольник с названием и кнопкой «контент».
///
/// Связи к ней тянутся так же, как к обычной карточке. Высота фиксирована,
/// поэтому размер меняется только по горизонтали. Кнопка «контент» открывает
/// стандартный диалог нового документа с тегом `text`, а идентификатор
/// созданного документа хранится в карточке.
class BoardHeaderCard final : public BoardCard {
public:
	BoardHeaderCard();
	explicit BoardHeaderCard(const QRectF& rect);
	BoardHeaderCard(const QRectF& rect, const QString& title);
	BoardHeaderCard(const BoardHeaderCard& other) = default;
	BoardHeaderCard& operator=(const BoardHeaderCard&) = delete;

	BoardScaleMode defaultScaleMode() const override;
	bool verticalResizeAllowed() const override;

	QString title() const;
	void setTitle(const QString& title);

	QString content() const;
	QStringList contentMimeTypes() const;
	void setContent(const QString& content, const QStringList& mimeTypes);

	/// Идентификатор текстового документа, открытого кнопкой «контент».
	/// Пустой — контент ещё не связан с документом.
	QString contentDocumentId() const;
	void setContentDocumentId(const QString& documentId);

	/// Кнопка «контент» в координатах доски.
	QRectF contentButtonRect() const;
	bool contentButtonAt(const QPointF& point, qreal tolerance = 0.0) const;

	std::unique_ptr<BoardItem> clone() const override;

	QJsonObject toJson() const override;
	bool fromJson(const QJsonObject& object, QString* error) override;

protected:
	void paintContent(QPainter& painter, const BoardTheme& theme) const override;

private:
	QString _title;
	QString _content;
	QStringList _contentMimeTypes{ QStringLiteral("text/plain") };
	QString _contentDocumentId;
};
