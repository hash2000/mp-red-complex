#include <QtTest/QtTest>

#include "Libs/Identity/identity.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/discovery/lan_discovery.h"
#include "Libs/Net/loopback/loopback_network.h"
#include "Libs/Net/discovery/lan_discovery.h"
#include "Libs/Net/loopback/loopback_transport.h"
#include "Libs/Net/protocol/handshake.h"
#include "Libs/Net/protocol/handshake_frame.h"
#include "Libs/Net/relay/relay_server.h"
#include "Libs/Net/relay/relay_transport.h"
#include "Libs/Net/session/peer_connection.h"
#include "Libs/Net/i_peer_channel.h"
#include "Libs/Net/nat/nat_port_mapper.h"
#include "Libs/Net/nat/p2p_signal_codec.h"
#include "Libs/Net/nat/stun_client.h"

#ifdef REDCOMPLEX_WITH_GNS
#include "Libs/Net/gns/gns_peer_link.h"
#include "Libs/Net/gns/gns_peer_transport.h"
#include "Libs/Net/gns/gns_runtime.h"
#include <steam/steamnetworkingtypes.h>
#endif

#include <QDataStream>
#include <QIODevice>
#include <QtEndian>
#include <cstdio>
#include <cstring>
#include <QJsonDocument>
#include <QNetworkDatagram>
#include <QPointer>
#include <QProcess>
#include <QTextStream>
#include <QTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUdpSocket>

