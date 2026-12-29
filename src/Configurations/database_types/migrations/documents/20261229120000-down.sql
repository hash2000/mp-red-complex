DELETE FROM "document_tags"
WHERE "class_name" = 'Content.Collab.CollabInvitesDocument'
  AND "tag" IN ('collab', 'collab-settings');
