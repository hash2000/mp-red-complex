#include "Libs/DocumentsUI/application.h"
#include "Libs/Diag/crash/crash_reporter.h"
#include "Libs/Diag/crash/crash_uploader.h"
#include "Libs/Diag/log/log_service.h"
#include "Libs/Diag/metrics/metrics_service.h"
#include "Libs/Engine/configuration/configuration_updater.h"
#include "Libs/Engine/launch/launch_options.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/Engine/scripting/bootstrap/bootstrap_manager.h"
#include "Libs/Engine/scripting/bootstrap/bootstrap_context_builder.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/scripting/application/class_manager.h"
#include "Libs/DocumentsUI/themes/palette_parser.h"
#include "Libs/DocumentsUI/themes/theme_manager.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/Resources/resources.h"
#include <QSurfaceFormat>
#include <QApplication>
#include <QCoreApplication>
#include <QMessageBox>
#include <QAbstractNativeEventFilter>
#include <QColor>
#include <QPalette>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QScreen>
#include <QFont>
#include <QIcon>
#include <QSettings>
#include <QTimer>
#include <QWidget>

#include <memory>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

#ifdef Q_OS_WIN
/// Windows до первого кадра Qt очищает клиентскую область окна системной
/// белой кистью. Перехватываем WM_ERASEBKGND и заливаем её цветом темы,
/// поэтому даже самый первый кадр не бывает белым.
class ThemedEraseFilter final : public QAbstractNativeEventFilter {
public:
	ThemedEraseFilter(WId window, const QColor& color)
		: window(window), color(color) {
	}

	bool nativeEventFilter(const QByteArray&, void* message, qintptr*) override {
		auto* msg = static_cast<MSG*>(message);
		if (msg->message != WM_ERASEBKGND
			|| msg->hwnd != reinterpret_cast<HWND>(window)) {
			return false;
		}

		HDC dc = reinterpret_cast<HDC>(msg->wParam);
		RECT rect{};
		if (GetClientRect(msg->hwnd, &rect)) {
			HBRUSH brush = CreateSolidBrush(RGB(color.red(), color.green(), color.blue()));
			FillRect(dc, &rect, brush);
			DeleteObject(brush);
		}
		return true;
	}

private:
	WId window = 0;
	QColor color;
};
#endif

} // namespace

class Application::Private {
public:
	Private(Application* parent) : q(parent) { }
	Application* q;
	std::unique_ptr<MetricsService> metricsService;
	std::unique_ptr<LogService> logService;
	std::unique_ptr<CrashReporter> crashReporter;
	std::unique_ptr<CrashReportUploader> crashUploader;
	std::unique_ptr<Resources> resources;
	std::unique_ptr<BootstrapContextBuilder> contextBuilder;
	BootstrapConfig::Config bootstrapConfig;

public:
	int tryRun(int& argc, char** argv);

private:
	void setupQt();
	void setupAppearance();
	bool setupResources();
	bool setupBootstrap(const LaunchOptions& options);
	bool applyTheme();
	int runConfigurationUpdate(LaunchOptions::SystemAction action);
	void showCliMessage(const QString& title, const QString& text, bool error);
	DocumentsUiController* initializeCommandController();
	std::unique_ptr<QWidget> createViewport(DocumentsUiController* commandController);
	void registerTypes();
	void installMessageHandler();
	void setupMetrics();
	void setupLogging();
	void setupCrashReporting();
};

Application::Application()
	: d(std::make_unique<Private>(this)) {
}

Application::~Application() = default;


int Application::run(int &argc, char **argv) {
	try {
		return d->tryRun(argc, argv);
	}
	catch(std::exception &ex) {
		qFatal() << "Application fatal exception: " << ex.what();
	}

	return 0;
}

