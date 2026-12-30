#include "Libs/Resources/resources.h"
#include "Libs/Resources/profiles/profile_name.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QStandardPaths>

#include <utility>

namespace {

/// Эталонная конфигурация рядом с приложением (упаковка) или в дереве
/// исходников (запуск из IDE). Нужна как запасной источник для частей,
/// которых ещё нет в рабочей копии профиля: после обновления приложения
/// профиль может остаться от предыдущей версии.
QString findReferenceConfigurations() {
	QStringList candidates;
	candidates << QDir(QCoreApplication::applicationDirPath())
		.filePath(QStringLiteral("Configurations"));

	QDir directory = QDir::current();
	for (int depth = 0; depth < 5; depth++) {
		candidates << directory.filePath(QStringLiteral("Configurations"));
		candidates << directory.filePath(QStringLiteral("src/Configurations"));
		if (!directory.cdUp()) {
			break;
		}
	}

	for (const auto& candidate : candidates) {
		if (QFileInfo::exists(QDir(candidate).filePath(QStringLiteral("bootstrap.yaml")))) {
			return QDir(candidate).absolutePath();
		}
	}

	return { };
}

} // namespace

class Resources::Private {
public:
	Private(Resources* parent) : q(parent) { }
	Resources* q;

	VariablesContext defaultsVariables;
	DirectoriesContext defaultsDirectories;
	std::list<std::unique_ptr<DataStreamContainer>> resources;
	QString currentProfileName;
	bool allowEncryptedStores = true;
	std::function<void(const QString& profileName)> profileChangedCallback;

	bool loadDefaults();
};

Resources::Resources()
	: d(std::make_unique<Private>(this)) {
}

Resources::~Resources() = default;

Resources::ItemsCollection Resources::items() const {
	return make_deref_view(d->resources);
}

bool Resources::load() {
	qDebug() << "Load resources";
	const auto bootstrapDir = QDir::current();
	const auto bootstrapPath = bootstrapDir.path();

	// Рабочий каталог профиля. Переменная окружения нужна тестам и
	// переносимым запускам: проверка падений не должна трогать профиль
	// пользователя и оставлять в нём отчёты.
	auto configPath = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
	const auto profileOverride = qEnvironmentVariable("REDCOMPLEX_PROFILE_DIR");
	if (!profileOverride.trimmed().isEmpty()) {
		configPath = QDir(profileOverride).absolutePath();
		qInfo() << "Profile directory override:" << configPath;
	}

	qDebug() << "Bootstrap path:" << bootstrapPath;
	d->defaultsDirectories.set("path.bootstrap", bootstrapPath);

	qDebug() << "Profile path:" << configPath;
	d->defaultsDirectories.set("path.profile", configPath);

	if (!d->loadDefaults()) {
		qDebug() << "Load resources Failed";
		return false;
	}

	// Неавторизованный пользователь работает с профилем default: его каталог
	// создаётся при первом запуске, а настройки заполняет BootstrapManager.
	if (!selectProfile(Profiles::defaultName())) {
		qDebug() << "Load resources Failed";
		return false;
	}

	qDebug() << "Load resources Success";
	return true;
}

QString Resources::currentProfileName() const {
	return d->currentProfileName;
}

std::optional<QDir> Resources::currentProfilePath() const {
	return Directories.get("path.profiles.current");
}

void Resources::setProfileChangedCallback(std::function<void(const QString& profileName)> callback) {
	d->profileChangedCallback = std::move(callback);
}

bool Resources::allowsEncryptedStores() const {
	return d->allowEncryptedStores;
}

bool Resources::selectProfile(const QString& name) {
	const auto profilesPath = Directories.get("path.profiles");
	if (!profilesPath) {
		qCritical() << "Profiles path is not set.";
		return false;
	}

	const auto normalized = name.trimmed().toLower();
	if (!Profiles::isValidName(normalized)) {
		qCritical() << "Invalid profile name:" << name;
		return false;
	}

	const QDir profilePath = profilesPath->filePath(normalized);
	if (!QDir().mkpath(profilePath.absolutePath())) {
		qCritical() << "Can't create profile path:" << profilePath.absolutePath();
		return false;
	}

	d->currentProfileName = normalized;
	d->allowEncryptedStores = normalized != Profiles::defaultName();
	Directories.set("path.profiles.current", profilePath);
	qDebug() << "Current profile:" << normalized << "path:" << profilePath.absolutePath()
		<< "encrypted stores:" << d->allowEncryptedStores;
	if (d->profileChangedCallback) {
		d->profileChangedCallback(normalized);
	}
	return true;
}

