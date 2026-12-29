#pragma once
#include "Libs/Net/net_types.h"

/// Логический канал пира: надёжность и ограничение размера задаёт транспорт,
/// полезную нагрузку — вызывающий.
class IPeerChannel {
public:
	virtual ~IPeerChannel() = default;

	virtual ChannelId id() const = 0;
	virtual QString name() const = 0;
	virtual bool isOpen() const = 0;

	/// Неблокирующая отправка. payload копируется. Для Unreliable отбрасывание
	/// при перегрузке считается штатным: возвращается Ok, а число пропусков
	/// отражается в `stats().messagesDropped`.
	virtual SendStatus send(const QByteArray& payload, Reliability reliability) = 0;
	virtual SendStatus send(const QByteArray& payload) = 0;

	/// Байты, ждущие отправки: для backpressure и адаптивного битрейта.
	virtual qint64 pendingBytes() const = 0;
	virtual quint32 maxPayloadBytes() const = 0;
	virtual ChannelStats stats() const = 0;
};
