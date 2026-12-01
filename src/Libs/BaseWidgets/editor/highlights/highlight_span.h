#pragma once
#include <QTextCharFormat>

#include <functional>

/// Фрагмент подсветки строки: границы в символах и стиль.
///
/// Стиль — указатель на формат из темы: подсветка не копирует
/// QTextCharFormat на каждый фрагмент, поэтому работает одинаково дешево
/// и для строки в редакторе, и для одного сообщения в списке чата.
struct HighlightSpan {
	int start = 0;
	int length = 0;
	const QTextCharFormat* format = nullptr;
};

/// Приёмник фрагментов. Обработчики отдают фрагменты через visitor и не
/// собирают промежуточные векторы.
using HighlightSpanVisitor = std::function<void(const HighlightSpan&)>;
