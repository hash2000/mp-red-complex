#include "Libs/Engine/scripting/bootstrap/bootstrap_manager.h"
#include "Libs/Engine/scripting/bootstrap/bootstrap_config.h"
#include "Libs/Engine/profiles/profile.h"
#include "Libs/Engine/themes/theme_manager.h"
#include "Libs/Engine/themes/palette_parser.h"
#include "Libs/Resources/resources.h"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QPalette>
#include <QStyleHints>
#include <QDebug>
#include <QSet>

class BootstrapManager::Private {
public:
	Private(BootstrapManager* parent) : q(parent) {}
	BootstrapManager* q;
	Resources* resources;
	BootstrapConfig::Config config;
	std::unique_ptr<Profile> profile;
	QString themeOverride;
	QString applicationOverride;
};

BootstrapManager::BootstrapManager(Resources* resources)
	: d(std::make_unique<Private>(this)) {
	d->resources = resources;
}

BootstrapManager::~BootstrapManager() = default;

const BootstrapConfig::Config& BootstrapManager::config() const {
	return d->config;
}

QString BootstrapManager::profileName() const {
	return d->profile ? d->profile->name() : QString();
}

void BootstrapManager::setThemeOverride(const QString& themeName) {
	d->themeOverride = themeName;
}

void BootstrapManager::setApplicationOverride(const QString& applicationName) {
	d->applicationOverride = applicationName;
}

