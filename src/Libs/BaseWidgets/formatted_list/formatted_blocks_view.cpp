#include "Libs/BaseWidgets/formatted_list/formatted_block_widget.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/DataStream/paged_text/text_layout.h"

#include <QBuffer>
#include <QFontMetricsF>
#include <QHeaderView>
#include <QLabel>
#include <QMovie>
#include <QPainter>
#include <QResizeEvent>
#include <QTableWidget>
#include <QTextLayout>
#include <QTreeWidget>
#include <QtMath>

#include <functional>
#include <memory>
#include <vector>

namespace {

/// Плейсхолдер стикера в QTextLayout: по нему вычисляется место картинки.
constexpr QChar kStickerPlaceholder(0xFFFC);

/// Уведомление о смене высоты без смены ширины.
///
/// Содержимое блока узнаёт о настоящей высоте не сразу: индексация кода идёт
/// асинхронно, gif отдаёт первый кадр позже, таблица разложит строки только
/// после получения ширины. Без такого сигнала список остаётся с занижённой
/// высотой, и содержимое обрезается, пока что-нибудь не заставит его
/// пересчитать раскладку (например, прокрутка колесом).
struct HeightNotifier {
	std::function<void()> changed;

	void notify() const {
		if (changed) {
			changed();
		}
	}
};

/// Отступ содержимого блоков от края элемента списка.
constexpr int kBlockMargin = 2;

QFont headingFont(const QFont& base, int level) {
	// Заголовки крупнее обычного текста и полужирные; h1 крупнее h6.
	static constexpr double kScales[] = { 0.0, 1.7, 1.45, 1.28, 1.16, 1.08, 1.04 };
	const int bounded = qBound(1, level, 6);
	QFont font = base;
	font.setPointSizeF(base.pointSizeF() * kScales[bounded]);
	font.setBold(true);
	return font;
}

QFont::Weight styleFontWeight(int style, QFont::Weight base) {
	return (style & FormattedBlocks::TextBold) ? QFont::Bold : base;
}

/// Формат фрагмента: начертания из стиля плюс оформление кода.
QTextCharFormat runFormat(const FormattedBlocks::TextRun& run,
	const FormattedBlockContext& context, const QFont& baseFont) {
	QTextCharFormat format;
	QFont font = baseFont;
	if (run.style & FormattedBlocks::TextCode) {
		font = context.theme.codeFont;
		format.setBackground(QBrush(context.theme.codeBackground));
	}
	font.setWeight(styleFontWeight(run.style, font.weight()));
	font.setItalic((run.style & FormattedBlocks::TextItalic) != 0);
	font.setStrikeOut((run.style & FormattedBlocks::TextStrikeOut) != 0);
	font.setUnderline((run.style & FormattedBlocks::TextUnderline) != 0);
	format.setFont(font);

	// Цвет текста: код и зачёркнутый текст читаются отдельно от основного.
	if (run.style & FormattedBlocks::TextStrikeOut) {
		format.setForeground(context.theme.mutedText);
	}
	else if (run.style & FormattedBlocks::TextCode) {
		format.setForeground(context.theme.accent);
	}
	else {
		format.setForeground(context.theme.text);
	}

	return format;
}

/// Текст для QTextLayout и форматы фрагментов.
struct ParagraphContent {
	QString text;
	QVector<QTextLayout::FormatRange> formats;
	/// Позиции стикеров: начало в строке, пиксели, картинка.
	struct Sticker {
		int position = 0;
		int length = 0;
		int width = 0;
		QPixmap pixmap;
	};
	QVector<Sticker> stickers;
};

ParagraphContent prepareParagraph(const QVector<FormattedBlocks::TextRun>& runs,
	const FormattedBlockContext& context, const QFont& baseFont) {
	ParagraphContent content;
	QFontMetrics metrics(baseFont);

	for (const auto& run : runs) {
		if (!run.stickerId.isEmpty()) {
			QPixmap pixmap;
			if (context.stickers) {
				pixmap = context.stickers(run.stickerId);
			}
			if (!pixmap.isNull()) {
				const int size = qMax(16, qRound(metrics.height() * 1.6));
				QPixmap scaled = pixmap.scaled(size, size, Qt::KeepAspectRatio,
					Qt::SmoothTransformation);
				const int spaces = qMax(1,
					qRound(double(scaled.width()) / qMax(1, metrics.horizontalAdvance(QLatin1Char(' ')))));
				const int position = content.text.size();
				content.text += QString(spaces, kStickerPlaceholder);
				content.stickers.append({ position, spaces, scaled.width(), scaled });
				continue;
			}
			// Картинки нет: стикер виден как имя, чтобы текст не терялся.
			const QString name = QStringLiteral(":%1:").arg(run.stickerId);
			QTextLayout::FormatRange range;
			range.start = content.text.size();
			range.length = name.size();
			range.format = runFormat(run, context, baseFont);
			range.format.setForeground(context.theme.accent);
			content.text += name;
			content.formats.append(range);
			continue;
		}

		QTextLayout::FormatRange range;
		range.start = content.text.size();
		range.length = run.text.size();
		range.format = runFormat(run, context, baseFont);
		content.text += run.text;
		content.formats.append(range);
	}

	return content;
}

/// Один абзац: разложенный текст и места картинок-стикеров.
struct ParagraphLayout {
	/// QTextLayout не копируется и не перемещается: он создаётся на месте.
	ParagraphLayout(const QString& text, const QFont& font)
		: layout(text, font) {}

