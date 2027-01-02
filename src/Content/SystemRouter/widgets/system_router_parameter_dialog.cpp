#include "Content/SystemRouter/widgets/system_router_parameter_dialog.h"
#include "Content/SystemRouter/models/system_router_mime.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/properties/property_descriptor_dialog.h"
#include "Libs/BaseWidgets/properties/property_mime.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

namespace {

/// Служебные mime-типы маршрутизатора не определяют вид значения.
QStringList ignoredValueMimeTypes() {
	return {
		QString::fromLatin1(SystemRouterMime::kCommand),
		QString::fromLatin1(SystemRouterMime::kCommandParameter)
	};
}

QString mimeTypesText(const QStringList& mimeTypes) {
	return mimeTypes.isEmpty()
		? SystemRouterParameterDialog::tr("не заданы")
		: mimeTypes.join(QStringLiteral(", "));
}

} // namespace

class SystemRouterParameterDialog::Private {
public:
	explicit Private(SystemRouterParameterDialog* parent)
		: q(parent) {
	}

	SystemRouterParameterDialog* q;
	Mode mode = Mode::Add;
	QStringList mimeTypes;
	QStringList suggestedMimeTypes;
	std::function<bool(const QString&)> nameValidator;
	const LanguageService* languages = nullptr;
	/// Ширина табуляции значения: системный параметр documents.text.tab.spaces.
	int tabSpaces = SystemOptions::kDocumentsTextTabSpacesDefault;

	QLineEdit* nameEdit = nullptr;
	QLabel* mimeTypesLabel = nullptr;
	QToolButton* mimeButton = nullptr;
	PagedTextEditor* valueEditor = nullptr;
	QLabel* error = nullptr;
	QDialogButtonBox* buttons = nullptr;

	void setupUi();
	void editMimeTypes();
	void updateValueLanguage();
	void showError(const QString& message);
};

void SystemRouterParameterDialog::Private::setupUi() {
	q->setObjectName(QStringLiteral("SystemRouterParameterDialog"));
	q->resize(760, 560);

	auto* layout = new QVBoxLayout(q);

	auto* form = new QFormLayout;
	form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

	nameEdit = new QLineEdit(q);
	nameEdit->setObjectName(QStringLiteral("SystemRouterParameterName"));
	nameEdit->setPlaceholderText(SystemRouterParameterDialog::tr("Имя параметра"));
	form->addRow(SystemRouterParameterDialog::tr("Имя:"), nameEdit);

	auto* mimeRow = new QWidget(q);
	auto* mimeLayout = new QHBoxLayout(mimeRow);
	mimeLayout->setContentsMargins(0, 0, 0, 0);
	mimeLayout->setSpacing(6);

	mimeTypesLabel = new QLabel(mimeRow);
	mimeTypesLabel->setObjectName(QStringLiteral("SystemRouterParameterMimeTypes"));
	mimeTypesLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	mimeTypesLabel->setWordWrap(true);

	mimeButton = new QToolButton(mimeRow);
	mimeButton->setObjectName(QStringLiteral("SystemRouterParameterMimeButton"));
	mimeButton->setText(SystemRouterParameterDialog::tr("Mime-типы…"));
	mimeButton->setToolTip(SystemRouterParameterDialog::tr("Изменить набор mime-типов"));

	mimeLayout->addWidget(mimeTypesLabel, 1);
	mimeLayout->addWidget(mimeButton, 0);
	form->addRow(SystemRouterParameterDialog::tr("Mime-типы:"), mimeRow);

	valueEditor = new PagedTextEditor(q);
	valueEditor->setObjectName(QStringLiteral("SystemRouterParameterValue"));
	valueEditor->setPlaceholderText(SystemRouterParameterDialog::tr("Значение параметра"));
	valueEditor->setLineNumbersVisible(false);
	// Значение правится как обычный текст: перенос строк включён всегда,
	// ширина табуляции — из системного параметра, как у просмотра узла.
	valueEditor->setWordWrap(true);
	valueEditor->setTabWidth(tabSpaces);
	form->addRow(SystemRouterParameterDialog::tr("Значение:"), valueEditor);

	layout->addLayout(form, 1);

	error = new QLabel(q);
	error->setObjectName(QStringLiteral("SystemRouterParameterError"));
	error->setWordWrap(true);
	error->hide();
	layout->addWidget(error);

	buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, q);
	layout->addWidget(buttons);

	QObject::connect(buttons, &QDialogButtonBox::accepted, q, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, q, &QDialog::reject);
	QObject::connect(mimeButton, &QToolButton::clicked, q, [this] {
		editMimeTypes();
	});

	updateValueLanguage();
}

