#pragma once
#include "Libs/BaseWidgets/editor/highlights/highlight_handler.h"

class SimpleHighlightRules;

/// Обработчик, который применяет базу простых правил языка.
///
/// Используется языками без собственной логики: правила `pattern` и
/// `start`/`end` берутся из `SimpleHighlightRules`, состояние блочных
/// правил хранится в целом числе строки.
class SimpleRuleHighlightHandler final : public IHighlightHandler {
public:
	explicit SimpleRuleHighlightHandler(const SimpleHighlightRules* rules);
	~SimpleRuleHighlightHandler() override;

	bool hasState() const override;
	int highlightLine(const QString& text, int state,
		const HighlightSpanVisitor& visitor) const override;

private:
	const SimpleHighlightRules* rules = nullptr;
};
