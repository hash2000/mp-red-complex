#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"
#include "Libs/Feed/feed/feed_entry_widget.h"
#include "Libs/Feed/feed/feed_types.h"

#include <QAbstractScrollArea>
#include <QString>
#include <QVector>

#include <memory>

class QShowEvent;
class QWheelEvent;

namespace Feed {

/// Лента: прокручиваемый список записей из карточек.
///
/// Виджет общий: он показывает произвольную последовательность записей,
/// прокручивает её и сообщает о достижении концов. Что такое запись и как
/// выглядят карточки, решает потребитель: чат собирает из шапки и тела,
/// журнал — из одной карточки, отчёт — из разделов.
///
/// Раскладка ручная, без QLayout: высота записи зависит от ширины (перенос
/// строк, индексация кода, кадры gif), а QLayout такую зависимость через
/// несколько уровней вложенности считает нестабильно.
class View : public QAbstractScrollArea {
	Q_OBJECT
public:
	explicit View(QWidget* parent = nullptr);
	~View() override;

	/// Контекст блоков: тема, подсветка, поставщик стикеров.
	void setBlockContext(const BlockContext& context);
	const BlockContext& blockContext() const;

	/// Заменить все записи.
	void setEntries(const QVector<Entry>& entries);
	/// Добавить запись в конец (новые записи ниже остальных).
	void appendEntry(const Entry& entry);
	/// Добавить пачку в конец. Раскладка пересчитывается один раз:
	/// построчная вставка пересчитывала бы весь список на каждой записи.
	void appendEntries(const QVector<Entry>& entries);
	/// Добавить запись в начало (более старые записи выше остальных).
	void prependEntry(const Entry& entry);
	/// Добавить пачку в начало, сохранив видимую позицию. Так работает
	/// подгрузка истории: пользователь остаётся на записи, а старые
	/// добавляются выше.
	void prependEntries(const QVector<Entry>& entries);
	/// Удалить несколько первых записей (ограничение глубины).
	void removeFirstEntries(int count);
	/// Удалить запись по идентификатору.
	void removeEntry(const QString& id);
	void clearEntries();

	int count() const;
	QVector<Entry> entries() const;
	bool containsEntry(const QString& id) const;

	/// Выравнивание содержимого по вертикали, когда оно короче области:
	/// Qt::AlignTop — обычный журнал, Qt::AlignBottom — лента чата, где новые
	/// записи прижаты к строке ввода.
	void setContentAlignment(Qt::Alignment alignment);
	Qt::Alignment contentAlignment() const;

	/// Отступ содержимого от краёв области.
	void setContentMargins(const QMargins& margins);
	QMargins contentMargins() const;

	void scrollToStart();
	void scrollToEnd();
	/// Прокрутка стоит в конце (у самой новой записи) прямо сейчас.
	bool isAtEnd() const;
	/// Лента держится за конец: новые записи не должны утаскивать её вверх.
	/// Признак меняется прокруткой пользователя и переживает пересчёт
	/// раскладки и смену размера области.
	bool isPinnedToEnd() const;

	/// Высота всего содержимого при текущей ширине.
	int contentHeight() const;

signals:
	/// Прокрутка дошла до самой старой записи (начало ленты).
	void reachedStart();
	/// Прокрутка дошла до самой новой записи (конец ленты).
	void reachedEnd();
	/// Запись активирована двойным щелчком.
	void entryActivated(const QString& id);

protected:
	void resizeEvent(QResizeEvent* event) override;
	void scrollContentsBy(int dx, int dy) override;
	void mouseDoubleClickEvent(QMouseEvent* event) override;
	void wheelEvent(QWheelEvent* event) override;
	/// Колесо над содержимым обрабатывается здесь: записи лежат в области
	/// прокрутки, и событие приходит именно её путём.
	bool viewportEvent(QEvent* event) override;
	void showEvent(QShowEvent* event) override;

	/// Пересчитать раскладку после изменения ширины или состава.
	void relayout();

private:
	void scrollByWheelEvent(QWheelEvent* event);
	class Private;
	std::unique_ptr<Private> d;
};

} // namespace Feed
