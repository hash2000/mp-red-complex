#include "Content/TextEditorModule/data_providers/language_db_provider.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QDebug>

namespace {

void assignError(QString* error, const QString& message) {
	if (error) {
		*error = message;
	}
}

QStringList splitExtensions(const QString& value) {
	QStringList extensions;
	for (const auto& part : value.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
		const auto extension = part.trimmed();
		if (!extension.isEmpty()) {
			extensions << extension;
		}
	}
	return extensions;
}

} // namespace

class LanguageDbProvider::Private {
public:
	explicit Private(DatabasesService* databases) : databases(databases) {}

	DatabasesService* databases = nullptr;

	SQLiteConnection* connection(QString* error) const {
		if (!databases) {
			assignError(error, QStringLiteral("DatabasesService недоступен"));
			return nullptr;
		}

		if (!databases->databaseType(LanguageDbProvider::databaseType())) {
			assignError(error, QStringLiteral("Тип базы данных «%1» не объявлен")
				.arg(LanguageDbProvider::databaseType()));
			return nullptr;
		}

		auto* db = databases->connection(LanguageDbProvider::databaseType());
		if (!db) {
			assignError(error, QStringLiteral("Не удалось открыть базу данных подсветки"));
		}
		return db;
	}
};

LanguageDbProvider::LanguageDbProvider(DatabasesService* databases)
	: d(std::make_unique<Private>(databases)) {
}

LanguageDbProvider::~LanguageDbProvider() = default;

QString LanguageDbProvider::databaseType() {
	// Историческое имя типа — `highlighting`; теперь это правила частей
	// текста (языки и блоки start/end), поэтому база называется text_chunks.
	return QStringLiteral("text_chunks");
}

QString LanguageDbProvider::handlerForLanguage(const QString& id) {
	if (id == QLatin1String("markdown")) {
		return QStringLiteral("markdown");
	}

	if (id == QLatin1String("html")) {
		return QStringLiteral("html");
	}

	return QStringLiteral("simple");
}

bool LanguageDbProvider::isAvailable() const {
	return d->connection(nullptr) != nullptr;
}

bool LanguageDbProvider::loadLanguages(QList<HighlightLanguageSpec>& languages,
	QString* error) {
	languages.clear();

	auto* db = d->connection(error);
	if (!db) {
		return false;
	}

	auto reader = db->prepare(QStringLiteral(
		"SELECT id, name, mime, icon, extensions FROM languages ORDER BY name"));
	if (!reader) {
		assignError(error, QStringLiteral("Не удалось прочитать языки: %1")
			.arg(db->lastError()));
		return false;
	}

	while (reader->next()) {
		HighlightLanguageSpec spec;
		spec.id = reader->value(QStringLiteral("id")).toString().trimmed().toLower();
		if (spec.id.isEmpty()) {
			continue;
		}

		spec.name = reader->value(QStringLiteral("name")).toString();
		spec.mimeType = reader->value(QStringLiteral("mime")).toString();
		spec.icon = reader->isNull(QStringLiteral("icon"))
			? QString() : reader->value(QStringLiteral("icon")).toString();
		spec.extensions = splitExtensions(
			reader->value(QStringLiteral("extensions")).toString());
		spec.handler = handlerForLanguage(spec.id);

		auto rules = db->prepare(QStringLiteral(
			"SELECT pattern, end_pattern, style, priority FROM rules "
			"WHERE language_id = :language_id ORDER BY rowid"));
		if (!rules) {
			assignError(error, QStringLiteral("Не удалось прочитать правила языка «%1»: %2")
				.arg(spec.id, db->lastError()));
			return false;
		}

		rules->bindValue(QStringLiteral(":language_id"), spec.id);
		while (rules->next()) {
			HighlightRuleSpec rule;
			rule.pattern = rules->value(QStringLiteral("pattern")).toString();
			rule.end = rules->isNull(QStringLiteral("end_pattern"))
				? QString() : rules->value(QStringLiteral("end_pattern")).toString();
			rule.style = rules->value(QStringLiteral("style")).toString();
			rule.priority = rules->value(QStringLiteral("priority")).toInt();

			if (rule.end.isEmpty()) {
				rule.kind = QStringLiteral("pattern");
				rule.start.clear();
			}
			else {
				rule.kind = QStringLiteral("block");
				rule.start = rule.pattern;
			}

			spec.rules.append(rule);
		}

		languages.append(spec);
	}

	return true;
}

