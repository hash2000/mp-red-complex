#include "Libs/Identity/identity.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonValue>

#include <cstring>
#include <stdexcept>

#include <sodium.h>

namespace {

constexpr char kSignContext[8] = { 'i', 'd', 's', 'i', 'g', 'n', 'k', ' ' };
constexpr char kBoxContext[8] = { 'i', 'd', 'b', 'o', 'x', 'k', 'e', 'y' };

constexpr int kSignPublicKeyBytes = crypto_sign_PUBLICKEYBYTES;
constexpr int kSignSecretKeyBytes = crypto_sign_SECRETKEYBYTES;
constexpr int kBoxPublicKeyBytes = crypto_box_PUBLICKEYBYTES;
constexpr int kBoxSecretKeyBytes = crypto_box_SECRETKEYBYTES;
constexpr int kBoxNonceBytes = crypto_box_NONCEBYTES;
constexpr int kBoxMacBytes = crypto_box_MACBYTES;
constexpr int kPeerIdBytes = 16;

void ensureSodium() {
	static const bool initialized = sodium_init() >= 0;
	if (!initialized) {
		throw std::runtime_error("libsodium initialization failed");
	}
}

QString toBase64(const QByteArray& data) {
	const size_t encodedSize = sodium_base64_encoded_len(
		static_cast<size_t>(data.size()), sodium_base64_VARIANT_URLSAFE_NO_PADDING);

	QByteArray encoded(static_cast<int>(encodedSize), '\0');
	sodium_bin2base64(encoded.data(), encoded.size(),
		reinterpret_cast<const unsigned char*>(data.constData()),
		static_cast<size_t>(data.size()), sodium_base64_VARIANT_URLSAFE_NO_PADDING);

	encoded.resize(static_cast<int>(qstrlen(encoded.constData())));
	return QString::fromLatin1(encoded);
}

QByteArray fromBase64(const QString& text) {
	if (text.isEmpty()) {
		return {};
	}

	const auto utf8 = text.toLatin1();
	QByteArray decoded(utf8.size(), '\0');
	size_t decodedSize = 0;

	if (sodium_base642bin(
			reinterpret_cast<unsigned char*>(decoded.data()), decoded.size(),
			utf8.constData(), static_cast<size_t>(utf8.size()), nullptr, &decodedSize,
			nullptr, sodium_base64_VARIANT_URLSAFE_NO_PADDING) != 0) {
		return {};
	}

	decoded.resize(static_cast<int>(decodedSize));
	return decoded;
}

QByteArray jsonBytes(const QJsonObject& object) {
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

} // namespace

bool IdentityKeys::isValid() const {
	return !userHash.isEmpty()
		&& signPublicKey.size() == kSignPublicKeyBytes
		&& signSecretKey.size() == kSignSecretKeyBytes
		&& boxPublicKey.size() == kBoxPublicKeyBytes
		&& boxSecretKey.size() == kBoxSecretKeyBytes;
}

void IdentityKeys::wipe() {
	for (auto* key : { &signSecretKey, &boxSecretKey }) {
		if (!key->isEmpty()) {
			key->detach();
			sodium_memzero(key->data(), static_cast<size_t>(key->size()));
			key->clear();
		}
	}
}

QJsonObject IdentityCard::toJson() const {
	return QJsonObject{
		{ QStringLiteral("version"), 1 },
		{ QStringLiteral("userHash"), userHash },
		{ QStringLiteral("displayName"), displayName },
		{ QStringLiteral("signPublicKey"), toBase64(signPublicKey) },
		{ QStringLiteral("boxPublicKey"), toBase64(boxPublicKey) },
		{ QStringLiteral("issuedAtMs"), issuedAtMs },
		{ QStringLiteral("signature"), toBase64(signature) },
	};
}

std::optional<IdentityCard> IdentityCard::fromJson(const QJsonObject& object,
	QString* error) {
	const auto fail = [error](const QString& message) -> std::optional<IdentityCard> {
		if (error) {
			*error = message;
		}
		return std::nullopt;
	};

	if (object.value(QStringLiteral("version")).toInt() != 1) {
		return fail(QStringLiteral("Неподдерживаемая версия карточки идентичности."));
	}

	IdentityCard card;
	card.userHash = object.value(QStringLiteral("userHash")).toString();
	card.displayName = object.value(QStringLiteral("displayName")).toString();
	card.signPublicKey = fromBase64(object.value(QStringLiteral("signPublicKey")).toString());
	card.boxPublicKey = fromBase64(object.value(QStringLiteral("boxPublicKey")).toString());
	card.issuedAtMs = static_cast<qint64>(object.value(QStringLiteral("issuedAtMs")).toDouble());
	card.signature = fromBase64(object.value(QStringLiteral("signature")).toString());

	if (card.userHash.isEmpty()) {
		return fail(QStringLiteral("В карточке нет идентификатора пользователя."));
	}
	if (card.signPublicKey.size() != kSignPublicKeyBytes) {
		return fail(QStringLiteral("Неверный размер ключа подписи."));
	}
	if (card.boxPublicKey.size() != kBoxPublicKeyBytes) {
		return fail(QStringLiteral("Неверный размер ключа шифрования."));
	}
	if (card.signature.size() != crypto_sign_BYTES) {
		return fail(QStringLiteral("Неверный размер подписи карточки."));
	}

	return card;
}

QByteArray IdentityCard::signedBytes() const {
	// Поля без подписи; QJsonObject сериализует ключи по алфавиту, поэтому
	// подпись не зависит от порядка вставки.
	return jsonBytes(QJsonObject{
		{ QStringLiteral("version"), 1 },
		{ QStringLiteral("userHash"), userHash },
		{ QStringLiteral("displayName"), displayName },
		{ QStringLiteral("signPublicKey"), toBase64(signPublicKey) },
		{ QStringLiteral("boxPublicKey"), toBase64(boxPublicKey) },
		{ QStringLiteral("issuedAtMs"), issuedAtMs },
	});
}

std::optional<IdentityKeys> Identity::fromMasterSeed(const QByteArray& masterSeed,
	QString* error) {
	const auto fail = [error](const QString& message) -> std::optional<IdentityKeys> {
		if (error) {
			*error = message;
		}
		return std::nullopt;
	};

	if (masterSeed.size() < crypto_kdf_KEYBYTES) {
		return fail(QStringLiteral("Мастер-сид короче %1 байт.")
			.arg(crypto_kdf_KEYBYTES));
	}

	try {
		ensureSodium();
	}
	catch (const std::exception& exception) {
		return fail(QString::fromUtf8(exception.what()));
	}

	unsigned char signSeed[crypto_kdf_KEYBYTES] = {};
	unsigned char boxSeed[crypto_kdf_KEYBYTES] = {};

	crypto_kdf_derive_from_key(signSeed, sizeof(signSeed), 1, kSignContext,
		reinterpret_cast<const unsigned char*>(masterSeed.constData()));
	crypto_kdf_derive_from_key(boxSeed, sizeof(boxSeed), 1, kBoxContext,
		reinterpret_cast<const unsigned char*>(masterSeed.constData()));

	IdentityKeys keys;
	keys.signPublicKey.resize(kSignPublicKeyBytes);
	keys.signSecretKey.resize(kSignSecretKeyBytes);
	keys.boxPublicKey.resize(kBoxPublicKeyBytes);
	keys.boxSecretKey.resize(kBoxSecretKeyBytes);

	unsigned char signPublicKey[crypto_sign_PUBLICKEYBYTES] = {};
	unsigned char signSecretKey[crypto_sign_SECRETKEYBYTES] = {};
	unsigned char boxPublicKey[crypto_box_PUBLICKEYBYTES] = {};
	unsigned char boxSecretKey[crypto_box_SECRETKEYBYTES] = {};

	crypto_sign_seed_keypair(signPublicKey, signSecretKey, signSeed);
	crypto_box_seed_keypair(boxPublicKey, boxSecretKey, boxSeed);

	keys.signPublicKey = QByteArray(reinterpret_cast<const char*>(signPublicKey),
		sizeof(signPublicKey));
	keys.signSecretKey = QByteArray(reinterpret_cast<const char*>(signSecretKey),
		sizeof(signSecretKey));
	keys.boxPublicKey = QByteArray(reinterpret_cast<const char*>(boxPublicKey),
		sizeof(boxPublicKey));
	keys.boxSecretKey = QByteArray(reinterpret_cast<const char*>(boxSecretKey),
		sizeof(boxSecretKey));
	keys.userHash = userHash(masterSeed);
	keys.peerId = peerId(keys.signPublicKey);

	sodium_memzero(signSeed, sizeof(signSeed));
	sodium_memzero(boxSeed, sizeof(boxSeed));
	sodium_memzero(signSecretKey, sizeof(signSecretKey));
	sodium_memzero(boxSecretKey, sizeof(boxSecretKey));

	return keys;
}

QString Identity::userHash(const QByteArray& masterSeed) {
	return QString::fromLatin1(QCryptographicHash::hash(masterSeed,
		QCryptographicHash::Sha256).toHex());
}

QString Identity::peerId(const QByteArray& signPublicKey) {
	if (signPublicKey.size() != kSignPublicKeyBytes) {
		return {};
	}

	unsigned char hash[crypto_generichash_BYTES] = {};
	crypto_generichash(hash, sizeof(hash),
		reinterpret_cast<const unsigned char*>(signPublicKey.constData()),
		static_cast<unsigned long long>(signPublicKey.size()), nullptr, 0);

	return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(hash),
		kPeerIdBytes).toHex());
}

