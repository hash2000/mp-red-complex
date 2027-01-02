#pragma once
#include "Libs/EngineAbstractions/scripting/command_context/document_rule.h"

#include <QObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <memory>

class CommandController;
class ContextBuffer;
class IContextInterceptor;
class ServicesRegistry;

class CommandContext : public QObject, public std::enable_shared_from_this<CommandContext> {
	Q_OBJECT
public:
	/// Как переменные текущего контекста соотносятся с переменными базового контекста.
	/// Режим — базовая политика хранения; правила роли документа
	/// (см. IContextInterceptor) имеют приоритет над ним.
	enum class VariablesMode {
		Lazy,      ///< читает из базового, при записи создаёт свою копию
		Mutable,   ///< читает и пишет общую переменную базового контекста
		ReadOnly,  ///< только чтение, запись запрещена
		Atomic,    ///< при переключении получает свою копию и дальше живёт отдельно
	};

	/// Где хранить выгруженные страницы буфера (кеш несохранённого текста).
	/// Хранилище подставляет сервис `ITextBufferStorage`: база данных модуля
	/// (по умолчанию) либо временный файл.
	enum class BufferStorage {
		Default,   ///< как настроено в конфигурации модуля
		Database,  ///< база данных (если доступна, иначе временный файл)
		Temporary, ///< временный файл, база не используется
	};

	/// Правила контекста: приоритетнее VariablesMode (см. IContextInterceptor).
	/// Контекст без явных правил использует стандартный interceptor —
	/// текущее поведение системы.
	void setInterceptor(std::unique_ptr<IContextInterceptor> interceptor);
	const IContextInterceptor* interceptor() const;

	explicit CommandContext(CommandController* commandController, std::shared_ptr<CommandContext> parentContext, const QString& name, QObject* parent = nullptr);
	~CommandContext() override;

	// Доступ к основным компонентам приложения
	CommandController* commandController() const;

	QString name() const;
	QString nameSpace() const;
	/// Namespace зарегистрированных контекстов. `alive = true` (по умолчанию) —
	/// только живые; `false` включает записи, чьи владельцы уже уничтожены
	/// (диагностика и тесты очистки).
	QStringList nameSpaces(bool alive = true) const;

	bool isGlobalContext() const;
	std::shared_ptr<CommandContext> parentContext() const;
	std::shared_ptr<CommandContext> globalContext() const;
	/// Создать дочерний контекст с именем `name`.
	/// По умолчанию он регистрируется в глобальном дереве по namespace.
	/// `registerInTree = false` — временный контекст: он живёт только у
	/// владельца и не находится через `context(ns)`. Так создаётся контекст
	/// команды: повторные вызовы не конфликтуют по namespace, а команда с
	/// именем scope (например `documents`) не подменяет сам scope.
	std::shared_ptr<CommandContext> createScopedContext(const QString& name,
		bool registerInTree = true);
	std::shared_ptr<CommandContext> context(const QString& ns) const;
	/// Живые зарегистрированные прямые потомки; без передачи постоянного владения.
	/// Мёртвые записи (владелец уничтожил контекст) не возвращаются.
	QList<std::shared_ptr<CommandContext>> childContexts() const;

	// Переменные контекста. Имя может содержать точки: "wal.checkInterval".
	/// Переменная хранится одной записью (`QVariant` + mime-типы), а имена —
	/// ключи этой записи: алиас и оригинал равноправны и перечисляются оба.
	void setVariablesMode(VariablesMode mode);
	VariablesMode variablesMode() const;

	/// Запись переменной. false — контекст открыт только для чтения либо
	/// операцию запрещают правила контекста.
	bool setVariable(const QString& name, const QVariant& value);
	/// Удаление собственной переменной контекста. false — переменной нет,
	/// контекст открыт только для чтения либо удаление запрещено правилами.
	bool removeVariable(const QString& name);
	bool hasVariable(const QString& name) const;
	QVariant variable(const QString& name, const QVariant& defaultValue = QVariant()) const;
	/// Видимые переменные: базовые (с учётом режима) и собственные.
	QVariantMap variables() const;
	QStringList variableNames() const;
	/// Только собственные переменные контекста, без унаследованных.
	QVariantMap ownVariables() const;

	/// Mime-тип значения переменной (используется командами для разбора параметров).
	/// Несколько mime-типов в строковом виде разделяются запятыми.
	void setVariableMimeType(const QString& name, const QString& mimeType);
	QString variableMimeType(const QString& name, const QString& defaultValue = QString()) const;

