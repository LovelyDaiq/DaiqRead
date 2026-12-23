<?php
// CLI only. Do not upload to a public website directory.
if (PHP_SAPI !== 'cli') {http_response_code(404);exit;}
echo 'PHP ', PHP_VERSION, "\n";
if (!class_exists('PDO') || !in_array('mysql', PDO::getAvailableDrivers(), true)) {
    exit("DB_DRIVER_MISSING: enable pdo_mysql for PHP 8.2\n");
}
$file = '/etc/daiqread/config.php';
if (!is_readable($file)) exit("NOT_CONFIGURED: config file not readable\n");
try {
    $config = require $file;
    $pdo = new PDO('mysql:host=' . $config['host'] . ';port=' . (int)$config['port'] . ';dbname=selogin;charset=utf8mb4', $config['user'], $config['password'], [PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION, PDO::ATTR_TIMEOUT=>5]);
    echo "DB_CONNECTION_OK\n";
    $pdo->query("SELECT reader_id,book_id,chapter_index,char_offset,updated_at FROM selogin WHERE reader_id='shared' LIMIT 1");
    echo "TABLE_READ_OK (no data modified)\n";
} catch (PDOException $error) {
    echo 'SQLSTATE=', $error->getCode(), ' MYSQL_CODE=', (int)($error->errorInfo[1] ?? 0), "\n";
} catch (Throwable $error) {
    echo 'CONFIG_ERROR: ', get_class($error), "\n";
}
