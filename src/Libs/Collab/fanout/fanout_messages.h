#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <optional>

struct FanoutMessage {
	QString type;
	QString service;
	quint64 epoch = 0;
	quint64 topologyRevision = 0;
	QString leaderPeerId;
	QString parentPeerId;
	QString parentEndpoint;
	bool isRelay = false;
	QStringList children;
	QString childPeerId;
	QString reason;
	bool relayAllowed = false;
	quint16 listenPort = 0;
};

QByteArray encodeFanoutMessage(const FanoutMessage& message);
std::optional<FanoutMessage> decodeFanoutMessage(const QByteArray& data,
	QString* error = nullptr);

struct FanoutFrame {
	bool down = false;
	quint8 hops = 0;
	QString service;
	QByteArray origin;
	quint64 seq = 0;
	QByteArray groupFrame;
};

namespace FanoutFrameCodec {

constexpr int kMaxHops = 2;
constexpr int kMaxFrameBytes = 16 * 1024;

bool isFanoutFrame(const QByteArray& bytes);
QByteArray encode(const QString& service, const QByteArray& origin, quint64 seq,
	bool down, quint8 hops, const QByteArray& groupFrame);
std::optional<FanoutFrame> decode(const QByteArray& bytes);

} // namespace FanoutFrameCodec