	QTextLayout layout;
	QVector<QRectF> stickerRects;
	QVector<QPixmap> stickerPixmaps;
	qreal height = 0;
};

/// Текстовый блок: абзацы форматированного текста или заголовок.
class FormattedTextWidget final : public QWidget, public HeightNotifier {
public:
	FormattedTextWidget(const FormattedBlocks::TextBlock& block,
		const FormattedBlockContext& context, QWidget* parent)
		: QWidget(parent)
		, block(block)
		, context(context) {
		setFocusPolicy(Qt::NoFocus);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		if (block.headingLevel > 0) {
			setObjectName(QStringLiteral("FormattedHeading"));
		}
	}

	int heightForWidth(int width) const override {
		rebuild(qMax(1, width));
		return qCeil(cachedHeight) + 2 * kBlockMargin;
	}

	bool hasHeightForWidth() const override {
		return true;
	}

	QSize sizeHint() const override {
		const int width = qMax(1, parentWidget() ? parentWidget()->width() : 320);
		return QSize(width, heightForWidth(width));
	}

protected:
	void paintEvent(QPaintEvent* event) override {
		Q_UNUSED(event);
		rebuild(qMax(1, width()));

		QPainter painter(this);
		painter.setFont(blockFont());
		qreal y = kBlockMargin;
		for (const auto& paragraph : cached) {
			paragraph->layout.draw(&painter, QPointF(kBlockMargin, y));
			for (int index = 0; index < paragraph->stickerRects.size(); index++) {
				painter.drawPixmap(paragraph->stickerRects.at(index).toRect(),
					paragraph->stickerPixmaps.at(index));
			}
			y += paragraph->height;
		}
	}

	void resizeEvent(QResizeEvent* event) override {
		QWidget::resizeEvent(event);
		const int before = qCeil(cachedHeight);
		rebuild(qMax(1, width()));
		updateGeometry();
		// Шрифт заголовка и перенос строк зависят от ширины: высота могла
		// измениться, и владельцу нужно об этом сказать.
		if (qCeil(cachedHeight) != before) {
			notify();
		}
	}

private:
	QFont blockFont() const {
		return block.headingLevel > 0
			? headingFont(context.theme.textFont, block.headingLevel)
			: context.theme.textFont;
	}

