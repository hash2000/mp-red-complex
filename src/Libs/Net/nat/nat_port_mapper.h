#pragma once

#include "Libs/Net/net_types.h"

#include <QHostAddress>
#include <QObject>
#include <QString>
#include <QUrl>

#include <memory>

struct NatMappingInfo {
	bool mapped = false;
	QString method;
	QHostAddress gateway;
	QHostAddress externalAddress;
	quint16 externalPort = 0;
	quint16 internalPort = 0;
	int leaseSeconds = 0;
	qint64 expiresAtMs = 0;
	bool cgnatOrDoubleNat = false;
	QString status = QStringLiteral("off");
	QString error;
};

struct NatMapperOptions {
	bool allowUpnp = true;
	bool allowNatPmp = true;
	QHostAddress ssdpGroup = QHostAddress(QStringLiteral("239.255.255.250"));
	quint16 ssdpPort = 1900;
	int ssdpTimeoutMs = 2500;
	int responseTimeoutMs = 3000;
	QUrl descriptionUrlOverride;
	QHostAddress gatewayOverride;
	quint16 natPmpPort = 5351;
	qint64 leaseSeconds = 3600;
};

namespace UpnpCodec {

QByteArray buildSsdpSearch(const QHostAddress& group = QHostAddress(
	QStringLiteral("239.255.255.250")), quint16 port = 1900,
	const QString& searchTarget = QString());
QString parseLocation(const QByteArray& datagram);
bool parseServiceFromDescription(const QByteArray& xml, const QUrl& baseUrl,
	QUrl* controlUrl, QString* serviceType);
QByteArray buildSoapEnvelope(const QString& serviceType, const QString& action,
	const QList<QPair<QString, QString>>& args);
bool parseSoapError(const QByteArray& body, int* code, QString* description);
QString extractSoapValue(const QByteArray& body, const QString& localName);

} // namespace UpnpCodec

namespace NatPmpCodec {

struct AddressResponse {
	bool valid = false;
	int resultCode = 0;
	QHostAddress externalAddress;
};

struct MappingResponse {
	bool valid = false;
	int resultCode = 0;
	quint16 internalPort = 0;
	quint16 externalPort = 0;
	quint32 lifetimeSeconds = 0;
};

QByteArray buildExternalAddressRequest();
QByteArray buildMappingRequest(quint16 internalPort, quint16 externalPort,
	quint32 lifetimeSeconds);
AddressResponse decodeAddressResponse(const QByteArray& datagram);
MappingResponse decodeMappingResponse(const QByteArray& datagram);

} // namespace NatPmpCodec

bool isNonPublicWanAddress(const QHostAddress& address);
QHostAddress defaultGatewayIpv4();
QHostAddress localLanIpv4Address();

class NatPortMapper final : public QObject {
	Q_OBJECT

public:
	explicit NatPortMapper(QObject* parent = nullptr,
		const NatMapperOptions& options = NatMapperOptions{});
	~NatPortMapper() override;

	void setOptions(const NatMapperOptions& options);
	void startMapping(quint16 internalPort, quint16 preferredExternalPort = 0);
	void removeMapping();

	bool isMapped() const;
	bool isBusy() const;
	NatMappingInfo info() const;
	void evaluateObservation(const QHostAddress& observedIp,
		quint16 observedPort = 0);

signals:
	void mappingChanged();

private:
	class Private;
	std::unique_ptr<Private> d;
};
