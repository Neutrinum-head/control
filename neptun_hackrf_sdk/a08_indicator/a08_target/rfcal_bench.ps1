# SPDX-License-Identifier: GPL-2.0-or-later
# Windows PowerShell 5.1. No dependencies; controlled conducted laboratory probe.
[CmdletBinding()]
param([string]$GeneratorPort,[string]$ReceiverPort,
      [switch]$Apply,[switch]$ConfirmBench,[switch]$SelfTest,
      [switch]$LinkOnly,[switch]$ConfirmLink,
      [ValidateSet('0','3','6','10','20','30','40')][string]$AttDb='20')
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
function Get-BenchPlan([int]$Att) {
    if($Att -notin @(0,3,6,10,20,30,40)){throw 'Unsupported nominal external ATT'}
    # Preserve the HW-tested legacy 20 dB scenario exactly.
    # Other ATT choices remain within the previously observed nominal
    # receiver input envelope, with source commands inside rated range.
    if($Att -eq 20){$weak=-50;$strong=-30}
    else{$strong=[Math]::Min(-20,-50+$Att);$weak=$strong-10}
    if($weak -lt -72 -or $strong -gt -20 -or
       ($strong-$Att) -gt -50 -or $weak -ge $strong){
        throw 'Bench plan outside nominal source/RX envelope'
    }
    [pscustomobject]@{Att=$Att;Weak=$weak;Strong=$strong;Step=($strong-$weak)}
}
function Get-Checksum([byte[]]$Bytes,[int]$Count) {
    [uint64]$h=2166136261
    for($i=0;$i -lt $Count;$i++){
        $h=(($h -bxor [uint64]$Bytes[$i])*[uint64]16777619) -band [uint64]4294967295
    }
    return [uint32]$h
}
function Put-U32([byte[]]$Bytes,[int]$Offset,[uint32]$Value) {
    [Array]::Copy([BitConverter]::GetBytes($Value),0,$Bytes,$Offset,4)
}
function New-Request([uint32]$Seq,[byte]$Op) {
    if($Seq -eq 0 -or $Op -lt 1 -or $Op -gt 4){throw 'Invalid request'}
    [byte[]]$b=New-Object byte[] 16
    Put-U32 $b 0 0x3142434e
    Put-U32 $b 4 $Seq
    $b[8]=$Op
    Put-U32 $b 12 (Get-Checksum $b 12)
    return ,$b
}
function Read-Reply([byte[]]$b,[uint32]$Seq,[byte]$Op,[byte]$Status) {
    if($b.Length -ne 48 -or [BitConverter]::ToUInt32($b,0) -ne 0x3152434e -or
       [BitConverter]::ToUInt32($b,4) -ne $Seq -or $b[9] -ne $Op -or
       $b[8] -ne $Status -or $b[42] -ne 0 -or $b[43] -ne 0 -or
       [BitConverter]::ToUInt32($b,44) -ne (Get-Checksum $b 44)){
        throw 'Invalid, stale or rejected receiver response'
    }
    $o=[pscustomobject]@{
        Epoch=[BitConverter]::ToUInt64($b,12)
        Transaction=[BitConverter]::ToUInt32($b,20)
        Rate=[BitConverter]::ToUInt32($b,24)
        Sum=[BitConverter]::ToUInt32($b,28)
        Peak=[BitConverter]::ToUInt32($b,32)
        Coverage=[BitConverter]::ToUInt32($b,36)
        Rails=[BitConverter]::ToUInt16($b,40)
        DB10=[BitConverter]::ToInt16($b,10)
    }
    if($Status -eq 2 -and ($o.Epoch -eq 0 -or $o.Transaction -eq 0 -or
       $o.Rate -ne 20000000 -or $o.Coverage -ne 0x808 -or $o.Rails -ne 0 -or
       $o.DB10 -eq -32768 -or $o.Peak -gt 32768 -or
       [uint64]$o.Sum -gt 2048*[uint64]$o.Peak)){
        throw 'Unqualified raw observation'
    }
    if($Status -ne 2 -and ($o.DB10 -ne -32768 -or $o.Epoch -ne 0 -or
       $o.Transaction -ne 0 -or $o.Rate -ne 0 -or $o.Sum -ne 0 -or
       $o.Peak -ne 0 -or $o.Coverage -ne 0 -or $o.Rails -ne 0)){
        throw 'Unexpected observation in control response'
    }
    return $o
}
if($SelfTest){
    $b=New-Request 0x12345678 1
    if([BitConverter]::ToString($b) -ne '4E-43-42-31-78-56-34-12-01-00-00-00-F6-29-16-AC'){
        throw 'Golden request mismatch'
    }
    $link=New-Request 0x12345678 4
    if([BitConverter]::ToString($link) -ne '4E-43-42-31-78-56-34-12-04-00-00-00-C3-6C-91-BB'){
        throw 'Link golden request mismatch'
    }
    [byte[]]$r=New-Object byte[] 48
    Put-U32 $r 0 0x3152434e
    Put-U32 $r 4 22
    $r[8]=2;$r[9]=2;$r[10]=12;$r[11]=254
    Put-U32 $r 12 7
    Put-U32 $r 20 3
    Put-U32 $r 24 20000000
    Put-U32 $r 28 2048
    Put-U32 $r 32 10
    Put-U32 $r 36 0x808
    Put-U32 $r 44 (Get-Checksum $r 44)
    $v=Read-Reply $r 22 2 2
    if($v.DB10 -ne -500 -or $v.Epoch -ne 7){throw 'Golden reply mismatch'}
    for($i=0;$i -lt 384;$i++){
        $r[$i -shr 3]=$r[$i -shr 3] -bxor (1 -shl ($i -band 7))
        $rejected=$false
        try{$null=Read-Reply $r 22 2 2}catch{$rejected=$true}
        if(!$rejected){throw "Corrupt response accepted: $i"}
        $r[$i -shr 3]=$r[$i -shr 3] -bxor (1 -shl ($i -band 7))
    }
    $expected=@(@(0,-60,-50),@(3,-57,-47),@(6,-54,-44),@(10,-50,-40),
                @(20,-50,-30),@(30,-30,-20),@(40,-30,-20))
    foreach($row in $expected){
        $plan=Get-BenchPlan $row[0]
        if($plan.Weak -ne $row[1] -or $plan.Strong -ne $row[2] -or
           $plan.Step -ne ($row[2]-$row[1]) -or ($plan.Strong-$plan.Att) -gt -50){
            throw 'ATT plan golden vector mismatch'
        }
    }
    $rejected=$false
    try{$null=Get-BenchPlan 15}catch{$rejected=$true}
    if(!$rejected){throw 'Unsupported ATT plan accepted'}
    Write-Host '[PASS] All 7 ATT plans and invalid ATT rejection' -ForegroundColor Green
    Write-Host '[PASS] HOST packet golden vectors, 384 response bit flips' -ForegroundColor Green
    return
}
if($LinkOnly){
    Write-Host '[PLAN] USB LINK only; no generator, no RX, no SD writes.' -ForegroundColor Cyan
    if(!$Apply){Write-Host '[PASS] Link DryRun: no ports opened' -ForegroundColor Green;return}
    if(!$ConfirmLink -or $ConfirmBench -or $GeneratorPort -or $ReceiverPort -notmatch '^COM[1-9][0-9]*$'){
        throw 'Link Apply requires ConfirmLink, receiver port only and no ConfirmBench'
    }
}else{
Write-Host '[PLAN] 100 MHz fixed conducted RX bench; raw dBFS only; no SD/calibration writes.' -ForegroundColor Cyan
$plan=Get-BenchPlan ([int]$AttDb)
Write-Host ("[PLAN] Physical external ATT={0} dB nominal (0=DIRECT); operator must confirm actual connection." -f $plan.Att) -ForegroundColor Cyan
Write-Host '[PLAN] 50 ohm shielded cable, no antenna, bias tee OFF; RF AMP OFF.' -ForegroundColor Cyan
Write-Host ("[PLAN] source OFF, {0}, {1} dBm; nominal RX {2}, {3} dBm before cable loss; return RF OFF." -f $plan.Weak,$plan.Strong,($plan.Weak-$plan.Att),($plan.Strong-$plan.Att)) -ForegroundColor Cyan
if(!$Apply){Write-Host '[PASS] DryRun: no ports opened' -ForegroundColor Green;return}
if(!$ConfirmBench -or $ConfirmLink -or $GeneratorPort -notmatch '^COM[1-9][0-9]*$' -or
   $ReceiverPort -notmatch '^COM[1-9][0-9]*$' -or $GeneratorPort -eq $ReceiverPort){
    throw 'Apply requires distinct COM ports and explicit ConfirmBench'
}
}
function Open-Port([string]$Name){
    $s=New-Object System.IO.Ports.SerialPort($Name,115200,'None',8,'One')
    $s.DtrEnable=$true;$s.ReadTimeout=500;$s.WriteTimeout=2000
    try{$s.Open();Start-Sleep -Milliseconds 500;$s.DiscardInBuffer();return $s}
    catch{$s.Dispose();throw}
}
function Invoke-Generator([string]$Command){
    Write-Host "[CMD] $Command" -ForegroundColor Cyan
    $gen.Write($Command+[char]13)
    $reply='';$t=[Diagnostics.Stopwatch]::StartNew()
    while($t.ElapsedMilliseconds -lt 25000){
        $reply+=$gen.ReadExisting()
        if($reply -match 'ch>\s*$'){break}
        Start-Sleep -Milliseconds 50
    }
    if($reply -notmatch 'ch>\s*$' -or $reply -match '(?im)usage:|error|unknown command|command timeout' -or
       $reply -notmatch ('(?m)^\s*'+[regex]::Escape($Command)+'\s*$')){
        throw "Generator command not confirmed: $Command"
    }
    Start-Sleep -Milliseconds 500
    return $reply
}
function Invoke-Receiver([byte]$Op,[byte]$Status){
    $script:seq++
    $b=New-Request $script:seq $Op
    $rx.Write($b,0,$b.Length)
    [byte[]]$r=New-Object byte[] 48
    $n=0;$t=[Diagnostics.Stopwatch]::StartNew()
    while($n -lt 48 -and $t.ElapsedMilliseconds -lt 10000){
        try{$n+=$rx.Read($r,$n,48-$n)}catch [TimeoutException]{}
    }
    if($n -ne 48){throw 'Receiver response timeout'}
    return (Read-Reply $r $script:seq $Op $Status)
}
$gen=$null;$rx=$null;$sourceIdentified=$false;$offConfirmed=$false;$script:seq=[uint32](Get-Random -Minimum 1000 -Maximum 2000000000)
try{
    if($LinkOnly){
        $rx=Open-Port $ReceiverPort
        $null=Invoke-Receiver 4 1
        $null=Invoke-Receiver 3 3
        Write-Host '[PASS] USB LINK HELLO/END; no RF command sent' -ForegroundColor Green
        return
    }
    $gen=Open-Port $GeneratorPort
    $v=Invoke-Generator 'version'
    if($v -notmatch 'tinySA4_v1\.4-354-gd17726a' -or $v -notmatch 'HW Version:V0\.5\.4 max2871'){
        throw 'Generator firmware/hardware does not match qualified USB baseline'
    }
    $sourceIdentified=$true
    $null=Invoke-Generator 'output off'
    $rx=Open-Port $ReceiverPort
    $null=Invoke-Receiver 1 1
    Write-Host '[PASS] Receiver locally armed HELLO' -ForegroundColor Green
    foreach($cmd in @('mode output','output off','pause','output normal',
                       'sweep cw 100000000',('level '+$plan.Weak),'modulation off')){
        $null=Invoke-Generator $cmd
    }
    $r=Invoke-Generator 'sweep'
    if($r -notmatch '(?m)^\s*100000000\s+100000000\s+\d+\s*$'){throw 'CW readback mismatch'}
    $null=Invoke-Generator 'resume'
    $observations=@()
    [uint64]$lastEpoch=0
    foreach($label in @('OFF',[string]$plan.Weak,[string]$plan.Strong)){
        if($label -ne 'OFF'){
            $null=Invoke-Generator 'output off'
            $null=Invoke-Generator ("level "+$label)
            $null=Invoke-Generator 'output on'
        }
        Start-Sleep -Milliseconds 500
        $o=Invoke-Receiver 2 2
        if($o.Epoch -le $lastEpoch){throw 'Stale RX epoch'}
        $lastEpoch=$o.Epoch
        $null=Invoke-Generator 'output off'
        $rxNominal=$null
        if($label -ne 'OFF'){$rxNominal=[int]$label-$plan.Att}
        $observation = [pscustomobject]@{
            SourceNominal=$label;AttDb=$plan.Att;RxNominal=$rxNominal;RawDBFS=$o.DB10/10.0;DB10=$o.DB10
            Epoch=$o.Epoch;Transaction=$o.Transaction;Coverage=$o.Coverage
            Rails=$o.Rails;ADCsum=$o.Sum;ADCpeak=$o.Peak
        }
        $observations += $observation
        Write-Host ("[RAW] Source={0} dBFS={1} epoch={2} rails={3}" -f $label,$observation.RawDBFS,$o.Epoch,$o.Rails) -ForegroundColor Cyan
    }
    $null=Invoke-Receiver 3 3
    $observations|Format-Table -AutoSize
    Write-Host ("[INFO] Nominal {0} dB source step; observed integrated dBFS step {1:F1} dB" -f $plan.Step,(($observations[2].DB10-$observations[1].DB10)/10.0)) -ForegroundColor Yellow
    Write-Host '[INFO] Raw observations only; not an amplitude or noise calibration PASS.' -ForegroundColor Yellow
}
finally{
    if($gen -and $gen.IsOpen -and $sourceIdentified){
        try{$null=Invoke-Generator 'output off';$offConfirmed=$true;Write-Host '[INFO] RF OFF command acknowledged' -ForegroundColor Yellow}
        catch{Write-Host '[ERROR] RF OFF not confirmed; switch output OFF manually' -ForegroundColor Red}
    }
    if($rx){if($rx.IsOpen){$rx.Close()};$rx.Dispose()}
    if($gen){if($gen.IsOpen){$gen.Close()};$gen.Dispose()}
    if($LinkOnly){Write-Host '[CHECK] Receiver USB LINK OFF; EXIT manually.' -ForegroundColor Yellow}
    else{Write-Host '[CHECK] Verify source RF OFF and receiver USB BENCH OFF manually.' -ForegroundColor Yellow}
}
if(!$LinkOnly){
    if(!$offConfirmed){throw 'Final source RF OFF acknowledgment missing'}
    Write-Host '[PASS] coordinated raw observations; RF OFF ACK; physical calibration NOT QUALIFIED' -ForegroundColor Green
}
