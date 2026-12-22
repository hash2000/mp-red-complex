#include "Libs/Board/board_json.h"

#include <QJsonValue>
#include <QMap>

namespace BoardJson {

QString colorToString(const QColor& color) {
	if (!color.isValid()) {
		return {};
	}
	return color.name(QColor::HexArgb);
}

QColor colorFromString(const QString& value, const QColor& fallback) {
	if (value.trimmed().isEmpty()) {
		return fallback;
	}
	const QColor color = QColor::fromString(value);
	return color.isValid() ? color : fallback;
}

QString scaleModeName(BoardScaleMode mode) {
	return mode == BoardScaleMode::PreserveAspect
		? QStringLiteral("preserve") : QStringLiteral("stretch");
}

std::optional<BoardScaleMode> scaleModeFromName(const QString& value) {
	if (value == QLatin1String("preserve")) {
		return BoardScaleMode::PreserveAspect;
	}
	if (value == QLatin1String("stretch")) {
		return BoardScaleMode::Stretch;
	}
	return std::nullopt;
}

QString captionPlacementName(BoardCaptionPlacement placement) {
	switch (placement) {
	case BoardCaptionPlacement::Inside:
		return QStringLiteral("inside");
	case BoardCaptionPlacement::Above:
		return QStringLiteral("above");
	case BoardCaptionPlacement::Below:
		return QStringLiteral("below");
	}
	return QStringLiteral("below");
}

std::optional<BoardCaptionPlacement> captionPlacementFromName(const QString& value) {
	if (value == QLatin1String("inside")) {
		return BoardCaptionPlacement::Inside;
	}
	if (value == QLatin1String("above")) {
		return BoardCaptionPlacement::Above;
	}
	if (value == QLatin1String("below")) {
		return BoardCaptionPlacement::Below;
	}
	return std::nullopt;
}

QString textAlignName(BoardTextAlign align) {
	switch (align) {
	case BoardTextAlign::Left:
		return QStringLiteral("left");
	case BoardTextAlign::Center:
		return QStringLiteral("center");
	case BoardTextAlign::Right:
		return QStringLiteral("right");
	}
	return QStringLiteral("left");
}

std::optional<BoardTextAlign> textAlignFromName(const QString& value) {
	if (value == QLatin1String("left")) {
		return BoardTextAlign::Left;
	}
	if (value == QLatin1String("center")) {
		return BoardTextAlign::Center;
	}
	if (value == QLatin1String("right")) {
		return BoardTextAlign::Right;
	}
	return std::nullopt;
}

QString verticalAlignName(BoardVerticalAlign align) {
	switch (align) {
	case BoardVerticalAlign::Top:
		return QStringLiteral("top");
	case BoardVerticalAlign::Middle:
		return QStringLiteral("middle");
	case BoardVerticalAlign::Bottom:
		return QStringLiteral("bottom");
	}
	return QStringLiteral("top");
}

std::optional<BoardVerticalAlign> verticalAlignFromName(const QString& value) {
	if (value == QLatin1String("top")) {
		return BoardVerticalAlign::Top;
	}
	if (value == QLatin1String("middle")) {
		return BoardVerticalAlign::Middle;
	}
	if (value == QLatin1String("bottom")) {
		return BoardVerticalAlign::Bottom;
	}
	return std::nullopt;
}

QString handleName(BoardCardHandle handle) {
	switch (handle) {
	case BoardCardHandle::TopConnection:
		return QStringLiteral("top");
	case BoardCardHandle::RightConnection:
		return QStringLiteral("right");
	case BoardCardHandle::BottomConnection:
		return QStringLiteral("bottom");
	case BoardCardHandle::LeftConnection:
		return QStringLiteral("left");
	case BoardCardHandle::TopLeftCorner:
		return QStringLiteral("top-left");
	case BoardCardHandle::TopRightCorner:
		return QStringLiteral("top-right");
	case BoardCardHandle::BottomRightCorner:
		return QStringLiteral("bottom-right");
	case BoardCardHandle::BottomLeftCorner:
		return QStringLiteral("bottom-left");
	}
	return QString();
}

std::optional<BoardCardHandle> handleFromName(const QString& value) {
	static const QMap<QString, BoardCardHandle> handles = {
		{ QStringLiteral("top"), BoardCardHandle::TopConnection },
		{ QStringLiteral("right"), BoardCardHandle::RightConnection },
		{ QStringLiteral("bottom"), BoardCardHandle::BottomConnection },
		{ QStringLiteral("left"), BoardCardHandle::LeftConnection },
		{ QStringLiteral("top-left"), BoardCardHandle::TopLeftCorner },
		{ QStringLiteral("top-right"), BoardCardHandle::TopRightCorner },
		{ QStringLiteral("bottom-right"), BoardCardHandle::BottomRightCorner },
		{ QStringLiteral("bottom-left"), BoardCardHandle::BottomLeftCorner },
	};
	const auto found = handles.find(value);
	return found == handles.end() ? std::nullopt : std::optional<BoardCardHandle>(*found);
}

QString connectionRoutingName(BoardConnectionRouting routing) {
	switch (routing) {
	case BoardConnectionRouting::Straight:
		return QStringLiteral("straight");
	case BoardConnectionRouting::Curved:
		return QStringLiteral("curved");
	case BoardConnectionRouting::Orthogonal:
		return QStringLiteral("orthogonal");
	}
	return QStringLiteral("straight");
}

std::optional<BoardConnectionRouting> connectionRoutingFromName(
	const QString& value) {
	if (value == QLatin1String("straight")) {
		return BoardConnectionRouting::Straight;
	}
	if (value == QLatin1String("curved")) {
		return BoardConnectionRouting::Curved;
	}
	if (value == QLatin1String("orthogonal")) {
		return BoardConnectionRouting::Orthogonal;
	}
	return std::nullopt;
}

QString lineStyleName(BoardLineStyle style) {
	return style == BoardLineStyle::Dashed
		? QStringLiteral("dashed") : QStringLiteral("solid");
}

std::optional<BoardLineStyle> lineStyleFromName(const QString& value) {
	if (value == QLatin1String("solid")) {
		return BoardLineStyle::Solid;
	}
	if (value == QLatin1String("dashed")) {
		return BoardLineStyle::Dashed;
	}
	return std::nullopt;
}

QString linePointStyleName(BoardLinePointStyle style) {
	switch (style) {
	case BoardLinePointStyle::None:
		return QStringLiteral("none");
	case BoardLinePointStyle::Dot:
		return QStringLiteral("dot");
	case BoardLinePointStyle::Diamond:
		return QStringLiteral("diamond");
	case BoardLinePointStyle::Arrow:
		return QStringLiteral("arrow");
	}
	return QStringLiteral("none");
}

std::optional<BoardLinePointStyle> linePointStyleFromName(const QString& value) {
	if (value == QLatin1String("none")) {
		return BoardLinePointStyle::None;
	}
	if (value == QLatin1String("dot")) {
		return BoardLinePointStyle::Dot;
	}
	if (value == QLatin1String("diamond")) {
		return BoardLinePointStyle::Diamond;
	}
	if (value == QLatin1String("arrow")) {
		return BoardLinePointStyle::Arrow;
	}
	return std::nullopt;
}

bool readDouble(const QJsonObject& object, const QString& key, double& value,
	double fallback) {
	const QJsonValue raw = object.value(key);
	value = raw.isDouble() ? raw.toDouble() : fallback;
	return raw.isDouble();
}

bool readBool(const QJsonObject& object, const QString& key, bool& value,
	bool fallback) {
	const QJsonValue raw = object.value(key);
	value = raw.isBool() ? raw.toBool() : fallback;
	return raw.isBool();
}

} // namespace BoardJson
