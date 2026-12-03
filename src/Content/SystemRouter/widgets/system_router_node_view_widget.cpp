#include "Content/SystemRouter/widgets/system_router_node_view_widget.h"
#include "Content/SystemRouter/models/system_router_mime.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Libs/BaseWidgets/editor/highlights/highlighter.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/properties/property_mime.h"
#include "Libs/BaseWidgets/tree_view/tree_node_glyph.h"
#include "Libs/Engine/themes/reading_layout_theme.h"
#include "Libs/Engine/ui/glyph_tool_button.h"

#include <QAbstractTextDocumentLayout>
#include <QCheckBox>
#include <QClipboard>
#include <QColor>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPalette>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextDocument>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>

namespace {

constexpr const char* kCopyNameGlyph = "⧉";
constexpr const char* kCopyValueGlyph = "📋";
constexpr const char* kCollapseGlyph = "▾";
constexpr const char* kExpandGlyph = "▸";
constexpr const char* kRunGlyph = "▶";
/// Предел текста для показа в однострочном редакторе: полное значение
/// остаётся в параметре и копируется кнопкой. Многострочные блоки
/// показываются целиком.
constexpr int kMaxDisplayTextLength = 4000;
constexpr int kImagePreviewWidth = 320;
constexpr int kImagePreviewHeight = 240;

/// Служебные mime-типы маршрутизатора не определяют вид значения.
QStringList ignoredValueMimeTypes() {
	return {
		QString::fromLatin1(SystemRouterMime::kCommand),
		QString::fromLatin1(SystemRouterMime::kCommandParameter)
	};
}

bool hasMime(const QStringList& mimeTypes, const char* mimeType) {
	for (const auto& raw : mimeTypes) {
		if (raw.trimmed().compare(QLatin1String(mimeType), Qt::CaseInsensitive) == 0) {
			return true;
		}
	}

	return false;
}

QString truncateForDisplay(const QString& text) {
	if (text.size() <= kMaxDisplayTextLength) {
		return text;
	}

	return text.left(kMaxDisplayTextLength) + QStringLiteral("…");
}

/// Отображаемый текст значения: структуры и бинарные данные приводятся
/// к тексту так же, как их видит редактор свойств.
QString valueText(const QVariant& value, const QString& mimeType) {
	return truncateForDisplay(PropertyMime::normalizeValue(value, mimeType).toString());
}

/// Полный текст значения для многострочного блока: без обрезки по длине,
/// потому что блок растягивается по содержимому.
QString fullValueText(const QVariant& value, const QString& mimeType) {
	return PropertyMime::normalizeValue(value, mimeType).toString();
}

QString valueToClipboardText(const QVariant& value) {
	const auto type = value.metaType().id();
	if (type == QMetaType::QVariantMap || type == QMetaType::QVariantList) {
		return QString::fromUtf8(
			QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact));
	}
	if (type == QMetaType::QByteArray) {
		return QString::fromUtf8(value.toByteArray());
	}
	if (type == QMetaType::QColor) {
		return value.value<QColor>().name(QColor::HexArgb);
	}

	return value.toString();
}

/// Красиво отформатированный JSON для многострочного просмотра.
QString formattedJson(const QVariant& value) {
	const auto type = value.metaType().id();
	QJsonDocument document;
	if (type == QMetaType::QVariantMap) {
		document = QJsonDocument::fromVariant(value);
	}
	else if (type == QMetaType::QVariantList) {
		document = QJsonDocument::fromVariant(value);
	}
	else {
		QJsonParseError error;
		document = QJsonDocument::fromJson(value.toString().toUtf8(), &error);
		if (error.error != QJsonParseError::NoError) {
			return valueText(value, QString::fromLatin1(PropertyMimeType::kJson));
		}
	}

	return QString::fromUtf8(document.toJson(QJsonDocument::Indented));
}

/// Изображение из значения параметра: путь к файлу, data-URL или base64.
QPixmap pixmapForValue(const QVariant& value) {
	QPixmap pixmap;
	if (value.metaType().id() == QMetaType::QByteArray) {
		pixmap.loadFromData(value.toByteArray());
		return pixmap;
	}

	const auto text = value.toString().trimmed();
	if (text.isEmpty()) {
		return pixmap;
	}

	if (text.startsWith(QLatin1String("data:image/"), Qt::CaseInsensitive)) {
		const int comma = text.indexOf(QLatin1Char(','));
		if (comma > 0) {
			pixmap.loadFromData(QByteArray::fromBase64(text.mid(comma + 1).toLatin1()));
		}
		return pixmap;
	}

	if (QFileInfo::exists(text)) {
		pixmap.load(text);
		return pixmap;
	}

	// Сырые base64-данные изображения.
	pixmap.loadFromData(QByteArray::fromBase64(text.toLatin1()));
	return pixmap;
}

