#include "Content/DiagnosticsModule/widgets/diagnostics_info_dialog.h"
#include "Content/DiagnosticsModule/services/diagnostics_service.h"

#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QShowEvent>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace {

/// Кнопка-глиф без подписи: смысл несёт подсказка.
QToolButton* createGlyphButton(QWidget* parent, const QString& glyph,
	const QString& tooltip, const char* objectName) {
	auto* button = new QToolButton(parent);
	button->setObjectName(QString::fromLatin1(objectName));
	button->setText(glyph);
	button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	button->setToolTip(tooltip);
	return button;
}

void openDirectory(const QString& path) {
	if (path.isEmpty()) {
		return;
	}

	const QFileInfo info(path);
	const auto directory = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
	if (!QDir(directory).exists()) {
		return;
	}

	QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
}

} // namespace

class DiagnosticsInfoDialog::Private {
public:
	DiagnosticsService* service = nullptr;

	QLineEdit* application = nullptr;
	QLineEdit* version = nullptr;
	QLineEdit* profile = nullptr;
	QLineEdit* logDirectory = nullptr;
	QLineEdit* logState = nullptr;
	QLineEdit* crashDirectory = nullptr;
	QLineEdit* crashHandler = nullptr;
	QLineEdit* wer = nullptr;
	QLineEdit* metrics = nullptr;
	QLineEdit* crashState = nullptr;
	QLineEdit* crashDump = nullptr;
	QLineEdit* uploader = nullptr;

	QToolButton* openLog = nullptr;
	QToolButton* openCrash = nullptr;

	QString logPath;
	QString crashPath;

	/// Поле только для чтения: текст можно выделить и скопировать.
	static QLineEdit* createValue(QWidget* parent) {
		auto* field = new QLineEdit(parent);
		field->setObjectName(QStringLiteral("DiagnosticsValue"));
		field->setReadOnly(true);
		field->setCursorPosition(0);
		field->setFocusPolicy(Qt::StrongFocus);
		return field;
	}

	static void setValue(QLineEdit* field, const QString& text) {
		if (!field) {
			return;
		}

		field->setText(text.isEmpty() ? QStringLiteral("—") : text);
		field->setCursorPosition(0);
		field->setToolTip(text);
	}
};

DiagnosticsInfoDialog::DiagnosticsInfoDialog(DiagnosticsService* service, QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>()) {
	d->service = service;

	setObjectName(QStringLiteral("DiagnosticsInfoDialog"));
	setWindowTitle(tr("Диагностика"));
	resize(720, 360);

	auto* form = new QFormLayout();
	form->setLabelAlignment(Qt::AlignRight);
	form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

	d->application = Private::createValue(this);
	form->addRow(tr("Приложение:"), d->application);

	d->version = Private::createValue(this);
	form->addRow(tr("Версия:"), d->version);

	d->profile = Private::createValue(this);
	form->addRow(tr("Профиль:"), d->profile);

	// Каталог журнала и кнопка его открытия — в одной строке.
	auto* logRow = new QWidget(this);
	auto* logLayout = new QHBoxLayout(logRow);
	logLayout->setContentsMargins(0, 0, 0, 0);
	logLayout->setSpacing(4);

	d->logDirectory = Private::createValue(logRow);
	logLayout->addWidget(d->logDirectory, 1);

	d->openLog = createGlyphButton(logRow, QStringLiteral("📂"),
		tr("Открыть каталог журнала"), "DiagnosticsOpenLog");
	connect(d->openLog, &QToolButton::clicked, this,
		[this] { openDirectory(d->logPath); });
	logLayout->addWidget(d->openLog);

	form->addRow(tr("Журнал:"), logRow);

	d->logState = Private::createValue(this);
	form->addRow(tr("Записи:"), d->logState);

	// Каталог отчётов — так же, с кнопкой.
	auto* crashRow = new QWidget(this);
	auto* crashLayout = new QHBoxLayout(crashRow);
	crashLayout->setContentsMargins(0, 0, 0, 0);
	crashLayout->setSpacing(4);

	d->crashDirectory = Private::createValue(crashRow);
	crashLayout->addWidget(d->crashDirectory, 1);

	d->openCrash = createGlyphButton(crashRow, QStringLiteral("📂"),
		tr("Открыть каталог отчётов"), "DiagnosticsOpenCrash");
	connect(d->openCrash, &QToolButton::clicked, this,
		[this] { openDirectory(d->crashPath); });
	crashLayout->addWidget(d->openCrash);

	form->addRow(tr("Отчёты о падениях:"), crashRow);

	d->crashHandler = Private::createValue(this);
	form->addRow(tr("Обработчик:"), d->crashHandler);

	d->wer = Private::createValue(this);
	form->addRow(tr("WER:"), d->wer);

	d->metrics = Private::createValue(this);
	form->addRow(tr("Метрики:"), d->metrics);

	d->crashState = Private::createValue(this);
	form->addRow(tr("Последний сбой:"), d->crashState);

	d->crashDump = Private::createValue(this);
	form->addRow(tr("Дамп:"), d->crashDump);

	d->uploader = Private::createValue(this);
	form->addRow(tr("Отправка:"), d->uploader);

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);

	auto* layout = new QVBoxLayout(this);
	layout->addLayout(form);
	layout->addStretch(1);
	layout->addWidget(buttons);

	refresh();
}

