#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"

#include <QMargins>
#include <QStringList>
#include <QVariant>
#include <QWidget>

#include <memory>

class SystemRouterService;
class LanguageService;

/// Виджет просмотра параметров узла (только чтение).
///
/// Показывает `ITreeNode::properties()` узла, отсортированные по имени.
/// Вид виджета значения выбирается по mime-типу параметра: текст, число,
/// флажок, цвет, изображение, JSON/XML, многострочный текст или ссылка на
/// команду. Многострочные блоки растягиваются по высоте и не обрезаются;
/// длинные строки прокручиваются по горизонтали. Значения mime-типов,
/// которые поддерживает подсветка редактора, показываются text-editor в
/// режиме только чтения. У каждой строки справа есть кнопки копирования
/// имени и значения, сворачивания значения, а у команды
/// (`application/x-mp-command`) — ещё и запуска. В заголовке узла есть кнопка
/// запуска команд, открывающая диалог выбора скрипта.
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
/// setContentMargins()/setContentMaxWidth().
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

signals:
	/// Значение или имя параметра скопировано в буфер обмена.
	void copied(const QString& text);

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
