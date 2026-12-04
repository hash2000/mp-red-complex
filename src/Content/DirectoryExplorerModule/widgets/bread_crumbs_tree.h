#pragma once
#include "Content/DirectoryExplorerModule/models/directory_address.h"

#include <QWidget>

#include <memory>

class DirectoryExplorerService;
class QLineEdit;

/// Адресная строка панели в виде «хлебных крошек».
///
/// Каждый элемент пути — кнопка, переход по ней перемещает панель. Между
/// элементами стоит значок ▶ (как раскрыватель в дереве): по нажатию
/// открывается список соседних каталогов текущего уровня, поэтому папку
/// можно выбрать мышью, не набирая путь. Кнопка ✎ (или Ctrl+L) переводит
/// строку в режим ручного ввода: путь можно дописать или заменить целиком;
/// относительный путь разрешается от текущего адреса панели.
class BreadCrumbsTree : public QWidget {
	Q_OBJECT
public:
	explicit BreadCrumbsTree(DirectoryExplorerService* service,
		QWidget* parent = nullptr);
	~BreadCrumbsTree() override;

	void setAddress(const DirectoryAddress& address);
	DirectoryAddress address() const;

	/// Адрес поиска `search://...` (без префикса): путь каталога показывается
	/// крошками, а в поле ввода и в комбобоксе — источник `search` и этот адрес.
	void setSourceAddress(const QString& payload);
	void clearSourceAddress();
	QString sourceAddress() const;
	QString sourceName() const;
	/// Путь внутри подсистемы (без префикса) — то, что видно в поле ввода.
	QString pathText() const;
	void startEditing();
	void cancelEditing();
	bool isEditing() const;

	/// Учитывать скрытые каталоги в меню соседей (как в панели).
	void setShowHidden(bool showHidden);
	bool showHidden() const;

	QLineEdit* lineEdit() const;

signals:
	/// Выбран адрес (клик по элементу пути, меню или ручной ввод).
	void addressActivated(const DirectoryAddress& address);
	/// Введён адрес с указанной подсистемой: `scheme` и путь внутри неё.
	void addressTyped(const QString& scheme, const QString& text);
	void errorOccurred(const QString& message);
	void panelSwitchRequested(bool forward);

protected:
	void mouseDoubleClickEvent(QMouseEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;
	void showEvent(QShowEvent* event) override;
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
