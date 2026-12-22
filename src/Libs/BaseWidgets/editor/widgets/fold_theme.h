#pragma once
#include <QColor>
#include <QString>

/// Цвета блоков и кнопок сворачивания из темы (`assets/themes/<тема>/fold.yaml`).
///
/// Файл необязателен: незаданные цвета заменяются значениями по умолчанию,
/// подобранными так, чтобы кнопки были заметны на тёмном фоне. Тема может
/// переопределить любой цвет строкой (`#RRGGBB`/`#AARRGGBB`) или массивом
/// `[r, g, b]` / `[r, g, b, a]`.
class FoldTheme {
public:
	FoldTheme();

	static const QString& fileName();

	static FoldTheme loadFromThemeDirectory(const QString& themeDir);
	static FoldTheme loadFromFile(const QString& filePath);

	QColor gutterBackground() const;
	QColor gutterBorder() const;
	/// Отметка строки, на которой стоит курсор (левая колонка полосы).
	QColor cursorMark() const;
	/// Отметка вхождения выделенного слова (средняя колонка полосы).
	QColor tokenMark() const;
	/// Отметка найденного совпадения поиска (правая колонка полосы).
	QColor searchMark() const;
	QColor blockBackground() const;
	QColor buttonBackground() const;
	QColor buttonBorder() const;
	QColor startBorder() const;
	QColor endBorder() const;
	QColor glyph() const;
	QColor startGlyph() const;
	QColor endGlyph() const;
	QColor foldedBackground() const;
	QColor foldedBorder() const;
	QColor foldedGlyph() const;

	void clear();

private:
	QColor _gutterBackground = QColor(40, 40, 40);
	QColor _gutterBorder = QColor(105, 105, 105);
	QColor _cursorMark = QColor(230, 230, 230);
	QColor _tokenMark = QColor(106, 153, 85);
	QColor _searchMark = QColor(240, 179, 90);
	QColor _blockBackground = QColor(70, 120, 170, 36);
	QColor _buttonBackground = QColor(52, 52, 52);
	QColor _buttonBorder = QColor(105, 105, 105);
	QColor _startBorder = QColor(106, 153, 85);
	QColor _endBorder = QColor(209, 134, 22);
	QColor _glyph = QColor(207, 207, 207);
	QColor _startGlyph = QColor(154, 205, 122);
	QColor _endGlyph = QColor(240, 179, 90);
	QColor _foldedBackground = QColor(47, 67, 88);
	QColor _foldedBorder = QColor(74, 163, 223);
	QColor _foldedGlyph = QColor(158, 216, 255);
};