	/// Mime-типы значения переменной: их может быть несколько (служебные
	/// пометки shared/context-variable вместе с типом значения). Пустой
	/// список снимает mime-тип.
	void setVariableMimeTypes(const QString& name, const QStringList& mimeTypes);
	/// Разобранный набор mime-типов переменной; пустой — mime-тип не задан.
	QStringList variableMimeTypes(const QString& name) const;

	// --------------------------------------------------------- алиасы имён
	/// Второе имя переменной: после вызова `alias` и `target` — ключи одного
	/// значения (общая запись), поэтому читать и писать можно по любому из
	/// них, а перечисление переменных показывает оба имени. Оригинал и алиас
	/// не различаются. Если `target` ещё нет, запись создаётся пустой.
	bool setVariableAlias(const QString& alias, const QString& target);
	/// Убрать второе имя (если на запись ссылаются другие имена, значение
	/// остаётся у них).
	void removeVariableAlias(const QString& alias);

	/// То же для буферов: `alias` и `target` — ключи одного буфера.
	/// Буфер должен уже существовать, иначе возвращается false.
	bool setBufferAlias(const QString& alias, const QString& target);
	void removeBufferAlias(const QString& alias);

	// -------------------------------------------------------------- буферы
	/// Именованные буферы контекста. Буфер — самостоятельная сущность
	/// (ContextBuffer), которая передаётся между контекстами по ссылке:
	/// `setBuffer` и `buffer` работают с `std::shared_ptr`, а данные не
	/// копируются. Независимую копию даёт `copyBuffer`/`ContextBuffer::clone`.
	///
	/// Отношение буферов к базовому контексту задаёт VariablesMode, как и
	/// у переменных: Lazy видит базовый буфер и при записи делает свою
	/// запись; Mutable пишет общий буфер базового контекста; ReadOnly
	/// запрещает запись; Atomic при переключении получает копии.
	///
	/// Запись буфера. false — буфер не задан, контекст открыт только для
	/// чтения либо операцию запрещают правила контекста.
	/// Вызывается хранилище по умолчанию (`BufferStorage::Default`): так
	/// старый код и тесты продолжают работать без указания режима.
	bool setBuffer(const QString& name, const std::shared_ptr<ContextBuffer>& buffer);
	/// Запись буфера с выбором хранилища кеша.
	///
	/// `Default` — как настроено в конфигурации модуля (`ITextBufferStorage`),
	/// `Database` — база данных (если доступна), `Temporary` — временный файл.
	/// Подключение хранилища выполняет сам буфер: он получает его от сервиса
	/// и сохраняет при `reset()`, поэтому правки не теряются при перечитывании
	/// файла. false — буфер не записан (причина та же, что у перегрузки выше).
	bool setBuffer(const QString& name, const std::shared_ptr<ContextBuffer>& buffer,
		BufferStorage storage);
	/// Удаление собственного буфера контекста. false — буфера нет,
	/// контекст открыт только для чтения либо удаление запрещено правилами.
	bool removeBuffer(const QString& name);
	bool hasBuffer(const QString& name) const;
	/// Буфер по имени: собственный либо унаследованный от базового контекста
	/// (с учётом режима). nullptr — буфера нет.
	std::shared_ptr<ContextBuffer> buffer(const QString& name) const;
	/// Видимые буферы (с учётом наследования), по алфавиту.
	QStringList bufferNames() const;
	/// Только собственные буферы контекста, без унаследованных.
	QStringList ownBufferNames() const;

	/// Полное копирование буфера: `fromName` (собственный или унаследованный)
	/// → `toName` в этом контексте. Существующий `toName` заменяется копией,
	/// а изменения копии не влияют на исходный буфер. Mime-типы и курсоры
	/// копируются вместе с данными.
	bool copyBuffer(const QString& fromName, const QString& toName);

	/// Mime-типы буфера хранятся в самом буфере, поэтому дочерний контекст
	/// может их изменить — это увидят все владельцы того же буфера.
	/// false — буфера с таким именем нет.
	bool setBufferMimeTypes(const QString& name, const QStringList& mimeTypes);
	bool setBufferMimeType(const QString& name, const QString& mimeType);
	QStringList bufferMimeTypes(const QString& name) const;
	/// Набор mime-типов строкой через запятую.
	QString bufferMimeType(const QString& name,
		const QString& defaultValue = QString()) const;

