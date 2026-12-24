#include "Content/CollabModule/chat/chat_theme.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>

#include <yaml-cpp/yaml.h>

#include <exception>

namespace {

constexpr const char* kSection = "chat";
constexpr const char* kThemeFileName = "chat.yaml";

QColor readColor(const YAML::Node& node, const QColor& fallback,
	const QString& filePath, const char* key) {
	if (!node) {
		return fallback;
	}

	try {
		const QColor color(QString::fromStdString(node.as<std::string>()));
		if (color.isValid()) {
			return color;
		}
		qWarning() << "ChatTheme: invalid color" << key << "in" << filePath;
	}
	catch (const std::exception& ex) {
		qWarning() << "ChatTheme: invalid color" << key << "in" << filePath
			<< ex.what();
	}
	return fallback;
}

int readInt(const YAML::Node& node, int fallback, const QString& filePath,
	const char* key) {
	if (!node) {
		return fallback;
	}

	try {
		return node.as<int>();
	}
	catch (const std::exception& ex) {
		qWarning() << "ChatTheme: invalid integer" << key << "in" << filePath
			<< ex.what();
		return fallback;
	}
}

bool readBool(const YAML::Node& node, bool fallback, const QString& filePath,
	const char* key) {
	if (!node) {
		return fallback;
	}

	try {
		return node.as<bool>();
	}
	catch (const std::exception& ex) {
		qWarning() << "ChatTheme: invalid boolean" << key << "in" << filePath
			<< ex.what();
		return fallback;
	}
}

QFont readFont(const YAML::Node& node, const QFont& fallback) {
	if (!node || !node.IsMap()) {
		return fallback;
	}

	QFont font = fallback;
	if (node["family"]) {
		font.setFamily(QString::fromStdString(node["family"].as<std::string>()));
	}
	if (node["size"]) {
		font.setPointSize(node["size"].as<int>());
	}
	return font;
}

double readDouble(const YAML::Node& node, double fallback,
	const QString& filePath, const char* key) {
	if (!node) {
		return fallback;
	}

	try {
		return node.as<double>();
	}
	catch (const std::exception& ex) {
		qWarning() << "ChatTheme: invalid number" << key << "in" << filePath
			<< ex.what();
		return fallback;
	}
}

/// Линия рамки по стилю темы: у шапки и тела разные стороны, но толщина и
/// цвет берутся из одного места.
Feed::BorderLine line(const QColor& color, int width, int startInset,
	int endInset) {
	Feed::BorderLine border;
	border.color = color;
	border.width = qMax(0, width);
	border.startInset = qMax(0, startInset);
	border.endInset = qMax(0, endInset);
	return border;
}

} // namespace

QColor ChatTheme::participantColor(int index) const {
	if (participantColors.isEmpty()) {
		return ownAccent;
	}

	// Отрицательный номер — участник без своего цвета: берём акцент.
	if (index < 0) {
		return ownAccent;
	}

	return participantColors.at(index % participantColors.size());
}

Feed::Theme ChatTheme::feedTheme() const {
	// Блоки содержимого оформляет библиотека ленты. Если рядом с chat.yaml
	// лежит feed.yaml, берём его целиком: у журнала и чата одинаковый текст,
	// а различаются только карточки. Без feed.yaml цвета берутся у чата,
	// чтобы текст совпадал с фоном документа.
	if (contentThemeLoaded) {
		return contentTheme;
	}

	Feed::Theme theme;
	theme.background = background;
	theme.accent = accent;
	theme.cardSpacing = bubbleSpacing;
	if (textFont.pointSizeF() > 0) {
		theme.textFont = textFont;
	}
	return theme;
}

Feed::CardStyle ChatTheme::bubbleStyle(bool own) const {
	Feed::CardStyle style;
	if (bubbleBackground.isValid()) {
		style.background = bubbleBackground;
	}
	else if (bubbleFilled) {
		style.background = own ? ownBubble : otherBubble;
	}

	// Рамка обводит карточку целиком, но её линии не упираются в скругление:
	// отступы задаёт тема, и они одинаковы у всех четырёх сторон.
	const QColor lineColor = bubbleBorder.isValid()
		? bubbleBorder : accent.darker(200);
	const int inset = borderInsets;
	style.top = line(lineColor, bubbleBorderWidth, inset, inset);
	style.bottom = line(lineColor, bubbleBorderWidth, inset, inset);
	style.left = line(lineColor, bubbleBorderWidth, inset, inset);
	style.right = line(lineColor, bubbleBorderWidth, inset, inset);
	style.padding = QMargins(bubblePadding, bubblePadding, bubblePadding,
		bubblePadding);
	style.radius = cornerRadius;
	return style;
}

Feed::CardStyle ChatTheme::headerStyle(const QColor& accentColor) const {
	Feed::CardStyle style;
	style.background = headerBackground;
	const QColor lineColor = headerBorder.isValid()
		? headerBorder : (bubbleBorder.isValid() ? bubbleBorder
			: accent.darker(200));
	const int inset = borderInsets;

	// Верх и бока шапки совпадают с рамкой карточки, а низ становится
	// разделителем между шапкой и телом.
	style.top = line(lineColor, headerBorderWidth, inset, inset);
	style.left = line(lineColor, headerBorderWidth, inset, inset);
	style.right = line(lineColor, headerBorderWidth, inset, inset);
	style.bottom = line(lineColor, headerBorderWidth, inset, inset);

	// Цветная полоса участника слева: видно, кто пишет, не разглядывая ник.
	// Она толще рамки и потому перекрывает её левую линию.
	if (headerStripeWidth > 0) {
		style.left = line(accentColor, headerStripeWidth, 0, 0);
	}

	style.padding = QMargins(headerPadding + headerStripeWidth, headerPadding,
		headerPadding, headerPadding);
	style.radius = cornerRadius;
	return style;
}

