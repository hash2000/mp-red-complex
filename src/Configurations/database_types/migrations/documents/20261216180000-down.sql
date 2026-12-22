DELETE FROM "document_tags" WHERE "tag" IN
    ('collab-text', 'collab-whiteboard', 'collab-chat',
     'collab-shared-doc', 'collab-settings');
