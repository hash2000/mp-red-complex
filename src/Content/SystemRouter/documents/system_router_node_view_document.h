#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <QVariant>
#include <memory>

class SystemRouterNodeViewWidget;
class SystemRouterService;

/// Документ просмотра и редактирования узла SystemRouter.
///
/// В режиме просмотра показывает параметры узла в SystemRouterNodeViewWidget
/// только для чтения: вид виджета значения выбирается по mime-типу, у каждого
/// параметра есть кнопки копирования имени и значения и сворачивания, у
/// команды — запуск (перед именем), в заголовке — запуск команд и кнопка
/// переключения режима.
///
/// В режиме редактирования у параметра появляются кнопки изменения (имя,
/// значение и mime-типы в диалоге с text-editor) и удаления, а внизу списка —
/// кнопка «+» добавления параметра. Правки сразу сохраняются в сервисе.
///
/// Документ открывается при активации любого узла (узла без параметров — только
/// с заголовком), кнопкой «Просмотр» в диалоге скриптов и пунктом контекстного
/// меню дерева; пункт «Свойства» открывает тот же документ в режиме
/// редактирования. Идентификатор узла хранится в переменной контекста `nodeId`,
/// режим — в переменной `edit`.
///
/// Заголовок вкладки узла — имя узла в обоих режимах (режим хранится в
/// переменной `edit`). Префикс `*` при `modified` добавляется общей логикой
/// `DocumentWidget::tabTitle()` и в `title` не записывается. Заголовок
/// по умолчанию («Просмотр узла») остаётся только у документа без узла.
///
/// Область чтения (заголовок узла и параметры) образует колонку ограниченной
/// ширины, центрированную по горизонтали, как текстовая колонка в
/// web-приложении; вертикальная прокрутка остаётся у края документа. Ширину и
/// отступы задаёт тема (`assets/themes/{theme}/reading.yaml`); в коде их
/// получает SystemRouterNodeViewWidget. Многострочные значения переносятся по
/// ширине блока и растягиваются по высоте, а для mime-типов с подсветкой
/// используется text-editor. Ширина табуляции берётся из системного параметра
/// `documents.text.tab.spaces`.
class SystemRouterNodeViewDocument final : public DocumentWidget {
	Q_OBJECT
public:
	/// @param nodeId идентификатор узла; пустой — узел будет прочитан из
	///        переменной контекста документа `nodeId` при привязке контекста.
	/// @param editMode открыть документ сразу в режиме редактирования.
	explicit SystemRouterNodeViewDocument(SystemRouterService* service,
		const QVariant& nodeId = {}, QWidget* parent = nullptr,
		bool editMode = false);
	~SystemRouterNodeViewDocument() override;

	QVariant nodeId() const;
	TreeNodePtr node() const;

	/// Виджет просмотра параметров (для панели свойств и тестов).
	SystemRouterNodeViewWidget* view() const;

	/// Режим редактирования: переключает виджет и переменную контекста `edit`.
	void setEditMode(bool edit);
	bool isEditMode() const;

	void refresh() override;
	bool save() override;

signals:
	void errorOccurred(const QString& message);

protected:
	void onContextAttached() override;
	void onGlobalTextFontChanged(int fontSize, const QString& fontFamily, bool initial) override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
