#include "Libs/Net/nat/stun_client.h"

#include <QHostInfo>
#include <QNetworkDatagram>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTimer>
#include <QUdpSocket>
#include <QtEndian>

#include <cstring>

namespace {

constexpr quint32 kStunMagicCookie = 0x2112a442u;
constexpr quint16 kBindingRequest = 0x0001;
constexpr quint16 kBindingSuccess = 0x0101;
constexpr quint16 kAttrMappedAddress = 0x0001;
constexpr quint16 kAttrXorMappedAddress = 0x0020;

QByteArray randomTransactionId() {
	QByteArray id(12, '\0');
	for (int i = 0; i < id.size(); ++i) {
		id[i] = static_cast<char>(QRandomGenerator::system()->bounded(256));
	}
	return id;
}

bool parseMappedAttribute(const uchar* data, quint16 length, bool xorMapped,
	const uchar* txId, QHostAddress* address, quint16* port) {
	if (length < 8) {
		return false;
	}
	const quint8 family = data[1];
	quint16 parsedPort = 0;
	if (xorMapped) {
		parsedPort = static_cast<quint16>(qFromBigEndian<quint16>(data + 2)
			^ (kStunMagicCookie >> 16));
	}
	else {
		parsedPort = qFromBigEndian<quint16>(data + 2);
	}
	if (parsedPort == 0) {
		return false;
	}

	if (family == 0x01) {
		if (length < 8) {
			return false;
		}
		quint32 rawIp = qFromBigEndian<quint32>(data + 4);
		if (xorMapped) {
			rawIp ^= kStunMagicCookie;
		}
		if (address) {
			*address = QHostAddress(rawIp);
		}
	}
	else if (family == 0x02) {
		if (length < 20) {
			return false;
		}
		QByteArray ipBytes(16, '\0');
		if (xorMapped) {
			QByteArray mask(16, '\0');
			qToBigEndian<quint32>(kStunMagicCookie,
				reinterpret_cast<uchar*>(mask.data()));
			std::memcpy(mask.data() + 4, txId, 12);
			const uchar* maskPtr = reinterpret_cast<const uchar*>(mask.constData());
			for (int i = 0; i < 16; ++i) {
				ipBytes[i] = static_cast<char>(data[4 + i] ^ maskPtr[i]);
			}
		}
		else {
			std::memcpy(ipBytes.data(), data + 4, 16);
		}
		if (address) {
			*address = QHostAddress(ipBytes);
		}
	}
	else {
		return false;
	}
	if (port) {
		*port = parsedPort;
	}
	return true;
}

} // namespace

QByteArray StunCodec::buildBindingRequest(const QByteArray& transactionId) {
	if (transactionId.size() != 12) {
		return {};
	}
	QByteArray packet(20, '\0');
	uchar* ptr = reinterpret_cast<uchar*>(packet.data());
	qToBigEndian<quint16>(kBindingRequest, ptr);
	qToBigEndian<quint16>(0, ptr + 2);
	qToBigEndian<quint32>(kStunMagicCookie, ptr + 4);
	std::memcpy(ptr + 8, transactionId.constData(), 12);
	return packet;
}

bool StunCodec::parseBindingResponse(const QByteArray& datagram,
	const QByteArray& transactionId, QHostAddress* address, quint16* port) {
	if (transactionId.size() != 12 || datagram.size() < 20) {
		return false;
	}
	const uchar* ptr = reinterpret_cast<const uchar*>(datagram.constData());
	if (qFromBigEndian<quint16>(ptr) != kBindingSuccess) {
		return false;
	}
	const quint16 messageLength = qFromBigEndian<quint16>(ptr + 2);
	if (qFromBigEndian<quint32>(ptr + 4) != kStunMagicCookie
		|| std::memcmp(ptr + 8, transactionId.constData(), 12) != 0
		|| datagram.size() < 20 + int(messageLength)) {
		return false;
	}

	const uchar* attr = ptr + 20;
	const uchar* end = attr + messageLength;
	QHostAddress fallbackAddress;
	quint16 fallbackPort = 0;
	bool hasFallback = false;
	while (attr + 4 <= end) {
		const quint16 type = qFromBigEndian<quint16>(attr);
		const quint16 length = qFromBigEndian<quint16>(attr + 2);
		if (attr + 4 + length > end) {
			return false;
		}
		if (type == kAttrXorMappedAddress
			&& parseMappedAttribute(attr + 4, length, true,
				ptr + 8, address, port)) {
			return true;
		}
		if (type == kAttrMappedAddress && !hasFallback
			&& parseMappedAttribute(attr + 4, length, false, nullptr,
				&fallbackAddress, &fallbackPort)) {
			hasFallback = true;
		}
		const quint16 padded = static_cast<quint16>((length + 3) & ~quint16(3));
		attr += 4 + padded;
	}
	if (hasFallback) {
		if (address) {
			*address = fallbackAddress;
		}
		if (port) {
			*port = fallbackPort;
		}
		return true;
	}
	return false;
}

