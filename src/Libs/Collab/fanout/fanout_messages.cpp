#include "Libs/Collab/fanout/fanout_messages.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QtEndian>

namespace {

constexpr int kProtocolVersion = 1;

quint64 readUInt64BE(const char* p) {
	return qFromBigEndian<quint64>(reinterpret_cast<const uchar*>(p));
}

void appendUInt64BE(QByteArray& out, quint64 value) {
	uchar buf[8];
	qToBigEndian<quint64>(value, buf);
	out.append(reinterpret_cast<const char*>(buf), 8);
}

} // namespace

QByteArray encodeFanoutMessage(const FanoutMessage& message) {
	QJsonObject object;
	object.insert(QStringLiteral("v"), kProtocolVersion);
	object.insert(QStringLiteral("type"), message.type);
	object.insert(QStringLiteral("service"), message.service);
	object.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(message.epoch)));
	object.insert(QStringLiteral("topologyRevision"),
		QJsonValue(static_cast<qint64>(message.topologyRevision)));
	if (!message.leaderPeerId.isEmpty()) {
		object.insert(QStringLiteral("leaderPeerId"), message.leaderPeerId);
	}
	if (!message.parentPeerId.isEmpty()) {
		object.insert(QStringLiteral("parentPeerId"), message.parentPeerId);
	}
	if (!message.parentEndpoint.isEmpty()) {
		object.insert(QStringLiteral("parentEndpoint"), message.parentEndpoint);
	}
	if (message.isRelay) {
		object.insert(QStringLiteral("isRelay"), true);
	}
	if (!message.children.isEmpty()) {
		QJsonArray array;
		for (const QString& child : message.children) {
			array.append(child);
		}
		object.insert(QStringLiteral("children"), array);
	}
	if (!message.childPeerId.isEmpty()) {
		object.insert(QStringLiteral("childPeerId"), message.childPeerId);
	}
	if (!message.reason.isEmpty()) {
		object.insert(QStringLiteral("reason"), message.reason);
	}
	if (message.type == QLatin1String("fanout-capability")) {
		object.insert(QStringLiteral("relayAllowed"), message.relayAllowed);
		object.insert(QStringLiteral("listenPort"), static_cast<int>(message.listenPort));
	}
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

std::optional<FanoutMessage> decodeFanoutMessage(const QByteArray& data,
	QString* error) {
	const auto doc = QJsonDocument::fromJson(data);
	if (!doc.isObject()) {
		if (error) {
			*error = QStringLiteral("fanout: ожидался JSON-объект.");
		}
		return std::nullopt;
	}
	const QJsonObject object = doc.object();
	if (object.value(QStringLiteral("v")).toInt(0) != kProtocolVersion) {
		if (error) {
			*error = QStringLiteral("fanout: неподдерживаемая версия.");
		}
		return std::nullopt;
	}
	FanoutMessage message;
	message.type = object.value(QStringLiteral("type")).toString();
	static const QSet<QString> knownTypes = {
		QStringLiteral("fanout-offer"), QStringLiteral("fanout-accept"),
		QStringLiteral("fanout-decline"), QStringLiteral("fanout-assign"),
		QStringLiteral("fanout-attach"), QStringLiteral("fanout-attached"),
		QStringLiteral("fanout-detach"), QStringLiteral("fanout-capability")
	};
	if (!knownTypes.contains(message.type)) {
		if (error) {
			*error = QStringLiteral("fanout: неизвестный тип сообщения.");
		}
		return std::nullopt;
	}
	message.service = object.value(QStringLiteral("service")).toString();
	if (message.service.isEmpty()) {
		if (error) {
			*error = QStringLiteral("fanout: пустой service.");
		}
		return std::nullopt;
	}
	message.epoch = static_cast<quint64>(object.value(QStringLiteral("epoch")).toInteger(0));
	message.topologyRevision = static_cast<quint64>(
		object.value(QStringLiteral("topologyRevision")).toInteger(0));
	message.leaderPeerId = object.value(QStringLiteral("leaderPeerId")).toString();
	message.parentPeerId = object.value(QStringLiteral("parentPeerId")).toString();
	message.parentEndpoint = object.value(QStringLiteral("parentEndpoint")).toString();
	message.isRelay = object.value(QStringLiteral("isRelay")).toBool(false);
	for (const auto& value : object.value(QStringLiteral("children")).toArray()) {
		const QString child = value.toString().trimmed().toLower();
		if (!child.isEmpty()) {
			message.children.append(child);
		}
	}
	message.childPeerId = object.value(QStringLiteral("childPeerId")).toString();
	message.reason = object.value(QStringLiteral("reason")).toString();
	message.relayAllowed = object.value(QStringLiteral("relayAllowed")).toBool(false);
	message.listenPort = static_cast<quint16>(object.value(QStringLiteral("listenPort")).toInt(0));
	return message;
}

