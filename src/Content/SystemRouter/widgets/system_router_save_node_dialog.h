#pragma once
#include <QDialog>
#include <QString>
#include <QVariant>

#include <memory>

class CommandContext;
class SystemRouterService;

/// Диалог сохранения состояния документа в узел SystemRouter.
///
/// Всю левую часть занимает дерево узлов с полным управлением (выбор базы,
/// создание, удаление, переименование, поиск, перемещение). Справа сверху —
/// глиф узла (он же значок восстанавливаемого документа), ниже — параметры
/// для сохранения: переменные контекста документа.
///
/// По умолчанию отмечены только переменные, которые метаданные типа документа
/// объявили параметрами восстановления (`IDocumentMetadata::restoreVariables`,
/// например у fetch-api — параметры запроса). Они сохраняются с признаком
/// `application/x-mp-context-variable`; остальные переменные можно отметить
/// вручную, но признак восстановления им не ставится.
///
/// При сохранении параметры узла заменяются отмеченными переменными, глифом
/// и параметром-командой `documents action=create, target=<класс документа>`:
/// запуск узла открывает виджет заново с сохранёнными параметрами.
class SystemRouterSaveNodeDialog final : public QDialog {
	Q_OBJECT
public:
	SystemRouterSaveNodeDialog(SystemRouterService* service,
		const std::shared_ptr<CommandContext>& documentContext,
		QWidget* parent = nullptr);
	~SystemRouterSaveNodeDialog() override;

	/// Подтверждать замену параметров выбранного узла (по умолчанию true).
	void setConfirmOverwrite(bool confirm);
	bool confirmOverwrite() const;

	/// Идентификатор узла, в который сохранено состояние; невалидный —
	/// сохранения не было.
	QVariant savedNodeId() const;
	QString savedNodeName() const;

	/// Сохранить отмеченные переменные в выбранный узел. false — узел не
	/// выбран, не удалось записать или пользователь отказался.
	bool save();

private:
	class Private;
	std::unique_ptr<Private> d;
};
