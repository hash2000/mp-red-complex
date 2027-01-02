#include "Content/SystemRouter/widgets/system_router_node_view_widget.h"
#include "Content/SystemRouter/models/system_router_mime.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Content/SystemRouter/widgets/system_router_parameter_dialog.h"
#include "Libs/BaseWidgets/editor/highlights/highlighter.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/properties/property_mime.h"
#include "Libs/BaseWidgets/tree_view/tree_node_glyph.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/DocumentsUI/themes/reading_layout_theme.h"
#include "Libs/BaseWidgets/widgets/glyph_tool_button.h"

#include <QAbstractTextDocumentLayout>
#include <QCheckBox>
#include <QClipboard>
#include <QColor>
#include <QDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetricsF>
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
#include <QSignalBlocker>
#include <QTextBlock>
#include <QTextDocument>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>

namespace {

/// Заголовок узла в одну строку: длинное имя сокращается многоточием, а не
/// переносится на несколько строк и не растягивает шапку по высоте. Полное
/// имя остаётся в подсказке и доступно для выделения/копирования.
class ElidedLabel final : public QLabel {
public:
	explicit ElidedLabel(QWidget* parent = nullptr)
		: QLabel(parent) {
		setWordWrap(false);
		setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		setMinimumWidth(0);
	}

	void setFullText(const QString& text) {
		_fullText = text;
		setToolTip(text);
		updateElidedText();
	}

	QString fullText() const {
		return _fullText;
	}

protected:
	void resizeEvent(QResizeEvent* event) override {
		QLabel::resizeEvent(event);
		updateElidedText();
	}

	void changeEvent(QEvent* event) override {
		QLabel::changeEvent(event);
		if (event->type() == QEvent::FontChange) {
			updateElidedText();
		}
	}

private:
	void updateElidedText() {
		const int available = contentsRect().width();
		if (available <= 0) {
			QLabel::setText(_fullText);
			return;
		}

		QLabel::setText(fontMetrics().elidedText(_fullText, Qt::ElideRight,
			available));
	}