DiagnosticsInfoDialog::~DiagnosticsInfoDialog() = default;

void DiagnosticsInfoDialog::refresh() {
	const auto status = d->service ? d->service->status() : DiagnosticsStatus{};

	Private::setValue(d->application, status.application);
	Private::setValue(d->version, status.version);
	Private::setValue(d->profile, status.profile);
	Private::setValue(d->logDirectory, status.logDirectory);
	Private::setValue(d->logState, QStringLiteral("%1 из %2")
		.arg(status.logRecords)
		.arg(status.logCapacity));
	Private::setValue(d->crashDirectory, status.crashDirectory);
	Private::setValue(d->crashHandler, status.outOfProcess
		? QStringLiteral("внешний (RedComplexCrashHandler.exe)")
		: QStringLiteral("внутрипроцессный SEH-фильтр"));
	Private::setValue(d->wer, status.werLocalDumpsConfigured
		? QStringLiteral("LocalDumps: %1, импортировано дампов: %2")
			.arg(status.werDumpFolder).arg(status.werImported)
		: QStringLiteral("LocalDumps не настроен (см. scripts/enable-wer-dumps.ps1)"));
	Private::setValue(d->metrics, status.otlpEnabled
		? QStringLiteral("%1, период %2 с; батчей %3, точек %4, ошибок %5%6")
			.arg(status.otlpEndpoint).arg(status.otlpIntervalSeconds)
			.arg(status.otlpBatches).arg(status.otlpPoints).arg(status.otlpFailures)
			.arg(status.otlpLastError.isEmpty()
				? QString()
				: QStringLiteral("; ") + status.otlpLastError)
		: QStringLiteral("экспорт выключен"));
	Private::setValue(d->crashState, status.crashReports == 0
		? QStringLiteral("нет")
		: QStringLiteral("%1: %2").arg(status.lastCrashKind, status.lastCrashSummary));
	Private::setValue(d->crashDump, status.lastCrashDump);
	Private::setValue(d->uploader, status.uploaderActive
		? status.uploaderEndpoint
		: QStringLiteral("выключена (REDCOMPLEX_DIAG_UPLOAD_URL)"));

	d->logPath = status.logDirectory;
	d->crashPath = status.crashDirectory;

	d->openLog->setEnabled(!d->logPath.isEmpty() && QDir(d->logPath).exists());
	d->openCrash->setEnabled(!d->crashPath.isEmpty() && QDir(d->crashPath).exists());
}

void DiagnosticsInfoDialog::showEvent(QShowEvent* event) {
	QDialog::showEvent(event);
	refresh();
}
