#pragma once
#include "Libs/Net/net_types.h"

#include <QByteArray>
#include <QPair>

#include <optional>

class IPeerLinkReceiver {
public:
	virtual ~IPeerLinkReceiver() = default;

	virtual void onLinkData(const QByteArray& data) = 0;
	virtual void onLinkClosed() = 0;
};

/// Абстракция канала передачи байт: loopback в тестах, GNS в приложении.
class IPeerLink {
public:
	virtual ~IPeerLink() = default;

	virtual void setReceiver(IPeerLinkReceiver* receiver) = 0;
	/// Поставить кадр на отправку с заданной надёжностью. Для Unreliable линк
	/// при перегрузке может отбросить кадр и вернуть Backpressure — вызывающий
	/// (`PeerConnection`) решает, считать ли это штатным пропуском по политике
	/// канала или ошибкой надёжной передачи.
	virtual SendStatus send(const QByteArray& data,
		Reliability reliability = Reliability::ReliableOrdered) = 0;
	virtual void close() = 0;
	virtual bool isOpen() const = 0;
	/// Байты, ожидающие фактической передачи в очереди линка (для backpressure).
	virtual qint64 pendingBytes() const = 0;
	/// Удалённый адрес и порт линка, если транспорт их знает.
	virtual std::optional<QPair<QHostAddress, quint16>> remoteEndpoint() const {
		return std::nullopt;
	}
};
