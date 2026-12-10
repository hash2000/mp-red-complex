#include "Libs/Net/protocol/handshake.h"
#include "Libs/Net/protocol/handshake_frame.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QMessageAuthenticationCode>
#include <QHash>
#include <QSet>

#include <algorithm>

namespace {

QString encodeBase64(const QByteArray& data) {
	return QString::fromLatin1(data.toBase64(
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QByteArray decodeBase64(const QString& text) {
	return QByteArray::fromBase64(text.toLatin1(),
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QString reliabilityName(Reliability reliability) {
	switch (reliability) {
	case Reliability::Unreliable:
		return QStringLiteral("unreliable");
	case Reliability::UnreliableOrdered:
		return QStringLiteral("unreliable-ordered");
	case Reliability::Reliable:
		return QStringLiteral("reliable");
	case Reliability::ReliableOrdered:
		return QStringLiteral("reliable-ordered");
	}
	return QStringLiteral("reliable-ordered");
}

std::optional<Reliability> reliabilityFromName(const QString& name) {
	if (name == QLatin1String("unreliable")) {
		return Reliability::Unreliable;
	}
	if (name == QLatin1String("unreliable-ordered")) {
		return Reliability::UnreliableOrdered;
	}
	if (name == QLatin1String("reliable")) {
		return Reliability::Reliable;
	}
	if (name == QLatin1String("reliable-ordered")) {
		return Reliability::ReliableOrdered;
	}
	return std::nullopt;
}

QString roleName(PeerRole role) {
	return role == PeerRole::Host ? QStringLiteral("host") : QStringLiteral("guest");
}

PeerRole roleFromName(const QString& name) {
	return name == QLatin1String("host") ? PeerRole::Host : PeerRole::Guest;
}

QJsonObject channelToJson(const ChannelSpec& channel) {
	return QJsonObject{
		{ QStringLiteral("id"), channel.id },
		{ QStringLiteral("name"), channel.name },
		{ QStringLiteral("reliability"), reliabilityName(channel.defaultReliability) },
		{ QStringLiteral("maxPayload"), static_cast<qint64>(channel.maxPayloadBytes) },
	};
}

std::optional<ChannelSpec> channelFromJson(const QJsonValue& value, QString* error) {
	const auto object = value.toObject();
	ChannelSpec channel;
	channel.id = static_cast<ChannelId>(object.value(QStringLiteral("id")).toInt());
	channel.name = object.value(QStringLiteral("name")).toString();

	const auto reliability = reliabilityFromName(
		object.value(QStringLiteral("reliability")).toString());
	if (!reliability) {
		if (error) {
			*error = QStringLiteral("Неизвестная надёжность канала.");
		}
		return std::nullopt;
	}
	channel.defaultReliability = *reliability;

	const auto maxPayload = object.value(QStringLiteral("maxPayload")).toInt();
	if (channel.name.isEmpty() || maxPayload <= 0) {
		if (error) {
			*error = QStringLiteral("Некорректное описание канала.");
		}
		return std::nullopt;
	}
	channel.maxPayloadBytes = static_cast<quint32>(maxPayload);
	return channel;
}

QByteArray roomMac(const QByteArray& password, const QByteArray& transcript) {
	return QMessageAuthenticationCode::hash(transcript, password,
		QCryptographicHash::Sha256);
}

bool constantTimeEquals(const QByteArray& left, const QByteArray& right) {
	if (left.size() != right.size()) {
		return false;
	}

	unsigned char difference = 0;
	for (int index = 0; index < left.size(); index++) {
		difference |= static_cast<unsigned char>(left.at(index) ^ right.at(index));
	}
	return difference == 0;
}

QStringList sortedFeatures(QStringList features) {
	features.sort(Qt::CaseSensitive);
	return features;
}

} // namespace

QJsonObject HandshakeMessage::toJson() const {
	QJsonArray featureArray;
	for (const auto& feature : sortedFeatures(features)) {
		featureArray.append(feature);
	}

	QJsonArray channelArray;
	for (const auto& channel : channels) {
		channelArray.append(channelToJson(channel));
	}

	QJsonObject auth{
		{ QStringLiteral("type"),
			hasRoomPassword ? QStringLiteral("room-password") : QStringLiteral("none") },
	};
	if (hasRoomPassword) {
		auth.insert(QStringLiteral("mac"), encodeBase64(roomMac));
	}

	QJsonObject result{
		{ QStringLiteral("protocol"),
			QJsonObject{ { QStringLiteral("major"), major }, { QStringLiteral("minor"), minor } } },
		{ QStringLiteral("appId"), QString::fromUtf8(appId) },
		{ QStringLiteral("appVersion"), appVersion },
		{ QStringLiteral("peerId"), QString::fromLatin1(peerId) },
		{ QStringLiteral("sessionId"), sessionId },
		{ QStringLiteral("displayName"), displayName },
		{ QStringLiteral("role"), roleName(role) },
		{ QStringLiteral("nonce"), encodeBase64(nonce) },
		{ QStringLiteral("identity"), card.toJson() },
		{ QStringLiteral("features"), featureArray },
		{ QStringLiteral("channels"), channelArray },
		{ QStringLiteral("capabilities"), QJsonObject::fromVariantMap(capabilities) },
		{ QStringLiteral("signature"), encodeBase64(signature) },
		{ QStringLiteral("auth"), auth },
	};

	if (isAck) {
		result.insert(QStringLiteral("accepted"), QJsonObject{
			{ QStringLiteral("major"), acceptedMajor },
			{ QStringLiteral("minor"), acceptedMinor },
		});
	}

	return result;
}

QByteArray Handshake::helloTranscript(const HandshakeMessage& hello) {
	QByteArray transcript = "RCN1\n";
	transcript += hello.appId;
	transcript += '\n';
	transcript += hello.peerId;
	transcript += '\n';
	transcript += encodeBase64(hello.nonce).toLatin1();
	transcript += '\n';
	transcript += sortedFeatures(hello.features).join(QLatin1Char(',')).toUtf8();
	return transcript;
}

QByteArray Handshake::ackTranscript(const HandshakeMessage& hello,
	const HandshakeMessage& ack) {
	QByteArray transcript = helloTranscript(hello);
	transcript += '\n';
	transcript += ack.peerId;
	transcript += '\n';
	transcript += encodeBase64(ack.nonce).toLatin1();
	return transcript;
}

QByteArray Handshake::buildHello(const TransportConfig& config,
	const QString& sessionId, const QByteArray& nonce, QString* error) {
	const auto fail = [error](const QString& message) -> QByteArray {
		if (error) {
			*error = message;
		}
		return {};
	};

	if (config.appId.trimmed().isEmpty()) {
		return fail(QStringLiteral("Не задан appId."));
	}
	if (!config.identity.signPublicKey.size()) {
		return fail(QStringLiteral("Нет карточки идентичности."));
	}
	if (!config.signTranscript) {
		return fail(QStringLiteral("Не задана функция подписи транскрипта."));
	}

	HandshakeMessage message;
	message.major = HandshakeFrameCodec::kMajor;
	message.minor = HandshakeFrameCodec::kMinor;
	message.appId = config.appId;
	message.appVersion = config.appVersion;
	message.peerId = Identity::peerId(config.identity.signPublicKey).toLatin1();
	message.sessionId = sessionId;
	message.displayName = config.displayName;
	message.role = config.role;
	message.nonce = nonce;
	message.card = config.identity;
	message.features = sortedFeatures(config.features);
	message.channels = config.channels;
	message.capabilities = config.capabilities;

	message.signature = config.signTranscript(helloTranscript(message));
	if (message.signature.isEmpty()) {
		return fail(QStringLiteral("Пустая подпись транскрипта."));
	}

	if (!config.roomPassword.isEmpty()) {
		message.hasRoomPassword = true;
		message.roomMac = roomMac(config.roomPassword, helloTranscript(message));
	}

	return HandshakeFrameCodec::encode(FrameType::Hello,
		QJsonDocument(message.toJson()).toJson(QJsonDocument::Compact));
}

QByteArray Handshake::buildHelloAck(const TransportConfig& config,
	const HandshakeMessage& hello, const QString& sessionId,
	const QByteArray& nonce, const QVector<ChannelSpec>& channels,
	const QStringList& features, QString* error) {
	const auto fail = [error](const QString& message) -> QByteArray {
		if (error) {
			*error = message;
		}
		return {};
	};

	if (!config.signTranscript) {
		return fail(QStringLiteral("Не задана функция подписи транскрипта."));
	}

	HandshakeMessage message;
	message.isAck = true;
	message.major = HandshakeFrameCodec::kMajor;
	message.minor = HandshakeFrameCodec::kMinor;
	message.acceptedMajor = HandshakeFrameCodec::kMajor;
	message.acceptedMinor = std::min<quint16>(HandshakeFrameCodec::kMinor, hello.minor);
	message.appId = config.appId;
	message.appVersion = config.appVersion;
	message.peerId = Identity::peerId(config.identity.signPublicKey).toLatin1();
	message.sessionId = sessionId;
	message.displayName = config.displayName;
	message.role = config.role;
	message.nonce = nonce;
	message.card = config.identity;
	message.features = sortedFeatures(features);
	message.channels = channels;
	message.capabilities = config.capabilities;

	message.signature = config.signTranscript(ackTranscript(hello, message));
	if (message.signature.isEmpty()) {
		return fail(QStringLiteral("Пустая подпись транскрипта."));
	}

	if (!config.roomPassword.isEmpty()) {
		message.hasRoomPassword = true;
		message.roomMac = roomMac(config.roomPassword, ackTranscript(hello, message));
	}

	return HandshakeFrameCodec::encode(FrameType::HelloAck,
		QJsonDocument(message.toJson()).toJson(QJsonDocument::Compact));
}

std::optional<HandshakeMessage> Handshake::parse(const QByteArray& body, bool isAck,
	QString* error) {
	const auto fail = [error](const QString& message) -> std::optional<HandshakeMessage> {
		if (error) {
			*error = message;
		}
		return std::nullopt;
	};

	QJsonParseError parseError{};
	const auto document = QJsonDocument::fromJson(body, &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
		return fail(QStringLiteral("Тело рукопожатия — не JSON-объект."));
	}

	const auto object = document.object();
	const auto protocol = object.value(QStringLiteral("protocol")).toObject();

	HandshakeMessage message;
	message.isAck = isAck;
	message.major = static_cast<quint16>(protocol.value(QStringLiteral("major")).toInt());
	message.minor = static_cast<quint16>(protocol.value(QStringLiteral("minor")).toInt());
	message.appId = object.value(QStringLiteral("appId")).toString().toUtf8();
	message.appVersion = object.value(QStringLiteral("appVersion")).toString();
	message.peerId = object.value(QStringLiteral("peerId")).toString().toLatin1();
	message.sessionId = object.value(QStringLiteral("sessionId")).toString();
	message.displayName = object.value(QStringLiteral("displayName")).toString();
	message.role = roleFromName(object.value(QStringLiteral("role")).toString());
	message.nonce = decodeBase64(object.value(QStringLiteral("nonce")).toString());
	message.capabilities = object.value(QStringLiteral("capabilities")).toObject().toVariantMap();
	message.signature = decodeBase64(object.value(QStringLiteral("signature")).toString());

	const auto card = IdentityCard::fromJson(
		object.value(QStringLiteral("identity")).toObject(), error);
	if (!card) {
		return std::nullopt;
	}
	message.card = *card;

	for (const auto& feature : object.value(QStringLiteral("features")).toArray()) {
		message.features.append(feature.toString());
	}
	message.features = sortedFeatures(message.features);

	for (const auto& channelValue : object.value(QStringLiteral("channels")).toArray()) {
		const auto channel = channelFromJson(channelValue, error);
		if (!channel) {
			return std::nullopt;
		}
		message.channels.append(*channel);
	}

	const auto auth = object.value(QStringLiteral("auth")).toObject();
	message.hasRoomPassword = auth.value(QStringLiteral("type")).toString()
		== QLatin1String("room-password");
	if (message.hasRoomPassword) {
		message.roomMac = decodeBase64(auth.value(QStringLiteral("mac")).toString());
	}

	if (isAck) {
		const auto accepted = object.value(QStringLiteral("accepted")).toObject();
		message.acceptedMajor = static_cast<quint16>(
			accepted.value(QStringLiteral("major")).toInt());
		message.acceptedMinor = static_cast<quint16>(
			accepted.value(QStringLiteral("minor")).toInt());
	}

	if (message.appId.isEmpty()) {
		return fail(QStringLiteral("В рукопожатии нет appId."));
	}
	if (message.peerId.size() != 32) {
		return fail(QStringLiteral("Неверный размер peerId."));
	}
	if (message.nonce.size() != 16) {
		return fail(QStringLiteral("Неверный размер nonce."));
	}
	if (message.signature.size() != Handshake::kSignatureBytes) {
		return fail(QStringLiteral("Неверный размер подписи."));
	}

	return message;
}

bool Handshake::verify(const HandshakeMessage& message, const QByteArray& transcript,
	const QByteArray& roomPassword, QString* error) {
	const auto fail = [error](const QString& text) {
		if (error) {
			*error = text;
		}
		return false;
	};

	if (message.major != HandshakeFrameCodec::kMajor) {
		return fail(QStringLiteral("Несовместимая версия протокола."));
	}

	if (!Identity::verifyCard(message.card, error)) {
		return false;
	}

	if (message.peerId != Identity::peerId(message.card.signPublicKey).toLatin1()) {
		return fail(QStringLiteral("peerId не совпадает с отпечатком ключа подписи."));
	}

	if (!Identity::verify(message.card.signPublicKey, transcript, message.signature)) {
		return fail(QStringLiteral("Подпись транскрипта неверна."));
	}

	if (!roomPassword.isEmpty()) {
		if (!message.hasRoomPassword) {
			return fail(QStringLiteral("Пир не подтвердил пароль комнаты."));
		}
		if (!constantTimeEquals(message.roomMac, roomMac(roomPassword, transcript))) {
			return fail(QStringLiteral("Неверный пароль комнаты."));
		}
	}

	return true;
}

QVector<ChannelSpec> Handshake::negotiateChannels(const QVector<ChannelSpec>& local,
	const QVector<ChannelSpec>& remote, QString* error) {
	const auto fail = [error](const QString& text) -> QVector<ChannelSpec> {
		if (error) {
			*error = text;
		}
		return {};
	};

	QHash<ChannelId, ChannelSpec> remoteById;
	for (const auto& channel : remote) {
		remoteById.insert(channel.id, channel);
	}

	const auto control = remoteById.value(0);
	if (control.name != QLatin1String("control")) {
		return fail(QStringLiteral("Пир не поддерживает канал control."));
	}

	QVector<ChannelSpec> result;
	for (const auto& channel : local) {
		if (!remoteById.contains(channel.id)) {
			continue;
		}

		auto negotiated = channel;
		const auto remoteChannel = remoteById.value(channel.id);
		if (remoteChannel.name != channel.name
			|| remoteChannel.defaultReliability != channel.defaultReliability) {
			return fail(QStringLiteral("Канал %1 не совпадает по имени или надёжности.")
				.arg(channel.id));
		}

		negotiated.maxPayloadBytes = std::min(channel.maxPayloadBytes,
			remoteChannel.maxPayloadBytes);
		result.append(negotiated);
	}

	if (result.isEmpty()) {
		return fail(QStringLiteral("Не согласован ни один канал."));
	}

	return result;
}

QStringList Handshake::negotiateFeatures(const QStringList& local,
	const QStringList& remote) {
	const QSet<QString> remoteSet(remote.begin(), remote.end());
	QStringList result;
	for (const auto& feature : local) {
		if (remoteSet.contains(feature)) {
			result.append(feature);
		}
	}
	result.sort(Qt::CaseSensitive);
	return result;
}
