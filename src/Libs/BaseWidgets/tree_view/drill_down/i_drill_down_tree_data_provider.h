#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"

/// Свойства узлов уровня, которыми пользуется DrillDownTree.
namespace DrillDownNodeProperty {

/// Узел является каталогом: двойной щелчок и Enter проваливаются внутрь.
inline QString isDirectory() {
	return QStringLiteral("isDir");
}

/// Отображаемые колонки уровня.
inline QString sizeText() {
	return QStringLiteral("sizeText");
}
inline QString modifiedText() {
	return QStringLiteral("modifiedText");
}
inline QString type() {
	return QStringLiteral("type");
}
inline QString attributes() {
	return QStringLiteral("attributes");
}
/// Порядковый номер строки; значение вычисляет модель после сортировки.
inline QString index() {
	return QStringLiteral("#index");
}

} // namespace DrillDownNodeProperty

/// Поставщик уровней для DrillDownTree.
///
/// Дерево показывает один уровень как плоский список и при проваливании
/// запрашивает следующий уровень по идентификатору узла. Источник данных
/// сам решает, чем является уровень (каталог файловой системы, папка
/// zip-архива, web-каталог).
class IDrillDownTreeDataProvider {
public:
	virtual ~IDrillDownTreeDataProvider() = default;

	/// Узел уровня: имя и родитель нужны для заголовка и перехода вверх.
	virtual TreeNodePtr level(const QVariant& levelId) const = 0;

	/// Элементы уровня. Пустой список при пустой ошибке — пустой каталог.
	virtual TreeNodeList children(const QVariant& levelId) const = 0;

	/// Ошибка последней операции. Пустая строка — ошибки не было.
	virtual QString lastError() const = 0;
};
