#pragma once
#include <QByteArray>
#include <QString>

#include <optional>

/// Тип кадра сетевого протокола RedComplex.
enum class FrameType : quint8 {
	Hello = 1,
	HelloAck = 2,
	Error = 3,
	Ping = 4,
	Pong = 5,
	Bye = 6,
	ChannelData = 7,
};

struct HandshakeFrame {
	quint16 major = 1;
	quint16 minor = 0;
	FrameType type = FrameType::Hello;
	QByteArray body;
};

/// Кадр: "RCN1" | major u16 | minor u16 | type u8 | flags u8 | length u32 | body.
class HandshakeFrameCodec {
public:
	static constexpr quint16 kMajor = 1;
	static constexpr quint16 kMinor = 1;
	static constexpr int kHeaderSize = 14;
	static constexpr int kMaxBodySize = 64 * 1024;

	static QByteArray encode(FrameType type, const QByteArray& body,
		quint16 major = kMajor, quint16 minor = kMinor);
	static std::optional<HandshakeFrame> decode(const QByteArray& data,
		QString* error = nullptr);

	static QString typeName(FrameType type);
};