QStringList sortedPropertyNames(const TreeNodePtr& node) {
	QStringList names = node ? node->properties().keys() : QStringList();
	std::sort(names.begin(), names.end(), [](const QString& left, const QString& right) {
		return QString::localeAwareCompare(left, right) < 0;
	});
	return names;
}

/// Содержимое прокручиваемой области: колонка чтения ограниченной ширины,
/// центрированная по горизонтали.
///
/// QScrollArea растягивает содержимое на ширину viewport. Чтобы получить
/// колонку как на сайтах для чтения, отступы раскладки увеличиваются на
/// половину свободного места слева и справа. Вертикальная прокрутка при этом
/// остаётся у правого края QScrollArea, то есть за пределами колонки.
class ReadingContentWidget final : public QWidget {
public:
	explicit ReadingContentWidget(QWidget* parent = nullptr)
		: QWidget(parent) {
	}

	QVBoxLayout* columnLayout = nullptr;

	void setReadingMetrics(const QMargins& margins, int maxWidth) {
		contentMargins = margins;
		contentMaxWidth = qMax(1, maxWidth);
		updateMargins();
	}

protected:
	void resizeEvent(QResizeEvent* event) override {
		QWidget::resizeEvent(event);
		updateMargins();
	}

private:
	void updateMargins() {
		if (!columnLayout) {
			return;
		}

		// Остаток от деления на 2 отдаём правой стороне: колонка остаётся
		// ровно ограниченной максимальной ширины, а расхождение в центре —
		// не больше пикселя.
		const int freeSpace = width() - contentMaxWidth;
		const int leftSide = freeSpace > 0 ? freeSpace / 2 : 0;
		const int rightSide = freeSpace > 0 ? freeSpace - leftSide : 0;
		columnLayout->setContentsMargins(contentMargins.left() + leftSide,
			contentMargins.top(), contentMargins.right() + rightSide,
			contentMargins.bottom());
	}

	QMargins contentMargins = ReadingLayoutTheme::defaultContentMargins();
	int contentMaxWidth = ReadingLayoutTheme::defaultContentMaxWidth();
};

/// Растягивает многострочный редактор по высоте документа.
///
/// В просмотре узла текст параметра должен быть виден целиком: вертикальная
/// прокрутка у блока не нужна, высота растёт вместе с числом строк. Длинные
/// строки не переносятся — вместо переноса у редактора появляется
/// горизонтальная прокрутка.
class AutoHeightTextEditController final : public QObject {
public:
	explicit AutoHeightTextEditController(QPlainTextEdit* editor)
		: QObject(editor)
		, editor(editor) {
		editor->setLineWrapMode(QPlainTextEdit::NoWrap);
		editor->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		editor->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		editor->setTabChangesFocus(true);

		QObject::connect(editor->document()->documentLayout(),
			&QAbstractTextDocumentLayout::documentSizeChanged,
			this, &AutoHeightTextEditController::scheduleUpdate);
		QObject::connect(editor->horizontalScrollBar(), &QScrollBar::rangeChanged,
			this, &AutoHeightTextEditController::scheduleUpdate);
		QObject::connect(editor, &QPlainTextEdit::textChanged,
			this, &AutoHeightTextEditController::scheduleUpdate);
		editor->installEventFilter(this);

		updateHeight();
	}

protected:
	bool eventFilter(QObject* watched, QEvent* event) override {
		// Тема меняет шрифт после создания виджета: пересчитываем высоту,
		// когда стиль или шрифт применились.
		if (watched == editor
			&& (event->type() == QEvent::FontChange
				|| event->type() == QEvent::StyleChange
				|| event->type() == QEvent::Polish)) {
			scheduleUpdate();
		}

		return QObject::eventFilter(watched, event);
	}

private:
	void scheduleUpdate() {
		if (updateScheduled) {
			return;
		}

		updateScheduled = true;
		QTimer::singleShot(0, this, [this]() {
			updateScheduled = false;
			updateHeight();
		});
	}

	void updateHeight() {
		if (!editor) {
			return;
		}

		const int frame = 2 * editor->frameWidth();
		const int horizontal = editor->horizontalScrollBar()->isVisible()
			? editor->horizontalScrollBar()->sizeHint().height() : 0;
		const int content = contentHeight();
		const int minimum = editor->fontMetrics().height() + frame + 2;
		const int height = qMax(minimum, content + frame + 2 + horizontal);
		if (editor->height() != height) {
			editor->setFixedHeight(height);
		}
	}

