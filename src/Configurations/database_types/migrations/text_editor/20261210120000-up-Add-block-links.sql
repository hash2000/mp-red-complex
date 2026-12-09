-- Связь редактора блока с основным документом: id сессии родителя,
-- диапазон строк и хеш исходного содержимого блока.
ALTER TABLE "sessions" ADD COLUMN "block_parent" TEXT NOT NULL DEFAULT '';
ALTER TABLE "sessions" ADD COLUMN "block_start" INTEGER NOT NULL DEFAULT -1;
ALTER TABLE "sessions" ADD COLUMN "block_end" INTEGER NOT NULL DEFAULT -1;
ALTER TABLE "sessions" ADD COLUMN "block_markers" INTEGER NOT NULL DEFAULT 0;
ALTER TABLE "sessions" ADD COLUMN "block_hash" TEXT NOT NULL DEFAULT '';
