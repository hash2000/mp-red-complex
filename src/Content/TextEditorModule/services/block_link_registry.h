#pragma once
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>

class PagedTextDocument;

/// Связь редактора блока с основным документом.
///
/// Блок — это отдельный документ, но сохранение должно попадать в буфер
/// родителя, а не в отдельный файл. Реестр хранит живые родительские
/// документы по id сессии; после перезапуска блок ждёт, пока родитель
/// восстановится, и подключается по сигналу `parentAvailable`.
class BlockLinkRegistry final : public QObject {
	Q_OBJECT
public:
	void registerParent(const QString& sessionId, PagedTextDocument* document);
	void unregisterParent(const QString& sessionId, PagedTextDocument* document);
	PagedTextDocument* parent(const QString& sessionId) const;

signals:
	void parentAvailable(const QString& sessionId);

private:
	QHash<QString, QPointer<PagedTextDocument>> parents;
};
