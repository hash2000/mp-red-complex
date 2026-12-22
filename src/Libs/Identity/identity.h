#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

/// Ключи пользователя, детерминированно выведенные из мастер-сида BIP39.
///
/// Из одной seed-фразы всегда получаются одни и те же ключи, поэтому
/// восстановление аккаунта не требует сервера и не хранит секретов вне
/// локального профиля. Публичная часть уходит пирам в рукопожатии, секретная
/// остаётся в памяти процесса.
struct IdentityKeys {
	QString userHash;          ///< SHA-256(masterSeed), hex — имя локального профиля
	QString peerId;            ///< 16 байт BLAKE2b от ключа подписи, hex
	QByteArray signPublicKey;  ///< Ed25519, 32 байта
	QByteArray signSecretKey;  ///< Ed25519, 64 байта
	QByteArray boxPublicKey;   ///< X25519, 32 байта
	QByteArray boxSecretKey;   ///< X25519, 32 байта

	bool isValid() const;

	/// Затирает секретные ключи в памяти.
	void wipe();
};

/// Публичная карточка пользователя: её можно передать пиру или сохранить
/// в контактах. Подписана ключом подписи владельца.
struct IdentityCard {
	QString userHash;
	QString displayName;
	QByteArray signPublicKey;
	QByteArray boxPublicKey;
	qint64 issuedAtMs = 0;
	QByteArray signature;

	QJsonObject toJson() const;
	static std::optional<IdentityCard> fromJson(const QJsonObject& object,
		QString* error = nullptr);

	/// Байты, которые подписываются: JSON без поля signature.
	QByteArray signedBytes() const;
};

/// Детерминированная идентичность пользователя и операции с ней.
class Identity {
public:
	/// Выводит ключи из мастер-сида BIP39. Ошибка — пустой optional.
	static std::optional<IdentityKeys> fromMasterSeed(const QByteArray& masterSeed,
		QString* error = nullptr);

	/// SHA-256(masterSeed) в hex; совпадает с прежним computeUserHash.
	static QString userHash(const QByteArray& masterSeed);

	/// Идентификатор пира: BLAKE2b-256 от публичного ключа подписи, 16 байт hex.
	static QString peerId(const QByteArray& signPublicKey);

	static IdentityCard createCard(const IdentityKeys& keys,
		const QString& displayName);

	/// Проверяет подпись и размеры ключей карточки.
	static bool verifyCard(const IdentityCard& card, QString* error = nullptr);

	static bool cardMatchesKeys(const IdentityKeys& keys, const IdentityCard& card);

	static QByteArray sign(const IdentityKeys& keys, const QByteArray& message);
	static bool verify(const QByteArray& signPublicKey, const QByteArray& message,
		const QByteArray& signature);

	/// Аутентифицированное шифрование сообщения получателю:
	/// X25519 + XSalsa20-Poly1305. Формат: [nonce 24][ciphertext + MAC].
	static QByteArray seal(const IdentityKeys& sender,
		const QByteArray& recipientBoxPublicKey, const QByteArray& plaintext);

	static std::optional<QByteArray> open(const IdentityKeys& recipient,
		const QByteArray& senderBoxPublicKey, const QByteArray& sealed);
};
