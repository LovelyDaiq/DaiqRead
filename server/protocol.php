<?php
declare(strict_types=1);

function progress_int(array $data, string $name, int $max): int {
    $value = $data[$name] ?? null;
    if (!is_string($value) || !preg_match('/\A(?:0|[1-9][0-9]{0,9})\z/', $value) || (float)$value > $max) {
        throw new InvalidArgumentException('Invalid field');
    }
    return (int)$value;
}

// The deliberately small version-1 response format is shared with HttpsApi.h.
function progress_dispatch(array $data, callable $load, callable $save): string {
    $action = $data['action'] ?? '';
    if ($action === 'load') {
        $row = $load(progress_int($data, 'book', 1));
        if ($row === null) return "NONE\n";
        $chapter = progress_int(['value' => (string)$row['chapter_index']], 'value', 1000000);
        $offset = progress_int(['value' => (string)$row['char_offset']], 'value', 2147483647);
        return "OK $chapter $offset\n";
    }
    if ($action !== 'save') throw new InvalidArgumentException('Invalid action');
    $count = progress_int($data, 'count', 2);
    if ($count < 1) throw new InvalidArgumentException('Empty save');
    $entries = []; $seen = [];
    for ($i = 0; $i < $count; ++$i) {
        $book = progress_int($data, "book$i", 1);
        if (isset($seen[$book])) throw new InvalidArgumentException('Duplicate book');
        $seen[$book] = true;
        $entries[] = [$book, progress_int($data, "chapter$i", 1000000), progress_int($data, "offset$i", 2147483647)];
    }
    $save($entries); // Only acknowledge after the database commit succeeds.
    return "SAVED\n";
}

function progress_authorized(string $authorization, string $expectedHash): bool {
    if (!preg_match('/\A[0-9a-f]{64}\z/', $expectedHash)) return false;
    if (strlen($authorization) > 256 || substr($authorization, 0, 7) !== 'Bearer ') return false;
    return hash_equals($expectedHash, hash('sha256', substr($authorization, 7)));
}
