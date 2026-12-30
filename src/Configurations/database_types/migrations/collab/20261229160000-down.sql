DROP TABLE IF EXISTS "collab_standby_snapshots";
DROP TABLE IF EXISTS "collab_authority_votes";
ALTER TABLE "collab_services" DROP COLUMN "authority_endpoint";
ALTER TABLE "collab_services" DROP COLUMN "authority_leader";
