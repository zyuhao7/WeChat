-- day39: voice metadata. Run once against the existing schema.
ALTER TABLE chat_message
  ADD COLUMN msg_type VARCHAR(16) NOT NULL DEFAULT 'text' COMMENT 'text/voice',
  ADD COLUMN media_meta TEXT NULL COMMENT 'media metadata JSON, NULL for text';