namespace FanoutFrameCodec {

bool isFanoutFrame(const QByteArray& bytes) {
	return bytes.size() >= 4 && bytes.startsWith(QByteArrayLiteral("RCF1"));
}

QByteArray encode(const QString& service, const QByteArray& origin, quint64 seq,
	bool down, quint8 hops, const QByteArray& groupFrame) {
	const QByteArray serviceBytes = service.toUtf8();
	if (origin.size() != 32 || serviceBytes.isEmpty()
		|| serviceBytes.size() > 65535 || groupFrame.isEmpty()) {
		return {};
	}
	QByteArray out;
	out.reserve(4 + 1 + 1 + 2 + serviceBytes.size() + 32 + 8 + groupFrame.size());
	out.append("RCF1", 4);
	out.append(static_cast<char>(down ? 1 : 0));
	out.append(static_cast<char>(hops));
	uchar lenBuf[2];
	qToBigEndian<quint16>(static_cast<quint16>(serviceBytes.size()), lenBuf);
	out.append(reinterpret_cast<const char*>(lenBuf), 2);
	out.append(serviceBytes);
	out.append(origin);
	appendUInt64BE(out, seq);
	out.append(groupFrame);
	if (out.size() > kMaxFrameBytes) {
		return {};
	}
	return out;
}

std::optional<FanoutFrame> decode(const QByteArray& bytes) {
	if (!isFanoutFrame(bytes) || bytes.size() < 4 + 1 + 1 + 2 + 32 + 8
		|| bytes.size() > kMaxFrameBytes) {
		return std::nullopt;
	}
	const quint8 hops = static_cast<quint8>(bytes.at(5));
	if (hops > static_cast<quint8>(kMaxHops)) {
		return std::nullopt;
	}
	const quint16 serviceLen = qFromBigEndian<quint16>(
		reinterpret_cast<const uchar*>(bytes.constData() + 6));
	const int headerFixed = 4 + 1 + 1 + 2;
	if (serviceLen == 0
		|| bytes.size() < headerFixed + serviceLen + 32 + 8) {
		return std::nullopt;
	}
	const QByteArray origin = bytes.mid(headerFixed + serviceLen, 32);
	for (const char c : origin) {
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
			return std::nullopt;
		}
	}
	FanoutFrame frame;
	frame.down = (static_cast<quint8>(bytes.at(4)) & 1) != 0;
	frame.hops = hops;
	frame.service = QString::fromUtf8(bytes.constData() + headerFixed, serviceLen);
	frame.origin = origin;
	const int seqOffset = headerFixed + serviceLen + 32;
	frame.seq = readUInt64BE(bytes.constData() + seqOffset);
	const int groupOffset = seqOffset + 8;
	frame.groupFrame = bytes.mid(groupOffset);
	if (frame.groupFrame.isEmpty() || !frame.groupFrame.startsWith(QByteArrayLiteral("CGRP"))) {
		return std::nullopt;
	}
	return frame;
}

} // namespace FanoutFrameCodec
