#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"
#include "Libs/Engine/ui/doc_widget.h"

#include <QVariant>
#include <memory>

class SystemRouterNodeViewWidget;
class SystemRouterService;

/// Документ просмотра узла SystemRouter.
///
/// Показывает параметры узла только для чтения в SystemRouterNodeViewWidget:
/// вид виджета значения выбирается по mime-типу, у каждого параметра справа
/// есть кнопки копирования имени и значения, кнопка сворачивания значения, а
/// у команды — кнопка запуска. В заголовке узла есть кнопка запуска команд,
/// открывающая диалог выбора скрипта. Секретные параметры
/// (`application/x-mp-secret`) показываются без значения, скрытые
/// (`application/x-mp-hidden`) не показываются. Параметр с
/// `application/x-mp-collapsed` открывается свёрнутым, с
/// `application/x-mp-expanded` — развёрнутым (по умолчанию параметр развёрнут).
///
/// Документ открывается при активации любого узла (узла без параметров — только
/// с заголовком), кнопкой «Просмотр» в диалоге скриптов и пунктом контекстного
/// меню дерева. Идентификатор узла хранится в переменной контекста `nodeId`;
/// при изменении узла в документе свойств просмотр обновляется.
///
/// Область чтения (заголовок узла и параметры) образует колонку ограниченной
/// ширины, центрированную по горизонтали, как текстовая колонка в
/// web-приложении; вертикальная прокрутка остаётся у края документа. Ширину и
/// отступы задаёт тема (`assets/themes/{theme}/reading.yaml`); в коде их
/// получает SystemRouterNodeViewWidget. Многострочные значения растягиваются
/// по высоте, а для mime-типов с подсветкой используется text-editor в режиме
/// только чтения.
class SystemRouterNodeViewDocument final : public DocumentWidget {
	Q_OBJECT
public:
	/// @param nodeId идентификатор узла; пустой — узел будет прочитан из
	///        переменной контекста документа `nodeId` при привязке контекста.
	explicit SystemRouterNodeViewDocument(SystemRouterService* service,
		const QVariant& nodeId = {}, QWidget* parent = nullptr);
	~SystemRouterNodeViewDocument() override;

	QVariant nodeId() const;
	TreeNodePtr node() const;

	/// Виджет просмотра параметров (для панели свойств и тестов).
	SystemRouterNodeViewWidget* view() const;

	void refresh() override;
	bool save() override;

signals:
	void errorOccurred(const QString& message);

protected:
	void onContextAttached() override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
