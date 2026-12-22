#pragma once
#include <QColor>
#include <QString>

/// Цвета доски. Отдельный объект, а не палитра приложения: доска — тёмный
/// холст, её оформление не должно зависеть от цвета виджетов вокруг.
///
/// Значения по умолчанию совпадают с тёмной темой; рабочая тема загружается
/// из `assets/themes/<тема>/board.yaml` через `loadFromThemeDirectory()`.
struct BoardTheme {
	QColor background{27, 31, 36};
	QColor grid{36, 42, 51};
	QColor gridStrong{44, 52, 63};
	QColor itemBorder{58, 66, 77};
	QColor text{215, 218, 224};
	QColor mutedText{139, 148, 158};
	QColor selection{97, 175, 239};
	/// Рамка элемента, заблокированного чужим сетевым захватом: элемент
	/// редактирует другой участник, поэтому он не выделяется и не двигается.
	QColor remoteLock{138, 143, 152};
	/// Цвет значка на карточке, закрытой самим пользователем (🔑).
	QColor lockGlyph{230, 233, 238};
	/// Фон значка блокировки: полупрозрачный, чтобы не перекрывать содержимое
	/// карточки под ним.
	QColor lockGlyphBackground{27, 31, 36, 200};
	QColor handleFill{255, 255, 255};
	QColor handleBorder{27, 31, 36};
	QColor shadow{0, 0, 0, 90};
	QColor connection{150, 158, 170};
	QColor connectionPreview{97, 175, 239};
	QColor rubberBandFill{97, 175, 239, 40};
	/// Фон новых карточек: и текстовая, и карточка-заголовок используют
	/// цвет темы, а не белый.
	QColor cardBackground{47, 54, 64};

	/// Загрузить оформление доски из каталога темы. Нет файла — значения
	/// по умолчанию.
	static BoardTheme loadFromThemeDirectory(const QString& themeDir);
	static BoardTheme loadFromFile(const QString& filePath);
};

/// Цвет текста, контрастный фону. Полупрозрачный фон смешивается с фоном
/// доски; при совсем прозрачном фоне возвращается fallback.
QColor boardContrastText(const QColor& background, const QColor& fallback,
	const QColor& boardBackground = QColor(27, 31, 36));