namespace {

QByteArray makeSeed(quint8 start) {
	QByteArray seed(64, '\0');
	for (int index = 0; index < seed.size(); index++) {
		seed[index] = static_cast<char>((start + index) & 0xff);
	}
	return seed;
}

quint16 randomDiscoveryPort() {
	return static_cast<quint16>(QRandomGenerator::global()->bounded(41000, 60000));
}

TransportConfig makeConfig(const IdentityKeys& keys, const QString& name,
	const QByteArray& appId, const QStringList& features,
	const QString& roomPassword = {}) {
	TransportConfig config;
	config.appId = appId;
	config.displayName = name;
	config.appVersion = QStringLiteral("test");
	config.identity = Identity::createCard(keys, name);
	config.signTranscript = [keys](const QByteArray& transcript) {
		return Identity::sign(keys, transcript);
	};
	config.channels = {
		{ 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
		{ 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
	};
	config.features = features;
	config.roomPassword = roomPassword.toUtf8();
	return config;
}

class RecordingListener : public IPeerTransportListener {
public:
	struct Message {
		PeerId peer;
		ChannelId channel = 0;
		QByteArray payload;
	};

	void onPeerDiscovered(const PeerInfo& peer) override {
		discovered.append(peer);
	}

	void onPeerLost(const PeerId& peer) override {
		lost.append(peer);
	}

	void onPeerConnected(const PeerSessionInfo& session) override {
		connected.append(session);
	}

	void onPeerDisconnected(const PeerId& peer, DisconnectReason reason) override {
		disconnected.append(peer);
		reasons.append(reason);
	}

	void onChannelOpened(const PeerId& peer, const ChannelSpec& channel) override {
		Q_UNUSED(peer);
		Q_UNUSED(channel);
		openedChannels++;
	}

	void onMessage(const PeerId& peer, ChannelId channel,
		const QByteArray& payload) override {
		messages.append({ peer, channel, payload });
	}

	void onTransportError(const QString& context, const QString& message) override {
		Q_UNUSED(context);
		errors.append(message);
	}

	QVector<PeerInfo> discovered;
	QVector<PeerId> lost;
	QVector<PeerSessionInfo> connected;
	QVector<PeerId> disconnected;
	QVector<DisconnectReason> reasons;
	QVector<Message> messages;
	QStringList errors;
	int openedChannels = 0;
};

/// Тестовый IPeerLink между двумя PeerConnection с управляемым backpressure:
/// фиксирует надёжность, с которой PeerConnection обращается к линку.
class RecordingLink final : public IPeerLink {
public:
	void setReceiver(IPeerLinkReceiver* newReceiver) override {
		receiver = newReceiver;
	}

	SendStatus send(const QByteArray& data, Reliability reliability) override {
		sentReliabilities.append(reliability);
		if (!open) {
			return SendStatus::ChannelClosed;
		}
		if (simulateBackpressure) {
			return SendStatus::Backpressure;
		}
		const QPointer<PeerConnection> guard(target);
		if (guard) {
			QTimer::singleShot(0, guard.data(), [guard, data] {
				if (guard) {
					guard->onLinkData(data);
				}
			});
		}
		return SendStatus::Ok;
	}

	void close() override { open = false; }
	bool isOpen() const override { return open; }
	qint64 pendingBytes() const override { return simulatedPendingBytes; }

	QPointer<PeerConnection> target;
	IPeerLinkReceiver* receiver = nullptr;
	QVector<Reliability> sentReliabilities;
	bool simulateBackpressure = false;
	qint64 simulatedPendingBytes = 0;
	bool open = true;
};

class RecordingConnectionHost final : public PeerConnectionHost {
public:
	void onPeerConnected(PeerConnection& connection,
		const HandshakeMessage& remote) override {
		Q_UNUSED(connection);
		Q_UNUSED(remote);
		connectedCount++;
	}
	void onPeerDisconnected(PeerConnection& connection,
		DisconnectReason reason) override {
		Q_UNUSED(connection);
		Q_UNUSED(reason);
		disconnectedCount++;
	}
	void onConnectionMessage(PeerConnection& connection, ChannelId channel,
		const QByteArray& payload) override {
		Q_UNUSED(connection);
		channels.append(channel);
		payloads.append(payload);
	}
	void onConnectionError(PeerConnection& connection,
		const QString& error) override {
		Q_UNUSED(connection);
		errors.append(error);
	}

	int connectedCount = 0;
	int disconnectedCount = 0;
	QVector<ChannelId> channels;
	QVector<QByteArray> payloads;
	QStringList errors;
};

class FakeUpnpRouter final : public QObject {
public:
	QTcpServer* server = nullptr;
	quint16 occupiedPort = 0;
	int conflictCount = 0;
	quint16 lastInternalPort = 0;
	bool deleteCalled = false;

	explicit FakeUpnpRouter(QObject* parent = nullptr) : QObject(parent) {
	}

	bool start() {
		server = new QTcpServer(this);
		connect(server, &QTcpServer::newConnection, this, [this] {
			while (server->hasPendingConnections()) {
				QTcpSocket* socket = server->nextPendingConnection();
				buffers.insert(socket, QByteArray());
				connect(socket, &QTcpSocket::readyRead, this,
					[this, socket] { handleSocket(socket); });
				connect(socket, &QTcpSocket::disconnected, this,
					[this, socket] {
						buffers.remove(socket);
						socket->deleteLater();
					});
			}
		});
		return server->listen(QHostAddress::LocalHost, 0);
	}

	QUrl descriptionUrl() const {
		return QUrl(QStringLiteral("http://127.0.0.1:%1/root.xml")
			.arg(server->serverPort()));
	}

private:
	QHash<QTcpSocket*, QByteArray> buffers;

	void reply(QTcpSocket* socket, int status, const QByteArray& body) {
		QByteArray head = QByteArray("HTTP/1.1 ")
			+ QByteArray::number(status)
			+ (status == 200 ? " OK" : " Internal Server Error")
			+ "\r\nContent-Type: text/xml\r\nContent-Length: "
			+ QByteArray::number(body.size())
			+ "\r\nConnection: close\r\n\r\n";
		socket->write(head + body);
		socket->flush();
		socket->disconnectFromHost();
	}

	void handleSocket(QTcpSocket* socket) {
		if (!buffers.contains(socket)) {
			return;
		}
		QByteArray& data = buffers[socket];
		data.append(socket->readAll());
		const int headerEnd = data.indexOf("\r\n\r\n");
		if (headerEnd < 0) {
			return;
		}
		const QList<QByteArray> lines = data.left(headerEnd).split('\n');
		qint64 contentLength = 0;
		QByteArray soapAction;
		for (const QByteArray& rawLine : lines) {
			const QByteArray line = rawLine.trimmed();
			if (line.toLower().startsWith("content-length:")) {
				contentLength = line.mid(15).trimmed().toLongLong();
			}
			else if (line.toLower().startsWith("soapaction:")) {
				soapAction = line.mid(11).trimmed();
			}
		}
		if (data.size() < headerEnd + 4 + contentLength) {
			return;
		}
		const QByteArray body = data.mid(headerEnd + 4, contentLength);
		const QByteArray firstLine = lines.value(0).trimmed();

		if (firstLine.startsWith("GET ") && firstLine.contains("/root.xml")) {
			reply(socket, 200, QByteArrayLiteral(
				"<?xml version=\"1.0\"?><root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
				"<device><serviceList><service>"
				"<serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>"
				"<controlURL>/ctl/igd</controlURL>"
				"</service></serviceList></device></root>"));
			return;
		}
		if (soapAction.contains("AddPortMapping")) {
			const quint16 externalPort = UpnpCodec::extractSoapValue(body,
				QStringLiteral("NewExternalPort")).toUShort();
			lastInternalPort = UpnpCodec::extractSoapValue(body,
				QStringLiteral("NewInternalPort")).toUShort();
			if (occupiedPort != 0 && externalPort == occupiedPort) {
				++conflictCount;
				reply(socket, 500, QByteArrayLiteral(
					"<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\">"
					"<s:Body><s:Fault><faultcode>s:Client</faultcode>"
					"<faultstring>UPnPError</faultstring><detail>"
					"<UPnPError xmlns=\"urn:schemas-upnp-org:control-1-0\">"
					"<errorCode>718</errorCode>"
					"<errorDescription>ConflictInMappingEntry</errorDescription>"
					"</UPnPError></detail></s:Fault></s:Body></s:Envelope>"));
				return;
			}
			reply(socket, 200, QByteArrayLiteral(
				"<u:AddPortMappingResponse xmlns:u=\"urn:schemas-upnp-org:service:WANIPConnection:1\">"
				"</u:AddPortMappingResponse>"));
			return;
		}
		if (soapAction.contains("GetExternalIPAddress")) {
			reply(socket, 200, QByteArrayLiteral(
				"<u:GetExternalIPAddressResponse xmlns:u=\"urn:schemas-upnp-org:service:WANIPConnection:1\">"
				"<NewExternalIPAddress>203.0.113.45</NewExternalIPAddress>"
				"</u:GetExternalIPAddressResponse>"));
			return;
		}
		if (soapAction.contains("DeletePortMapping")) {
			deleteCalled = true;
			reply(socket, 200, QByteArrayLiteral(
				"<u:DeletePortMappingResponse xmlns:u=\"urn:schemas-upnp-org:service:WANIPConnection:1\">"
				"</u:DeletePortMappingResponse>"));
			return;
		}
		reply(socket, 500, QByteArrayLiteral("<error/>"));
	}
};

#ifdef REDCOMPLEX_WITH_GNS
int runGnsP2PChild(const QCoreApplication& app, const QStringList& args) {
	const auto optionValue = [&args](const QString& key) {
		const int index = args.indexOf(key);
		return index >= 0 && index + 1 < args.size() ? args.at(index + 1) : QString();
	};
	const QString role = optionValue(QStringLiteral("--role"));
	const quint16 relayPort = optionValue(QStringLiteral("--relay-port")).toUShort();
	const quint8 serverSeed = static_cast<quint8>(
		optionValue(QStringLiteral("--server-seed")).toUInt());
	const bool isServer = role == QLatin1String("server");

	const auto serverKeys = Identity::fromMasterSeed(makeSeed(serverSeed));
	const auto clientKeys = Identity::fromMasterSeed(makeSeed(serverSeed + 1));
	if (!serverKeys || !clientKeys) {
		return 10;
	}
	const QByteArray serverPeerId = Identity::peerId(serverKeys->signPublicKey).toLatin1();
	const QByteArray clientPeerId = Identity::peerId(clientKeys->signPublicKey).toLatin1();
	const QByteArray otherPeerId = isServer ? clientPeerId : serverPeerId;

	GnsPeerTransport transport;
	QTcpSocket tcp;
	QByteArray rxBuffer;

	QObject::connect(&tcp, &QTcpSocket::readyRead, &app,
		[&tcp, &rxBuffer, &transport, otherPeerId] {
			rxBuffer.append(tcp.readAll());
			while (rxBuffer.size() >= 4) {
				QDataStream stream(rxBuffer);
				stream.setByteOrder(QDataStream::BigEndian);
				quint32 length = 0;
				stream >> length;
				if (length == 0 || length > 65536) {
					QCoreApplication::exit(4);
					return;
				}
				if (rxBuffer.size() < int(4 + length)) {
					break;
				}
				rxBuffer.remove(0, 4);
				const QByteArray packet = rxBuffer.left(int(length));
				rxBuffer.remove(0, int(length));
				transport.receiveCustomSignal(otherPeerId, packet);
			}
		});
	QObject::connect(&tcp, &QTcpSocket::disconnected, &app, [] {
		QCoreApplication::exit(3);
	});

	transport.setCustomSignalCallback(
		[&tcp](const PeerId&, const QByteArray& packet) {
			QByteArray frame;
			QDataStream stream(&frame, QIODevice::WriteOnly);
			stream.setByteOrder(QDataStream::BigEndian);
			stream << static_cast<quint32>(packet.size());
			frame.append(packet);
			tcp.write(frame);
		});

	TransportConfig config = makeConfig(isServer ? *serverKeys : *clientKeys,
		isServer ? QStringLiteral("P2PServer") : QStringLiteral("P2PClient"),
		QByteArrayLiteral("redcomplex.tools"), QStringList{});
	config.listenPort = 0;
	config.enableP2P = true;
	config.p2pVirtualPort = 0;
	config.lanDiscovery = false;
	config.discoveryAnnounce = false;
	config.stunServers.clear();

	RecordingListener listener;
	transport.setListener(&listener);
	if (!transport.start(config)) {
		return 2;
	}

	tcp.connectToHost(QHostAddress::LocalHost, relayPort);

	bool connectedToServer = false;
	bool pingSent = false;
	int handledMessages = 0;
	bool finished = false;
	QTimer pollTimer;
	pollTimer.setInterval(20);
	QObject::connect(&pollTimer, &QTimer::timeout, &app,
		[&] {
			if (finished) {
				return;
			}
			if (isServer) {
				while (handledMessages < listener.messages.size()) {
					const auto message = listener.messages.at(handledMessages++);
					if (message.payload == QByteArrayLiteral("gns-p2p-ping")) {
						if (auto* ch = transport.channel(message.peer, 0)) {
							ch->send(QByteArrayLiteral("gns-p2p-pong"));
						}
						fputs("SERVER_P2P_OK\n", stdout);
						fflush(stdout);
						finished = true;
						pollTimer.stop();
						QTimer::singleShot(100, &app, [] { QCoreApplication::exit(0); });
						return;
					}
				}
				return;
			}
			if (!connectedToServer && tcp.state() == QAbstractSocket::ConnectedState) {
				PeerInfo info;
				info.id = serverPeerId;
				info.appId = QByteArrayLiteral("redcomplex.tools");
				connectedToServer = transport.connectTo(info, QString());
			}
			if (connectedToServer && !pingSent && !listener.connected.isEmpty()) {
				if (auto* ch = transport.channel(serverPeerId, 0)) {
					ch->send(QByteArrayLiteral("gns-p2p-ping"));
					pingSent = true;
				}
			}
			for (const auto& message : listener.messages) {
				if (message.payload == QByteArrayLiteral("gns-p2p-pong")) {
					fputs("CLIENT_P2P_OK\n", stdout);
					fflush(stdout);
					finished = true;
					pollTimer.stop();
					QTimer::singleShot(100, &app, [] { QCoreApplication::exit(0); });
					return;
				}
			}
		});
	QTimer::singleShot(25000, &app, [&listener] {
		QStringList detail = listener.errors;
		fprintf(stderr, "GNS P2P child timeout: %s\n",
			detail.join(QStringLiteral("; ")).toUtf8().constData());
		QCoreApplication::exit(2);
	});
	pollTimer.start();
	return app.exec();
}
#endif

} // namespace

class TestNet : public QObject {
	Q_OBJECT

private slots:
	void testFrame_RoundTrip();
	void testFrame_RejectsBrokenData();
	void testHandshake_VerifiesTranscript();
	void testHandshake_RejectsPeerIdMismatch();
	void testTransport_ConnectsAndExchangesMessages();
	void testTransport_IntersectsFeatures();
	void testTransport_RejectsWrongAppId();
	void testTransport_RequiresRoomPassword();
	void testTransport_AcceptsRoomPassword();
	void testTransport_RejectsTooLargePayload();
	void testTransport_DisconnectsRemote();
	void testDiscovery_FindsPeer();
	void testDiscovery_FiltersAppId();
	void testRelay_ConnectsAndExchangesMessages();
	void testReliability_ReachesLinkAndDropsUnreliableOnBackpressure();
	void testNat_ProtocolCodecs();
	void testNat_SignalCodec();
	void testNat_UpnpMappingRetriesAndRemoves();
	void testNat_NatPmpMappingAndLeaseRemoval();
	void testStun_CodecAndClient();
#ifdef REDCOMPLEX_WITH_GNS
	void testGns_PeerIdIdentity();
	void testGns_P2PListen();
	void testGns_ConnectsOverLocalhost();
	void testGns_ConnectsByAddressWithoutPeerId();
	void testGns_ReliabilityFlagsAndUnreliableChannel();
	void testGns_LanDiscoveryLiveToggle();
	void testGns_TwoTransportsDefaultLanDiscoveryAndConnect();
	void testGns_LanDiscoveryAcrossSeparateProcesses();
	void testGns_P2PCustomSignalingOverStreamRelay();
#endif
};

void TestNet::testFrame_RoundTrip() {
	const auto frame = HandshakeFrameCodec::encode(FrameType::Hello,
		QByteArrayLiteral("{\"a\":1}"), 1, 3);
	QCOMPARE(frame.left(4), QByteArrayLiteral("RCN1"));

	QString error;
	const auto decoded = HandshakeFrameCodec::decode(frame, &error);
	QVERIFY2(decoded.has_value(), qPrintable(error));
	QCOMPARE(decoded->type, FrameType::Hello);
	QCOMPARE(decoded->major, quint16(1));
	QCOMPARE(decoded->minor, quint16(3));
	QCOMPARE(decoded->body, QByteArrayLiteral("{\"a\":1}"));
}

void TestNet::testFrame_RejectsBrokenData() {
	QString error;
	QVERIFY(!HandshakeFrameCodec::decode(QByteArrayLiteral("RCN1"), &error).has_value());

	auto frame = HandshakeFrameCodec::encode(FrameType::Ping, {});
	frame[0] = 'X';
	QVERIFY(!HandshakeFrameCodec::decode(frame, &error).has_value());

	frame = HandshakeFrameCodec::encode(FrameType::Ping, {});
	frame.chop(1);
	QVERIFY(!HandshakeFrameCodec::decode(frame, &error).has_value());

	const auto oversized = HandshakeFrameCodec::encode(FrameType::Hello,
		QByteArray(HandshakeFrameCodec::kMaxBodySize + 1, 'x'));
	QVERIFY(!HandshakeFrameCodec::decode(oversized, &error).has_value());
}

void TestNet::testHandshake_VerifiesTranscript() {
	const auto keys = Identity::fromMasterSeed(makeSeed(1));
	QVERIFY(keys.has_value());

	const auto config = makeConfig(*keys, QStringLiteral("Алиса"),
		QByteArrayLiteral("redcomplex.tools"),
		{ QStringLiteral("doc.text"), QStringLiteral("doc.whiteboard") },
		QStringLiteral("secret"));

	QString error;
	const auto nonce = QByteArray(16, '\x07');
	const auto helloBytes = Handshake::buildHello(config,
		QStringLiteral("session-1"), nonce, &error);
	QVERIFY2(!helloBytes.isEmpty(), qPrintable(error));

	const auto frame = HandshakeFrameCodec::decode(helloBytes, &error);
	QVERIFY2(frame.has_value(), qPrintable(error));

	const auto hello = Handshake::parse(frame->body, false, &error);
	QVERIFY2(hello.has_value(), qPrintable(error));
	QCOMPARE(hello->peerId,
		Identity::peerId(config.identity.signPublicKey).toLatin1());

	QVERIFY(Handshake::verify(*hello, Handshake::helloTranscript(*hello),
		QByteArrayLiteral("secret"), &error));

	// Неверный пароль комнаты.
	QVERIFY(!Handshake::verify(*hello, Handshake::helloTranscript(*hello),
		QByteArrayLiteral("wrong"), &error));

	// Подпись не сходится, если изменить транскрипт.
	auto transcript = Handshake::helloTranscript(*hello);
	transcript += "\n!";
	QVERIFY(!Handshake::verify(*hello, transcript, QByteArrayLiteral("secret"), &error));
}

void TestNet::testHandshake_RejectsPeerIdMismatch() {
	const auto keys = Identity::fromMasterSeed(makeSeed(2));
	QVERIFY(keys.has_value());

	const auto config = makeConfig(*keys, QStringLiteral("Алиса"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });

	QString error;
	const auto helloBytes = Handshake::buildHello(config, QStringLiteral("s"),
		QByteArray(16, '\x01'), &error);
	const auto frame = HandshakeFrameCodec::decode(helloBytes, &error);
	QVERIFY(frame.has_value());

	auto hello = Handshake::parse(frame->body, false, &error);
	QVERIFY(hello.has_value());

	hello->peerId = QByteArray(32, '0');
	QString verifyError;
	QVERIFY(!Handshake::verify(*hello, Handshake::helloTranscript(*hello), {}, &verifyError));
	QVERIFY(verifyError.contains(QStringLiteral("peerId")));
}

void TestNet::testTransport_ConnectsAndExchangesMessages() {
	LoopbackNetwork network;

	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(3));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(4));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("redcomplex.tools"),
		{ QStringLiteral("doc.text"), QStringLiteral("doc.whiteboard") })));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("redcomplex.tools"),
		{ QStringLiteral("doc.text"), QStringLiteral("media.voice") })));

	const auto peers = alice.discoveredPeers();
	QCOMPARE(peers.size(), 1);
	QCOMPARE(peers.first().id, bob.localPeerId());

	QVERIFY(alice.connectTo(peers.first()));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 5000);

	QCOMPARE(aliceListener.connected.first().id, bob.localPeerId());
	QCOMPARE(aliceListener.connected.first().displayName, QStringLiteral("Борис"));
	QCOMPARE(aliceListener.connected.first().features,
		QStringList{ QStringLiteral("doc.text") });
	QCOMPARE(bobListener.connected.first().id, alice.localPeerId());

	QVERIFY(aliceListener.openedChannels >= 2);
	QVERIFY(bobListener.openedChannels >= 2);

	auto* aliceDocument = alice.channel(bob.localPeerId(), 1);
	QVERIFY(aliceDocument);
	QVERIFY(aliceDocument->isOpen());
	QCOMPARE(aliceDocument->send(QByteArrayLiteral("привет")), SendStatus::Ok);

	QTRY_VERIFY_WITH_TIMEOUT(bobListener.messages.size() == 1, 5000);
	QCOMPARE(bobListener.messages.first().channel, quint16(1));
	QCOMPARE(bobListener.messages.first().payload, QByteArrayLiteral("привет"));

	auto* bobDocument = bob.channel(alice.localPeerId(), 1);
	QVERIFY(bobDocument);
	QCOMPARE(bobDocument->send(QByteArrayLiteral("ответ")), SendStatus::Ok);
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.messages.size() == 1, 5000);
	QCOMPARE(aliceListener.messages.first().payload, QByteArrayLiteral("ответ"));
}

