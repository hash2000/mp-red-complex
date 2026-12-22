#include "Content/CollabModule/widgets/access_rules_editor.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/Collab/access/access_policy.h"
#include "Libs/Collab/access/document_rights.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QString jsonValueText(const QJsonValue& value) {
	if (value.isBool()) {
		return value.toBool() ? QStringLiteral("allow") : QStringLiteral("deny");
	}
	if (value.isArray()) {
		QStringList parts;
		for (const auto& entry : value.toArray()) {
			parts.append(entry.toString());
		}
		return parts.join(QStringLiteral(", "));
	}
	if (value.isDouble()) {
		return QString::number(value.toInteger());
	}
	return value.toString();
}

bool parseValue(const RightDeclaration& declaration, const QString& text,
	QJsonValue* value, QString* error) {
	const QString trimmed = text.trimmed();
	if (declaration.type == RightType::Bool) {
		const QString lower = trimmed.toLower();
		if (lower == QStringLiteral("allow") || lower == QStringLiteral("true")
			|| lower == QStringLiteral("1")) {
			*value = QJsonValue(true);
			return true;
		}
		if (lower == QStringLiteral("deny") || lower == QStringLiteral("false")
			|| lower == QStringLiteral("0")) {
			*value = QJsonValue(false);
			return true;
		}
		if (error) {
			*error = QStringLiteral("Ожидается allow или deny.");
		}
		return false;
	}
	if (declaration.type == RightType::Integer) {
		bool ok = false;
		const int number = trimmed.toInt(&ok);
		if (!ok) {
			if (error) {
				*error = QStringLiteral("Ожидается целое число.");
			}
			return false;
		}
		*value = QJsonValue(number);
		return true;
	}
	QJsonArray array;
	for (const auto& part : trimmed.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
		array.append(part.trimmed());
	}
	*value = array;
	return true;
}

} // namespace

class AccessRulesEditor::Private {
public:
	CollabHostService* host = nullptr;
	QString serviceId;
	QTableWidget* table = nullptr;
	QLineEdit* subjectEdit = nullptr;
	QLineEdit* scopeEdit = nullptr;
	QComboBox* keyCombo = nullptr;
	QLineEdit* valueEdit = nullptr;
	QLabel* hintLabel = nullptr;
	QVector<AccessRule> rules;
	QVector<RightDeclaration> declarations;
};

AccessRulesEditor::AccessRulesEditor(CollabHostService* host,
	const QString& serviceId, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->serviceId = serviceId;

	d->table = new QTableWidget(0, 4, this);
	d->table->setHorizontalHeaderLabels({ QStringLiteral("Субъект"),
		QStringLiteral("Область"), QStringLiteral("Ключ"), QStringLiteral("Значение") });
	d->table->setSelectionBehavior(QAbstractItemView::SelectRows);
	d->table->setSelectionMode(QAbstractItemView::SingleSelection);
	d->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d->table->horizontalHeader()->setStretchLastSection(true);

	d->subjectEdit = new QLineEdit(QStringLiteral("all"), this);
	d->subjectEdit->setPlaceholderText(QStringLiteral("all или user:<hash>"));
	d->scopeEdit = new QLineEdit(QStringLiteral("service"), this);
	d->scopeEdit->setPlaceholderText(QStringLiteral("service, docclass:…, doc:…, item:…"));
	d->keyCombo = new QComboBox(this);
	d->valueEdit = new QLineEdit(this);
	d->hintLabel = new QLabel(this);
	d->hintLabel->setWordWrap(true);

	auto* form = new QFormLayout();
	form->addRow(QStringLiteral("Субъект"), d->subjectEdit);
	form->addRow(QStringLiteral("Область"), d->scopeEdit);
	form->addRow(QStringLiteral("Ключ"), d->keyCombo);
	form->addRow(QStringLiteral("Значение"), d->valueEdit);
	form->addRow(QString(), d->hintLabel);

	auto* addButton = new QPushButton(QStringLiteral("Добавить / заменить"), this);
	auto* removeButton = new QPushButton(QStringLiteral("Удалить выбранное"), this);
	auto* buttons = new QHBoxLayout();
	buttons->addWidget(addButton);
	buttons->addWidget(removeButton);
	buttons->addStretch(1);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addLayout(form);
	layout->addLayout(buttons);
	layout->addWidget(d->table);

	connect(addButton, &QPushButton::clicked, this, &AccessRulesEditor::addRule);
	connect(removeButton, &QPushButton::clicked, this,
		&AccessRulesEditor::removeSelected);
	connect(d->keyCombo, &QComboBox::currentIndexChanged, this,
		[this](int) { updateValueHint(); });

	if (host) {
		connect(host, &CollabHostService::accessChanged, this,
			[this](const QString& service) {
				if (service == d->serviceId) {
					refresh();
				}
			});
		connect(host, &CollabHostService::servicesChanged, this,
			&AccessRulesEditor::refresh);
	}
	refresh();
}