int Application::Private::tryRun(int& argc, char** argv) {
	installMessageHandler();

	if (logService) {
		logService->addBreadcrumb(QStringLiteral("app"), QStringLiteral("application started"),
			{
				{ QStringLiteral("application"), q->applicationName() },
				{ QStringLiteral("version"), QCoreApplication::applicationVersion() },
			});
	}

	qDebug() << "Bootstrap" << q->applicationName();
	resources = std::make_unique<Resources>();
	setupQt();

	QApplication app(argc, argv);

	const auto options = LaunchOptions::parse(QCoreApplication::arguments());
	if (!options.isValid()) {
		showCliMessage(QStringLiteral("RedComplex"), options.error(), true);
		return 1;
	}

	if (options.helpRequested()) {
		showCliMessage(QStringLiteral("RedComplex"), options.helpText(), false);
		return 0;
	}

	setupAppearance();

	// Метрики стартуют до журнала и обработчика падений: счётчики записей
	// и отчётов должны видеть весь запуск.
	setupMetrics();

	if (!setupResources()) {
		return 1;
	}

	setupLogging();
	setupCrashReporting();

	if (options.systemAction() != LaunchOptions::SystemAction::None) {
		return runConfigurationUpdate(options.systemAction());
	}

	if (!setupBootstrap(options)) {
		return 1;
	}

	if (!applyTheme()) {
		return 1;
	}

	auto commandController = initializeCommandController();
	if (!commandController) {
		return 1;
	}

	auto viewport = createViewport(commandController);
	if (!viewport) {
		qWarning() << "Declarative viewport is not available.";
		return -1;
	}

	viewport->resize(1400, 900);
	// Тема уже применена к qApp, но нативное окно Windows до первого кадра
	// успевает показать системный белый фон. Перехватываем стирание фона и
	// заливаем его цветом темы — белая вспышка не появляется вообще.
#ifdef Q_OS_WIN
	auto eraseFilter = std::make_unique<ThemedEraseFilter>(
		viewport->winId(), QApplication::palette().color(QPalette::Window));
	qApp->installNativeEventFilter(eraseFilter.get());
	// После первого кадра Qt сам рисует фон; фильтр нужен только на старте.
	QTimer::singleShot(1000, viewport.get(), [filter = eraseFilter.get()] {
		qApp->removeNativeEventFilter(filter);
	});
#endif
	viewport->show();

	if (logService) {
		logService->addBreadcrumb(QStringLiteral("ui"), QStringLiteral("viewport shown"));
	}

	// Команда из командной строки выполняется после построения оболочки:
	// к этому моменту зарегистрированы команды, службы и журнал.
	if (!options.command().isEmpty()) {
		const auto command = options.command();
		qInfo().noquote() << "Startup command:" << command;
		QTimer::singleShot(0, commandController, [commandController, command] {
			commandController->execute(command);
		});
	}

	qDebug() << "Start application";
	const int result = QApplication::exec();

	// Останавливаем метрики первыми: у них последняя выгрузка с таймаутом.
	if (metricsService) {
		metricsService->stop();
		metricsService.reset();
	}

	if (logService) {
		logService->flush();
	}
#ifdef Q_OS_WIN
	qApp->removeNativeEventFilter(eraseFilter.get());
#endif
	return result;
}

void Application::Private::setupQt() {
	QApplication::setApplicationName(q->applicationName());
	QApplication::setOrganizationName(q->organizationName());

	QSurfaceFormat fmt;
	//fmt.setVersion(2, 1);
	fmt.setVersion(3, 3);
	fmt.setRenderableType(QSurfaceFormat::OpenGL);
	fmt.setProfile(QSurfaceFormat::CompatibilityProfile);
	fmt.setDepthBufferSize(24);
	fmt.setAlphaBufferSize(0);
	fmt.setSamples(4);
	fmt.setProfile(QSurfaceFormat::CoreProfile);
	fmt.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
	fmt.setSamples(4);
	fmt.setStencilBufferSize(8);
	//fmt.setStereo(true);

	QSurfaceFormat::setDefaultFormat(fmt);

	QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);

	//QGuiApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
	QGuiApplication::setAttribute(Qt::AA_ShareOpenGLContexts);  // Общий OpenGL контекст для всех виджетов
	QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
	QGuiApplication::setAttribute(Qt::AA_UseStyleSheetPropagationInWidgetStyles);
	QGuiApplication::setAttribute(Qt::AA_DontShowIconsInMenus);
	QSettings::setDefaultFormat(QSettings::IniFormat);

	qDebug() << "Plugin path:" << qgetenv("QT_PLUGIN_PATH");
	qDebug() << "Current platform:" << qgetenv("QT_QPA_PLATFORM");
}

