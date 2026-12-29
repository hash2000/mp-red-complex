#include "Libs/Net/session/peer_connection.h"

#include "Libs/Net/protocol/handshake_frame.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QUuid>
#include <QtEndian>

#include <algorithm>

class PeerChannel final : public IPeerChannel {
public:
	PeerChannel(PeerConnection* connection, ChannelSpec spec)
		: connection(connection)
		, spec(std::move(spec)) {
	}

	ChannelId id() const override { return spec.id; }
	QString name() const override { return spec.name; }
	bool isOpen() const override {
		return connection != nullptr && connection->isConnected();
	}

	SendStatus send(const QByteArray& payload, Reliability reliability) override {
		return connection
			? connection->send(spec.id, payload, reliability)
			: SendStatus::ChannelClosed;
	}

	SendStatus send(const QByteArray& payload) override {
		return send(payload, spec.defaultReliability);
	}

	qint64 pendingBytes() const override {
		return connection ? connection->pendingBytes() : 0;
	}
	quint32 maxPayloadBytes() const override { return spec.maxPayloadBytes; }
	ChannelStats stats() const override { return channelStats; }

	void noteSent(qint64 bytes) {
		channelStats.messagesSent++;
		channelStats.bytesSent += bytes;
	}

	void noteReceived(qint64 bytes) {
		channelStats.messagesReceived++;
		channelStats.bytesReceived += bytes;
	}

	void noteDropped() {
		channelStats.messagesDropped++;
	}

private:
	PeerConnection* connection = nullptr;
	ChannelSpec spec;
	ChannelStats channelStats;
};