AccessRulesEditor::~AccessRulesEditor() = default;

QString AccessRulesEditor::serviceId() const {
	return d->serviceId;
}

void AccessRulesEditor::updateValueHint() {
	const QString key = d->keyCombo->currentData().toString();
	for (const auto& declaration : d->declarations) {
		if (declaration.key != key) {
			continue;
		}
		QString hint = declaration.title;
		if (declaration.type == RightType::Bool) {
			hint += QStringLiteral(" — allow или deny");
		}
		else if (declaration.type == RightType::Integer) {
			hint += QStringLiteral(" — целое число");
		}
		else {
			hint += QStringLiteral(" — список через запятую");
		}
		if (declaration.itemScoped) {
			hint += QStringLiteral("; допустимо для item:<id>");
		}
		d->hintLabel->setText(hint);
		return;
	}
	d->hintLabel->clear();
}

void AccessRulesEditor::refresh() {
	if (!d->host) {
		return;
	}
	const QString previousKey = d->keyCombo->currentData().toString();
	d->declarations = d->host->accessDeclarations(d->serviceId);
	d->keyCombo->blockSignals(true);
	d->keyCombo->clear();
	for (const auto& declaration : d->declarations) {
		d->keyCombo->addItem(declaration.key, declaration.key);
	}
	const int keyIndex = d->keyCombo->findData(previousKey);
	if (keyIndex >= 0) {
		d->keyCombo->setCurrentIndex(keyIndex);
	}
	d->keyCombo->blockSignals(false);
	updateValueHint();

	const AccessPolicy policy = d->host->accessPolicy(d->serviceId);
	d->rules = policy.rules();
	d->table->setRowCount(d->rules.size());
	for (int row = 0; row < d->rules.size(); row++) {
		const auto& rule = d->rules.at(row);
		d->table->setItem(row, 0, new QTableWidgetItem(rule.subject));
		d->table->setItem(row, 1, new QTableWidgetItem(rule.scope));
		d->table->setItem(row, 2, new QTableWidgetItem(rule.key));
		d->table->setItem(row, 3, new QTableWidgetItem(jsonValueText(rule.value)));
	}
}

void AccessRulesEditor::addRule() {
	if (!d->host) {
		return;
	}
	const QString key = d->keyCombo->currentData().toString();
	const auto declaration = std::find_if(d->declarations.cbegin(),
		d->declarations.cend(),
		[&key](const RightDeclaration& entry) { return entry.key == key; });
	if (declaration == d->declarations.cend()) {
		emit statusMessage(QStringLiteral("Выберите право."), true);
		return;
	}
	QJsonValue value;
	QString parseError;
	if (!parseValue(*declaration, d->valueEdit->text(), &value, &parseError)) {
		emit statusMessage(QStringLiteral("Значение: %1").arg(parseError), true);
		return;
	}
	AccessRule rule;
	rule.subject = d->subjectEdit->text().trimmed();
	rule.scope = d->scopeEdit->text().trimmed();
	rule.key = key;
	rule.value = value;
	QString error;
	if (!d->host->setAccessRule(d->serviceId, rule, &error)) {
		emit statusMessage(QStringLiteral("Правило не сохранено: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Правило сохранено."), false);
	refresh();
}

void AccessRulesEditor::removeSelected() {
	if (!d->host) {
		return;
	}
	const int row = d->table->currentRow();
	if (row < 0 || row >= d->rules.size()) {
		emit statusMessage(QStringLiteral("Выберите правило."), true);
		return;
	}
	const AccessRule rule = d->rules.at(row);
	QString error;
	if (!d->host->removeAccessRule(d->serviceId, rule.subject, rule.scope,
		rule.key, &error)) {
		emit statusMessage(QStringLiteral("Правило не удалено: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Правило удалено."), false);
	refresh();
}