void TestNet::testTransport_IntersectsFeatures() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(5));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(6));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("app"),
		{ QStringLiteral("a"), QStringLiteral("b") })));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("app"),
		{ QStringLiteral("b"), QStringLiteral("c") })));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1, 5000);
	QCOMPARE(aliceListener.connected.first().features, QStringList{ QStringLiteral("b") });
}

void TestNet::testTransport_RejectsWrongAppId() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(7));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(8));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("redcomplex.tools"), {})));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("redcomplex.game"), {})));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(!aliceListener.disconnected.isEmpty(), 5000);
	QCOMPARE(aliceListener.reasons.last(), DisconnectReason::HandshakeFailed);
	QVERIFY(!aliceListener.errors.isEmpty());
}

void TestNet::testTransport_RequiresRoomPassword() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(9));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(10));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("app"), {}, QStringLiteral("secret"))));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("app"), {}, QStringLiteral("other"))));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(!aliceListener.disconnected.isEmpty(), 5000);
	QCOMPARE(aliceListener.reasons.last(), DisconnectReason::HandshakeFailed);
}

void TestNet::testTransport_AcceptsRoomPassword() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(11));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(12));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("app"), {}, QStringLiteral("secret"))));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("app"), {}, QStringLiteral("secret"))));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 5000);
	QVERIFY(aliceListener.errors.isEmpty());
}

void TestNet::testTransport_RejectsTooLargePayload() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(13));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(14));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	alice.setListener(&aliceListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("app"), {})));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("app"), {})));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1, 5000);

	auto* control = alice.channel(bob.localPeerId(), 0);
	QVERIFY(control);
	QCOMPARE(control->maxPayloadBytes(), quint32(64 * 1024));
	QCOMPARE(control->send(QByteArray(64 * 1024 + 1, 'x')), SendStatus::TooLarge);
}

void TestNet::testTransport_DisconnectsRemote() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(15));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(16));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("app"), {})));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("app"), {})));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 5000);

	alice.disconnect(bob.localPeerId(), DisconnectReason::LocalRequest);
	QTRY_VERIFY_WITH_TIMEOUT(!bobListener.disconnected.isEmpty(), 5000);
	QCOMPARE(bobListener.reasons.last(), DisconnectReason::RemoteRequest);
	QVERIFY(alice.peers().isEmpty());
}

void TestNet::testDiscovery_FindsPeer() {
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(31));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(32));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	const auto aliceId = Identity::peerId(aliceKeys->signPublicKey).toLatin1();
	const auto bobId = Identity::peerId(bobKeys->signPublicKey).toLatin1();
	const quint16 discoveryPort = randomDiscoveryPort();

	LanDiscovery alice;
	LanDiscovery bob;

	LanDiscoveryConfig aliceConfig;
	aliceConfig.appId = QByteArrayLiteral("redcomplex.tools");
	aliceConfig.peerId = aliceId;
	aliceConfig.displayName = QStringLiteral("Alice");
	aliceConfig.appVersion = QStringLiteral("test");
	aliceConfig.listenPort = 41001;
	aliceConfig.port = discoveryPort;
	aliceConfig.announceIntervalMs = 100;
	aliceConfig.peerTimeoutMs = 800;

	LanDiscoveryConfig bobConfig = aliceConfig;
	bobConfig.peerId = bobId;
	bobConfig.displayName = QStringLiteral("Bob");
	bobConfig.listenPort = 42002;

	QVector<PeerInfo> seenByAlice;
	QVector<PeerId> lostByAlice;
	aliceConfig.onPeerDiscovered = [&seenByAlice](const PeerInfo& peer) {
		seenByAlice.append(peer);
	};
	aliceConfig.onPeerLost = [&lostByAlice](const PeerId& peer) {
		lostByAlice.append(peer);
	};

	QString error;
	QVERIFY2(alice.start(aliceConfig, &error), qPrintable(error));
	QVERIFY2(bob.start(bobConfig, &error), qPrintable(error));

	QTRY_VERIFY_WITH_TIMEOUT(!alice.peers().isEmpty() && !bob.peers().isEmpty(), 5000);

	const auto peer = alice.peers().first();
	QCOMPARE(peer.id, bobId);
	QCOMPARE(peer.displayName, QStringLiteral("Bob"));
	QCOMPARE(peer.port, quint16(42002));
	QVERIFY(!peer.address.isNull());
	QVERIFY(!seenByAlice.isEmpty());

	bob.stop();
	QTRY_VERIFY_WITH_TIMEOUT(alice.peers().isEmpty(), 3000);
	QVERIFY(!lostByAlice.isEmpty());

	alice.stop();
}

