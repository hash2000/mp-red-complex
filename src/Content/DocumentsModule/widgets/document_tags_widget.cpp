#include "Content/DocumentsModule/widgets/document_tags_widget.h"
#include "Libs/EngineAbstractions/scripting/documents/i_document_tags.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace {

QString tagListText(const QStringList& tags) {
	return tags.join(QStringLiteral(", "));
}

} // namespace

DocumentTagsWidget::DocumentTagsWidget(QWidget* parent)
	: QWidget(parent) {
	setObjectName(QStringLiteral("DocumentTagsWidget"));

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(12, 12, 12, 12);
	layout->setSpacing(8);

	auto* form = new QFormLayout();
	form->setLabelAlignment(Qt::AlignRight);

	_classCombo = new QComboBox(this);
	_classCombo->setObjectName(QStringLiteral("DocumentTagsClass"));
	_classCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

	_tagsEdit = new QLineEdit(this);
	_tagsEdit->setObjectName(QStringLiteral("DocumentTagsEdit"));
	_tagsEdit->setPlaceholderText(QStringLiteral("buffer-editor, editor, text-editor"));

	form->addRow(tr("Класс документа:"), _classCombo);
	form->addRow(tr("Теги:"), _tagsEdit);
	layout->addLayout(form);

	_hint = new QLabel(tr("Теги разделяются запятой или пробелом. "
		"Тег buffer-editor помечает документы, умеющие править буфер данных: "
		"их предлагает fetch-api при редактировании тела запроса."), this);
	_hint->setWordWrap(true);
	_hint->setObjectName(QStringLiteral("DocumentTagsHint"));
	layout->addWidget(_hint);

	auto* buttons = new QHBoxLayout();
	buttons->setContentsMargins(0, 0, 0, 0);
	buttons->setSpacing(6);

	auto* reloadButton = new QPushButton(tr("Перечитать"), this);
	reloadButton->setObjectName(QStringLiteral("DocumentTagsReload"));
	auto* saveButton = new QPushButton(tr("Сохранить"), this);
	saveButton->setObjectName(QStringLiteral("DocumentTagsSave"));
	buttons->addWidget(reloadButton);
	buttons->addWidget(saveButton);
	buttons->addStretch(1);
	layout->addLayout(buttons);

	_status = new QLabel(this);
	_status->setObjectName(QStringLiteral("DocumentTagsStatus"));
	_status->setWordWrap(true);
	layout->addWidget(_status);
	layout->addStretch(1);

	connect(_classCombo, &QComboBox::currentIndexChanged, this, [this](int) {
		if (_updating) {
			return;
		}
		reload();
		emit classChanged(selectedClass());
	});
	connect(_tagsEdit, &QLineEdit::textEdited, this, [this](const QString&) {
		if (!_updating) {
			emit changed();
		}
	});
	connect(reloadButton, &QPushButton::clicked, this, [this] {
		reload();
	});
	connect(saveButton, &QPushButton::clicked, this, [this] {
		emit saveRequested();
	});

	updateActions();
}

DocumentTagsWidget::~DocumentTagsWidget() = default;

void DocumentTagsWidget::setTagsService(IDocumentTags* service) {
	_service = service;
	reload();
}

void DocumentTagsWidget::setDocumentTypes(
	const QList<QPair<QString, QString>>& types) {
	const auto current = selectedClass();
	{
		const QSignalBlocker blocker(_classCombo);
		_classCombo->clear();
		for (const auto& [className, xtype] : types) {
			_classCombo->addItem(QStringLiteral("%1 (%2)").arg(className, xtype),
				className);
		}
	}

	if (!current.isEmpty()) {
		selectClass(current);
	}
	else if (_classCombo->count() > 0) {
		selectClass(QString());
	}

	updateActions();
}

void DocumentTagsWidget::selectClass(const QString& className) {
	if (_classCombo->count() == 0) {
		return;
	}

	int index = className.isEmpty()
		? 0 : _classCombo->findData(className);
	if (index < 0) {
		index = 0;
	}

	{
		const QSignalBlocker blocker(_classCombo);
		_classCombo->setCurrentIndex(index);
	}
	reload();
}

QString DocumentTagsWidget::selectedClass() const {
	return _classCombo ? _classCombo->currentData().toString() : QString();
}

void DocumentTagsWidget::reload() {
	_loadedTags.clear();
	{
		const QSignalBlocker blocker(_tagsEdit);
		_tagsEdit->clear();
	}

	const auto className = selectedClass();
	if (_service && !className.isEmpty()) {
		_loadedTags = _service->tagsForClass(className);
		{
			const QSignalBlocker blocker(_tagsEdit);
			_tagsEdit->setText(tagListText(_loadedTags));
		}
	}

	_status->setText(className.isEmpty()
		? tr("Нет зарегистрированных документов")
		: tr("Тегов: %1").arg(_loadedTags.size()));
}

QStringList DocumentTagsWidget::parsedTags() const {
	QStringList result;
	const auto parts = _tagsEdit->text().split(
		QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
	for (const auto& raw : parts) {
		const auto tag = raw.trimmed().toLower();
		if (!tag.isEmpty() && !result.contains(tag)) {
			result.append(tag);
		}
	}

	return result;
}

bool DocumentTagsWidget::save(QString* error) {
	if (!_service) {
		if (error) {
			*error = tr("Сервис тегов недоступен");
		}
		_status->setText(tr("Сервис тегов недоступен"));
		return false;
	}

	const auto className = selectedClass();
	if (className.isEmpty()) {
		if (error) {
			*error = tr("Не выбран класс документа");
		}
		_status->setText(tr("Не выбран класс документа"));
		return false;
	}

	QString serviceError;
	if (!_service->setTagsForClass(className, parsedTags(), &serviceError)) {
		if (error) {
			*error = serviceError;
		}
		_status->setText(serviceError);
		return false;
	}

	_loadedTags = _service->tagsForClass(className);
	{
		const QSignalBlocker blocker(_tagsEdit);
		_tagsEdit->setText(tagListText(_loadedTags));
	}
	_status->setText(tr("Сохранено: %1").arg(tagListText(_loadedTags)));
	return true;
}

QString DocumentTagsWidget::statusText() const {
	return _status ? _status->text() : QString();
}

void DocumentTagsWidget::updateActions() {
	const bool enabled = _service && _classCombo->count() > 0
		&& !selectedClass().isEmpty();
	_tagsEdit->setEnabled(enabled);
}
