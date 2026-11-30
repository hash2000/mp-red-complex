#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"

#include <QAction>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QResizeEvent>
#include <QShowEvent>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

constexpr int kToggleSize = 20;
constexpr int kOverflowSize = 24;
constexpr int kRowSpacing = 6;

class UpdatingGuard {
public:
	explicit UpdatingGuard(bool& flag)
		: _flag(flag) {
		_flag = true;
	}

	~UpdatingGuard() {
		_flag = false;
	}

private:
	bool& _flag;
};

} // namespace

struct DocumentRibbon::Private {
	struct ButtonEntry {
		RibbonButton* button = nullptr;
		QWidget* group = nullptr;
	};

	QWidget* groups = nullptr;
	QToolButton* toggle = nullptr;
	QToolButton* overflow = nullptr;
	QList<ButtonEntry> buttons;
	QList<QWidget*> groupWidgets;

	bool collapsed = false;
	bool updatingOverflow = false;

	void updateToggle();
	bool groupHasVisibleButton(QWidget* group) const;
	bool hasHiddenButtons() const;
};

void DocumentRibbon::Private::updateToggle() {
	if (!toggle) {
		return;
	}

	toggle->setText(collapsed ? QStringLiteral("⌄") : QStringLiteral("⌃"));
	toggle->setToolTip(collapsed
		? DocumentRibbon::tr("Показать панель")
		: DocumentRibbon::tr("Скрыть панель"));
}

bool DocumentRibbon::Private::groupHasVisibleButton(QWidget* group) const {
	for (const auto& entry : buttons) {
		if (entry.group == group && entry.button && !entry.button->isHidden()) {
			return true;
		}
	}

	return false;
}

bool DocumentRibbon::Private::hasHiddenButtons() const {
	for (const auto& entry : buttons) {
		if (entry.button && entry.button->isHidden()) {
			return true;
		}
	}

	return false;
}

DocumentRibbon::DocumentRibbon(QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	setObjectName(QStringLiteral("DocumentRibbon"));
	setAttribute(Qt::WA_StyledBackground);
	// Лента не должна задавать минимальную ширину документу: при сужении
	// окна кнопки уходят в меню переполнения.
	setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	setMinimumWidth(0);

	auto* row = new QHBoxLayout(this);
	row->setContentsMargins(6, 4, 4, 4);
	row->setSpacing(kRowSpacing);

	d->groups = new QWidget(this);
	d->groups->setObjectName(QStringLiteral("RibbonGroups"));
	auto* groupsLayout = new QHBoxLayout(d->groups);
	groupsLayout->setContentsMargins(0, 0, 0, 0);
	groupsLayout->setSpacing(kRowSpacing);

	d->groups->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
	row->addWidget(d->groups, 0, Qt::AlignLeft | Qt::AlignTop);
	row->addStretch(1);

	// Меню скрытых кнопок: появляется, когда лента уже не вмещает действия.
	d->overflow = new QToolButton(this);
	d->overflow->setObjectName(QStringLiteral("RibbonOverflow"));
	d->overflow->setText(QStringLiteral("⋯"));
	d->overflow->setToolTip(tr("Скрытые кнопки"));
	d->overflow->setFocusPolicy(Qt::NoFocus);
	d->overflow->setAutoRaise(true);
	d->overflow->setFixedSize(kOverflowSize, kOverflowSize);
	d->overflow->hide();
	row->addWidget(d->overflow, 0, Qt::AlignRight | Qt::AlignTop);
	connect(d->overflow, &QToolButton::clicked, this, &DocumentRibbon::showOverflowMenu);

	// Небольшая кнопка в правом углу ленты: свернуть или показать её.
	d->toggle = new QToolButton(this);
	d->toggle->setObjectName(QStringLiteral("RibbonToggle"));
	d->toggle->setFixedSize(kToggleSize, kToggleSize);
	d->toggle->setCursor(Qt::PointingHandCursor);
	d->toggle->setFocusPolicy(Qt::NoFocus);
	connect(d->toggle, &QToolButton::clicked, this, [this] {
		setCollapsed(!d->collapsed);
	});
	row->addWidget(d->toggle, 0, Qt::AlignRight | Qt::AlignTop);

	d->updateToggle();
}

DocumentRibbon::~DocumentRibbon() = default;

