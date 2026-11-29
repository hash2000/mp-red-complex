#pragma once
#include <QString>

#include <optional>

/// Внутренний стандарт адресации директорий.
///
/// Адрес всегда абсолютный и состоит из схемы источника и пути внутри неё:
///  - `file:///C:/Windows` — локальный диск (на Unix: `file:///usr/share`);
///  - `file://server/share` — сетевая папка (UNC);
///  - `lan://server/share` — тот же UNC, но источник отмечен как сетевой;
///    `net://` — синоним, при разборе приводится к `lan://`;
///  - `zip://C:/arc.zip!/dir` — каталог внутри zip-архива;
///  - `http://host/dir` и `https://host/dir` — каталог на web-сервере.
///
/// Разбор намеренно принимает и «обычные» формы, чтобы адрес можно было
/// набрать в строке панели или передать из скрипта: `C:\Windows`, `\\server\share`,
/// `/usr/share`, относительный `..\docs` (разрешается относительно базового
/// адреса панели). Наружу адрес всегда отдаётся в каноническом виде `toString()`
/// с прямыми слэшами — это и есть внутренний стандарт, не конфликтующий с
/// file/http URL, но и не требующий их точного синтаксиса.
class DirectoryAddress {
public:
	enum class Scheme {
		File,
		Lan,
		Zip,
		Http,
		Https,
	};

	DirectoryAddress() = default;
	DirectoryAddress(const DirectoryAddress&) = default;
	DirectoryAddress(DirectoryAddress&&) noexcept = default;
	DirectoryAddress& operator=(const DirectoryAddress&) = default;
	DirectoryAddress& operator=(DirectoryAddress&&) noexcept = default;
	DirectoryAddress(Scheme scheme, QString authority, QString path,
		QString archive = QString(), QString innerPath = QString());

	/// Разобрать абсолютный адрес.
	static std::optional<DirectoryAddress> parse(const QString& text);

	/// Разобрать адрес. Относительный путь разрешается относительно `base`:
	/// так панель переходит по `..` и по имени каталога из адресной строки.
	/// `std::nullopt` — пустая строка, неподдерживаемая схема или путь вне
	/// источника (например, `../../..` из корня zip-архива).
	static std::optional<DirectoryAddress> parse(const QString& text,
		const DirectoryAddress& base);

	/// Домашний каталог пользователя.
	static DirectoryAddress home();

	/// Корень списка дисков (`file:///`): на Windows — список томов,
	/// на Unix — корень файловой системы.
	static DirectoryAddress root();

	/// Адрес из локального пути (абсолютного или относительного).
	static DirectoryAddress fromLocalPath(const QString& path);

	static QString schemeText(Scheme scheme);
	static std::optional<Scheme> schemeFromText(const QString& scheme);

	bool isValid() const;
	Scheme scheme() const;
	QString schemeName() const;
	QString authority() const;
	QString path() const;

	/// Путь к zip-архиву (локальный, прямые слэши) и путь внутри архива.
	/// У остальных схем обе строки пустые.
	QString archivePath() const;
	QString innerPath() const;

	/// Путь, понятный QFile/QDir. Для `file` и `lan`; у остальных схем
	/// пустая строка. Для `file:///` возвращает пустую строку — это список
	/// дисков, а не каталог.
	QString nativePath() const;

	/// `file:///` — корень списка дисков.
	bool isDriveRoot() const;

	/// Корень zip-архива (`zip://...!/`).
	bool isArchiveRoot() const;

	/// Имя последнего элемента пути (у корня — пустая строка).
	QString fileName() const;

	/// Родительский адрес; `std::nullopt` — выше подниматься некуда.
	std::optional<DirectoryAddress> parent() const;

	/// Дочерний адрес по имени (или относительному пути внутри источника).
	DirectoryAddress child(const QString& name) const;

	/// Каноническая запись для скриптов и переменных контекста.
	QString toString() const;

	/// Понятная человеку запись для подсказок и вывода в консоль.
	QString displayPath() const;

	bool operator==(const DirectoryAddress& other) const;
	bool operator!=(const DirectoryAddress& other) const;

private:
	Scheme _scheme = Scheme::File;
	QString _authority;
	QString _path;
	QString _archive;
	QString _innerPath;
	bool _valid = false;
};
