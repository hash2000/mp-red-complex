#include "Content/CollabModule/widgets/service_create_dialog.h"
#include "Content/DocumentsModule/services/document_tags_service.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QUuid>

#include <algorithm>

struct ServiceCreateDialog::Private {
	QLineEdit* nameEdit = nullptr;
	QLineEdit* searchEdit = nullptr;
	QComboBox* classCombo = nullptr;
	QLineEdit* titleEdit = nullptr;
	QComboBox* storageKindCombo = nullptr;
	QLineEdit* storageRefEdit = nullptr;
	QStringList allClasses;
	IDocumentTags* tags = nullptr;
	QString documentId;
};

ServiceCreateDialog::ServiceCreateDialog(std::shared_ptr<CommandContext> context,
	QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>()) {
	setWindowTitle(QStringLiteral("Новый сервис"));

	d->nameEdit = new QLineEdit(QStringLiteral("Новый сервис"), this);
	d->documentId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	d->searchEdit = new QLineEdit(this);
	d->searchEdit->setPlaceholderText(QStringLiteral("Поиск класса или тега…"));
	d->classCombo = new QComboBox(this);
	d->titleEdit = new QLineEdit(QStringLiteral("Доска"), this);
	d->storageKindCombo = new QComboBox(this);
	d->storageKindCombo->addItem(QStringLiteral("Файл"), QStringLiteral("file"));
	d->storageKindCombo->addItem(QStringLiteral("Буфер"), QStringLiteral("buffer"));
	d->storageRefEdit = new QLineEdit(QStringLiteral("boards/%1.db")
		.arg(d->documentId), this);
	d->storageRefEdit->setPlaceholderText(QStringLiteral("boards/project.db"));

	if (context) {
		auto* controller = context->commandController();
		auto* services = controller ? controller->services() : nullptr;
		d->tags = services ? services->get<IDocumentTags>() : nullptr;
	}
	QStringList candidates;
	if (d->tags) {
		for (const auto& className :
			d->tags->classesWithTag(QStringLiteral("collab-shared-doc"))) {
			if (!candidates.contains(className)) {
				candidates.append(className);
			}
		}
	}
	if (candidates.isEmpty()) {
		candidates = { QStringLiteral("Content.Collab.CollabChatDocument"),
			QStringLiteral("Content.Collab.CollabTextDocument"),
			QStringLiteral("Content.Collab.CollabWhiteboardDocument") };
	}
	std::sort(candidates.begin(), candidates.end());
	d->allClasses = candidates;
	for (const auto& className : candidates) {
		d->classCombo->addItem(className.mid(className.lastIndexOf(QLatin1Char('.')) + 1),
			className);
	}
	const int whiteboard = d->classCombo->findData(
		QStringLiteral("Content.Collab.CollabWhiteboardDocument"));
	if (whiteboard >= 0) {
		d->classCombo->setCurrentIndex(whiteboard);
	}
	connect(d->classCombo, &QComboBox::currentIndexChanged, this, [this](int) {
		const bool chat = documentClass().contains(QStringLiteral("Chat"));
		d->titleEdit->setText(chat ? QStringLiteral("Чат")
			: documentClass().contains(QStringLiteral("Text"))
				? QStringLiteral("Текст") : QStringLiteral("Доска"));
		d->storageKindCombo->setEnabled(!chat);
		d->storageRefEdit->setEnabled(!chat);
	});
	connect(d->searchEdit, &QLineEdit::textChanged, this,
		[this](const QString& text) {
			const QString needle = text.trimmed().toLower();
			d->classCombo->clear();
			for (const auto& className : d->allClasses) {
				const QStringList tags = d->tags
					? d->tags->tagsForClass(className) : QStringList();
				const QString haystack = (className + QLatin1Char(' ')
					+ tags.join(QLatin1Char(' '))).toLower();
				if (needle.isEmpty() || haystack.contains(needle)) {
					d->classCombo->addItem(
						className.mid(className.lastIndexOf(QLatin1Char('.')) + 1),
						className);
				}
			}
		});

	auto* form = new QFormLayout();
	form->addRow(QStringLiteral("Имя"), d->nameEdit);
	form->addRow(QStringLiteral("Поиск"), d->searchEdit);
	form->addRow(QStringLiteral("Класс документа"), d->classCombo);
	form->addRow(QStringLiteral("Заголовок"), d->titleEdit);
	form->addRow(QStringLiteral("Хранилище"), d->storageKindCombo);
	form->addRow(QStringLiteral("Ссылка"), d->storageRefEdit);

	auto* buttons = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &ServiceCreateDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &ServiceCreateDialog::reject);

	auto* layout = new QVBoxLayout(this);
	layout->addLayout(form);
	layout->addWidget(buttons);
}

QString ServiceCreateDialog::serviceName() const {
	return d->nameEdit->text().trimmed();
}

ServiceCreateDialog::~ServiceCreateDialog() = default;

QString ServiceCreateDialog::documentClass() const {
	return d->classCombo->currentData().toString();
}

QString ServiceCreateDialog::documentId() const {
	return d->documentId;
}

QString ServiceCreateDialog::title() const {
	return d->titleEdit->text().trimmed();
}

QString ServiceCreateDialog::storageKind() const {
	if (documentClass().contains(QStringLiteral("Chat"))) {
		return QStringLiteral("buffer");
	}
	return d->storageKindCombo->currentData().toString();
}

QString ServiceCreateDialog::storageRef() const {
	if (documentClass().contains(QStringLiteral("Chat"))) {
		return d->documentId;
	}
	return d->storageRefEdit->text().trimmed();
}

void ServiceCreateDialog::accept() {
	if (serviceName().isEmpty() || documentClass().isEmpty()
		|| documentId().isEmpty() || storageRef().isEmpty()) {
		QMessageBox::warning(this, QStringLiteral("Новый сервис"),
			QStringLiteral("Заполните имя, класс и ID документа, а также ссылку на хранилище."));
		return;
	}
	QDialog::accept();
}
