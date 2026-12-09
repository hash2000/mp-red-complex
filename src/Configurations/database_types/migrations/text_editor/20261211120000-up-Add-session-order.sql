-- Порядок вкладок, в котором документы были открыты при завершении приложения.
ALTER TABLE "sessions" ADD COLUMN "session_order" INTEGER NOT NULL DEFAULT -1;
