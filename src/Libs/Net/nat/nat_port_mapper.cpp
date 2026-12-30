#include "Libs/Net/nat/nat_port_mapper.h"

#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkAddressEntry>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QTimer>
#include <QtEndian>
#include <QUdpSocket>
#include <QXmlStreamReader>

#include <cstring>
#include <functional>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#endif

namespace {

constexpr int kMaxPortAttempts = 8;
constexpr int kUpnpConflictInMappingEntry = 718;

QString xmlEscape(QString value) {
	value.replace(QLatin1String("&"), QStringLiteral("&amp;"));
	value.replace(QLatin1String("<"), QStringLiteral("&lt;"));
	value.replace(QLatin1String(">"), QStringLiteral("&gt;"));
	return value;
}

quint16 candidatePort(quint16 base, int attempt) {
	const int shifted = static_cast<int>(base) - 1024 + attempt;
	const int wrapped = ((shifted % 64512) + 64512) % 64512 + 1024;
	return static_cast<quint16>(wrapped);
}

bool sameGatewayAddress(const QHostAddress& a, const QHostAddress& b) {
	if (a == b) {
		return true;
	}
	bool aOk = false;
	bool bOk = false;
	const quint32 a4 = a.toIPv4Address(&aOk);
	const quint32 b4 = b.toIPv4Address(&bOk);
	return aOk && bOk && a4 == b4;
}

bool isHttpSuccess(QNetworkReply* reply) {
	if (!reply || reply->error() != QNetworkReply::NoError) {
		return false;
	}
	const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
	return !status.isValid() || (status.toInt() >= 200 && status.toInt() < 300);
}

} // namespace

QByteArray UpnpCodec::buildSsdpSearch(const QHostAddress& group, quint16 port,
	const QString& searchTarget) {
	const QString target = searchTarget.isEmpty()
		? QStringLiteral("urn:schemas-upnp-org:device:InternetGatewayDevice:1")
		: searchTarget;
	QString message = QStringLiteral(
		"M-SEARCH * HTTP/1.1\r\n"
		"HOST: %1:%2\r\n"
		"MAN: \"ssdp:discover\"\r\n"
		"MX: 2\r\n"
		"ST: %3\r\n\r\n")
		.arg(group.toString()).arg(port).arg(target);
	return message.toLatin1();
}

QString UpnpCodec::parseLocation(const QByteArray& datagram) {
	if (!datagram.contains("HTTP/1.1")) {
		return {};
	}
	const QList<QByteArray> lines = datagram.split('\n');
	for (QByteArray line : lines) {
		while (line.endsWith('\r') || line.endsWith(' ') || line.endsWith('\t')) {
			line.chop(1);
		}
		const int colon = line.indexOf(':');
		if (colon <= 0) {
			continue;
		}
		if (line.left(colon).trimmed().toLower() != QByteArrayLiteral("location")) {
			continue;
		}
		const QByteArray value = line.mid(colon + 1).trimmed();
		if (!value.isEmpty()) {
			return QString::fromLatin1(value);
		}
	}
	return {};
}

bool UpnpCodec::parseServiceFromDescription(const QByteArray& xml,
	const QUrl& baseUrl, QUrl* controlUrl, QString* serviceType) {
	QXmlStreamReader reader(xml);
	bool inService = false;
	QString currentType;
	QString currentControl;

	const auto acceptService = [&]() -> bool {
		const bool wanIp = currentType.startsWith(
			QLatin1String("urn:schemas-upnp-org:service:WANIPConnection:"));
		const bool wanPpp = currentType.startsWith(
			QLatin1String("urn:schemas-upnp-org:service:WANPPPConnection:"));
		if (!inService || (!wanIp && !wanPpp) || currentControl.isEmpty()) {
			return false;
		}
		if (controlUrl) {
			*controlUrl = baseUrl.resolved(QUrl(currentControl));
		}
		if (serviceType) {
			*serviceType = currentType;
		}
		return true;
	};

	while (!reader.atEnd()) {
		const auto token = reader.readNext();
		if (token == QXmlStreamReader::StartElement) {
			if (reader.name() == QLatin1String("service")) {
				inService = true;
				currentType.clear();
				currentControl.clear();
			}
			else if (inService && reader.name() == QLatin1String("serviceType")) {
				currentType = reader.readElementText().trimmed();
			}
			else if (inService && reader.name() == QLatin1String("controlURL")) {
				currentControl = reader.readElementText().trimmed();
			}
		}
		else if (token == QXmlStreamReader::EndElement
			&& reader.name() == QLatin1String("service")) {
			if (acceptService()) {
				return true;
			}
			inService = false;
		}
	}
	return acceptService();
}