void Application::Private::setupAppearance() {
	// Стиль Fusion выбран намеренно: windows11/windowsvista рисуют кнопки,
	// вкладки и рамки по системной теме Windows (светлая тема, версия ОС,
	// высокий контраст), поэтому на разных машинах одинаковый QSS выглядел
	// по-разному. Fusion использует только палитру и QSS темы.
	if (auto* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
		QApplication::setStyle(fusion);
	}
	else {
		qWarning() << "Qt style Fusion is not available, platform default is used:"
			<< QApplication::style()->objectName();
	}

	// Шрифт задаётся явно: иначе системная настройка «Размер текста» и
	// подстановка другого шрифта меняют метрики текста и размеры кнопок.
	QFont applicationFont(QStringLiteral("Segoe UI"));
	applicationFont.setPointSizeF(9.0);
	QApplication::setFont(applicationFont);

	// Значок задаётся до создания окон: QApplication раздаёт его всем окнам,
	// включая диалоги, панель задач и переключатель окон.
	const auto icon = q->applicationIcon();
	if (icon.isNull()) {
		qWarning() << "Application icon is not available.";
	}
	else {
		QApplication::setWindowIcon(icon);
		qInfo() << "Application icon sizes:" << icon.availableSizes();
	}

	const auto* screen = QGuiApplication::primaryScreen();
	qInfo().nospace()
		<< "Appearance: style=" << QApplication::style()->objectName()
		<< " font=" << QApplication::font().family()
		<< " size=" << QApplication::font().pointSizeF()
		<< " dpr=" << (screen ? screen->devicePixelRatio() : 0.0)
		<< " scaleFactor=" << qgetenv("QT_SCALE_FACTOR");
}

DocumentsUiController* Application::Private::initializeCommandController() {
	auto commandController = q->buildCommandController(resources.get());
	if (!commandController) {
		qWarning() << "Command controller is not available.";
		return nullptr;
	}

	contextBuilder = std::make_unique<BootstrapContextBuilder>(commandController);
	contextBuilder->reload(bootstrapConfig);
	commandController->init();
	return commandController;
}

std::unique_ptr<QWidget> Application::Private::createViewport(DocumentsUiController* commandController) {
	ClassManager classManager(resources.get(), commandController);
	return std::unique_ptr<QWidget>(classManager.createViewport(bootstrapConfig.appearance.application));
}

bool Application::Private::setupResources() {
	if (!resources->load()) {
		return false;
	}

	registerTypes();
	return true;
}

bool Application::Private::setupBootstrap(const LaunchOptions& options) {
	BootstrapManager bootstrap(resources.get());
	// Параметры командной строки применяются после профиля: они перекрывают
	// его настройки, но не записываются в appearance.yaml.
	bootstrap.setThemeOverride(options.theme());
	bootstrap.setApplicationOverride(options.application());

	if (!bootstrap.reload()) {
		return false;
	}

	bootstrapConfig = bootstrap.config();
	return true;
}

bool Application::Private::applyTheme() {
	const auto themeDir = resources->Directories.get(QStringLiteral("path.theme"));
	if (!themeDir) {
		qCritical() << "Theme directory is not set";
		return false;
	}

	ThemeManager themeMgr(themeDir->absolutePath());
	const auto themeName = bootstrapConfig.appearance.themeName;

	const auto cssData = themeMgr.loadStylesheet();
	if (!cssData.isEmpty()) {
		qApp->setStyleSheet(QString::fromUtf8(cssData));
		qDebug() << "Stylesheet applied:" << cssData.size() << "bytes";
	}
	else {
		qWarning() << "Empty stylesheet loaded.";
	}

	const auto paletteFile = themeMgr.getPaletteFilePath();
	qDebug() << "Loading palette from:" << paletteFile;

	const auto palette = PaletteParser::parseFromFile(paletteFile);
	qApp->setPalette(palette);
	qApp->styleHints()->setColorScheme(themeMgr.getColorScheme(themeName));
	qDebug() << "Palette applied: window" << palette.color(QPalette::Window).name()
		<< "base" << palette.color(QPalette::Base).name()
		<< "button" << palette.color(QPalette::Button).name()
		<< "text" << palette.color(QPalette::Text).name();
	return true;
}