ChatTheme ChatTheme::loadFromThemeDirectory(const QString& themeDir) {
	if (themeDir.isEmpty()) {
		return ChatTheme();
	}

	return loadFromFile(QDir(themeDir).filePath(QString::fromLatin1(kThemeFileName)));
}

ChatTheme ChatTheme::loadFromFile(const QString& filePath) {
	ChatTheme theme;
	if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
		return theme;
	}

	try {
		const auto root = YAML::LoadFile(filePath.toStdString());
		const auto section = root[kSection];
		if (!section || !section.IsMap()) {
			qWarning() << "ChatTheme: no chat section in" << filePath;
			return theme;
		}

		const auto colors = section["colors"];
		theme.background = readColor(colors["background"], theme.background,
			filePath, "background");
		theme.ownBubble = readColor(colors["ownBubble"], theme.ownBubble,
			filePath, "ownBubble");
		theme.otherBubble = readColor(colors["otherBubble"], theme.otherBubble,
			filePath, "otherBubble");
		theme.bubbleBackground = readColor(colors["bubbleBackground"],
			theme.bubbleBackground, filePath, "bubbleBackground");
		theme.headerBackground = readColor(colors["headerBackground"],
			theme.headerBackground, filePath, "headerBackground");
		theme.bubbleBorder = readColor(colors["bubbleBorder"], theme.bubbleBorder,
			filePath, "bubbleBorder");
		// Рамка шапки по умолчанию та же, что у карточки: её бока ложатся
		// точно на рамку карточки, а низ становится разделителем.
		theme.headerBorder = readColor(colors["headerBorder"],
			theme.headerBorder.isValid() ? theme.headerBorder
				: theme.bubbleBorder, filePath, "headerBorder");
		theme.authorText = readColor(colors["authorText"], theme.authorText,
			filePath, "authorText");
		theme.timeText = readColor(colors["timeText"], theme.timeText,
			filePath, "timeText");
		theme.inputBackground = readColor(colors["inputBackground"],
			theme.inputBackground, filePath, "inputBackground");
		theme.inputBorder = readColor(colors["inputBorder"], theme.inputBorder,
			filePath, "inputBorder");
		theme.accent = readColor(colors["accent"], theme.accent, filePath, "accent");

		const auto metrics = section["metrics"];
		// Заливка выключена по умолчанию: карточки прозрачны, пока тема не
		// включит её признаком или не задаст цвет напрямую.
		theme.bubbleFilled = readBool(metrics["bubbleFilled"],
			theme.bubbleFilled, filePath, "bubbleFilled");
		theme.bubbleWidthRatio = readDouble(metrics["bubbleWidthRatio"],
			theme.bubbleWidthRatio, filePath, "bubbleWidthRatio");
		theme.bubblePadding = readInt(metrics["bubblePadding"],
			theme.bubblePadding, filePath, "bubblePadding");
		theme.bubbleSpacing = readInt(metrics["bubbleSpacing"],
			theme.bubbleSpacing, filePath, "bubbleSpacing");
		theme.bubbleBorderWidth = readInt(metrics["bubbleBorderWidth"],
			theme.bubbleBorderWidth, filePath, "bubbleBorderWidth");
		theme.borderInsets = readInt(metrics["borderInsets"],
			theme.borderInsets, filePath, "borderInsets");
		theme.headerBorderWidth = readInt(metrics["headerBorderWidth"],
			theme.headerBorderWidth, filePath, "headerBorderWidth");
		theme.headerStripeWidth = readInt(metrics["headerStripeWidth"],
			theme.headerStripeWidth, filePath, "headerStripeWidth");
		theme.headerPadding = readInt(metrics["headerPadding"],
			theme.headerPadding, filePath, "headerPadding");
		theme.cornerRadius = readInt(metrics["cornerRadius"],
			theme.cornerRadius, filePath, "cornerRadius");

		theme.textFont = readFont(section["textFont"], theme.textFont);

		theme.ownAccent = readColor(colors["ownAccent"], theme.ownAccent,
			filePath, "ownAccent");
		// Порядок цветов задаёт, кому какой достанется: список читается как
		// палитра темы, а не как набор равнозначных ключей.
		if (const auto palette = colors["participants"];
			palette && palette.IsSequence() && palette.size() > 0) {
			QVector<QColor> loaded;
			for (std::size_t i = 0; i < palette.size(); i++) {
				const QColor color(QString::fromStdString(
					palette[i].as<std::string>("")));
				if (!color.isValid()) {
					qWarning() << "ChatTheme: invalid participant color in"
						<< filePath;
					continue;
				}
				loaded.append(color);
			}
			if (!loaded.isEmpty()) {
				theme.participantColors = loaded;
			}
		}
	}
	catch (const std::exception& ex) {
		qWarning() << "ChatTheme: cannot read" << filePath << ex.what();
		return ChatTheme();
	}

	// Содержимое карточек оформляет лента, поэтому соседний feed.yaml
	// читается здесь же: документ чата не должен знать о двух темах.
	const QString feedPath = QFileInfo(filePath).dir().filePath(
		QStringLiteral("feed.yaml"));
	if (QFileInfo::exists(feedPath)) {
		theme.contentTheme = Feed::Theme::loadFromFile(feedPath);
		theme.contentThemeLoaded = true;
	}

	return theme;
}
