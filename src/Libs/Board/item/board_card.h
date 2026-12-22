#pragma once
#include "Libs/Board/item/board_item.h"
#include "Libs/Board/board_types.h"

#include <QColor>
#include <QFont>
#include <QRectF>
#include <QString>

#include <optional>

/// Базовая карточка: прямоугольник, фон, подпись и правило масштабирования.
/// Конкретный вид карточки задаёт содержимое и умолчание масштабирования.
class BoardCard : public BoardItem {
public:
	BoardCard(const BoardCard& other);
	BoardCard& operator=(const BoardCard&) = delete;

	QRectF rect() const override;
	void setRect(const QRectF& rect);
	void moveBy(const QPointF& delta) override;
	QRectF visualBounds() const override;
	bool hitTest(const QPointF& point, qreal tolerance) const override;

	QColor background() const;
	/// Цвет с альфой: Qt::transparent делает фон прозрачным.
	void setBackground(const QColor& color);

	/// Действующее правило масштабирования: переопределение карточки либо
	/// умолчание типа.
	BoardScaleMode scaleMode() const;
	/// Переопределить правило для этой карточки.
	void setScaleMode(BoardScaleMode mode);
	/// Вернуться к умолчанию типа.
	void resetScaleMode();
	/// Умолчание типа карточки.
	virtual BoardScaleMode defaultScaleMode() const = 0;
	/// Переопределение правила (nullopt — используется умолчание типа).
	std::optional<BoardScaleMode> scaleModeOverride() const;

	/// Можно ли тянуть связи к этой карточке. Заблокированная карточка сама
	/// решает это отдельно: блокировка не обязана запрещать входящие связи.
	bool connectionsAllowed() const;
	void setConnectionsAllowed(bool allowed);

	/// true — углы меняют и ширину, и высоту. Карточка-заголовок возвращает
	/// false: её высота фиксирована, размер меняется только по горизонтали.
	virtual bool verticalResizeAllowed() const;

	QString caption() const;
	void setCaption(const QString& caption);
	BoardCaptionPlacement captionPlacement() const;
	void setCaptionPlacement(BoardCaptionPlacement placement);
	qreal captionFontSize() const;
	void setCaptionFontSize(qreal pointSize);
	/// Прямоугольник подписи в координатах доски; пустой, если подписи нет.
	QRectF captionRect() const;

	/// Точка соединения на обводке карточки.
	QPointF connectionPoint(BoardCardHandle handle) const;

	/// Внутренний отступ содержимого, в координатах доски.
	qreal contentPadding() const;
	/// Область содержимого с учётом отступов и подписи внутри карточки.
	QRectF contentRect() const;

	void paint(QPainter& painter, const BoardTheme& theme) const final;

	QJsonObject toJson() const override;
	bool fromJson(const QJsonObject& object, QString* error) override;

protected:
	BoardCard(Kind kind, const QRectF& rect);

	/// Только содержимое карточки: фон и подпись рисует база.
	virtual void paintContent(QPainter& painter, const BoardTheme& theme) const = 0;
	/// Хук при изменении прямоугольника.
	virtual void onRectChanged();
	/// Хук при изменении области содержимого (подпись внутри карточки).
	virtual void onContentLayoutChanged();

	QFont captionFont() const;

private:
	void paintBackground(QPainter& painter, const BoardTheme& theme) const;
	void paintCaption(QPainter& painter, const BoardTheme& theme) const;

	QRectF _rect;
	QColor _background{47, 54, 64};
	std::optional<BoardScaleMode> _scaleMode;
	QString _caption;
	BoardCaptionPlacement _captionPlacement = BoardCaptionPlacement::Below;
	qreal _captionFontSize = 10.0;
	bool _connectionsAllowed = true;
};
