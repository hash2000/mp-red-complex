#include "Libs/Diag/log/log_redactor.h"

#include <QDir>
#include <QMutexLocker>

LogRedactor::LogRedactor()
	: rules(defaultRules()) {
}

void LogRedactor::setEnabled(bool enabled) {
	QMutexLocker locker(&mutex);
	this->enabled = enabled;
}

bool LogRedactor::isEnabled() const {
	QMutexLocker locker(&mutex);
	return enabled;
}

void LogRedactor::addRule(const QRegularExpression& pattern, const QString& replacement) {
	if (!pattern.isValid()) {
		return;
	}

	QMutexLocker locker(&mutex);
	rules.append({ pattern, replacement });
}

QString LogRedactor::redact(const QString& text) const {
	if (text.isEmpty()) {
		return text;
	}

	QString result = text;
	{
		QMutexLocker locker(&mutex);
		if (!enabled) {
			return text;
		}

		for (const auto& rule : rules) {
			result.replace(rule.pattern, rule.replacement);
		}
	}

	if (result.size() > kMaxTextLength) {
		result = result.left(kMaxTextLength) + QStringLiteral("… [запись обрезана]");
	}

	return result;
}

QVector<LogRedactor::Rule> LogRedactor::defaultRules() {
	QVector<Rule> rules;

	// Домашний каталог целиком — до правила для C:\Users, иначе имя
	// пользователя вырежется раньше и путь перестанет совпадать.
	const auto home = QDir::homePath();
	if (home.size() > 1) {
		rules.append({
			QRegularExpression(QRegularExpression::escape(home),
				QRegularExpression::CaseInsensitiveOption),
			QStringLiteral("~") });
	}

	// C:\Users\<имя>, C:/Users/<имя>
	rules.append({
		QRegularExpression(QStringLiteral(R"(([A-Za-z]:)[\\/]+Users[\\/]+[^\\/\s"']+)"),
			QRegularExpression::CaseInsensitiveOption),
		QStringLiteral("\\1:/Users/<user>") });

	// /home/<имя> (Linux), /Users/<имя> (macOS)
	rules.append({
		QRegularExpression(QStringLiteral(R"((?:/home|/Users)/[^/\s"']+)")),
		QStringLiteral("/<home>/<user>") });

	// Почтовые адреса
	rules.append({
		QRegularExpression(QStringLiteral(R"([\w.+-]+@[\w-]+(?:\.[\w-]+)+)")),
		QStringLiteral("<email>") });

	// Заголовок Authorization: Bearer <токен> — до правила key=value, иначе
	// значение токена останется за пределами совпадения.
	rules.append({
		QRegularExpression(QStringLiteral(R"(\bbearer\s+[A-Za-z0-9._~+/=-]+)"),
			QRegularExpression::CaseInsensitiveOption),
		QStringLiteral("Bearer <token>") });

	// Секреты в виде key=value и key: value (токены, пароли, ключи API)
	rules.append({
		QRegularExpression(QStringLiteral(
			R"(\b(password|passwd|pwd|secret|token|api[_-]?key|authorization)\b\s*[=:]\s*\S+)"),
			QRegularExpression::CaseInsensitiveOption),
		QStringLiteral("\\1=<hidden>") });

	return rules;
}
