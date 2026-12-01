#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/languages/i_language_definition_provider.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_rules.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_theme.h"
#include "Libs/BaseWidgets/editor/highlights/handlers/html_highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/handlers/markdown_highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/handlers/simple_rule_highlight_handler.h"
#include "Libs/Resources/resources.h"

#include <yaml-cpp/yaml.h>

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QRegularExpression>

#include <map>
#include <vector>

namespace {

const QString kDefaultThemeStyleFile = QStringLiteral("highlighting.yaml");
const QString kLanguagesSubdirectory = QStringLiteral("languages");
const QString kUsersSubdirectory = QStringLiteral("users");

/// Разобранный файл языка вместе с его происхождением.
struct ParsedLanguage {
	HighlightLanguageSpec spec;
	bool user = false;
	QString path;
};

QString nodeText(const YAML::Node& node, const char* key, const QString& fallback = QString()) {
	const auto value = node[key];
	if (!value || !value.IsScalar()) {
		return fallback;
	}

	return QString::fromStdString(value.Scalar());
}

bool nodeBool(const YAML::Node& node, const char* key, bool fallback = false) {
	const auto value = node[key];
	if (!value || !value.IsScalar()) {
		return fallback;
	}

	try {
		return value.as<bool>();
	}
	catch (const std::exception&) {
		return fallback;
	}
}

int nodeInt(const YAML::Node& node, const char* key, int fallback = 0) {
	const auto value = node[key];
	if (!value || !value.IsScalar()) {
		return fallback;
	}

	try {
		return value.as<int>();
	}
	catch (const std::exception&) {
		return fallback;
	}
}

QStringList nodeStrings(const YAML::Node& node) {
	QStringList result;
	if (!node || !node.IsSequence()) {
		return result;
	}

	for (const auto& item : node) {
		if (item.IsScalar()) {
			result << QString::fromStdString(item.Scalar());
		}
	}

	return result;
}

QRegularExpression::PatternOptions parseOptions(const QStringList& names) {
	QRegularExpression::PatternOptions options;
	for (const auto& rawName : names) {
		const auto name = rawName.trimmed().toLower();
		if (name == QLatin1String("caseinsensitive")) {
			options |= QRegularExpression::CaseInsensitiveOption;
		}
		else if (name == QLatin1String("multiline")) {
			options |= QRegularExpression::MultilineOption;
		}
		else if (name == QLatin1String("dotmatcheseverything")) {
			options |= QRegularExpression::DotMatchesEverythingOption;
		}
		else if (name == QLatin1String("extended")) {
			options |= QRegularExpression::ExtendedPatternSyntaxOption;
		}
		else if (name == QLatin1String("invertedgreediness")) {
			options |= QRegularExpression::InvertedGreedinessOption;
		}
		else if (name == QLatin1String("useunicodeproperties")) {
			options |= QRegularExpression::UseUnicodePropertiesOption;
		}
		else {
			qWarning() << "LanguageService: unknown regex option:" << rawName;
		}
	}

	return options;
}

QStringList formatOptions(const QRegularExpression::PatternOptions options) {
	QStringList names;
	if (options.testFlag(QRegularExpression::CaseInsensitiveOption)) {
		names << QStringLiteral("caseInsensitive");
	}
	if (options.testFlag(QRegularExpression::MultilineOption)) {
		names << QStringLiteral("multiline");
	}
	if (options.testFlag(QRegularExpression::DotMatchesEverythingOption)) {
		names << QStringLiteral("dotMatchesEverything");
	}
	if (options.testFlag(QRegularExpression::ExtendedPatternSyntaxOption)) {
		names << QStringLiteral("extended");
	}
	if (options.testFlag(QRegularExpression::InvertedGreedinessOption)) {
		names << QStringLiteral("invertedGreediness");
	}
	if (options.testFlag(QRegularExpression::UseUnicodePropertiesOption)) {
		names << QStringLiteral("useUnicodeProperties");
	}

	return names;
}

QString normalizedExtension(const QString& extension) {
	auto value = extension.trimmed().toLower();
	if (value.isEmpty()) {
		return value;
	}

	if (!value.startsWith(QLatin1Char('.'))) {
		value.prepend(QLatin1Char('.'));
	}

	return value;
}

bool isValidLanguageId(const QString& id) {
	static const QRegularExpression pattern(
		QStringLiteral(R"(^[a-z0-9][a-z0-9._-]*$)"));
	return pattern.match(id).hasMatch();
}

/// Проверяет регулярное выражение и возвращает текст ошибки.
QString validatePattern(const QString& pattern, bool required) {
	if (pattern.isEmpty()) {
		return required ? QStringLiteral("Пустой шаблон правила") : QString();
	}

	const QRegularExpression expression(pattern);
	if (!expression.isValid()) {
		return QStringLiteral("Неверное выражение «%1»: %2")
			.arg(pattern, expression.errorString());
	}

	return {};
}

bool parseRule(const YAML::Node& node, HighlightRuleSpec& rule, QString* error) {
	const auto pattern = nodeText(node, "pattern");
	const auto start = nodeText(node, "start");
	const auto end = nodeText(node, "end");

	if (!pattern.isEmpty()) {
		rule.kind = QStringLiteral("pattern");
		rule.pattern = pattern;
	}
	else if (!start.isEmpty() || !end.isEmpty()) {
		rule.kind = QStringLiteral("block");
		rule.start = start;
		rule.end = end;
	}
	else {
		if (error) {
			*error = QStringLiteral("Правило без pattern или start/end");
		}
		return false;
	}

	rule.style = nodeText(node, "style");
	rule.priority = nodeInt(node, "priority");
	rule.options = nodeStrings(node["options"]);
	return true;
}

/// Читает файл языка. Ошибки разбора записываются в error.
bool parseLanguageFile(const QString& path, ParsedLanguage& parsed, QString* error) {
	YAML::Node root;
	try {
		root = YAML::LoadFile(path.toStdString());
	}
	catch (const std::exception& ex) {
		if (error) {
			*error = QStringLiteral("Не удалось прочитать %1: %2")
				.arg(path, QString::fromUtf8(ex.what()));
		}
		return false;
	}

	const auto language = root["language"];
	if (!language || !language.IsMap()) {
		if (error) {
			*error = QStringLiteral("В файле %1 нет блока language").arg(path);
		}
		return false;
	}

	auto& spec = parsed.spec;
	spec.id = nodeText(language, "id").trimmed();
	if (spec.id.isEmpty()) {
		spec.id = QFileInfo(path).completeBaseName().toLower();
	}

	spec.name = nodeText(language, "name");
	if (spec.name.isEmpty()) {
		spec.name = spec.id;
	}

	auto mimeTypes = nodeStrings(language["mimeTypes"]);
	const auto mimeType = nodeText(language, "mimeType");
	if (!mimeType.isEmpty()) {
		mimeTypes.prepend(mimeType);
	}
	mimeTypes.removeDuplicates();
	spec.mimeType = mimeTypes.value(0);

	for (const auto& extension : nodeStrings(language["extensions"])) {
		const auto normalized = normalizedExtension(extension);
		if (!normalized.isEmpty()) {
			spec.extensions << normalized;
		}
	}
	spec.extensions.removeDuplicates();

	spec.icon = nodeText(language, "icon");
	spec.handler = nodeText(language, "handler", QStringLiteral("simple")).toLower();

	const auto rules = root["rules"];
	if (rules && rules.IsSequence()) {
		for (const auto& node : rules) {
			HighlightRuleSpec rule;
			QString ruleError;
			if (!parseRule(node, rule, &ruleError)) {
				qWarning() << "LanguageService:" << ruleError << "in" << path;
				continue;
			}

			if (rule.style.isEmpty()) {
				qWarning() << "LanguageService: rule without style in" << path;
				continue;
			}

			const auto compiled = rule.kind == QLatin1String("pattern")
				? validatePattern(rule.pattern, true)
				: validatePattern(rule.start, true) + validatePattern(rule.end, true);
			if (!compiled.isEmpty()) {
				qWarning() << "LanguageService:" << compiled << "in" << path;
				continue;
			}

			spec.rules.append(rule);
		}
	}

	if (spec.id.isEmpty()) {
		if (error) {
			*error = QStringLiteral("В файле %1 не задан идентификатор языка").arg(path);
		}
		return false;
	}

	return true;
}

/// Создаёт базу простых правил по описанию. Ошибки компиляции шаблонов
/// попадают в error.
std::shared_ptr<SimpleHighlightRules> buildRules(const HighlightLanguageSpec& spec,
	QString* error) {
	auto rules = std::make_shared<SimpleHighlightRules>();
	for (const auto& source : spec.rules) {
		HighlightRule rule;
		rule.kind = source.kind == QLatin1String("block")
			? HighlightRule::Kind::Block : HighlightRule::Kind::Pattern;
		rule.style = source.style;
		rule.priority = source.priority;
		rule.options = source.options;
		rule.patternText = source.pattern;
		rule.startText = source.start;
		rule.endText = source.end;

		const auto options = parseOptions(source.options);
		if (rule.kind == HighlightRule::Kind::Pattern) {
			rule.pattern = QRegularExpression(source.pattern, options);
		}
		else {
			rule.start = QRegularExpression(source.start, options);
			rule.end = QRegularExpression(source.end, options);
		}

		if (!rule.isValid()) {
			if (error) {
				*error = QStringLiteral("Неверное правило «%1»")
					.arg(source.pattern.isEmpty() ? source.start : source.pattern);
			}
			return nullptr;
		}

		rules->addRule(std::move(rule));
	}

	return rules;
}

/// Записывает описание языка в YAML-файл.
bool writeLanguageFile(const QString& path, const HighlightLanguageSpec& spec, QString* error) {
	YAML::Emitter emitter;
	emitter << YAML::BeginMap;

	emitter << YAML::Key << "language" << YAML::Value << YAML::BeginMap;
	emitter << YAML::Key << "id" << YAML::Value << spec.id.toStdString();
	emitter << YAML::Key << "name" << YAML::Value << spec.name.toStdString();
	emitter << YAML::Key << "mimeType" << YAML::Value << spec.mimeType.toStdString();
	emitter << YAML::Key << "extensions" << YAML::Value << YAML::BeginSeq;
	for (const auto& extension : spec.extensions) {
		emitter << extension.toStdString();
	}
	emitter << YAML::EndSeq << YAML::Key << "handler" << YAML::Value
		<< spec.handler.toStdString();
	if (!spec.icon.isEmpty()) {
		emitter << YAML::Key << "icon" << YAML::Value << spec.icon.toStdString();
	}
	emitter << YAML::EndMap;

	emitter << YAML::Key << "rules" << YAML::Value << YAML::BeginSeq;
	for (const auto& rule : spec.rules) {
		emitter << YAML::BeginMap;
		if (rule.kind == QLatin1String("block")) {
			emitter << YAML::Key << "start" << YAML::Value << rule.start.toStdString();
			emitter << YAML::Key << "end" << YAML::Value << rule.end.toStdString();
		}
		else {
			emitter << YAML::Key << "pattern" << YAML::Value << rule.pattern.toStdString();
		}
		emitter << YAML::Key << "style" << YAML::Value << rule.style.toStdString();
		emitter << YAML::Key << "priority" << YAML::Value << rule.priority;
		if (!rule.options.isEmpty()) {
			emitter << YAML::Key << "options" << YAML::Value << YAML::BeginSeq;
			for (const auto& option : rule.options) {
				emitter << option.toStdString();
			}
			emitter << YAML::EndSeq;
		}
		emitter << YAML::EndMap;
	}
	emitter << YAML::EndSeq;

	emitter << YAML::EndMap;
	if (!emitter.good()) {
		if (error) {
			*error = QStringLiteral("Не удалось сформировать YAML");
		}
		return false;
	}

	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
		if (error) {
			*error = QStringLiteral("Не удалось открыть %1: %2").arg(path, file.errorString());
		}
		return false;
	}

