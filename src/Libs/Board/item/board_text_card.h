#pragma once
#include "Libs/Board/item/board_card.h"

struct BoardTheme;

/// Простая прямоугольная карточка с текстом.
///
/// Размер шрифта по умолчанию 12 pt и является «авто»: если текст перестаёт
/// помещаться, шрифт уменьшается. Ручной размер отключает авто-подбор, и
/// не помещающийся текст обрезается. Масштабирование по умолчанию сохраняет
/// пропорции; шрифт и выравнивание при этом не меняются.
class BoardTextCard final : public BoardCard {
public:
	BoardTextCard();
	explicit BoardTextCard(const QRectF& rect);
	BoardTextCard(const QRectF& rect, const QString& text);
	BoardTextCard(const BoardTextCard& other) = default;
	BoardTextCard& operator=(const BoardTextCard&) = delete;

	BoardScaleMode defaultScaleMode() const override;

	QString text() const;
	void setText(const QString& text);

	/// Невалидный цвет означает автоматический контраст с фоном.
	QColor textColor() const;
	void setTextColor(const QColor& color);
	QColor resolvedTextColor(const BoardTheme& theme) const;

	/// Настроенный размер: 12 по умолчанию либо ручной.
	qreal fontSize() const;
	/// Задать ручной размер; авто-подбор выключается.
	void setFontSize(qreal pointSize);
	bool autoFontSize() const;
	/// Включить авто-подбор (размер снова 12) или зафиксировать текущий.
	void setAutoFontSize(bool enabled);
	/// Действующий размер с учётом авто-подбора.
	qreal effectiveFontSize() const;

	/// Шрифт с действующим размером и начертанием.
	QFont font() const;

	bool bold() const;
	void setBold(bool bold);
	bool italic() const;
	void setItalic(bool italic);
	bool strikeOut() const;
	void setStrikeOut(bool strikeOut);

	BoardTextAlign horizontalAlign() const;
	void setHorizontalAlign(BoardTextAlign align);
	BoardVerticalAlign verticalAlign() const;
	void setVerticalAlign(BoardVerticalAlign align);

	std::unique_ptr<BoardItem> clone() const override;

	QJsonObject toJson() const override;
	bool fromJson(const QJsonObject& object, QString* error) override;

protected:
	void paintContent(QPainter& painter, const BoardTheme& theme) const override;
	void onContentLayoutChanged() override;

private:
	void invalidateTextLayout();
	bool textFits(qreal pointSize) const;
	qreal computeEffectiveFontSize() const;
	QFont fontForSize(qreal pointSize) const;

	QString _text;
	QColor _textColor;
	qreal _fontSize = 12.0;
	bool _autoFontSize = true;
	bool _bold = false;
	bool _italic = false;
	bool _strikeOut = false;
	BoardTextAlign _horizontalAlign = BoardTextAlign::Left;
	BoardVerticalAlign _verticalAlign = BoardVerticalAlign::Top;
	mutable qreal _effectiveFontSize = -1.0;
};
