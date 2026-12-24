#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

class QTreeWidget;
class QTreeWidgetItem;

namespace Feed {

/// Список: нумерованный, маркированный, вложенный и чек-лист.
///
/// Вложенность показывается деревом с открытыми узлами: пользователь может
/// свернуть любую ветку, но по умолчанию видно всё. Чек-лист получает
/// настоящие флажки `Qt::ItemIsUserCheckable`.
///
/// Высота строк считается здесь, а не `QTreeWidget`: дерево с переносом
/// текста иначе обрезает пункты или оставляет пустое место, а карточка
/// ставит блок по своей раскладке.
///
/// Выделяется не отдельная строка, а пункт списка целиком: строка дерева
/// заливается цветом выделения по диапазону от карточки, а в буфер обмена
/// пункт уходит строкой markdown с маркером и отступом вложенности.
class ListBlockWidget final : public BlockWidget {
public:
	ListBlockWidget(const Markdown::Block& block,
		const Markdown::ListBlock& content, const BlockContext& context,
		QWidget* parent = nullptr);

	int heightForWidth(int width) const override;

	QTreeWidget* treeWidget() const;
	QVector<QWidget*> pointerTargets() const override;
	bool acceptsPointerPress(const QPoint& point) const override;

	bool hasSelectableText() const override;
	QString selectableText() const override;
	int positionAt(const QPoint& point) const override;
	QString selectedText(int from, int to) const override;
	void setSelectionRange(int from, int to) override;

protected:
	void resizeEvent(QResizeEvent* event) override;

private:
	/// Высота строки пункта при заданной ширине списка.
	int entryHeight(const QTreeWidgetItem* item, int available) const;
	static int depthOf(const QTreeWidgetItem* item);

	/// Высота видимых строк и выравнивание высот строк дерева под неё.
	/// Одна формула для раскладки и для отрисовки: если бы их было две,
	/// текст обрезался бы в строках, которые не совпали по высоте.
	int measure(int width) const;
	int measureItem(QTreeWidgetItem* item, int width) const;

	QString entryText(const Markdown::ListEntry& entry) const;
	/// Текст пункта для выделения: без маркера, только содержимое.
	static QString entryPlain(const Markdown::ListEntry& entry);
	/// Строка markdown пункта: отступ вложенности, маркер, чек-флажок и
	/// начертания фрагментов.
	QString entryMarkdown(const Markdown::ListEntry& entry) const;
	void buildItems();
	QStringList lines() const;
	/// Подсветить пункты: первый и последний включительно, `-1` — снять.
	void highlightLines(int first, int last);

	Markdown::ListBlock content;
	QTreeWidget* tree = nullptr;
	/// Пункты в порядке списка: номер строки дерева — номер пункта.
	QVector<QTreeWidgetItem*> items;
	/// Границы выделения в общем тексте блока, конец не входит.
	int selectionStart = -1;
	int selectionEnd = -1;
};

} // namespace Feed