QByteArray UpnpCodec::buildSoapEnvelope(const QString& serviceType,
	const QString& action, const QList<QPair<QString, QString>>& args) {
	QString xml = QStringLiteral(
		"<?xml version=\"1.0\" encoding=\"utf-8\"?>"
		"<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
		"s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>"
		"<u:%1 xmlns:u=\"%2\">")
		.arg(action, xmlEscape(serviceType));
	for (const auto& arg : args) {
		xml += QStringLiteral("<%1>%2</%1>").arg(arg.first, xmlEscape(arg.second));
	}
	xml += QStringLiteral("</u:%1></s:Body></s:Envelope>").arg(action);
	return xml.toUtf8();
}

bool UpnpCodec::parseSoapError(const QByteArray& body, int* code,
	QString* description) {
	const QString codeText = extractSoapValue(body, QStringLiteral("errorCode"));
	bool ok = false;
	int parsed = codeText.toInt(&ok);
	if (ok && parsed != 0) {
		if (code) {
			*code = parsed;
		}
		if (description) {
			*description = extractSoapValue(body,
				QStringLiteral("errorDescription"));
		}
		return true;
	}
	if (body.contains("UPnPError") || body.contains("Fault")) {
		if (code) {
			*code = -1;
		}
		if (description) {
			*description = extractSoapValue(body, QStringLiteral("faultstring"));
			if (description->isEmpty()) {
				*description = extractSoapValue(body, QStringLiteral("errorDescription"));
			}
		}
		return true;
	}
	return false;
}

QString UpnpCodec::extractSoapValue(const QByteArray& body,
	const QString& localName) {
	QXmlStreamReader reader(body);
	while (!reader.atEnd()) {
		const auto token = reader.readNext();
		if (token == QXmlStreamReader::StartElement
			&& reader.name() == localName) {
			return reader.readElementText().trimmed();
		}
	}
	return {};
}

QByteArray NatPmpCodec::buildExternalAddressRequest() {
	QByteArray packet(2, '\0');
	packet[1] = 0;
	return packet;
}

QByteArray NatPmpCodec::buildMappingRequest(quint16 internalPort,
	quint16 externalPort, quint32 lifetimeSeconds) {
	QByteArray packet(12, '\0');
	uchar* ptr = reinterpret_cast<uchar*>(packet.data());
	ptr[0] = 0;
	ptr[1] = 2;
	qToBigEndian<quint16>(0, ptr + 2);
	qToBigEndian<quint16>(internalPort, ptr + 4);
	qToBigEndian<quint16>(externalPort, ptr + 6);
	qToBigEndian<quint32>(lifetimeSeconds, ptr + 8);
	return packet;
}

NatPmpCodec::AddressResponse NatPmpCodec::decodeAddressResponse(
	const QByteArray& datagram) {
	AddressResponse result;
	if (datagram.size() < 12) {
		return result;
	}
	const uchar* ptr = reinterpret_cast<const uchar*>(datagram.constData());
	if (ptr[0] != 0 || ptr[1] != 128) {
		return result;
	}
	result.valid = true;
	result.resultCode = static_cast<int>(qFromBigEndian<quint16>(ptr + 2));
	result.externalAddress = QHostAddress(qFromBigEndian<quint32>(ptr + 8));
	return result;
}

