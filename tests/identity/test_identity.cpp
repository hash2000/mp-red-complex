#include <QtTest/QtTest>

#include "Libs/Identity/identity.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <sodium.h>

namespace {

QByteArray makeSeed(quint8 start) {
	QByteArray seed(64, '\0');
	for (int index = 0; index < seed.size(); index++) {
		seed[index] = static_cast<char>((start + index) & 0xff);
	}
	return seed;
}

} // namespace

class TestIdentity : public QObject {
	Q_OBJECT

private slots:
	void testIdentity_Deterministic();
	void testIdentity_UserHashCompatibility();
	void testIdentity_SignAndVerify();
	void testIdentity_CardRoundTrip();
	void testIdentity_CardTamperDetected();
	void testIdentity_SealAndOpen();
	void testIdentity_SealWrongRecipient();
	void testIdentity_WipeClearsSecrets();
};

void TestIdentity::testIdentity_Deterministic() {
	const auto seed = makeSeed(1);

	const auto first = Identity::fromMasterSeed(seed);
	QVERIFY(first.has_value());
	QVERIFY(first->isValid());

	const auto second = Identity::fromMasterSeed(seed);
	QVERIFY(second.has_value());

	QCOMPARE(first->userHash, second->userHash);
	QCOMPARE(first->peerId, second->peerId);
	QCOMPARE(first->signPublicKey, second->signPublicKey);
	QCOMPARE(first->boxPublicKey, second->boxPublicKey);
	QCOMPARE(first->signSecretKey, second->signSecretKey);
	QCOMPARE(first->boxSecretKey, second->boxSecretKey);

	const auto other = Identity::fromMasterSeed(makeSeed(2));
	QVERIFY(other.has_value());
	QVERIFY(other->userHash != first->userHash);
	QVERIFY(other->peerId != first->peerId);
	QVERIFY(other->signPublicKey != first->signPublicKey);
	QVERIFY(other->boxPublicKey != first->boxPublicKey);

	QCOMPARE(first->peerId.size(), 32);
	QVERIFY(first->peerId.contains(QRegularExpression(QStringLiteral("^[0-9a-f]+$"))));
}

void TestIdentity::testIdentity_UserHashCompatibility() {
	const auto seed = makeSeed(7);
	const auto expected = QString::fromLatin1(
		QCryptographicHash::hash(seed, QCryptographicHash::Sha256).toHex());
	QCOMPARE(Identity::userHash(seed), expected);
}

void TestIdentity::testIdentity_SignAndVerify() {
	const auto keys = Identity::fromMasterSeed(makeSeed(3));
	QVERIFY(keys.has_value());

	const QByteArray message = QByteArrayLiteral("hello, peer");
	const auto signature = Identity::sign(*keys, message);
	QVERIFY(!signature.isEmpty());
	QCOMPARE(signature.size(), crypto_sign_BYTES);

	QVERIFY(Identity::verify(keys->signPublicKey, message, signature));
	QVERIFY(!Identity::verify(keys->signPublicKey, message + "!", signature));

	auto tampered = signature;
	tampered[0] = static_cast<char>(tampered[0] ^ 0x01);
	QVERIFY(!Identity::verify(keys->signPublicKey, message, tampered));
}

void TestIdentity::testIdentity_CardRoundTrip() {
	const auto keys = Identity::fromMasterSeed(makeSeed(4));
	QVERIFY(keys.has_value());

	const auto card = Identity::createCard(*keys, QStringLiteral("Анна"));
	QVERIFY(Identity::verifyCard(card));
	QVERIFY(Identity::cardMatchesKeys(*keys, card));

	const auto object = card.toJson();
	const auto parsed = IdentityCard::fromJson(object);
	QVERIFY(parsed.has_value());
	QCOMPARE(parsed->userHash, card.userHash);
	QCOMPARE(parsed->displayName, card.displayName);
	QCOMPARE(parsed->signPublicKey, card.signPublicKey);
	QCOMPARE(parsed->boxPublicKey, card.boxPublicKey);
	QCOMPARE(parsed->signature, card.signature);
	QVERIFY(Identity::verifyCard(*parsed));
}

void TestIdentity::testIdentity_CardTamperDetected() {
	const auto keys = Identity::fromMasterSeed(makeSeed(5));
	QVERIFY(keys.has_value());

	auto object = Identity::createCard(*keys, QStringLiteral("Анна")).toJson();
	object.insert(QStringLiteral("displayName"), QStringLiteral("Борис"));

	const auto parsed = IdentityCard::fromJson(object);
	QVERIFY(parsed.has_value());
	QVERIFY(!Identity::verifyCard(*parsed));

	object.insert(QStringLiteral("displayName"), QStringLiteral("Анна"));
	object.insert(QStringLiteral("boxPublicKey"),
		QString::fromLatin1(Identity::fromMasterSeed(makeSeed(6))->boxPublicKey.toBase64()));
	const auto broken = IdentityCard::fromJson(object);
	QVERIFY(!broken.has_value() || !Identity::verifyCard(*broken));
}

void TestIdentity::testIdentity_SealAndOpen() {
	const auto alice = Identity::fromMasterSeed(makeSeed(10));
	const auto bob = Identity::fromMasterSeed(makeSeed(11));
	QVERIFY(alice.has_value());
	QVERIFY(bob.has_value());

	const QByteArray message = QByteArrayLiteral("секретное сообщение");
	const auto sealed = Identity::seal(*alice, bob->boxPublicKey, message);
	QVERIFY(!sealed.isEmpty());

	const auto opened = Identity::open(*bob, alice->boxPublicKey, sealed);
	QVERIFY(opened.has_value());
	QCOMPARE(*opened, message);

	const auto emptySealed = Identity::seal(*alice, bob->boxPublicKey, {});
	QVERIFY(!emptySealed.isEmpty());
	const auto emptyOpened = Identity::open(*bob, alice->boxPublicKey, emptySealed);
	QVERIFY(emptyOpened.has_value());
	QVERIFY(emptyOpened->isEmpty());

	auto tampered = sealed;
	tampered[tampered.size() - 1] = static_cast<char>(tampered[tampered.size() - 1] ^ 0x01);
	QVERIFY(!Identity::open(*bob, alice->boxPublicKey, tampered).has_value());
}

void TestIdentity::testIdentity_SealWrongRecipient() {
	const auto alice = Identity::fromMasterSeed(makeSeed(12));
	const auto bob = Identity::fromMasterSeed(makeSeed(13));
	const auto eve = Identity::fromMasterSeed(makeSeed(14));
	QVERIFY(alice.has_value());
	QVERIFY(bob.has_value());
	QVERIFY(eve.has_value());

	const auto sealed = Identity::seal(*alice, bob->boxPublicKey, QByteArrayLiteral("data"));
	QVERIFY(!Identity::open(*eve, alice->boxPublicKey, sealed).has_value());
	QVERIFY(!Identity::open(*bob, eve->boxPublicKey, sealed).has_value());
}

void TestIdentity::testIdentity_WipeClearsSecrets() {
	auto keys = Identity::fromMasterSeed(makeSeed(15));
	QVERIFY(keys.has_value());

	keys->wipe();
	QVERIFY(keys->signSecretKey.isEmpty());
	QVERIFY(keys->boxSecretKey.isEmpty());
	QVERIFY(!keys->isValid());
}

QTEST_MAIN(TestIdentity)

#include "test_identity.moc"
