#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/languages/i_language_definition_provider.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_rules.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_theme.h"
#include "Libs/BaseWidgets/editor/highlights/handlers/html_highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/handlers/markdown_highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/handlers/simple_rule_highlight_handler.h"
#include "Libs/Resources/resources.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QRegularExpression>

#include <map>
#include <vector>

namespace {

const QString kDefaultThemeStyleFile = QStringLiteral("highlighting.yaml");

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
		rule.fold = source.fold;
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

} // namespace

class LanguageService::Private {
public:
	Private(LanguageService* parent) : q(parent) {}
	LanguageService* q;

	Resources* resources = nullptr;
	HighlightTheme theme;

	/// Хранилище правил: база данных `highlighting`.
	std::unique_ptr<ILanguageDefinitionProvider> provider;
	/// true — языки прочитаны из подключённого хранилища.
	bool usingProvider = false;

	/// Все языки: владелец объектов.
	std::vector<std::unique_ptr<HighlightLanguage>> owned;
	/// Удалённые языки: указатели на них остаются действительными, пока
	/// открыты документы, которые их используют.
	std::vector<std::unique_ptr<HighlightLanguage>> retired;

	std::map<QString, HighlightLanguage*> byId;
	std::map<QString, HighlightLanguage*> byExtension;
	std::map<QString, HighlightLanguage*> byMimeType;
	/// Описания языков из базы в исходном виде.
	std::map<QString, HighlightLanguageSpec> specs;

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
		if (QFileInfo::exists(QDir(referenceTheme).filePath(kDefaultThemeStyleFile))) {
			themeLoaded = d->theme.load(referenceTheme);
		}
	}

	if (themeDirectory) {
		const QDir profileTheme(themeDirectory->absolutePath());
		const auto profileStyles = profileTheme.filePath(kDefaultThemeStyleFile);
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

	d->specs.clear();
	d->usingProvider = false;

	// Единственный источник правил — база данных `highlighting`.
	if (!d->provider) {
		qWarning() << "LanguageService: language definition provider is not set";
	}
	else if (!d->provider->isAvailable()) {
		qWarning() << "LanguageService: highlighting database is not available";
	}
	else {
		QList<HighlightLanguageSpec> loaded;
		QString error;
		if (d->provider->loadLanguages(loaded, &error)) {
			for (auto& spec : loaded) {
				const auto id = spec.id.trimmed().toLower();
				if (id.isEmpty()) {
					continue;
				}
				spec.id = id;
				d->specs[id] = std::move(spec);
			}
			d->usingProvider = true;
			qDebug() << "LanguageService: loaded" << d->specs.size()
				<< "languages from database";
		}
		else {
			qWarning() << "LanguageService: database languages are not loaded:" << error;
		}
	}

	// Обновляем существующие объекты на месте: указатели на языки,
	// выданные редакторам, не должны стать недействительными.
	std::map<QString, HighlightLanguage*> updated;
	for (const auto& [id, spec] : d->specs) {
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
		language->info.foldMode = spec.foldMode;
		language->info.icon = spec.icon.isEmpty() ? QIcon() : QIcon(spec.icon);

		QString error;
		auto rules = buildRules(spec, &error);
		if (!rules) {
			qWarning() << "LanguageService: language" << id << "is skipped:" << error;
			language->rules.reset();
			language->handler.reset();
			continue;
		}

		rules->resolveFormats(d->theme, id);
		language->rules = rules;
		updated[id] = language;
	}

	// Языки, которых больше нет в базе, уходят в отставку: указатели на них
	// могут ещё использоваться открытыми документами.
	std::vector<std::unique_ptr<HighlightLanguage>> remaining;
	for (auto& entry : d->owned) {
		if (d->specs.find(entry->info.id) != d->specs.end()) {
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
		const auto& spec = d->specs[id];
		language->handler = d->createHandler(spec, language->rules);
		if (language->handler) {
			language->handler->setLanguageResolver(
				[this](const QString& nestedId) { return handler(nestedId); });
		}
	}

	d->rebuildIndexes();
	if (d->owned.empty()) {
		qWarning() << "LanguageService: no languages loaded from highlighting database";
	}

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
	const auto name = info.fileName().toLower();

	// Сначала полное имя: так распознаются CMakeLists.txt, Makefile и файлы
	// вроде .bashrc, у которых нет обычного расширения.
	if (!name.isEmpty()) {
		if (const auto* language = languageForExtension(name)) {
			return language;
		}
	}

	auto extension = info.suffix().toLower();
	if (extension.isEmpty() && name.startsWith(QLatin1Char('.'))) {
		extension = name;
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

std::optional<HighlightLanguageSpec> LanguageService::languageSpec(const QString& id) const {
	const auto it = d->specs.find(id);
	if (it == d->specs.end()) {
		return std::nullopt;
	}

	return it->second;
}

bool LanguageService::isUserLanguage(const QString& id) const {
	return d->usingProvider && d->specs.find(id) != d->specs.end();
}

bool LanguageService::saveUserLanguage(const HighlightLanguageSpec& spec, QString* error) {
	auto fail = [error](const QString& message) {
		if (error) {
			*error = message;
		}
		return false;
	};

	if (!d->provider || !d->provider->isAvailable()) {
		return fail(QStringLiteral("База правил подсветки недоступна"));
	}

	const auto id = spec.id.trimmed().toLower();
	if (!isValidLanguageId(id)) {
		return fail(QStringLiteral(
			"Идентификатор языка может содержать строчные латинские буквы, цифры, "
			"точку, подчёркивание и дефис"));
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

	if (!d->provider->saveLanguage(normalized, error)) {
		return false;
	}

	reload();
	return true;
}

bool LanguageService::removeUserLanguage(const QString& id, QString* error) {
	if (!d->provider || !d->provider->isAvailable()) {
		if (error) {
			*error = QStringLiteral("База правил подсветки недоступна");
		}
		return false;
	}

	if (d->specs.find(id) == d->specs.end()) {
		if (error) {
			*error = QStringLiteral("Язык «%1» не найден").arg(id);
		}
		return false;
	}

	if (!d->provider->removeLanguage(id, error)) {
		return false;
	}

	reload();
	return true;
}
