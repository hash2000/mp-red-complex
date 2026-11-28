#pragma once
#include "Content/DatabaseModule/models/database_info.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/i_lazy_tree_data_provider.h"

#include <QObject>
#include <QString>

#include <memory>

class DatabasesService;

/// Сервис системного маршрутизатора.
///
/// Принимает поставщика данных и выполняет операции над узлами:
/// создание, переименование, перемещение, удаление и выборку. Поставщик
/// отвечает только за хранение и ленивую загрузку узлов.
///
/// В приложении сервис создаётся с `DatabasesService` и сам открывает базы
/// типа `system_router`: выбранную базу можно переключить методом
/// setDatabase(). Базы одного типа отличаются файлом и именем.
class SystemRouterService : public QObject {
	Q_OBJECT
public:
	explicit SystemRouterService(ILazyNodesDataProvider* provider, QObject* parent = nullptr);
	explicit SystemRouterService(DatabasesService* databases,
		const QString& database = QString(), QObject* parent = nullptr);
	~SystemRouterService() override;

	ILazyNodesDataProvider* dataProvider() const;

	DatabasesService* databasesService() const;
	/// Имя активной базы; пустая строка — сервис работает с внешним
	/// поставщиком без базы.
	QString database() const;
	/// Базы типа `system_router` для выбора. Пусто — сервис без реестра.
	QList<DatabaseInfo> availableDatabases() const;

	/// Переключить сервис на другую базу того же типа. false — база не
	/// найдена, другого типа или реестр недоступен (см. lastError()).
	bool setDatabase(const QString& name);

	LazyTreeNodeList rootNodes() const;
	LazyTreeNodeList allNodes() const;
	LazyTreeNodeList children(const QVariant& parentId) const;
	LazyTreeNodeList search(const QString& text) const;
	LazyTreeNodePtr item(const QVariant& id) const;

	/// Создать узел; nullptr — операция не выполнена (см. lastError()).
	LazyTreeNodePtr createItem(const QVariant& parentId, const QString& name,
		const QVariantMap& properties = {});

	bool updateItem(const LazyTreeNodePtr& node);
	bool renameItem(const QVariant& id, const QString& name);
	bool moveItem(const QVariant& id, const QVariant& parentId);
	bool removeItem(const QVariant& id);

	/// Признак «узел всегда открыт»: при загрузке дерева такой узел
	/// раскрывается сразу вместе с вложенными узлами.
	bool setAlwaysExpanded(const QVariant& id, bool alwaysExpanded);

	QString lastError() const;

signals:
	void errorOccurred(const QString& message);
	void itemChanged(const QVariant& id);
	/// Сервис переключился на другую базу: деревья и документы перечитывают
	/// данные.
	void databaseChanged(const QString& name);

private:
	class Private;
	std::unique_ptr<Private> d;
};