namespace {

QByteArray randomNonce() {
	QByteArray nonce(16, '\0');
	auto* generator = QRandomGenerator::system();
	for (int index = 0; index < nonce.size(); index++) {
		nonce[index] = static_cast<char>(generator->generate() & 0xff);
	}
	return nonce;
}

QVector<ChannelSpec> defaultChannels() {
	return {
		{ 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
		{ 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
		{ 2, QStringLiteral("assets"), Reliability::Reliable, 256 * 1024 },
	};
}

} // namespace

PeerConnection::PeerConnection(TransportConfig config, PeerConnectionHost* host,
	QObject* parent)
	: QObject(parent)
	, config(std::move(config))
	, host(host) {
	if (this->config.channels.isEmpty()) {
		this->config.channels = defaultChannels();
	}
	sessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	localNonce = randomNonce();

	handshakeTimer.setSingleShot(true);
	QObject::connect(&handshakeTimer, &QTimer::timeout, this, [this] {
		failHandshake(QStringLiteral("Таймаут рукопожатия."), DisconnectReason::Timeout);
	});

	pingTimer.setInterval(config.pingIntervalMs);
	QObject::connect(&pingTimer, &QTimer::timeout, this, [this] {
		if (state != State::Connected) {
			return;
		}

		if (activityTimer.elapsed() > this->config.idleTimeoutMs) {
			disconnect(DisconnectReason::Timeout);
			return;
		}

		lastPingMs = QDateTime::currentMSecsSinceEpoch();
		sendFrame(FrameType::Ping, {});
	});
}

PeerConnection::~PeerConnection() {
	stopTimers();
	if (peerLink) {
		peerLink->setReceiver(nullptr);
	}
}

void PeerConnection::setLink(std::unique_ptr<IPeerLink> link) {
	peerLink = std::move(link);
	if (peerLink) {
		peerLink->setReceiver(this);
	}
}

IPeerLink* PeerConnection::link() const {
	return peerLink.get();
}

void PeerConnection::startInitiator() {
	initiator = true;
	if (!peerLink) {
		failHandshake(QStringLiteral("Соединение не установлено."),
			DisconnectReason::TransportError);
		return;
	}

	state = State::Handshaking;
	QString error;
	const auto hello = Handshake::buildHello(config, sessionId, localNonce, &error);
	if (hello.isEmpty()) {
		failHandshake(error, DisconnectReason::HandshakeFailed);
		return;
	}

	const auto frame = HandshakeFrameCodec::decode(hello, &error);
	if (frame) {
		const auto parsed = Handshake::parse(frame->body, false, &error);
		if (parsed) {
			localHandshake = *parsed;
		}
	}

	peerLink->send(hello);
	startTimers();
}

void PeerConnection::startResponder() {
	initiator = false;
	state = State::Handshaking;
	startTimers();
}

bool PeerConnection::isInitiator() const {
	return initiator;
}

void PeerConnection::startTimers() {
	activityTimer.start();
	handshakeTimer.start(config.handshakeTimeoutMs);
}

void PeerConnection::stopTimers() {
	handshakeTimer.stop();
	pingTimer.stop();
}

void PeerConnection::disconnect(DisconnectReason reason) {
	if (state == State::Closed) {
		return;
	}

	const bool wasConnected = state == State::Connected;
	state = State::Closed;
	localClose = true;
	stopTimers();

	if (wasConnected && peerLink && peerLink->isOpen()) {
		sendFrame(FrameType::Bye, {});
	}
	if (peerLink) {
		peerLink->close();
	}

	if (!notified) {
		notified = true;
		if (host) {
			host->onPeerDisconnected(*this, reason);
		}
	}
}

bool PeerConnection::isConnected() const {
	return state == State::Connected;
}

PeerId PeerConnection::peerId() const {
	return remotePeerId;
}

PeerSessionInfo PeerConnection::session() const {
	PeerSessionInfo info;
	info.id = remotePeerId;
	info.displayName = remoteMessage.card.displayName;
	info.role = remoteMessage.role;
	info.features = features;
	info.rttMs = rttMs;
	info.connectedAtMs = connectedAtMs;
	info.identity = remoteMessage.card;
	if (peerLink) {
		if (const auto endpoint = peerLink->remoteEndpoint()) {
			info.address = endpoint->first;
			info.port = endpoint->second;
		}
	}
	return info;
}

const HandshakeMessage& PeerConnection::remoteHandshake() const {
	return remoteMessage;
}

const QVector<ChannelSpec>& PeerConnection::negotiatedChannels() const {
	return channelSpecs;
}

const QStringList& PeerConnection::negotiatedFeatures() const {
	return features;
}

IPeerChannel* PeerConnection::channel(ChannelId id) const {
	const auto it = channels.constFind(id);
	return it == channels.constEnd() ? nullptr : it.value().get();
}

qint64 PeerConnection::pendingBytes() const {
	return peerLink ? peerLink->pendingBytes() : 0;
}

SendStatus PeerConnection::send(ChannelId id, const QByteArray& payload,
	Reliability reliability) {
	if (state != State::Connected || !peerLink || !peerLink->isOpen()) {
		return SendStatus::ChannelClosed;
	}

	const auto it = channels.find(id);
	if (it == channels.end()) {
		return SendStatus::ChannelClosed;
	}

	if (static_cast<quint32>(payload.size()) > it.value()->maxPayloadBytes()) {
		return SendStatus::TooLarge;
	}

	QByteArray body;
	QByteArray header(4, '\0');
	qToLittleEndian(id, header.data());
	header[2] = static_cast<char>(reliability);
	body.append(header);
	body.append(payload);

	const SendStatus status = sendFrame(FrameType::ChannelData, body, reliability);
	const bool unreliable = reliability == Reliability::Unreliable
		|| reliability == Reliability::UnreliableOrdered;
	if (unreliable && status == SendStatus::Backpressure) {
		// Штатное отбрасывание при перегрузке для Unreliable: учитываем в
		// статистике канала, но не выдаём наверх как ошибку (иначе presence
		// и подобные потоки порождали бы ложные ошибки и лишние повторы).
		it.value()->noteDropped();
		return SendStatus::Ok;
	}
	if (status != SendStatus::Ok) {
		return status;
	}
	it.value()->noteSent(payload.size());
	return SendStatus::Ok;
}

TransportStats PeerConnection::stats() const {
	TransportStats result;
	result.peers = state == State::Connected ? 1 : 0;
	for (auto it = channels.cbegin(); it != channels.cend(); ++it) {
		const auto stats = it.value()->stats();
		result.bytesSent += stats.bytesSent;
		result.bytesReceived += stats.bytesReceived;
		result.messagesSent += stats.messagesSent;
		result.messagesReceived += stats.messagesReceived;
		result.messagesDropped += stats.messagesDropped;
	}
	return result;
}

void PeerConnection::onLinkData(const QByteArray& data) {
	if (state == State::Closed) {
		return;
	}

	noteActivity();
	receiveBuffer.append(data);

	while (receiveBuffer.size() >= HandshakeFrameCodec::kHeaderSize) {
		const auto bodyLength = qFromLittleEndian<quint32>(
			receiveBuffer.constData() + 10);

		if (bodyLength > static_cast<quint32>(HandshakeFrameCodec::kMaxBodySize)) {
			failHandshake(QStringLiteral("Слишком большое тело кадра."),
				DisconnectReason::ProtocolError);
			return;
		}

		const int frameLength = HandshakeFrameCodec::kHeaderSize
			+ static_cast<int>(bodyLength);
		if (receiveBuffer.size() < frameLength) {
			return;
		}

		const auto frameData = receiveBuffer.left(frameLength);
		receiveBuffer.remove(0, frameLength);

		QString error;
		const auto frame = HandshakeFrameCodec::decode(frameData, &error);
		if (!frame) {
			failHandshake(error, DisconnectReason::ProtocolError);
			return;
		}

		handleFrame(*frame);
		if (state == State::Closed) {
			return;
		}
	}
}

void PeerConnection::onLinkClosed() {
	if (state == State::Closed) {
		return;
	}

	const auto reason = state == State::Connected
		? DisconnectReason::TransportError
		: DisconnectReason::HandshakeFailed;

	state = State::Closed;
	stopTimers();

	if (!notified) {
		notified = true;
		if (host) {
			host->onPeerDisconnected(*this, reason);
		}
	}
}

void PeerConnection::noteActivity() {
	activityTimer.restart();
}

void PeerConnection::handleFrame(const HandshakeFrame& frame) {
	noteActivity();

	switch (frame.type) {
	case FrameType::Hello:
		handleHello(frame);
		return;
	case FrameType::HelloAck:
		handleHelloAck(frame);
		return;
	case FrameType::Error: {
		QString code;
		QString message;
		const auto document = QJsonDocument::fromJson(frame.body);
		if (document.isObject()) {
			code = document.object().value(QStringLiteral("code")).toString();
			message = document.object().value(QStringLiteral("message")).toString();
		}
		if (host) {
			host->onConnectionError(*this,
				QStringLiteral("Пир отклонил соединение: %1 %2").arg(code, message));
		}
		disconnect(DisconnectReason::HandshakeFailed);
		return;
	}
	case FrameType::Ping:
		sendFrame(FrameType::Pong, {});
		return;
	case FrameType::Pong:
		if (lastPingMs > 0) {
			rttMs = QDateTime::currentMSecsSinceEpoch() - lastPingMs;
		}
		return;
	case FrameType::Bye:
		disconnect(DisconnectReason::RemoteRequest);
		return;
	case FrameType::ChannelData:
		handleChannelData(frame.body);
		return;
	}
}

void PeerConnection::handleHello(const HandshakeFrame& frame) {
	if (state != State::Handshaking || !localHandshake.peerId.isEmpty()) {
		failHandshake(QStringLiteral("Неожиданный Hello."), DisconnectReason::ProtocolError);
		return;
	}

	if (frame.major != HandshakeFrameCodec::kMajor) {
		sendError(QStringLiteral("unsupported-version"),
			QStringLiteral("Версия протокола не поддерживается."));
		failHandshake(QStringLiteral("Несовместимая версия протокола."),
			DisconnectReason::HandshakeFailed);
		return;
	}

	QString error;
	const auto hello = Handshake::parse(frame.body, false, &error);
	if (!hello) {
		failHandshake(error, DisconnectReason::ProtocolError);
		return;
	}

	remotePeerId = hello->peerId;

	if (hello->appId != config.appId) {
		sendError(QStringLiteral("bad-app-id"), QStringLiteral("Другое приложение."));
		failHandshake(QStringLiteral("appId не совпадает."),
			DisconnectReason::HandshakeFailed);
		return;
	}

	QString verifyError;
	if (!Handshake::verify(*hello, Handshake::helloTranscript(*hello),
			config.roomPassword, &verifyError)) {
		sendError(QStringLiteral("auth-failed"), verifyError);
		failHandshake(verifyError, DisconnectReason::HandshakeFailed);
		return;
	}

	const auto channels = Handshake::negotiateChannels(config.channels, hello->channels,
		&error);
	if (channels.isEmpty()) {
		sendError(QStringLiteral("channel-mismatch"), error);
		failHandshake(error, DisconnectReason::HandshakeFailed);
		return;
	}

	const auto negotiatedFeatures = Handshake::negotiateFeatures(config.features,
		hello->features);

	const auto ackNonce = randomNonce();
	const auto ackBytes = Handshake::buildHelloAck(config, *hello, sessionId, ackNonce,
		channels, negotiatedFeatures, &error);
	if (ackBytes.isEmpty()) {
		failHandshake(error, DisconnectReason::ProtocolError);
		return;
	}

	const auto ackFrame = HandshakeFrameCodec::decode(ackBytes, &error);
	if (!ackFrame) {
		failHandshake(error, DisconnectReason::ProtocolError);
		return;
	}

	const auto ack = Handshake::parse(ackFrame->body, true, &error);
	if (!ack) {
		failHandshake(error, DisconnectReason::ProtocolError);
		return;
	}

	localHandshake = *ack;
	remoteMessage = *hello;
	channelSpecs = channels;
	features = negotiatedFeatures;

	peerLink->send(ackBytes);
	markConnected(*hello);
}

void PeerConnection::handleHelloAck(const HandshakeFrame& frame) {
	if (state != State::Handshaking || localHandshake.peerId.isEmpty()) {
		failHandshake(QStringLiteral("Неожиданный HelloAck."),
			DisconnectReason::ProtocolError);
		return;
	}

	if (frame.major != HandshakeFrameCodec::kMajor) {
		failHandshake(QStringLiteral("Несовместимая версия протокола."),
			DisconnectReason::HandshakeFailed);
		return;
	}

	QString error;
	const auto ack = Handshake::parse(frame.body, true, &error);
	if (!ack) {
		failHandshake(error, DisconnectReason::ProtocolError);
		return;
	}

	remotePeerId = ack->peerId;

	if (ack->appId != config.appId) {
		failHandshake(QStringLiteral("appId не совпадает."),
			DisconnectReason::HandshakeFailed);
		return;
	}

	if (ack->acceptedMajor != HandshakeFrameCodec::kMajor) {
		failHandshake(QStringLiteral("Пир не принял версию протокола."),
			DisconnectReason::HandshakeFailed);
		return;
	}

	QString verifyError;
	if (!Handshake::verify(*ack, Handshake::ackTranscript(localHandshake, *ack),
			config.roomPassword, &verifyError)) {
		failHandshake(verifyError, DisconnectReason::HandshakeFailed);
		return;
	}

	const auto channels = Handshake::negotiateChannels(config.channels, ack->channels,
		&error);
	if (channels.isEmpty()) {
		failHandshake(error, DisconnectReason::HandshakeFailed);
		return;
	}

	remoteMessage = *ack;
	channelSpecs = channels;
	features = Handshake::negotiateFeatures(config.features, ack->features);
	markConnected(*ack);
}

void PeerConnection::handleChannelData(const QByteArray& body) {
	if (state != State::Connected) {
		failHandshake(QStringLiteral("Данные до рукопожатия."),
			DisconnectReason::ProtocolError);
		return;
	}

	if (body.size() < 4) {
		failHandshake(QStringLiteral("Короткий кадр данных."),
			DisconnectReason::ProtocolError);
		return;
	}

	const auto channelId = qFromLittleEndian<quint16>(body.constData());
	const auto payload = body.mid(4);

	const auto it = channels.find(channelId);
	if (it == channels.end()) {
		return;
	}

	if (static_cast<quint32>(payload.size()) > it.value()->maxPayloadBytes()) {
		it.value()->noteDropped();
		return;
	}

	it.value()->noteReceived(payload.size());
	if (host) {
		host->onConnectionMessage(*this, channelId, payload);
	}
}

void PeerConnection::markConnected(const HandshakeMessage& remote) {
	state = State::Connected;
	connectedAtMs = QDateTime::currentMSecsSinceEpoch();
	remotePeerId = remote.peerId;
	handshakeTimer.stop();
	stopTimers();

	for (const auto& spec : channelSpecs) {
		channels.insert(spec.id, std::make_shared<PeerChannel>(this, spec));
	}

	if (host) {
		host->onPeerConnected(*this, remote);
	}

	pingTimer.start();
	noteActivity();
}

void PeerConnection::failHandshake(const QString& error, DisconnectReason reason) {
	if (host) {
		host->onConnectionError(*this, error);
	}
	disconnect(reason);
}

SendStatus PeerConnection::sendFrame(FrameType type, const QByteArray& body,
	Reliability reliability) {
	if (!peerLink || !peerLink->isOpen()) {
		return SendStatus::ChannelClosed;
	}

	return peerLink->send(HandshakeFrameCodec::encode(type, body), reliability);
}

void PeerConnection::sendError(const QString& code, const QString& message) {
	const QJsonObject body{
		{ QStringLiteral("code"), code },
		{ QStringLiteral("message"), message },
	};
	sendFrame(FrameType::Error,
		QJsonDocument(body).toJson(QJsonDocument::Compact));
}
