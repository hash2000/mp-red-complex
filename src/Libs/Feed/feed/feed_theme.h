#pragma once
#include <QColor>
#include <QFont>

namespace Feed {

/// Оформление содержимого ленты: текст, код, таблицы, списки, маркеры.
///
/// Тема описывает только содержимое карточек. Оформление самих карточек
/// (заливка, линии рамки, отступы, скругление) сюда не входит: его задаёт
/// владелец ленты стилем `Feed::CardStyle`, потому что карточка чата, журнала
/// и отчёта выглядит по-разному, а текст внутри одинаков.
///
/// Значения по умолчанию совпадают с тёмной темой; рабочая тема читается из
/// `assets/themes/<тема>/feed.yaml`.
struct Theme {
	QColor background{30, 30, 30};
	QColor text{212, 212, 212};
	QColor mutedText{139, 148, 158};
	QColor border{60, 60, 60};
	QColor accent{97, 175, 239};
	QColor codeBackground{37, 37, 38};
	QColor tableHeaderBackground{45, 45, 48};
	QColor tableGrid{60, 60, 60};
	QColor selection{38, 79, 120};
	/// Цвет метки-маркера в ненумерованном списке.
	QColor listMarker{128, 128, 128};
	QColor checked{152, 195, 121};

	/// Шрифт обычного текста: заголовки и шапки строятся от него.
	QFont textFont;
	QFont codeFont;

	/// Расстояние между карточками ленты.
	int cardSpacing = 6;

	static Theme loadFromThemeDirectory(const QString& themeDir);
	static Theme loadFromFile(const QString& filePath);
};

} // namespace Feed
