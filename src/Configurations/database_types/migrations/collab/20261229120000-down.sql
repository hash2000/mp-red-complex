DROP INDEX IF EXISTS "idx_collab_invite_uses_jti";
DROP TABLE IF EXISTS "collab_invite_uses";
ALTER TABLE "collab_invites" DROP COLUMN "token";
