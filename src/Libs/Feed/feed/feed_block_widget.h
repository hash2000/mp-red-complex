#pragma once
#include "Libs/Feed/formats/feed_card_format.h"
#include "Libs/EngineAbstractions/scripting/parser/markdown/markdown_blocks.h"
#include "Libs/Feed/feed/feed_theme.h"

#include <QByteArray>
#include <QPixmap>
#include <QVariant>
#include <QVector>
#include <QWidget>

#include <functional>
#include <memory>

class HighlightTheme;
class LanguageService;
class QAction;
class QMenu;

namespace Feed {

class IFeedCardFormat;

/// Поставщик картинки стикера по имени.
///
/// Лента не знает, где лежат стикеры: она спрашивает поставщика, а тот читает
/// общую базу стикеров или кеш медиа. Сейчас стикер-паки живут одной базой,
/// поэтому имя стикера однозначно.
using StickerProvider = std::function<QPixmap(const QString&)>;

/// Байты медиа по источнику (`media:<hash>`, путь и т.п.). Лента не знает, где
/// лежат файлы; поставщик может инициировать фоновую сетевую подгрузку.
using MediaProvider = std::function<QByteArray(const QString& source)>;

/// Открыть видео по явному запросу пользователя (например, системным
/// проигрывателем). Без обработчика блок открывает `source` через QDesktopServices.
using MediaOpenHandler = std::function<void(const QString& source)>;

/// Открыть файл по явному запросу: источник (`media:<hash>` или путь) и
/// исходное имя файла, чтобы получатель сохранил правильное расширение.
using FileOpenHandler = std::function<void(const QString& source,
	const QString& fileName)>;

/// Данные медиа-стикера (картинка, gif или короткое видео) из базы паков.
struct StickerMedia {
	QByteArray data;
	QString mime;
	QString packName;
	QString name;
};

/// Полный медиа-контент стикера (для gif-анимации и видео, а не только кадра).
using StickerMediaProvider = std::function<StickerMedia(const QString& token)>;
using StickerOpenHandler = std::function<void(const StickerMedia& media)>;

/// Общее окружение отрисовки блоков: оформление, подсветка и стикеры.
///
/// Собирается один раз для ленты и передаётся каждому блоку: так чат, журнал
/// и просмотрщик отчётов показывают содержимое одинаково.
struct BlockContext {
	Theme theme;
	const HighlightTheme* highlightTheme = nullptr;
	const LanguageService* languages = nullptr;
	StickerProvider stickers;
	StickerMediaProvider stickerMedia;
	StickerOpenHandler openStickerMedia;
	MediaProvider media;
	MediaOpenHandler openMedia;
	FileOpenHandler openFile;
	/// Размеры блочного стикера (`Markdown::StickerBlock`) в пикселях: предел
	/// ширины и высоты самой картинки (сохраняет пропорции) и высота заглушки,
	/// пока картинка недоступна. Задаёт потребитель (у чата — `chat.yaml`).
	int stickerMaxWidth = 200;
	int stickerMaxHeight = 200;
	int stickerPlaceholderHeight = 120;
	/// Формат получения данных карточки наружу (копирование, сериализация
	/// выделения). Не владеет указателем: формат живёт дольше виджетов.
	/// Формата по умолчанию в библиотеке нет: `nullptr` отдаёт простой текст.
	const IFeedCardFormat* format = nullptr;
	/// Потребительские пункты контекстного меню карточки: получает меню и
	/// `Card::data`. Обработчик выбора — `handleContextMenuAction`.
	std::function<void(QMenu*, const QVariant&)> extendContextMenu;
	/// Разбор пункта, добавленного `extendContextMenu`; true — пункт обработан.
	std::function<bool(QAction*, const QVariant&)> handleContextMenuAction;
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
/// выделяемого текста (код, картинка) отвечает значениями по умолчанию и в
/// выделение не попадает; таблица и список выделяются построчно.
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

	/// Виджеты внутри блока, которые получают мышиные события вместо самого
	/// блока: таблица и список держат свои виджеты, и жест приходит в них,
	/// а не в блок. Карточка вешает фильтр на каждый из них.
	virtual QVector<QWidget*> pointerTargets() const;

	/// Брать ли нажатие в выделение. Блок, у которого в этой точке своё
	/// действие (флажок чек-листа, стрелка раскрытия ветки), отвечает
	/// `false`: жест проходит мимо карточки, иначе эти элементы перестали
	/// бы работать. Точка — в координатах блока.
	virtual bool acceptsPointerPress(const QPoint& point) const;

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
