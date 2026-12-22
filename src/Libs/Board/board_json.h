#pragma once
#include "Libs/Board/board_types.h"

#include <QColor>
#include <QJsonObject>
#include <QString>

#include <optional>

/// Внутренние помощники JSON-сериализации доски. Не часть публичного API
/// документа: наружу отдаются Board::toJson()/fromJson().
namespace BoardJson {

QString colorToString(const QColor& color);
QColor colorFromString(const QString& value, const QColor& fallback);

QString scaleModeName(BoardScaleMode mode);
std::optional<BoardScaleMode> scaleModeFromName(const QString& value);

QString captionPlacementName(BoardCaptionPlacement placement);
std::optional<BoardCaptionPlacement> captionPlacementFromName(const QString& value);

QString textAlignName(BoardTextAlign align);
std::optional<BoardTextAlign> textAlignFromName(const QString& value);

QString verticalAlignName(BoardVerticalAlign align);
std::optional<BoardVerticalAlign> verticalAlignFromName(const QString& value);

QString handleName(BoardCardHandle handle);
std::optional<BoardCardHandle> handleFromName(const QString& value);

QString connectionRoutingName(BoardConnectionRouting routing);
std::optional<BoardConnectionRouting> connectionRoutingFromName(
	const QString& value);

QString lineStyleName(BoardLineStyle style);
std::optional<BoardLineStyle> lineStyleFromName(const QString& value);
QString linePointStyleName(BoardLinePointStyle style);
std::optional<BoardLinePointStyle> linePointStyleFromName(const QString& value);

bool readDouble(const QJsonObject& object, const QString& key, double& value,
	double fallback);
bool readBool(const QJsonObject& object, const QString& key, bool& value,
	bool fallback);

} // namespace BoardJson
