#include "Content/CollabModule/documents/collab_text_document.h"
#include "Content/CollabModule/services/collab_service.h"
#include "Content/CollabModule/widgets/collab_text_widget.h"

#include <QVBoxLayout>

struct CollabTextDocument::Private {
	CollabTextWidget* widget = nullptr;
};

CollabTextDocument::CollabTextDocument(CollabService* service, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->widget = new CollabTextWidget(service, this);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);
}

CollabTextDocument::~CollabTextDocument() = default;

CollabTextWidget* CollabTextDocument::widget() const {
	return d->widget;
}

void CollabTextDocument::refresh() {
	if (d->widget) {
		d->widget->refreshFromModel();
	}
}

void CollabTextDocument::onContextAttached() {
	setVariable(QStringLiteral("location"), QStringLiteral("collab:text"));
}