	/// Разложить абзацы по ширине. Результат кешируется: layout пересчитывается
	/// только при смене ширины, как у обычного текстового виджета.
	void rebuild(int width) const {
		if (width == cachedWidth && !cached.empty()) {
			return;
		}

		cachedWidth = width;
		cached.clear();
		cachedHeight = 0;

		const QFont font = blockFont();
		const int textWidth = qMax(1, width - 2 * kBlockMargin);
		for (const auto& paragraph : block.paragraphs) {
			ParagraphContent content = prepareParagraph(paragraph.runs, context, font);
			auto entry = std::make_unique<ParagraphLayout>(content.text, font);
			if (!content.formats.isEmpty()) {
				entry->layout.setFormats(content.formats);
			}

			QTextOption option;
			option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
			entry->layout.setTextOption(option);

			entry->layout.beginLayout();
			qreal height = 0;
			while (true) {
				QTextLine line = entry->layout.createLine();
				if (!line.isValid()) {
					break;
				}
				line.setLineWidth(textWidth);
				line.setPosition(QPointF(0, height));
				height += line.height();
			}
			entry->layout.endLayout();
			// Пустой абзац (например, одна картинка) всё равно занимает строку.
			entry->height = height > 0 ? height : QFontMetricsF(font).height();

			for (const auto& sticker : content.stickers) {
				qreal x = 0;
				for (int index = 0; index < entry->layout.lineCount(); index++) {
					const QTextLine line = entry->layout.lineAt(index);
					if (sticker.position >= line.textStart()
						&& sticker.position < line.textStart() + line.textLength()) {
						x = line.cursorToX(sticker.position);
						const QRectF rect(x, line.y(),
							sticker.width, line.height());
						entry->stickerRects.append(rect);
						break;
					}
				}
				entry->stickerPixmaps.append(sticker.pixmap);
			}

			cachedHeight += entry->height;
			cached.push_back(std::move(entry));
		}

		if (cached.empty()) {
			cachedHeight = QFontMetricsF(font).height();
		}
	}

	FormattedBlocks::TextBlock block;
	FormattedBlockContext context;
	mutable int cachedWidth = -1;
	mutable qreal cachedHeight = 0;
	mutable std::vector<std::unique_ptr<ParagraphLayout>> cached;
};

/// Блок кода: редактор PagedTextEditor в режиме только чтения.
///
/// Перенос включён, линейка номеров строк тоже, подсветка блока и выделение
/// строки курсора выключены: это просмотр, а не правка. Собственная прокрутка
/// выключена — высота блока равна высоте текста.
class FormattedCodeWidget final : public QWidget, public HeightNotifier {
public:
	FormattedCodeWidget(const FormattedBlocks::CodeBlock& block,
		const FormattedBlockContext& context, QWidget* parent)
		: QWidget(parent)
		, block(block)
		, context(context) {
		textEditor = new PagedTextEditor(this);
		textEditor->setObjectName(QStringLiteral("FormattedCodeEditor"));
		textEditor->setReadOnly(true);
		textEditor->setWordWrap(true);
		textEditor->setLineNumbersVisible(true);
		textEditor->setBlockHighlightEnabled(false);
		textEditor->setCursorLineHighlightEnabled(false);
		textEditor->setFoldingEnabled(false);
		textEditor->setFrameShape(QFrame::NoFrame);
		textEditor->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		textEditor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		textEditor->setContentMargins(QMargins(6, 4, 6, 4));
		if (context.theme.codeFont.pointSize() > 0) {
			textEditor->setFontSize(context.theme.codeFont.pointSize());
		}
		textEditor->setLanguageService(context.languages);
		if (auto* language = resolveLanguage()) {
			textEditor->setHighlightingLanguage(language);
		}
		textEditor->setText(block.text);
		textEditor->setCursorPosition(0, 0);

		// Новый документ индексируется асинхронно: до готовности редактор
		// знает только свою высоту в одну строку. Когда индексация и число
		// строк меняются, высота блока считается заново — иначе блок кода
		// остаётся высотой с одну строку, и список обрезает сообщение.
		connect(textEditor, &PagedTextEditor::indexingFinished, this,
			[this](bool) { notify(); });
		connect(textEditor, &PagedTextEditor::lineCountChanged, this,
			[this](int) { notify(); });
		connect(textEditor, &PagedTextEditor::wordWrapChanged, this,
			[this](bool) { notify(); });

		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	}

