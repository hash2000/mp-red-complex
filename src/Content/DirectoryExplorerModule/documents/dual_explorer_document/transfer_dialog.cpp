#include "Content/DirectoryExplorerModule/documents/dual_explorer_document/transfer_dialog.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

QString kindTitle(TransferDialog::Kind kind) {
	return kind == TransferDialog::Kind::Copy ? QObject::tr("Копирование")
											  : QObject::tr("Перемещение");
}

} // namespace

struct TransferDialog::Private {
	Kind kind = Kind::Copy;
	DirectoryAddress base;
	QPlainTextEdit* sourcesEdit = nullptr;
	QLineEdit* targetEdit = nullptr;
	QLabel* errorLabel = nullptr;
	QDialogButtonBox* buttons = nullptr;
	/// Разобранные адреса: заполняются при каждой проверке полей.
	QList<DirectoryAddress> parsedSources;
	DirectoryAddress parsedTarget;

	void buildUi(TransferDialog* q);
	/// Проверить поля и включить или выключить подтверждение.
	void validate();
	void browseTarget();
};

void TransferDialog::Private::buildUi(TransferDialog* q) {
	q->setObjectName(QStringLiteral("TransferDialog"));
	q->setWindowTitle(kindTitle(kind));
	q->setModal(true);
	q->resize(560, 360);

	auto* layout = new QVBoxLayout(q);
	auto* form = new QFormLayout();

	sourcesEdit = new QPlainTextEdit(q);
	sourcesEdit->setObjectName(QStringLiteral("TransferSources"));
	sourcesEdit->setPlaceholderText(
		TransferDialog::tr("По одному адресу в строке"));
	form->addRow(TransferDialog::tr("Откуда:"), sourcesEdit);

	auto* targetRow = new QHBoxLayout();
	targetEdit = new QLineEdit(q);
	targetEdit->setObjectName(QStringLiteral("TransferTarget"));
	targetRow->addWidget(targetEdit, 1);
	auto* browse = new QPushButton(TransferDialog::tr("…"), q);
	browse->setObjectName(QStringLiteral("TransferBrowse"));
	browse->setToolTip(
		TransferDialog::tr("Выбрать локальный каталог назначения"));
	connect(browse, &QPushButton::clicked, q,
		[this] { browseTarget(); });
	targetRow->addWidget(browse);
	form->addRow(TransferDialog::tr("Куда:"), targetRow);

	layout->addLayout(form);

	errorLabel = new QLabel(q);
	errorLabel->setObjectName(QStringLiteral("TransferError"));
	errorLabel->setWordWrap(true);
	errorLabel->setProperty("role", QStringLiteral("error"));
	layout->addWidget(errorLabel);
	layout->addStretch(1);

	buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, q);
	buttons->button(QDialogButtonBox::Ok)->setText(
		kind == Kind::Copy ? TransferDialog::tr("Копировать")
						   : TransferDialog::tr("Переместить"));
	layout->addWidget(buttons);

	connect(buttons, &QDialogButtonBox::accepted, q, [q] { q->accept(); });
	connect(buttons, &QDialogButtonBox::rejected, q, [q] { q->reject(); });
	connect(sourcesEdit, &QPlainTextEdit::textChanged, q,
		[this] { validate(); });
	connect(targetEdit, &QLineEdit::textChanged, q, [this] { validate(); });
}

void TransferDialog::Private::browseTarget() {
	const QString start = parsedTarget.isValid()
		? parsedTarget.nativePath()
		: (base.isValid() ? base.nativePath() : QString());
	const QString chosen = QFileDialog::getExistingDirectory(
		targetEdit->window(), TransferDialog::tr("Куда"), start);
	if (chosen.isEmpty()) {
		return;
	}

	const auto address = DirectoryAddress::fromLocalPath(chosen);
	if (address.isValid()) {
		targetEdit->setText(address.toString());
	}
}

void TransferDialog::Private::validate() {
	parsedSources.clear();
	parsedTarget = DirectoryAddress();

	QStringList problems;

	const QStringList lines = sourcesEdit->toPlainText().split(QLatin1Char('\n'),
		Qt::SkipEmptyParts);
	for (const auto& line : lines) {
		const QString text = line.trimmed();
		if (text.isEmpty()) {
			continue;
		}
		// Относительный адрес разрешается от каталога исходной панели: в
		// Total Commander так же можно дописать путь рукой.
		const auto address = DirectoryAddress::parse(text, base);
		if (!address) {
			problems.append(TransferDialog::tr("Некорректный адрес: %1").arg(text));
			continue;
		}
		parsedSources.append(*address);
	}

	if (parsedSources.isEmpty()) {
		problems.append(TransferDialog::tr("Не задан ни один элемент"));
	}

	const auto target = DirectoryAddress::parse(targetEdit->text().trimmed(), base);
	if (!target) {
		problems.append(TransferDialog::tr("Некорректный каталог назначения: %1")
			.arg(targetEdit->text().trimmed()));
	}
	else if (target->scheme() != DirectoryAddress::Scheme::File
		&& target->scheme() != DirectoryAddress::Scheme::Lan) {
		// Копирование внутрь архива и на web-сервер не поддерживается сервисом.
		problems.append(TransferDialog::tr(
			"Каталог назначения должен быть локальным: %1")
			.arg(target->displayPath()));
	}
	else {
		parsedTarget = *target;
	}

	errorLabel->setText(problems.value(0));
	errorLabel->setVisible(!problems.isEmpty());
	buttons->button(QDialogButtonBox::Ok)->setEnabled(problems.isEmpty());
}

TransferDialog::TransferDialog(Kind kind, const QList<DirectoryAddress>& sources,
	const DirectoryAddress& target, const DirectoryAddress& base, QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>()) {
	d->kind = kind;
	d->base = base;
	d->buildUi(this);

	QStringList lines;
	for (const auto& source : sources) {
		lines.append(source.toString());
	}
	d->sourcesEdit->setPlainText(lines.join(QLatin1Char('\n')));
	d->targetEdit->setText(target.toString());
	d->validate();
}

TransferDialog::~TransferDialog() = default;

QList<DirectoryAddress> TransferDialog::sources() const {
	return d->parsedSources;
}

DirectoryAddress TransferDialog::target() const {
	return d->parsedTarget;
}