class StunClient::Private {
public:
	StunClient* q = nullptr;
	StunObservation current;
	QUdpSocket* socket = nullptr;
	QTimer* timer = nullptr;
	QHash<QByteArray, QString> pendingTx;
	int generation = 0;

	explicit Private(StunClient* owner) : q(owner) {
		timer = new QTimer(q);
		timer->setSingleShot(true);
		QObject::connect(timer, &QTimer::timeout, q, [this] {
			if (current.valid || pendingTx.isEmpty()) {
				return;
			}
			pendingTx.clear();
			current.error = QStringLiteral("STUN-серверы не ответили вовремя.");
			emit q->observationChanged();
		});
	}

	void stop() {
		++generation;
		timer->stop();
		pendingTx.clear();
		if (socket) {
			QUdpSocket* old = socket;
			socket = nullptr;
			QObject::disconnect(old, nullptr, q, nullptr);
			old->close();
			old->deleteLater();
		}
	}
};

StunClient::StunClient(QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>(this)) {
}

StunClient::~StunClient() {
	d->stop();
}

void StunClient::start(const QStringList& servers, int timeoutMs) {
	d->stop();
	d->current = StunObservation{};
	QStringList cleanServers;
	for (QString entry : servers) {
		entry = entry.trimmed();
		if (entry.isEmpty()) {
			continue;
		}
		entry.remove(QRegularExpression(QStringLiteral("^stun:"),
			QRegularExpression::CaseInsensitiveOption));
		const int schemeEnd = entry.indexOf(QStringLiteral("://"));
		if (schemeEnd >= 0) {
			entry = entry.mid(schemeEnd + 3);
		}
		QString host = entry;
		quint16 port = 3478;
		const int lastColon = entry.lastIndexOf(QLatin1Char(':'));
		if (entry.startsWith(QLatin1Char('['))) {
			const int closeBracket = entry.indexOf(QLatin1Char(']'));
			if (closeBracket <= 1) {
				continue;
			}
			host = entry.mid(1, closeBracket - 1);
			if (closeBracket + 1 < entry.size() && entry.at(closeBracket + 1) == QLatin1Char(':')) {
				port = entry.mid(closeBracket + 2).toUShort();
			}
		}
		else if (lastColon > 0 && entry.indexOf(QLatin1Char(':')) == lastColon) {
			host = entry.left(lastColon);
			port = entry.mid(lastColon + 1).toUShort();
		}
		if (host.isEmpty() || port == 0) {
			continue;
		}
		cleanServers.append(QStringLiteral("%1:%2").arg(host).arg(port));
	}

	if (cleanServers.isEmpty()) {
		d->current.error = QStringLiteral("Список STUN-серверов пуст.");
		emit observationChanged();
		return;
	}

	d->socket = new QUdpSocket(this);
	d->socket->bind(QHostAddress::AnyIPv4, 0);
	const int op = d->generation;
	connect(d->socket, &QUdpSocket::readyRead, this, [this, op] {
		if (op != d->generation || !d->socket) {
			return;
		}
		while (d->socket->hasPendingDatagrams()) {
			const QNetworkDatagram datagram = d->socket->receiveDatagram();
			const QByteArray data = datagram.data();
			if (data.size() < 20) {
				continue;
			}
			const QByteArray txId = data.mid(8, 12);
			if (!d->pendingTx.contains(txId)) {
				continue;
			}
			QHostAddress address;
			quint16 port = 0;
			if (!StunCodec::parseBindingResponse(data, txId, &address, &port)) {
				continue;
			}
			const QString serverLabel = d->pendingTx.take(txId);
			if (d->current.valid) {
				continue;
			}
			d->timer->stop();
			d->current.valid = true;
			d->current.address = address;
			d->current.port = port;
			d->current.server = serverLabel;
			d->current.error.clear();
			emit observationChanged();
		}
	});

	d->timer->start(qMax(500, timeoutMs));
	QPointer<QUdpSocket> socketGuard(d->socket);
	for (const QString& serverEntry : cleanServers) {
		const int colon = serverEntry.lastIndexOf(QLatin1Char(':'));
		const QString host = serverEntry.left(colon);
		const quint16 port = serverEntry.mid(colon + 1).toUShort();
		QHostInfo::lookupHost(host, this,
			[this, op, socketGuard, host, port](const QHostInfo& info) {
				if (op != d->generation || !socketGuard || !d->socket) {
					return;
				}
				QHostAddress chosen;
				for (const QHostAddress& address : info.addresses()) {
					if (address.protocol() == QAbstractSocket::IPv4Protocol) {
						chosen = address;
						break;
					}
					if (chosen.isNull()) {
						chosen = address;
					}
				}
				if (chosen.isNull()) {
					return;
				}
				const QByteArray txId = randomTransactionId();
				const QByteArray packet = StunCodec::buildBindingRequest(txId);
				if (packet.isEmpty()) {
					return;
				}
				d->pendingTx.insert(txId, host);
				d->socket->writeDatagram(packet, chosen, port);
			});
	}
}

void StunClient::stop() {
	d->stop();
	d->current = StunObservation{};
	emit observationChanged();
}

StunObservation StunClient::observation() const {
	return d->current;
}