IdentityCard Identity::createCard(const IdentityKeys& keys,
	const QString& displayName) {
	IdentityCard card;
	card.userHash = keys.userHash;
	card.displayName = displayName;
	card.signPublicKey = keys.signPublicKey;
	card.boxPublicKey = keys.boxPublicKey;
	card.issuedAtMs = QDateTime::currentMSecsSinceEpoch();
	card.signature = sign(keys, card.signedBytes());
	return card;
}

bool Identity::verifyCard(const IdentityCard& card, QString* error) {
	const auto fail = [error](const QString& message) {
		if (error) {
			*error = message;
		}
		return false;
	};

	if (card.userHash.isEmpty()) {
		return fail(QStringLiteral("В карточке нет идентификатора пользователя."));
	}
	if (card.signPublicKey.size() != kSignPublicKeyBytes) {
		return fail(QStringLiteral("Неверный размер ключа подписи."));
	}
	if (card.boxPublicKey.size() != kBoxPublicKeyBytes) {
		return fail(QStringLiteral("Неверный размер ключа шифрования."));
	}

	if (!verify(card.signPublicKey, card.signedBytes(), card.signature)) {
		return fail(QStringLiteral("Подпись карточки неверна."));
	}

	return true;
}

bool Identity::cardMatchesKeys(const IdentityKeys& keys, const IdentityCard& card) {
	return keys.userHash == card.userHash
		&& keys.signPublicKey == card.signPublicKey
		&& keys.boxPublicKey == card.boxPublicKey;
}

