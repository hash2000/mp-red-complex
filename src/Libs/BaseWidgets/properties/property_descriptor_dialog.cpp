#include "Libs/BaseWidgets/properties/property_descriptor_dialog.h"
#include "Libs/BaseWidgets/properties/property_mime.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QScrollBar>
#include <QToolButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace {

/// Добавляет mime-типы, которых ещё нет в списке (без учёта регистра).
void appendUnique(QStringList& target, const QStringList& values) {
	for (const auto& raw : values) {
		const auto mime = raw.trimmed();
		if (mime.isEmpty() || target.contains(mime, Qt::CaseInsensitive)) {
			continue;
		}

		target.append(mime);
	}
}

/// Алфавитный порядок mime-типов: регистр не важен, а при полном совпадении
/// имена сравниваются как есть, чтобы порядок оставался устойчивым.
bool mimeTypeLessThan(const QString& left, const QString& right) {
	const int result = QString::compare(left, right, Qt::CaseInsensitive);
	return result != 0 ? result < 0 : left < right;
}

} // namespace

class PropertyDescriptorDialog::Private {
public:
	explicit Private(PropertyDescriptorDialog* parent)
		: q(parent) {
	}

	PropertyDescriptorDialog* q;
	QStringList currentMimeTypes;
	QStringList additionalMimeTypes;
	std::function<bool(const QString&)> nameValidator;
	/// Все известные mime-типы: текущие, дополнительные, служебные,
	/// распространённые и введённые вручную. Порядок этого списка — порядок
	/// набора, который возвращает диалог: первый тип задаёт редактор значения.
	QStringList allMimeTypes;
	/// Отмеченные mime-типы (порядок не важен: вывод идёт по allMimeTypes).
	QStringList checkedTypes;
	/// Подстрока поиска по списку (сравнение без учёта регистра).
	QString filterText;
	/// Перестройка списка сама выставляет отметки: на это время сигнал
	/// itemChanged не должен считаться действием пользователя.
	bool updatingList = false;
	/// Пересортировка отложена до конца обработчика: перестроение списка
	/// прямо в setCheckState() сбивает обход строк вызывающей стороной.
	bool sortPending = false;

	QLineEdit* nameEdit = nullptr;
	QLineEdit* searchEdit = nullptr;
	QListWidget* mimeList = nullptr;
	QLineEdit* customEdit = nullptr;
	QToolButton* customAdd = nullptr;
	QPushButton* okButton = nullptr;

	void setupUi();
	/// Заново собрать список известных типов по текущему набору и отметить их.
	void resetMimeTypes();
	/// Перестроить строки списка: поиск, «выбранные сверху», алфавит.
	void rebuildMimeList();
	void scheduleSort();
	void scrollToMimeType(const QString& mimeType);
	void addCustomMime();
	void updateOk();
	/// Написание mime-типа, известное списку (без учёта регистра).
	QString matchedMimeType(const QString& mimeType) const;
};

void PropertyDescriptorDialog::Private::setupUi() {
	q->setObjectName(QStringLiteral("PropertyDescriptorDialog"));
	q->resize(420, 460);

	auto* layout = new QVBoxLayout(q);

	nameEdit = new QLineEdit(q);
	nameEdit->setObjectName(QStringLiteral("PropertyDescriptorName"));

	auto* form = new QFormLayout;
	form->addRow(PropertyDescriptorDialog::tr("Имя:"), nameEdit);
	layout->addLayout(form);

	auto* mimeGroup = new QGroupBox(PropertyDescriptorDialog::tr("Mime-типы"), q);
	auto* mimeLayout = new QVBoxLayout(mimeGroup);

	// Поиск по списку: фильтр по подстроке без учёта регистра. Отмеченные
	// типы фильтр не скрывает, чтобы выбор можно было снять при любом поиске.
	searchEdit = new QLineEdit(mimeGroup);
	searchEdit->setObjectName(QStringLiteral("PropertyDescriptorMimeSearch"));
	searchEdit->setPlaceholderText(PropertyDescriptorDialog::tr("Поиск mime-типа"));
	searchEdit->setClearButtonEnabled(true);

	mimeList = new QListWidget(mimeGroup);
	mimeList->setObjectName(QStringLiteral("PropertyDescriptorMimeList"));

	auto* customRow = new QHBoxLayout;
	customEdit = new QLineEdit(mimeGroup);
	customEdit->setObjectName(QStringLiteral("PropertyDescriptorCustomMime"));
	customEdit->setPlaceholderText(PropertyDescriptorDialog::tr("Другой mime-тип"));
	customAdd = new QToolButton(mimeGroup);
	customAdd->setObjectName(QStringLiteral("PropertyDescriptorAddMime"));
	customAdd->setText(QStringLiteral("+"));
	customAdd->setToolTip(PropertyDescriptorDialog::tr("Добавить mime-тип"));
	customRow->addWidget(customEdit, 1);
	customRow->addWidget(customAdd);

	mimeLayout->addWidget(searchEdit);
	mimeLayout->addWidget(mimeList, 1);
	mimeLayout->addLayout(customRow);
	layout->addWidget(mimeGroup, 1);

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, q);
	layout->addWidget(buttons);
	QObject::connect(buttons, &QDialogButtonBox::accepted, q, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, q, &QDialog::reject);
	okButton = buttons->button(QDialogButtonBox::Ok);

	QObject::connect(customAdd, &QToolButton::clicked, q, [this] {
		addCustomMime();
	});
	QObject::connect(customEdit, &QLineEdit::returnPressed, q, [this] {
		addCustomMime();
	});
	QObject::connect(searchEdit, &QLineEdit::textChanged, q, [this](const QString& text) {
		filterText = text.trimmed();
		rebuildMimeList();
	});
	QObject::connect(nameEdit, &QLineEdit::textChanged, q, [this](const QString&) {
		updateOk();
	});
	// Отметка строки меняется и из кода (вызывающая сторона выставляет
	// setCheckState): состояние выбора ведётся здесь, а порядок строк
	// обновляется отложенно.
	QObject::connect(mimeList, &QListWidget::itemChanged, q,
		[this](QListWidgetItem* item) {
			if (updatingList || !item) {
				return;
			}

			const auto mimeType = item->text().trimmed();
			if (item->checkState() == Qt::Checked) {
				if (!checkedTypes.contains(mimeType, Qt::CaseInsensitive)) {
					checkedTypes.append(mimeType);
				}
			}
			else {
				for (int index = checkedTypes.size() - 1; index >= 0; index--) {
					if (checkedTypes.at(index).compare(mimeType, Qt::CaseInsensitive) == 0) {
						checkedTypes.removeAt(index);
					}
				}
			}

			scheduleSort();
		});

	updateOk();
}