	int heightForWidth(int width) const override {
		// Высота = высота содержимого редактора плюс рамка блока. Считает её
		// сам редактор: он один знает раскладку строк с переносом.
		return textEditor->contentHeightForWidth(qMax(1, width))
			+ 2 * kBlockMargin;
	}

	bool hasHeightForWidth() const override {
		return true;
	}

	PagedTextEditor* editor() const {
		return textEditor;
	}

protected:
	void resizeEvent(QResizeEvent* event) override {
		QWidget::resizeEvent(event);
		const int height = heightForWidth(width());
		textEditor->setGeometry(0, kBlockMargin, width(),
			qMax(1, height - 2 * kBlockMargin));
	}

private:
	const HighlightLanguage* resolveLanguage() const {
		if (!context.languages || block.language.isEmpty()) {
			return nullptr;
		}

		const QString id = block.language.trimmed().toLower();
		if (const auto* language = context.languages->language(id)) {
			return language;
		}
		if (const auto* language = context.languages->languageForMimeType(id)) {
			return language;
		}
		return context.languages->languageForExtension(id);
	}

	FormattedBlocks::CodeBlock block;
	FormattedBlockContext context;
	PagedTextEditor* textEditor = nullptr;
};

/// Таблица: QTableWidget в режиме только чтения.
class FormattedTableWidget final : public QWidget, public HeightNotifier {
public:
	FormattedTableWidget(const FormattedBlocks::TableBlock& block,
		const FormattedBlockContext& context, QWidget* parent)
		: QWidget(parent)
		, block(block) {
		table = new QTableWidget(this);
		table->setObjectName(QStringLiteral("FormattedTable"));
		table->setEditTriggers(QAbstractItemView::NoEditTriggers);
		table->setSelectionMode(QAbstractItemView::SingleSelection);
		table->setWordWrap(true);
		table->setAlternatingRowColors(false);
		table->verticalHeader()->setVisible(false);
		table->horizontalHeader()->setStretchLastSection(true);
		table->horizontalHeader()->setSectionResizeMode(
			QHeaderView::ResizeToContents);
		table->setShowGrid(true);
		table->setFrameShape(QFrame::NoFrame);

		int columns = block.headers.size();
		for (const auto& row : block.rows) {
			columns = qMax(columns, row.size());
		}
		columns = qMax(1, columns);

		table->setColumnCount(columns);
		table->setRowCount(block.rows.size());
		QStringList headers = block.headers;
		while (headers.size() < columns) {
			headers.append(QString());
		}
		table->setHorizontalHeaderLabels(headers);

		for (int row = 0; row < block.rows.size(); row++) {
			const QStringList& cells = block.rows.at(row);
			for (int column = 0; column < columns; column++) {
				auto* item = new QTableWidgetItem(
					column < cells.size() ? cells.at(column) : QString());
				item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
				item->setFont(context.theme.textFont);
				table->setItem(row, column, item);
			}
		}

		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	}

	int heightForWidth(int width) const override {
		// Высоту задают реальные строки таблицы после переноса текста:
		// считаем её по содержимому, а не по числу строк.
		const int headerHeight = table->horizontalHeader()->isVisible()
			? table->horizontalHeader()->sizeHint().height() : 0;
		int total = headerHeight;
		for (int row = 0; row < table->rowCount(); row++) {
			total += qMax(table->fontMetrics().height() + 6,
				table->rowHeight(row));
		}
		Q_UNUSED(width);
		return qMax(1, total) + 2;
	}

	bool hasHeightForWidth() const override {
		return true;
	}