QString Resources::defaultUseerName() const {
	return "Deafult";
}

bool Resources::Private::loadDefaults() {
	q->Directories.apply(defaultsDirectories);
	q->Variables.apply(defaultsVariables);

	auto resourcesPath = defaultsDirectories.get("path.profile");
	if (!resourcesPath) {
		qCritical() << "Resources.Path is not set.";
		return false;
	}

	q->Directories.set("path.tools", resourcesPath.value().filePath("tools"));
	q->Directories.set("path.databases", resourcesPath.value().filePath("data"));
	q->Directories.set("path.databases.shared", resourcesPath.value().filePath("data"));

	// Рабочая копия профиля может быть от предыдущей версии приложения.
	// Новые части эталонной конфигурации (темы, типы баз) читаются из неё
	// как запасной источник, пока профиль не обновлён.
	const auto reference = findReferenceConfigurations();
	if (!reference.isEmpty()) {
		q->Directories.set("path.configurations", QDir(reference));
	}
	q->Directories.set("path.auth.words", resourcesPath.value().filePath("data/recovery/english.txt"));
	q->Directories.set("path.users", resourcesPath.value().filePath("users"));
	q->Directories.set("path.profiles", resourcesPath.value().filePath("profiles"));
	q->Directories.set("path.databases.accounts.file", resourcesPath.value().filePath("data/accounts.db"));
	// Общие базы: явный путь не переопределяется в loadProfile, поэтому после
	// входа пользователя они остаются в общем каталоге data, как accounts.db.
	q->Directories.set("path.databases.system_router.file",
		resourcesPath.value().filePath("data/system_router.db"));
	q->Directories.set("path.databases.stickers.file",
		resourcesPath.value().filePath("data/stickers.db"));
	q->Directories.set("path.databases.fetch_api.file", resourcesPath.value().filePath("data/fetch_api.db"));
	return true;
}

bool Resources::loadProfile(const QString& userHash) {
	// Тема не входит в defaults: её публикует BootstrapManager после выбора
	// профиля. При смене пользователя сохраняем текущий каталог темы, иначе
	// после входа исчезают глифы/оформление (в том числе в диалоге создания
	// документа).
	const auto previousTheme = Directories.get(QStringLiteral("path.theme"));

	Directories.clear();
	Variables.clear();

	if (!d->loadDefaults()) {
		return false;
	}

	// Каждому пользователю соответствует профиль с настройками: вход в систему
	// переключает его на профиль с именем user hash, выход — на default.
	const auto profileName = userHash.isEmpty() ? Profiles::defaultName() : userHash;
	if (!selectProfile(profileName)) {
		return false;
	}

	if (previousTheme && QDir(previousTheme->absolutePath()).exists()) {
		Directories.set(QStringLiteral("path.theme"), previousTheme.value());
	}

	if (userHash.isEmpty()) {
		return true;
	}

	auto userBasePathOpt = createProfilePath(userHash);
	if (!userBasePathOpt) {
		return false;
	}

	// Закрытые базы пользователя лежат в его каталоге, а не в общем data/:
	// иначе после смены пользователя файлы остаются зашифрованными чужим
	// ключом, а реестр баз смешивает разных пользователей.
	const auto userBasePath = userBasePathOpt.value();
	Directories.set("path.databases", userBasePath.filePath("data"));
	Directories.set("path.databases.registry", userBasePath.filePath("databases.yaml"));
	Directories.set("path.databases.fetch_api.file",
		userBasePath.filePath("data/fetch_api.db"));

	return true;
}

std::optional<QDir> Resources::createProfilePath(const QString& userHash, bool checkOnly) {
	auto usersPath = Directories.get("path.users");
	if (!usersPath) {
		qCritical() << "Users.Path is not set.";
		return std::nullopt;
	}

	auto user = userHash;
	if (user.isEmpty()) {
		qCritical() << "User hash is empty.";
		return std::nullopt;
	}

	QDir userBasePath = usersPath.value().filePath(userHash);
	if (checkOnly) {
		if (!QDir().exists(userBasePath.absolutePath())) {
			qCritical() << "Can't search user profile path.";
			return std::nullopt;
		}
	}
	else {
		if (!QDir().mkpath(userBasePath.absolutePath()) ||
			!QDir().mkpath(userBasePath.filePath("data"))) {
			qCritical() << "Can't create user profile path.";
			return std::nullopt;
		}
	}

	return userBasePath;
}
