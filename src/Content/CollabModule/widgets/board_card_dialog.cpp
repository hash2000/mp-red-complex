#include "Content/CollabModule/widgets/board_card_dialog.h"
#include "Libs/BaseWidgets/properties/tab_color_editor.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>

namespace {

constexpr int kTypeRole = Qt::UserRole + 1;

struct TypeInfo {
	BoardCardDialog::CardType type;
	QString glyph;
	QString title;
	QString description;
};

const QList<TypeInfo>& typeInfos() {
	static const QList<TypeInfo> infos = {
		{ BoardCardDialog::CardType::TextCard, QStringLiteral("🗒"),
			QStringLiteral("Простая карточка"),
			QStringLiteral("Прямоугольная карточка с текстом, выравниванием, "
				"шрифтом и фоном. Масштабируется с сохранением пропорций.") },
		{ BoardCardDialog::CardType::HeaderCard, QStringLiteral("🏷"),
			QStringLiteral("Карточка-заголовок"),
			QStringLiteral("Карточка с названием и кнопкой «контент». Высота "
				"фиксирована, ширина меняется; контент открывается в редакторе "
				"буфера (markdown, JSON, XML и другой текст).") },
		{ BoardCardDialog::CardType::Line, QStringLiteral("📏"),
			QStringLiteral("Линия"),
			QStringLiteral("Линия на доске. Её можно перемещать и менять "
				"z-порядок; соединения карточек создаются за ручки обводки.") },
	};
	return infos;
}

QString typeName(BoardCardDialog::CardType type) {
	for (const auto& info : typeInfos()) {
		if (info.type == type) {
			return info.title;
		}
	}
	return {};
}

} // namespace

struct BoardCardDialog::Private {
	BoardCardDialog* q = nullptr;
	QListWidget* types = nullptr;
	QLabel* typeTitle = nullptr;
	QLabel* typeDescription = nullptr;
	QLabel* contentLabel = nullptr;
	QPlainTextEdit* content = nullptr;
	QLabel* titleLabel = nullptr;
	QLineEdit* title = nullptr;
	QLineEdit* caption = nullptr;
	QLabel* captionLabel = nullptr;
	QComboBox* captionPlacement = nullptr;
	QLabel* captionPlacementLabel = nullptr;
	TabColorEditor* background = nullptr;
	QLabel* backgroundLabel = nullptr;
	QSpinBox* lineLength = nullptr;
	QWidget* lineLengthRow = nullptr;
	QFormLayout* form = nullptr;

	CardType currentType = CardType::TextCard;
	void updateType();
	void acceptIfValid();
};

void BoardCardDialog::Private::updateType() {
	const bool line = currentType == CardType::Line;
	const bool header = currentType == CardType::HeaderCard;
	const bool card = !line;

	if (contentLabel) {
		contentLabel->setText(BoardCardDialog::tr("Текст:"));
	}
	if (content) {
		content->setPlaceholderText(
			BoardCardDialog::tr("Введите текст карточки"));
	}
	if (form) {
		if (content) {
			form->setRowVisible(content, !line && !header);
		}
		if (title) {
			form->setRowVisible(title, header);
		}
		if (caption) {
			form->setRowVisible(caption, !line && !header);
		}
		if (captionPlacement) {
			form->setRowVisible(captionPlacement, !line && !header);
		}
		if (background) {
			form->setRowVisible(background, card);
		}
		if (lineLengthRow) {
			form->setRowVisible(lineLengthRow, line);
		}
	}
	if (background) {
		background->setEnabled(card);
	}
	if (lineLength) {
		lineLength->setEnabled(line);
	}
	if (typeTitle) {
		typeTitle->setText(BoardCardDialog::title(currentType));
	}
	if (typeDescription) {
		for (const auto& info : typeInfos()) {
			if (info.type == currentType) {
				typeDescription->setText(info.description);
				break;
			}
		}
	}
}

void BoardCardDialog::Private::acceptIfValid() {
	if (q) {
		q->accept();
	}
}

