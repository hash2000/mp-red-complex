#pragma once
#include <QtGlobal>

/// Настройки доски. В будущем редактируются из панели свойств/ленты, сейчас
/// доступны методами Board.
struct BoardOptions {
	/// Показывать сетку на фоне.
	bool showGrid = true;
	/// Вести историю undo/redo. При выключении накопленная история очищается.
	bool undoEnabled = true;
	/// Шаг сетки в координатах доски.
	qreal gridSize = 32.0;
	/// Предельное количество шагов undo.
	int undoLimit = 100;
};

inline bool operator==(const BoardOptions& left, const BoardOptions& right) {
	return left.showGrid == right.showGrid
		&& left.undoEnabled == right.undoEnabled
		&& qFuzzyCompare(left.gridSize, right.gridSize)
		&& left.undoLimit == right.undoLimit;
}

inline bool operator!=(const BoardOptions& left, const BoardOptions& right) {
	return !(left == right);
}
