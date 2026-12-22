#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class RecentFilesWidget;
class TextCacheService;

/// Документ «Недавние файлы»: таблица путей и названий, которую можно
/// править. Изменения записываются в таблицу `recent_files` базы
/// `text_editor` при сохранении документа.
class RecentFilesDocument final : public DocumentWidget {
	Q_OBJECT
public:
	explicit RecentFilesDocument(QWidget* parent = nullptr);
	~RecentFilesDocument() override;

	RecentFilesWidget* widget() const;

	void refresh() override;
	bool save() override;
	bool maybeClose() override;
	QWidget* createPropertiesEditor(QWidget* parent) override;

protected:
	void onContextAttached() override;

private:
	void loadFromCache();
	void printMessage(const QString& message, bool error);

	struct Private;
	std::unique_ptr<Private> d;
};
