#include "Libs/Net/nat/p2p_signal_codec.h"

#include <QtEndian>

namespace P2pSignalCodec {

QByteArray encodeList(const QVector<QByteArray>& packets) {
	QByteArray raw = QByteArrayLiteral("RCSI1");
	const quint16 count = static_cast<quint16>(qMin<int>(packets.size(), 64));
	char header[2];
	qToBigEndian<quint16>(count, reinterpret_cast<uchar*>(header));
	raw.append(header, 2);
	for (int i = 0; i < count; ++i) {
		const QByteArray& packet = packets.at(i);
		char lengthBytes[4];
		qToBigEndian<quint32>(static_cast<quint32>(packet.size()),
			reinterpret_cast<uchar*>(lengthBytes));
		raw.append(lengthBytes, 4);
		raw.append(packet);
	}
	return raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

bool decodeList(const QString& code, QVector<QByteArray>* packets, QString* error) {
	if (error) {
		error->clear();
	}
	if (!packets) {
		if (error) {
			*error = QStringLiteral("Не задан приёмник кодов сигналинга.");
		}
		return false;
	}
	packets->clear();
	QString compact = code.trimmed();
	compact.remove(QLatin1Char('\n'));
	compact.remove(QLatin1Char('\r'));
	compact.remove(QLatin1Char(' '));
	if (compact.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Код сигналинга пуст.");
		}
		return false;
	}
	const QByteArray raw = QByteArray::fromBase64(compact.toLatin1(),
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
	if (raw.size() < 7 || !raw.startsWith(QByteArrayLiteral("RCSI1"))) {
		if (error) {
			*error = QStringLiteral("Код не является RCSI1.");
		}
		return false;
	}
	const uchar* ptr = reinterpret_cast<const uchar*>(raw.constData()) + 5;
	const qint64 total = raw.size() - 5;
	const quint16 count = qFromBigEndian<quint16>(ptr);
	if (count == 0 || count > 64) {
		if (error) {
			*error = QStringLiteral("Некорректное число пакетов в коде RCSI1.");
		}
		return false;
	}
	qint64 offset = 2;
	for (int i = 0; i < count; ++i) {
		if (total - offset < 4) {
			if (error) {
				*error = QStringLiteral("Повреждён пакет в коде RCSI1.");
			}
			return false;
		}
		const quint32 length = qFromBigEndian<quint32>(ptr + offset);
		offset += 4;
		if (length == 0 || length > 65536 || total - offset < length) {
			if (error) {
				*error = QStringLiteral("Повреждён пакет в коде RCSI1.");
			}
			return false;
		}
		packets->append(QByteArray(raw.constData() + 5 + offset, int(length)));
		offset += length;
	}
	return true;
}

} // namespace P2pSignalCodec