QString PropertyDescriptorDialog::Private::matchedMimeType(const QString& mimeType) const {
	const auto trimmed = mimeType.trimmed();
	if (trimmed.isEmpty()) {
		return QString();
	}

	for (const auto& candidate : allMimeTypes) {
		if (candidate.compare(trimmed, Qt::CaseInsensitive) == 0) {
			return candidate;
		}
	}

	return trimmed;
}

void PropertyDescriptorDialog::Private::resetMimeTypes() {
	allMimeTypes.clear();
	appendUnique(allMimeTypes, currentMimeTypes);
	appendUnique(allMimeTypes, additionalMimeTypes);
	// Служебные пометки общие для свойств и переменных контекста: они
	// не задают редактор, но должны быть доступны в обоих диалогах.
	appendUnique(allMimeTypes, {
		QString::fromLatin1(PropertyMimeType::kShared),
		QString::fromLatin1(PropertyMimeType::kContextVariable)
	});
	appendUnique(allMimeTypes, PropertyMime::commonMimeTypes());

	// Текущий набор отмечается целиком; порядок вывода берётся из
	// allMimeTypes, который начинается с текущих типов.
	checkedTypes.clear();
	for (const auto& raw : currentMimeTypes) {
		const auto mimeType = matchedMimeType(raw);
		if (!mimeType.isEmpty() && !checkedTypes.contains(mimeType, Qt::CaseInsensitive)) {
			checkedTypes.append(mimeType);
		}
	}

	rebuildMimeList();
}

void PropertyDescriptorDialog::Private::rebuildMimeList() {
	if (!mimeList) {
		return;
	}

	const int scrollPosition = mimeList->verticalScrollBar()->value();

	// Список пересобирается целиком: его строки — представление allMimeTypes
	// и checkedTypes, а отметки при перестройке не должны меняться.
	updatingList = true;
	mimeList->clear();

	QStringList checked;
	QStringList unchecked;
	for (const auto& mimeType : allMimeTypes) {
		const bool isChecked = checkedTypes.contains(mimeType, Qt::CaseInsensitive);
		// Отмеченный тип остаётся видимым при любом поиске: иначе фильтр
		// скрывал бы текущий выбор и его нельзя было бы снять.
		if (!isChecked && !filterText.isEmpty()
			&& !mimeType.contains(filterText, Qt::CaseInsensitive)) {
			continue;
		}

		(isChecked ? checked : unchecked).append(mimeType);
	}

	// Выбранные типы — всегда сверху; внутри групп — по имени.
	std::sort(checked.begin(), checked.end(), mimeTypeLessThan);
	std::sort(unchecked.begin(), unchecked.end(), mimeTypeLessThan);

	const auto addRow = [this](const QString& mimeType, bool isChecked) {
		auto* item = new QListWidgetItem(mimeType, mimeList);
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		item->setCheckState(isChecked ? Qt::Checked : Qt::Unchecked);
	};
	for (const auto& mimeType : checked) {
		addRow(mimeType, true);
	}
	for (const auto& mimeType : unchecked) {
		addRow(mimeType, false);
	}

	mimeList->verticalScrollBar()->setValue(scrollPosition);
	updatingList = false;
}