	file.write(emitter.c_str());
	file.write("\n");
	file.close();
	return true;
}

} // namespace

class LanguageService::Private {
public:
	Private(LanguageService* parent) : q(parent) {}
	LanguageService* q;

	Resources* resources = nullptr;
	HighlightTheme theme;
	QString languagesDirectory;
	QString usersDirectory;

	/// Источник правил (база данных). nullptr — файлы конфигурации.
	std::unique_ptr<ILanguageDefinitionProvider> provider;
	/// true — языки прочитаны из provider, false — из файлов.
	bool usingProvider = false;

	/// Все языки: владелец объектов.
	std::vector<std::unique_ptr<HighlightLanguage>> owned;
	/// Удалённые языки: указатели на них остаются действительными, пока
	/// открыты документы, которые их используют.
	std::vector<std::unique_ptr<HighlightLanguage>> retired;

	std::map<QString, HighlightLanguage*> byId;
	std::map<QString, HighlightLanguage*> byExtension;
	std::map<QString, HighlightLanguage*> byMimeType;
	std::map<QString, ParsedLanguage> parsed;

	QString resolveLanguagesDirectory() const;
	/// Эталонная конфигурация приложения (может отсутствовать).
	QString referenceConfigurations() const;
	std::shared_ptr<IHighlightHandler> createHandler(const HighlightLanguageSpec& spec,
		const std::shared_ptr<SimpleHighlightRules>& rules) const;
	void rebuildIndexes();
};

