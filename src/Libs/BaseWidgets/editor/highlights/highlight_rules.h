#pragma once
#include "Libs/BaseWidgets/editor/highlights/highlight_span.h"

#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QTextCharFormat>

#include <memory>
#include <vector>

class HighlightTheme;

/// Простое правило разбора строки.
///
/// Простые правила не знают о вложенных языках и о блоках, которые
/// появляются и исчезают динамически: это либо регулярное выражение
/// (`pattern`), либо пара маркеров `start`/`end` для многострочного
/// участка с одним стилем (комментарий, строка).
///
/// Правило хранит и исходные строки шаблонов: по ним редактор
/// пользовательских вариантов записывает файл обратно.
struct HighlightRule {
	enum class Kind {
		Pattern, ///< одно регулярное выражение
		Block,   ///< start/end: многострочный участок с одним стилем
	};

	Kind kind = Kind::Pattern;

	/// Исходный текст шаблонов.
	QString patternText;
	QString startText;
	QString endText;

	/// Имя группы стилей из темы (`comment`, `markdown.heading`).
	QString style;
	/// Имена опций регулярного выражения для обратной записи.
	QStringList options;

	QRegularExpression pattern;
	QRegularExpression start;
	QRegularExpression end;

	/// 0 — самый высокий приоритет, 100 — самый низкий.
	int priority = 0;
	/// Разрешено ли использовать правило как границу сворачиваемого блока.
	bool fold = false;

	/// Готовый формат из темы; nullptr — стиль не найден, правило пропускается.
	const QTextCharFormat* format = nullptr;

	bool isValid() const;
};

/// База простых правил языка.
///
/// Правила хранятся отдельно от темы: тема задаёт только цвета, а здесь
/// лежит разбор. После добавления правил вызывается resolveFormats(), и
/// подсветка строки уже не обращается к теме — только к готовым указателям
/// форматов.
class SimpleHighlightRules {
public:
	SimpleHighlightRules();
	~SimpleHighlightRules();

	/// Добавить правило. Невалидное правило (нет шаблона или он не
	/// компилируется) отклоняется.
	bool addRule(HighlightRule rule);
	void clear();

	/// Найти форматы стилей в теме. Вызывается после загрузки правил и
	/// после каждой смены темы.
	void resolveFormats(const HighlightTheme& theme, const QString& languageId);

	bool isEmpty() const;
	bool hasBlockRules() const;
	const std::vector<HighlightRule>& rules() const;

	/// Подсветить строку.
	///
	/// @param state состояние предыдущей строки: 0 — вне блочного правила,
	///        иначе номер открытого блочного правила плюс один.
	/// @return состояние следующей строки.
	int highlightLine(const QString& text, int state,
		const HighlightSpanVisitor& visitor) const;

private:
	class Private;
	std::unique_ptr<Private> d;
};