	// -------------------------------------------------------------------- события
	/// Отправить событие контекста: на него подписаны документы.
	void fireEvent(const QString& eventName);
	/// Имя события, которое отправляется по завершении пакета переменных.
	static const QString& variablesBatchCompleteEvent();
	/// Имя события, которое документ отправляет после успешного сохранения.
	static const QString& documentSaveCompleteEvent();

	// ------------------------------------------------- пакетное изменение переменных
	/// Начать пакетное изменение переменных: сигналы на отдельные переменные
	/// не рассылаются, а их имена копятся в changedVariables().
	void beginVariablesBatch();
	/// Завершить пакет: вместо отдельных сигналов отправляется событие
	/// `variables.batch.complete`.
	void endVariablesBatch();
	bool isVariablesBatchActive() const;
	/// Изменённые за пакет переменные. Вне пакета список пуст.
	QStringList changedVariables() const;

	// ---------------------------------------------------------------- документы
	/// Контекст документов, созданных этим контекстом (`{nameSpace}.documents`).
	/// Создаётся лениво и переиспользуется. Контекст открыт только для чтения:
	/// документы не могут менять системные параметры.
	std::shared_ptr<CommandContext> documentsContext();

	/// Корневой контекст системных настроек `.options`. Создаётся лениво
	/// один на приложение и всегда в глобальном контексте; режим — Mutable.
	std::shared_ptr<CommandContext> optionsContext();

	/// Контекст документа по его идентификатору среди документов этого контекста.
	std::shared_ptr<CommandContext> documentContext(const QString& documentId) const;

	/// Создаёт контекст документа по правилам роли DocumentRule.
	/// Обычный документ получает `{documents}.{documentId}`; документ
	/// системных настроек — корневой контекст `.options`.
	/// Повторный вызов для того же id возвращает существующий контекст.
	/// При создании в контексте документов испускается documentAttached().
	std::shared_ptr<CommandContext> createDocumentContext(const QString& documentId,
		DocumentRule rule = DocumentRule::Document);

	/// true, если этот контекст является контекстом документа
	/// (его родитель — контекст `documents`).
	bool isDocumentContext() const;
	/// Идентификатор документа (имя контекста) либо пустая строка.
	QString documentId() const;
	/// Ближайший контекст документа, в который вложен текущий (или сам текущий).
	/// Для контекста команды из документа это документ, вызвавший команду.
	std::shared_ptr<CommandContext> owningDocumentContext() const;

	/// Удаляет из дерева контекстов записи, которые уже никто не держит
	/// (владелец уничтожил контекст). Обход начинается от глобального
	/// контекста по всем вложенным. Возвращает количество удалённых записей.
	int pruneDeadContexts();

public slots:
	/// Уведомления о жизненном цикле документов.
	void notifyDocumentAttached(const QString& documentId);
	void notifyDocumentActivated(const QString& documentId);
	void notifyDocumentDeactivated();
	void notifyDocumentInvoked(const QString& documentId);

signals:
	/// Изменилось значение переменной контекста.
	void variableChanged(const QString& contextName, const QString& variableName,
		const QVariant& oldValue, const QVariant& newValue);

	/// Буфер контекста создан, заменён, удалён или у него изменены
	/// mime-типы. Изменение содержимого самого буфера сигналом не является:
	/// буфер общий, а его правки выполняются методами ContextBuffer.
	void bufferChanged(const QString& contextName, const QString& bufferName);

	/// Сработало событие контекста (см. fireEvent); документы следят за ним.
	void eventFired(const QString& eventName);

	/// В контексте документов появился документ (документ создал документ).
	void documentAttached(const QString& documentId);

	/// Документ стал активным (выбран вкладкой либо показан в зоне).
	void documentActivated(const QString& documentId);

	/// Документ перестал быть активным.
	void documentDeactivated();

	/// Другой документ вызвал этот документ (например, открыл панель свойств).
	void documentInvoked(const QString& documentId);

private:
	void registerContext(const QString& ns, std::weak_ptr<CommandContext> context);
	/// Чистит реестр этого контекста и рекурсивно — реестры живых детей.
	int pruneDeadSubtree();
	/// Корневой контекст по имени scope (`documents`, `options`, прочие).
	std::shared_ptr<CommandContext> namedScope(const QString& scopeName);

private:
	class Private;
	std::unique_ptr<Private> d;
};
