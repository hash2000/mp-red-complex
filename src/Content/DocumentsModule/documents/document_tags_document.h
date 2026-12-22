#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class DocumentTagsWidget;
class IDocumentTags;

/// Документ «Теги документов»: выбирает класс документа и редактирует его
/// набор тегов в базе `documents`.
///
/// Выбранный класс хранится в переменной контекста `class`, поэтому общий
/// механизм восстановления открывает документ на том же классе. Изменения
/// сохраняются кнопкой «Сохранить» (и при завершении приложения).
class DocumentTagsDocument final : public DocumentWidget {
	Q_OBJECT
public:
	static const QString& xtype();
	static const QString& className();

	explicit DocumentTagsDocument(QWidget* parent = nullptr);
	~DocumentTagsDocument() override;

	DocumentTagsWidget* widget() const;

	void refresh() override;
	bool save() override;
	bool maybeClose() override;
	QWidget* createPropertiesEditor(QWidget* parent) override;

protected:
	void onContextAttached() override;
	void onContextVariableChanged(const QString& name, const QVariant& value) override;

private:
	void loadTypes();
	void selectClassByContext(const QString& className);
	void printMessage(const QString& message, bool error);

	struct Private;
	std::unique_ptr<Private> d;
};
