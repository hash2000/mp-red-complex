#pragma once
#include <QMutex>
#include <QRegularExpression>
#include <QString>
#include <QVector>

/// Обезличивание текста записи перед записью в журнал и отправкой отчёта.
/// По умолчанию прячет домашние каталоги пользователя, почтовые адреса и
/// значения секретов; содержимое документов в журнал попадать не должно и
/// правилами не покрывается — это ответственность вызывающей стороны.
class LogRedactor {
public:
	LogRedactor();
	LogRedactor(const LogRedactor&) = delete;
	LogRedactor& operator=(const LogRedactor&) = delete;

	void setEnabled(bool enabled);
	bool isEnabled() const;

	/// Дополнительное правило: регулярное выражение и строка замены
	/// (поддерживаются ссылки \1..\9).
	void addRule(const QRegularExpression& pattern, const QString& replacement);

	/// Обезличенный текст; слишком длинный текст обрезается.
	QString redact(const QString& text) const;

	/// Предел длины записи: защищает память и размер отчёта.
	static constexpr int kMaxTextLength = 32 * 1024;

private:
	struct Rule {
		QRegularExpression pattern;
		QString replacement;
	};

	static QVector<Rule> defaultRules();

	mutable QMutex mutex;
	bool enabled = true;
	QVector<Rule> rules;
};
