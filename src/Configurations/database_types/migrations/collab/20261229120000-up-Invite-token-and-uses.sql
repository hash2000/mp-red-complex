ALTER TABLE "collab_invites" ADD COLUMN "token" TEXT NOT NULL DEFAULT '';

CREATE TABLE IF NOT EXISTS "collab_invite_uses" (
	"id" INTEGER PRIMARY KEY AUTOINCREMENT,
	"jti" TEXT NOT NULL,
	"subject" TEXT NOT NULL,
	"used_at" INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS "idx_collab_invite_uses_jti"
	ON "collab_invite_uses" ("jti");
