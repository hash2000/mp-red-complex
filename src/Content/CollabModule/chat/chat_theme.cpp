#include "Content/CollabModule/chat/chat_theme.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>

#include <yaml-cpp/yaml.h>

#include <exception>

namespace {

constexpr const char* kSection = "chat";
constexpr const char* kThemeFileName = "chat.yaml";

/// Необязательный ключ узла.
///
/// Константный `operator[]` в yaml-cpp бросает исключение на отсутствующем
/// ключе, а тема вправе задать только часть полей: поэтому ключ ищется по
/// карте явно, а отсутствие — это пустой узел, а не ошибка чтения файла.
YAML::Node missing() {
	return YAML::Node(YAML::NodeType::Undefined);
}

YAML::Node field(const YAML::Node& node, const char* name) {
	if (!node || !node.IsMap()) {
		return missing();
	}

	for (const auto& entry : node) {
		if (entry.first.IsScalar() && entry.first.Scalar() == name) {
			return entry.second;
		}
	}
	return missing();
}

QColor readColor(const YAML::Node& node, const QColor& fallback,
	const QString& filePath, const char* key) {
	if (!node || !node.IsScalar()) {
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
	if (!node || !node.IsScalar()) {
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
	if (!node || !node.IsScalar()) {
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
	if (field(node, "family")) {
		font.setFamily(QString::fromStdString(field(node, "family").as<std::string>()));
	}
	if (field(node, "size")) {
		font.setPointSize(field(node, "size").as<int>());
	}
	return font;
}

double readDouble(const YAML::Node& node, double fallback,
	const QString& filePath, const char* key) {
	if (!node || !node.IsScalar()) {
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
	int endInset, Qt::PenStyle pen = Qt::SolidLine) {
	Feed::BorderLine border;
	border.color = color;
	border.width = qMax(0, width);
	border.pen = pen;
	border.startInset = qMax(0, startInset);
	border.endInset = qMax(0, endInset);
	return border;
}

/// Стиль линии по имени из YAML: `solid`, `dash`, `dot`, `dashdot`.
Qt::PenStyle readPenStyle(const YAML::Node& node, const Qt::PenStyle fallback,
	const QString& filePath, const char* key) {
	if (!node || !node.IsScalar()) {
		return fallback;
	}

	const QString value = QString::fromStdString(node.as<std::string>(""))
		.trimmed().toLower();
	if (value == QStringLiteral("solid")) {
		return Qt::SolidLine;
	}
	if (value == QStringLiteral("dash")) {
		return Qt::DashLine;
	}
	if (value == QStringLiteral("dot")) {
		return Qt::DotLine;
	}
	if (value == QStringLiteral("dashdot")) {
		return Qt::DashDotLine;
	}
	if (value == QStringLiteral("dashdotdot")) {
		return Qt::DashDotDotLine;
	}
	if (value == QStringLiteral("none")) {
		return Qt::NoPen;
	}

	qWarning() << "ChatTheme: unknown line style" << key << "in" << filePath;
	return fallback;
}

/// Чтение одной стороны карточки из её YAML-описания.
void readLine(const YAML::Node& node, ChatTheme::ChatLine& target,
	const QString& filePath, const char* key) {
	if (!node || node.IsNull()) {
		return;
	}

	// Сокращённая запись: `bottom: false` или `bottom: "#3c3c3c"`.
	if (node.IsScalar()) {
		target.set = true;
		const QString scalar = QString::fromStdString(node.as<std::string>(""))
			.trimmed();
		if (scalar.compare(QStringLiteral("false"), Qt::CaseInsensitive) == 0
			|| scalar.compare(QStringLiteral("off"), Qt::CaseInsensitive) == 0
			|| scalar.compare(QStringLiteral("none"), Qt::CaseInsensitive) == 0) {
			target.enabled = false;
			return;
		}

		if (scalar.compare(QStringLiteral("accent"), Qt::CaseInsensitive) == 0) {
			target.accentColor = true;
			target.enabled = true;
			return;
		}

		const QColor color(scalar);
		if (color.isValid()) {
			target.color = color;
			target.enabled = true;
			return;
		}

		qWarning() << "ChatTheme: invalid line value" << key << "in" << filePath;
		return;
	}

	if (!node.IsMap()) {
		return;
	}

	target.set = true;
	target.enabled = readBool(field(node, "enabled"), target.enabled, filePath,
		key);

	// Значение `accent` вместо цвета — линия окрашивается цветом участника.
	const YAML::Node colorNode = field(node, "color");
	const QString colorValue = colorNode
		? QString::fromStdString(colorNode.as<std::string>(""))
			.trimmed().toLower() : QString();
	if (colorValue == QStringLiteral("accent")) {
		target.accentColor = true;
	}
	else {
		target.color = readColor(colorNode, target.color, filePath, key);
	}
	target.width = readInt(field(node, "width"), target.width, filePath, key);
	target.pen = readPenStyle(field(node, "style"), target.pen, filePath, key);
	target.startInset = readInt(field(node, "startInset"), target.startInset,
		filePath, key);
	target.endInset = readInt(field(node, "endInset"), target.endInset, filePath,
		key);
}

/// Чтение заливки и линий одной карточки.
void readCard(const YAML::Node& node, ChatTheme::ChatCard& target,
	const QString& filePath, const char* key) {
	if (!node || !node.IsMap()) {
		return;
	}

	target.fillSet = true;
	target.filled = readBool(field(node, "filled"), target.filled, filePath, key);
	target.background = readColor(field(node, "background"), target.background,
		filePath, key);
	target.ownBackground = readColor(field(node, "ownBackground"),
		target.ownBackground, filePath, key);
	target.otherBackground = readColor(field(node, "otherBackground"),
		target.otherBackground, filePath, key);

	const YAML::Node borders = field(node, "borders");
	readLine(field(borders, "top"), target.top, filePath, "top");
	readLine(field(borders, "bottom"), target.bottom, filePath, "bottom");
	readLine(field(borders, "left"), target.left, filePath, "left");
	readLine(field(borders, "right"), target.right, filePath, "right");

	// Отступы и скругление можно задать отдельной карточке: у шапки они
	// свои, и тема не должна вынуждать править общие значения.
	if (const YAML::Node padding = field(node, "padding")) {
		target.hasPadding = true;
		target.padding = QMargins(
			readInt(field(padding, "left"), target.padding.left(), filePath, key),
			readInt(field(padding, "top"), target.padding.top(), filePath, key),
			readInt(field(padding, "right"), target.padding.right(), filePath, key),
			readInt(field(padding, "bottom"), target.padding.bottom(), filePath, key));
	}
	target.radius = readInt(field(node, "radius"), target.radius, filePath, key);
}

} // namespace

ChatTheme::ChatLine ChatTheme::ChatLine::make(bool enabled, const QColor& color,
	int width, Qt::PenStyle pen) {
	ChatLine lineValue;
	lineValue.set = true;
	lineValue.enabled = enabled;
	lineValue.color = color;
	lineValue.width = qMax(0, width);
	lineValue.pen = pen;
	return lineValue;
}

ChatTheme::ChatLine ChatTheme::hiddenLine() {
	return ChatLine::make(false, QColor(), 0, Qt::NoPen);
}

ChatTheme::ChatLine* ChatTheme::ChatCard::side(const QString& name) {
	const QString key = name.trimmed().toLower();
	if (key == QStringLiteral("top")) {
		return &top;
	}
	if (key == QStringLiteral("bottom")) {
		return &bottom;
	}
	if (key == QStringLiteral("left")) {
		return &left;
	}
	if (key == QStringLiteral("right")) {
		return &right;
	}
	return nullptr;
}

const ChatTheme::ChatLine* ChatTheme::ChatCard::side(const QString& name) const {
	return const_cast<ChatCard*>(this)->side(name);
}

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

Feed::BorderLine ChatTheme::resolveLine(const ChatLine& lineValue,
	const Feed::BorderLine& fallback, const QColor& accentColor) const {
	if (!lineValue.set) {
		return fallback;
	}
	if (!lineValue.enabled || lineValue.pen == Qt::NoPen) {
		return Feed::BorderLine();
	}

	const QColor color = lineValue.accentColor ? accentColor
		: (lineValue.color.isValid() ? lineValue.color : fallback.color);
	const int inset = qMax(0, borderInsets);
	const int start = lineValue.startInset >= 0
		? lineValue.startInset : inset;
	const int end = lineValue.endInset >= 0 ? lineValue.endInset : inset;
	return line(color, lineValue.width, start, end, lineValue.pen);
}

QColor ChatTheme::cardFill(const ChatCard& card, bool own,
	const QColor& fallback) const {
	// Порядок важности: свой пузырь (own/other), общий цвет карточки, затем
	// значение по умолчанию от старого признака `filled`.
	if (own && card.ownBackground.isValid()) {
		return card.ownBackground;
	}
	if (!own && card.otherBackground.isValid()) {
		return card.otherBackground;
	}
	if (card.background.isValid()) {
		return card.background;
	}
	return card.filled ? fallback : QColor();
}

QMargins ChatTheme::cardPadding(const ChatCard& card,
	const QMargins& fallback) const {
	return card.hasPadding ? card.padding : fallback;
}

int ChatTheme::cardRadius(const ChatCard& card) const {
	return card.radius >= 0 ? card.radius : cornerRadius;
}

Feed::CardStyle ChatTheme::bubbleStyle(bool own) const {
	Feed::CardStyle style;

	// Заливка: явно заданная в карточке тела, иначе — старые поля темы
	// (`bubbleFilled` и `bubbleBackground`).
	if (bubble.fillSet) {
		style.background = cardFill(bubble, own, own ? ownBubble : otherBubble);
	}
	else if (bubbleBackground.isValid()) {
		style.background = bubbleBackground;
	}
	else if (bubbleFilled) {
		style.background = own ? ownBubble : otherBubble;
	}

	// Рамка обводит карточку целиком, но её линии не упираются в скругление:
	// отступы задаёт тема, и они одинаковы у всех четырёх сторон.
	const QColor lineColor = bubbleBorder.isValid() ? bubbleBorder
		: accent.darker(200);
	const int inset = qMax(0, borderInsets);
	const Feed::BorderLine border = line(lineColor, bubbleBorderWidth, inset,
		inset);
	style.top = resolveLine(bubble.top, border, accent);
	style.bottom = resolveLine(bubble.bottom, border, accent);
	style.left = resolveLine(bubble.left, border, accent);
	style.right = resolveLine(bubble.right, border, accent);

	style.padding = cardPadding(bubble, QMargins(bubblePadding, bubblePadding,
		bubblePadding, bubblePadding));
	style.radius = cardRadius(bubble);
	return style;
}

Feed::CardStyle ChatTheme::headerStyle(const QColor& accentColor) const {
	Feed::CardStyle style;
	style.background = header.fillSet
		? cardFill(header, false, otherBubble) : headerBackground;

	const QColor lineColor = headerBorder.isValid()
		? headerBorder : (bubbleBorder.isValid() ? bubbleBorder
			: accent.darker(200));
	const int inset = qMax(0, borderInsets);

	// Верх и бока шапки совпадают с рамкой карточки, а низ становится
	// разделителем между шапкой и телом.
	const Feed::BorderLine border = line(lineColor, headerBorderWidth, inset,
		inset);
	style.top = resolveLine(header.top, border, accentColor);
	style.bottom = resolveLine(header.bottom, border, accentColor);
	style.right = resolveLine(header.right, border, accentColor);

	// Цветная полоса участника слева: видно, кто пишет, не разглядывая ник.
	// Она толще рамки и потому перекрывает её левую линию. Явно заданная
	// левая линия шапки важнее полосы.
	const Feed::BorderLine stripe = line(accentColor, headerStripeWidth, 0, 0);
	style.left = headerStripeWidth > 0
		? resolveLine(header.left, stripe, accentColor)
		: resolveLine(header.left, border, accentColor);

	// Полоса занимает место слева только когда она есть: выключенная тема
	// не должна оставлять пустую полосу отступа. Толстая линия из секции
	// `cards` тоже требует места, даже если `headerStripeWidth` равен нулю.
	const int stripeInset = style.left.isVisible()
		? qMax(headerStripeWidth, style.left.width) : 0;
	style.padding = cardPadding(header, QMargins(headerPadding + stripeInset,
		headerPadding, headerPadding, headerPadding));
	style.radius = cardRadius(header);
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
		const auto section = field(root, kSection);
		if (!section || !section.IsMap()) {
			qWarning() << "ChatTheme: no chat section in" << filePath;
			return theme;
		}

		const auto colors = field(section, "colors");
		theme.background = readColor(field(colors, "background"), theme.background,
			filePath, "background");
		theme.ownBubble = readColor(field(colors, "ownBubble"), theme.ownBubble,
			filePath, "ownBubble");
		theme.otherBubble = readColor(field(colors, "otherBubble"), theme.otherBubble,
			filePath, "otherBubble");
		theme.bubbleBackground = readColor(field(colors, "bubbleBackground"),
			theme.bubbleBackground, filePath, "bubbleBackground");
		theme.headerBackground = readColor(field(colors, "headerBackground"),
			theme.headerBackground, filePath, "headerBackground");
		theme.bubbleBorder = readColor(field(colors, "bubbleBorder"), theme.bubbleBorder,
			filePath, "bubbleBorder");
		// Рамка шапки по умолчанию та же, что у карточки: её бока ложатся
		// точно на рамку карточки, а низ становится разделителем.
		theme.headerBorder = readColor(field(colors, "headerBorder"),
			theme.headerBorder.isValid() ? theme.headerBorder
				: theme.bubbleBorder, filePath, "headerBorder");
		theme.authorText = readColor(field(colors, "authorText"), theme.authorText,
			filePath, "authorText");
		theme.timeText = readColor(field(colors, "timeText"), theme.timeText,
			filePath, "timeText");
		theme.inputBackground = readColor(field(colors, "inputBackground"),
			theme.inputBackground, filePath, "inputBackground");
		theme.inputBorder = readColor(field(colors, "inputBorder"), theme.inputBorder,
			filePath, "inputBorder");
		theme.accent = readColor(field(colors, "accent"), theme.accent, filePath, "accent");

		const auto metrics = field(section, "metrics");
		// Заливка выключена по умолчанию: карточки прозрачны, пока тема не
		// включит её признаком или не задаст цвет напрямую.
		theme.bubbleFilled = readBool(field(metrics, "bubbleFilled"),
			theme.bubbleFilled, filePath, "bubbleFilled");
		theme.bubbleWidthRatio = readDouble(field(metrics, "bubbleWidthRatio"),
			theme.bubbleWidthRatio, filePath, "bubbleWidthRatio");
		theme.bubblePadding = readInt(field(metrics, "bubblePadding"),
			theme.bubblePadding, filePath, "bubblePadding");
		theme.bubbleSpacing = readInt(field(metrics, "bubbleSpacing"),
			theme.bubbleSpacing, filePath, "bubbleSpacing");
		theme.bubbleBorderWidth = readInt(field(metrics, "bubbleBorderWidth"),
			theme.bubbleBorderWidth, filePath, "bubbleBorderWidth");
		theme.borderInsets = readInt(field(metrics, "borderInsets"),
			theme.borderInsets, filePath, "borderInsets");
		theme.headerBorderWidth = readInt(field(metrics, "headerBorderWidth"),
			theme.headerBorderWidth, filePath, "headerBorderWidth");
		theme.headerStripeWidth = readInt(field(metrics, "headerStripeWidth"),
			theme.headerStripeWidth, filePath, "headerStripeWidth");
		theme.headerPadding = readInt(field(metrics, "headerPadding"),
			theme.headerPadding, filePath, "headerPadding");
		theme.cornerRadius = readInt(field(metrics, "cornerRadius"),
			theme.cornerRadius, filePath, "cornerRadius");
		theme.stickerMaxWidth = qBound(32, readInt(field(metrics, "stickerMaxWidth"),
			theme.stickerMaxWidth, filePath, "stickerMaxWidth"), 1024);
		theme.stickerMaxHeight = qBound(32, readInt(field(metrics, "stickerMaxHeight"),
			theme.stickerMaxHeight, filePath, "stickerMaxHeight"), 1024);
		theme.stickerPlaceholderHeight = qBound(32,
			readInt(field(metrics, "stickerPlaceholderHeight"),
				theme.stickerPlaceholderHeight, filePath, "stickerPlaceholderHeight"),
			1024);

		// Карточки: заливка, четыре линии, отступы и скругление отдельно для
		// шапки и тела. Ключи `cards` важнее старых `colors`/`metrics`: так
		// тему можно настроить по сторонам, не ломая привычные поля.
		readCard(field(field(section, "cards"), "bubble"), theme.bubble, filePath, "cards.bubble");
		readCard(field(field(section, "cards"), "header"), theme.header, filePath, "cards.header");

		theme.textFont = readFont(field(section, "textFont"), theme.textFont);

		theme.ownAccent = readColor(field(colors, "ownAccent"), theme.ownAccent,
			filePath, "ownAccent");
		// Порядок цветов задаёт, кому какой достанется: список читается как
		// палитра темы, а не как набор равнозначных ключей.
		if (const auto palette = field(colors, "participants");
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