QString LanguageService::Private::referenceConfigurations() const {
	if (!resources) {
		return { };
	}

	if (const auto directory = resources->Directories.get(QStringLiteral("path.configurations"))) {
		return directory->absolutePath();
	}

	return { };
}

QString LanguageService::Private::resolveLanguagesDirectory() const {
	if (!resources) {
		return { };
	}

	if (const auto directory = resources->Directories.get(QStringLiteral("path.highlighting"))) {
		return directory->absolutePath();
	}

	if (const auto profile = resources->Directories.get(QStringLiteral("path.profile"))) {
		return profile->filePath(QStringLiteral("highlighting"));
	}

	return { };
}

std::shared_ptr<IHighlightHandler> LanguageService::Private::createHandler(
	const HighlightLanguageSpec& spec,
	const std::shared_ptr<SimpleHighlightRules>& rules) const {
	if (spec.handler == QLatin1String("markdown")) {
		return std::make_shared<MarkdownHighlightHandler>(theme, *rules);
	}

	if (spec.handler == QLatin1String("html")) {
		return std::make_shared<HtmlHighlightHandler>(theme, *rules);
	}

	if (!spec.handler.isEmpty() && spec.handler != QLatin1String("simple")) {
		qWarning() << "LanguageService: unknown handler" << spec.handler
			<< "for language" << spec.id << "— используется simple";
	}

	return std::make_shared<SimpleRuleHighlightHandler>(rules.get());
}