void PropertyDescriptorDialog::Private::scheduleSort() {
	if (sortPending) {
		return;
	}

	sortPending = true;
	// Отметку ставит и вызывающая сторона в цикле по строкам: перестроение
	// списка в том же вызове сбило бы её обход, поэтому порядок «выбранные
	// сверху» применяется после возврата в цикл событий.
	QTimer::singleShot(0, q, [this]() {
		sortPending = false;
		rebuildMimeList();
	});
}

void PropertyDescriptorDialog::Private::scrollToMimeType(const QString& mimeType) {
	if (!mimeList) {
		return;
	}

	for (int row = 0; row < mimeList->count(); row++) {
		auto* item = mimeList->item(row);
		if (item->text().compare(mimeType, Qt::CaseInsensitive) != 0) {
			continue;
		}

		mimeList->setCurrentItem(item);
		mimeList->scrollToItem(item);
		return;
	}
}

void PropertyDescriptorDialog::Private::addCustomMime() {
	const auto value = customEdit->text().trimmed();
	if (value.isEmpty()) {
		return;
	}

	// Введённый вручную тип становится частью списка и сразу отмечается:
	// введённое повторно лишь отмечает существующую строку.
	const auto known = matchedMimeType(value);
	const bool exists = allMimeTypes.contains(known, Qt::CaseInsensitive);
	if (!exists) {
		allMimeTypes.append(value);
	}

	const auto mimeType = exists ? known : value;
	if (!checkedTypes.contains(mimeType, Qt::CaseInsensitive)) {
		checkedTypes.append(mimeType);
	}

	customEdit->clear();
	rebuildMimeList();
	scrollToMimeType(mimeType);
}

void PropertyDescriptorDialog::Private::updateOk() {
	if (!okButton || !nameEdit) {
		return;
	}

	const auto name = nameEdit->text().trimmed();
	const bool nameValid = !name.isEmpty() && (!nameValidator || nameValidator(name));
	okButton->setEnabled(nameValid);
}

PropertyDescriptorDialog::PropertyDescriptorDialog(QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>(this)) {
	d->setupUi();
}

PropertyDescriptorDialog::~PropertyDescriptorDialog() = default;

void PropertyDescriptorDialog::setDialogTitle(const QString& title) {
	setWindowTitle(title);
}

void PropertyDescriptorDialog::setName(const QString& name) {
	d->nameEdit->setText(name);
}

QString PropertyDescriptorDialog::name() const {
	return d->nameEdit->text().trimmed();
}

void PropertyDescriptorDialog::setNameEditable(bool editable) {
	d->nameEdit->setEnabled(editable);
}

void PropertyDescriptorDialog::setMimeTypes(const QStringList& mimeTypes) {
	d->currentMimeTypes = mimeTypes;
	d->resetMimeTypes();
}

QStringList PropertyDescriptorDialog::mimeTypes() const {
	// Порядок набора (allMimeTypes), а не строк списка: первый тип задаёт
	// редактор значения, поэтому алфавитная сортировка списка его не меняет.
	QStringList result;
	for (const auto& mimeType : d->allMimeTypes) {
		if (d->checkedTypes.contains(mimeType, Qt::CaseInsensitive)) {
			result.append(mimeType);
		}
	}

	return result;
}

void PropertyDescriptorDialog::setAdditionalMimeTypes(const QStringList& mimeTypes) {
	d->additionalMimeTypes = mimeTypes;
	// Порядок набора прежний: дополнительные типы идут сразу за текущими,
	// затем служебные пометки и распространённые типы.
	d->resetMimeTypes();
}

void PropertyDescriptorDialog::setNameValidator(std::function<bool(const QString&)> validator) {
	d->nameValidator = std::move(validator);
	d->updateOk();
}

std::optional<PropertyDescriptor> PropertyDescriptorDialog::request(QWidget* parent,
	const QString& title, const QString& name, const QStringList& mimeTypes, bool nameEditable,
	const QStringList& additionalMimeTypes, std::function<bool(const QString&)> nameValidator) {
	PropertyDescriptorDialog dialog(parent);
	dialog.setDialogTitle(title);
	dialog.setName(name);
	dialog.setNameEditable(nameEditable);
	dialog.setMimeTypes(mimeTypes);
	dialog.setAdditionalMimeTypes(additionalMimeTypes);
	dialog.setNameValidator(std::move(nameValidator));

	if (nameEditable) {
		dialog.d->nameEdit->setFocus(Qt::OtherFocusReason);
		dialog.d->nameEdit->selectAll();
	}
	else {
		dialog.d->mimeList->setFocus(Qt::OtherFocusReason);
	}

	if (dialog.exec() != QDialog::Accepted) {
		return std::nullopt;
	}

	PropertyDescriptor descriptor;
	descriptor.name = dialog.name();
	if (descriptor.name.isEmpty()) {
		return std::nullopt;
	}

	descriptor.mimeTypes = dialog.mimeTypes();
	return descriptor;
}
