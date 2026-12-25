#include "Content/CollabModule/documents/sticker_pack_document/rename_sticker_dialog.h"

#include "Content/CollabModule/services/sticker_pack_service.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

RenameStickerDialog::RenameStickerDialog(QWidget* parent)
	: QDialog(parent) {
	setObjectName(QStringLiteral("RenameStickerDialog"));
	setWindowTitle(QStringLiteral("Переименование стикера"));
	setMinimumWidth(360);

	auto* root = new QVBoxLayout(this);
	auto* form = new QFormLayout();
	nameEdit = new QLineEdit(this);
	nameEdit->setObjectName(QStringLiteral("RenameStickerNameEdit"));
	nameEdit->setMaxLength(48);
	form->addRow(QStringLiteral("Имя в токене :пак/имя:"), nameEdit);
	root->addLayout(form);

	auto* note = new QLabel(QStringLiteral("Латиница, цифры и _+-; код стикера формируется автоматически."), this);
	note->setWordWrap(true);
	root->addWidget(note);

	errorLabel = new QLabel(this);
	errorLabel->setObjectName(QStringLiteral("RenameStickerErrorLabel"));
	errorLabel->setStyleSheet(QStringLiteral("color: #e06c75;"));
	errorLabel->hide();
	root->addWidget(errorLabel);

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
		this);
	if (auto* ok = buttons->button(QDialogButtonBox::Ok)) {
		ok->setText(QStringLiteral("Переименовать"));
		ok->setObjectName(QStringLiteral("RenameStickerOkButton"));
	}
	connect(buttons, &QDialogButtonBox::accepted, this, &RenameStickerDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &RenameStickerDialog::reject);
	root->addWidget(buttons);

	nameEdit->setFocus(Qt::OtherFocusReason);
	nameEdit->selectAll();
}

void RenameStickerDialog::setName(const QString& name) {
	nameEdit->setText(name);
	nameEdit->selectAll();
}

QString RenameStickerDialog::stickerName() const {
	return nameEdit->text().trimmed();
}

void RenameStickerDialog::accept() {
	if (stickerName().isEmpty()) {
		errorLabel->setText(QStringLiteral("Имя стикера не должно быть пустым."));
		errorLabel->show();
		return;
	}
	QDialog::accept();
}
