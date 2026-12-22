#pragma once
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantMap>

/// Описание открытого документа для восстановления после перезапуска.
///
/// Хранится в базе `documents`. Помимо типа и заголовка записываются
/// переменные контекста, которые тип объявил восстановимыми
/// (`IDocumentMetadata::restoreVariables`), и их mime-типы. Документ без
/// метаданных восстанавливается по собственным переменным контекста.
struct DocumentSession {
	/// Идентификатор документа (он же id виджета в MainWindow).
	QString documentId;
	/// Тип зоны: `document`, `side-panel` или `bottom-panel`.
	QString kind = QStringLiteral("document");
	QString className;
	QString xtype;
	QString title;
	QString glyph;
	/// Порядок вкладки; -1 — порядок не задан.
	int order = -1;
	/// Значения переменных контекста.
	QVariantMap variables;
	/// Mime-типы переменных (по имени, несколько типов через запятую).
	QMap<QString, QStringList> variableMimeTypes;
};

/// Хранилище сессий документов (база `documents`).
///
/// Сохраняет набор открытых документов целиком: запись выполняется при
/// завершении приложения, чтение — при следующем запуске. Пустой набор
/// означает, что восстанавливать нечего.
class IDocumentSessions {
public:
	IDocumentSessions() = default;
	virtual ~IDocumentSessions() = default;

	/// Заменить сохранённый набор сессий.
	virtual bool saveSessions(const QList<DocumentSession>& sessions,
		QString* error = nullptr) = 0;

	/// Прочитать сохранённый набор; сортировка — по порядку вкладок.
	virtual QList<DocumentSession> loadSessions(QString* error = nullptr) = 0;

	/// Удалить сохранённый набор.
	virtual bool clearSessions(QString* error = nullptr) = 0;

	/// Последняя ошибка (диагностика).
	virtual QString lastError() const = 0;
};