void LanguageService::Private::rebuildIndexes() {
	byId.clear();
	byExtension.clear();
	byMimeType.clear();

	for (const auto& entry : owned) {
		HighlightLanguage* language = entry.get();
		byId[language->info.id] = language;

		for (const auto& extension : language->info.extensions) {
			byExtension[normalizedExtension(extension)] = language;
		}

		for (const auto& mimeType : language->info.mimeTypes) {
			byMimeType[mimeType.toLower()] = language;
		}
	}
}

LanguageService::LanguageService(Resources* resources)
	: d(std::make_unique<Private>(this)) {
	d->resources = resources;
	reload();
}

LanguageService::~LanguageService() = default;

void LanguageService::setDefinitionProvider(
	std::unique_ptr<ILanguageDefinitionProvider> provider) {
	d->provider = std::move(provider);
	reload();
}

bool LanguageService::usesDefinitionProvider() const {
	return d->usingProvider;
}

bool LanguageService::reload() {
	if (!d->resources) {
		return false;
	}

	const auto themeDirectory = d->resources->Directories.get(QStringLiteral("path.theme"));
	const auto themeName = themeDirectory
		? QFileInfo(themeDirectory->absolutePath()).fileName() : QString();

	// Сначала стили эталонной конфигурации (они есть даже у профиля от
	// предыдущей версии), затем стили профиля — они важнее и дополняют
	// эталонные.
	bool themeLoaded = false;
	const auto reference = d->referenceConfigurations();
	if (!themeName.isEmpty() && !reference.isEmpty()) {
		const auto referenceTheme = QDir(reference)
			.filePath(QStringLiteral("assets/themes/") + themeName);
		if (QFileInfo::exists(QDir(referenceTheme).filePath(QStringLiteral("highlighting.yaml")))) {
			themeLoaded = d->theme.load(referenceTheme);
		}
	}

	if (themeDirectory) {
		const QDir profileTheme(themeDirectory->absolutePath());
		const auto profileStyles = profileTheme.filePath(QStringLiteral("highlighting.yaml"));
		const auto profileExtra = profileTheme.filePath(QStringLiteral("highlighting"));
		const bool hasProfileStyles = QFileInfo::exists(profileStyles)
			|| !QDir(profileExtra).entryList({ QStringLiteral("*.yaml") }, QDir::Files).isEmpty();

		if (themeLoaded && hasProfileStyles) {
			d->theme.merge(profileTheme.absolutePath());
		}
		else if (!themeLoaded) {
			themeLoaded = d->theme.load(profileTheme.absolutePath());
		}

		if (!themeLoaded) {
			qWarning() << "LanguageService: no highlighting styles for theme" << themeName;
		}
	}
	else {
		qWarning() << "LanguageService: path.theme is not configured";
	}

	d->languagesDirectory = d->resolveLanguagesDirectory();
	d->usersDirectory = d->languagesDirectory.isEmpty()
		? QString() : QDir(d->languagesDirectory).filePath(kUsersSubdirectory);

	d->parsed.clear();
	d->usingProvider = false;

	// Основной источник — база данных. Если её нет (старый профиль, ошибка
	// миграции), читаем YAML: подсветка должна продолжать работать.
	if (d->provider) {
		QList<HighlightLanguageSpec> specs;
		QString error;
		if (d->provider->isAvailable()
			&& d->provider->loadLanguages(specs, &error) && !specs.isEmpty()) {
			const int loadedCount = static_cast<int>(specs.size());
			for (auto& spec : specs) {
				ParsedLanguage parsed;
				parsed.spec = std::move(spec);
				parsed.user = true;
				d->parsed[parsed.spec.id] = std::move(parsed);
			}
			d->usingProvider = true;
			qDebug() << "LanguageService: loaded" << loadedCount
				<< "languages from database";
		}
		else if (!error.isEmpty()) {
			qWarning() << "LanguageService: database languages are not loaded:" << error
				<< "— используются файлы конфигурации";
		}
	}

	if (!d->usingProvider) {
		auto readDirectory = [this](const QString& directory, bool user) {
			if (directory.isEmpty()) {
				return;
			}

			const QDir dir(directory);
			if (!dir.exists()) {
				if (user && !d->languagesDirectory.isEmpty()) {
					QDir().mkpath(directory);
				}
				return;
			}

			const auto files = dir.entryInfoList({ QStringLiteral("*.yaml") }, QDir::Files,
				QDir::Name);
			for (const auto& file : files) {
				ParsedLanguage parsed;
				parsed.user = user;
				parsed.path = file.absoluteFilePath();
				QString error;
				if (!parseLanguageFile(parsed.path, parsed, &error)) {
					qWarning() << "LanguageService:" << error;
					continue;
				}

				// Пользовательский вариант перекрывает встроенный с тем же id.
				d->parsed[parsed.spec.id] = parsed;
			}
		};

		// Сначала встроенные правила эталонной конфигурации: так работают и
		// языки, добавленные в новой версии приложения, хотя профиль ещё не
		// обновлён. Затем правила профиля (они важнее) и пользовательские.
		if (const auto reference = d->referenceConfigurations(); !reference.isEmpty()) {
			readDirectory(QDir(reference).filePath(QStringLiteral("highlighting/languages")),
				false);
		}

		readDirectory(d->languagesDirectory.isEmpty() ? QString()
			: QDir(d->languagesDirectory).filePath(kLanguagesSubdirectory), false);
		readDirectory(d->usersDirectory, true);
	}

	// Обновляем существующие объекты на месте: указатели на языки,
	// выданные редакторам, не должны стать недействительными.
	std::map<QString, HighlightLanguage*> updated;
	for (const auto& [id, parsed] : d->parsed) {
		const auto& spec = parsed.spec;

		HighlightLanguage* language = nullptr;
		auto existing = d->byId.find(id);
		if (existing != d->byId.end()) {
			language = existing->second;
		}
		else {
			auto created = std::make_unique<HighlightLanguage>();
			language = created.get();
			d->owned.push_back(std::move(created));
		}

		language->info.id = id;
		language->handlerId = spec.handler;
		language->info.name = spec.name;
		language->info.extensions = spec.extensions;
		language->info.mimeTypes = spec.mimeType.isEmpty()
			? QStringList() : QStringList{ spec.mimeType };
		language->info.mimeType = spec.mimeType;
		language->info.icon = spec.icon.isEmpty() ? QIcon() : QIcon(spec.icon);

		QString error;
		auto rules = buildRules(spec, &error);
		if (!rules) {
			qWarning() << "LanguageService: language" << id << "is skipped:" << error;
			continue;
		}

		rules->resolveFormats(d->theme, id);
		language->rules = rules;
		updated[id] = language;
	}

	// Языки, которых больше нет в конфигурации, уходят в отставку: указатели
	// на них могут ещё использоваться открытыми документами.
	std::vector<std::unique_ptr<HighlightLanguage>> remaining;
	for (auto& entry : d->owned) {
		if (d->parsed.find(entry->info.id) != d->parsed.end()) {
			remaining.push_back(std::move(entry));
		}
		else {
			d->retired.push_back(std::move(entry));
		}
	}
	d->owned.swap(remaining);

	// Обработчики создаются после обновления всех описаний: им нужен
	// резолвер вложенных языков по всему реестру.
	for (const auto& [id, language] : updated) {
		const auto& spec = d->parsed[id].spec;
		language->handler = d->createHandler(spec, language->rules);
		if (language->handler) {
			language->handler->setLanguageResolver(
				[this](const QString& nestedId) { return handler(nestedId); });
		}
	}

	d->rebuildIndexes();
	if (d->owned.empty()) {
		qWarning() << "LanguageService: no languages loaded; checked"
			<< QDir(d->languagesDirectory).filePath(kLanguagesSubdirectory)
			<< "and reference configuration" << d->referenceConfigurations();
	}

	qDebug() << "LanguageService: loaded" << d->owned.size() << "languages from"
		<< d->languagesDirectory;
	return true;
}

