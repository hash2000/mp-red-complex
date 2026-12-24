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
class ListBlockWidget final : public BlockWidget {
public:
	ListBlockWidget(const Markdown::Block& block,
		const Markdown::ListBlock& content, const BlockContext& context,
		QWidget* parent = nullptr);

	int heightForWidth(int width) const override;

	QTreeWidget* treeWidget() const;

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
	void buildItems();

	Markdown::ListBlock content;
	QTreeWidget* tree = nullptr;
};

} // namespace Feed
