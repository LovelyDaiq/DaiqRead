<?php
declare(strict_types=1);
ini_set('display_errors', '0');
header('Content-Type: text/plain; charset=utf-8');
header('Cache-Control: no-store');
header('X-Content-Type-Options: nosniff');
require __DIR__ . '/protocol.php';

function fail_request(int $status, string $message): void {
    http_response_code($status); echo $message . "\n"; exit;
}

if (($_SERVER['REQUEST_METHOD'] ?? '') !== 'POST') {
    header('Allow: POST'); fail_request(405, 'METHOD');
}
// Set HTTPS=on in the trusted FastCGI TLS vhost. Do not trust a client-supplied header.
if (empty($_SERVER['HTTPS']) || $_SERVER['HTTPS'] === 'off') fail_request(400, 'HTTPS_REQUIRED');
if ((int)($_SERVER['CONTENT_LENGTH'] ?? 0) > 4096) fail_request(413, 'TOO_LARGE');
if (strtolower(trim(explode(';', $_SERVER['CONTENT_TYPE'] ?? '')[0])) !== 'application/x-www-form-urlencoded') fail_request(415, 'CONTENT_TYPE');

try {
    $configFile = getenv('DAIQREAD_CONFIG') ?: '/etc/daiqread/config.php';
    if (!is_file($configFile)) fail_request(503, 'NOT_CONFIGURED');
    $config = require $configFile;
    if (!is_array($config)) fail_request(503, 'NOT_CONFIGURED');
    if (!class_exists('PDO') || !in_array('mysql', PDO::getAvailableDrivers(), true)) fail_request(503, 'DB_DRIVER_MISSING');
    $pdo = new PDO(
        'mysql:host=' . $config['host'] . ';port=' . (int)$config['port'] . ';dbname=selogin;charset=utf8mb4',
        $config['user'], $config['password'],
        [PDO::ATTR_ERRMODE => PDO::ERRMODE_EXCEPTION, PDO::ATTR_EMULATE_PREPARES => false, PDO::ATTR_TIMEOUT => 5]
    );
    echo progress_dispatch($_POST,
        function (int $book) use ($pdo): ?array {
            $query = $pdo->prepare("SELECT chapter_index,char_offset FROM selogin WHERE reader_id='shared' AND book_id=?");
            $query->execute([$book]); $row = $query->fetch(PDO::FETCH_ASSOC);
            return $row === false ? null : $row;
        },
        function (array $entries) use ($pdo): void {
            $pdo->beginTransaction();
            try {
                $query = $pdo->prepare("INSERT INTO selogin (reader_id,book_id,chapter_index,char_offset) VALUES ('shared',?,?,?) ON DUPLICATE KEY UPDATE chapter_index=VALUES(chapter_index),char_offset=VALUES(char_offset),updated_at=CURRENT_TIMESTAMP");
                foreach ($entries as $entry) $query->execute($entry);
                $pdo->commit();
            } catch (Throwable $error) {
                if ($pdo->inTransaction()) $pdo->rollBack();
                throw $error;
            }
        }
    );
} catch (InvalidArgumentException $error) {
    fail_request(400, 'INVALID_REQUEST');
} catch (PDOException $error) {
    $native = (int)($error->errorInfo[1] ?? 0);
    error_log('DaiqRead DB failure: SQLSTATE=' . $error->getCode() . ' native=' . $native);
    if ($native === 1045 || (string)$error->getCode() === '28000') fail_request(503, 'DB_AUTH_FAILED');
    if (in_array($native, [1049, 1146, 1054], true)) fail_request(503, 'DB_SCHEMA_MISSING');
    if (in_array($native, [1044, 1142, 1143], true)) fail_request(503, 'DB_PERMISSION_DENIED');
    if (in_array($native, [2002, 2003, 2006, 2013], true)) fail_request(503, 'DB_CONNECT_FAILED');
    fail_request(503, 'UNAVAILABLE');
} catch (Throwable $error) {
    // Avoid sending database credentials/diagnostics to the client or request log.
    error_log('DaiqRead progress operation failed: ' . get_class($error));
    fail_request(503, 'UNAVAILABLE');
}