	QTableWidget* grid() const {
		return table;
	}

protected:
	void resizeEvent(QResizeEvent* event) override {
		QWidget::resizeEvent(event);
		table->setGeometry(0, 0, width(), heightForWidth(width()));
		// Ширина известна — строки подгоняются по содержимому после переноса.
		// Высоты строк меняются, и родитель должен пересчитать раскладку.
		const int before = heightForWidth(width());
		table->resizeRowsToContents();
		if (heightForWidth(width()) != before) {
			notify();
		}
	}

private:
	FormattedBlocks::TableBlock block;
	QTableWidget* table = nullptr;
};

/// Картинка или gif.
class FormattedImageWidget final : public QWidget, public HeightNotifier {
public:
	FormattedImageWidget(const FormattedBlocks::ImageBlock& block,
		QWidget* parent)
		: QWidget(parent)
		, block(block) {
		label = new QLabel(this);
		label->setObjectName(QStringLiteral("FormattedImage"));
		label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
		label->setTextInteractionFlags(Qt::NoTextInteraction);
		label->setScaledContents(false);

		device.setData(QByteArray());
		pixmap = loadPixmap();
		if (block.animated) {
			movie = loadMovie();
		}

		if (movie) {
			label->setMovie(movie);
			applySize();
			movie->start();
			// До первого кадра размер gif неизвестен: когда он появится,
			// блок обязан сообщить высоту, иначе список останется с высотой
			// в одну строку.
			connect(movie, &QMovie::resized, this, [this] { notify(); });
		}
		else if (!pixmap.isNull()) {
			label->setPixmap(pixmap);
		}
		else {
			label->setText(block.alt.isEmpty()
				? tr("Изображение недоступно") : block.alt);
			label->setWordWrap(true);
		}

		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	}

	~FormattedImageWidget() override {
		if (movie) {
			movie->stop();
		}
	}

	int heightForWidth(int width) const override {
		if (movie) {
			const QSize size = movie->currentPixmap().size();
			if (size.isEmpty()) {
				return qMax(1, fontMetrics().height() + 4);
			}
			const qreal scale = width > 0
				? qMin(1.0, double(width) / qMax(1, size.width())) : 1.0;
			return qRound(size.height() * scale) + 2;
		}
		if (!pixmap.isNull()) {
			const qreal scale = width > 0
				? qMin(1.0, double(width) / qMax(1, pixmap.width())) : 1.0;
			return qRound(pixmap.height() * scale) + 2;
		}
		return qMax(1, fontMetrics().height() + 4);
	}

	bool hasHeightForWidth() const override {
		return true;
	}

protected:
	void resizeEvent(QResizeEvent* event) override {
		QWidget::resizeEvent(event);
		// Картинка уменьшается под ширину списка, но не увеличивается сверх
		// собственного размера: маленькие стикеры не должны растягиваться.
		if (movie) {
			const QSize size = movie->currentPixmap().size();
			if (size.isEmpty()) {
				return;
			}
			const int target = qMin(width(), size.width());
			movie->setScaledSize(QSize(target,
				qMax(1, size.height() * target / qMax(1, size.width()))));
		}
		applySize();
	}

private:
	void applySize() {
		label->setGeometry(0, 0, width(), qMax(1, heightForWidth(width())));
	}

	QPixmap loadPixmap() const {
		if (!block.data.isEmpty()) {
			QPixmap result;
			if (result.loadFromData(block.data)) {
				return result;
			}
		}
		if (!block.source.isEmpty() && !block.animated) {
			QPixmap result(block.source);
			if (!result.isNull()) {
				return result;
			}
		}
		return QPixmap();
	}

	QMovie* loadMovie() {
		if (!block.data.isEmpty()) {
			device.setData(block.data);
			device.open(QIODevice::ReadOnly);
			auto* result = new QMovie(&device, QByteArray(), this);
			if (result->isValid()) {
				return result;
			}
			delete result;
			device.close();
			device.setData(QByteArray());
		}
		if (!block.source.isEmpty()) {
			return new QMovie(block.source, QByteArray(), this);
		}
		return nullptr;
	}

