#pragma once
#include <QColor>
#include <QFont>
#include <QVector>

/// Оформление чата: пузыри сообщений, автор, время, строка ввода.
///
/// Как и `FormattedListTheme`, чат не берёт цвета из палитры приложения:
/// у документа может быть собственный фон. Значения по умолчанию совпадают
/// с тёмной темой, рабочая тема читается из `assets/themes/<тема>/chat.yaml`.
struct ChatTheme {
	QColor background{30, 30, 30};
	QColor ownBubble{45, 55, 70};
	QColor otherBubble{40, 40, 42};
	/// Включать ли заливку карточки. По умолчанию выключена: карточка
	/// прозрачна и читается как часть списка, её очерчивает только тонкая
	/// рамка и линия шапки. Включённая заливка берёт `ownBubble`/`otherBubble`.
	bool bubbleFilled = false;
	/// Свой фон карточки вместо own/other. Действует независимо от
	/// `bubbleFilled`: явно заданный цвет важнее признака.
	QColor bubbleBackground;
	/// Тонкая рамка вокруг всей карточки.
	QColor bubbleBorder{60, 60, 60};
	int bubbleBorderWidth = 1;
	QColor headerBackground;
	/// Линия-разделитель под шапкой; не задана — как у рамки карточки.
	QColor headerBorder;
	int headerBorderWidth = 1;
	/// Толщина цветной полосы у левого края шапки (автор и время).
	int headerStripeWidth = 3;
	/// Внутренний отступ шапки: она рисуется своей плашкой и не наследует
	/// отступ тела карточки.
	int headerPadding = 6;
	QColor authorText{140, 170, 210};
	QColor timeText{120, 128, 138};
	QColor inputBackground{37, 37, 38};
	QColor inputBorder{60, 60, 60};
	QColor accent{97, 175, 239};
	/// Цвет акцента собственных сообщений (подчёркивание слева и снизу).
	QColor ownAccent{214, 138, 66};
	/// Набор цветов участников: подпись ника и рамка берут разные оттенки
	/// одного цвета, чтобы сообщения различались без кричащих пузырей.
	QVector<QColor> participantColors{
		QColor(214, 138, 66), QColor(97, 175, 239), QColor(152, 195, 121),
		QColor(198, 120, 221), QColor(229, 192, 123), QColor(224, 108, 117)
	};
	/// Шрифт текста сообщений. Пустой — шрифт темы списка.
	QFont textFont;
	/// Предел ширины пузыря в долях ширины списка.
	qreal bubbleWidthRatio = 0.78;
	int bubblePadding = 10;
	int bubbleSpacing = 8;

	/// Цвет участника по порядку: одинаковый номер даёт одинаковый цвет.
	QColor participantColor(int index) const;

	static ChatTheme loadFromThemeDirectory(const QString& themeDir);
	static ChatTheme loadFromFile(const QString& filePath);
};
