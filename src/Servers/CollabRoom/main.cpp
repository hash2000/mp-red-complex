#include "collab_room_server.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QPointer>

#include <cstdio>
#include <iostream>
#include <thread>

int main(int argc, char* argv[]) {
	QCoreApplication app(argc, argv);
	QCoreApplication::setApplicationName(QStringLiteral("CollabRoom"));
	QCoreApplication::setApplicationVersion(QStringLiteral("1.0"));

	QCommandLineParser parser;
	parser.setApplicationDescription(QStringLiteral(
		"CollabRoom — headless-сервер комнат Collab (сервер-ведущий, QCoreApplication, SQLCipher).\n"
		"Клиенты подключаются по host:port (обязательное E2E collab.e2e.v1), находят комнаты в «Лобби»\n"
		"узла сервера или через collab-service action=join, peer=<peerId>, service=<id>.\n"
		"Ключи шифрования БД передаются ТОЛЬКО файлом --db-key-file или переменной окружения\n"
		"COLLAB_ROOM_DB_KEY (hex), не параметром пароля в командной строке. Ключевая пара сервера —\n"
		"--key-file (32 байта seed или 64 hex), при отсутствии генерируются с правами только владельца.\n"
		"MVP хранит комнаты через --config/--import-room JSON и принимает участников по ролям roles\n"
		"и правилам policy (trustMode open — по board.view); приглашения GUI по токенам на сервере\n"
		"не проверяются в MVP. Выше ~50–64 активных источников курсоров канал звезды упирается в отдачу —\n"
		"нужны AOI/подписки и канал достаточной ширины."));
	parser.addHelpOption();

	QCommandLineOption portOpt(QStringLiteral("port"),
		QStringLiteral("Порт прослушивания 0..65535 (0 — эфемерный; фактический пишется в stdout и файл port в data-dir)."),
		QStringLiteral("port"), QStringLiteral("0"));
	QCommandLineOption nameOpt(QStringLiteral("name"),
		QStringLiteral("Имя сервера для каталога и handshake."), QStringLiteral("name"), QStringLiteral("CollabRoom"));
	QCommandLineOption bindOpt(QStringLiteral("bind"),
		QStringLiteral("Адрес привязки (по умолчанию все IPv4 — GNS CreateListenSocketIP)."),
		QStringLiteral("bind"), QStringLiteral("0.0.0.0"));
	QCommandLineOption dataDirOpt(QStringLiteral("data-dir"),
		QStringLiteral("Каталог данных: room.db (SQLCipher), ключи, status.json."), QStringLiteral("dir"),
		QStringLiteral("./data/collab-room"));
	QCommandLineOption keyFileOpt(QStringLiteral("key-file"),
		QStringLiteral("Файл IdentityKeys сервера (seed)."), QStringLiteral("path"));
	QCommandLineOption dbKeyFileOpt(QStringLiteral("db-key-file"),
		QStringLiteral("Файл hex-ключа SQLCipher."), QStringLiteral("path"));
	QCommandLineOption configOpt(QStringLiteral("config"),
		QStringLiteral("JSON файл комнат: { rooms: [...] } или массив комнат."), QStringLiteral("path"));
	QCommandLineOption importOpt(QStringLiteral("import-room"),
		QStringLiteral("Одноразовый JSON импорта комнаты с boardState/политиками/ролями (применяется после --config)."),
		QStringLiteral("path"));
	QCommandLineOption discoveryOpt(QStringLiteral("discovery"),
		QStringLiteral("LAN-обнаружение true|false (по умолчанию false)."), QStringLiteral("bool"), QStringLiteral("false"));
	QCommandLineOption upnpOpt(QStringLiteral("upnp"),
		QStringLiteral("Маппинг порта через UPnP/NAT-PMP (NatPortMapper) для размещения за домашним роутером."));
	QCommandLineOption maxPartOpt(QStringLiteral("max-participants"),
		QStringLiteral("Общий потолок участников комнаты."), QStringLiteral("n"), QStringLiteral("128"));
	QCommandLineOption maxPeersOpt(QStringLiteral("max-peers"),
		QStringLiteral("Лимит транспортных сессий узла (2–256; без лимита 64 профиля, но учитывайте модель отдачи)."),
		QStringLiteral("n"), QStringLiteral("64"));
	QCommandLineOption roomPasswordFileOpt(QStringLiteral("room-password-file"),
		QStringLiteral("Файл с паролем комнаты транспорта (не через argv)."), QStringLiteral("path"));

	parser.addOption(portOpt);
	parser.addOption(nameOpt);
	parser.addOption(bindOpt);
	parser.addOption(dataDirOpt);
	parser.addOption(keyFileOpt);
	parser.addOption(dbKeyFileOpt);
	parser.addOption(configOpt);
	parser.addOption(importOpt);
	parser.addOption(discoveryOpt);
	parser.addOption(upnpOpt);
	parser.addOption(maxPartOpt);
	parser.addOption(maxPeersOpt);
	parser.addOption(roomPasswordFileOpt);
	parser.process(app);

	bool portOk = false, maxPOk = false, maxPeersOk = false;
	const int portInt = parser.value(portOpt).toInt(&portOk);
	const int maxPartInt = parser.value(maxPartOpt).toInt(&maxPOk);
	const int maxPeersInt = parser.value(maxPeersOpt).toInt(&maxPeersOk);
	const QString discoveryText = parser.value(discoveryOpt).trimmed().toLower();
	const bool discoveryOk = discoveryText == QLatin1String("true") || discoveryText == QLatin1String("false")
		|| discoveryText == QLatin1String("1") || discoveryText == QLatin1String("0");
	if (!portOk || portInt < 0 || portInt > 65535 || !maxPOk || maxPartInt < 1
		|| !maxPeersOk || maxPeersInt < 2 || maxPeersInt > 256 || !discoveryOk) {
		std::fprintf(stderr, "Invalid CLI option values (see --help).\n");
		return 2;
	}

	CollabRoomServer::Options options;
	options.name = parser.value(nameOpt);
	options.port = static_cast<quint16>(portInt);
	options.discovery = discoveryText == QLatin1String("true") || discoveryText == QLatin1String("1");
	options.upnp = parser.isSet(upnpOpt);
	options.maxPeers = maxPeersInt;
	options.maxParticipants = maxPartInt;
	options.dataDir = parser.value(dataDirOpt);
	options.keyFile = parser.value(keyFileOpt);
	options.dbKeyFile = parser.value(dbKeyFileOpt);
	options.dbKeyHex = qEnvironmentVariable("COLLAB_ROOM_DB_KEY");
	options.configFile = parser.value(configOpt);
	options.importFile = parser.value(importOpt);
	options.roomPasswordFile = parser.value(roomPasswordFileOpt);

	CollabRoomServer server(options);
	QObject::connect(&server, &CollabRoomServer::quitRequested, &app, &QCoreApplication::quit);
	QObject::connect(&app, &QCoreApplication::aboutToQuit, &server, [&server]() {
		server.stop();
	});

	QString error;
	if (!server.start(&error)) {
		std::fprintf(stderr, "CollabRoom start failed: %s\n", error.toUtf8().constData());
		return 1;
	}

	const QPointer<CollabRoomServer> guard = &server;
	std::thread inputThread([guard]() {
		std::string line;
		while (std::getline(std::cin, line)) {
			const QString command = QString::fromUtf8(line.data(), static_cast<qsizetype>(line.size())).trimmed();
			if (command.isEmpty()) {
				continue;
			}
			if (!guard) {
				break;
			}
			QCoreApplication* app = QCoreApplication::instance();
			if (!app) {
				break;
			}
			QMetaObject::invokeMethod(app, [guard, command]() {
				if (guard) {
					guard->execCommand(command);
				}
			}, Qt::QueuedConnection);
		}
	});
	inputThread.detach();

	return app.exec();
}
