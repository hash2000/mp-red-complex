#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDebug>

#include "Libs/Net/relay/relay_server.h"

int main(int argc, char* argv[]) {
	QCoreApplication application(argc, argv);
	QCoreApplication::setApplicationName(QStringLiteral("RedComplexRendezvous"));
	QCoreApplication::setApplicationVersion(QStringLiteral("0.1"));

	QCommandLineParser parser;
	parser.setApplicationDescription(
		QStringLiteral("Rendezvous/relay для RedComplex: пересылка без хранения."));
	parser.addHelpOption();
	parser.addVersionOption();

	QCommandLineOption portOption(QStringList{ QStringLiteral("p"), QStringLiteral("port") },
		QStringLiteral("TCP-порт релея."), QStringLiteral("port"), QStringLiteral("48620"));
	parser.addOption(portOption);
	parser.process(application);

	bool portOk = false;
	const auto port = parser.value(portOption).toUShort(&portOk);
	if (!portOk || port == 0) {
		qCritical() << "Некорректный порт релея:" << parser.value(portOption);
		return 1;
	}

	RelayServer server;
	if (!server.start(port)) {
		qCritical() << "Не удалось запустить релей на порту" << port;
		return 1;
	}

	qInfo() << "Rendezvous relay слушает TCP-порт" << server.port();
	return application.exec();
}