	int contentHeight() const {
		const auto* document = editor->document();
		const auto* layout = document->documentLayout();

		// QPlainTextDocumentLayout раскладывает блоки лениво: size()
		// документа отражает только видимую часть. Сумма высот блоков даёт
		// полную высоту, в том числе для строк разного размера.
		qreal total = 0;
		for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
			total += layout->blockBoundingRect(block).height();
		}

		if (total <= 0) {
			total = document->blockCount() * editor->fontMetrics().lineSpacing();
		}

		return qCeil(total + 2 * document->documentMargin());
	}

	QPlainTextEdit* editor = nullptr;
	bool updateScheduled = false;
};

} // namespace

class SystemRouterNodeViewWidget::Private {
public:
	explicit Private(SystemRouterNodeViewWidget* parent)
		: q(parent) {
	}

	SystemRouterNodeViewWidget* q;
	SystemRouterService* service = nullptr;
	/// Сервис подсветки: по нему выбирается text-editor для mime-типов,
	/// которые он поддерживает. nullptr — значения показываются без подсветки.
	const LanguageService* languages = nullptr;
	QVariant nodeId;
	TreeNodePtr node;
	QStringList names;
	/// Отступы области чтения: документ передаёт значения из темы.
	QMargins contentMargins = ReadingLayoutTheme::defaultContentMargins();
	/// Предел ширины колонки чтения: документ передаёт значение из темы.
	int contentMaxWidth = ReadingLayoutTheme::defaultContentMaxWidth();

	QLabel* glyphLabel = nullptr;
	QLabel* nodeNameLabel = nullptr;
	QLabel* nodeIdLabel = nullptr;
	QToolButton* runCommandsButton = nullptr;
	QLabel* empty = nullptr;
	QLabel* status = nullptr;
	QTimer* statusTimer = nullptr;
	QScrollArea* scroll = nullptr;
	ReadingContentWidget* content = nullptr;
	QVBoxLayout* contentLayout = nullptr;
	QWidget* parameters = nullptr;
	QVBoxLayout* parametersLayout = nullptr;

	void setupUi();
	void loadNode();
	void rebuild();
	void clearParameters();
	void updateHeader();
	void applyReadingMetrics();
	void addParameter(const QString& name, const QStringList& mimeTypes);
	QWidget* createValueEditor(const QString& name, const QStringList& mimeTypes);
	QWidget* createCommandEditor(const QVariant& value, const QString& mimeType);
	QWidget* createImageEditor(const QVariant& value);
	QWidget* createColorEditor(const QVariant& value);
	QWidget* createBooleanEditor(bool value);
	QWidget* createTextEditor(const QString& text);
	QWidget* createTextBlock(const QString& text, const QString& mimeType);
	QWidget* createMultilineEditor(const QString& text);
	QWidget* createHighlightedEditor(const QString& text, const QString& mimeType);
	const HighlightLanguage* languageForMimeType(const QString& mimeType) const;
	bool canUseHighlightedEditor(const QString& text, const QString& mimeType) const;
	bool hasCommandProperties(const TreeNodePtr& node) const;
	QString propertyTooltip(const QStringList& mimeTypes) const;
	QString propertyClipboardText(const QString& name, const QStringList& mimeTypes) const;
	void copyToClipboard(const QString& text, const QString& message);
};

