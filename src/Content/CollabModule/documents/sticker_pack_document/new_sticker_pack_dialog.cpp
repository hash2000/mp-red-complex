#include "Content/CollabModule/documents/sticker_pack_document/new_sticker_pack_dialog.h"

#include "Content/CollabModule/services/sticker_pack_service.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

NewStickerPackDialog::NewStickerPackDialog(QWidget* parent, bool editingExisting)
	: QDialog(parent) {
	setObjectName(QStringLiteral("NewStickerPackDialog"));
	setWindowTitle(editingExisting
		? QStringLiteral("Параметры стикер-пака")
		: QStringLiteral("Новый стикер-пак"));
	setMinimumWidth(360);

	auto* root = new QVBoxLayout(this);
	auto* form = new QFormLayout();

	codeEdit = new QLineEdit(this);
	codeEdit->setObjectName(QStringLiteral("NewPackCodeEdit"));
	codeEdit->setMaxLength(48);
	codeEdit->setToolTip(QStringLiteral("Латиница, цифры и _, 1–48 символов; входит в токен :код/стикер:"));
	form->addRow(QStringLiteral("Код пака:"), codeEdit);

	titleEdit = new QLineEdit(this);
	titleEdit->setObjectName(QStringLiteral("NewPackTitleEdit"));
	form->addRow(QStringLiteral("Название:"), titleEdit);

	descriptionEdit = new QLineEdit(this);
	descriptionEdit->setObjectName(QStringLiteral("NewPackDescriptionEdit"));
	form->addRow(QStringLiteral("Описание:"), descriptionEdit);
	root->addLayout(form);

	errorLabel = new QLabel(this);
	errorLabel->setObjectName(QStringLiteral("NewPackErrorLabel"));
	errorLabel->setWordWrap(true);
	errorLabel->setStyleSheet(QStringLiteral("color: #e06c75;"));
	errorLabel->hide();
	root->addWidget(errorLabel);

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
		this);
	if (auto* ok = buttons->button(QDialogButtonBox::Ok)) {
		ok->setText(editingExisting ? QStringLiteral("Применить") : QStringLiteral("Создать"));
		ok->setObjectName(QStringLiteral("NewPackOkButton"));
	}
	connect(buttons, &QDialogButtonBox::accepted, this, &NewStickerPackDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &NewStickerPackDialog::reject);
	root->addWidget(buttons);

	codeEdit->setFocus(Qt::OtherFocusReason);
}

void NewStickerPackDialog::setParams(const QString& code, const QString& title,
	const QString& description) {
	codeEdit->setText(code);
	titleEdit->setText(title);
	descriptionEdit->setText(description);
}

QString NewStickerPackDialog::packCode() const {
	return codeEdit->text().trimmed();
}

QString NewStickerPackDialog::packTitle() const {
	return titleEdit->text().trimmed();
}

QString NewStickerPackDialog::packDescription() const {
	return descriptionEdit->text().trimmed();
}

void NewStickerPackDialog::accept() {
	const QString code = packCode();
	if (!StickerPackService::isValidPackName(code)) {
		errorLabel->setText(QStringLiteral("Код пака: 1–48 символов (латиница, цифры, _), без пробелов."));
		errorLabel->show();
		return;
	}
	QDialog::accept();
}
