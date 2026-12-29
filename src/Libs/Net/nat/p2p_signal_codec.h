#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

namespace P2pSignalCodec {

QByteArray encodeList(const QVector<QByteArray>& packets);
bool decodeList(const QString& code, QVector<QByteArray>* packets,
	QString* error = nullptr);

} // namespace P2pSignalCodec
