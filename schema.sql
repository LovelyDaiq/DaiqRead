-- MySQL 5.7 / 8.x. Run with an administrator account.
CREATE DATABASE IF NOT EXISTS selogin CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
USE selogin;
CREATE TABLE IF NOT EXISTS selogin (
    reader_id VARCHAR(32) NOT NULL DEFAULT 'shared',
    book_id TINYINT UNSIGNED NOT NULL COMMENT 'reader-selected book slot',
    chapter_index INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'zero-based chapter position in TXT',
    char_offset INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'UTF-16 offset within chapter, CR removed',
    updated_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
    PRIMARY KEY (reader_id, book_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
-- Grant privileges to the EXISTING selogin account using its actual host part.
-- Example (replace CLIENT_IP with the permitted client IP):
-- GRANT SELECT, INSERT, UPDATE ON selogin.selogin TO 'selogin'@'CLIENT_IP';
-- If a table named selogin already exists, compare its structure first:
-- SHOW CREATE TABLE selogin.selogin;
SELECT reader_id, book_id, chapter_index + 1 AS chapter_number, char_offset, updated_at FROM selogin;
