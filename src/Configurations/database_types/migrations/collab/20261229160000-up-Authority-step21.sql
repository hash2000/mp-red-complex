ALTER TABLE "collab_services" ADD COLUMN "authority_leader" TEXT NOT NULL DEFAULT '';
ALTER TABLE "collab_services" ADD COLUMN "authority_endpoint" TEXT NOT NULL DEFAULT '';

CREATE TABLE IF NOT EXISTS "collab_authority_votes" (
	"service_id" TEXT PRIMARY KEY,
	"max_seen_epoch" INTEGER NOT NULL DEFAULT 0,
	"last_voted_epoch" INTEGER NOT NULL DEFAULT 0,
	"voted_candidate" TEXT NOT NULL DEFAULT '',
	"voted_term_nonce" TEXT NOT NULL DEFAULT '',
	"updated_at" INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS "collab_standby_snapshots" (
	"service_id" TEXT PRIMARY KEY,
	"mode" TEXT NOT NULL DEFAULT 'hot',
	"epoch" INTEGER NOT NULL DEFAULT 0,
	"revision" INTEGER NOT NULL DEFAULT 0,
	"state_json" TEXT NOT NULL DEFAULT '{}',
	"updated_at" INTEGER NOT NULL DEFAULT 0
);