void TestNet::testDiscovery_FiltersAppId() {
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(33));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(34));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	const quint16 discoveryPort = randomDiscoveryPort();

	LanDiscovery alice;
	LanDiscovery bob;

	LanDiscoveryConfig aliceConfig;
	aliceConfig.appId = QByteArrayLiteral("redcomplex.tools");
	aliceConfig.peerId = Identity::peerId(aliceKeys->signPublicKey).toLatin1();
	aliceConfig.displayName = QStringLiteral("Alice");
	aliceConfig.listenPort = 41003;
	aliceConfig.port = discoveryPort;
	aliceConfig.announceIntervalMs = 100;
	aliceConfig.peerTimeoutMs = 800;

	LanDiscoveryConfig bobConfig = aliceConfig;
	bobConfig.appId = QByteArrayLiteral("redcomplex.game.looter");
	bobConfig.peerId = Identity::peerId(bobKeys->signPublicKey).toLatin1();
	bobConfig.displayName = QStringLiteral("Bob");
	bobConfig.listenPort = 42004;

	QString error;
	QVERIFY2(alice.start(aliceConfig, &error), qPrintable(error));
	QVERIFY2(bob.start(bobConfig, &error), qPrintable(error));

	QTest::qWait(800);
	QVERIFY(alice.peers().isEmpty());
	QVERIFY(bob.peers().isEmpty());

	alice.stop();
	bob.stop();
}

