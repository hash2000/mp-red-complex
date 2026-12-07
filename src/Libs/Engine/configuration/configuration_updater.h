#pragma once
#include <QDir>
#include <QString>
#include <QStringList>

#include <memory>

/// Обновление рабочей копии конфигурации из эталонного каталога Configurations.
///
/// Рабочая копия — `<path.profile>`: именно здесь лежат `bootstrap.yaml`,
/// `applications`, `assets`, `database_types` и `dataflow`. Пользовательские
/// данные (`data`, `users`, `profiles`, `backups`, `tools`, `databases.yaml`)
/// обновление не трогает.
class ConfigurationUpdater {
public:
	enum class Mode {
		/// Обновление без удаления: копируются только файлы, которые есть
		/// в эталонной конфигурации. Лишние файлы рабочей копии остаются.
		CheckReset,
		/// Полное обновление: текущая конфигурация архивируется, после чего
		/// рабочая копия приводится к эталонной — лишние файлы удаляются.
		HardReset,
	};

	struct Result {
		bool success = false;
		Mode mode = Mode::CheckReset;
		QString error;
		QString referencePath;
		QString workingPath;
		QString archivePath;
		int copiedFiles = 0;
		int archivedFiles = 0;
		int removedEntries = 0;

		/// Готовый к показу отчёт: что сделано, где архив и сколько файлов
		/// скопировано (или текст ошибки).
		QString description() const;
	};

	ConfigurationUpdater(const QDir& reference, const QDir& working);
	~ConfigurationUpdater();

	Result apply(Mode mode) const;

	/// Имена в корне рабочей копии, которые принадлежат пользователю:
	/// не удаляются при hard reset и не перезаписываются из эталона.
	static QStringList preservedEntries();

private:
	class Private;
	std::unique_ptr<Private> d;
};