const HighlightTheme& LanguageService::theme() const {
	return d->theme;
}

const HighlightLanguage* LanguageService::language(const QString& idOrExtensionOrMime) const {
	const auto key = idOrExtensionOrMime.trimmed();
	if (key.isEmpty()) {
		return nullptr;
	}

	if (const auto it = d->byId.find(key.toLower()); it != d->byId.end()) {
		return it->second;
	}

	if (const auto byExtension = languageForExtension(key)) {
		return byExtension;
	}

	return languageForMimeType(key);
}

const HighlightLanguage* LanguageService::languageForFile(const QString& path) const {
	const QFileInfo info(path);

	auto extension = info.suffix().toLower();
	if (extension.isEmpty()) {
		const auto name = info.fileName().toLower();
		// Файлы вроде `.bashrc`: расширение — всё имя.
		if (name.startsWith(QLatin1Char('.'))) {
			extension = name;
		}
	}

	if (extension.isEmpty()) {
		return nullptr;
	}

	return languageForExtension(extension);
}

const HighlightLanguage* LanguageService::languageForMimeType(const QString& mimeType) const {
	const auto key = mimeType.trimmed().toLower();
	if (key.isEmpty()) {
		return nullptr;
	}

	if (const auto it = d->byMimeType.find(key); it != d->byMimeType.end()) {
		return it->second;
	}

	// `text/html; charset=utf-8` — сравниваем только сам тип.
	const auto plain = key.section(QLatin1Char(';'), 0, 0).trimmed();
	if (const auto it = d->byMimeType.find(plain); it != d->byMimeType.end()) {
		return it->second;
	}

	return nullptr;
}