void SystemRouterParameterDialog::Private::editMimeTypes() {
	// Набор mime-типов выбирается общим диалогом: он же предлагает служебные
	// пометки маршрутизатора и языки подсветки.
	const auto descriptor = PropertyDescriptorDialog::request(q,
		SystemRouterParameterDialog::tr("Mime-типы параметра"),
		nameEdit->text().trimmed(), mimeTypes, /*nameEditable*/ false,
		suggestedMimeTypes);
	if (!descriptor) {
		return;
	}

	mimeTypes = descriptor->mimeTypes;
	mimeTypesLabel->setText(mimeTypesText(mimeTypes));
	updateValueLanguage();
}

void SystemRouterParameterDialog::Private::updateValueLanguage() {
	if (!valueEditor) {
		return;
	}

	const auto primary = PropertyMime::primaryValueMimeType(mimeTypes,
		ignoredValueMimeTypes());
	if (!valueEditor->setContentType(primary)) {
		valueEditor->setHighlightingEnabled(false);
	}
}

void SystemRouterParameterDialog::Private::showError(const QString& message) {
	error->setText(message);
	error->setProperty("state", QStringLiteral("error"));
	error->style()->unpolish(error);
	error->style()->polish(error);
	error->show();
}

SystemRouterParameterDialog::SystemRouterParameterDialog(Mode mode, QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>(this)) {
	d->mode = mode;

	setWindowTitle(mode == Mode::Add
		? tr("Добавить параметр")
		: tr("Изменить параметр"));

	d->setupUi();

	// Кнопка подтверждения называет действие: «Добавить» или «Сохранить».
	if (auto* ok = d->buttons->button(QDialogButtonBox::Ok)) {
		ok->setText(mode == Mode::Add ? tr("Добавить") : tr("Сохранить"));
	}

	d->mimeTypesLabel->setText(mimeTypesText({}));
}

SystemRouterParameterDialog::~SystemRouterParameterDialog() = default;

QString SystemRouterParameterDialog::name() const {
	return d->nameEdit->text().trimmed();
}

void SystemRouterParameterDialog::setName(const QString& name) {
	d->nameEdit->setText(name);
}

QStringList SystemRouterParameterDialog::mimeTypes() const {
	return d->mimeTypes;
}

void SystemRouterParameterDialog::setMimeTypes(const QStringList& mimeTypes) {
	d->mimeTypes = mimeTypes;
	d->mimeTypesLabel->setText(mimeTypesText(mimeTypes));
	d->updateValueLanguage();
}

QString SystemRouterParameterDialog::value() const {
	return d->valueEditor->text();
}

void SystemRouterParameterDialog::setValue(const QString& text) {
	d->valueEditor->setText(text);
}

void SystemRouterParameterDialog::setSuggestedMimeTypes(const QStringList& mimeTypes) {
	d->suggestedMimeTypes = mimeTypes;
}

void SystemRouterParameterDialog::setNameValidator(
	std::function<bool(const QString&)> validator) {
	d->nameValidator = std::move(validator);
}

void SystemRouterParameterDialog::setLanguageService(const LanguageService* service) {
	d->languages = service;
	d->valueEditor->setLanguageService(service);
	d->updateValueLanguage();
}

const LanguageService* SystemRouterParameterDialog::languageService() const {
	return d->languages;
}

void SystemRouterParameterDialog::setTabSpaces(int spaces) {
	const int normalized = qMax(1, spaces);
	d->tabSpaces = normalized;
	// Редактор создаётся в setupUi с начальным значением: здесь меняется
	// ширина уже существующего редактора.
	if (d->valueEditor) {
		d->valueEditor->setTabWidth(normalized);
	}
}

int SystemRouterParameterDialog::tabSpaces() const {
	return d->tabSpaces;
}

void SystemRouterParameterDialog::accept() {
	const auto trimmed = d->nameEdit->text().trimmed();
	if (trimmed.isEmpty()) {
		d->showError(tr("Имя параметра не может быть пустым"));
		return;
	}

	if (d->nameValidator && !d->nameValidator(trimmed)) {
		d->showError(tr("Параметр с таким именем уже есть"));
		return;
	}

	QDialog::accept();
}
