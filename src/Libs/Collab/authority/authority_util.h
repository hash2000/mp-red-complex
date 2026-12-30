#pragma once

#include "Libs/Net/net_types.h"

#include <QByteArray>
#include <QString>

namespace AuthorityIds {

inline QString peerKey(const QString& text) {
	QString trimmed = text.trimmed();
	if (trimmed.startsWith(QLatin1String("peer:"))) {
		trimmed = trimmed.mid(5).trimmed();
	}
	const QByteArray normalized = normalizePeerId(trimmed.toLatin1());
	if (!normalized.isEmpty()) {
		return QString::fromLatin1(normalized);
	}
	return trimmed;
}

inline bool isCanonicalPeerHex(const QString& text) {
	return !normalizePeerId(text.trimmed().toLatin1()).isEmpty();
}

inline QString successorSubject(const QString& text) {
	const QString trimmed = text.trimmed();
	if (trimmed.isEmpty()) {
		return {};
	}
	if (trimmed.startsWith(QLatin1String("user:"))
		|| trimmed.startsWith(QLatin1String("peer:"))) {
		return trimmed;
	}
	return QStringLiteral("user:") + trimmed;
}

inline QString userHashFromSubject(const QString& subject) {
	const QString trimmed = subject.trimmed();
	if (trimmed.startsWith(QLatin1String("user:"))) {
		return trimmed.mid(5).trimmed();
	}
	return trimmed;
}

inline bool sameSuccessorSubject(const QString& a, const QString& b) {
	const QString sa = successorSubject(a);
	const QString sb = successorSubject(b);
	if (sa.isEmpty() || sb.isEmpty()) {
		return false;
	}
	if (sa == sb) {
		return true;
	}
	return userHashFromSubject(sa) == userHashFromSubject(sb)
		&& userHashFromSubject(sa).size() >= 16;
}

} // namespace AuthorityIds
