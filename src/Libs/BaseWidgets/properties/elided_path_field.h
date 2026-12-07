#pragma once
#include <QString>
#include <QWidget>

class QEvent;
class QLabel;
class QResizeEvent;
class QToolButton;

/// Поле значения с эллипсисом по центру и кнопкой копирования.
///
/// Длинный путь или адрес не задаёт минимальную ширину панели: у поля и его
/// метки политика QSizePolicy::Ignored по горизонтали, а текст сокращается
/// QFontMetrics::elidedText по фактической ширине. Полный текст хранится
/// в подсказке и копируется в буфер обмена кнопкой.
///
/// Виджет только показывает значение — редактирование выполняет владелец.
/// Применяется в панели «Свойства» там, где значение может быть длиннее
/// панели: путь документа в редакторе, адрес запроса fetch-api, полное имя
/// контекста документа.
///
/// Пример подключения в редакторе свойств документа:
///
/// ```cpp
/// auto* path = new ElidedPathField(widget);
/// path->setObjectName(QStringLiteral("PagedDocumentPath"));
/// path->setText(QDir::toNativeSeparators(d->path));
/// form->addRow(tr("Файл:"), path);
/// ```
class ElidedPathField : public QWidget {
	Q_OBJECT
public:
	explicit ElidedPathField(QWidget* parent = nullptr);
	~ElidedPathField() override;

	/// Полный (не сокращённый) текст значения.
	QString text() const;

	/// Показывает значение: на экране эллипсис, в подсказке и при копировании —
	/// полный текст.
	void setText(const QString& text);

	/// Текст, который показывается вместо пустого значения (по умолчанию «—»).
	QString placeholderText() const;
	void setPlaceholderText(const QString& placeholder);

	/// Пояснение к значению: показывается в подсказке перед полным текстом.
	QString hint() const;
	void setHint(const QString& hint);

	/// Метка с сокращённым текстом — для стилей и тестов.
	QLabel* label() const;

	/// Кнопка копирования — для стилей и тестов.
	QToolButton* copyButton() const;

	/// Скрыть кнопку копирования: поле-подпись (например, заголовок панели).
	void setCopyButtonVisible(bool visible);

signals:
	/// Полный текст скопирован в буфер обмена.
	void textCopied(const QString& text);

protected:
	void resizeEvent(QResizeEvent* event) override;
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	/// Сокращает текущий текст по фактической ширине метки.
	void updateElidedText();
	void updateToolTip();
	void copyToClipboard();

	QLabel* _label = nullptr;
	QToolButton* _copyButton = nullptr;
	QString _text;
	QString _placeholderText;
	QString _hint;
};
