#include "Libs/Net/protocol/handshake_frame.h"

#include <QtEndian>

namespace {

constexpr char kMagic[4] = { 'R', 'C', 'N', '1' };

} // namespace

QByteArray HandshakeFrameCodec::encode(FrameType type, const QByteArray& body,
	quint16 major, quint16 minor) {
	QByteArray frame;
	frame.reserve(kHeaderSize + body.size());

	frame.append(kMagic, 4);

	QByteArray numbers(4, '\0');
	qToLittleEndian(major, numbers.data());
	qToLittleEndian(minor, numbers.data() + 2);
	frame.append(numbers);

	frame.append(static_cast<char>(type));
	frame.append(static_cast<char>(0)); // flags

	QByteArray length(4, '\0');
	qToLittleEndian(static_cast<quint32>(body.size()), length.data());
	frame.append(length);
	frame.append(body);

	return frame;
}

std::optional<HandshakeFrame> HandshakeFrameCodec::decode(const QByteArray& data,
	QString* error) {
	const auto fail = [error](const QString& message) -> std::optional<HandshakeFrame> {
		if (error) {
			*error = message;
		}
		return std::nullopt;
	};

	if (data.size() < kHeaderSize) {
		return fail(QStringLiteral("Кадр короче заголовка."));
	}
	if (data.left(4) != QByteArray(kMagic, 4)) {
		return fail(QStringLiteral("Неверная сигнатура кадра."));
	}

	HandshakeFrame frame;
	frame.major = qFromLittleEndian<quint16>(data.constData() + 4);
	frame.minor = qFromLittleEndian<quint16>(data.constData() + 6);

	const auto type = static_cast<FrameType>(static_cast<quint8>(data.at(8)));
	switch (type) {
	case FrameType::Hello:
	case FrameType::HelloAck:
	case FrameType::Error:
	case FrameType::Ping:
	case FrameType::Pong:
	case FrameType::Bye:
	case FrameType::ChannelData:
		break;
	default:
		return fail(QStringLiteral("Неизвестный тип кадра."));
	}
	frame.type = type;

	const auto length = qFromLittleEndian<quint32>(data.constData() + 10);
	if (length > static_cast<quint32>(kMaxBodySize)) {
		return fail(QStringLiteral("Тело кадра больше допустимого."));
	}
	if (static_cast<quint32>(data.size() - kHeaderSize) != length) {
		return fail(QStringLiteral("Длина кадра не совпадает с данными."));
	}

	frame.body = data.mid(kHeaderSize);
	return frame;
}

QString HandshakeFrameCodec::typeName(FrameType type) {
	switch (type) {
	case FrameType::Hello:
		return QStringLiteral("Hello");
	case FrameType::HelloAck:
		return QStringLiteral("HelloAck");
	case FrameType::Error:
		return QStringLiteral("Error");
	case FrameType::Ping:
		return QStringLiteral("Ping");
	case FrameType::Pong:
		return QStringLiteral("Pong");
	case FrameType::Bye:
		return QStringLiteral("Bye");
	case FrameType::ChannelData:
		return QStringLiteral("ChannelData");
	}
	return QStringLiteral("Unknown");
}