	FormattedBlocks::ImageBlock block;
	QLabel* label = nullptr;
	QPixmap pixmap;
	QMovie* movie = nullptr;
	QBuffer device;
};

/// Список: нумерованный, маркированный, вложенный и чек-лист.
///
/// Вложенность показывается деревом с открытыми узлами: пользователь может
/// свернуть любую ветку, но по умолчанию видно всё.
class FormattedListWidget final : public QWidget, public HeightNotifier {
public:
	FormattedListWidget(const FormattedBlocks::ListBlock& block,
		const FormattedBlockContext& context, QWidget* parent)
		: QWidget(parent)
		, block(block)
		, context(context) {
		tree = new QTreeWidget(this);
		tree->setObjectName(QStringLiteral("FormattedListTree"));
		tree->setHeaderHidden(true);
		tree->setRootIsDecorated(true);
		tree->setFrameShape(QFrame::NoFrame);
		tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
		tree->setSelectionMode(QAbstractItemView::NoSelection);
		tree->setFocusPolicy(Qt::NoFocus);
		tree->setIndentation(16);
		tree->setWordWrap(true);
		tree->setUniformRowHeights(false);
		tree->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		// Фон дерева прозрачный: список лежит в пузыре сообщения своего
		// цвета, и собственный прямоугольник сломал бы оформление.
		tree->setStyleSheet(QStringLiteral(
			"QTreeWidget#FormattedListTree { background:transparent;"
			" color:%1; border:none; }"
			"QTreeWidget#FormattedListTree::item { background:transparent;"
			" padding:0; }")
			.arg(context.theme.text.name()));
		if (context.theme.textFont.pointSizeF() > 0) {
			tree->setFont(context.theme.textFont);
		}

		buildItems();
		tree->expandAll();
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	}

	int heightForWidth(int width) const override {
		// Высота строк зависит от ширины (перенос текста), поэтому
		// раскладка принудительно пересчитывается под запрошенную ширину:
		// без этого дерево с нулевой шириной отдаёт высоту одной строки.
		return measure(const_cast<FormattedListWidget*>(this), qMax(1, width));
	}

	bool hasHeightForWidth() const override {
		return true;
	}

	QTreeWidget* treeWidget() const {
		return tree;
	}

protected:
	void resizeEvent(QResizeEvent* event) override {
		QWidget::resizeEvent(event);
		tree->setGeometry(0, 0, width(), measure(this, qMax(1, width())));
	}

private:
	/// Высота строки пункта при заданной ширине списка.
	int entryHeight(const QTreeWidgetItem* item, int available) const {
		const QFontMetrics metrics(tree->font());
		int chrome = tree->indentation() * (depthOf(item) + 1) + 8;
		if (item->childCount() > 0) {
			// Место под стрелку раскрытия ветки.
			chrome += tree->indentation();
		}
		if (item->flags() & Qt::ItemIsUserCheckable) {
			chrome += 20;
		}

		const int textWidth = qMax(20, available - chrome);
		const QRect bounds = metrics.boundingRect(QRect(0, 0, textWidth, 1 << 20),
			Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, item->text(0));
		return qMax(metrics.height() + 4, bounds.height() + 4);
	}

	static int depthOf(const QTreeWidgetItem* item) {
		int depth = 0;
		for (auto* parent = item->parent(); parent != nullptr;
			parent = parent->parent()) {
			depth++;
		}
		return depth;
	}

	/// Высота видимых строк и выравнивание высот строк дерева под неё.
	/// Одна формула для раскладки и для отрисовки: если бы их было две,
	/// текст обрезался бы в строках, которые не совпали по высоте.
	int measure(FormattedListWidget* self, int width) const {
		int total = 0;
		for (int index = 0; index < tree->topLevelItemCount(); index++) {
			total += measureItem(self, tree->topLevelItem(index), width);
		}
		return qMax(1, total) + 2;
	}

	int measureItem(FormattedListWidget* self,
		QTreeWidgetItem* item, int width) const {
		const int height = self->entryHeight(item, width);
		// Высоту задаёт наша формула: QTreeWidget иначе считает её по своему
		// содержимому и вышла бы за границы блока.
		item->setSizeHint(0, QSize(-1, height));
		int total = height;
		if (!item->isExpanded()) {
			return total;
		}
		for (int index = 0; index < item->childCount(); index++) {
			total += measureItem(self, item->child(index), width);
		}
		return total;
	}