bool LanguageDbProvider::saveLanguage(const HighlightLanguageSpec& language, QString* error) {
	auto* db = d->connection(error);
	if (!db) {
		return false;
	}

	const bool ownTransaction = !db->inTransaction();
	if (ownTransaction && !db->beginTransaction()) {
		assignError(error, QStringLiteral("Не удалось начать транзакцию: %1")
			.arg(db->lastError()));
		return false;
	}

	auto rollback = [db, ownTransaction] {
		if (ownTransaction) {
			db->rollback();
		}
	};

	auto languageStatement = db->prepare(QStringLiteral(
		"INSERT INTO languages (id, name, mime, icon, extensions) "
		"VALUES (:id, :name, :mime, :icon, :extensions) "
		"ON CONFLICT(id) DO UPDATE SET name = excluded.name, mime = excluded.mime, "
		"icon = excluded.icon, extensions = excluded.extensions"));
	if (!languageStatement) {
		rollback();
		assignError(error, QStringLiteral("Не удалось записать язык: %1").arg(db->lastError()));
		return false;
	}

	languageStatement->bindValue(QStringLiteral(":id"), language.id);
	languageStatement->bindValue(QStringLiteral(":name"), language.name);
	languageStatement->bindValue(QStringLiteral(":mime"), language.mimeType);
	languageStatement->bindValue(QStringLiteral(":icon"),
		language.icon.isEmpty() ? QVariant() : QVariant(language.icon));
	languageStatement->bindValue(QStringLiteral(":extensions"),
		language.extensions.join(QLatin1Char(',')));
	if (!languageStatement->exec()) {
		rollback();
		assignError(error, QStringLiteral("Не удалось записать язык: %1").arg(db->lastError()));
		return false;
	}

	auto removeStatement = db->prepare(QStringLiteral(
		"DELETE FROM rules WHERE language_id = :language_id"));
	if (!removeStatement) {
		rollback();
		assignError(error, QStringLiteral("Не удалось удалить прежние правила: %1")
			.arg(db->lastError()));
		return false;
	}

	removeStatement->bindValue(QStringLiteral(":language_id"), language.id);
	if (!removeStatement->exec()) {
		rollback();
		assignError(error, QStringLiteral("Не удалось удалить прежние правила: %1")
			.arg(db->lastError()));
		return false;
	}

	for (const auto& rule : language.rules) {
		auto statement = db->prepare(QStringLiteral(
			"INSERT INTO rules (language_id, pattern, end_pattern, style, priority) "
			"VALUES (:language_id, :pattern, :end_pattern, :style, :priority)"));
		if (!statement) {
			rollback();
			assignError(error, QStringLiteral("Не удалось записать правило: %1")
				.arg(db->lastError()));
			return false;
		}

		const bool block = rule.kind == QLatin1String("block");
		statement->bindValue(QStringLiteral(":language_id"), language.id);
		statement->bindValue(QStringLiteral(":pattern"),
			block ? rule.start : rule.pattern);
		statement->bindValue(QStringLiteral(":end_pattern"),
			block && !rule.end.isEmpty() ? QVariant(rule.end) : QVariant());
		statement->bindValue(QStringLiteral(":style"), rule.style);
		statement->bindValue(QStringLiteral(":priority"), rule.priority);
		if (!statement->exec()) {
			rollback();
			assignError(error, QStringLiteral("Не удалось записать правило: %1")
				.arg(db->lastError()));
			return false;
		}
	}

	if (ownTransaction && !db->commit()) {
		rollback();
		assignError(error, QStringLiteral("Не удалось сохранить язык: %1").arg(db->lastError()));
		return false;
	}

	return true;
}

bool LanguageDbProvider::removeLanguage(const QString& id, QString* error) {
	auto* db = d->connection(error);
	if (!db) {
		return false;
	}

	const bool ownTransaction = !db->inTransaction();
	if (ownTransaction && !db->beginTransaction()) {
		assignError(error, QStringLiteral("Не удалось начать транзакцию: %1")
			.arg(db->lastError()));
		return false;
	}

	auto rollback = [db, ownTransaction] {
		if (ownTransaction) {
			db->rollback();
		}
	};

	auto removeRules = db->prepare(QStringLiteral(
		"DELETE FROM rules WHERE language_id = :language_id"));
	if (!removeRules) {
		rollback();
		assignError(error, QStringLiteral("Не удалось удалить правила языка: %1")
			.arg(db->lastError()));
		return false;
	}

	removeRules->bindValue(QStringLiteral(":language_id"), id);
	if (!removeRules->exec()) {
		rollback();
		assignError(error, QStringLiteral("Не удалось удалить правила языка: %1")
			.arg(db->lastError()));
		return false;
	}

	auto removeLanguage = db->prepare(QStringLiteral(
		"DELETE FROM languages WHERE id = :id"));
	if (!removeLanguage) {
		rollback();
		assignError(error, QStringLiteral("Не удалось удалить язык: %1")
			.arg(db->lastError()));
		return false;
	}

	removeLanguage->bindValue(QStringLiteral(":id"), id);
	if (!removeLanguage->exec()) {
		rollback();
		assignError(error, QStringLiteral("Не удалось удалить язык: %1")
			.arg(db->lastError()));
		return false;
	}

	if (ownTransaction && !db->commit()) {
		rollback();
		assignError(error, QStringLiteral("Не удалось удалить язык: %1")
			.arg(db->lastError()));
		return false;
	}

	return true;
}