void SystemRouterNodeViewWidget::Private::setupUi() {
	auto* layout = new QVBoxLayout(q);
	// Корневая раскладка без отступов: вертикальная прокрутка должна стоять
	// у края документа, а не внутри области чтения.
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	scroll = new QScrollArea(q);
	scroll->setObjectName(QStringLiteral("SystemRouterNodeViewScroll"));
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

	content = new ReadingContentWidget(scroll);
	content->setObjectName(QStringLiteral("SystemRouterNodeViewContent"));
	contentLayout = new QVBoxLayout(content);
	content->columnLayout = contentLayout;
	contentLayout->setContentsMargins(0, 0, 0, 0);
	contentLayout->setSpacing(4);

	// Информация об узле: глиф, название и идентификатор в одной строке.
	// Отступы, цвета и размеры шрифтов задаёт тема (system-router.qss).
	auto* header = new QWidget(content);
	header->setObjectName(QStringLiteral("SystemRouterNodeViewHeader"));
	auto* headerLayout = new QVBoxLayout(header);
	headerLayout->setContentsMargins(0, 0, 0, 0);
	headerLayout->setSpacing(0);

	auto* titleRow = new QHBoxLayout();
	titleRow->setContentsMargins(0, 0, 0, 0);
	titleRow->setSpacing(6);

	glyphLabel = new QLabel(header);
	glyphLabel->setObjectName(QStringLiteral("SystemRouterNodeViewGlyph"));
	glyphLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	titleRow->addWidget(glyphLabel, 0, Qt::AlignVCenter);

	nodeNameLabel = new QLabel(header);
	nodeNameLabel->setObjectName(QStringLiteral("SystemRouterNodeViewNodeName"));
	nodeNameLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	nodeNameLabel->setWordWrap(true);
	titleRow->addWidget(nodeNameLabel, 0, Qt::AlignVCenter);

	nodeIdLabel = new QLabel(header);
	nodeIdLabel->setObjectName(QStringLiteral("SystemRouterNodeViewNodeId"));
	nodeIdLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	nodeIdLabel->setWordWrap(false);
	titleRow->addWidget(nodeIdLabel, 0, Qt::AlignVCenter);
	titleRow->addStretch(1);

	// Запуск команд узла: открывает тот же диалог, что раньше показывался
	// по двойному щелчку в дереве. Кнопка видна только у узлов с командами.
	runCommandsButton = new GlyphToolButton(QString::fromUtf8(kRunGlyph),
		SystemRouterNodeViewWidget::tr("Запустить команду…"), header);
	runCommandsButton->setObjectName(QStringLiteral("SystemRouterNodeViewRunCommands"));
	runCommandsButton->setVisible(false);
	QObject::connect(runCommandsButton, &QToolButton::clicked, q, [this]() {
		if (node) {
			emit q->runCommandsRequested(node);
		}
	});
	titleRow->addWidget(runCommandsButton, 0, Qt::AlignVCenter);

	headerLayout->addLayout(titleRow);
	contentLayout->addWidget(header);

	// Блоки параметров вынесены в отдельный контейнер: при обновлении узла
	// удаляются только они, заголовок остаётся на месте.
	parameters = new QWidget(content);
	parameters->setObjectName(QStringLiteral("SystemRouterNodeViewParameters"));
	parametersLayout = new QVBoxLayout(parameters);
	parametersLayout->setContentsMargins(0, 0, 0, 0);
	parametersLayout->setSpacing(6);
	contentLayout->addWidget(parameters);

	empty = new QLabel(SystemRouterNodeViewWidget::tr("У узла нет параметров"), content);
	empty->setObjectName(QStringLiteral("SystemRouterNodeViewEmpty"));
	empty->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	empty->setWordWrap(true);
	empty->hide();
	contentLayout->addWidget(empty);

	// Распорка забирает свободное место по вертикали: параметры остаются
	// компактными у верхнего края, а при большом количестве появляется
	// вертикальная прокрутка.
	contentLayout->addStretch(1);

	scroll->setWidget(content);
	layout->addWidget(scroll, 1);

	status = new QLabel(q);
	status->setObjectName(QStringLiteral("SystemRouterNodeViewStatus"));
	status->setWordWrap(true);
	status->hide();
	layout->addWidget(status);

	// Сообщение о копировании — кратковременная подсказка, а не состояние.
	statusTimer = new QTimer(q);
	statusTimer->setSingleShot(true);
	statusTimer->setInterval(3000);
	QObject::connect(statusTimer, &QTimer::timeout, status, &QLabel::hide);

	applyReadingMetrics();
}

void SystemRouterNodeViewWidget::Private::applyReadingMetrics() {
	if (content) {
		content->setReadingMetrics(contentMargins, contentMaxWidth);
	}
	if (status) {
		status->setContentsMargins(contentMargins.left(), 4, contentMargins.right(), 4);
	}
}

void SystemRouterNodeViewWidget::Private::loadNode() {
	node = nullptr;
	if (service && nodeId.isValid() && !nodeId.isNull()) {
		node = service->item(nodeId);
	}
}

void SystemRouterNodeViewWidget::Private::clearParameters() {
	while (QLayoutItem* item = parametersLayout->takeAt(0)) {
		if (auto* widget = item->widget()) {
			widget->hide();
			widget->setParent(nullptr);
			delete widget;
		}
		delete item;
	}
}

void SystemRouterNodeViewWidget::Private::updateHeader() {
	if (node) {
		glyphLabel->setText(TreeNodeGlyph::resolved(node));
		glyphLabel->setVisible(true);
		nodeNameLabel->setText(node->name());
		nodeIdLabel->setText(SystemRouterNodeViewWidget::tr("id: %1")
			.arg(node->id().toString()));
		nodeIdLabel->setVisible(true);
		runCommandsButton->setVisible(hasCommandProperties(node));
		return;
	}

	glyphLabel->clear();
	glyphLabel->setVisible(false);
	runCommandsButton->setVisible(false);
	nodeNameLabel->setText(nodeId.isValid() && !nodeId.isNull()
		? SystemRouterNodeViewWidget::tr("Узел не найден")
		: SystemRouterNodeViewWidget::tr("Узел не выбран"));
	nodeIdLabel->setText(nodeId.isValid() && !nodeId.isNull()
		? SystemRouterNodeViewWidget::tr("id: %1").arg(nodeId.toString())
		: QString());
	nodeIdLabel->setVisible(nodeId.isValid() && !nodeId.isNull());
}

