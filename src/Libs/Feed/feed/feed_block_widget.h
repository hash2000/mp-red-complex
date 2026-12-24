#pragma once
#include "Libs/Engine/scripting/parser/markdown/markdown_blocks.h"
#include "Libs/Feed/feed/feed_theme.h"

#include <QPixmap>
#include <QWidget>

#include <functional>
#include <memory>

class HighlightTheme;
class LanguageService;

namespace Feed {

/// Поставщик картинки стикера по имени.
///
/// Лента не знает, где лежат стикеры: она спрашивает поставщика, а тот читает
/// общую базу стикеров или кеш медиа. Сейчас стикер-паки живут одной базой,
/// поэтому имя стикера однозначно.
using StickerProvider = std::function<QPixmap(const QString&)>;

/// Общее окружение отрисовки блоков: оформление, подсветка и стикеры.
///
/// Собирается один раз для ленты и передаётся каждому блоку: так чат, журнал
/// и просмотрщик отчётов показывают содержимое одинаково.
struct BlockContext {
	Theme theme;
	const HighlightTheme* highlightTheme = nullptr;
	const LanguageService* languages = nullptr;
	StickerProvider stickers;
};

/// Отступ содержимого блока от края карточки.
constexpr int kBlockMargin = 2;

/// Один блок содержимого, отрисованный Qt-виджетом в режиме чтения.
///
/// Блок отвечает за свою высоту при заданной ширине: текст переносится,
/// таблица разлагает строки, код индексируется асинхронно. Владелец (лента)
/// ставит виджет в свою раскладку и слушает `contentHeightChanged`.
///
/// Раскладка карточки ручная (`CardWidget::placeParts`), поэтому блок не
/// кладёт содержимое в `QLayout`: менеджер раскладки перебил бы высоту,
/// посчитанную по содержимому.
///
/// Выделение текста ведёт карточка: она спрашивает у блока текст, позицию
/// под точкой и кусок диапазона, а блок только рисует подсветку. Блок без
/// выделяемого текста (код, таблица, картинка, список) отвечает значениями
/// по умолчанию и в выделение не попадает.
class BlockWidget : public QWidget {
	Q_OBJECT

public:
	explicit BlockWidget(const Markdown::Block& block,
		const BlockContext& context, QWidget* parent = nullptr);
	~BlockWidget() override;

	const Markdown::Block& block() const;
	const BlockContext& context() const;

	/// Высота блока при заданной ширине. Считает сам блок, поэтому метод
	/// обязателен: у каждого вида содержимого своя формула.
	int heightForWidth(int width) const override = 0;
	bool hasHeightForWidth() const override;
	QSize sizeHint() const override;

	/// Выделяемый текст блока в том виде, в каком он попадает в буфер обмена.
	/// Блоки без выделения отвечают `false` и пустой строкой.
	virtual bool hasSelectableText() const;
	virtual QString selectableText() const;
	/// Позиция в тексте блока под точкой в координатах блока.
	virtual int positionAt(const QPoint& point) const;
	/// Кусок текста диапазона: конец не входит.
	virtual QString selectedText(int from, int to) const;
	/// Показать подсветку диапазона; `from >= to` снимает выделение.
	virtual void setSelectionRange(int from, int to);

protected:
	/// Сообщить владельцу, что высота при прежней ширине изменилась:
	/// закончилась индексация кода, пришёл первый кадр gif, таблица
	/// разложила строки. Владелец пересчитает раскладку.
	void notifyHeightChanged();

signals:
	/// Высота содержимого при той же ширине стала другой.
	void contentHeightChanged();

private:
	class Private;
	std::unique_ptr<Private> d;
};

/// Создать виджет блока: текст, заголовок, код, таблица, картинка или
/// список. Тип выбирается по содержимому; nullptr — блок неизвестен.
BlockWidget* createBlockWidget(const Markdown::Block& block,
	const BlockContext& context, QWidget* parent = nullptr);

} // namespace Feed
