#include "Libs/Feed/formats/feed_card_format.h"

namespace Feed {

QString IFeedCardFormat::mimeType() const {
	return QStringLiteral("text/plain");
}

QString IFeedCardFormat::serializeText(const QString& plainText) const {
	return plainText;
}

} // namespace Feed