QHBoxLayout* DocumentRibbon::addGroup(const QString& title) {
	if (!d->groups) {
		return nullptr;
	}

	auto* group = new QFrame(d->groups);
	group->setObjectName(QStringLiteral("RibbonGroup"));
	group->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);

	auto* layout = new QVBoxLayout(group);
	layout->setContentsMargins(6, 4, 6, 2);
	layout->setSpacing(2);

	auto* content = new QHBoxLayout;
	content->setContentsMargins(0, 0, 0, 0);
	content->setSpacing(4);

	auto* caption = new QLabel(title.toUpper(), group);
	caption->setObjectName(QStringLiteral("RibbonGroupCaption"));
	caption->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);

	layout->addLayout(content, 1);
	layout->addWidget(caption, 0, Qt::AlignHCenter);

	if (auto* groupsLayout = qobject_cast<QHBoxLayout*>(d->groups->layout())) {
		groupsLayout->addWidget(group);
	}

	d->groupWidgets.append(group);
	return content;
}

RibbonButton* DocumentRibbon::addButton(QHBoxLayout* group, const QString& label,
	const QString& tooltip, const QString& propertiesGroup) {
	if (!group || !group->parentWidget()) {
		return nullptr;
	}

	auto* button = new RibbonButton(label, tooltip, group->parentWidget());
	button->setPropertiesGroup(propertiesGroup);
	group->addWidget(button);
	d->buttons.append({ button, group->parentWidget() });

	connect(button, &RibbonButton::propertiesRequested, this,
		&DocumentRibbon::propertiesRequested);

	updateOverflow();
	return button;
}

void DocumentRibbon::setCollapsed(bool collapsed) {
	const bool changed = d->collapsed != collapsed;
	d->collapsed = collapsed;

	if (d->groups) {
		d->groups->setVisible(!collapsed);
	}
	if (d->overflow) {
		d->overflow->setVisible(!collapsed && d->hasHiddenButtons());
	}

	d->updateToggle();

	if (!collapsed) {
		updateOverflow();
	}

	if (changed) {
		emit collapsedChanged(collapsed);
	}
}

bool DocumentRibbon::isCollapsed() const {
	return d->collapsed;
}

void DocumentRibbon::resizeEvent(QResizeEvent* event) {
	QWidget::resizeEvent(event);
	updateOverflow();
}

void DocumentRibbon::showEvent(QShowEvent* event) {
	QWidget::showEvent(event);
	updateOverflow();
}

void DocumentRibbon::updateOverflow() {
	if (!d->groups || !d->overflow || !d->toggle || d->collapsed || d->updatingOverflow) {
		return;
	}

	UpdatingGuard guard(d->updatingOverflow);

	for (const auto& entry : d->buttons) {
		if (entry.button) {
			entry.button->setHidden(false);
		}
	}
	for (auto* group : d->groupWidgets) {
		if (group) {
			group->setHidden(false);
		}
	}
	d->overflow->hide();

	if (auto* groupsLayout = d->groups->layout()) {
		groupsLayout->invalidate();
		groupsLayout->activate();
	}

	const int margins = 6 + 4;
	const int reserved = d->toggle->width() + kOverflowSize + kRowSpacing * 3;
	const int available = qMax(0, width() - margins - reserved);
	if (d->groups->sizeHint().width() <= available) {
		return;
	}

	// Скрываем последние кнопки, пока лента не помещается. Группа без
	// видимых кнопок скрывается вместе с подписью.
	for (int index = d->buttons.size() - 1; index >= 0; index--) {
		auto& entry = d->buttons[index];
		if (!entry.button) {
			continue;
		}

		entry.button->hide();
		if (entry.group) {
			entry.group->setHidden(!d->groupHasVisibleButton(entry.group));
		}

		if (auto* groupsLayout = d->groups->layout()) {
			groupsLayout->invalidate();
			groupsLayout->activate();
		}

		if (d->groups->sizeHint().width() <= available) {
			break;
		}
	}

	if (d->hasHiddenButtons()) {
		d->overflow->show();
	}
}

void DocumentRibbon::showOverflowMenu() {
	QMenu menu(this);

	for (const auto& entry : d->buttons) {
		RibbonButton* button = entry.button;
		if (!button || !button->isHidden()) {
			continue;
		}

		auto text = button->toolTip().trimmed();
		if (!text.isEmpty()) {
			text = button->label() + QStringLiteral("  ") + text;
		}
		else {
			text = button->label();
		}

		auto* action = menu.addAction(text);
		action->setEnabled(button->isEnabled());
		if (button->isCheckable()) {
			action->setCheckable(true);
			action->setChecked(button->isChecked());
		}

		connect(action, &QAction::triggered, button, [button] {
			if (auto* main = button->mainButton()) {
				main->click();
			}
		});
	}

	if (menu.isEmpty()) {
		return;
	}

	menu.exec(d->overflow->mapToGlobal(QPoint(0, d->overflow->height())));
}
