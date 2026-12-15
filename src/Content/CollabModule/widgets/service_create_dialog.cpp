#include "Content/CollabModule/widgets/service_create_dialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

struct ServiceCreateDialog::Private {
	QLineEdit* nameEdit = nullptr;
	QLineEdit* classEdit = nullptr;
	QLineEdit* documentEdit = nullptr;
	QLineEdit* titleEdit = nullptr;
	QComboBox* storageKindCombo = nullptr;
	QLineEdit* storageRefEdit = nullptr;
};

ServiceCreateDialog::ServiceCreateDialog(QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>()) {
	setWindowTitle(QStringLiteral("Новый сервис"));

	d->nameEdit = new QLineEdit(QStringLiteral("Новый сервис"), this);
	d->classEdit = new QLineEdit(QStringLiteral("collab-whiteboard"), this);
	d->documentEdit = new QLineEdit(QStringLiteral("board-1"), this);
	d->titleEdit = new QLineEdit(QStringLiteral("Доска"), this);
	d->storageKindCombo = new QComboBox(this);
	d->storageKindCombo->addItem(QStringLiteral("Файл"), QStringLiteral("file"));
	d->storageKindCombo->addItem(QStringLiteral("Буфер"), QStringLiteral("buffer"));
	d->storageRefEdit = new QLineEdit(this);
	d->storageRefEdit->setPlaceholderText(QStringLiteral("boards/project.db"));

	auto* form = new QFormLayout();
	form->addRow(QStringLiteral("Имя"), d->nameEdit);
	form->addRow(QStringLiteral("Класс документа"), d->classEdit);
	form->addRow(QStringLiteral("ID документа"), d->documentEdit);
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
	return d->classEdit->text().trimmed();
}

QString ServiceCreateDialog::documentId() const {
	return d->documentEdit->text().trimmed();
}

QString ServiceCreateDialog::title() const {
	return d->titleEdit->text().trimmed();
}

QString ServiceCreateDialog::storageKind() const {
	return d->storageKindCombo->currentData().toString();
}

QString ServiceCreateDialog::storageRef() const {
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
