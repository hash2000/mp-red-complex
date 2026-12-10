#include "Libs/Net/relay/relay_protocol.h"

namespace {

constexpr char kRelayMagic[] = "RCR1";
constexpr int kRelayMagicSize = 4;
constexpr int kRelayHeaderSize = 10; // magic + version + type + body length
constexpr quint8 kRelayVersion = 1;
constexpr int kMaxBodySize = 1024 * 1024;
constexpr int kMaxAppIdSize = 128;
constexpr int kPeerBytes = 16;

QByteArray rawPeerId(const PeerId& peer) {
	const auto bytes = QByteArray::fromHex(peer);
	return bytes.size() == kPeerBytes ? bytes : QByteArray();
}

PeerId peerIdFromRaw(const QByteArray& raw) {
	return raw.size() == kPeerBytes ? raw.toHex() : PeerId();
}

bool readPeer(const QByteArray& body, int& offset, PeerId* peer, QString* error) {
	if (body.size() - offset < kPeerBytes) {
		if (error) {
			*error = QStringLiteral("Кадр релея короче peerId.");
		}
		return false;
	}
	*peer = peerIdFromRaw(body.mid(offset, kPeerBytes));
	offset += kPeerBytes;
	return true;
}

} // namespace

QByteArray encodeRelayFrame(const RelayFrame& frame) {
	QByteArray body;

	switch (frame.type) {
	case RelayFrameType::Hello: {
		const auto raw = rawPeerId(frame.peer);
		body.append(raw);
		const auto appId = frame.appId.left(kMaxAppIdSize);
		body.append(static_cast<char>(appId.size() & 0xff));
		body.append(static_cast<char>((appId.size() >> 8) & 0xff));
		body.append(appId);
		break;
	}
	case RelayFrameType::HelloAck:
		break;
	case RelayFrameType::Connect:
	case RelayFrameType::Incoming:
	case RelayFrameType::Connected:
	case RelayFrameType::Close:
		body.append(rawPeerId(frame.peer));
		break;
	case RelayFrameType::Data:
		body.append(rawPeerId(frame.peer));
		body.append(frame.payload.left(kMaxBodySize - kPeerBytes));
		break;
	case RelayFrameType::Error:
		body.append(frame.message.toUtf8());
		break;
	}

	QByteArray packet;
	packet.append(kRelayMagic, kRelayMagicSize);
	packet.append(static_cast<char>(kRelayVersion));
	packet.append(static_cast<char>(frame.type));
	const auto bodySize = static_cast<quint32>(body.size());
	packet.append(static_cast<char>(bodySize & 0xff));
	packet.append(static_cast<char>((bodySize >> 8) & 0xff));
	packet.append(static_cast<char>((bodySize >> 16) & 0xff));
	packet.append(static_cast<char>((bodySize >> 24) & 0xff));
	packet.append(body);
	return packet;
}

bool decodeRelayFrame(const QByteArray& buffer, RelayFrame* frame, int* consumed,
	QString* error) {
	if (!frame || !consumed) {
		return false;
	}
	if (buffer.size() < kRelayHeaderSize) {
		return false;
	}
	if (buffer.left(kRelayMagicSize) != QByteArray(kRelayMagic, kRelayMagicSize)) {
		if (error) {
			*error = QStringLiteral("Неверный magic кадра релея.");
		}
		return false;
	}

	const quint8 version = static_cast<quint8>(buffer.at(4));
	if (version != kRelayVersion) {
		if (error) {
			*error = QStringLiteral("Неподдерживаемая версия релея: %1").arg(version);
		}
		return false;
	}

	const auto type = static_cast<RelayFrameType>(static_cast<quint8>(buffer.at(5)));
	const auto bodySize = static_cast<quint32>(static_cast<quint8>(buffer.at(6)))
		| (static_cast<quint32>(static_cast<quint8>(buffer.at(7))) << 8)
		| (static_cast<quint32>(static_cast<quint8>(buffer.at(8))) << 16)
		| (static_cast<quint32>(static_cast<quint8>(buffer.at(9))) << 24);
	if (bodySize > static_cast<quint32>(kMaxBodySize)) {
		if (error) {
			*error = QStringLiteral("Слишком большой кадр релея.");
		}
		return false;
	}
	if (buffer.size() < kRelayHeaderSize + static_cast<int>(bodySize)) {
		return false;
	}

	const auto body = buffer.mid(kRelayHeaderSize, static_cast<int>(bodySize));
	frame->type = type;
	frame->peer.clear();
	frame->appId.clear();
	frame->payload.clear();
	frame->message.clear();

	int offset = 0;
	switch (type) {
	case RelayFrameType::Hello: {
		if (!readPeer(body, offset, &frame->peer, error)) {
			return false;
		}
		if (body.size() - offset < 2) {
			if (error) {
				*error = QStringLiteral("Hello без длины appId.");
			}
			return false;
		}
		const auto appIdSize = static_cast<quint16>(
			static_cast<quint8>(body.at(offset))
			| (static_cast<quint16>(static_cast<quint8>(body.at(offset + 1))) << 8));
		offset += 2;
		if (appIdSize > kMaxAppIdSize || body.size() - offset < appIdSize) {
			if (error) {
				*error = QStringLiteral("Некорректный appId в Hello.");
			}
			return false;
		}
		frame->appId = body.mid(offset, appIdSize);
		break;
	}
	case RelayFrameType::HelloAck:
		break;
	case RelayFrameType::Connect:
	case RelayFrameType::Incoming:
	case RelayFrameType::Connected:
	case RelayFrameType::Close:
		if (!readPeer(body, offset, &frame->peer, error)) {
			return false;
		}
		break;
	case RelayFrameType::Data:
		if (!readPeer(body, offset, &frame->peer, error)) {
			return false;
		}
		frame->payload = body.mid(offset);
		break;
	case RelayFrameType::Error:
		frame->message = QString::fromUtf8(body);
		break;
	default:
		if (error) {
			*error = QStringLiteral("Неизвестный тип кадра релея: %1").arg(int(type));
		}
		return false;
	}

	*consumed = kRelayHeaderSize + static_cast<int>(bodySize);
	return true;
}