BoardCardDialog::BoardCardDialog(QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	setObjectName(QStringLiteral("BoardCardDialog"));
	setWindowTitle(tr("Новая карточка"));
	resize(760, 480);
	setSizeGripEnabled(true);

	auto* root = new QVBoxLayout(this);
	root->setContentsMargins(10, 10, 10, 10);
	root->setSpacing(8);

	auto* splitter = new QSplitter(Qt::Horizontal, this);
	splitter->setChildrenCollapsible(false);

	auto* left = new QWidget(splitter);
	auto* leftLayout = new QVBoxLayout(left);
	leftLayout->setContentsMargins(0, 0, 0, 0);
	leftLayout->setSpacing(6);

	auto* hint = new QLabel(tr("Что создать"), left);
	hint->setObjectName(QStringLiteral("BoardCardDialogHint"));
	leftLayout->addWidget(hint);

	d->types = new QListWidget(left);
	d->types->setObjectName(QStringLiteral("BoardCardDialogTypes"));
	d->types->setAlternatingRowColors(true);
	d->types->setUniformItemSizes(true);
	for (const auto& info : typeInfos()) {
		auto* item = new QListWidgetItem(
			QStringLiteral("%1  %2").arg(info.glyph, info.title), d->types);
		item->setData(kTypeRole, static_cast<int>(info.type));
		item->setToolTip(info.description);
	}
	d->types->setCurrentRow(0);
	leftLayout->addWidget(d->types, 1);

	auto* right = new QWidget(splitter);
	auto* rightLayout = new QVBoxLayout(right);
	rightLayout->setContentsMargins(0, 0, 0, 0);
	rightLayout->setSpacing(8);

	auto* infoGroup = new QGroupBox(tr("Тип карточки"), right);
	auto* infoLayout = new QVBoxLayout(infoGroup);
	d->typeTitle = new QLabel(infoGroup);
	d->typeTitle->setObjectName(QStringLiteral("BoardCardDialogTypeTitle"));
	QFont titleFont = d->typeTitle->font();
	titleFont.setBold(true);
	d->typeTitle->setFont(titleFont);
	d->typeDescription = new QLabel(infoGroup);
	d->typeDescription->setObjectName(
		QStringLiteral("BoardCardDialogTypeDescription"));
	d->typeDescription->setWordWrap(true);
	infoLayout->addWidget(d->typeTitle);
	infoLayout->addWidget(d->typeDescription);
	rightLayout->addWidget(infoGroup);

	auto* paramsGroup = new QGroupBox(tr("Параметры"), right);
	d->form = new QFormLayout(paramsGroup);
	d->form->setLabelAlignment(Qt::AlignRight);

	d->contentLabel = new QLabel(tr("Текст:"), paramsGroup);
	d->content = new QPlainTextEdit(paramsGroup);
	d->content->setObjectName(QStringLiteral("BoardCardDialogContent"));
	d->content->setMinimumHeight(100);
	d->form->addRow(d->contentLabel, d->content);

	d->titleLabel = new QLabel(tr("Заголовок:"), paramsGroup);
	d->title = new QLineEdit(paramsGroup);
	d->title->setObjectName(QStringLiteral("BoardCardDialogTitle"));
	d->title->setPlaceholderText(tr("Название карточки"));
	d->form->addRow(d->titleLabel, d->title);

	d->caption = new QLineEdit(paramsGroup);
	d->caption->setObjectName(QStringLiteral("BoardCardDialogCaption"));
	d->caption->setPlaceholderText(tr("Подпись на карточке или рядом с ней"));
	d->captionLabel = new QLabel(tr("Подпись:"), paramsGroup);
	d->form->addRow(d->captionLabel, d->caption);

	d->captionPlacement = new QComboBox(paramsGroup);
	d->captionPlacement->setObjectName(
		QStringLiteral("BoardCardDialogCaptionPlacement"));
	d->captionPlacement->addItem(tr("Внутри карточки"),
		static_cast<int>(BoardCaptionPlacement::Inside));
	d->captionPlacement->addItem(tr("Сверху"),
		static_cast<int>(BoardCaptionPlacement::Above));
	d->captionPlacement->addItem(tr("Снизу"),
		static_cast<int>(BoardCaptionPlacement::Below));
	d->captionPlacement->setCurrentIndex(2);
	d->captionPlacementLabel = new QLabel(tr("Положение подписи:"), paramsGroup);
	d->form->addRow(d->captionPlacementLabel, d->captionPlacement);

	d->background = new TabColorEditor(paramsGroup);
	d->background->setObjectName(QStringLiteral("BoardCardDialogBackground"));
	d->background->setDialogTitle(tr("Фон карточки"));
	d->background->setColor(QColor());
	d->backgroundLabel = new QLabel(tr("Фон:"), paramsGroup);
	d->form->addRow(d->backgroundLabel, d->background);

	d->lineLength = new QSpinBox(paramsGroup);
	d->lineLength->setObjectName(QStringLiteral("BoardCardDialogLineLength"));
	d->lineLength->setRange(40, 4000);
	d->lineLength->setSingleStep(20);
	d->lineLength->setValue(180);
	d->lineLength->setSuffix(tr(" px"));
	d->lineLengthRow = new QWidget(paramsGroup);
	auto* lineRow = new QHBoxLayout(d->lineLengthRow);
	lineRow->setContentsMargins(0, 0, 0, 0);
	lineRow->addWidget(d->lineLength);
	lineRow->addStretch(1);
	d->form->addRow(tr("Длина линии:"), d->lineLengthRow);

	rightLayout->addWidget(paramsGroup);
	rightLayout->addStretch(1);

	splitter->addWidget(left);
	splitter->addWidget(right);
	splitter->setStretchFactor(0, 1);
	splitter->setStretchFactor(1, 2);
	root->addWidget(splitter, 1);

	auto* buttons = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	buttons->setObjectName(QStringLiteral("BoardCardDialogButtons"));
	root->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, this,
		[this] { d->acceptIfValid(); });
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(d->types, &QListWidget::currentRowChanged, this, [this](int row) {
		const auto* item = d->types->item(row);
		if (!item) {
			return;
		}
		d->currentType = static_cast<CardType>(item->data(kTypeRole).toInt());
		d->updateType();
	});
	d->updateType();
}

BoardCardDialog::~BoardCardDialog() = default;

BoardCardDialog::Result BoardCardDialog::result() const {
	Result result;
	result.type = d->currentType;
	if (d->content) {
		result.text = d->content->toPlainText();
	}
	if (d->title) {
		result.title = d->title->text().trimmed();
	}
	if (d->caption) {
		result.caption = d->caption->text().trimmed();
	}
	if (d->captionPlacement) {
		result.captionPlacement = static_cast<BoardCaptionPlacement>(
			d->captionPlacement->currentData().toInt());
	}
	if (d->background) {
		result.background = d->background->color();
	}
	if (d->lineLength) {
		result.lineLength = d->lineLength->value();
	}
	return result;
}

QString BoardCardDialog::glyph(CardType type) {
	for (const auto& info : typeInfos()) {
		if (info.type == type) {
			return info.glyph;
		}
	}
	return QStringLiteral("🗒");
}

QString BoardCardDialog::title(CardType type) {
	return typeName(type);
}