const HighlightLanguage* LanguageService::languageForExtension(const QString& extension) const {
	const auto key = normalizedExtension(extension);
	if (key.isEmpty()) {
		return nullptr;
	}

	if (const auto it = d->byExtension.find(key); it != d->byExtension.end()) {
		return it->second;
	}

	return nullptr;
}

QList<const HighlightLanguage*> LanguageService::languages() const {
	QList<const HighlightLanguage*> result;
	result.reserve(static_cast<qsizetype>(d->owned.size()));
	for (const auto& entry : d->owned) {
		result.append(entry.get());
	}

	return result;
}

const IHighlightHandler* LanguageService::handler(const QString& languageId) const {
	if (const auto* language = this->language(languageId)) {
		return language->handler.get();
	}

	return nullptr;
}

QString LanguageService::languagesDirectory() const {
	return d->languagesDirectory;
}

QString LanguageService::userLanguagesDirectory() const {
	return d->usersDirectory;
}

std::optional<HighlightLanguageSpec> LanguageService::languageSpec(const QString& id) const {
	const auto it = d->parsed.find(id);
	if (it == d->parsed.end()) {
		return std::nullopt;
	}

	return it->second.spec;
}

bool LanguageService::isUserLanguage(const QString& id) const {
	if (d->usingProvider) {
		// В базе данных нет деления на встроенные и пользовательские языки:
		// все записи редактируются средствами приложения.
		return d->parsed.find(id) != d->parsed.end();
	}

	const auto it = d->parsed.find(id);
	return it != d->parsed.end() && it->second.user;
}