	QString _fullText;
};

constexpr const char* kCopyNameGlyph = "⧉";
constexpr const char* kCopyValueGlyph = "📋";
constexpr const char* kCollapseGlyph = "▾";
constexpr const char* kExpandGlyph = "▸";
constexpr const char* kRunGlyph = "▶";
constexpr const char* kEditGlyph = "✎";
constexpr const char* kRemoveGlyph = "🗑";
constexpr const char* kAddGlyph = "+";
/// Предел текста для показа в однострочном редакторе: полное значение
/// остаётся в параметре и копируется кнопкой. Многострочные блоки
/// показываются целиком.
constexpr int kMaxDisplayTextLength = 4000;
constexpr int kImagePreviewWidth = 320;
constexpr int kImagePreviewHeight = 240;
/// Свойство редактора: ширина табуляции в символах. Хранится на виджете,
/// чтобы пересчитать её при смене шрифта темой.
constexpr const char* kTabSpacesProperty = "tabSpaces";

/// Применить ширину табуляции к многострочному блоку значения.
///
/// Ширина считается так же, как в виртуальном редакторе
/// (TextLayout/PagedTextEditor): ширина символа «M» умножается на число
/// пробелов из системного параметра `documents.text.tab.spaces`.
void applyTabStops(QPlainTextEdit* editor) {
	if (!editor) {
		return;
	}

	const int spaces = qMax(1, editor->property(kTabSpacesProperty).toInt());
	const qreal characterWidth = qMax<qreal>(1.0,
		QFontMetricsF(editor->font()).horizontalAdvance(QLatin1Char('M')));
	const qreal distance = characterWidth * spaces;
	// Значение применяется только при изменении: смена ширины табуляции
	// запускает пересчёт раскладки, а он снова вызывает этот код.
	if (qAbs(editor->tabStopDistance() - distance) > 0.01) {
		editor->setTabStopDistance(distance);
	}
}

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
/// Текст значения всегда переносится по ширине блока: горизонтальной
/// прокрутки у просмотра нет, высота растёт вместе с числом экранных строк.
/// Вертикальная прокрутка при этом не нужна — значение видно целиком.
class AutoHeightTextEditController final : public QObject {
public:
	explicit AutoHeightTextEditController(QPlainTextEdit* editor)
		: QObject(editor)
		, editor(editor) {
		editor->setLineWrapMode(QPlainTextEdit::WidgetWidth);
		editor->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		editor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		editor->setTabChangesFocus(true);

		QObject::connect(editor->document()->documentLayout(),
			&QAbstractTextDocumentLayout::documentSizeChanged,
			this, &AutoHeightTextEditController::scheduleUpdate);
		QObject::connect(editor, &QPlainTextEdit::textChanged,
			this, &AutoHeightTextEditController::scheduleUpdate);
		editor->installEventFilter(this);

		updateHeight();
	}

protected:
	bool eventFilter(QObject* watched, QEvent* event) override {
		// Тема меняет шрифт после создания виджета, а ширина блока — при
		// изменении размера документа: высота зависит от обоих, поэтому
		// перенос строк пересчитывается после их применения.
		if (watched == editor
			&& (event->type() == QEvent::FontChange
				|| event->type() == QEvent::StyleChange
				|| event->type() == QEvent::Resize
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

		// Шрифт мог сменить тему: вместе с ним меняется и ширина табуляции.
		applyTabStops(editor);

		const int frame = 2 * editor->frameWidth();
		const int content = contentHeight();
		const int minimum = editor->fontMetrics().height() + frame + 2;
		const int height = qMax(minimum, content + frame + 2);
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
	/// Ширина табуляции в символах для многострочных блоков значений:
	/// документ передаёт системный параметр `documents.text.tab.spaces`.
	int tabSpaces = SystemOptions::kDocumentsTextTabSpacesDefault;

	QLabel* glyphLabel = nullptr;
	ElidedLabel* nodeNameLabel = nullptr;
	QLabel* nodeIdLabel = nullptr;
	QToolButton* runCommandsButton = nullptr;
	QToolButton* editButton = nullptr;
	QLabel* empty = nullptr;
	QLabel* status = nullptr;
	QTimer* statusTimer = nullptr;
	QScrollArea* scroll = nullptr;
	ReadingContentWidget* content = nullptr;
	QVBoxLayout* contentLayout = nullptr;
	QWidget* settingsRow = nullptr;
	QCheckBox* expandedCheck = nullptr;
	QLineEdit* glyphEdit = nullptr;
	QWidget* parameters = nullptr;
	QVBoxLayout* parametersLayout = nullptr;
	QWidget* addRow = nullptr;

	/// Режим редактирования: показываются кнопки изменения/удаления и «+».
	bool editMode = false;
	bool updatingSettings = false;
	bool refreshPending = false;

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

	/// Сохранить узел в сервисе; ошибка уходит в errorOccurred().
	bool persist();
	/// Перечитать узел после завершения текущей операции: сигнал сервиса
	/// приходит из обработчика кнопки, которую нельзя удалять на месте.
	void scheduleRefresh();
	/// Предлагаемые mime-типы: служебные пометки и языки подсветки.
	QStringList suggestedMimeTypes() const;
	/// Открыть диалог изменения (имя не пустое) или добавления параметра.
	void openParameterDialog(const QString& name);
	void applyEditModeVisibility();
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

	nodeNameLabel = new ElidedLabel(header);
	nodeNameLabel->setObjectName(QStringLiteral("SystemRouterNodeViewNodeName"));
	nodeNameLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	// Имя забирает свободное место строки: кнопки и идентификатор остаются
	// справа и не переносятся на новую строку.
	titleRow->addWidget(nodeNameLabel, 1, Qt::AlignVCenter);

	nodeIdLabel = new QLabel(header);
	nodeIdLabel->setObjectName(QStringLiteral("SystemRouterNodeViewNodeId"));
	nodeIdLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	nodeIdLabel->setWordWrap(false);
	titleRow->addWidget(nodeIdLabel, 0, Qt::AlignVCenter);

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

	// Переключение режима редактирования: заголовок всегда остаётся на месте,
	// меняется только набор кнопок у параметров.
	editButton = new GlyphToolButton(QString::fromUtf8(kEditGlyph),
		SystemRouterNodeViewWidget::tr("Редактировать параметры"), header);
	editButton->setObjectName(QStringLiteral("SystemRouterNodeViewEditMode"));
	editButton->setCheckable(true);
	editButton->setToolTip(SystemRouterNodeViewWidget::tr(
		"Редактировать параметры узла"));
	QObject::connect(editButton, &QToolButton::toggled, q, [this](bool checked) {
		if (editMode == checked) {
			return;
		}

		q->setEditMode(checked);
	});
	titleRow->addWidget(editButton, 0, Qt::AlignVCenter);

	headerLayout->addLayout(titleRow);
	contentLayout->addWidget(header);

	// Настройки представления узла — те же, что были в отдельном документе
	// параметров: «узел всегда открыт» и глиф. Показываются в режиме
	// редактирования.
	settingsRow = new QWidget(content);
	settingsRow->setObjectName(QStringLiteral("SystemRouterNodeViewNodeSettings"));
	auto* settingsLayout = new QHBoxLayout(settingsRow);
	settingsLayout->setContentsMargins(0, 0, 0, 0);
	settingsLayout->setSpacing(8);

	expandedCheck = new QCheckBox(SystemRouterNodeViewWidget::tr("Узел всегда открыт"),
		settingsRow);
	expandedCheck->setObjectName(QStringLiteral("SystemRouterNodeViewAlwaysExpanded"));
	QObject::connect(expandedCheck, &QCheckBox::toggled, q, [this](bool checked) {
		if (updatingSettings) {
			return;
		}

		q->setAlwaysExpanded(checked);
	});
	settingsLayout->addWidget(expandedCheck, 0);

	auto* glyphLabel = new QLabel(SystemRouterNodeViewWidget::tr("Глиф:"), settingsRow);
	settingsLayout->addWidget(glyphLabel, 0);

	glyphEdit = new QLineEdit(settingsRow);
	glyphEdit->setObjectName(QStringLiteral("SystemRouterNodeViewGlyphEdit"));
	glyphEdit->setMaximumWidth(80);
	glyphEdit->setToolTip(SystemRouterNodeViewWidget::tr(
		"Символ перед именем узла в дереве; пусто — по умолчанию"));
	QObject::connect(glyphEdit, &QLineEdit::editingFinished, q, [this]() {
		if (updatingSettings) {
			return;
		}

		q->setGlyph(glyphEdit->text());
	});
	settingsLayout->addWidget(glyphEdit, 0);
	settingsLayout->addStretch(1);
	settingsRow->hide();
	contentLayout->addWidget(settingsRow);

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

	// Добавление параметра — внизу списка, только в режиме редактирования.
	addRow = new QWidget(content);
	addRow->setObjectName(QStringLiteral("SystemRouterNodeViewAddRow"));
	auto* addLayout = new QHBoxLayout(addRow);
	addLayout->setContentsMargins(0, 0, 0, 0);
	addLayout->setSpacing(0);

	auto* addButton = new GlyphToolButton(QString::fromUtf8(kAddGlyph),
		SystemRouterNodeViewWidget::tr("Добавить параметр"), addRow);
	addButton->setObjectName(QStringLiteral("SystemRouterNodeViewAddParameter"));
	QObject::connect(addButton, &QToolButton::clicked, q, [this]() {
		openParameterDialog(QString());
	});
	addLayout->addWidget(addButton, 0, Qt::AlignLeft);
	addLayout->addStretch(1);
	addRow->hide();
	contentLayout->addWidget(addRow);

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
		nodeNameLabel->setFullText(node->name());
		nodeIdLabel->setText(SystemRouterNodeViewWidget::tr("id: %1")
			.arg(node->id().toString()));
		nodeIdLabel->setVisible(true);
		runCommandsButton->setVisible(hasCommandProperties(node));
		editButton->setEnabled(true);

		updatingSettings = true;
		expandedCheck->setChecked(node->expanded());
		glyphEdit->setText(TreeNodeGlyph::assigned(node));
		glyphEdit->setPlaceholderText(TreeNodeGlyph::defaultGlyph());
		updatingSettings = false;
		return;
	}

	glyphLabel->clear();
	glyphLabel->setVisible(false);
	runCommandsButton->setVisible(false);
	editButton->setEnabled(false);
	nodeNameLabel->setFullText(nodeId.isValid() && !nodeId.isNull()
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
	applyEditModeVisibility();
}

void SystemRouterNodeViewWidget::Private::applyEditModeVisibility() {
	if (addRow) {
		addRow->setVisible(editMode && node != nullptr);
	}
	if (settingsRow) {
		settingsRow->setVisible(editMode && node != nullptr);
	}

	for (auto* group : q->findChildren<QWidget*>(
		QStringLiteral("SystemRouterNodeViewEditButtons"))) {
		group->setVisible(editMode);
	}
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

	// Запуск команды стоит перед именем: командные параметры отличаются от
	// обычных уже по расположению кнопки.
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
		titleRow->addWidget(run, 0, Qt::AlignVCenter);
	}

	titleRow->addWidget(nameLabel, 0, Qt::AlignVCenter);

	// Копирование имени — сразу за именем параметра.
	auto* copyName = new GlyphToolButton(QString::fromUtf8(kCopyNameGlyph),
		SystemRouterNodeViewWidget::tr("Копировать имя параметра"), block);
	copyName->setObjectName(QStringLiteral("SystemRouterNodeViewCopyName"));
	copyName->setProperty("propertyId", name);
	QObject::connect(copyName, &QToolButton::clicked, q, [this, name]() {
		copyToClipboard(name, SystemRouterNodeViewWidget::tr("Имя параметра скопировано: %1")
			.arg(name));
	});
	titleRow->addWidget(copyName, 0, Qt::AlignVCenter);
	titleRow->addStretch(1);

	// Кнопки изменения и удаления — отдельной рамкой левее копирования
	// значения. Рамка и отступы кнопок задаются темой (system-router.qss).
	auto* editButtons = new QWidget(block);
	editButtons->setObjectName(QStringLiteral("SystemRouterNodeViewEditButtons"));
	editButtons->setProperty("propertyId", name);
	// Рамку и фон рисует тема (system-router.qss), поэтому виджету нужен
	// стилевой фон.
	editButtons->setAttribute(Qt::WA_StyledBackground, true);
	auto* editLayout = new QHBoxLayout(editButtons);
	editLayout->setContentsMargins(0, 0, 0, 0);
	editLayout->setSpacing(0);

	auto* edit = new GlyphToolButton(QString::fromUtf8(kEditGlyph),
		SystemRouterNodeViewWidget::tr("Изменить параметр"), editButtons);
	edit->setObjectName(QStringLiteral("SystemRouterNodeViewEditParameter"));
	edit->setProperty("propertyId", name);
	QObject::connect(edit, &QToolButton::clicked, q, [this, name]() {
		openParameterDialog(name);
	});
	editLayout->addWidget(edit, 0, Qt::AlignVCenter);

	auto* remove = new GlyphToolButton(QString::fromUtf8(kRemoveGlyph),
		SystemRouterNodeViewWidget::tr("Удалить параметр"), editButtons);
	remove->setObjectName(QStringLiteral("SystemRouterNodeViewRemoveParameter"));
	remove->setProperty("propertyId", name);
	QObject::connect(remove, &QToolButton::clicked, q, [this, name]() {
		q->removeProperty(name);
	});
	editLayout->addWidget(remove, 0, Qt::AlignVCenter);

	editButtons->setVisible(editMode);
	titleRow->addWidget(editButtons, 0, Qt::AlignVCenter);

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
	titleRow->addWidget(copyValue, 0, Qt::AlignVCenter);

	auto* collapse = new GlyphToolButton(QString::fromUtf8(kCollapseGlyph),
		SystemRouterNodeViewWidget::tr("Свернуть значение"), block);
	collapse->setObjectName(QStringLiteral("SystemRouterNodeViewCollapse"));
	collapse->setProperty("propertyId", name);
	titleRow->addWidget(collapse, 0, Qt::AlignVCenter);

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
	QFont font = editor->font();
	font.setFamily(QFontDatabase::systemFont(QFontDatabase::FixedFont).family());
	editor->setFont(font);
	editor->setObjectName(QStringLiteral("SystemRouterNodeViewValue"));
	editor->setReadOnly(true);
	editor->setPlainText(text);
	editor->setProperty(kTabSpacesProperty, tabSpaces);
	applyTabStops(editor);
	new AutoHeightTextEditController(editor);
	return editor;
}

QWidget* SystemRouterNodeViewWidget::Private::createHighlightedEditor(const QString& text,
	const QString& mimeType) {
	// Просмотр значения: обычное текстовое поле с подсветкой по правилам
	// языка. Редактор с собственной логикой правки здесь не нужен, поэтому
	// используется тот же вид, что и для текста без подсветки.
	auto* editor = new QPlainTextEdit(content);
	QFont font = editor->font();
	font.setFamily(QFontDatabase::systemFont(QFontDatabase::FixedFont).family());
	editor->setFont(font);
	editor->setObjectName(QStringLiteral("SystemRouterNodeViewValue"));
	editor->setReadOnly(true);
	editor->setPlainText(text);
	editor->setProperty(kTabSpacesProperty, tabSpaces);
	applyTabStops(editor);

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

bool SystemRouterNodeViewWidget::Private::persist() {
	if (!service || !node) {
		return false;
	}

	if (!service->updateItem(node)) {
		const auto message = service->lastError().isEmpty()
			? SystemRouterNodeViewWidget::tr("Не удалось сохранить параметры узла")
			: service->lastError();
		emit q->errorOccurred(message);
		return false;
	}

	return true;
}

void SystemRouterNodeViewWidget::Private::scheduleRefresh() {
	if (refreshPending) {
		return;
	}

	refreshPending = true;
	QTimer::singleShot(0, q, [this]() {
		refreshPending = false;
		q->refresh();
	});
}

QStringList SystemRouterNodeViewWidget::Private::suggestedMimeTypes() const {
	QStringList result = {
		QString::fromLatin1(SystemRouterMime::kCommand),
		QString::fromLatin1(SystemRouterMime::kCommandParameter),
		QString::fromLatin1(SystemRouterMime::kSecret),
		QString::fromLatin1(SystemRouterMime::kHidden),
		QString::fromLatin1(SystemRouterMime::kCollapsed),
		QString::fromLatin1(SystemRouterMime::kExpanded)
	};

	if (!languages) {
		return result;
	}

	// mime-типы языков из базы подсветки: для них значение показывается и
	// редактируется в text-editor с подсветкой.
	QStringList languageMimeTypes;
	for (const auto* language : languages->languages()) {
		if (!language) {
			continue;
		}

		for (const auto& raw : language->info.mimeTypes) {
			const auto mime = raw.trimmed();
			if (!mime.isEmpty()
				&& !languageMimeTypes.contains(mime, Qt::CaseInsensitive)) {
				languageMimeTypes.append(mime);
			}
		}
	}

	std::sort(languageMimeTypes.begin(), languageMimeTypes.end(),
		[](const QString& left, const QString& right) {
			return QString::localeAwareCompare(left, right) < 0;
		});
	result.append(languageMimeTypes);
	return result;
}

void SystemRouterNodeViewWidget::Private::openParameterDialog(const QString& name) {
	if (!node) {
		return;
	}

	const bool adding = name.isEmpty();
	SystemRouterParameterDialog dialog(adding
		? SystemRouterParameterDialog::Mode::Add
		: SystemRouterParameterDialog::Mode::Edit, q);
	dialog.setLanguageService(languages);
	dialog.setSuggestedMimeTypes(suggestedMimeTypes());
	// Значение в диалоге правится тем же text-editor: ширина табуляции у него
	// такая же, как у многострочных блоков просмотра.
	dialog.setTabSpaces(tabSpaces);

	if (adding) {
		dialog.setMimeTypes({ QStringLiteral("text/plain") });
		dialog.setNameValidator([this](const QString& candidate) {
			return !node->properties().contains(candidate);
		});
	}
	else {
		const auto mimeTypes = node->propertyMimeTypes(name);
		const auto primary = PropertyMime::primaryValueMimeType(mimeTypes,
			ignoredValueMimeTypes());
		dialog.setName(name);
		dialog.setMimeTypes(mimeTypes);
		dialog.setValue(PropertyMime::normalizeValue(
			node->properties().value(name), primary).toString());
		dialog.setNameValidator([this, name](const QString& candidate) {
			return candidate == name || !node->properties().contains(candidate);
		});
	}

	if (dialog.exec() != QDialog::Accepted) {
		return;
	}

	const auto mimeTypes = dialog.mimeTypes();
	const auto primary = PropertyMime::primaryValueMimeType(mimeTypes,
		ignoredValueMimeTypes());
	const auto value = PropertyMime::normalizeValue(QVariant(dialog.value()), primary);
	if (adding) {
		q->addProperty(dialog.name(), mimeTypes, value);
	}
	else {
		q->updateProperty(name, dialog.name(), value, mimeTypes);
	}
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

void SystemRouterNodeViewWidget::setEditMode(bool edit) {
	if (d->editMode == edit) {
		if (d->editButton) {
			const QSignalBlocker block(d->editButton);
			d->editButton->setChecked(edit);
		}
		return;
	}

	d->editMode = edit;
	if (d->editButton) {
		const QSignalBlocker block(d->editButton);
		d->editButton->setChecked(edit);
		d->editButton->setToolTip(edit
			? tr("Закончить редактирование параметров")
			: tr("Редактировать параметры узла"));
	}

	d->applyEditModeVisibility();
	emit editModeChanged(edit);
}

bool SystemRouterNodeViewWidget::isEditMode() const {
	return d->editMode;
}

bool SystemRouterNodeViewWidget::addProperty(const QString& name,
	const QStringList& mimeTypes, const QVariant& value) {
	if (!d->node || !d->service) {
		return false;
	}

	const auto trimmed = name.trimmed();
	if (trimmed.isEmpty() || d->node->properties().contains(trimmed)) {
		emit errorOccurred(tr("Некорректное или уже существующее имя параметра: %1")
			.arg(trimmed));
		return false;
	}

	const auto primary = PropertyMime::primaryValueMimeType(mimeTypes,
		ignoredValueMimeTypes());
	const auto actualValue = PropertyMime::normalizeValue(value, primary);
	if (!d->node->setProperty(trimmed, actualValue)) {
		return false;
	}
	d->node->setPropertyMimeTypes(trimmed, mimeTypes);

	if (!d->persist()) {
		d->node->removeProperty(trimmed);
		d->scheduleRefresh();
		return false;
	}

	d->scheduleRefresh();
	return true;
}

bool SystemRouterNodeViewWidget::updateProperty(const QString& name,
	const QString& newName, const QVariant& value, const QStringList& mimeTypes) {
	if (!d->node || !d->service) {
		return false;
	}

	const auto properties = d->node->properties();
	if (!properties.contains(name)) {
		return false;
	}

	const auto target = newName.trimmed();
	if (target.isEmpty()) {
		emit errorOccurred(tr("Имя параметра не может быть пустым"));
		return false;
	}
	if (target != name && properties.contains(target)) {
		emit errorOccurred(tr("Параметр с таким именем уже есть: %1").arg(target));
		return false;
	}

	const auto oldValue = properties.value(name);
	const auto oldMimeTypes = d->node->propertyMimeTypes(name);
	const auto primary = PropertyMime::primaryValueMimeType(mimeTypes,
		ignoredValueMimeTypes());
	const auto actualValue = PropertyMime::normalizeValue(value, primary);

	if (target != name) {
		d->node->removeProperty(name);
	}
	d->node->setProperty(target, actualValue);
	d->node->setPropertyMimeTypes(target, mimeTypes);

	if (!d->persist()) {
		// Возвращаем прежнее состояние узла: и имя, и значение, и mime-типы.
		d->node->removeProperty(target);
		d->node->setProperty(name, oldValue);
		d->node->setPropertyMimeTypes(name, oldMimeTypes);
		d->scheduleRefresh();
		return false;
	}

	d->scheduleRefresh();
	return true;
}

bool SystemRouterNodeViewWidget::removeProperty(const QString& name) {
	if (!d->node || !d->service) {
		return false;
	}

	const auto properties = d->node->properties();
	if (!properties.contains(name)) {
		return false;
	}

	const auto oldValue = properties.value(name);
	const auto oldMimeTypes = d->node->propertyMimeTypes(name);
	d->node->removeProperty(name);

	if (!d->persist()) {
		d->node->setProperty(name, oldValue);
		d->node->setPropertyMimeTypes(name, oldMimeTypes);
		d->scheduleRefresh();
		return false;
	}

	d->scheduleRefresh();
	return true;
}

bool SystemRouterNodeViewWidget::setAlwaysExpanded(bool value) {
	if (!d->node || !d->service) {
		return false;
	}

	if (!d->service->setAlwaysExpanded(d->node->id(), value)) {
		emit errorOccurred(d->service->lastError().isEmpty()
			? tr("Не удалось сохранить признак «узел всегда открыт»")
			: d->service->lastError());
		d->scheduleRefresh();
		return false;
	}

	d->node->setExpanded(value);
	d->updateHeader();
	return true;
}

bool SystemRouterNodeViewWidget::setGlyph(const QString& glyph) {
	if (!d->node || !d->service) {
		return false;
	}

	const auto previous = TreeNodeGlyph::assigned(d->node);
	TreeNodeGlyph::assign(d->node, glyph);
	if (!d->persist()) {
		TreeNodeGlyph::assign(d->node, previous);
		d->updateHeader();
		return false;
	}

	d->scheduleRefresh();
	return true;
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

void SystemRouterNodeViewWidget::setTabSpaces(int spaces) {
	const int normalized = qMax(1, spaces);
	if (d->tabSpaces == normalized) {
		return;
	}

	d->tabSpaces = normalized;

	// Уже созданные блоки значений пересчитывать не нужно: ширина табуляции
	// меняется у них на месте, без перестройки списка параметров.
	for (auto* editor : findChildren<QPlainTextEdit*>()) {
		editor->setProperty(kTabSpacesProperty, normalized);
		applyTabStops(editor);
	}
}

int SystemRouterNodeViewWidget::tabSpaces() const {
	return d->tabSpaces;
}
