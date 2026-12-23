#pragma once
#include <QColor>
#include <QFont>

/// Оформление форматированного списка.
///
/// Значения по умолчанию совпадают с тёмной темой; рабочая тема загружается
/// из `assets/themes/<тема>/formatted_list.yaml` через `loadFromThemeDirectory()`.
/// Виджеты списка не берут цвета из палитры приложения: у списка может быть
/// собственный фон (карточка, панель, документ без растягивания).
struct FormattedListTheme {
	QColor background{30, 30, 30};
	QColor text{212, 212, 212};
	QColor mutedText{139, 148, 158};
	QColor border{60, 60, 60};
	QColor accent{97, 175, 239};
	QColor codeBackground{37, 37, 38};
	QColor tableHeaderBackground{45, 45, 48};
	QColor tableGrid{60, 60, 60};
	/// Полоса заголовка элемента списка (автор, время).
	QColor headerText{160, 168, 178};
	QColor selection{38, 79, 120};
	/// Цвет метки-маркера в ненумерованном списке.
	QColor listMarker{128, 128, 128};
	QColor checked{152, 195, 121};

	/// Шрифт обычного текста; заголовки строятся от него.
	QFont textFont;
	QFont codeFont;

	/// Отступы элемента списка и расстояние между блоками.
	int itemPadding = 10;
	int blockSpacing = 6;

	static FormattedListTheme loadFromThemeDirectory(const QString& themeDir);
	static FormattedListTheme loadFromFile(const QString& filePath);
};