void SystemRouterNodeViewWidget::Private::rebuild() {
	clearParameters();
	names.clear();
	updateHeader();

	if (node) {
		const auto propertyNames = sortedPropertyNames(node);
		for (const auto& name : propertyNames) {
			const auto mimeTypes = node->propertyMimeTypes(name);
			// Глиф узла — оформление, а не параметр; скрытые параметры
			// в просмотр не попадают вовсе.
			if (TreeNodeGlyph::isProperty(name) || PropertyMime::isHidden(mimeTypes)) {
				continue;
			}

			addParameter(name, mimeTypes);
			names.append(name);
		}
	}

	// Заголовок и список параметров прокручиваются вместе: вертикальная
	// прокрутка идёт вдоль края документа, как на странице для чтения.
	const bool hasParameters = !names.isEmpty();
	parameters->setVisible(hasParameters);
	empty->setVisible(!hasParameters);
	empty->setText(node
		? SystemRouterNodeViewWidget::tr("У узла нет параметров")
		: SystemRouterNodeViewWidget::tr("Параметры не загружены"));
}

void SystemRouterNodeViewWidget::Private::addParameter(const QString& name,
	const QStringList& mimeTypes) {
	// Параметр — блок: строка названия (h3) слева, справа кнопки копирования
	// и сворачивания, под ней виджет значения (h4). Оформление задаёт тема.
	auto* block = new QWidget(parameters);
	block->setObjectName(QStringLiteral("SystemRouterNodeViewParameter"));
	auto* blockLayout = new QVBoxLayout(block);
	blockLayout->setContentsMargins(0, 0, 0, 0);
	blockLayout->setSpacing(2);

	auto* titleRow = new QHBoxLayout();
	titleRow->setContentsMargins(0, 0, 0, 0);
	titleRow->setSpacing(2);

	auto* nameLabel = new QLabel(name, block);
	nameLabel->setObjectName(QStringLiteral("SystemRouterNodeViewParameterName"));
	nameLabel->setProperty("propertyName", name);
	nameLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	nameLabel->setToolTip(propertyTooltip(mimeTypes));
	titleRow->addWidget(nameLabel, 1, Qt::AlignVCenter);

	// Кнопки стоят справа, порядок: копировать имя, копировать значение,
	// свернуть. Кнопка сворачивания — крайняя справа.
	auto* buttonRow = new QHBoxLayout();
	buttonRow->setContentsMargins(0, 0, 0, 0);
	buttonRow->setSpacing(2);

	auto* copyName = new GlyphToolButton(QString::fromUtf8(kCopyNameGlyph),
		SystemRouterNodeViewWidget::tr("Копировать имя параметра"), block);
	copyName->setObjectName(QStringLiteral("SystemRouterNodeViewCopyName"));
	copyName->setProperty("propertyId", name);
	QObject::connect(copyName, &QToolButton::clicked, q, [this, name]() {
		copyToClipboard(name, SystemRouterNodeViewWidget::tr("Имя параметра скопировано: %1")
			.arg(name));
	});
	buttonRow->addWidget(copyName, 0, Qt::AlignVCenter);

	const bool secret = PropertyMime::isSecret(mimeTypes);
	auto* copyValue = new GlyphToolButton(QString::fromUtf8(kCopyValueGlyph),
		SystemRouterNodeViewWidget::tr("Копировать значение параметра"), block);
	copyValue->setObjectName(QStringLiteral("SystemRouterNodeViewCopyValue"));
	copyValue->setProperty("propertyId", name);
	copyValue->setEnabled(!secret);
	if (secret) {
		copyValue->setToolTip(SystemRouterNodeViewWidget::tr(
			"Значение секретного параметра недоступно"));
	}
	else {
		QObject::connect(copyValue, &QToolButton::clicked, q, [this, name, mimeTypes]() {
			copyToClipboard(propertyClipboardText(name, mimeTypes),
				SystemRouterNodeViewWidget::tr("Значение параметра скопировано: %1").arg(name));
		});
	}
	buttonRow->addWidget(copyValue, 0, Qt::AlignVCenter);

	auto* collapse = new GlyphToolButton(QString::fromUtf8(kCollapseGlyph),
		SystemRouterNodeViewWidget::tr("Свернуть значение"), block);
	collapse->setObjectName(QStringLiteral("SystemRouterNodeViewCollapse"));
	collapse->setProperty("propertyId", name);
	buttonRow->addWidget(collapse, 0, Qt::AlignVCenter);

	if (hasMime(mimeTypes, SystemRouterMime::kCommand)) {
		auto* run = new GlyphToolButton(QString::fromUtf8(kRunGlyph),
			SystemRouterNodeViewWidget::tr("Запустить команду"), block);
		run->setObjectName(QStringLiteral("SystemRouterNodeViewRunCommand"));
		run->setProperty("propertyId", name);
		QObject::connect(run, &QToolButton::clicked, q, [this, name]() {
			if (node) {
				emit q->runCommandRequested(node, name);
			}
		});
		buttonRow->addWidget(run, 0, Qt::AlignVCenter);
	}

	titleRow->addLayout(buttonRow);
	blockLayout->addLayout(titleRow);

	auto* valueEditor = createValueEditor(name, mimeTypes);
	valueEditor->setProperty("propertyId", name);

	// Состояние блока задаётся mime-типами параметра: по умолчанию параметр
	// развёрнут, `application/x-mp-collapsed` его сворачивает, а
	// `application/x-mp-expanded` разворачивает, даже если указаны оба.
	const auto applyExpanded = [collapse, valueEditor](bool expanded) {
		collapse->setProperty("expanded", expanded);
		valueEditor->setVisible(expanded);
		collapse->setText(QString::fromUtf8(expanded ? kCollapseGlyph : kExpandGlyph));
		collapse->setToolTip(expanded
			? SystemRouterNodeViewWidget::tr("Свернуть значение")
			: SystemRouterNodeViewWidget::tr("Развернуть значение"));
	};

	const bool expanded = !hasMime(mimeTypes, SystemRouterMime::kCollapsed)
		|| hasMime(mimeTypes, SystemRouterMime::kExpanded);
	applyExpanded(expanded);

	QObject::connect(collapse, &QToolButton::clicked, q, [collapse, applyExpanded]() {
		applyExpanded(!collapse->property("expanded").toBool());
	});
	blockLayout->addWidget(valueEditor);

	parametersLayout->addWidget(block);
}

