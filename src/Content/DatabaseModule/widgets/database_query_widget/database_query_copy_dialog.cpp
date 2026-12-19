#include "Content/DatabaseModule/widgets/database_query_widget/database_query_copy_dialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace {
QString decodeDelimiter(const QString& text) {
	QString result = text;
	result.replace(QStringLiteral("\\t"), QStringLiteral("\t"));
	result.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
	result.replace(QStringLiteral("\\r"), QStringLiteral("\r"));
	return result;
}

QComboBox* createDelimiterCombo(QWidget* parent, const QString& objectName,
	const QStringList& items, const QString& current, const QString& tooltip) {
	auto* combo = new QComboBox(parent);
	combo->setObjectName(objectName);
	combo->setEditable(true);
	combo->setInsertPolicy(QComboBox::NoInsert);
	combo->setToolTip(tooltip);
	combo->addItems(items);
	combo->setCurrentText(current);
	return combo;
}
} // namespace

struct DatabaseQueryCopyDialog::Private {
	QComboBox* columnDelimiter = nullptr;
	QComboBox* rowDelimiter = nullptr;

	void buildUi(DatabaseQueryCopyDialog* q);
};

void DatabaseQueryCopyDialog::Private::buildUi(DatabaseQueryCopyDialog* q) {
	q->setObjectName(QStringLiteral("DatabaseQueryCopyDialog"));
	q->setWindowTitle(DatabaseQueryCopyDialog::tr("Копировать"));
	q->setModal(true);

	auto* layout = new QVBoxLayout(q);
	auto* form = new QFormLayout();

	columnDelimiter = createDelimiterCombo(q,
		QStringLiteral("DatabaseQueryCopyColumnDelimiter"),
		{ QStringLiteral("\\t"), QStringLiteral(";"), QStringLiteral(":"),
			QStringLiteral(",") },
		QStringLiteral("\\t"),
		DatabaseQueryCopyDialog::tr("Разделитель между значениями столбцов. "
			"\\t — табуляция; можно ввести свою последовательность."));
	rowDelimiter = createDelimiterCombo(q,
		QStringLiteral("DatabaseQueryCopyRowDelimiter"),
		{ QStringLiteral("\\n"), QStringLiteral("|") },
		QStringLiteral("\\n"),
		DatabaseQueryCopyDialog::tr("Разделитель между строками. "
			"\\n — перевод строки; можно ввести свою последовательность."));

	form->addRow(DatabaseQueryCopyDialog::tr("Разделитель столбцов:"),
		columnDelimiter);
	form->addRow(DatabaseQueryCopyDialog::tr("Разделитель строк:"),
		rowDelimiter);
	layout->addLayout(form);

	auto* hint = new QLabel(DatabaseQueryCopyDialog::tr(
		"Можно ввести свой разделитель. Последовательности \\t, \\n и \\r "
		"заменяются табуляцией и переводами строк."), q);
	hint->setWordWrap(true);
	layout->addWidget(hint);

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok
		| QDialogButtonBox::Cancel, q);
	buttons->setObjectName(QStringLiteral("DatabaseQueryCopyButtons"));
	QObject::connect(buttons, &QDialogButtonBox::accepted, q, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, q, &QDialog::reject);
	layout->addWidget(buttons);

	q->adjustSize();
}

DatabaseQueryCopyDialog::DatabaseQueryCopyDialog(QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>()) {
	d->buildUi(this);
}

DatabaseQueryCopyDialog::~DatabaseQueryCopyDialog() = default;

QString DatabaseQueryCopyDialog::columnDelimiter() const {
	return decodeDelimiter(d->columnDelimiter
		? d->columnDelimiter->currentText() : QString());
}

QString DatabaseQueryCopyDialog::rowDelimiter() const {
	return decodeDelimiter(d->rowDelimiter
		? d->rowDelimiter->currentText() : QString());
}
