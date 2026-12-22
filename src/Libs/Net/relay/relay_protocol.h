#pragma once
#include "Libs/Net/net_types.h"

#include <QByteArray>
#include <QString>

/// Кадры резервного TCP-релея.
///
/// Релей не хранит полезную нагрузку: он только пересылает кадры между
/// зарегистрированными peerId. Формат намеренно простой и не зависит от GNS,
/// чтобы релей можно было поднять там, где SDR/ICE недоступны.
enum class RelayFrameType : quint8 {
	Hello = 1,
	HelloAck = 2,
	Connect = 3,
	Incoming = 4,
	Connected = 5,
	Data = 6,
	Close = 7,
	Error = 8,
};

struct RelayFrame {
	RelayFrameType type = RelayFrameType::Error;
	PeerId peer;                 ///< 32 hex-символа, пусто для HelloAck/Error
	QByteArray appId;
	QByteArray payload;
	QString message;
};

QByteArray encodeRelayFrame(const RelayFrame& frame);

/// Разбирает один кадр из начала buffer. consumed — сколько байт занято.
bool decodeRelayFrame(const QByteArray& buffer, RelayFrame* frame, int* consumed,
	QString* error = nullptr);