NatPmpCodec::MappingResponse NatPmpCodec::decodeMappingResponse(
	const QByteArray& datagram) {
	MappingResponse result;
	if (datagram.size() < 16) {
		return result;
	}
	const uchar* ptr = reinterpret_cast<const uchar*>(datagram.constData());
	if (ptr[0] != 0 || ptr[1] != 130) {
		return result;
	}
	result.valid = true;
	result.resultCode = static_cast<int>(qFromBigEndian<quint16>(ptr + 2));
	result.internalPort = qFromBigEndian<quint16>(ptr + 8);
	result.externalPort = qFromBigEndian<quint16>(ptr + 10);
	result.lifetimeSeconds = qFromBigEndian<quint32>(ptr + 12);
	return result;
}

bool isNonPublicWanAddress(const QHostAddress& address) {
	if (address.isNull() || address.isLoopback()) {
		return true;
	}
	bool ipv4Ok = false;
	const quint32 ipv4 = address.toIPv4Address(&ipv4Ok);
	if (ipv4Ok) {
		return ipv4 == 0
			|| (ipv4 >> 24) == 10
			|| (ipv4 >> 24) == 127
			|| (ipv4 & 0xfff00000u) == 0xac100000u
			|| (ipv4 & 0xffff0000u) == 0xc0a80000u
			|| (ipv4 & 0xffc00000u) == 0x64400000u
			|| (ipv4 & 0xffff0000u) == 0xa9fe0000u;
	}
	const Q_IPV6ADDR v6 = address.toIPv6Address();
	bool allZero = true;
	for (int i = 0; i < 15; ++i) {
		if (v6.c[i] != 0) {
			allZero = false;
			break;
		}
	}
	if (allZero && v6.c[15] == 1) {
		return true;
	}
	return (v6.c[0] & 0xfe) == 0xfc || (v6.c[0] == 0xfe && (v6.c[1] & 0xc0) == 0x80);
}

QHostAddress defaultGatewayIpv4() {
#ifdef Q_OS_WIN
	MIB_IPFORWARD_ROW2 row;
	SOCKADDR_INET dest;
	SOCKADDR_INET source;
	std::memset(&row, 0, sizeof(row));
	std::memset(&dest, 0, sizeof(dest));
	std::memset(&source, 0, sizeof(source));
	dest.si_family = AF_INET;
	dest.Ipv4.sin_addr.s_addr = htonl(0x08080808u);
	const DWORD result = GetBestRoute2(nullptr, 0, nullptr, &dest, 0, &row, &source);
	if (result == NO_ERROR && row.NextHop.Ipv4.sin_addr.s_addr != 0) {
		return QHostAddress(ntohl(row.NextHop.Ipv4.sin_addr.s_addr));
	}

	ULONG size = 0;
	if (GetIpForwardTable(nullptr, &size, TRUE) == ERROR_INSUFFICIENT_BUFFER
		&& size >= sizeof(MIB_IPFORWARDTABLE)) {
		QByteArray buffer(static_cast<int>(size), '\0');
		auto* table = reinterpret_cast<PMIB_IPFORWARDTABLE>(buffer.data());
		if (GetIpForwardTable(table, &size, TRUE) == NO_ERROR) {
			DWORD bestMetric = 0xffffffffu;
			quint32 nextHop = 0;
			for (DWORD i = 0; i < table->dwNumEntries; ++i) {
				const MIB_IPFORWARDROW& entry = table->table[i];
				if (entry.dwForwardDest == 0 && entry.dwForwardMask == 0
					&& entry.dwForwardNextHop != 0
					&& entry.dwForwardMetric1 <= bestMetric) {
					bestMetric = entry.dwForwardMetric1;
					nextHop = entry.dwForwardNextHop;
				}
			}
			if (nextHop != 0) {
				return QHostAddress(ntohl(nextHop));
			}
		}
	}
	return {};
#else
	return {};
#endif
}

QHostAddress localLanIpv4Address() {
	const auto addresses = QNetworkInterface::allAddresses();
	for (const auto& address : addresses) {
		if (address.protocol() == QAbstractSocket::IPv4Protocol
			&& !address.isLoopback()
			&& (address.toIPv4Address() & 0xffff0000u) != 0xa9fe0000u) {
			return address;
		}
	}
	return QHostAddress::LocalHost;
}