QWidget* SystemRouterNodeViewWidget::Private::createValueEditor(const QString& name,
	const QStringList& mimeTypes) {
	const auto value = node ? node->properties().value(name) : QVariant();

	if (PropertyMime::isSecret(mimeTypes)) {
		auto* secret = new QLabel(SystemRouterNodeViewWidget::tr("•••••• (значение скрыто)"), content);
		secret->setObjectName(QStringLiteral("SystemRouterNodeViewSecret"));
		secret->setToolTip(SystemRouterNodeViewWidget::tr(
			"Параметр помечен как секретный: значение не показывается"));
		return secret;
	}

	const auto primary = PropertyMime::primaryValueMimeType(mimeTypes, ignoredValueMimeTypes());
	const auto mime = primary.trimmed().toLower();

	if (hasMime(mimeTypes, SystemRouterMime::kCommand)) {
		return createCommandEditor(value, primary);
	}

	if (mime.startsWith(QLatin1String("image/"))) {
		if (auto* image = createImageEditor(value)) {
			return image;
		}
	}

	if (mime == QLatin1String(PropertyMimeType::kJson)) {
		return createTextBlock(formattedJson(value), primary);
	}

	if (mime == QLatin1String(PropertyMimeType::kMultiline)
		|| mime == QLatin1String(PropertyMimeType::kXml)
		|| mime == QLatin1String("text/xml")
		|| mime == QLatin1String("text/x-ini")) {
		return createTextBlock(fullValueText(value, primary), primary);
	}

	if (mime == QLatin1String(PropertyMimeType::kBoolean)) {
		return createBooleanEditor(value.toBool());
	}

	if (mime == QLatin1String(PropertyMimeType::kColor)) {
		return createColorEditor(value);
	}

	const auto text = valueText(value, primary);
	const auto fullText = fullValueText(value, primary);
	if (fullText.contains(QLatin1Char('\n'))) {
		return createTextBlock(fullText, primary);
	}

	if (canUseHighlightedEditor(text, primary)) {
		return createHighlightedEditor(fullText, primary);
	}

	return createTextEditor(text);
}

