#pragma once
#include <QMargins>
#include <QString>

/// Отступы области чтения документа из темы.
///
/// QSS не выражает поля раскладки (например, отступ содержимого от верхнего
/// края и краёв панели), поэтому тема задаёт их отдельным файлом
/// `assets/themes/{theme}/reading.yaml`:
///
/// ```yaml
/// content:
///   top: 16
///   right: 24
///   bottom: 16
///   left: 24
/// ```
///
/// Значения — целые неотрицательные пиксели. Ключа нет или он некорректен —
/// действует значение по умолчанию; файла нет — действуют умолчания целиком.
/// Документы применяют отступы из `contentMargins()` к своей раскладке, чтобы
/// содержимое читалось как текстовая колонка в web-приложении.
class ReadingLayoutTheme {
public:
	/// Имя файла темы с отступами области чтения.
	static const QString& fileName();

	/// Отступы по умолчанию: сверху и снизу 16, слева и справа 24 пикселя.
	static QMargins defaultContentMargins();

	/// Загружает тему из каталога; файла нет — тема пустая (умолчания).
	static ReadingLayoutTheme loadFromThemeDirectory(const QString& themeDir);

	/// Загружает тему из файла; файл не читается — тема пустая (умолчания).
	static ReadingLayoutTheme loadFromFile(const QString& filePath);

	/// Отступы области чтения: значения темы, незаданные — умолчания.
	QMargins contentMargins() const;

	/// Тема не задала ни одного отступа.
	bool isEmpty() const;

	void clear();

private:
	QMargins _contentMargins = defaultContentMargins();
	bool _hasContentMargins = false;
};
