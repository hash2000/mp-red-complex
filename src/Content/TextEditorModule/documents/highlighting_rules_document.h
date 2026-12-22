#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class LanguageService;
class HighlightingRulesWidget;

/// Документ «Правила частей текста» (xtype `text-chunks`).
///
/// Редактирует правила поиска частей текста: язык, расширения, mime-тип и
/// простые правила разбора (pattern или блок start/end). Сохранение пишет
/// язык в базу данных `text_chunks` и сразу применяет его через
/// LanguageService.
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