QWidget* SystemRouterNodeViewWidget::Private::createCommandEditor(const QVariant& value,
	const QString& mimeType) {
	// Значение свойства-команды — сам текст скрипта.
	auto* editor = createTextBlock(value.toString(), mimeType);
	editor->setToolTip(SystemRouterNodeViewWidget::tr("Скрипт узла"));
	return editor;
}
QWidget* SystemRouterNodeViewWidget::Private::createImageEditor(const QVariant& value) {
	const auto pixmap = pixmapForValue(value);
	if (pixmap.isNull()) {
		return nullptr;
	}

	auto* label = new QLabel(content);
	label->setObjectName(QStringLiteral("SystemRouterNodeViewImage"));
	label->setPixmap(pixmap.scaled(kImagePreviewWidth, kImagePreviewHeight,
		Qt::KeepAspectRatio, Qt::SmoothTransformation));
	label->setToolTip(SystemRouterNodeViewWidget::tr("Изображение %1×%2")
		.arg(pixmap.width()).arg(pixmap.height()));
	return label;
}

QWidget* SystemRouterNodeViewWidget::Private::createColorEditor(const QVariant& value) {
	const QColor color = value.metaType().id() == QMetaType::QColor
		? value.value<QColor>()
		: QColor(value.toString());

	auto* container = new QWidget(content);
	container->setObjectName(QStringLiteral("SystemRouterNodeViewColor"));
	auto* layout = new QHBoxLayout(container);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);

	auto* swatch = new QLabel(container);
	swatch->setObjectName(QStringLiteral("SystemRouterNodeViewColorSwatch"));
	swatch->setAutoFillBackground(true);
	swatch->setMinimumSize(24, 18);
	swatch->setMaximumHeight(18);
	if (color.isValid()) {
		auto palette = swatch->palette();
		palette.setColor(QPalette::Window, color);
		swatch->setPalette(palette);
	}
	layout->addWidget(swatch);

	auto* editor = new QLineEdit(container);
	editor->setObjectName(QStringLiteral("SystemRouterNodeViewValue"));
	editor->setReadOnly(true);
	editor->setText(color.isValid() ? color.name(QColor::HexArgb) : value.toString());
	editor->setCursorPosition(0);
	layout->addWidget(editor, 1);

	return container;
}

QWidget* SystemRouterNodeViewWidget::Private::createBooleanEditor(bool value) {
	auto* check = new QCheckBox(value
		? SystemRouterNodeViewWidget::tr("true")
		: SystemRouterNodeViewWidget::tr("false"), content);
	check->setObjectName(QStringLiteral("SystemRouterNodeViewValue"));
	check->setChecked(value);
	// Просмотр только читает: флажок отражает значение, но не меняется.
	check->setEnabled(false);
	return check;
}

QWidget* SystemRouterNodeViewWidget::Private::createTextEditor(const QString& text) {
	auto* editor = new QLineEdit(content);
	editor->setObjectName(QStringLiteral("SystemRouterNodeViewValue"));
	editor->setReadOnly(true);
	editor->setText(truncateForDisplay(text));
	editor->setCursorPosition(0);
	editor->setPlaceholderText(SystemRouterNodeViewWidget::tr("пусто"));
	if (!text.isEmpty()) {
		editor->setToolTip(text);
	}
	return editor;
}

QWidget* SystemRouterNodeViewWidget::Private::createTextBlock(const QString& text,
	const QString& mimeType) {
	if (canUseHighlightedEditor(text, mimeType)) {
		return createHighlightedEditor(text, mimeType);
	}

	return createMultilineEditor(text);
}

QWidget* SystemRouterNodeViewWidget::Private::createMultilineEditor(const QString& text) {
	auto* editor = new QPlainTextEdit(content);
	editor->setObjectName(QStringLiteral("SystemRouterNodeViewValue"));
	editor->setReadOnly(true);
	editor->setPlainText(text);
	new AutoHeightTextEditController(editor);
	return editor;
}

QWidget* SystemRouterNodeViewWidget::Private::createHighlightedEditor(const QString& text,
	const QString& mimeType) {
	// Просмотр значения: обычное текстовое поле с подсветкой по правилам
	// языка. Редактор с собственной логикой правки здесь не нужен, поэтому
	// используется тот же вид, что и для текста без подсветки.
	auto* editor = new QPlainTextEdit(content);
	editor->setObjectName(QStringLiteral("SystemRouterNodeViewValue"));
	editor->setReadOnly(true);
	editor->setPlainText(text);

	if (languages) {
		auto* highlighter = new Highlighter(languages, editor->document());
		if (const auto* language = languageForMimeType(mimeType)) {
			highlighter->setLanguage(language->id());
		}
	}

	new AutoHeightTextEditController(editor);
	return editor;
}