bool LanguageService::saveUserLanguage(const HighlightLanguageSpec& spec, QString* error) {
	auto fail = [error](const QString& message) {
		if (error) {
			*error = message;
		}
		return false;
	};

	const auto id = spec.id.trimmed().toLower();
	if (!isValidLanguageId(id)) {
		return fail(QStringLiteral(
			"Идентификатор языка может содержать строчные латинские буквы, цифры, "
			"точку, подчёркивание и дефис"));
	}

	const bool useProvider = d->provider && d->provider->isAvailable();
	if (!useProvider && d->usersDirectory.isEmpty()) {
		return fail(QStringLiteral("Каталог пользовательских правил не настроен"));
	}

	if (spec.handler != QLatin1String("simple") && spec.handler != QLatin1String("markdown")
		&& spec.handler != QLatin1String("html")) {
		return fail(QStringLiteral("Неизвестный обработчик языка: %1").arg(spec.handler));
	}

	auto normalized = spec;
	normalized.id = id;
	if (normalized.name.trimmed().isEmpty()) {
		normalized.name = id;
	}

	normalized.extensions.clear();
	for (const auto& extension : spec.extensions) {
		const auto value = normalizedExtension(extension);
		if (!value.isEmpty() && !normalized.extensions.contains(value)) {
			normalized.extensions << value;
		}
	}

	if (normalized.mimeType.trimmed().isEmpty() && normalized.extensions.isEmpty()) {
		return fail(QStringLiteral("Укажите mime-тип или хотя бы одно расширение файла"));
	}

	for (const auto& rule : normalized.rules) {
		if (rule.style.trimmed().isEmpty()) {
			return fail(QStringLiteral("У каждого правила должен быть стиль"));
		}

		if (rule.kind == QLatin1String("block")) {
			if (const auto message = validatePattern(rule.start, true); !message.isEmpty()) {
				return fail(message);
			}
			if (const auto message = validatePattern(rule.end, true); !message.isEmpty()) {
				return fail(message);
			}
		}
		else if (const auto message = validatePattern(rule.pattern, true); !message.isEmpty()) {
			return fail(message);
		}
	}

	if (useProvider) {
		if (!d->provider->saveLanguage(normalized, error)) {
			return false;
		}

		reload();
		return true;
	}

	if (!QDir().mkpath(d->usersDirectory)) {
		return fail(QStringLiteral("Не удалось создать каталог %1").arg(d->usersDirectory));
	}

	const auto path = QDir(d->usersDirectory).filePath(id + QStringLiteral(".yaml"));
	if (!writeLanguageFile(path, normalized, error)) {
		return false;
	}

	reload();
	return true;
}

bool LanguageService::removeUserLanguage(const QString& id, QString* error) {
	if (d->provider && d->usingProvider) {
		if (!d->provider->removeLanguage(id, error)) {
			return false;
		}

		reload();
		return true;
	}

	if (!isUserLanguage(id)) {
		if (error) {
			*error = QStringLiteral("Язык «%1» не является пользовательским").arg(id);
		}
		return false;
	}

	const auto path = QDir(d->usersDirectory).filePath(id + QStringLiteral(".yaml"));
	if (!QFile::remove(path)) {
		if (error) {
			*error = QStringLiteral("Не удалось удалить %1").arg(path);
		}
		return false;
	}

	reload();
	return true;
}
