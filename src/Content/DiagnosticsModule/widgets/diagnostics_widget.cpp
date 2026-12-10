#include "Content/DiagnosticsModule/widgets/diagnostics_widget.h"
#include "Content/DiagnosticsModule/services/diagnostics_service.h"
#include "Content/DiagnosticsModule/widgets/diagnostics_info_dialog.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QStyle>
#include <QToolButton>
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

} // namespace

class DiagnosticsWidget::Private {
public:
	DiagnosticsService* service = nullptr;

	QLabel* status = nullptr;
	QPlainTextEdit* records = nullptr;

	QPointer<DiagnosticsInfoDialog> infoDialog;

	void setStatus(const QString& message, bool error);
};

void DiagnosticsWidget::Private::setStatus(const QString& message, bool error) {
	if (!status) {
		return;
	}

	status->setText(message);
	status->setProperty("state", error ? "error" : "success");
	status->style()->unpolish(status);
	status->style()->polish(status);
}

DiagnosticsWidget::DiagnosticsWidget(DiagnosticsService* service, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->service = service;

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(6);

	auto* buttons = new QHBoxLayout();
	buttons->setSpacing(6);

	auto* infoButton = createGlyphButton(this, QStringLiteral("ℹ"),
		tr("Информация о состоянии диагностики"), "DiagnosticsInfoButton");
	connect(infoButton, &QToolButton::clicked, this, &DiagnosticsWidget::openInfo);
	buttons->addWidget(infoButton);

	auto* refreshButton = createGlyphButton(this, QStringLiteral("⟳"),
		tr("Обновить состояние и записи журнала"), "DiagnosticsRefreshButton");
	connect(refreshButton, &QToolButton::clicked, this, &DiagnosticsWidget::refresh);
	buttons->addWidget(refreshButton);

	auto* bundleButton = createGlyphButton(this, QStringLiteral("📦"),
		tr("Собрать диагностический архив"), "DiagnosticsBundleButton");
	connect(bundleButton, &QToolButton::clicked, this, &DiagnosticsWidget::buildBundle);
	buttons->addWidget(bundleButton);

	auto* uploadButton = createGlyphButton(this, QStringLiteral("📤"),
		tr("Отправить отчёты о падениях"), "DiagnosticsUploadButton");
	connect(uploadButton, &QToolButton::clicked, this, &DiagnosticsWidget::uploadReports);
	buttons->addWidget(uploadButton);

	buttons->addStretch(1);
	layout->addLayout(buttons);

	d->status = new QLabel(this);
	d->status->setObjectName(QStringLiteral("DiagnosticsStatus"));
	d->status->setWordWrap(true);
	d->status->setProperty("state", QString());
	layout->addWidget(d->status);

	d->records = new QPlainTextEdit(this);
	d->records->setObjectName(QStringLiteral("DiagnosticsRecords"));
	d->records->setReadOnly(true);
	d->records->setLineWrapMode(QPlainTextEdit::NoWrap);
	d->records->setPlaceholderText(tr("Записи журнала появятся здесь."));
	layout->addWidget(d->records, 1);

	refresh();
}

DiagnosticsWidget::~DiagnosticsWidget() = default;

DiagnosticsService* DiagnosticsWidget::service() const {
	return d->service;
}

void DiagnosticsWidget::refresh() {
	if (!d->service) {
		return;
	}

	if (d->records) {
		d->records->setPlainText(d->service->recentLogLines(100).join(QLatin1Char('\n')));
	}

	if (d->infoDialog) {
		d->infoDialog->refresh();
	}
}

void DiagnosticsWidget::openInfo() {
	if (d->infoDialog) {
		d->infoDialog->refresh();
		d->infoDialog->raise();
		d->infoDialog->activateWindow();
		return;
	}

	auto* dialog = new DiagnosticsInfoDialog(d->service, this);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	d->infoDialog = dialog;
	dialog->show();
}

void DiagnosticsWidget::buildBundle() {
	if (!d->service) {
		return;
	}

	const auto path = QFileDialog::getSaveFileName(this,
		tr("Сохранить диагностический архив"),
		d->service->defaultBundlePath(),
		tr("Архив (*.zip)"));

	if (path.isEmpty()) {
		return;
	}

	QString error;
	if (!d->service->buildBundle(path, &error)) {
		d->setStatus(error, true);
		emit statusChanged(error, true);
		return;
	}

	const auto message = tr("Архив сохранён: %1").arg(path);
	d->setStatus(message, false);
	emit statusChanged(message, false);
}

void DiagnosticsWidget::uploadReports() {
	if (!d->service) {
		return;
	}

	if (!d->service->uploadPending()) {
		const auto message = tr("Приёмник не настроен: задайте REDCOMPLEX_DIAG_UPLOAD_URL");
		d->setStatus(message, true);
		emit statusChanged(message, true);
		return;
	}

	const auto message = tr("Отправка отчётов запущена");
	d->setStatus(message, false);
	emit statusChanged(message, false);
}
