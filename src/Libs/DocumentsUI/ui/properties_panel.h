#pragma once
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <memory>

class DocumentWidget;
class QShowEvent;

/// Панель «Свойства»: следует за активным документом и показывает его
/// параметры сгруппированными разделами.
///
/// Группы верхнего уровня:
/// - `document` — «Свойства документа»: редактор документа и его
///   дополнительные группы (например, «Параметры поиска»);
/// - `tab` — «Свойства вкладки»: заголовок, значок, цвет, тип, изменённость;
/// - `context` — «Параметры контекста»: полное имя контекста и вложенная
///   группа `context.variables` с видимыми переменными.
///
/// Список переменных контекста строится лениво — только при раскрытии группы.
///
/// Панель прокручивается только по вертикали: длинные значения (путь файла,
/// адрес запроса, полное имя контекста) сокращаются эллипсисом внутри строки
/// и не растягивают панель по горизонтали ни содержимым, ни заголовком.
/// Для таких значений используется `ElidedPathField`.
///
/// Кнопки в заголовке панели сохраняют состояние документа в узел
/// системного маршрутизатора (диалог выбора узла и переменных) и
/// восстанавливают переменные контекста из JSON узла в буфере обмена.
class PropertiesPanel : public QWidget {
	Q_OBJECT
public:
	explicit PropertiesPanel(QWidget* parent = nullptr);
	~PropertiesPanel() override;

	void setDocument(DocumentWidget* doc);
	DocumentWidget* document() const;

	/// Раскрыть группу свойств (например, "search", "tab", "context.variables")
	/// и прокрутить панель к ней. Неизвестная группа игнорируется.
	void revealGroup(const QString& groupId);
	bool isGroupExpanded(const QString& groupId) const;
	QStringList groupIds() const;

	/// JSON узла с состоянием активного документа: переменные контекста
	/// становятся параметрами узла, а параметр-команда восстанавливает их.
	/// Пустой объект — у документа нет контекста.
	QJsonObject nodeClipboardJson() const;

	/// Открыть диалог сохранения состояния документа в узел SystemRouter
	/// (команда `system-router-save-node` с контекстом документа).
	bool saveNodeToRouter();

	/// Положить JSON узла в буфер обмена.
	bool copyNodeToClipboard();

	/// Обновить переменные контекста документа данными из буфера обмена
	/// (кнопка «Вставить узел»).
	bool pasteNodeFromClipboard();

signals:
	/// Группа раскрыта (программно или пользователем).
	void groupExpanded(const QString& groupId);
	/// Копирование или вставка узла не удались.
	void errorOccurred(const QString& message);

protected:
	void showEvent(QShowEvent* event) override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
