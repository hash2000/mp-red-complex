#pragma once
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class DatabasesService;
class DatabaseQueryWidget;
class FormatterPluginManager;
class LanguageService;
class PagedTextEditor;
class QComboBox;

/// Документ `database-query`: редактор SQL-запроса и таблица результата.
///
/// Сверху — `PagedTextEditor` с подсветкой SQL, снизу — таблица результата;
/// части разделены вертикальным сплиттером. Лента содержит тот же набор
/// кнопок, что у документа `text-editor`, и группу «Запрос»: список открытых
/// соединений `DatabasesService` и кнопку выполнения (F5 или Alt+X).
///
/// Столбцы таблицы результата строятся по схеме, которую отдаёт
/// `SQLiteReader::schema()`; схема ответа не задана в коде документа.
/// Порядок и ширину столбцов пользователь меняет мышью, и они сохраняются
/// при повторном запросе, пока схема результата не изменилась.
class DatabaseQueryDocument final : public DocumentWidget {
	Q_OBJECT
public:
	explicit DatabaseQueryDocument(QWidget* parent = nullptr);
	DatabaseQueryDocument(DatabasesService* databases, const LanguageService* languages,
		FormatterPluginManager* formatters, QWidget* parent = nullptr);
	~DatabaseQueryDocument() override;

	DatabaseQueryWidget* widget() const;
	PagedTextEditor* editor() const;
	QComboBox* databaseCombo() const;

	/// Выполнить запрос на выбранной открытой базе (как кнопка ленты).
	bool executeQuery();

	QWidget* createPropertiesEditor(QWidget* parent) override;
	QList<DocumentPropertyGroup> createPropertyGroups(QWidget* parent) override;
	void refresh() override;
	bool save() override;
	/// Зафиксировать текст запроса и выбранную базу в контексте перед
	/// сохранением сессии документа.
	void flushDocumentVariables() override;
	/// При закрытии приложения диалог «сохранить изменения?» не показывается:
	/// состояние восстанавливается из сессии документа.
	bool maybeClose() override;

protected:
	void onContextAttached() override;
	void applyDocumentVariable(const QString& name, const QVariant& value) override;
	void onContextVariableChanged(const QString& name, const QVariant& value) override;
	void onGlobalTextFontChanged(int fontSize, const QString& fontFamily, bool initial) override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};

/// Метаданные типа: текст запроса и выбранная открытая база.
class DatabaseQueryDocumentMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override;
	QStringList restoreVariables() const override;
};