class NatPortMapper::Private {
public:
	NatPortMapper* q = nullptr;
	NatMapperOptions options;
	NatMappingInfo current;
	bool busy = false;
	int generation = 0;
	QNetworkAccessManager* manager = nullptr;
	QTimer* stageTimer = nullptr;
	QTimer* renewTimer = nullptr;
	QUdpSocket* udpSocket = nullptr;
	QNetworkReply* activeReply = nullptr;

	QString upnpControlUrl;
	QString upnpServiceType;
	quint16 targetInternalPort = 0;
	quint16 requestedExternalPort = 0;
	int portAttempt = 0;
	bool isRenewal = false;
	int natPmpStage = 0;
	bool ssdpWaiting = false;
	QString upnpFailureNote;

	Private(NatPortMapper* owner, const NatMapperOptions& opts)
		: q(owner), options(opts) {
		manager = new QNetworkAccessManager(q);
		stageTimer = new QTimer(q);
		stageTimer->setSingleShot(true);
		renewTimer = new QTimer(q);
		QObject::connect(renewTimer, &QTimer::timeout, q, [this] {
			beginProbe(targetInternalPort, current.externalPort, true);
		});
	}

	void beginProbe(quint16 internalPort, quint16 preferredExternalPort,
		bool renewal) {
		++generation;
		stopStageWork();
		targetInternalPort = internalPort;
		requestedExternalPort = preferredExternalPort != 0
			? preferredExternalPort : internalPort;
		portAttempt = 0;
		isRenewal = renewal;
		upnpFailureNote.clear();
		if (!renewal) {
			current = NatMappingInfo{};
			current.internalPort = internalPort;
		}
		current.leaseSeconds = static_cast<int>(options.leaseSeconds);
		busy = true;
		current.status = QStringLiteral("probing");
		current.error.clear();
		emit q->mappingChanged();

		if (options.allowUpnp) {
			if (options.descriptionUrlOverride.isValid()) {
				fetchUpnpDescription(options.descriptionUrlOverride);
				return;
			}
			startSsdp();
			return;
		}
		if (options.allowNatPmp) {
			startNatPmp();
			return;
		}
		finishFailure(QStringLiteral("UPnP и NAT-PMP выключены."));
	}

	void stopStageWork() {
		ssdpWaiting = false;
		if (activeReply) {
			QNetworkReply* old = activeReply;
			activeReply = nullptr;
			QObject::disconnect(old, nullptr, q, nullptr);
			old->abort();
			old->deleteLater();
		}
		stageTimer->stop();
		if (udpSocket) {
			QUdpSocket* oldSocket = udpSocket;
			udpSocket = nullptr;
			QObject::disconnect(oldSocket, nullptr, q, nullptr);
			oldSocket->close();
			oldSocket->deleteLater();
		}
	}

	void finishFailure(const QString& message) {
		stopStageWork();
		renewTimer->stop();
		busy = false;
		current.mapped = false;
		current.externalPort = 0;
		current.status = QStringLiteral("failed");
		current.error = message;
		emit q->mappingChanged();
	}

	void startSsdp() {
		const int op = generation;
		ssdpWaiting = true;
		udpSocket = new QUdpSocket(q);
		udpSocket->bind(QHostAddress::AnyIPv4, 0);
		QObject::connect(udpSocket, &QUdpSocket::readyRead, q, [this, op] {
			if (op != generation || udpSocket == nullptr) {
				return;
			}
			while (udpSocket->hasPendingDatagrams()) {
				const QNetworkDatagram datagram = udpSocket->receiveDatagram();
				const QString location = UpnpCodec::parseLocation(datagram.data());
				if (location.isEmpty()) {
					continue;
				}
				const QUrl url(location);
				if (!url.isValid() || url.host().isEmpty()) {
					continue;
				}
				const QUrl targetUrl = url;
				ssdpWaiting = false;
				stopStageWork();
				fetchUpnpDescription(targetUrl);
				return;
			}
		});
		stageTimer->disconnect();
		QObject::connect(stageTimer, &QTimer::timeout, q, [this, op] {
			if (op != generation || !busy) {
				return;
			}
			stopStageWork();
			if (options.allowNatPmp) {
				startNatPmp();
			}
			else {
				finishFailure(QStringLiteral("UPnP-шлюз в локальной сети не найден."));
			}
		});
		stageTimer->start(options.ssdpTimeoutMs);
		sendSsdpProbes(op, 0);
	}

