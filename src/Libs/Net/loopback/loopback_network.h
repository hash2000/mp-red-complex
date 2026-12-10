#pragma once
#include "Libs/Net/net_types.h"

#include <QVector>

class LoopbackTransport;

/// Общая «сеть» loopback-транспортов: реестр пиров и точки подключения.
/// Нужна для тестов контракта и рукопожатия без сокетов.
class LoopbackNetwork {
public:
	quint16 nextPort();

	void add(LoopbackTransport* transport);
	void remove(LoopbackTransport* transport);
	QVector<LoopbackTransport*> transports() const;
	LoopbackTransport* find(const PeerId& peerId) const;

private:
	QVector<LoopbackTransport*> members;
	quint16 port = 47000;
};