bool BootstrapManager::reload() {

	try {
		// 1. Загрузка bootstrap.yaml
		// Предполагаем, что исполняемый файл лежит рядом с папкой assets
		auto basePath = d->resources->Directories.get("path.profile");
		if (!basePath) {
			throw std::runtime_error("Bootstrap path is not set");
		}

		auto bootstrapPath = basePath->filePath("bootstrap.yaml");

		qDebug() << "Loading bootstrap from:" << bootstrapPath;
		d->config = BootstrapConfig::loadBootstrap(bootstrapPath);

		// Рабочая копия профиля может остаться от предыдущей версии: в её
		// bootstrap.yaml ещё нет новых типов баз. Типы, описание которых
		// отсутствует в профиле, но есть в эталонной конфигурации, добавляем
		// из неё. Если описание в профиле есть (тип отключён вручную),
		// ничего не добавляем.
		if (const auto referenceDir = d->resources->Directories.get(
			QStringLiteral("path.configurations"))) {
			try {
				const auto reference = BootstrapConfig::loadBootstrap(
					referenceDir->filePath(QStringLiteral("bootstrap.yaml")));
				QSet<QString> profileTypes;
				for (const auto& type : d->config.databaseTypes) {
					profileTypes.insert(type.name);
				}

				for (const auto& type : reference.databaseTypes) {
					if (profileTypes.contains(type.name)) {
						continue;
					}

					const auto profileDescription = basePath->filePath(
						QStringLiteral("database_types/%1.yaml").arg(type.name));
					if (QFileInfo::exists(profileDescription)) {
						continue;
					}

					d->config.databaseTypes.push_back(type);
					qInfo() << "Database type" << type.name
						<< "is taken from the reference configuration";
				}

				// У существующего типа в профиле может быть только часть
				// миграций: описание осталось от предыдущей версии. Добавляем
				// отсутствующие миграции из эталона, не меняя уже настроенные.
				for (auto& type : d->config.databaseTypes) {
					const BootstrapConfig::DatabaseType* referenceType = nullptr;
					for (const auto& candidate : reference.databaseTypes) {
						if (candidate.name == type.name) {
							referenceType = &candidate;
							break;
						}
					}
					if (!referenceType) {
						continue;
					}

					QSet<qint64> versions;
					for (const auto& migration : type.migrations) {
						versions.insert(migration.version);
					}
					for (const auto& migration : referenceType->migrations) {
						if (versions.contains(migration.version)) {
							continue;
						}

						type.migrations.push_back(migration);
						qInfo() << "Migration" << migration.version << "for database type"
							<< type.name << "is taken from the reference configuration";
					}

					type.migrations.sort([](const BootstrapConfig::Migration& a,
						const BootstrapConfig::Migration& b) {
						return a.version < b.version;
					});
				}
			}
			catch (const std::exception& error) {
				qWarning() << "Cannot read reference configuration:" << error.what();
			}
		}

		// 1.1. Профиль пользователя: его appearance.yaml перекрывает
		// значения по умолчанию из bootstrap.yaml. Пустой профиль
		// инициализируется этими значениями при первом открытии.
		const auto profilePath = d->resources->currentProfilePath();
		if (!profilePath) {
			throw std::runtime_error("Profile path is not selected");
		}

		const auto profileName = d->resources->currentProfileName();
		if (profileName.isEmpty()) {
			throw std::runtime_error("Current profile is not selected");
		}

		d->profile = std::make_unique<Profile>(profileName, profilePath.value());
		if (!d->profile->load(d->config.appearance)) {
			return false;
		}

		d->config.appearance = d->profile->appearance();

		// Параметры запуска имеют наивысший приоритет: перекрывают профиль,
		// но не записываются в его appearance.yaml.
		if (!d->themeOverride.isEmpty()) {
			d->config.appearance.themeName = d->themeOverride;
			qInfo() << "Theme is overridden from the command line:" << d->themeOverride;
		}

		if (!d->applicationOverride.isEmpty()) {
			const auto applicationDescription = basePath->filePath(
				QStringLiteral("applications/%1/main.yaml").arg(d->applicationOverride));
			if (!QFileInfo(applicationDescription).isFile()) {
				throw std::runtime_error("Application description not found: "
					+ applicationDescription.toStdString());
			}

			d->config.appearance.application.name = d->applicationOverride;
			// Вьюпорт берётся из описания самого приложения: у профиля он
			// мог быть от другого yaml-приложения.
			d->config.appearance.application.viewport.clear();
			qInfo() << "Application is overridden from the command line:"
				<< d->applicationOverride;
		}

		qDebug() << "Using profile:" << d->profile->name()
			<< "settings:" << d->profile->settingsPath()
			<< "encrypted stores:" << d->profile->allowsEncryptedStores();

		if (d->config.appearance.themeName.isEmpty()) {
			throw std::runtime_error("Theme name not specified in bootstrap or profile");
		}

		// 2. Инициализация менеджера темы
		// Путь к теме: assets/themes/{theme_name}/
		QString themeDir = basePath->filePath("assets/themes/" + d->config.appearance.themeName);
		ThemeManager themeMgr(themeDir);

		qDebug() << "Using theme directory:" << themeDir;

		// Каталог темы доступен остальным частям приложения (например,
		// консоли для console-document.css).
		d->resources->Directories.set("path.theme", QDir(themeDir));

		// 3. Загрузка и применение Stylesheet
		QByteArray cssData = themeMgr.loadStylesheet();
		if (!cssData.isEmpty()) {
			qApp->setStyleSheet(QString::fromUtf8(cssData));
			qDebug() << "Stylesheet applied:" << cssData.size() << "bytes";
		}
		else {
			qWarning() << "Empty stylesheet loaded.";
		}

		// 4. Загрузка и применение Palette
		// Используем наш парсер.
		// Примечание: В реальной системе здесь мог бы вызываться DataFlow граф
		// (cfg.processorPath), который вернул бы готовый QPalette.
		// Сейчас мы делаем прямую загрузку для демонстрации механики.

		QString paletteFile = themeMgr.getPaletteFilePath();
		qDebug() << "Loading palette from:" << paletteFile;

		QPalette palette = PaletteParser::parseFromFile(paletteFile);
		qApp->setPalette(palette);
		qApp->styleHints()->setColorScheme(themeMgr.getColorScheme(d->config.appearance.themeName));
		qDebug() << "Palette applied: window" << palette.color(QPalette::Window).name()
			<< "base" << palette.color(QPalette::Base).name()
			<< "button" << palette.color(QPalette::Button).name()
			<< "text" << palette.color(QPalette::Text).name();
	}
	catch (const std::exception& e) {
		qCritical() << "Fatal error during startup:" << e.what();
		return false;
	}

	return true;
}
