<?php
declare(strict_types=1);
require __DIR__ . '/protocol.php';
function check(bool $ok): void { if (!$ok) throw new RuntimeException('Test failed'); }
$rows=[];
$load=function(int $book) use (&$rows): ?array { return $rows[$book] ?? null; };
$save=function(array $entries) use (&$rows): void {foreach($entries as [$book,$chapter,$offset])$rows[$book]=['chapter_index'=>$chapter,'char_offset'=>$offset];};
check(progress_dispatch(['action'=>'load','book'=>'0'],$load,$save)==="NONE\n");
check(progress_dispatch(['action'=>'save','count'=>'2','book0'=>'0','chapter0'=>'1926','offset0'=>'18','book1'=>'1','chapter1'=>'2336','offset1'=>'42'],$load,$save)==="SAVED\n");
check(progress_dispatch(['action'=>'load','book'=>'1'],$load,$save)==="OK 2336 42\n");
check(progress_dispatch(['action'=>'load','book'=>'0'],$load,$save)==="OK 1926 18\n");
$good=['action'=>'save','count'=>'1','book0'=>'0','chapter0'=>'0','offset0'=>'0'];
foreach (['-1','2147483648','1 OR 1=1',[], '1.5','01',''] as $value) {
    $bad=$good;$bad['offset0']=$value;$before=$rows;
    try {progress_dispatch($bad,$load,$save);throw new RuntimeException('Invalid input accepted');}
    catch(InvalidArgumentException $e) {check($rows===$before);}
}
try {progress_dispatch($good,$load,function(array $entries):void {throw new RuntimeException('DB down');});throw new LogicException('Failure acknowledged');}
catch(RuntimeException $e){check($e->getMessage()==='DB down');}
echo "PASS: protocol, shared per-book progress, validation, DB failure propagation\n";