int Application::Private::runConfigurationUpdate(LaunchOptions::SystemAction action) {
	const auto reference = resources->Directories.get(QStringLiteral("path.configurations"));
	if (!reference) {
		showCliMessage(QStringLiteral("RedComplex"), QStringLiteral(
			"Каталог эталонной конфигурации Configurations не найден. "
			"Он должен лежать рядом с исполняемым файлом."), true);
		return 1;
	}

	const auto working = resources->Directories.get(QStringLiteral("path.profile"));
	if (!working) {
		showCliMessage(QStringLiteral("RedComplex"), QStringLiteral(
			"Каталог рабочей конфигурации профиля не задан."), true);
		return 1;
	}

	const auto mode = action == LaunchOptions::SystemAction::HardReset
		? ConfigurationUpdater::Mode::HardReset
		: ConfigurationUpdater::Mode::CheckReset;

	ConfigurationUpdater updater(*reference, *working);
	const auto result = updater.apply(mode);
	showCliMessage(QStringLiteral("RedComplex"), result.description(), !result.success);
	return result.success ? 0 : 1;
}

void Application::Private::showCliMessage(const QString& title, const QString& text, bool error) {
	if (error) {
		qCritical().noquote() << text;
	}
	else {
		qInfo().noquote() << text;
	}

	QMessageBox messageBox(error ? QMessageBox::Critical : QMessageBox::Information,
		title, text, QMessageBox::Ok);
	messageBox.exec();
}

void Application::Private::installMessageHandler() {
	if (logService) {
		return;
	}

	logService = std::make_unique<LogService>();

	LogServiceOptions options;
	options.minimumLevel = LogLevel::Info;
	options.ringCapacity = 4096;
	options.redact = true;

	if (!logService->start(options)) {
		qWarning() << "Log service is not available:" << logService->lastError();
	}
}

void Application::Private::setupMetrics() {
	if (metricsService) {
		return;
	}

	// По умолчанию метрики идут в локальный коллектор: он есть на машинах
	// разработчиков и в CI. Пустое значение переменной выключает экспорт.
	QString endpoint;
	if (qEnvironmentVariableIsSet("REDCOMPLEX_OTLP_ENDPOINT")) {
		endpoint = qEnvironmentVariable("REDCOMPLEX_OTLP_ENDPOINT").trimmed();

		// Пустую переменную окружения Windows удаляет, поэтому выключение
		// задаётся явным словом.
		if (endpoint.compare(QLatin1String("off"), Qt::CaseInsensitive) == 0
			|| endpoint.compare(QLatin1String("none"), Qt::CaseInsensitive) == 0
			|| endpoint.compare(QLatin1String("disabled"), Qt::CaseInsensitive) == 0) {
			endpoint.clear();
		}
	}
	else {
		endpoint = QStringLiteral("http://127.0.0.1:4318");
	}

	if (endpoint.isEmpty()) {
		qInfo() << "Metrics: export disabled";
		return;
	}

	MetricsOptions options;
	options.endpoint = endpoint;
	options.serviceName = q->applicationName();
	options.serviceVersion = QCoreApplication::applicationVersion();
	options.token = qEnvironmentVariable("REDCOMPLEX_OTLP_TOKEN");

	bool ok = false;
	const int interval = qEnvironmentVariableIntValue("REDCOMPLEX_OTLP_INTERVAL_SECONDS", &ok);
	if (ok) {
		options.intervalSeconds = qBound(1, interval, 3600);
	}

	metricsService = std::make_unique<MetricsService>();
	if (!metricsService->start(options)) {
		qWarning() << "Metrics service is not available.";
		metricsService.reset();
	}
}

