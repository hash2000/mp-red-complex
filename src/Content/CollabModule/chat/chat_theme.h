#pragma once
#include "Libs/Feed/feed/feed_theme.h"
#include "Libs/Feed/feed/feed_types.h"

#include <QColor>
#include <QFont>
#include <QVector>

/// Оформление чата: карточки сообщений, шапка, строка ввода.
///
/// Чат не берёт цвета из палитры приложения: у документа может быть свой фон.
/// Тема описывает именно чат, тогда как `Feed::Theme` — оформление блоков
/// содержимого (текст, код, таблицы, списки). Значения по умолчанию совпадают
/// с тёмной темой, рабочая тема читается из `assets/themes/<тема>/chat.yaml`.
struct ChatTheme {
	QColor background{30, 30, 30};
	QColor ownBubble{45, 55, 70};
	QColor otherBubble{40, 40, 42};
	/// Включать ли заливку карточки. По умолчанию выключена: карточка
	/// прозрачна и читается как часть ленты, её очерчивает тонкая рамка, а
	/// шапку отделяет линия-разделитель. Включённая заливка берёт
	/// `ownBubble`/`otherBubble`.
	bool bubbleFilled = false;
	/// Свой фон карточки вместо own/other. Действует независимо от
	/// `bubbleFilled`: явно заданный цвет важнее признака.
	QColor bubbleBackground;
	/// Тонкая рамка вокруг всей карточки.
	QColor bubbleBorder{60, 60, 60};
	int bubbleBorderWidth = 1;
	/// Отступы от начала и конца каждой линии рамки: линия не упирается в
	/// скругление угла карточки.
	int borderInsets = 6;
	QColor headerBackground;
	/// Линия-разделитель под шапкой; не задана — как у рамки карточки.
	QColor headerBorder;
	int headerBorderWidth = 1;
	/// Толщина цветной полосы у левого края шапки (автор и время).
	int headerStripeWidth = 3;
	/// Внутренний отступ шапки: она не наследует отступ тела карточки.
	int headerPadding = 6;
	QColor authorText{140, 170, 210};
	QColor timeText{120, 128, 138};
	QColor inputBackground{37, 37, 38};
	QColor inputBorder{60, 60, 60};
	QColor accent{97, 175, 239};
	/// Цвет акцента собственных сообщений.
	QColor ownAccent{214, 138, 66};
	/// Набор цветов участников: подпись ника и полоса шапки берут разные
	/// оттенки одного цвета, чтобы сообщения различались без кричащих пузырей.
	QVector<QColor> participantColors{
		QColor(214, 138, 66), QColor(97, 175, 239), QColor(152, 195, 121),
		QColor(198, 120, 221), QColor(229, 192, 123), QColor(224, 108, 117)
	};
	/// Шрифт текста сообщений. Пустой — шрифт темы ленты.
	QFont textFont;
	/// Тема содержимого из `feed.yaml` рядом с `chat.yaml`: текст, код,
	/// таблицы и списки оформляет лента, а чат только задаёт рамки.
	Feed::Theme contentTheme;
	/// `feed.yaml` прочитан: его значения важнее цветов чата.
	bool contentThemeLoaded = false;
	/// Предел ширины карточки в долях ширины ленты.
	qreal bubbleWidthRatio = 0.78;
	int bubblePadding = 10;
	int bubbleSpacing = 8;
	/// Скругление углов карточки и шапки.
	int cornerRadius = 6;

	/// Цвет участника по порядку: одинаковый номер даёт одинаковый цвет.
	QColor participantColor(int index) const;

	/// Оформление блоков содержимого: текст, код, таблицы и списки. Основа —
	/// `feed.yaml`; если его нет, цвета берутся у чата.
	Feed::Theme feedTheme() const;

	/// Стиль карточки сообщения: заливка, линии рамки, отступы, скругление.
	Feed::CardStyle bubbleStyle(bool own) const;

	/// Стиль карточки шапки: своя заливка, цветная полоса участника слева,
	/// разделитель под шапкой.
	Feed::CardStyle headerStyle(const QColor& accent) const;

	static ChatTheme loadFromThemeDirectory(const QString& themeDir);
	static ChatTheme loadFromFile(const QString& filePath);
};
