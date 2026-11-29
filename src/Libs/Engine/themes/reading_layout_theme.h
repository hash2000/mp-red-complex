#pragma once
#include <QMargins>
#include <QString>

/// Отступы и ширина области чтения документа из темы.
///
/// QSS не выражает поля раскладки (например, отступ содержимого от верхнего
/// края и краёв панели), поэтому тема задаёт их отдельным файлом
/// `assets/themes/{theme}/reading.yaml`:
///
/// ```yaml
/// content:
///   maxWidth: 800
///   top: 16
///   right: 24
///   bottom: 16
///   left: 24
/// ```
///
/// `maxWidth` ограничивает ширину колонки (включая отступы) и центрирует её,
/// как колонку текста на сайтах для чтения. Значения — целые неотрицательные
/// пиксели. Ключа нет или он некорректен — действует значение по умолчанию;
/// файла нет — действуют умолчания целиком. Документы применяют отступы и
/// ширину из `contentMargins()`/`contentMaxWidth()` к своей раскладке, чтобы
/// содержимое читалось как текстовая колонка в web-приложении.
class ReadingLayoutTheme {
public:
	/// Имя файла темы с отступами области чтения.
	static const QString& fileName();

	/// Отступы по умолчанию: сверху и снизу 16, слева и справа 24 пикселя.
	static QMargins defaultContentMargins();

	/// Ширина колонки по умолчанию (включая отступы), пиксели.
	static int defaultContentMaxWidth();

	/// Загружает тему из каталога; файла нет — тема пустая (умолчания).
	static ReadingLayoutTheme loadFromThemeDirectory(const QString& themeDir);

	/// Загружает тему из файла; файл не читается — тема пустая (умолчания).
	static ReadingLayoutTheme loadFromFile(const QString& filePath);

	/// Отступы области чтения: значения темы, незаданные — умолчания.
	QMargins contentMargins() const;

	/// Максимальная ширина колонки (включая отступы), пиксели.
	int contentMaxWidth() const;

	/// Тема не задала ни одного значения.
	bool isEmpty() const;

	void clear();

private:
	QMargins _contentMargins = defaultContentMargins();
	int _contentMaxWidth = defaultContentMaxWidth();
	bool _hasContentMargins = false;
	bool _hasContentMaxWidth = false;
};