	/// Текст пункта: маркер списка остаётся в тексте, поэтому нумерация и
	/// вложенность читаются и без отдельных виджетов-маркеров.
	QString entryText(const FormattedBlocks::ListEntry& entry) const {
		QString prefix;
		if (entry.ordered) {
			prefix = QStringLiteral("%1.").arg(entry.number);
		}
		else {
			prefix = QStringLiteral("•");
		}

		QString text;
		for (const auto& run : entry.runs) {
			text += run.stickerId.isEmpty()
				? run.text : QStringLiteral(":%1:").arg(run.stickerId);
		}
		return QStringLiteral("%1  %2").arg(prefix, text);
	}

	void buildItems() {
		QVector<QTreeWidgetItem*> parents;
		for (const auto& entry : block.entries) {
			const int level = qBound(0, entry.level, parents.size());
			parents.resize(level);

			auto* item = new QTreeWidgetItem();
			item->setText(0, entryText(entry));
			QFont font = context.theme.textFont;
			font.setWeight((entry.level == 0) ? QFont::Normal : QFont::Normal);
			item->setFont(0, font);
			item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
			item->setData(0, Qt::UserRole, entry.level);

			if (entry.checkable) {
				// Флажок чек-листа: изменение видно сразу, но ничего не
				// сохраняет — правка пунктов в планах.
				item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
				item->setCheckState(0,
					entry.checked ? Qt::Checked : Qt::Unchecked);
			}

			if (level == 0 || parents.isEmpty()) {
				tree->addTopLevelItem(item);
			}
			else {
				parents.last()->addChild(item);
			}

			parents.append(item);
		}
	}

	FormattedBlocks::ListBlock block;
	FormattedBlockContext context;
	QTreeWidget* tree = nullptr;
};

/// Подставка блока: держит виджет содержимого и считает высоту.
class BlockHost final : public FormattedBlockWidget {
public:
	BlockHost(const FormattedBlocks::Block& block,
		const FormattedBlockContext& context, QWidget* content,
		QWidget* parent)
		: FormattedBlockWidget(block, context, parent) {
		setContentWidget(content);
		// Содержимое узнаёт настоящую высоту позже — передаём эту новость
		// владельцу списка.
		if (auto* notifier = dynamic_cast<HeightNotifier*>(content)) {
			notifier->changed = [this] { emitContentHeightChanged(); };
		}
	}

	int heightForWidth(int width) const override {
		if (const QWidget* content = contentWidget()) {
			return content->hasHeightForWidth()
				? content->heightForWidth(qMax(1, width))
				: content->height();
		}
		return 1;
	}

protected:
	void resizeEvent(QResizeEvent* event) override {
		FormattedBlockWidget::resizeEvent(event);
		if (auto* content = contentWidget()) {
			content->setGeometry(0, 0, width(), qMax(1, heightForWidth(width())));
		}
	}
};

} // namespace

FormattedBlockWidget* createFormattedBlockWidget(
	const FormattedBlocks::Block& block, const FormattedBlockContext& context,
	QWidget* parent) {
	QWidget* content = nullptr;
	if (const auto* text = std::get_if<FormattedBlocks::TextBlock>(&block.content)) {
		content = new FormattedTextWidget(*text, context, parent);
	}
	else if (const auto* code
		= std::get_if<FormattedBlocks::CodeBlock>(&block.content)) {
		content = new FormattedCodeWidget(*code, context, parent);
	}
	else if (const auto* table
		= std::get_if<FormattedBlocks::TableBlock>(&block.content)) {
		content = new FormattedTableWidget(*table, context, parent);
	}
	else if (const auto* image
		= std::get_if<FormattedBlocks::ImageBlock>(&block.content)) {
		content = new FormattedImageWidget(*image, parent);
	}
	else if (const auto* list
		= std::get_if<FormattedBlocks::ListBlock>(&block.content)) {
		content = new FormattedListWidget(*list, context, parent);
	}

	if (!content) {
		return nullptr;
	}

	return new BlockHost(block, context, content, parent);
}
