-- Общие сведения о документах (модуль DocumentsModule).
--
-- Теги сопоставляются полному имени класса документа, а не xtype: xtype —
-- псевдоним, который может меняться, а класс задаётся регистрацией виджета.
-- Предварительный набор покрывает все документы приложения; пользователь
-- может изменить его документом «Теги документов» или командой document-tags.

CREATE TABLE IF NOT EXISTS "document_tags" (
	"class_name" TEXT NOT NULL,
	"tag" TEXT NOT NULL,
	PRIMARY KEY ("class_name", "tag")
);

CREATE INDEX IF NOT EXISTS "IX_document_tags_tag" ON "document_tags"("tag");

-- Документы, у которых тег `buffer-editor`, умеют править текстовый буфер
-- данных: их предлагает диалог «Редактировать запрос» в fetch-api.
INSERT OR IGNORE INTO "document_tags" ("class_name", "tag") VALUES
	('System.Viewport.MainForm', 'viewport'),
	('System.Viewport.MainForm', 'shell'),
	('System.Panels.ConsolePanel', 'panel'),
	('System.Panels.ConsolePanel', 'console'),
	('System.Panels.Properties', 'panel'),
	('System.Panels.Properties', 'properties'),
	('System.Panels.Explorer', 'panel'),
	('System.Panels.Explorer', 'explorer'),
	('System.Panels.Panel', 'panel'),
	('Content.Users.Login', 'users'),
	('Content.Users.Login', 'auth'),
	('Content.Users.Login', 'system'),
	('Content.Users.Register', 'users'),
	('Content.Users.Register', 'auth'),
	('Content.Users.Register', 'system'),
	('Content.Users.User', 'users'),
	('Content.Users.User', 'profile'),
	('Content.Users.User', 'system'),
	('Content.FetchApi.FetchApi', 'fetch-api'),
	('Content.FetchApi.FetchApi', 'http'),
	('Content.FetchApi.FetchApi', 'request'),
	('Content.FetchApi.FetchApi', 'editor'),
	('Content.DirectoryExplorer.DualExplorer', 'explorer'),
	('Content.DirectoryExplorer.DualExplorer', 'filesystem'),
	('Content.DirectoryExplorer.SingleExplorer', 'explorer'),
	('Content.DirectoryExplorer.SingleExplorer', 'filesystem'),
	('Content.SystemRouter.SystemRouterTree', 'system-router'),
	('Content.SystemRouter.SystemRouterTree', 'tree'),
	('Content.SystemRouter.SystemRouterTree', 'system'),
	('Content.SystemRouter.SystemRouterNodeView', 'system-router'),
	('Content.SystemRouter.SystemRouterNodeView', 'node'),
	('Content.SystemRouter.SystemRouterNodeView', 'viewer'),
	('Content.SystemRouter.SystemRouterDatabases', 'system-router'),
	('Content.SystemRouter.SystemRouterDatabases', 'databases'),
	('Content.SystemRouter.SystemRouterDatabases', 'system'),
	('Content.Database.DatabaseBackup', 'database'),
	('Content.Database.DatabaseBackup', 'backup'),
	('Content.Database.DatabaseBackup', 'system'),
	('Content.Collab.CollabTextDocument', 'collab'),
	('Content.Collab.CollabTextDocument', 'text'),
	('Content.Collab.CollabTextDocument', 'editor'),
	('Content.Collab.CollabWhiteboardDocument', 'collab'),
	('Content.Collab.CollabWhiteboardDocument', 'whiteboard'),
	('Content.Collab.CollabWhiteboardDocument', 'editor'),
	('Content.Diagnostics.Diagnostics', 'diagnostics'),
	('Content.Diagnostics.Diagnostics', 'system'),
	('Content.TextEditor.PagedText', 'text-editor'),
	('Content.TextEditor.PagedText', 'editor'),
	('Content.TextEditor.PagedText', 'buffer-editor'),
	('Content.TextEditor.PagedText', 'text'),
	('Content.TextEditor.RecentFiles', 'text-editor'),
	('Content.TextEditor.RecentFiles', 'recent-files'),
	('Content.TextEditor.RecentFiles', 'list'),
	('Content.TextEditor.HighlightingRules', 'text-editor'),
	('Content.TextEditor.HighlightingRules', 'highlighting'),
	('Content.TextEditor.HighlightingRules', 'rules'),
	('Content.TextEditor.HighlightingRules', 'system'),
	('System.Documents.SystemOptions', 'system'),
	('System.Documents.SystemOptions', 'options'),
	('System.Documents.SystemOptions', 'settings'),
	('Content.Documents.DocumentTags', 'system'),
	('Content.Documents.DocumentTags', 'documents'),
	('Content.Documents.DocumentTags', 'tags'),
	('Content.Documents.DocumentTags', 'editor');

-- Сессии восстановления: один набор на приложение. При завершении набор
-- заменяется целиком, поэтому «висящих» документов не остаётся.
CREATE TABLE IF NOT EXISTS "document_sessions" (
	"id" INTEGER PRIMARY KEY AUTOINCREMENT,
	"document_id" TEXT NOT NULL DEFAULT '',
	"kind" TEXT NOT NULL DEFAULT 'document',
	"class_name" TEXT NOT NULL DEFAULT '',
	"xtype" TEXT NOT NULL DEFAULT '',
	"title" TEXT NOT NULL DEFAULT '',
	"glyph" TEXT NOT NULL DEFAULT '',
	"sort_order" INTEGER NOT NULL DEFAULT 0,
	"variables" TEXT NOT NULL DEFAULT '{}',
	"variable_mime_types" TEXT NOT NULL DEFAULT '{}',
	"updated_at" INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS "IX_document_sessions_order"
	ON "document_sessions"("sort_order");
