#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"
#include "Libs/Feed/feed/feed_card_widget.h"
#include "Libs/Feed/feed/feed_types.h"

#include <QString>
#include <QWidget>

#include <functional>

namespace Feed {

/// Запись ленты: карточки друг под другом.
///
/// Запись — единица истории: сообщение чата из шапки и тела, строка журнала
/// из одной карточки, отчёт из нескольких разделов. Карточки идут подряд без
/// промежутка: разделитель у них задан линиями рамки, а не пустотой.
class EntryWidget : public QWidget {
public:
	EntryWidget(const Entry& entry, const BlockContext& context,
		QWidget* parent = nullptr);

	const QString& id() const;
	qint64 sequence() const;

	/// Вызывается, когда высота изменилась без смены ширины.
	std::function<void()> heightChanged;

	int heightForWidth(int width) const override;
	bool hasHeightForWidth() const override;

	/// Расставить карточки по заданной ширине.
	void placeParts(int width);

	/// Карточки записи: по ним видно, что запись собрана из шапки и тела.
	QVector<CardWidget*> cards() const;

protected:
	void paintEvent(QPaintEvent* event) override;

private:
	static int partHeight(const QWidget* part, int width);

	QString entryId;
	qint64 entrySequence = 0;
	QVector<CardWidget*> cardWidgets;
	/// Промежуток между карточками записи: обычно ноль, чтобы шапка и тело
	/// читались одной карточкой с разделителем.
	int spacing = 0;
};

} // namespace Feed
