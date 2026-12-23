#pragma once
#include "Libs/BaseWidgets/formatted_list/formatted_blocks.h"
#include "Libs/BaseWidgets/formatted_list/formatted_list_theme.h"

#include <QPixmap>
#include <QWidget>

#include <functional>
#include <memory>

class HighlightTheme;
class LanguageService;
class QResizeEvent;

/// Поставщик картинки стикера по имени.
///
/// Список не знает, где лежат стикеры: он спрашивает поставщика, а тот
/// читает общую базу стикеров или кеш медиа.
using FormattedStickerProvider = std::function<QPixmap(const QString&)>;

/// Общее окружение отрисовки блоков: оформление, подсветка и стикеры.
///
/// Собирается один раз для списка и передаётся каждому блоку, поэтому
/// элементы чата, заметки и просмотрщик отчётов выглядят одинаково.
struct FormattedBlockContext {
	FormattedListTheme theme;
	const HighlightTheme* highlightTheme = nullptr;
	const LanguageService* languages = nullptr;
	FormattedStickerProvider stickers;
};

/// Один блок форматированного списка, отрисованный Qt-виджетом.
///
/// Общий предок элементов: блок отвечает за высоту при заданной ширине, а
/// владелец вставляет виджет в свою раскладку. Содержимое только читается:
/// правки не предполагаются, но выделение и копирование текста работают.
class FormattedBlockWidget : public QWidget {
	Q_OBJECT

public:
	explicit FormattedBlockWidget(const FormattedBlocks::Block& block,
		const FormattedBlockContext& context, QWidget* parent = nullptr);
	~FormattedBlockWidget() override;

	const FormattedBlocks::Block& block() const;
	const FormattedBlockContext& context() const;

	/// Высота, при которой содержимое видно целиком при заданной ширине.
	/// Виджет растягивается по ширине и получает её как фиксированную.
	int heightForWidth(int width) const override;
	bool hasHeightForWidth() const override;
	QSize sizeHint() const override;

protected:
	/// Виджет с содержимым блока; владение переходит блоку.
	void setContentWidget(QWidget* widget);
	QWidget* contentWidget() const;

	/// Сообщить владельцу, что высота при прежней ширине изменилась
	/// (закончилась индексация кода, пришёл первый кадр gif, применилась
	/// подсветка). Владелец пересчитает раскладку списка.
	void emitContentHeightChanged();

	void resizeEvent(QResizeEvent* event) override;

signals:
	/// Высота содержимого при той же ширине стала другой.
	void contentHeightChanged();

private:
	class Private;
	std::unique_ptr<Private> d;
};

/// Создать виджет для блока: текст, код, таблица, картинка или список.
/// Тип виджета выбирается по содержимому блока; nullptr — блок неизвестен.
FormattedBlockWidget* createFormattedBlockWidget(
	const FormattedBlocks::Block& block, const FormattedBlockContext& context,
	QWidget* parent = nullptr);
