#pragma once
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <QString>
#include <memory>

class FormatterPluginManager;
class LanguageService;
class PagedTextEditor;

/// Документ-обёртка над виртуальным редактором больших файлов.
/// Путь берётся из переменной контекста `path`; без пути это документ
/// «Без имени» с полноценным редактируемым буфером. Документ умеет
/// редактировать текст, вставлять из буфера обмена, отменять правки и
/// сохранять файл: изменённые страницы держатся в памяти (при превышении
/// предела выгружаются во временный файл), неизменённые читаются из файла.
class PagedTextDocument : public DocumentWidget {
	Q_OBJECT
public:
	explicit PagedTextDocument(QWidget* parent = nullptr);
	PagedTextDocument(const LanguageService* languages,
		FormatterPluginManager* formatters, QWidget* parent = nullptr);
	~PagedTextDocument() override;

	PagedTextEditor* editor() const;

	QString contentType() const override;
	bool setContentType(const QString& contentType) override;

	QWidget* createPropertiesEditor(QWidget* parent) override;
	QList<DocumentPropertyGroup> createPropertyGroups(QWidget* parent) override;
	void refresh() override;
	bool save() override;
	/// Применить правку блока к буферу этого (основного) документа.
	/// Проверяет, что блок всё ещё находится на прежнем месте и не изменён.
	bool replaceLinkedBlock(int startLine, int endLine,
		const QString& expectedHash, const QString& text,
		bool includeMarkers, QString* error = nullptr);
	bool maybeClose() override;

	/// Открыть файл и записать путь в контекст документа.
	void openFile(const QString& path);
	void newFile();

	/// Подключиться к буферу контекста по имени. false — буфера нет.
	bool openBuffer(const QString& name);
	/// Сохранить содержимое в буфер контекста (создаётся при отсутствии).
	/// false — получатель занят другим писателем или контекст запрещает запись.
	bool saveToBuffer(const QString& name, QString* error = nullptr);

protected:
	void onContextAttached() override;
	void onContextVariableChanged(const QString& name, const QVariant& value) override;
	void onGlobalTextFontChanged(int fontSize, const QString& fontFamily, bool initial) override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};

/// Метаданные типа: путь к файлу; он же — подсказка вкладки.
class PagedTextDocumentMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override;
	/// Путь к файлу и содержимое документа данных: без них редактор не
	/// восстановит ни файл, ни виртуальный текст.
	QStringList restoreVariables() const override;
};