	void sendSsdpProbes(int op, int attempt) {
		if (op != generation || !ssdpWaiting || !udpSocket || !busy) {
			return;
		}
		const QByteArray deviceSearch = UpnpCodec::buildSsdpSearch(
			options.ssdpGroup, options.ssdpPort);
		const QByteArray serviceSearch = UpnpCodec::buildSsdpSearch(
			options.ssdpGroup, options.ssdpPort,
			QStringLiteral("urn:schemas-upnp-org:service:WANIPConnection:1"));
		udpSocket->writeDatagram(deviceSearch, options.ssdpGroup, options.ssdpPort);
		udpSocket->writeDatagram(serviceSearch, options.ssdpGroup, options.ssdpPort);
		if (attempt < 2) {
			QPointer<QUdpSocket> guard(udpSocket);
			QTimer::singleShot(300 * (attempt + 1), q, [this, op, attempt, guard] {
				if (guard && udpSocket == guard.data()) {
					sendSsdpProbes(op, attempt + 1);
				}
			});
		}
	}

	void fetchUpnpDescription(const QUrl& url) {
		const int op = generation;
		QNetworkRequest request(url);
		request.setTransferTimeout(options.responseTimeoutMs);
		auto* reply = manager->get(request);
		activeReply = reply;
		QObject::connect(reply, &QNetworkReply::finished, q, [this, reply, url, op] {
			if (activeReply == reply) {
				activeReply = nullptr;
			}
			reply->deleteLater();
			if (op != generation || !busy) {
				return;
			}
			if (!isHttpSuccess(reply)) {
				fallbackFromUpnp(QStringLiteral("Не удалось прочитать описание IGD (%1).")
					.arg(reply->errorString()));
				return;
			}
			const QByteArray body = reply->readAll();
			QUrl control;
			QString type;
			if (!UpnpCodec::parseServiceFromDescription(body, url, &control, &type)
				|| control.host().isEmpty()) {
				fallbackFromUpnp(QStringLiteral(
					"В описании шлюза нет сервиса WANIPConnection."));
				return;
			}
			upnpControlUrl = control.toString();
			upnpServiceType = type;
			sendUpnpAddMapping();
		});
	}

	void fallbackFromUpnp(const QString& upnpError) {
		upnpFailureNote = upnpError;
		stopStageWork();
		if (options.allowNatPmp) {
			startNatPmp();
		}
		else {
			finishFailure(upnpError);
		}
	}

	QString natPmpFailureMessage(const QString& natPmpError) const {
		if (upnpFailureNote.isEmpty()) {
			return natPmpError;
		}
		return natPmpError + QStringLiteral(" (UPnP: ") + upnpFailureNote
			+ QStringLiteral(")");
	}

	QNetworkReply* postUpnpSoap(const QByteArray& envelope,
		const QString& soapAction) {
		QNetworkRequest request{QUrl(upnpControlUrl)};
		request.setHeader(QNetworkRequest::ContentTypeHeader,
			QStringLiteral("text/xml; charset=\"utf-8\""));
		request.setRawHeader("SOAPAction",
			QByteArray("\"") + soapAction.toUtf8() + QByteArray("\""));
		request.setTransferTimeout(options.responseTimeoutMs);
		auto* reply = manager->post(request, envelope);
		activeReply = reply;
		return reply;
	}

