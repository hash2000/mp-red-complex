#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class DatabasesService;
class SystemRouterDatabasesWidget;

/// Документ «Управление базами маршрутизации» (синглтон).
///
/// Оборачивает `SystemRouterDatabasesWidget`: список баз типа `system_router`,
/// создание, копирование и удаление. Документ не хранит собственного
/// состояния — источник истины находится в `DatabasesService`.
class SystemRouterDatabasesDocument final : public DocumentWidget {
	Q_OBJECT
public:
	explicit SystemRouterDatabasesDocument(DatabasesService* databases,
		QWidget* parent = nullptr);
	~SystemRouterDatabasesDocument() override;

	SystemRouterDatabasesWidget* widget() const;

	void refresh() override;
	bool save() override;

private:
	void printMessage(const QString& message, bool error);

	struct Private;
	std::unique_ptr<Private> d;
};