void TestNet::testRelay_ConnectsAndExchangesMessages() {
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(35));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(36));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	RelayServer server;
	QVERIFY(server.start(0));
	QVERIFY(server.port() != 0);

	RelayTransport alice;
	RelayTransport bob;
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	auto aliceConfig = makeConfig(*aliceKeys, QStringLiteral("Alice"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	auto bobConfig = makeConfig(*bobKeys, QStringLiteral("Bob"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	aliceConfig.relayPort = server.port();
	bobConfig.relayPort = server.port();
	aliceConfig.lanDiscovery = false;
	bobConfig.lanDiscovery = false;

	QVERIFY(alice.start(aliceConfig));
	QVERIFY(bob.start(bobConfig));
	QTRY_VERIFY_WITH_TIMEOUT(alice.isRegistered() && bob.isRegistered(), 5000);

	PeerInfo peer;
	peer.id = bob.localPeerId();
	QVERIFY(alice.connectTo(peer));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 5000);

	auto* channel = alice.channel(bob.localPeerId(), 1);
	QVERIFY(channel);
	QCOMPARE(channel->send(QByteArrayLiteral("relay")), SendStatus::Ok);
	QTRY_VERIFY_WITH_TIMEOUT(bobListener.messages.size() == 1, 5000);
	QCOMPARE(bobListener.messages.first().payload, QByteArrayLiteral("relay"));

	alice.disconnect(bob.localPeerId(), DisconnectReason::LocalRequest);
	QTRY_VERIFY_WITH_TIMEOUT(!bobListener.disconnected.isEmpty(), 5000);
	QCOMPARE(bobListener.reasons.last(), DisconnectReason::RemoteRequest);

	server.stop();
}

void TestNet::testReliability_ReachesLinkAndDropsUnreliableOnBackpressure() {
	const auto keysA = Identity::fromMasterSeed(makeSeed(41));
	const auto keysB = Identity::fromMasterSeed(makeSeed(42));
	QVERIFY(keysA.has_value() && keysB.has_value());

	auto configA = makeConfig(*keysA, QStringLiteral("Alice"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.chat") });
	auto configB = makeConfig(*keysB, QStringLiteral("Bob"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.chat") });
	const QVector<ChannelSpec> channels = {
		{ 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
		{ 2, QStringLiteral("assets"), Reliability::Reliable, 64 * 1024 },
		{ 7, QStringLiteral("presence"), Reliability::Unreliable, 16 * 1024 },
	};
	configA.channels = channels;
	configB.channels = channels;
	configA.role = PeerRole::Guest;
	configB.role = PeerRole::Host;

	RecordingConnectionHost hostA;
	RecordingConnectionHost hostB;
	PeerConnection connectionA(configA, &hostA);
	PeerConnection connectionB(configB, &hostB);

	auto linkA = std::make_unique<RecordingLink>();
	auto* rawA = linkA.get();
	auto linkB = std::make_unique<RecordingLink>();
	auto* rawB = linkB.get();
	rawA->target = &connectionB;
	rawB->target = &connectionA;
	connectionA.setLink(std::move(linkA));
	connectionB.setLink(std::move(linkB));

	connectionA.startInitiator();
	connectionB.startResponder();
	QTRY_VERIFY_WITH_TIMEOUT(connectionA.isConnected()
		&& connectionB.isConnected(), 5000);
	QVERIFY(connectionA.channel(7));
	QVERIFY(connectionA.channel(2));

	rawA->sentReliabilities.clear();
	// Надёжность по умолчанию берётся из спецификации канала 7 (presence).
	QCOMPARE(connectionA.channel(7)->send(QByteArrayLiteral("p1")),
		SendStatus::Ok);
	QCOMPARE(rawA->sentReliabilities.size(), 1);
	QCOMPARE(rawA->sentReliabilities.first(), Reliability::Unreliable);

	QCOMPARE(connectionA.channel(2)->send(QByteArrayLiteral("f1")),
		SendStatus::Ok);
	QCOMPARE(rawA->sentReliabilities.last(), Reliability::Reliable);
	QCOMPARE(connectionA.channel(0)->send(QByteArrayLiteral("c1")),
		SendStatus::Ok);
	QCOMPARE(rawA->sentReliabilities.last(), Reliability::ReliableOrdered);

	// Явная надёжность одного сообщения тоже доходит до линка.
	QCOMPARE(connectionA.channel(2)->send(QByteArrayLiteral("u1"),
		Reliability::Unreliable), SendStatus::Ok);
	QCOMPARE(rawA->sentReliabilities.last(), Reliability::Unreliable);

	rawA->simulatedPendingBytes = 4321;
	QCOMPARE(connectionA.pendingBytes(), qint64(4321));
	QCOMPARE(connectionA.channel(7)->pendingBytes(), qint64(4321));
	rawA->simulatedPendingBytes = 0;

	// Для Unreliable перегрузка линка — штатное отбрасывание: наружу Ok,
	// счётчик messagesDropped растёт, messagesSent и приём не растут.
	rawA->simulateBackpressure = true;
	const ChannelStats beforeUnreliable = connectionA.channel(7)->stats();
	QCOMPARE(connectionA.channel(7)->send(QByteArrayLiteral("dropped")),
		SendStatus::Ok);
	const ChannelStats afterUnreliable = connectionA.channel(7)->stats();
	QCOMPARE(afterUnreliable.messagesDropped,
		beforeUnreliable.messagesDropped + 1);
	QCOMPARE(afterUnreliable.messagesSent, beforeUnreliable.messagesSent);

	// Для Reliable backpressure пробрасывается вызывающему, кадр не отбрасывается.
	const ChannelStats beforeReliable = connectionA.channel(2)->stats();
	QCOMPARE(connectionA.channel(2)->send(QByteArrayLiteral("kept")),
		SendStatus::Backpressure);
	const ChannelStats afterReliable = connectionA.channel(2)->stats();
	QCOMPARE(afterReliable.messagesSent, beforeReliable.messagesSent);
	QCOMPARE(afterReliable.messagesDropped, beforeReliable.messagesDropped);
	rawA->simulateBackpressure = false;

	QTRY_VERIFY_WITH_TIMEOUT(hostB.channels.contains(7)
		&& hostB.payloads.contains(QByteArrayLiteral("p1")), 3000);
	QVERIFY(!hostB.payloads.contains(QByteArrayLiteral("dropped")));

	connectionA.disconnect(DisconnectReason::LocalRequest);
	connectionB.disconnect(DisconnectReason::LocalRequest);
}

#ifdef REDCOMPLEX_WITH_GNS
void TestNet::testGns_PeerIdIdentity() {
	const auto keys = Identity::fromMasterSeed(makeSeed(23));
	QVERIFY(keys.has_value());
	const auto peerId = Identity::peerId(keys->signPublicKey).toLatin1();

	SteamNetworkingIdentity identity;
	QVERIFY(gnsIdentityFromPeerId(peerId, &identity));

	int length = 0;
	const auto* bytes = identity.GetGenericBytes(length);
	QVERIFY(bytes);
	QCOMPARE(length, 16);
	QCOMPARE(QByteArray(reinterpret_cast<const char*>(bytes), length),
		QByteArray::fromHex(peerId));

	QVERIFY(!gnsIdentityFromPeerId(QByteArrayLiteral("not-a-valid-peer-id"), &identity));
	QVERIFY(!gnsIdentityFromPeerId(QByteArrayLiteral("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"),
		&identity));
}

void TestNet::testGns_P2PListen() {
	const auto keys = Identity::fromMasterSeed(makeSeed(24));
	QVERIFY(keys.has_value());

	GnsPeerTransport transport;
	auto config = makeConfig(*keys, QStringLiteral("Alice"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	config.enableP2P = true;
	config.lanDiscovery = false;

	QVERIFY(transport.start(config));
	QVERIFY(transport.isP2PListening());
	QVERIFY(transport.localPort() != 0);
	transport.stop();
	QVERIFY(!transport.isP2PListening());
}

void TestNet::testGns_ConnectsOverLocalhost() {
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(21));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(22));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	GnsPeerTransport alice;
	GnsPeerTransport bob;
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	auto aliceConfig = makeConfig(*aliceKeys, QStringLiteral("Alice"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	auto bobConfig = makeConfig(*bobKeys, QStringLiteral("Bob"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	const quint16 discoveryPort = randomDiscoveryPort();
	aliceConfig.discoveryPort = discoveryPort;
	bobConfig.discoveryPort = discoveryPort;
	aliceConfig.discoveryIntervalMs = 100;
	bobConfig.discoveryIntervalMs = 100;
	aliceConfig.discoveryTimeoutMs = 1000;
	bobConfig.discoveryTimeoutMs = 1000;
	QVERIFY(alice.start(aliceConfig));
	QVERIFY(bob.start(bobConfig));
	QVERIFY(alice.localPort() != 0);
	QVERIFY(bob.localPort() != 0);

	QTRY_VERIFY_WITH_TIMEOUT(alice.discoveredPeers().size() == 1, 5000);
	const auto peer = alice.discoveredPeers().first();
	QCOMPARE(peer.id, bob.localPeerId());
	QCOMPARE(peer.port, bob.localPort());
	QVERIFY(!peer.address.isNull());

	QVERIFY(alice.connectTo(peer));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 15000);

	auto* channel = alice.channel(bob.localPeerId(), 1);
	QVERIFY(channel);
	QCOMPARE(channel->send(QByteArrayLiteral("gns")), SendStatus::Ok);
	QTRY_VERIFY_WITH_TIMEOUT(bobListener.messages.size() == 1, 10000);
	QCOMPARE(bobListener.messages.first().payload, QByteArrayLiteral("gns"));

	alice.disconnect(bob.localPeerId(), DisconnectReason::LocalRequest);
	QTRY_VERIFY_WITH_TIMEOUT(!bobListener.disconnected.isEmpty(), 10000);
	QCOMPARE(bobListener.reasons.last(), DisconnectReason::RemoteRequest);
}

void TestNet::testGns_ConnectsByAddressWithoutPeerId() {
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(25));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(26));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	GnsPeerTransport alice;
	GnsPeerTransport bob;
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	auto aliceConfig = makeConfig(*aliceKeys, QStringLiteral("Alice"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	auto bobConfig = makeConfig(*bobKeys, QStringLiteral("Bob"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	aliceConfig.lanDiscovery = false;
	bobConfig.lanDiscovery = false;
	QVERIFY(alice.start(aliceConfig));
	QVERIFY(bob.start(bobConfig));

	// Так делает collab join: адрес известен, peerId узнаётся из рукопожатия.
	PeerInfo peer;
	peer.address = QHostAddress::LocalHost;
	peer.port = bob.localPort();
	QVERIFY(alice.connectTo(peer));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 10000);
	QCOMPARE(aliceListener.connected.first().id, bob.localPeerId());
}

void TestNet::testGns_ReliabilityFlagsAndUnreliableChannel() {
	QCOMPARE(GnsPeerLink::sendFlagsForReliability(Reliability::Unreliable),
		int(k_nSteamNetworkingSend_Unreliable));
	QCOMPARE(GnsPeerLink::sendFlagsForReliability(Reliability::UnreliableOrdered),
		int(k_nSteamNetworkingSend_Unreliable));
	QCOMPARE(GnsPeerLink::sendFlagsForReliability(Reliability::Reliable),
		int(k_nSteamNetworkingSend_Reliable));
	QCOMPARE(GnsPeerLink::sendFlagsForReliability(Reliability::ReliableOrdered),
		int(k_nSteamNetworkingSend_Reliable));
	QVERIFY(!(GnsPeerLink::sendFlagsForReliability(Reliability::Unreliable)
		& k_nSteamNetworkingSend_Reliable));
	QVERIFY(GnsPeerLink::sendFlagsForReliability(Reliability::Reliable)
		& k_nSteamNetworkingSend_Reliable);

	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(51));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(52));
	QVERIFY(aliceKeys.has_value() && bobKeys.has_value());

	GnsPeerTransport alice;
	GnsPeerTransport bob;
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	auto aliceConfig = makeConfig(*aliceKeys, QStringLiteral("Alice"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.chat") });
	auto bobConfig = makeConfig(*bobKeys, QStringLiteral("Bob"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.chat") });
	const QVector<ChannelSpec> channels = {
		{ 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
		{ 2, QStringLiteral("assets"), Reliability::Reliable, 64 * 1024 },
		{ 7, QStringLiteral("presence"), Reliability::Unreliable, 16 * 1024 },
	};
	aliceConfig.channels = channels;
	bobConfig.channels = channels;
	aliceConfig.lanDiscovery = false;
	bobConfig.lanDiscovery = false;
	QVERIFY(alice.start(aliceConfig));
	QVERIFY(bob.start(bobConfig));

	PeerInfo peer;
	peer.address = QHostAddress::LocalHost;
	peer.port = bob.localPort();
	QVERIFY(alice.connectTo(peer));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 10000);

	auto* presenceChannel = alice.channel(bob.localPeerId(), 7);
	QVERIFY(presenceChannel);
	const QByteArray presencePayload = QByteArrayLiteral("unreliable-presence");
	QCOMPARE(presenceChannel->send(presencePayload), SendStatus::Ok);
	const auto hasPresence = [&]() {
		for (const auto& message : bobListener.messages) {
			if (message.channel == 7 && message.payload == presencePayload) {
				return true;
			}
		}
		return false;
	};
	QTRY_VERIFY_WITH_TIMEOUT(hasPresence(), 5000);

	// Соседний надёжный канал через ту же GNS-линку продолжает доставлять крупные
	// данные без потерь (совместная работа очереди reliable и прямой отправки).
	auto* assetsChannel = alice.channel(bob.localPeerId(), 2);
	QVERIFY(assetsChannel);
	const QByteArray assetPayload(48 * 1024, 'A');
	QCOMPARE(assetsChannel->send(assetPayload), SendStatus::Ok);
	const auto hasAsset = [&]() {
		for (const auto& message : bobListener.messages) {
			if (message.channel == 2 && message.payload == assetPayload) {
				return true;
			}
		}
		return false;
	};
	QTRY_VERIFY_WITH_TIMEOUT(hasAsset(), 5000);
	QVERIFY(!assetsChannel->stats().messagesDropped);

	alice.disconnect(bob.localPeerId(), DisconnectReason::LocalRequest);
	QTRY_VERIFY_WITH_TIMEOUT(!bobListener.disconnected.isEmpty(), 5000);
}

void TestNet::testGns_LanDiscoveryLiveToggle() {
#ifdef REDCOMPLEX_WITH_GNS
	const auto aKeys = Identity::fromMasterSeed(makeSeed(71));
	const auto bKeys = Identity::fromMasterSeed(makeSeed(72));
	QVERIFY(aKeys.has_value() && bKeys.has_value());
	const quint16 discoveryPort = randomDiscoveryPort();

	// A объявляет себя в LAN, B стартует с выключенным флажком discovery (по умолчанию
	// пользователь только включает GNS-сеть) — B всё равно обязан увидеть A.
	GnsPeerTransport a;
	GnsPeerTransport b;
	auto aCfg = makeConfig(*aKeys, QStringLiteral("Announcer"),
		QByteArrayLiteral("redcomplex.tools"), QStringList{});
	aCfg.listenPort = 0;
	aCfg.lanDiscovery = true;
	aCfg.discoveryAnnounce = true;
	aCfg.discoveryPort = discoveryPort;
	aCfg.discoveryIntervalMs = 100;
	aCfg.discoveryTimeoutMs = 1500;
	auto bCfg = aCfg;
	bCfg.identity = Identity::createCard(*bKeys, QStringLiteral("PassiveClient"));
	bCfg.displayName = QStringLiteral("PassiveClient");
	auto bSignKeys = *bKeys;
	bCfg.signTranscript = [bSignKeys](const QByteArray& t) { return Identity::sign(bSignKeys, t); };
	bCfg.lanDiscovery = false;
	bCfg.discoveryAnnounce = false;

	QVERIFY2(a.start(aCfg), "GNS A failed to start");
	QVERIFY2(b.start(bCfg), "GNS B failed to start");

	auto hasPeer = [](GnsPeerTransport& t, const PeerId& id) {
		for (const auto& p : t.discoveredPeers()) {
			if (p.id == id) return true;
		}
		return false;
	};

	QTRY_VERIFY_WITH_TIMEOUT(hasPeer(b, a.localPeerId()), 5000);
	QTest::qWait(400);
	QVERIFY2(!hasPeer(a, b.localPeerId()), "Passive client must not announce itself before enabling discovery");

	b.setLanDiscoveryEnabled(true);
	QTRY_VERIFY_WITH_TIMEOUT(hasPeer(a, b.localPeerId()), 5000);

	// При выключении флажка B прекращает объявлять себя, но продолжает видеть A.
	b.setLanDiscoveryEnabled(false);
	QVERIFY(hasPeer(b, a.localPeerId()));
	QTRY_VERIFY_WITH_TIMEOUT(!hasPeer(a, b.localPeerId()), 5000);
	QVERIFY(hasPeer(b, a.localPeerId()));

	b.stop();
	a.stop();
#endif
}

#endif

void TestNet::testNat_ProtocolCodecs() {
	const QByteArray ssdp = UpnpCodec::buildSsdpSearch();
	QVERIFY(ssdp.contains("M-SEARCH * HTTP/1.1\r\n"));
	QVERIFY(ssdp.contains("HOST: 239.255.255.250:1900\r\n"));

	QCOMPARE(UpnpCodec::parseLocation(QByteArrayLiteral(
		"HTTP/1.1 200 OK\r\nlocation: http://192.168.1.1:1900/root.xml\r\n"
		"ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n")),
		QStringLiteral("http://192.168.1.1:1900/root.xml"));
	QVERIFY(UpnpCodec::parseLocation(QByteArrayLiteral(
		"HTTP/1.1 200 OK\r\nST: ssdp:all\r\n\r\n")).isEmpty());

	QUrl controlUrl;
	QString serviceType;
	QVERIFY(UpnpCodec::parseServiceFromDescription(QByteArrayLiteral(
		"<?xml version=\"1.0\"?><root><device><serviceList><service>"
		"<serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>"
		"<controlURL>/ctl/igd</controlURL></service></serviceList></device></root>"),
		QUrl(QStringLiteral("http://192.168.1.1:1900/root.xml")), &controlUrl, &serviceType));
	QCOMPARE(controlUrl.toString(), QStringLiteral("http://192.168.1.1:1900/ctl/igd"));
	QCOMPARE(serviceType, QStringLiteral("urn:schemas-upnp-org:service:WANIPConnection:1"));
	QVERIFY(!UpnpCodec::parseServiceFromDescription(QByteArrayLiteral("<root/>"),
		QUrl(QStringLiteral("http://192.168.1.1/")), &controlUrl, &serviceType));

	const QByteArray soap = UpnpCodec::buildSoapEnvelope(
		QStringLiteral("urn:test:1"), QStringLiteral("AddPortMapping"), {
			{ QStringLiteral("NewDescription"), QStringLiteral("a&b<c>") }
		});
	QVERIFY(soap.contains("<u:AddPortMapping xmlns:u=\"urn:test:1\">"));
	QVERIFY(soap.contains("a&amp;b&lt;c&gt;"));

	const QByteArray fault = QByteArrayLiteral(
		"<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\"><s:Body><s:Fault>"
		"<detail><UPnPError><errorCode>718</errorCode>"
		"<errorDescription>ConflictInMappingEntry</errorDescription></UPnPError></detail>"
		"</s:Fault></s:Body></s:Envelope>");
	int faultCode = 0;
	QString faultDescription;
	QVERIFY(UpnpCodec::parseSoapError(fault, &faultCode, &faultDescription));
	QCOMPARE(faultCode, 718);
	QCOMPARE(faultDescription, QStringLiteral("ConflictInMappingEntry"));
	QVERIFY(!UpnpCodec::parseSoapError(QByteArrayLiteral("<ok/>"), &faultCode, nullptr));

	QCOMPARE(NatPmpCodec::buildExternalAddressRequest(), QByteArray(2, '\0'));
	const QByteArray mapReq = NatPmpCodec::buildMappingRequest(0x1234, 0x5678, 3600);
	QCOMPARE(mapReq.size(), 12);
	QCOMPARE(quint8(mapReq[4]), quint8(0x12));
	QCOMPARE(quint8(mapReq[5]), quint8(0x34));
	QCOMPARE(quint8(mapReq[6]), quint8(0x56));
	QCOMPARE(quint8(mapReq[7]), quint8(0x78));

	QByteArray addrResp(12, '\0');
	uchar* addrPtr = reinterpret_cast<uchar*>(addrResp.data());
	addrPtr[1] = 128;
	qToBigEndian<quint32>(77, addrPtr + 4);
	qToBigEndian<quint32>(0xc6336416u, addrPtr + 8);
	const auto decodedAddr = NatPmpCodec::decodeAddressResponse(addrResp);
	QVERIFY(decodedAddr.valid);
	QCOMPARE(decodedAddr.externalAddress, QHostAddress(QStringLiteral("198.51.100.22")));
	addrResp[1] = char(129);
	QVERIFY(!NatPmpCodec::decodeAddressResponse(addrResp).valid);

	QByteArray mapResp(16, '\0');
	uchar* mapPtr = reinterpret_cast<uchar*>(mapResp.data());
	mapPtr[1] = 130;
	qToBigEndian<quint32>(77, mapPtr + 4);
	qToBigEndian<quint16>(12345, mapPtr + 8);
	qToBigEndian<quint16>(23456, mapPtr + 10);
	qToBigEndian<quint32>(3600, mapPtr + 12);
	const auto decodedMap = NatPmpCodec::decodeMappingResponse(mapResp);
	QVERIFY(decodedMap.valid);
	QCOMPARE(decodedMap.internalPort, quint16(12345));
	QCOMPARE(decodedMap.externalPort, quint16(23456));
	QCOMPARE(decodedMap.lifetimeSeconds, quint32(3600));
	QVERIFY(!NatPmpCodec::decodeMappingResponse(mapResp.left(10)).valid);

	QVERIFY(isNonPublicWanAddress(QHostAddress(QStringLiteral("10.1.2.3"))));
	QVERIFY(isNonPublicWanAddress(QHostAddress(QStringLiteral("172.16.0.1"))));
	QVERIFY(isNonPublicWanAddress(QHostAddress(QStringLiteral("192.168.1.1"))));
	QVERIFY(isNonPublicWanAddress(QHostAddress(QStringLiteral("100.64.0.7"))));
	QVERIFY(isNonPublicWanAddress(QHostAddress(QStringLiteral("169.254.1.1"))));
	QVERIFY(!isNonPublicWanAddress(QHostAddress(QStringLiteral("172.32.0.1"))));
	QVERIFY(!isNonPublicWanAddress(QHostAddress(QStringLiteral("203.0.113.45"))));
	QVERIFY(!isNonPublicWanAddress(QHostAddress(QStringLiteral("8.8.8.8"))));
}

void TestNet::testNat_SignalCodec() {
	const QVector<QByteArray> packets = {
		QByteArray::fromHex("00ff1045"),
		QByteArray("hello p2p signaling", 19)
	};
	const QByteArray encoded = P2pSignalCodec::encodeList(packets);
	QVector<QByteArray> decoded;
	QString error;
	QVERIFY2(P2pSignalCodec::decodeList(QString::fromLatin1(encoded), &decoded, &error),
		qPrintable(error));
	QCOMPARE(decoded, packets);

	QVector<QByteArray> ignored;
	QVERIFY(!P2pSignalCodec::decodeList(QString(), &ignored, &error));
	QVERIFY(!P2pSignalCodec::decodeList(QStringLiteral("not a code"), &ignored, &error));

	QByteArray rawWrongMagic = QByteArrayLiteral("XXXXX") + QByteArray(10, '\0');
	QVERIFY(!P2pSignalCodec::decodeList(QString::fromLatin1(
		rawWrongMagic.toBase64(QByteArray::Base64UrlEncoding)), &ignored, &error));

	QByteArray brokenRaw = QByteArrayLiteral("RCSI1");
	brokenRaw.append(char(0)).append(char(1));
	brokenRaw.append(char(0)).append(char(0)).append(char(0)).append(char(10));
	brokenRaw.append(QByteArray("ab", 2));
	QVERIFY(!P2pSignalCodec::decodeList(QString::fromLatin1(
		brokenRaw.toBase64(QByteArray::Base64UrlEncoding)), &ignored, &error));
}

void TestNet::testNat_UpnpMappingRetriesAndRemoves() {
	FakeUpnpRouter router;
	router.occupiedPort = 23456;
	QVERIFY(router.start());

	NatMapperOptions options;
	options.allowUpnp = true;
	options.allowNatPmp = false;
	options.descriptionUrlOverride = router.descriptionUrl();
	options.responseTimeoutMs = 2000;
	options.leaseSeconds = 1200;

	NatPortMapper mapper(nullptr, options);
	mapper.startMapping(12345, 23456);
	QTRY_VERIFY_WITH_TIMEOUT(mapper.isMapped(), 5000);
	QCOMPARE(router.conflictCount, 1);
	QCOMPARE(router.lastInternalPort, quint16(12345));
	QCOMPARE(mapper.info().externalPort, quint16(23457));
	QCOMPARE(mapper.info().method, QStringLiteral("upnp"));
	QCOMPARE(mapper.info().externalAddress, QHostAddress(QStringLiteral("203.0.113.45")));
	QCOMPARE(mapper.info().status, QStringLiteral("mapped"));

	mapper.evaluateObservation(QHostAddress(QStringLiteral("203.0.113.45")));
	QVERIFY(!mapper.info().cgnatOrDoubleNat);
	mapper.evaluateObservation(QHostAddress(QStringLiteral("198.51.100.9")));
	QVERIFY(mapper.info().cgnatOrDoubleNat);
	QCOMPARE(mapper.info().status, QStringLiteral("double-nat"));

	mapper.removeMapping();
	QVERIFY(!mapper.isMapped());
	QTRY_VERIFY_WITH_TIMEOUT(router.deleteCalled, 3000);
	QCOMPARE(mapper.info().status, QStringLiteral("off"));
}

void TestNet::testNat_NatPmpMappingAndLeaseRemoval() {
	QUdpSocket gatewaySocket;
	QVERIFY(gatewaySocket.bind(QHostAddress::LocalHost, 0));

	quint32 lastLifetime = 1;
	quint16 lastExternalPort = 0;
	connect(&gatewaySocket, &QUdpSocket::readyRead, &gatewaySocket, [&] {
		while (gatewaySocket.hasPendingDatagrams()) {
			const QNetworkDatagram datagram = gatewaySocket.receiveDatagram();
			const QByteArray request = datagram.data();
			if (request == NatPmpCodec::buildExternalAddressRequest()) {
				QByteArray response(12, '\0');
				uchar* out = reinterpret_cast<uchar*>(response.data());
				out[1] = 128;
				qToBigEndian<quint32>(10, out + 4);
				qToBigEndian<quint32>(0xcb00712du, out + 8);
				gatewaySocket.writeDatagram(response, datagram.senderAddress(),
					datagram.senderPort());
			}
			else if (request.size() == 12 && quint8(request.at(1)) == 2) {
				const uchar* in = reinterpret_cast<const uchar*>(request.constData());
				const quint16 internalPort = qFromBigEndian<quint16>(in + 4);
				const quint16 externalPort = qFromBigEndian<quint16>(in + 6);
				const quint32 lifetime = qFromBigEndian<quint32>(in + 8);
				lastLifetime = lifetime;
				lastExternalPort = externalPort;

				QByteArray response(16, '\0');
				uchar* out = reinterpret_cast<uchar*>(response.data());
				out[1] = 130;
				qToBigEndian<quint32>(10, out + 4);
				qToBigEndian<quint16>(internalPort, out + 8);
				qToBigEndian<quint16>(externalPort, out + 10);
				qToBigEndian<quint32>(lifetime == 0 ? 0 : 3600, out + 12);
				gatewaySocket.writeDatagram(response, datagram.senderAddress(),
					datagram.senderPort());
			}
		}
	});

	NatMapperOptions options;
	options.allowUpnp = false;
	options.allowNatPmp = true;
	options.gatewayOverride = QHostAddress::LocalHost;
	options.natPmpPort = gatewaySocket.localPort();
	options.leaseSeconds = 1200;
	options.responseTimeoutMs = 2000;

	NatPortMapper mapper(nullptr, options);
	mapper.startMapping(12345, 24500);
	QTRY_VERIFY_WITH_TIMEOUT(mapper.isMapped(), 3000);
	QCOMPARE(mapper.info().method, QStringLiteral("nat-pmp"));
	QCOMPARE(mapper.info().externalPort, quint16(24500));
	QCOMPARE(mapper.info().externalAddress, QHostAddress(QStringLiteral("203.0.113.45")));
	QCOMPARE(mapper.info().leaseSeconds, 3600);

	mapper.removeMapping();
	QVERIFY(!mapper.isMapped());
	QTRY_COMPARE_WITH_TIMEOUT(lastLifetime, quint32(0), 3000);
	QCOMPARE(lastExternalPort, quint16(24500));
}

namespace {
QByteArray makeStunXorResponse(const QByteArray& txId, const QHostAddress& ip,
	quint16 port, bool includeMappedFirst = false) {
	QByteArray attrs;
	const auto appendAttr = [&attrs](quint16 type, const QByteArray& value) {
		QByteArray header(4, '\0');
		uchar* p = reinterpret_cast<uchar*>(header.data());
		qToBigEndian<quint16>(type, p);
		qToBigEndian<quint16>(static_cast<quint16>(value.size()), p + 2);
		attrs.append(header).append(value);
		while (attrs.size() % 4 != 0) {
			attrs.append('\0');
		}
	};
	const auto makeValue = [](quint16 portValue, quint32 rawIp) {
		QByteArray value(8, '\0');
		uchar* p = reinterpret_cast<uchar*>(value.data());
		p[1] = 1;
		qToBigEndian<quint16>(portValue, p + 2);
		qToBigEndian<quint32>(rawIp, p + 4);
		return value;
	};
	const quint32 ipHost = ip.toIPv4Address();
	if (includeMappedFirst) {
		appendAttr(0x0001, makeValue(port, ipHost));
	}
	appendAttr(0x0020, makeValue(static_cast<quint16>(port ^ 0x2112),
		ipHost ^ 0x2112a442u));

	QByteArray packet(20, '\0');
	uchar* ptr = reinterpret_cast<uchar*>(packet.data());
	qToBigEndian<quint16>(0x0101, ptr);
	qToBigEndian<quint16>(static_cast<quint16>(attrs.size()), ptr + 2);
	qToBigEndian<quint32>(0x2112a442u, ptr + 4);
	std::memcpy(ptr + 8, txId.constData(), 12);
	return packet + attrs;
}
} // namespace

void TestNet::testStun_CodecAndClient() {
	const QByteArray txId = QByteArray::fromHex("00112233445566778899aabb");
	const QByteArray req = StunCodec::buildBindingRequest(txId);
	QCOMPARE(req.size(), 20);
	QCOMPARE(quint8(req.at(0)), quint8(0x00));
	QCOMPARE(quint8(req.at(1)), quint8(0x01));
	QVERIFY(!StunCodec::buildBindingRequest(QByteArrayLiteral("short")).size());

	const QByteArray response = makeStunXorResponse(txId,
		QHostAddress(QStringLiteral("203.0.113.88")), 45678, true);
	QHostAddress parsedAddress;
	quint16 parsedPort = 0;
	QVERIFY(StunCodec::parseBindingResponse(response, txId, &parsedAddress, &parsedPort));
	QCOMPARE(parsedAddress, QHostAddress(QStringLiteral("203.0.113.88")));
	QCOMPARE(parsedPort, quint16(45678));

	QVERIFY(!StunCodec::parseBindingResponse(response.left(25), txId, &parsedAddress, &parsedPort));
	QByteArray wrongTx = response;
	wrongTx[10] = char(wrongTx.at(10) ^ 0xff);
	QVERIFY(!StunCodec::parseBindingResponse(wrongTx, txId, &parsedAddress, &parsedPort));
	QByteArray wrongCookie = response;
	wrongCookie[4] = char(0);
	QVERIFY(!StunCodec::parseBindingResponse(wrongCookie, txId, &parsedAddress, &parsedPort));

	QUdpSocket fakeStun;
	QVERIFY(fakeStun.bind(QHostAddress::LocalHost, 0));
	connect(&fakeStun, &QUdpSocket::readyRead, &fakeStun, [&] {
		while (fakeStun.hasPendingDatagrams()) {
			const QNetworkDatagram datagram = fakeStun.receiveDatagram();
			const QByteArray data = datagram.data();
			if (data.size() < 20) {
				continue;
			}
			fakeStun.writeDatagram(makeStunXorResponse(data.mid(8, 12),
				QHostAddress(QStringLiteral("203.0.113.99")), 54321),
				datagram.senderAddress(), datagram.senderPort());
		}
	});

	StunClient client;
	client.start({ QStringLiteral("stun:127.0.0.1:%1").arg(fakeStun.localPort()),
		QStringLiteral("127.0.0.1:%1").arg(fakeStun.localPort()) }, 2000);
	QTRY_VERIFY_WITH_TIMEOUT(client.observation().valid, 2000);
	QCOMPARE(client.observation().address, QHostAddress(QStringLiteral("203.0.113.99")));
	QCOMPARE(client.observation().port, quint16(54321));
	QCOMPARE(client.observation().server, QStringLiteral("127.0.0.1"));

	QUdpSocket silentSocket;
	QVERIFY(silentSocket.bind(QHostAddress::LocalHost, 0));
	StunClient timeoutClient;
	timeoutClient.start({ QStringLiteral("127.0.0.1:%1").arg(silentSocket.localPort()) }, 300);
	QTRY_VERIFY_WITH_TIMEOUT(!timeoutClient.observation().error.isEmpty(), 1500);
	QVERIFY(!timeoutClient.observation().valid);
}

#ifdef REDCOMPLEX_WITH_GNS
void TestNet::testGns_P2PCustomSignalingOverStreamRelay() {
	QTcpServer relay;
	QVERIFY(relay.listen(QHostAddress::LocalHost, 0));
	QVector<QTcpSocket*> peers;
	QObject::connect(&relay, &QTcpServer::newConnection, &relay, [&] {
		while (relay.hasPendingConnections()) {
			QTcpSocket* socket = relay.nextPendingConnection();
			peers.append(socket);
			QObject::connect(socket, &QTcpSocket::readyRead, &relay, [&, socket] {
				if (peers.size() != 2) {
					return;
				}
				QTcpSocket* other = peers.at(0) == socket ? peers.at(1) : peers.at(0);
				other->write(socket->readAll());
			});
		}
	});

	QProcess serverProcess;
	QProcess clientProcess;
	serverProcess.setProcessChannelMode(QProcess::SeparateChannels);
	clientProcess.setProcessChannelMode(QProcess::SeparateChannels);
	const QString exe = QCoreApplication::applicationFilePath();
	const QString relayPort = QString::number(relay.serverPort());
	serverProcess.start(exe, { QStringLiteral("--gns-p2p-child"),
		QStringLiteral("server"), QStringLiteral("--role"), QStringLiteral("server"),
		QStringLiteral("--relay-port"), relayPort, QStringLiteral("--server-seed"),
		QStringLiteral("301") });
	clientProcess.start(exe, { QStringLiteral("--gns-p2p-child"),
		QStringLiteral("client"), QStringLiteral("--role"), QStringLiteral("client"),
		QStringLiteral("--relay-port"), relayPort, QStringLiteral("--server-seed"),
		QStringLiteral("301") });

	QTRY_VERIFY_WITH_TIMEOUT(
		serverProcess.state() == QProcess::NotRunning
		&& clientProcess.state() == QProcess::NotRunning, 30000);
	QVERIFY(serverProcess.state() == QProcess::NotRunning);
	QVERIFY(clientProcess.state() == QProcess::NotRunning);

	const QByteArray serverOut = serverProcess.readAllStandardOutput();
	const QByteArray clientOut = clientProcess.readAllStandardOutput();
	const QByteArray serverErr = serverProcess.readAllStandardError();
	const QByteArray clientErr = clientProcess.readAllStandardError();
	qInfo("P2P server stdout: %s", serverOut.constData());
	qInfo("P2P client stdout: %s", clientOut.constData());
	if (serverProcess.exitCode() != 0 || clientProcess.exitCode() != 0
		|| serverProcess.exitStatus() != QProcess::NormalExit
		|| clientProcess.exitStatus() != QProcess::NormalExit) {
		qWarning("P2P server stderr: %s", serverErr.constData());
		qWarning("P2P client stderr: %s", clientErr.constData());
	}
	QCOMPARE(serverProcess.exitStatus(), QProcess::NormalExit);
	QCOMPARE(clientProcess.exitStatus(), QProcess::NormalExit);
	QCOMPARE(serverProcess.exitCode(), 0);
	QCOMPARE(clientProcess.exitCode(), 0);
	QVERIFY(serverOut.contains("SERVER_P2P_OK"));
	QVERIFY(clientOut.contains("CLIENT_P2P_OK"));
}
#endif

void TestNet::testGns_TwoTransportsDefaultLanDiscoveryAndConnect() {
#ifdef REDCOMPLEX_WITH_GNS
	const auto aKeys = Identity::fromMasterSeed(makeSeed(181));
	const auto bKeys = Identity::fromMasterSeed(makeSeed(182));
	QVERIFY(aKeys && bKeys);
	GnsPeerTransport a;
	GnsPeerTransport b;
	auto aCfg = makeConfig(*aKeys, QStringLiteral("NodeA"),
		QByteArrayLiteral("redcomplex.tools"), QStringList{});
	aCfg.listenPort = 0;
	aCfg.lanDiscovery = true;
	aCfg.discoveryAnnounce = true;
	aCfg.discoveryIntervalMs = 200;
	aCfg.discoveryTimeoutMs = 3000;
	auto bCfg = aCfg;
	bCfg.identity = Identity::createCard(*bKeys, QStringLiteral("NodeB"));
	bCfg.displayName = QStringLiteral("NodeB");
	auto bSignKeys = *bKeys;
	bCfg.signTranscript = [bSignKeys](const QByteArray& t) { return Identity::sign(bSignKeys, t); };

	RecordingListener aListener;
	RecordingListener bListener;
	a.setListener(&aListener);
	b.setListener(&bListener);
	QVERIFY2(a.start(aCfg), "GNS A failed to start");
	QVERIFY2(b.start(bCfg), "GNS B failed to start");
	qInfo() << "GNS A port=" << a.localPort() << "B port=" << b.localPort();
	const bool foundEachOther = QTest::qWaitFor([&] {
		bool aSeesB = false, bSeesA = false;
		for (const auto& p : a.discoveredPeers()) if (p.id == b.localPeerId()) aSeesB = true;
		for (const auto& p : b.discoveredPeers()) if (p.id == a.localPeerId()) bSeesA = true;
		return aSeesB && bSeesA;
	}, 6000);
	for (const auto& p : b.discoveredPeers()) {
		qInfo() << "B discovered id=" << QString::fromLatin1(p.id) << "addr=" << p.address.toString() << "port=" << p.port;
	}
	QVERIFY2(foundEachOther, "GNS A and B did not discover each other on default multicast group/port");

	const PeerInfo* targetB = nullptr;
	PeerInfo targetCopy;
	for (const auto& p : b.discoveredPeers()) {
		if (p.id == a.localPeerId()) { targetCopy = p; targetB = &targetCopy; }
	}
	QVERIFY(targetB != nullptr);
	if (!targetB) return;
	QVERIFY2(b.connectTo(*targetB), "connectTo discovered A failed");
	QVERIFY2(QTest::qWaitFor([&] { return !b.peers().isEmpty() && !a.peers().isEmpty(); }, 10000),
		"Connected peers did not establish after discovery");
	b.stop();
	a.stop();
#endif
}

#ifdef REDCOMPLEX_WITH_GNS
int runLanDiscChild(const QStringList& args) {
	const QString mode = args.at(2);
	const int tag = args.at(3).toInt();
	const int discoveryPort = args.at(4).toInt();
	const QByteArray expectedPeer = args.at(5).toLatin1(); // 32 hex ASCII, не fromHex

	const auto keys = Identity::fromMasterSeed(makeSeed(tag));
	if (!keys) return 3;
	GnsPeerTransport transport;
	auto cfg = makeConfig(*keys, mode == QLatin1String("announce")
		? QStringLiteral("ChildAnnouncer") : QStringLiteral("ChildPassive"),
		QByteArrayLiteral("redcomplex.tools"), QStringList{});
	cfg.listenPort = 0;
	cfg.lanDiscovery = (mode == QLatin1String("announce"));
	cfg.discoveryAnnounce = cfg.lanDiscovery;
	cfg.discoveryPort = static_cast<quint16>(discoveryPort);
	cfg.discoveryIntervalMs = 150;
	cfg.discoveryTimeoutMs = 4000;

	QTimer timer;
	timer.setInterval(50);
	QTimer timeoutTimer;
	timeoutTimer.setSingleShot(true);
	if (!expectedPeer.isEmpty()) {
		QObject::connect(&timeoutTimer, &QTimer::timeout, [&]() {
			printf("LAN_DISC_TIMEOUT role=%s seen=%d\n", mode.toUtf8().constData(),
				int(transport.discoveredPeers().size()));
			fflush(stdout);
			transport.stop();
			QCoreApplication::exit(2);
		});
	}
	QObject::connect(&timer, &QTimer::timeout, [&]() {
		if (expectedPeer.isEmpty()) return;
		for (const auto& p : transport.discoveredPeers()) {
			if (p.id == expectedPeer) {
				printf("LAN_DISC_FOUND role=%s addr=%s port=%u\n",
					mode.toUtf8().constData(), p.address.toString().toUtf8().constData(),
					unsigned(p.port));
				fflush(stdout);
				transport.stop();
				QCoreApplication::exit(0);
				return;
			}
		}
	});
	if (!transport.start(cfg)) {
		printf("LAN_DISC_START_FAIL\n");
		fflush(stdout);
		return 4;
	}
	timer.start();
	if (!expectedPeer.isEmpty()) timeoutTimer.start(10000);
	return QCoreApplication::exec();
}
#endif

void TestNet::testGns_LanDiscoveryAcrossSeparateProcesses() {
#ifdef REDCOMPLEX_WITH_GNS
	const auto aKeys = Identity::fromMasterSeed(makeSeed(251));
	QVERIFY(aKeys.has_value());
	const QByteArray aId = Identity::peerId(aKeys->signPublicKey).toLatin1();
	const int port = randomDiscoveryPort();

	// Два отдельных процесса ОС: A объявляет себя в LAN, B — пассивный клиент GNS
	// (объявление выключено) — B обязан найти A через маяки/широковещательные пакеты.
	QProcess announcer;
	announcer.setProgram(QCoreApplication::applicationFilePath());
	announcer.setArguments({ QStringLiteral("--lan-disc-child"),
		QStringLiteral("announce"), QStringLiteral("251"), QString::number(port), QString() });
	announcer.start();
	QVERIFY(announcer.waitForStarted(5000));

	QProcess passive;
	passive.setProgram(QCoreApplication::applicationFilePath());
	passive.setArguments({ QStringLiteral("--lan-disc-child"),
		QStringLiteral("passive"), QStringLiteral("252"), QString::number(port),
		QString::fromLatin1(aId) });
	passive.start();
	QVERIFY(passive.waitForStarted(5000));

	const bool bFinished = passive.waitForFinished(15000);
	const QByteArray bOut = passive.readAllStandardOutput() + passive.readAllStandardError();

	announcer.terminate();
	if (!announcer.waitForFinished(3000)) {
		announcer.kill();
		announcer.waitForFinished(3000);
	}

	QVERIFY2(bFinished, qPrintable(QString::fromUtf8(bOut)));
	QVERIFY2(passive.exitCode() == 0 && bOut.contains("LAN_DISC_FOUND"),
		qPrintable(QStringLiteral("B out: %1").arg(QString::fromUtf8(bOut))));
#endif
}

int main(int argc, char* argv[]) {
	QCoreApplication app(argc, argv);
#ifdef REDCOMPLEX_WITH_GNS
	if (app.arguments().contains(QStringLiteral("--gns-p2p-child"))) {
		return runGnsP2PChild(app, app.arguments());
	}
	if (app.arguments().contains(QStringLiteral("--lan-disc-child"))) {
		return runLanDiscChild(app.arguments());
	}
#endif
	TestNet testObject;
	return QTest::qExec(&testObject, argc, argv);
}

#include "test_net.moc"