	void sendUpnpAddMapping() {
		const quint16 extPort = candidatePort(requestedExternalPort, portAttempt);
		const QList<QPair<QString, QString>> args = {
			{ QStringLiteral("NewRemoteHost"), QString() },
			{ QStringLiteral("NewExternalPort"), QString::number(extPort) },
			{ QStringLiteral("NewProtocol"), QStringLiteral("UDP") },
			{ QStringLiteral("NewInternalPort"), QString::number(targetInternalPort) },
			{ QStringLiteral("NewInternalClient"), localLanIpv4Address().toString() },
			{ QStringLiteral("NewEnabled"), QStringLiteral("1") },
			{ QStringLiteral("NewPortMappingDescription"),
				QStringLiteral("RedComplex Collab") },
			{ QStringLiteral("NewLeaseDuration"),
				QString::number(current.leaseSeconds > 0 ? current.leaseSeconds
					: options.leaseSeconds) },
		};
		const QByteArray envelope = UpnpCodec::buildSoapEnvelope(upnpServiceType,
			QStringLiteral("AddPortMapping"), args);
		const QString action = upnpServiceType
			+ QStringLiteral("#AddPortMapping");
		const int op = generation;
		auto* reply = postUpnpSoap(envelope, action);
		QObject::connect(reply, &QNetworkReply::finished, q, [this, reply, op, extPort] {
			if (activeReply == reply) {
				activeReply = nullptr;
			}
			reply->deleteLater();
			if (op != generation || !busy) {
				return;
			}
			const QByteArray body = reply->readAll();
			int faultCode = 0;
			QString faultText;
			const bool soapError = UpnpCodec::parseSoapError(body, &faultCode, &faultText);
			if (!isHttpSuccess(reply) || soapError) {
				if (faultCode == kUpnpConflictInMappingEntry
					&& portAttempt + 1 < kMaxPortAttempts) {
					++portAttempt;
					sendUpnpAddMapping();
					return;
				}
				fallbackFromUpnp(faultText.isEmpty()
					? QStringLiteral("Шлюз отклонил AddPortMapping (код %1).").arg(faultCode)
					: faultText);
				return;
			}
			sendUpnpGetExternalIp(extPort);
		});
	}

	void sendUpnpGetExternalIp(quint16 mappedExternalPort) {
		const QList<QPair<QString, QString>> args;
		const QByteArray envelope = UpnpCodec::buildSoapEnvelope(upnpServiceType,
			QStringLiteral("GetExternalIPAddress"), args);
		const QString action = upnpServiceType
			+ QStringLiteral("#GetExternalIPAddress");
		const int op = generation;
		auto* reply = postUpnpSoap(envelope, action);
		QObject::connect(reply, &QNetworkReply::finished, q,
			[this, reply, mappedExternalPort, op] {
				if (activeReply == reply) {
					activeReply = nullptr;
				}
				reply->deleteLater();
				if (op != generation || !busy) {
					return;
				}
				const QByteArray body = reply->readAll();
				int faultCode = 0;
				QString faultText;
				UpnpCodec::parseSoapError(body, &faultCode, &faultText);
				const QString ipText = UpnpCodec::extractSoapValue(body,
					QStringLiteral("NewExternalIPAddress"));
				QHostAddress externalIp(ipText);
				if (!isHttpSuccess(reply) || externalIp.isNull()) {
					fallbackFromUpnp(QStringLiteral(
						"Не удалось получить внешний IP шлюза."));
					return;
				}
				current.mapped = true;
				current.method = QStringLiteral("upnp");
				current.gateway = QUrl(upnpControlUrl).host().isEmpty()
					? options.gatewayOverride : QHostAddress(QUrl(upnpControlUrl).host());
				current.externalAddress = externalIp;
				current.externalPort = mappedExternalPort;
				current.leaseSeconds = static_cast<int>(options.leaseSeconds);
				current.expiresAtMs = QDateTime::currentMSecsSinceEpoch()
					+ static_cast<qint64>(current.leaseSeconds) * 1000;
				current.status = current.cgnatOrDoubleNat
					? QStringLiteral("double-nat") : QStringLiteral("mapped");
				current.error.clear();
				busy = false;
				renewTimer->start(qMax(1000,
					current.leaseSeconds * 500));
				emit q->mappingChanged();
			});
	}

