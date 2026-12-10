#pragma once
#include "Libs/Net/net_types.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <optional>

/// Разобранное сообщение рукопожатия (Hello или HelloAck).
struct HandshakeMessage {
	quint16 major = 1;
	quint16 minor = 0;
	QByteArray appId;
	QString appVersion;
	QByteArray peerId;      ///< hex-строка отпечатка ключа подписи
	QString sessionId;
	QString displayName;
	PeerRole role = PeerRole::Guest;
	QByteArray nonce;
	IdentityCard card;
	QStringList features;
	QVector<ChannelSpec> channels;
	QVariantMap capabilities;
	QByteArray signature;
	bool hasRoomPassword = false;
	QByteArray roomMac;
	quint16 acceptedMajor = 0;
	quint16 acceptedMinor = 0;
	bool isAck = false;

	QJsonObject toJson() const;
};

/// Сборка, разбор и проверка рукопожатия по ADR.
class Handshake {
public:
	static constexpr int kSignatureBytes = 64;

	static QByteArray buildHello(const TransportConfig& config,
		const QString& sessionId, const QByteArray& nonce, QString* error = nullptr);

	static QByteArray buildHelloAck(const TransportConfig& config,
		const HandshakeMessage& hello, const QString& sessionId,
		const QByteArray& nonce, const QVector<ChannelSpec>& channels,
		const QStringList& features, QString* error = nullptr);

	static std::optional<HandshakeMessage> parse(const QByteArray& body,
		bool isAck, QString* error = nullptr);

	/// Транскрипт, который подписывает инициатор.
	static QByteArray helloTranscript(const HandshakeMessage& hello);

	/// Транскрипт, который подписывает принимающий (включает Hello инициатора).
	static QByteArray ackTranscript(const HandshakeMessage& hello,
		const HandshakeMessage& ack);

	/// Проверяет карточку, peerId, подпись и (если задан) пароль комнаты.
	static bool verify(const HandshakeMessage& message, const QByteArray& transcript,
		const QByteArray& roomPassword, QString* error = nullptr);

	static QVector<ChannelSpec> negotiateChannels(const QVector<ChannelSpec>& local,
		const QVector<ChannelSpec>& remote, QString* error = nullptr);

	static QStringList negotiateFeatures(const QStringList& local,
		const QStringList& remote);
};
