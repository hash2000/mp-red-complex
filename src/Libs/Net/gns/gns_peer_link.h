#pragma once
#include "Libs/Net/link/i_peer_link.h"

#include <QByteArray>
#include <QQueue>

#include <steam/steamnetworkingsockets.h>

class GnsPeerTransport;

/// IPeerLink поверх одного соединения GNS.
///
/// До перехода в Connected байты копятся в очереди: PeerConnection отправляет
/// Hello сразу после connectTo, а GNS ещё не готов передавать данные.
class GnsPeerLink final : public IPeerLink {
public:
	GnsPeerLink(HSteamNetConnection connection, GnsPeerTransport* transport);
	~GnsPeerLink() override;

	void setReceiver(IPeerLinkReceiver* receiver) override;
	SendStatus send(const QByteArray& data,
		Reliability reliability = Reliability::ReliableOrdered) override;
	void close() override;
	bool isOpen() const override;
	qint64 pendingBytes() const override { return outgoingBytes; }
	std::optional<QPair<QHostAddress, quint16>> remoteEndpoint() const override;

	/// Флаги SendMessageToConnection для надёжности логического канала.
	static int sendFlagsForReliability(Reliability reliability);

	void setConnected();
	void notifyClosed();
	void deliver(const QByteArray& data);
	/// Дослать накопленные кадры в буфер GNS без потерь при LimitExceeded.
	bool flushOutgoing();

	HSteamNetConnection handle() const;

private:
	HSteamNetConnection connection = k_HSteamNetConnection_Invalid;
	GnsPeerTransport* transport = nullptr;
	IPeerLinkReceiver* receiver = nullptr;
	bool open = true;
	bool connected = false;
	QQueue<QByteArray> outgoingQueue;
	qint64 outgoingBytes = 0;
};
