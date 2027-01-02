#include "Content/TextEditorModule/documents/recent_files_document.h"
#include "Content/TextEditorModule/services/text_cache_service.h"
#include "Content/TextEditorModule/widgets/recent_files_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <QFormLayout>
#include <QLabel>
#include <QPointer>
#include <QCoreApplication>
#include <QUuid>
#include <QVBoxLayout>

struct RecentFilesDocument::Private {
	RecentFilesWidget* widget = nullptr;
	QPointer<TextCacheService> cache;
};

RecentFilesDocument::RecentFilesDocument(QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	setObjectName(QStringLiteral("RecentFilesDocument"));
	setTitle(tr("Недавние файлы"));
	setGlyph(QStringLiteral("🕘"));

	d->widget = new RecentFilesWidget(this);
	d->widget->setObjectName(QStringLiteral("RecentFilesWidget"));
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);
	connect(d->widget, &RecentFilesWidget::changed, this, [this] {
		setModified(true);
	});
	connect(d->widget, &RecentFilesWidget::saveRequested, this, [this] {
		save();
	});
	connect(d->widget, &RecentFilesWidget::reloadRequested, this, [this] {
		loadFromCache();
	});
	connect(d->widget, &RecentFilesWidget::openRequested, this,
		[this](const QString& path) {
			auto* controller = context() ? context()->commandController() : nullptr;
			if (!controller) {
				return;
			}
			const QMap<QString, QString> arguments = {
				{ QStringLiteral("action"), QStringLiteral("create") },
				{ QStringLiteral("target"), QStringLiteral("text-editor") },
				{ QStringLiteral("path"), path },
				{ QStringLiteral("id"),
					QUuid::createUuid().toString(QUuid::WithoutBraces) },
			};
			if (!controller->executeCommand(
				QStringLiteral("documents"), arguments)) {
				printMessage(tr("Не удалось открыть файл «%1»").arg(path), true);
			}
		});
}

RecentFilesDocument::~RecentFilesDocument() = default;

RecentFilesWidget* RecentFilesDocument::widget() const {
	return d->widget;
}

void RecentFilesDocument::onContextAttached() {
	d->cache = nullptr;
	if (auto* controller = context() ? context()->commandController() : nullptr) {
		if (auto* services = controller->services()) {
			d->cache = services->get<TextCacheService>();
		}
	}
	loadFromCache();
}

void RecentFilesDocument::loadFromCache() {
	if (!d->widget) {
		return;
	}
	if (!d->cache) {
		d->widget->setFiles({});
		setModified(false);
		return;
	}

	QString error;
	const auto files = d->cache->recentFiles(200, &error);
	d->widget->setFiles(files);
	setModified(false);
	if (!error.isEmpty()) {
		printMessage(error, true);
	}
}

void RecentFilesDocument::refresh() {
	loadFromCache();
}

bool RecentFilesDocument::save() {
	if (!d->cache) {
		printMessage(tr("База text_editor недоступна"), true);
		return false;
	}

	QString error;
	if (!d->cache->replaceRecentFiles(d->widget->files(), &error)) {
		printMessage(error, true);
		return false;
	}

	setModified(false);
	printMessage(tr("Список недавних файлов сохранён"), false);
	return true;
}

bool RecentFilesDocument::maybeClose() {
	if (auto* application = QCoreApplication::instance()) {
		if (application->property("redcomplex.applicationClosing").toBool()) {
			save();
			return true;
		}
	}
	return DocumentWidget::maybeClose();
}

QWidget* RecentFilesDocument::createPropertiesEditor(QWidget* parent) {
	auto* editor = new QWidget(parent);
	auto* layout = new QFormLayout(editor);
	layout->addRow(tr("Файлов:"),
		new QLabel(QString::number(d->widget ? d->widget->files().size() : 0),
			editor));
	auto* hint = new QLabel(tr("Двойной щелчок по пути или названию — "
		"правка. Изменения сохраняются кнопкой «Сохранить»."), editor);
	hint->setWordWrap(true);
	layout->addRow(hint);
	return editor;
}

void RecentFilesDocument::printMessage(const QString& message, bool error) {
	auto* controller = context() ? context()->commandController() : nullptr;
	if (!controller) {
		return;
	}
	const auto text = tr("recent-files: %1").arg(message);
	if (error) {
		controller->printError(text);
	}
	else {
		controller->printSuccess(text);
	}
}
