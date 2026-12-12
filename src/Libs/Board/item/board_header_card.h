#pragma once
#include "Libs/Board/item/board_card.h"

#include <QStringList>

/// Карточка-заголовок: прямоугольник с названием и кнопкой «контент».
///
/// Связи к ней тянутся так же, как к обычной карточке. Высота фиксирована,
/// поэтому размер меняется только по горизонтали. Кнопка «контент» открывает
/// стандартный диалог нового документа с тегом `text`, а идентификатор
/// созданного документа и контент-тип (`text/plane` по умолчанию) хранятся в
/// карточке.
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
	/// Временный режим inplace-редактирования: заголовок не рисуется, чтобы
	/// прозрачный редактор не дублировал текст.
	bool titleEditing() const;
	void setTitleEditing(bool editing);

	QString content() const;
	QStringList contentMimeTypes() const;
	/// Контент-тип содержимого; по умолчанию `text/plane`.
	QString contentType() const;
	void setContent(const QString& content, const QStringList& mimeTypes,
		const QString& contentType = QString());
	void setContentType(const QString& contentType);

	/// Идентификатор текстового документа, открытого кнопкой «контент».
	/// Пустой — контент ещё не связан с документом.
	QString contentDocumentId() const;
	void setContentDocumentId(const QString& documentId);

	/// Кнопка «контент» в координатах доски.
	QRectF contentButtonRect() const;
	/// Область заголовка в координатах доски (без кнопки «контент»).
	QRectF titleRect() const;
	bool contentButtonAt(const QPointF& point, qreal tolerance = 0.0) const;

	std::unique_ptr<BoardItem> clone() const override;

	QJsonObject toJson() const override;
	bool fromJson(const QJsonObject& object, QString* error) override;

protected:
	void paintContent(QPainter& painter, const BoardTheme& theme) const override;

private:
	QString _title;
	QString _content;
	QStringList _contentMimeTypes{ QStringLiteral("text/plane") };
	QString _contentType{ QStringLiteral("text/plane") };
	QString _contentDocumentId;
	bool _titleEditing = false;
};
