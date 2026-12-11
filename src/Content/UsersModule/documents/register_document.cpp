#include "Content/UsersModule/documents/register_document.h"
#include "Content/UsersModule/widgets/register_widget.h"

#include <QVBoxLayout>

struct RegisterDocument::Private {
	RegisterWidget* widget = nullptr;
};

RegisterDocument::RegisterDocument(UsersRegistryService* usersRegistryService,
	QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->widget = new RegisterWidget(usersRegistryService, this);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);

	setTitle(QStringLiteral("Регистрация"));
	setRestorable(false);
	setModified(false);

	connect(d->widget, &RegisterWidget::registerSuccess, this, [this] {
		setTitle(QStringLiteral("Регистрация завершена"));
	});
	connect(d->widget, &RegisterWidget::cancelRequested, this, [this] {
		d->widget->resetForm();
	});
}

RegisterDocument::~RegisterDocument() = default;

RegisterWidget* RegisterDocument::widget() const {
	return d->widget;
}

void RegisterDocument::refresh() {
	// Форму не сбрасываем: обновление панели не должно стирать seed-фразу.
}

void RegisterDocument::onContextAttached() {
	setVariable(QStringLiteral("location"), QStringLiteral("auth:register"));
}
