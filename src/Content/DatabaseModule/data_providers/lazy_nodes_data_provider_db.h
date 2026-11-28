#pragma once
#include "Libs/BaseWidgets/tree_view/lazy_load/i_lazy_tree_data_provider.h"

#include <QString>
#include <memory>

class DatabasesService;

/// Поставщик узлов дерева для типовой таблицы SQLite.
///
/// Ожидаемая структура таблиц (`<table>` — имя таблицы узлов):
///   <table> (
///     id        INTEGER PRIMARY KEY AUTOINCREMENT
///     parent_id INTEGER NULL REFERENCES <table>(id) ON DELETE CASCADE
///     name      TEXT NOT NULL
///     expanded  INTEGER NOT NULL DEFAULT 0 — признак «узел всегда открыт»
///   )
///   <table>_properties (
///     source_id INTEGER NOT NULL REFERENCES <table>(id) ON DELETE CASCADE
///     name      TEXT NOT NULL
///     value     TEXT
///     PRIMARY KEY (source_id, name)
///   )
///   <table>_properties_mime_types (
///     source_id     INTEGER NOT NULL
///     property_name TEXT NOT NULL
///     name          TEXT NOT NULL
///     PRIMARY KEY (source_id, property_name, name)
///     FOREIGN KEY (source_id, property_name)
///       REFERENCES <table>_properties(source_id, name) ON DELETE CASCADE
///   )
///
/// Свойства узла хранятся построчно, а не JSON-объектом в колонке `data`:
/// значение — в `<table>_properties.value`, mime-типы — в
/// `<table>_properties_mime_types.name`. Порядок mime-типов значим (первый
/// задаёт редактор значения), поэтому при чтении он восстанавливается по
/// порядку вставки строк (rowid). Значения свойств пишутся текстом как есть:
/// отдельных записей-блоков и ссылок на них нет.
///
/// Узлы с expanded = 1 загружаются сразу вместе с вложенными узлами, поэтому
/// при загрузке дерева пользователь видит раскрытыми «важные» для него ветки.
/// Признак меняется методом setExpanded(); update() его не трогает — он же
/// сохраняет служебное раскрытие из результатов поиска и из самого дерева.
///
/// Поставщик не является сервисом: его создаёт фабрика сервисов и передаёт
/// сервису/виджету. Специфичные для предметной области узлы добавляются
/// переопределением createTreeNode(), пост-обработка вставки — onNodeInserted().
class LazyNodesDataProviderDb : public ILazyNodesDataProvider {
public:
	LazyNodesDataProviderDb(DatabasesService* databasesService, const QString& databaseName,
		const QString& tableName);
	~LazyNodesDataProviderDb() override;

	LazyTreeNodePtr createTreeNode() override;
	LazyTreeNodePtr createRootNode() override;

	LazyTreeNodeList get(const QVariant& parentId) const override;
	LazyTreeNodePtr getNode(const QVariant& id) const override;
	LazyTreeNodeList search(const QString& text) const override;
	bool add(const LazyTreeNodePtr& node) override;
	bool remove(const QVariant& id) override;
	bool update(const LazyTreeNodePtr& node) override;

	/// Сохранить признак «узел всегда открыт» в поле expanded.
	bool setExpanded(const QVariant& id, bool expanded) override;

	QString lastError() const override;

protected:
	/// Вызывается после успешной вставки; идентификатор узла уже присвоен.
	virtual void onNodeInserted(const LazyTreeNodePtr& node, qint64 lastInsertId);

	void setLastError(const QString& error) const;

private:
	class Private;
	std::unique_ptr<Private> d;
};
