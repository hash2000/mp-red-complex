#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class DiagnosticsService;
class DiagnosticsWidget;

/// Документ «Диагностика».
///
/// Оборачивает `DiagnosticsWidget`: виджет показывает состояние и выполняет
/// сборку архива, документ связывает его с контекстом (подсказка вкладки —
/// каталог журнала) и выводит сообщения в консоль.
class DiagnosticsDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit DiagnosticsDocument(DiagnosticsService* service, QWidget* parent = nullptr);
	~DiagnosticsDocument() override;

	DiagnosticsWidget* widget() const;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