	void startNatPmp() {
		current.method = QStringLiteral("nat-pmp");
		QHostAddress gateway = options.gatewayOverride.isNull()
			? defaultGatewayIpv4() : options.gatewayOverride;
		if (gateway.isNull()) {
			finishFailure(natPmpFailureMessage(
				QStringLiteral("Шлюз по умолчанию для NAT-PMP не найден.")));
			return;
		}
		current.gateway = gateway;
		current.externalAddress = QHostAddress();
		current.externalPort = 0;
		natPmpStage = 0;
		portAttempt = 0;
		udpSocket = new QUdpSocket(q);
		udpSocket->bind(QHostAddress::AnyIPv4, 0);
		QObject::connect(udpSocket, &QUdpSocket::readyRead, q, [this] {
			onNatPmpDatagram();
		});
		QObject::disconnect(stageTimer, nullptr, q, nullptr);
		const int op = generation;
		QObject::connect(stageTimer, &QTimer::timeout, q, [this, op] {
			if (op != generation || !busy) {
				return;
			}
			finishFailure(natPmpFailureMessage(
				QStringLiteral("NAT-PMP шлюз не ответил вовремя.")));
		});
		stageTimer->start(options.responseTimeoutMs);
		sendNatPmpStage();
	}

	void sendNatPmpStage() {
		if (!udpSocket || current.gateway.isNull()) {
			return;
		}
		QByteArray packet;
		if (natPmpStage == 0) {
			packet = NatPmpCodec::buildExternalAddressRequest();
		}
		else {
			const quint16 extPort = candidatePort(requestedExternalPort, portAttempt);
			packet = NatPmpCodec::buildMappingRequest(targetInternalPort, extPort,
				static_cast<quint32>(qMax<qint64>(1, options.leaseSeconds)));
		}
			udpSocket->writeDatagram(packet, current.gateway, options.natPmpPort);
	}

	void onNatPmpDatagram() {
		if (!udpSocket || !busy) {
			return;
		}
		while (udpSocket->hasPendingDatagrams()) {
			const QNetworkDatagram datagram = udpSocket->receiveDatagram();
			if (!sameGatewayAddress(datagram.senderAddress(), current.gateway)) {
				continue;
			}
			const QByteArray data = datagram.data();
			if (natPmpStage == 0) {
				const auto response = NatPmpCodec::decodeAddressResponse(data);
				if (!response.valid || response.resultCode != 0) {
					finishFailure(natPmpFailureMessage(
						QStringLiteral("NAT-PMP GetExternalAddress отклонён (код %1).")
						.arg(response.resultCode)));
					return;
				}
				current.externalAddress = response.externalAddress;
				natPmpStage = 1;
				stageTimer->start(options.responseTimeoutMs);
				sendNatPmpStage();
				continue;
			}

			const auto response = NatPmpCodec::decodeMappingResponse(data);
			if (!response.valid) {
				continue;
			}
			if (response.resultCode != 0) {
				if (portAttempt + 1 < kMaxPortAttempts) {
					++portAttempt;
					stageTimer->start(options.responseTimeoutMs);
					sendNatPmpStage();
					continue;
				}
				finishFailure(natPmpFailureMessage(
					QStringLiteral("NAT-PMP маппинг отклонён (код %1).")
					.arg(response.resultCode)));
				return;
			}
			const quint16 mappedPort = response.externalPort != 0
				? response.externalPort
				: candidatePort(requestedExternalPort, portAttempt);
			const int lease = response.lifetimeSeconds > 0
				? static_cast<int>(response.lifetimeSeconds)
				: static_cast<int>(options.leaseSeconds);
			current.mapped = true;
			current.externalPort = mappedPort;
			current.leaseSeconds = lease;
			current.expiresAtMs = QDateTime::currentMSecsSinceEpoch()
				+ static_cast<qint64>(lease) * 1000;
			current.status = current.cgnatOrDoubleNat
				? QStringLiteral("double-nat") : QStringLiteral("mapped");
			current.error.clear();
			busy = false;
			stageTimer->stop();
			QUdpSocket* finishedSocket = udpSocket;
			udpSocket = nullptr;
			finishedSocket->close();
			finishedSocket->deleteLater();
			renewTimer->start(qMax(1000, lease * 500));
			emit q->mappingChanged();
			return;
		}
	}
};