QByteArray Identity::sign(const IdentityKeys& keys, const QByteArray& message) {
	if (keys.signSecretKey.size() != kSignSecretKeyBytes) {
		return {};
	}

	QByteArray signature(crypto_sign_BYTES, '\0');
	unsigned long long signatureSize = 0;

	crypto_sign_detached(
		reinterpret_cast<unsigned char*>(signature.data()), &signatureSize,
		reinterpret_cast<const unsigned char*>(message.constData()),
		static_cast<unsigned long long>(message.size()),
		reinterpret_cast<const unsigned char*>(keys.signSecretKey.constData()));

	signature.resize(static_cast<int>(signatureSize));
	return signature;
}

bool Identity::verify(const QByteArray& signPublicKey, const QByteArray& message,
	const QByteArray& signature) {
	if (signPublicKey.size() != kSignPublicKeyBytes
		|| signature.size() != crypto_sign_BYTES) {
		return false;
	}

	return crypto_sign_verify_detached(
		reinterpret_cast<const unsigned char*>(signature.constData()),
		reinterpret_cast<const unsigned char*>(message.constData()),
		static_cast<unsigned long long>(message.size()),
		reinterpret_cast<const unsigned char*>(signPublicKey.constData())) == 0;
}

QByteArray Identity::seal(const IdentityKeys& sender,
	const QByteArray& recipientBoxPublicKey, const QByteArray& plaintext) {
	if (sender.boxSecretKey.size() != kBoxSecretKeyBytes
		|| recipientBoxPublicKey.size() != kBoxPublicKeyBytes) {
		return {};
	}

	unsigned char nonce[kBoxNonceBytes] = {};
	randombytes_buf(nonce, sizeof(nonce));

	QByteArray sealed(kBoxNonceBytes + plaintext.size() + kBoxMacBytes, '\0');

	crypto_box_easy(
		reinterpret_cast<unsigned char*>(sealed.data()) + kBoxNonceBytes,
		reinterpret_cast<const unsigned char*>(plaintext.constData()),
		static_cast<unsigned long long>(plaintext.size()),
		nonce,
		reinterpret_cast<const unsigned char*>(recipientBoxPublicKey.constData()),
		reinterpret_cast<const unsigned char*>(sender.boxSecretKey.constData()));

	memcpy(sealed.data(), nonce, kBoxNonceBytes);
	return sealed;
}

std::optional<QByteArray> Identity::open(const IdentityKeys& recipient,
	const QByteArray& senderBoxPublicKey, const QByteArray& sealed) {
	if (recipient.boxSecretKey.size() != kBoxSecretKeyBytes
		|| senderBoxPublicKey.size() != kBoxPublicKeyBytes
		|| sealed.size() < kBoxNonceBytes + kBoxMacBytes) {
		return std::nullopt;
	}

	const QByteArray nonce = sealed.left(kBoxNonceBytes);
	const QByteArray ciphertext = sealed.mid(kBoxNonceBytes);

	QByteArray plaintext(ciphertext.size() - kBoxMacBytes, '\0');

	if (crypto_box_open_easy(
			reinterpret_cast<unsigned char*>(plaintext.data()),
			reinterpret_cast<const unsigned char*>(ciphertext.constData()),
			static_cast<unsigned long long>(ciphertext.size()),
			reinterpret_cast<const unsigned char*>(nonce.constData()),
			reinterpret_cast<const unsigned char*>(senderBoxPublicKey.constData()),
			reinterpret_cast<const unsigned char*>(recipient.boxSecretKey.constData())) != 0) {
		return std::nullopt;
	}

	return plaintext;
}
