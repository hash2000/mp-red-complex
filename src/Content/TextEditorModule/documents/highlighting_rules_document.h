#pragma once
#include "Libs/Engine/ui/doc_widget.h"

#include <memory>

class LanguageService;
class HighlightingRulesWidget;

/// Документ «Подсветка».
///
/// Редактирует правила подсветки: язык, расширения, mime-тип и простые
/// правила разбора. Сохранение пишет язык в базу данных `highlighting` и
/// сразу применяет его через LanguageService.
class HighlightingRulesDocument final : public DocumentWidget {
	Q_OBJECT
public:
	explicit HighlightingRulesDocument(LanguageService* languages, QWidget* parent = nullptr);
	~HighlightingRulesDocument() override;

	HighlightingRulesWidget* widget() const;

	void refresh() override;
	bool save() override;

private:
	void printMessage(const QString& message, bool error);

	struct Private;
	std::unique_ptr<Private> d;
};
