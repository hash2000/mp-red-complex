#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"

#include <QMargins>
#include <QStringList>
#include <QVariant>
#include <QWidget>

#include <memory>

class SystemRouterService;
class LanguageService;

/// Виджет просмотра и редактирования параметров узла.
///
/// В режиме просмотра показывает `ITreeNode::properties()` узла, отсортированные
/// по имени. Вид виджета значения выбирается по mime-типу параметра: текст,
/// число, флажок, цвет, изображение, JSON/XML, многострочный текст или ссылка на
/// команду. Многострочные блоки растягиваются по высоте и не обрезаются:
/// текст всегда переносится по ширине блока, поэтому горизонтальной прокрутки
/// нет, а высота растёт вместе с числом экранных строк. Ширина табуляции
/// берётся из системного параметра `documents.text.tab.spaces` (как в
/// PagedTextDocument); её передаёт документ через setTabSpaces(). Значения
/// mime-типов, которые поддерживает подсветка редактора, показываются
/// text-editor в режиме только чтения.
///
/// В строке параметра: у команды (`application/x-mp-command`) кнопка запуска
/// стоит перед именем, сразу за именем — копирование имени, справа —
/// сгруппированные в рамку кнопки редактирования (только в режиме
/// редактирования), копирование значения и сворачивание. В заголовке узла
/// есть кнопка запуска команд и кнопка переключения режима редактирования.
///
/// В режиме редактирования у параметра появляются кнопки изменения
/// (имя, значение и mime-типы в диалоге с text-editor) и удаления, а внизу
/// списка — кнопка «+» добавления параметра (тот же диалог). Правки сразу
/// сохраняются через `SystemRouterService`.
///
/// Параметры с `application/x-mp-secret` показываются без значения, а с
/// `application/x-mp-hidden` не показываются совсем. Служебное свойство глифа
/// узла в список не попадает. Параметр с `application/x-mp-collapsed`
/// открывается свёрнутым, с `application/x-mp-expanded` — развёрнутым; без
/// этих пометок параметр развёрнут.
///
/// Виджет знает сервисы маршрутизатора, но не зависит от документа и его
/// контекста: документ оборачивает виджет и ведёт состояние. Сервис подсветки
/// передаёт документ через setLanguageService(). Отступы и максимальную ширину
/// области чтения задаёт тема (`reading.yaml`): документ передаёт их через
/// setContentMargins()/setContentMaxWidth(), а ширину табуляции из системного
/// параметра — через setTabSpaces().
class SystemRouterNodeViewWidget final : public QWidget {
	Q_OBJECT
public:
	explicit SystemRouterNodeViewWidget(SystemRouterService* service,
		QWidget* parent = nullptr);
	~SystemRouterNodeViewWidget() override;

	/// Узел для просмотра; пустой идентификатор очищает список параметров.
	void setNodeId(const QVariant& nodeId);
	QVariant nodeId() const;
	TreeNodePtr node() const;

	/// Перечитать узел из сервиса и перестроить список параметров.
	void refresh();

	/// Режим редактирования: кнопки изменения/удаления параметров и «+».
	void setEditMode(bool edit);
	bool isEditMode() const;

	/// Изменить параметр: имя, значение и mime-типы. false — ошибка
	/// сохранения (причина в errorOccurred()).
	bool updateProperty(const QString& name, const QString& newName,
		const QVariant& value, const QStringList& mimeTypes);
	bool addProperty(const QString& name, const QStringList& mimeTypes,
		const QVariant& value);
	bool removeProperty(const QString& name);

	/// «Узел всегда открыт»: сохраняется отдельно от параметров.
	bool setAlwaysExpanded(bool value);
	/// Глиф узла; пустая строка — глиф по умолчанию.
	bool setGlyph(const QString& glyph);

	/// Имена показанных параметров в порядке отображения.
	QStringList propertyNames() const;

	/// Сервис подсветки для выбора text-editor по mime-типу значения.
	/// nullptr — значения показываются без подсветки.
	void setLanguageService(const LanguageService* service);
	const LanguageService* languageService() const;

	/// Отступы области чтения вокруг заголовка узла и списка параметров.
	/// По умолчанию — ReadingLayoutTheme::defaultContentMargins(); документ
	/// заменяет их значениями из темы.
	void setContentMargins(const QMargins& margins);
	QMargins contentMargins() const;

	/// Максимальная ширина колонки чтения (включая отступы). Колонка
	/// центрируется по горизонтали, а вертикальная прокрутка остаётся у края
	/// документа. По умолчанию — ReadingLayoutTheme::defaultContentMaxWidth().
	void setContentMaxWidth(int maxWidth);
	int contentMaxWidth() const;

	/// Ширина табуляции и отступа в символах для многострочных блоков
	/// значений. По умолчанию — SystemOptions::kDocumentsTextTabSpacesDefault.
	/// Документ передаёт значение системного параметра
	/// `documents.text.tab.spaces`, чтобы просмотр совпадал с редактором.
	void setTabSpaces(int spaces);
	int tabSpaces() const;

signals:
	/// Значение или имя параметра скопировано в буфер обмена.
	void copied(const QString& text);

	/// Режим редактирования включён или выключен (кнопкой в заголовке).
	void editModeChanged(bool edit);

	/// Запустить команды узла: диалог выбора и предпросмотра скрипта.
	void runCommandsRequested(const TreeNodePtr& node);
	/// Запустить конкретную команду-параметр узла.
	void runCommandRequested(const TreeNodePtr& node, const QString& propertyName);

	/// Узел не найден или не удалось прочитать его параметры.
	void errorOccurred(const QString& message);

private:
	class Private;
	std::unique_ptr<Private> d;
};