NatPortMapper::NatPortMapper(QObject* parent, const NatMapperOptions& options)
	: QObject(parent)
	, d(std::make_unique<Private>(this, options)) {
}

NatPortMapper::~NatPortMapper() {
	++d->generation;
	d->stopStageWork();
}

void NatPortMapper::setOptions(const NatMapperOptions& options) {
	d->options = options;
}

void NatPortMapper::startMapping(quint16 internalPort,
	quint16 preferredExternalPort) {
	d->renewTimer->stop();
	d->beginProbe(internalPort, preferredExternalPort, false);
}

void NatPortMapper::removeMapping() {
	++d->generation;
	d->renewTimer->stop();
	d->stopStageWork();
	const bool wasMapped = d->current.mapped;
	const QString oldMethod = d->current.method;
	const quint16 oldExtPort = d->current.externalPort;
	const quint16 oldInternalPort = d->current.internalPort;
	const QHostAddress oldGateway = d->current.gateway;
	const QString oldControl = d->upnpControlUrl;
	const QString oldType = d->upnpServiceType;

	d->busy = false;
	d->current.mapped = false;
	d->current.externalPort = 0;
	d->current.status = QStringLiteral("off");
	d->current.error.clear();

	if (wasMapped && oldMethod == QLatin1String("upnp") && oldExtPort != 0
		&& !oldControl.isEmpty() && !oldType.isEmpty()) {
		QNetworkRequest request{QUrl(oldControl)};
		request.setHeader(QNetworkRequest::ContentTypeHeader,
			QStringLiteral("text/xml; charset=\"utf-8\""));
		request.setRawHeader("SOAPAction", QByteArray("\"") + QByteArray(
			(oldType + QStringLiteral("#DeletePortMapping")).toUtf8()) + QByteArray("\""));
		request.setTransferTimeout(d->options.responseTimeoutMs);
		const QByteArray envelope = UpnpCodec::buildSoapEnvelope(oldType,
			QStringLiteral("DeletePortMapping"), {
				{ QStringLiteral("NewRemoteHost"), QString() },
				{ QStringLiteral("NewExternalPort"), QString::number(oldExtPort) },
				{ QStringLiteral("NewProtocol"), QStringLiteral("UDP") }
			});
		auto* reply = d->manager->post(request, envelope);
		connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
	}
	else if (wasMapped && oldMethod == QLatin1String("nat-pmp") && oldExtPort != 0
		&& !oldGateway.isNull()) {
		auto* socket = new QUdpSocket(this);
		const QByteArray zeroLease = NatPmpCodec::buildMappingRequest(
			oldInternalPort, oldExtPort, 0);
		socket->writeDatagram(zeroLease, oldGateway, d->options.natPmpPort);
		socket->close();
		socket->deleteLater();
	}

	emit mappingChanged();
}

bool NatPortMapper::isMapped() const {
	return d->current.mapped;
}

bool NatPortMapper::isBusy() const {
	return d->busy;
}

NatMappingInfo NatPortMapper::info() const {
	return d->current;
}

void NatPortMapper::evaluateObservation(const QHostAddress& observedIp,
	quint16 observedPort) {
	Q_UNUSED(observedPort);
	if (observedIp.isNull()) {
		return;
	}
	bool mismatch = false;
	if (d->current.mapped) {
		if (isNonPublicWanAddress(d->current.externalAddress)
			|| d->current.externalAddress != observedIp) {
			mismatch = true;
		}
	}
	if (d->current.cgnatOrDoubleNat == mismatch) {
		return;
	}
	d->current.cgnatOrDoubleNat = mismatch;
	if (d->current.mapped) {
		d->current.status = mismatch ? QStringLiteral("double-nat")
			: QStringLiteral("mapped");
	}
	emit mappingChanged();
}