const HighlightLanguage* SystemRouterNodeViewWidget::Private::languageForMimeType(
	const QString& mimeType) const {
	if (!languages) {
		return nullptr;
	}

	const auto normalized = mimeType.trimmed().toLower();
	auto* language = languages->languageForMimeType(normalized);
	if (!language && normalized == QLatin1String("text/plain")) {
		// В правилах подсветки обычный текст исторически называется
		// text/plane; поддерживаем и стандартный text/plain.
		language = languages->language(QStringLiteral("plain-text"));
	}

	return language;
}

bool SystemRouterNodeViewWidget::Private::canUseHighlightedEditor(const QString& text,
	const QString& mimeType) const {
	const auto* language = languageForMimeType(mimeType);
	if (!language) {
		return false;
	}

	// Для обычного текста без переносов хватает QLineEdit: он не занимает
	// лишнюю высоту, а длинная строка прокручивается внутри него.
	return language->id() != QLatin1String("plain-text") || text.contains(QLatin1Char('\n'));
}

bool SystemRouterNodeViewWidget::Private::hasCommandProperties(const TreeNodePtr& node) const {
	if (!node) {
		return false;
	}

	const auto properties = node->properties();
	for (auto it = properties.constBegin(); it != properties.constEnd(); it++) {
		if (hasMime(node->propertyMimeTypes(it.key()), SystemRouterMime::kCommand)) {
			return true;
		}
	}

	return false;
}

QString SystemRouterNodeViewWidget::Private::propertyTooltip(const QStringList& mimeTypes) const {
	QStringList lines;
	lines.append(mimeTypes.isEmpty()
		? SystemRouterNodeViewWidget::tr("Mime-типы не заданы")
		: SystemRouterNodeViewWidget::tr("Mime-типы: %1")
			.arg(mimeTypes.join(QStringLiteral(", "))));

	if (PropertyMime::isSecret(mimeTypes)) {
		lines.append(SystemRouterNodeViewWidget::tr("Секретный параметр: значение скрыто"));
	}

	return lines.join(QLatin1Char('\n'));
}

QString SystemRouterNodeViewWidget::Private::propertyClipboardText(const QString& name,
	const QStringList& mimeTypes) const {
	Q_UNUSED(mimeTypes);
	const auto value = node ? node->properties().value(name) : QVariant();

	// Значение свойства-команды — сам текст скрипта, копируется как есть.
	return valueToClipboardText(value);
}

void SystemRouterNodeViewWidget::Private::copyToClipboard(const QString& text,
	const QString& message) {
	if (auto* clipboard = QGuiApplication::clipboard()) {
		clipboard->setText(text);
	}

	status->setText(message);
	status->show();
	statusTimer->start();
	emit q->copied(text);
}

SystemRouterNodeViewWidget::SystemRouterNodeViewWidget(SystemRouterService* service,
	QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>(this)) {
	d->service = service;

	setObjectName(QStringLiteral("SystemRouterNodeViewWidget"));
	d->setupUi();
	d->rebuild();
}

SystemRouterNodeViewWidget::~SystemRouterNodeViewWidget() = default;

void SystemRouterNodeViewWidget::setNodeId(const QVariant& nodeId) {
	d->nodeId = nodeId;
	d->loadNode();
	d->rebuild();
}

QVariant SystemRouterNodeViewWidget::nodeId() const {
	return d->nodeId;
}

TreeNodePtr SystemRouterNodeViewWidget::node() const {
	return d->node;
}

void SystemRouterNodeViewWidget::refresh() {
	d->loadNode();
	if (d->service && d->nodeId.isValid() && !d->nodeId.isNull() && !d->node) {
		emit errorOccurred(tr("Узел не найден: %1").arg(d->nodeId.toString()));
	}

	d->rebuild();
}

QStringList SystemRouterNodeViewWidget::propertyNames() const {
	return d->names;
}

void SystemRouterNodeViewWidget::setLanguageService(const LanguageService* service) {
	if (d->languages == service) {
		return;
	}

	d->languages = service;
	d->rebuild();
}

const LanguageService* SystemRouterNodeViewWidget::languageService() const {
	return d->languages;
}

void SystemRouterNodeViewWidget::setContentMargins(const QMargins& margins) {
	if (d->contentMargins == margins) {
		return;
	}

	d->contentMargins = margins;
	d->applyReadingMetrics();
}

QMargins SystemRouterNodeViewWidget::contentMargins() const {
	return d->contentMargins;
}

void SystemRouterNodeViewWidget::setContentMaxWidth(int maxWidth) {
	const int normalized = qMax(1, maxWidth);
	if (d->contentMaxWidth == normalized) {
		return;
	}

	d->contentMaxWidth = normalized;
	d->applyReadingMetrics();
}

int SystemRouterNodeViewWidget::contentMaxWidth() const {
	return d->contentMaxWidth;
}
