#include "Content/FetchApiModule/widgets/fetch_header_dialog.h"
#include "Content/FetchApiModule/services/fetch_api_headers_service.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

class FetchHeaderDialog::Private {
public:
	explicit Private(FetchHeaderDialog* parent)
		: q(parent) {
	}

	FetchHeaderDialog* q;
	FetchApiHeadersService* service = nullptr;
	QList<FetchApiHeader> headers;

	QListWidget* list = nullptr;
	QLineEdit* nameEdit = nullptr;
	QLineEdit* valueEdit = nullptr;
	QLineEdit* descriptionEdit = nullptr;
	QPushButton* saveButton = nullptr;
	QLabel* status = nullptr;

	void setupUi();
	void loadFromSource();
	void reload();
	void saveCustomHeader();
	QList<FetchApiHeader> checkedHeaders() const;
	QStringList checkedNames() const;
	void setStatus(const QString& message, bool error);
};

void FetchHeaderDialog::Private::setupUi() {
	q->setObjectName(QStringLiteral("FetchHeaderDialog"));
	q->setWindowTitle(FetchHeaderDialog::tr("Известные заголовки"));
	q->resize(560, 480);

	auto* root = new QVBoxLayout(q);

	auto* hint = new QLabel(FetchHeaderDialog::tr(
		"Отметьте заголовки, которые нужно добавить в запрос."), q);
	hint->setWordWrap(true);
	root->addWidget(hint);

	list = new QListWidget(q);
	list->setObjectName(QStringLiteral("FetchHeaderList"));
	root->addWidget(list, 1);

	auto* customTitle = new QLabel(FetchHeaderDialog::tr("Свой заголовок:"), q);
	root->addWidget(customTitle);

	auto* customRow = new QHBoxLayout;
	nameEdit = new QLineEdit(q);
	nameEdit->setObjectName(QStringLiteral("FetchHeaderName"));
	nameEdit->setPlaceholderText(FetchHeaderDialog::tr("Имя, например X-Trace-Id"));

	valueEdit = new QLineEdit(q);
	valueEdit->setObjectName(QStringLiteral("FetchHeaderValue"));
	valueEdit->setPlaceholderText(FetchHeaderDialog::tr("Значение"));

	descriptionEdit = new QLineEdit(q);
	descriptionEdit->setObjectName(QStringLiteral("FetchHeaderDescription"));
	descriptionEdit->setPlaceholderText(FetchHeaderDialog::tr("Описание (необязательно)"));

	saveButton = new QPushButton(FetchHeaderDialog::tr("Сохранить в список"), q);
	saveButton->setObjectName(QStringLiteral("FetchHeaderSave"));

	customRow->addWidget(nameEdit, 2);
	customRow->addWidget(valueEdit, 2);
	customRow->addWidget(descriptionEdit, 3);
	customRow->addWidget(saveButton);
	root->addLayout(customRow);

	status = new QLabel(q);
	status->setObjectName(QStringLiteral("FetchHeaderStatus"));
	status->setWordWrap(true);
	status->hide();
	root->addWidget(status);

	auto* buttons = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel, q);
	root->addWidget(buttons);

	QObject::connect(buttons, &QDialogButtonBox::accepted, q, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, q, &QDialog::reject);
	QObject::connect(saveButton, &QPushButton::clicked, q, [this] {
		saveCustomHeader();
	});
}

void FetchHeaderDialog::Private::loadFromSource() {
	headers = service ? service->headers() : FetchApiHeaders::standard();
}

void FetchHeaderDialog::Private::reload() {
	if (!list) {
		return;
	}

	const auto checked = checkedNames();
	list->clear();
	for (const auto& header : headers) {
		auto text = QStringLiteral("%1: %2").arg(header.name, header.value).trimmed();
		auto* item = new QListWidgetItem(text, list);
		item->setToolTip(header.description.isEmpty()
			? header.name
			: QStringLiteral("%1\n%2").arg(header.name, header.description));
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		item->setCheckState(checked.contains(header.name, Qt::CaseInsensitive)
			? Qt::Checked : Qt::Unchecked);
	}
}

QStringList FetchHeaderDialog::Private::checkedNames() const {
	QStringList result;
	if (!list) {
		return result;
	}

	for (int row = 0; row < list->count(); row++) {
		auto* item = list->item(row);
		if (item && item->checkState() == Qt::Checked) {
			result << item->text().section(QLatin1Char(':'), 0, 0).trimmed();
		}
	}

	return result;
}

QList<FetchApiHeader> FetchHeaderDialog::Private::checkedHeaders() const {
	const auto names = checkedNames();
	QList<FetchApiHeader> result;
	for (const auto& name : names) {
		for (const auto& header : headers) {
			if (header.name.compare(name, Qt::CaseInsensitive) == 0) {
				result.append(header);
				break;
			}
		}
	}

	return result;
}

void FetchHeaderDialog::Private::setStatus(const QString& message, bool error) {
	if (!status) {
		return;
	}

	status->setText(message);
	status->setProperty("state", error
		? QStringLiteral("error") : QStringLiteral("success"));
	status->style()->unpolish(status);
	status->style()->polish(status);
	status->setVisible(!message.isEmpty());
}

void FetchHeaderDialog::Private::saveCustomHeader() {
	const auto name = nameEdit ? nameEdit->text().trimmed() : QString();
	if (name.isEmpty()) {
		setStatus(FetchHeaderDialog::tr("Укажите имя заголовка"), true);
		return;
	}

	FetchApiHeader header;
	header.name = name;
	header.value = valueEdit ? valueEdit->text() : QString();
	header.description = descriptionEdit ? descriptionEdit->text().trimmed() : QString();
	header.builtin = false;

	const bool saved = service && service->save(header);
	if (saved) {
		// База — источник истины: перечитываем список, чтобы увидеть
		// сохранённое значение.
		loadFromSource();
		setStatus(FetchHeaderDialog::tr("Заголовок «%1» сохранён").arg(name), false);
	}
	else {
		// Без базы заголовок всё равно пригоден для текущего запроса.
		bool replaced = false;
		for (auto& item : headers) {
			if (item.name.compare(name, Qt::CaseInsensitive) == 0) {
				item = header;
				replaced = true;
				break;
			}
		}

		if (!replaced) {
			headers.append(header);
		}

		if (service) {
			setStatus(FetchHeaderDialog::tr(
				"Не удалось сохранить в базу: %1").arg(service->lastError()), true);
		}
		else {
			setStatus(FetchHeaderDialog::tr(
				"База недоступна: заголовок добавлен только в этот запрос"), false);
		}
	}

	// Заголовок должен быть отмечен и прокручен к себе.
	reload();
	for (int row = 0; row < list->count(); row++) {
		auto* item = list->item(row);
		if (item->text().section(QLatin1Char(':'), 0, 0).trimmed()
				.compare(name, Qt::CaseInsensitive) == 0) {
			item->setCheckState(Qt::Checked);
			list->scrollToItem(item);
			break;
		}
	}
}

FetchHeaderDialog::FetchHeaderDialog(FetchApiHeadersService* service, QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>(this)) {
	d->service = service;
	d->setupUi();
	d->loadFromSource();
	d->reload();
}

FetchHeaderDialog::~FetchHeaderDialog() = default;

QList<FetchApiHeader> FetchHeaderDialog::selectedHeaders() const {
	return d->checkedHeaders();
}