void Application::Private::setupLogging() {
	if (!logService || !logService->isRunning()) {
		return;
	}

	const auto profileDir = resources->Directories.get(QStringLiteral("path.profile"));
	if (!profileDir) {
		qWarning() << "Profile directory is not set: file logging is disabled.";
		return;
	}

	LogFileOptions options;
	options.directory = profileDir->absoluteFilePath(QStringLiteral("logs"));
	options.baseName = q->applicationName().toLower();
	options.maxFileSizeBytes = 8 * 1024 * 1024;
	options.maxFiles = 5;

	if (!logService->enableFileLogging(options)) {
		qWarning() << "File logging is not available:" << logService->lastError();
		return;
	}

	qInfo() << "Log file:" << logService->logFiles().value(0);
}

void Application::Private::setupCrashReporting() {
	if (!resources || crashReporter) {
		return;
	}

	const auto profileDir = resources->Directories.get(QStringLiteral("path.profile"));
	if (!profileDir) {
		qWarning() << "Profile directory is not set: crash reports are disabled.";
		return;
	}

	CrashReporterOptions options;
	options.directory = profileDir->absoluteFilePath(QStringLiteral("crashes"));
	options.applicationName = q->applicationName();
	options.version = QCoreApplication::applicationVersion();
	options.maxReports = 10;
	options.hangTimeoutSeconds = 20;

	crashReporter = std::make_unique<CrashReporter>();

	// Журнал breadcrumbs подключается до установки обработчика: путь к нему
	// передаётся внешнему обработчику в аргументах запуска.
	if (logService) {
		crashReporter->setBreadcrumbsJournal(&logService->breadcrumbs(),
			profileDir->absoluteFilePath(QStringLiteral("crashes/breadcrumbs.jsonl")));
	}

	if (!crashReporter->install(options)) {
		qWarning() << "Crash reporter is not available.";
		crashReporter.reset();
		return;
	}

	qInfo().noquote() << (crashReporter->isOutOfProcess()
		? QStringLiteral("Crash reporter: out-of-process handler %1")
			.arg(crashReporter->handlerPath())
		: QStringLiteral("Crash reporter: in-process SEH filter"));

	for (const auto& imported : crashReporter->importedWerDumps()) {
		qInfo().noquote() << "Crash reporter: imported WER dump" << imported.dumpPath;
	}

	QObject::connect(crashReporter.get(), &CrashReporter::crashDetected,
		crashReporter.get(), [this](const CrashReportInfo& report) {
			qCritical().noquote()
				<< QStringLiteral("Hang detected: %1, dump: %2")
					.arg(report.summary, report.dumpPath);

			if (logService) {
				logService->addBreadcrumb(QStringLiteral("crash"),
					QStringLiteral("hang detected"),
					{ { QStringLiteral("summary"), report.summary } });
			}
		});

	if (logService) {
		if (const auto previous = crashReporter->previousSessionReport()) {
			qCritical().noquote()
				<< QStringLiteral("Previous session ended abnormally: %1 (%2), dump: %3")
					.arg(previous->kind, previous->summary, previous->dumpPath);

			logService->addBreadcrumb(QStringLiteral("crash"),
				QStringLiteral("previous session ended abnormally"),
				{
					{ QStringLiteral("kind"), previous->kind },
					{ QStringLiteral("summary"), previous->summary },
				});
		}
	}

	// Адрес приёмника задаётся окружением: без него отчёты остаются на диске
	// и попадают в диагностический архив.
	const auto endpoint = qEnvironmentVariable("REDCOMPLEX_DIAG_UPLOAD_URL");
	if (endpoint.isEmpty()) {
		return;
	}

	CrashUploaderOptions uploaderOptions;
	uploaderOptions.endpoint = QUrl(endpoint);
	uploaderOptions.directory = options.directory;
	uploaderOptions.token = qEnvironmentVariable("REDCOMPLEX_DIAG_UPLOAD_TOKEN");

	crashUploader = std::make_unique<CrashReportUploader>();
	if (!crashUploader->start(uploaderOptions)) {
		qWarning() << "Crash uploader is not available:" << endpoint;
		crashUploader.reset();
	}
}

void Application::Private::registerTypes() {

}
