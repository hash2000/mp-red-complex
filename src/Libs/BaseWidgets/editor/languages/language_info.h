#pragma once
#include <QIcon>
#include <QString>
#include <QStringList>

/// Описание языка подсветки и форматирования.
///
/// Это данные, а не правила: идентификатор, имя, расширения и mime-типы.
/// Владеет описаниями LanguageService, поэтому одно и то же описание
/// используют подсветка, форматирование и другие алгоритмы, которым нужен
/// язык файла или содержимого.
struct LanguageInfo {
	/// Идентификатор языка — ключ, по которому ищутся правила подсветки
	/// (`json`, `markdown`). Совпадает с именем файла правил.
	QString id;
	QString name;
	/// Расширения файлов вместе с точкой (`.json`), в нижнем регистре.
	QStringList extensions;
	/// Основной mime-тип: по нему форматтер подбирается к языку.
	QString mimeType;
	/// Все mime-типы языка; первый совпадает с mimeType.
	QStringList mimeTypes;
	/// Способ поиска сворачиваемых блоков: `none`, `rules`, `indent`,
	/// `brackets`, `xml`, `fences` или их комбинация через `+`.
	QString foldMode = QStringLiteral("rules");
	/// Значок языка для интерфейса.
	QIcon icon;
};
