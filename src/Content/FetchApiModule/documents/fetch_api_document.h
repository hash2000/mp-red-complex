#pragma once
#include "Content/FetchApiModule/models/fetch_api_result.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class FetchApiService;
class FetchApiWidget;

/// Документ модуля FetchApi: редактор и выполнение REST-запросов.
///
/// Сверху — лента с кнопками «Отправить» и «Отменить»; по умолчанию она
/// развёрнута, а переключатель в правом углу позволяет свернуть её. Параметры
/// отправки редактируются в панели «Свойства». Выполняющийся запрос
/// регистрируется в `BackgroundTaskRegistry` и отменяется как из документа,
/// так и из панели фоновых задач статус-бара.
///
/// Документ владеет виджетом-редактором и связывает его с переменными
/// собственного контекста:
/// - при привязке контекста читает параметры запроса (`title` — введённый
///   адрес, `method`, `body-mode`, `body`, `body-form`, `body-multipart`,
///   `params`, `headers`, `ssl-policy`, `ssl-ca-file`, `handler`,
///   тайм-ауты, `verbose`); `location` — вычисляемый собранный адрес,
///   его документ пишет сам;
/// - при правке полей и перед отправкой записывает их обратно в контекст;
/// - результат (`data`, `content-type`, `response-headers`, `status-code`,
///   ...) сохраняет в контекст, поэтому им могут пользоваться другие
///   документы и команды.
class FetchApiDocument final : public DocumentWidget {
	Q_OBJECT
public:
	FetchApiDocument(FetchApiService* service, QWidget* parent = nullptr);
	~FetchApiDocument() override;

	FetchApiWidget* widget() const;

	void refresh() override;
	bool save() override;
	void flushDocumentVariables() override;
	QWidget* createPropertiesEditor(QWidget* parent) override;
	QList<DocumentPropertyGroup> createPropertyGroups(QWidget* parent) override;

signals:
	/// Запрос завершён; результат уже записан в переменные контекста.
	void requestCompleted(const FetchApiResult& result);

protected:
	void onContextAttached() override;
	void onContextVariableChanged(const QString& name, const QVariant& value) override;
	void onGlobalTextFontChanged(int fontSize, const QString& fontFamily, bool initial) override;
	void applyDocumentVariable(const QString& name, const QVariant& value) override;

private:
	void applyContextToWidget();
	void writeRequestToContext();
	void onRequestFinished(const FetchApiResult& result);
	void printError(const QString& message);

	struct Private;
	std::unique_ptr<Private> d;
};
