#pragma once
#include "Libs/Engine/ui/doc_widget.h"

#include <memory>

class LanguageService;
class HighlightingRulesWidget;

/// Документ «Пользовательская подсветка».
///
/// Редактирует пользовательские варианты подсветки: язык, расширения,
/// mime-тип и простые правила разбора. Сохранение пишет файл в
/// `highlighting/users` профиля и сразу применяет его через LanguageService,
/// не меняя эталонную конфигурацию.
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
