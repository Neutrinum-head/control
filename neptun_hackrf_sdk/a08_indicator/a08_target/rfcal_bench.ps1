# SPDX-License-Identifier: GPL-2.0-or-later
# Windows PowerShell 5.1. No dependencies; controlled conducted laboratory probe.
[CmdletBinding()]
param([string]$GeneratorPort,[string]$ReceiverPort,
      [switch]$Apply,[switch]$ConfirmBench,[switch]$SelfTest,
      [switch]$LinkOnly,[switch]$ConfirmLink,[switch]$Adaptive,
      [switch]$Grid,[switch]$WideGain,[switch]$ConfirmGrid,[switch]$NoiseOnly,[switch]$Wide,[switch]$Batch,[switch]$ExtendedNoise,[switch]$QuickCheck,[switch]$ConfirmTermination,
      [string]$EvidencePath,[string]$DeviceId,
      [switch]$IntegratedCal,[string]$OutputDirectory,[string]$PythonExe,[string]$NativeNoisePath,
      [switch]$ConfirmWideSource,[switch]$ConfirmHighGain,
      [ValidateSet('0','3','6','10','20','30','40','50','60','70','80')][string]$AttDb='0')
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
function Get-BenchPlan([int]$Att) {
    if($Att -notin @(0,3,6,10,20,30,40,50,60,70,80)){throw 'Unsupported nominal external ATT'}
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
# Separate, conditional high gain sweep. 20 dB is an engineering
# allowance for AMP ON, not an asserted RF gain. Preserve the original
# nominal receiver cap and lower it for additional gain. Do not use
# the unqualified source levels below -72 dBm.
function Get-ContextGainPlan($Context,[int]$Att){
    if($Att -notin @(0,3,6,10,20,30,40,50,60,70,80) -or
       $Context.Amp -notin @(0,1) -or $Context.Lna -notin @(0,8,16,24,32,40) -or
       $Context.Vga -lt 0 -or $Context.Vga -gt 62 -or $Context.Vga%2){
        throw 'Invalid high gain context'
    }
    $extra=[Math]::Max(0,($Context.Lna+$Context.Vga)-32)+20*$Context.Amp
    $cap=[int](5*[Math]::Floor([Math]::Min(-20,(-50+$Att-$extra))/5.0))
    if($cap -lt -65){return $null}
    return [pscustomobject]@{Att=$Att;Weak=-70;Strong=$cap;Step=($cap+70)}
}
# Host-only control, bounded by the existing fixed 100 MHz plan.
# These are conservative admission thresholds, not calibrated ADC limits.
function Assert-AdaptiveRaw($O) {
    if($O.DB10 -lt -1200 -or $O.DB10 -gt -150 -or
       $O.Rails -ne 0 -or $O.ADCpeak -ge 8192){
        throw 'Adaptive headroom/validity guard: stop without increasing level'
    }
}
function Get-AdaptivePoint($Off,$On) {
    Assert-AdaptiveRaw $Off
    Assert-AdaptiveRaw $On
    if($On.DB10 -lt ($Off.DB10-10)){throw 'Adaptive background changed or RX inconsistent'}
    $p=[Math]::Pow(10.0,($On.DB10-$Off.DB10)/100.0)-1.0
    if($p -le 0){
        return [pscustomobject]@{Qualified=$false;SNR=$null;SignalDBFS=$null}
    }
    $snr=10.0*[Math]::Log10($p)
    [pscustomobject]@{Qualified=($snr -ge 10.0);SNR=$snr;SignalDBFS=($Off.DB10/10.0+$snr)}
}
function Get-AdaptivePair($Off,$A,$B) {
    $pa=Get-AdaptivePoint $Off $A
    $pb=Get-AdaptivePoint $Off $B
    if(!$pa.Qualified -or !$pb.Qualified){throw 'Adaptive pair below required SNR'}
    $nom=[int]$B.SourceNominal-[int]$A.SourceNominal
    $step=$pb.SignalDBFS-$pa.SignalDBFS
    if($nom -lt 5 -or $nom -gt 10 -or [Math]::Abs($step-$nom) -gt 2.0){
        throw 'Adaptive relative response inconsistent; no higher level permitted'
    }
    [pscustomobject]@{NominalStep=$nom;SignalStep=$step;WeakSNR=$pa.SNR;StrongSNR=$pb.SNR}
}
# Integrated selected-band terminated reference. Median in dB domain
# is a representative reference, not a PSD, NF or analog ENBW estimate.
function Get-TerminatedSummary($Rows) {
    if($Rows.Count -ne 32){throw 'Terminated context requires 32 observations'}
    $levels=@($Rows|ForEach-Object {Assert-AdaptiveRaw $_;[int]$_.DB10}|Sort-Object)
    $spread=$levels[31]-$levels[0]
    $median=[int][Math]::Truncate(($levels[15]+$levels[16])/2.0)
    [pscustomobject]@{MedianDB10=$median;SpreadDB10=$spread;Stable=($spread -le 30)}
}
function Assert-BatchIdentity($Rows,[uint64]$Previous) {
    if($Rows.Count -ne 32){throw 'Batch requires exactly 32 observations'}
    [uint64]$epoch=$Rows[0].Epoch
    if($epoch -le $Previous){throw 'Batch stale RX epoch'}
    [uint32]$last=0
    foreach($o in $Rows){
        if($o.Epoch -ne $epoch -or $o.Transaction -le $last){throw 'Batch mixed epoch or replayed transaction'}
        $last=$o.Transaction
    }
    return $epoch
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
function New-Request([uint32]$Seq,[byte]$Op,[int]$MHz=0,[int]$Lna=0,[int]$Vga=0) {
    if($Seq -eq 0 -or $Op -lt 1 -or $Op -gt 15){throw 'Invalid request'}
    if($Op -eq 5){
        if($MHz -lt 10 -or $MHz -gt 800 -or $Lna -lt 0 -or $Lna % 8 -ne 0 -or
           $Vga -lt 0 -or $Vga % 2 -ne 0 -or ($Lna+$Vga) -gt 32){throw 'Invalid grid context'}
    }elseif($Op -in @(7,8,11,12,14,15)){
        if($MHz -lt 1 -or $MHz -gt 70000 -or $Lna -lt 0 -or $Lna -gt 40 -or $Lna % 8 -ne 0 -or
           $Vga -lt 0 -or $Vga -gt 62 -or $Vga % 2 -ne 0){throw 'Invalid wide context'}
    }elseif($MHz -or $Lna -or $Vga){throw 'Unexpected grid context'}
    [byte[]]$b=New-Object byte[] 16
    Put-U32 $b 0 0x3142434e
    Put-U32 $b 4 $Seq
    $b[8]=$Op
    if($Op -eq 5 -or $Op -in @(7,8,11,12,14,15)){
        if($MHz -gt 60000){$b[8]=[byte]($Op -bor 128);$MHz-=60000}
        $b[9]=[byte]($MHz -band 255);$b[10]=[byte]($MHz -shr 8);$b[11]=[byte](($Lna/8)*32+$Vga/2)
    }
    Put-U32 $b 12 (Get-Checksum $b 12)
    return ,$b
}
function Get-GridContexts {
    foreach($mhz in @(10,20,50,100,200,400,800)){
        foreach($gain in @(0,16,32,64,72,128)){
            [pscustomobject]@{MHz=$mhz;Lna=8*($gain -shr 5);Vga=2*($gain -band 31)}
        }
    }
}
# Wide terminated matrix nodes (frequency in 100 kHz units).
function Get-WideContexts([switch]$Extended) {
    $codes=@(1,2,5,10,20,50,100,200,500,1000,2000,4000,8000,12000,16000,20000,23100,23200,23300,25700,25800,25900,30000,35000,40000,45000,50000,55000,60000)
    if($Extended){$codes+=@(65000,70000)}
    foreach($code in $codes){
        foreach($amp in 0,1){
            foreach($lna in 0,8,16,24,32,40){
                for($vga=0;$vga -le 62;$vga+=2){
                    [pscustomobject]@{Code=$code;Lna=$lna;Vga=$vga;Amp=$amp}
                }
            }
        }
    }
}
# Response sweep: source moves, receiver geometry stays fixed.
# 798 MHz is used at the upper edge so all source points remain <=800 MHz.
# This is the existing conducted source envelope, not a claim of full
# amplitude qualification. The remaining contexts are explicitly unavailable.
# Nominal manufacturer waveform capability is not a conducted admission.
# Explicitly keep source-mode planning separate from authorization.
function Get-WideSourceMode([int]$Code){
    if($Code -lt 1 -or $Code -gt 70000){return 'UNAVAILABLE'}
    if($Code -le 9000){return 'SINE'}
    if($Code -le 60000){return 'SQUARE'}
    return 'MIXER'
}
function Get-WideGainAdmission($Context,[switch]$AllowWideSource){
    # Keep AMP and total IF/baseband gain limits. High output modes need
    # separate physical source verification, not a command acknowledgement.
    if($Context.Code -lt 1 -or $Context.Code -gt 70000){return 'SOURCE_FREQUENCY'}
    if($Context.Code -gt 8000 -and !$AllowWideSource){return 'SOURCE_FREQUENCY'}
    if($Context.Amp -ne 0){return 'AMP_UNQUALIFIED'}
    if(($Context.Lna+$Context.Vga) -gt 32){return 'GAIN_UNQUALIFIED'}
    return 'ADMITTED'
}
function Test-WideGainSource($Context){
    return ((Get-WideGainAdmission $Context) -eq 'ADMITTED')
}
function Get-WideSourceCommand([string]$Mode){
    if($Mode -in @('SINE','SQUARE')){return 'output normal'}
    if($Mode -eq 'MIXER'){return 'output mixer'}
    throw 'Unsupported source mode'
}
function Get-ResponseCenters { @(10,20,50,100,200,400,798) }
function Get-ResponseOffsets { @(-2000000,-1500000,-1000000,-750000,-625000,-500000,-375000,-250000,-125000,0,125000,250000,375000,500000,625000,750000,1000000,1500000,2000000) }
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
# Reuse admitted transport modes. Wide Noise remains source-free.
if(($ConfirmWideSource -or $ConfirmHighGain) -and !$WideGain -and !$IntegratedCal){
    throw 'Extended source/gain confirmation requires WideGain or IntegratedCal'
}
if([int]$AttDb -gt 40 -and !$ConfirmHighGain){throw 'Extended ATT requires explicit high gain mode'}
if($IntegratedCal){
    if($SelfTest -or $NoiseOnly -or $Wide -or $Batch -or $ExtendedNoise -or $Grid -or $WideGain -or $LinkOnly -or
       $Adaptive -or $QuickCheck -or $ConfirmBench -or $ConfirmGrid -or
       $ConfirmLink -or $ConfirmTermination -or $EvidencePath){
        throw 'IntegratedCal is separate; no mixed modes or preconfirmed physical steps'
    }
    $null=Get-BenchPlan ([int]$AttDb)
    Write-Host '[PLAN] INTEGRATED CAL: wide terminated noise, admitted wide-gain contexts, matrix compilation and staging verification.' -ForegroundColor Cyan
    Write-Host '[LIMIT] Partial amplitude coverage; unsupported source/gain contexts explicitly unavailable; no SD activation or hardware qualification.' -ForegroundColor Yellow
    if(!$Apply){Write-Host '[PASS] IntegratedCal DryRun: no ports, files or external process opened' -ForegroundColor Green;return}
    if($ReceiverPort -notmatch '^COM[1-9][0-9]*$' -or
       $GeneratorPort -notmatch '^COM[1-9][0-9]*$' -or $ReceiverPort -eq $GeneratorPort -or
       [string]::IsNullOrWhiteSpace($DeviceId) -or $DeviceId -eq 'SYNTHETIC_SELFTEST' -or
       !$OutputDirectory -or !$PythonExe){
        throw 'Apply requires distinct COM ports, device label, existing output directory and explicit existing Python executable'
    }
    $dir=[IO.Path]::GetFullPath($OutputDirectory)
    if(![IO.Directory]::Exists($dir)){throw 'Output directory must exist'}
    $noisePath=Join-Path $dir 'NOISE_RAW.json'
    $gainPath=Join-Path $dir 'GAIN_RAW.json'
    $packagePath=Join-Path $dir 'NEPTUN_CAL_MATRIX_STAGING.zip'
    foreach($file in @($noisePath,$gainPath,$packagePath,(Join-Path $dir 'IMPORT.BIN'),(Join-Path $dir 'IMPORT.OK'))){
        if(Test-Path -LiteralPath $file){throw "Preserve existing result: $file"}
    }
    $python=[IO.Path]::GetFullPath($PythonExe)
    if(![IO.File]::Exists($python) -or [IO.Path]::GetExtension($python) -ne '.exe'){
        throw 'Existing Python executable path required; no dependency installation'
    }
    $compiler=Join-Path $PSScriptRoot 'rfcal_matrix_compile.py'
    $gridCompiler=Join-Path $PSScriptRoot 'rfcal_grid_compile.py'
    if(![IO.File]::Exists($compiler) -or ![IO.File]::Exists($gridCompiler)){
        throw 'Existing matrix and grid compiler files required'
    }
    & $python -c 'import sys; assert sys.version_info >= (3, 8)'
    if($LASTEXITCODE -ne 0){throw 'Python 3.8+ required'}
    & $python $compiler --selftest
    if($LASTEXITCODE -ne 0){throw 'Matrix compiler selftest failed'}
    if($NativeNoisePath){
        $native=[IO.Path]::GetFullPath($NativeNoisePath)
        if(![IO.File]::Exists($native)){throw 'Native NOISE_NEW.BIN missing'}
        Write-Host '[STEP 1/3] Reuse completed native NOISE CAL from this same receiver. No noise reacquisition.' -ForegroundColor Cyan
        $nativeHash=(Get-FileHash -LiteralPath $native -Algorithm SHA256).Hash
        & $python $compiler --verify-native-noise $native --device-id $DeviceId
        if($LASTEXITCODE -ne 0){throw 'Native noise failed independent validation'}
        if((Read-Host 'Type PAIRED after checking this completed terminated measurement belongs to the named receiver') -cne 'PAIRED'){
            throw 'Native noise identity not confirmed'
        }
    }else{
        Write-Host '[STEP 1/3] Generator disconnected; receiver bias OFF; connect 50 ohm terminator and locally arm WIDE NOISE.' -ForegroundColor Cyan
        if((Read-Host 'Type TERMINATED after verifying actual connection and local receiver admission') -cne 'TERMINATED'){
            throw 'Terminated acquisition not confirmed'
        }
        $noiseArgs=@{ReceiverPort=$ReceiverPort;NoiseOnly=$true;Wide=$true;Batch=$true;
            ConfirmTermination=$true;ExtendedNoise=$true;Apply=$true;DeviceId=$DeviceId;EvidencePath=$noisePath}
        & $PSCommandPath @noiseArgs
        if(![IO.File]::Exists($noisePath)){throw 'Noise evidence missing; no gain phase'}
    }
    Write-Host '[STEP 2/3] Verify receiver USB BENCH OFF and source RF OFF. Replace termination with shielded conducted source and verified attenuation. Locally arm USB GAIN using its separate conducted confirmation, NOT wide noise.' -ForegroundColor Cyan
    if((Read-Host 'Type CONDUCTED after verifying source OFF, bias OFF, physical attenuation and local receiver admission') -cne 'CONDUCTED'){
        throw 'Conducted acquisition not confirmed; noise evidence retained'
    }
    $gainArgs=@{GeneratorPort=$GeneratorPort;ReceiverPort=$ReceiverPort;WideGain=$true;
        ConfirmGrid=$true;ConfirmBench=$true;Apply=$true;DeviceId=$DeviceId;
        EvidencePath=$gainPath;AttDb=$AttDb;ConfirmWideSource=$ConfirmWideSource;ConfirmHighGain=$ConfirmHighGain}
    & $PSCommandPath @gainArgs
    if(![IO.File]::Exists($gainPath)){throw 'Gain evidence missing; no profile'}
    Write-Host '[STEP 3/3] Verify and compile retained evidence into a staging package.' -ForegroundColor Cyan
    if($NativeNoisePath){
        if((Get-FileHash -LiteralPath $native -Algorithm SHA256).Hash -cne $nativeHash){throw 'Native noise changed after pairing'}
        & $python $compiler --gain $gainPath --native-noise $native --device-id $DeviceId --package $packagePath
    }else{
        & $python $compiler --gain $gainPath --noise $noisePath --package $packagePath
    }
    if($LASTEXITCODE -ne 0){throw 'Matrix compiler failed; raw evidence retained'}
    & $python $compiler --verify-package $packagePath --device-id $DeviceId
    if($LASTEXITCODE -ne 0){throw 'Independent package verification failed; do not install'}
    & $python $compiler --prepare-import $packagePath --device-id $DeviceId --import-dir $dir
    if($LASTEXITCODE -ne 0){throw 'Import preparation failed; preserve staging evidence'}
    Write-Host '[PASS] Integrated staging workflow and local import files; PARTIAL amplitude coverage; local IMPORT confirmation required; HARDWARE CAL NOT QUALIFIED.' -ForegroundColor Green
    return
}
if($OutputDirectory -or $PythonExe -or $NativeNoisePath){throw 'OutputDirectory, PythonExe and NativeNoisePath require IntegratedCal'}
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
    $off=[pscustomobject]@{DB10=-589;Rails=0;ADCpeak=5;SourceNominal='OFF'}
    $a=[pscustomobject]@{DB10=-472;Rails=0;ADCpeak=13;SourceNominal='-60'}
    $b=[pscustomobject]@{DB10=-372;Rails=0;ADCpeak=13;SourceNominal='-50'}
    $p=Get-AdaptivePair $off $a $b
    if($p.NominalStep -ne 10 -or [Math]::Abs($p.SignalStep-10.274554) -gt 0.02 -or $p.WeakSNR -lt 10){
        throw 'Adaptive observed-vector mismatch'
    }
    $a.DB10=-551
    if((Get-AdaptivePoint $off $a).Qualified){throw 'Weak signal wrongly qualified'}
    $a.DB10=-589
    if((Get-AdaptivePoint $off $a).Qualified){throw 'Equal background wrongly qualified'}
    $a.DB10=-472
    foreach($case in @('peak','rails','headroom','drift','slope','sentinel')){
        $bad=[pscustomobject]@{DB10=-422;Rails=0;ADCpeak=13;SourceNominal='-55'}
        switch($case){
            peak {$bad.ADCpeak=8192}
            rails {$bad.Rails=1}
            headroom {$bad.DB10=-149}
            drift {$bad.DB10=-600}
            slope {$bad.DB10=-372}
            sentinel {$bad.DB10=-32768}
        }
        $rejected=$false
        try{$null=Get-AdaptivePair $off $a $bad}catch{$rejected=$true}
        if(!$rejected){throw "Adaptive guard failed: $case"}
    }
    Write-Host '[PASS] Adaptive observation vector, noise and six rejection cases' -ForegroundColor Green
    Write-Host '[PASS] All 7 ATT plans and invalid ATT rejection' -ForegroundColor Green
    $extended=New-Request 1 15 70000 40 62
    if($extended[8] -ne 143 -or [BitConverter]::ToUInt16($extended,9) -ne 10000 -or $extended[11] -ne 191){throw '7GHz request layout'}
    $rejected=$false
    try{$null=New-Request 1 15 70001 40 62}catch{$rejected=$true}
    if(!$rejected){throw '7GHz overflow accepted'}
    $gridPacket=New-Request 0x12345678 5 800 16 16
    if($gridPacket[9] -ne 32 -or $gridPacket[10] -ne 3 -or $gridPacket[11] -ne 72){throw 'Grid packet layout'}
    $contexts=@(Get-GridContexts)
    if($contexts.Count -ne 42){throw 'Grid context inventory'}
    foreach($ctx in $contexts){$null=New-Request 1 5 $ctx.MHz $ctx.Lna $ctx.Vga}
    $rejected=$false
    try{$null=New-Request 1 5 100 32 2}catch{$rejected=$true}
    if(!$rejected){throw 'Excess grid gain accepted'}
    $centers=@(Get-ResponseCenters);$offsets=@(Get-ResponseOffsets)
    if($centers.Count -ne 7 -or $offsets.Count -ne 19 -or $offsets[9] -ne 0){throw 'Response inventory'}
    foreach($c in $centers){
        foreach($d in $offsets){
            $f=[int64]$c*1000000+$d
            if($f -lt 8000000 -or $f -gt 800000000){throw 'Response frequency bounds'}
        }
    }
    $noiseRows=@(0..31|ForEach-Object {[pscustomobject]@{DB10=(-600+($_ % 11));Rails=0;ADCpeak=8}})
    $noise=Get-TerminatedSummary $noiseRows
    if(!$noise.Stable -or $noise.SpreadDB10 -ne 10 -or $noise.MedianDB10 -ne -595){throw 'Terminated median vector'}
    $noiseRows[31].DB10=-550
    if((Get-TerminatedSummary $noiseRows).Stable){throw 'Unstable termination accepted'}
    $rejected=$false
    try{$null=Get-TerminatedSummary @($noiseRows[0])}catch{$rejected=$true}
    if(!$rejected){throw 'Short noise context accepted'}
    Write-Host '[PASS] Terminated reference summary and rejection vectors' -ForegroundColor Green
    $extendedContexts=@(Get-WideContexts -Extended)
    if($extendedContexts.Count -ne 11904){throw 'Extended inventory'}
    $admitted=@($extendedContexts|Where-Object {Test-WideGainSource $_})
    if(!$admitted.Count -or @($admitted|Where-Object {$_.Amp -ne 0 -or ($_.Lna+$_.Vga) -gt 32}).Count){throw 'Wide source envelope'}
    $counts=@{}
    foreach($c in $extendedContexts){
        $reason=Get-WideGainAdmission $c
        if(!$counts.ContainsKey($reason)){$counts[$reason]=0}
        $counts[$reason]++
        $low=($c.Code -ge 1 -and $c.Code -le 8000 -and $c.Amp -eq 0 -and ($c.Lna+$c.Vga) -le 32)
        if($low -ne ($reason -eq 'ADMITTED')){throw 'Low source admission regression'}
        $wide=($c.Amp -eq 0 -and ($c.Lna+$c.Vga) -le 32)
        if($wide -ne ((Get-WideGainAdmission $c -AllowWideSource) -eq 'ADMITTED')){
            throw 'Wide source admission regression'
        }
    }
    if($counts.Count -ne 4 -or $counts['ADMITTED'] -ne 585 -or $admitted.Count -ne 585){
        throw 'Low source admission inventory'
    }
    $all=@($extendedContexts|Where-Object {(Get-WideGainAdmission $_ -AllowWideSource) -eq 'ADMITTED'})
    $maxCount=0;$directCount=0
    foreach($c in $extendedContexts){
        $direct=Get-ContextGainPlan $c 0
        if($null -ne $direct){$directCount++}
        $p=Get-ContextGainPlan $c 80
        if($null -eq $p -or $p.Weak -ne -70 -or $p.Strong -gt -20 -or
           $p.Strong-$p.Att -gt (-50-[Math]::Max(0,($c.Lna+$c.Vga)-32)-20*$c.Amp)){
            throw 'High gain envelope'
        }
        $maxCount++
    }
    if($maxCount -ne 11904 -or $directCount -ne 2604){throw 'High gain inventory'}
    Write-Host '[PASS] Conditional high gain plans: 11904 at verified ATT80; 2604 at DIRECT; no physical qualification' -ForegroundColor Green
    if($all.Count -ne 1395 -or (Get-WideSourceCommand 'SINE') -ne 'output normal' -or
       (Get-WideSourceCommand 'SQUARE') -ne 'output normal' -or
       (Get-WideSourceCommand 'MIXER') -ne 'output mixer'){throw 'Wide source mode plan'}
    foreach($edge in @(@(0,'UNAVAILABLE'),@(1,'SINE'),@(9000,'SINE'),@(9001,'SQUARE'),
                      @(60000,'SQUARE'),@(60001,'MIXER'),@(70000,'MIXER'),@(70001,'UNAVAILABLE'))){
        if((Get-WideSourceMode $edge[0]) -ne $edge[1]){throw 'Source mode boundary'}
    }
    $modeCounts=@{}
    foreach($c in $extendedContexts){
        $mode=Get-WideSourceMode $c.Code
        if(!$modeCounts.ContainsKey($mode)){$modeCounts[$mode]=0}
        $modeCounts[$mode]++
    }
    if($modeCounts['SINE'] -ne 4992 -or $modeCounts['SQUARE'] -ne 6144 -or
       $modeCounts['MIXER'] -ne 768){throw 'Source mode inventory'}
    Write-Host '[PASS] GAIN waveform plan: 11904 contexts, 585 low-band and 1395 conditional wide candidates; gain/headroom limits retained' -ForegroundColor Green
    Write-Host '[PASS] GAIN inventory: 11904 admission classifications; wide source requires physical qualification' -ForegroundColor Green
    $wideContexts=@(Get-WideContexts)
    if($wideContexts.Count -ne 11136){throw 'Wide inventory'}
    foreach($ctx in $wideContexts){$null=New-Request 1 (7+$ctx.Amp) $ctx.Code $ctx.Lna $ctx.Vga;$null=New-Request 1 (11+$ctx.Amp) $ctx.Code $ctx.Lna $ctx.Vga}
    $batchRows=@(1..32|ForEach-Object {[pscustomobject]@{Epoch=7;Transaction=$_}})
    if((Assert-BatchIdentity $batchRows 6) -ne 7){throw 'Batch identity vector'}
    foreach($case in @('stale','replay','mixed','short')){
        $batchRows=@(1..32|ForEach-Object {[pscustomobject]@{Epoch=7;Transaction=$_}})
        $previous=6
        if($case -eq 'stale'){$previous=7}
        if($case -eq 'replay'){$batchRows[16].Transaction=16}
        if($case -eq 'mixed'){$batchRows[16].Epoch=8}
        if($case -eq 'short'){$batchRows=@($batchRows[0..30])}
        $rejected=$false
        try{$null=Assert-BatchIdentity $batchRows $previous}catch{$rejected=$true}
        if(!$rejected){throw "Batch invalid identity accepted: $case"}
    }
    Write-Host '[PASS] Batch identity and rejection cases' -ForegroundColor Green
    Write-Host '[PASS] Wide terminated context inventory, 11136 contexts' -ForegroundColor Green
    Write-Host '[PASS] Grid context inventory and packet layout' -ForegroundColor Green
    Write-Host '[PASS] HOST packet golden vectors, 384 response bit flips' -ForegroundColor Green
    return
}
if($ExtendedNoise -and (!$NoiseOnly -or !$Wide -or !$Batch -or $WideGain)){
    throw 'ExtendedNoise requires terminated Wide Batch mode'
}
if($WideGain -and ($NoiseOnly -or $Grid -or $LinkOnly -or $Adaptive -or $QuickCheck -or $Wide -or $Batch -or $ConfirmTermination)){
    throw 'WideGain requires a separate locally admitted conducted session'
}
if($QuickCheck -and ($NoiseOnly -or $Grid -or $LinkOnly -or $Adaptive)){throw 'QuickCheck is a fixed reference bench mode'}
if($Wide -and !$NoiseOnly){throw 'Wide is currently isolated terminated mode only'}
if($Batch -and (!$Wide -or !$NoiseOnly)){throw 'Batch is isolated Wide NoiseOnly only'}
if($NoiseOnly){
    if($Grid -or $LinkOnly -or $Adaptive -or $GeneratorPort -or $ConfirmBench -or $ConfirmGrid -or $ConfirmLink -or $AttDb -ne '0'){
        throw 'NoiseOnly requires isolated receiver and no generator or ATT'
    }
    if($ExtendedNoise){Write-Host '[PLAN] NPM2 terminated sweep: 11904 contexts, 100 kHz to 7 GHz; 32 captures per context.' -ForegroundColor Cyan}
    elseif($Wide){Write-Host '[PLAN] INTERNAL WIDE NOISE: direct 50 ohm termination, no generator, bias OFF; 11136 contexts, AMP OFF/ON. Local wide confirmation required.' -ForegroundColor Cyan}
    else{Write-Host '[PLAN] INTERNAL NOISE: direct 50 ohm termination, no generator connection, bias/AMP OFF. 42 contexts x 32 independent observations, raw integrated dBFS only.' -ForegroundColor Cyan}
    if($Batch){Write-Host '[PLAN] INTERNAL BATCH: 32 separately retired observations per context, one RF owner; not hardware-qualified.' -ForegroundColor Cyan}
    if(!$Apply){Write-Host '[PASS] Noise DryRun: no ports opened' -ForegroundColor Green;return}
    if(!$ConfirmTermination -or $ReceiverPort -notmatch '^COM[1-9][0-9]*$' -or !$EvidencePath -or [string]::IsNullOrWhiteSpace($DeviceId)){
        throw 'Noise Apply requires ConfirmTermination, receiver port, DeviceId and new EvidencePath'
    }
    if([IO.Path]::GetExtension($EvidencePath) -ne '.json' -or (Test-Path -LiteralPath $EvidencePath)){throw 'Noise evidence must be a new JSON file'}
    $EvidencePath=[IO.Path]::GetFullPath($EvidencePath)
}elseif($ConfirmTermination){throw 'ConfirmTermination requires NoiseOnly'}
elseif($Grid -and $LinkOnly){throw 'Grid requires conducted USB BENCH'}
elseif(!$Grid -and !$WideGain -and ($ConfirmGrid -or $EvidencePath -or $DeviceId)){throw 'Grid arguments require Grid'}
if($NoiseOnly){
    # Admission above is independent of source-mode plans.
}elseif($LinkOnly){
    if($Adaptive){throw 'Adaptive requires conducted USB BENCH, not LinkOnly'}
    Write-Host '[PLAN] USB LINK only; no generator, no RX, no SD writes.' -ForegroundColor Cyan
    if(!$Apply){Write-Host '[PASS] Link DryRun: no ports opened' -ForegroundColor Green;return}
    if(!$ConfirmLink -or $ConfirmBench -or $GeneratorPort -or $ReceiverPort -notmatch '^COM[1-9][0-9]*$'){
        throw 'Link Apply requires ConfirmLink, receiver port only and no ConfirmBench'
    }
}else{
if($WideGain){
    Write-Host '[PLAN] WIDE GAIN: 11904 context inventory; default 100 kHz to 800 MHz, AMP OFF, LNA+VGA <=32 dB.' -ForegroundColor Cyan
    if($ConfirmWideSource){
        Write-Host '[PLAN] Conditional wide source: all 31 frequency nodes, including experimental >6 GHz. Physical frequency/level confirmation required; nominal K only.' -ForegroundColor Yellow
    }
    if($ConfirmHighGain){
        Write-Host '[PLAN] High gain/AMP: context-specific bounded level windows; unavailable if fewer than two levels fit. Actual input verification required.' -ForegroundColor Yellow
    }
    Write-Host '[PLAN] Nominal source-mode inventory: SINE=4992, SQUARE=6144, MIXER=768; mode capability is not level qualification.' -ForegroundColor Cyan
}elseif($Grid){
    Write-Host '[PLAN] INTERNAL GRID: 42 contexts plus 7 fixed-RX response sweeps, AMP OFF, total nominal gain <=32; no SD writes.' -ForegroundColor Cyan
    Write-Host '[PLAN] Grid Apply is reserved for an explicitly admitted integrated hardware audit.' -ForegroundColor Yellow
}else{Write-Host '[PLAN] 100 MHz fixed conducted RX bench; raw dBFS only; no SD/calibration writes.' -ForegroundColor Cyan}
$plan=Get-BenchPlan ([int]$AttDb)
Write-Host ("[PLAN] Physical external ATT={0} dB nominal (0=DIRECT); operator must confirm actual connection." -f $plan.Att) -ForegroundColor Cyan
Write-Host '[PLAN] 50 ohm shielded cable, no antenna, bias tee OFF; RF AMP OFF.' -ForegroundColor Cyan
if($Adaptive -or $Grid -or $WideGain){
    Write-Host ("[PLAN] adaptive source OFF, start {0} dBm, increase by at most 5 dB, cap {1} dBm; nominal RX cap {2} dBm." -f $plan.Weak,$plan.Strong,($plan.Strong-$plan.Att)) -ForegroundColor Cyan
    Write-Host '[PLAN] two points SNR >=10 dB, nominal step 5..10 dB, corrected step residual <=2 dB, final OFF background drift <=1 dB.' -ForegroundColor Cyan
}else{
    Write-Host ("[PLAN] source OFF, {0}, {1} dBm; nominal RX {2}, {3} dBm before cable loss; return RF OFF." -f $plan.Weak,$plan.Strong,($plan.Weak-$plan.Att),($plan.Strong-$plan.Att)) -ForegroundColor Cyan
}
if(!$Apply){Write-Host '[PASS] DryRun: no ports opened' -ForegroundColor Green;return}
if(!$ConfirmBench -or $ConfirmLink -or $GeneratorPort -notmatch '^COM[1-9][0-9]*$' -or
   $ReceiverPort -notmatch '^COM[1-9][0-9]*$' -or $GeneratorPort -eq $ReceiverPort){
    throw 'Apply requires distinct COM ports and explicit ConfirmBench'
}
if($Grid -or $WideGain){
    if(!$ConfirmGrid -or !$EvidencePath -or [string]::IsNullOrWhiteSpace($DeviceId)){throw 'Grid requires explicit ConfirmGrid, DeviceId and new EvidencePath'}
    if([IO.Path]::GetExtension($EvidencePath) -ne '.json' -or (Test-Path -LiteralPath $EvidencePath)){throw 'Grid evidence must be a new JSON file'}
    $EvidencePath=[IO.Path]::GetFullPath($EvidencePath)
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
function Invoke-Receiver([byte]$Op,[byte]$Status,[int]$MHz=0,[int]$Lna=0,[int]$Vga=0){
    $script:seq++
    $b=New-Request $script:seq $Op $MHz $Lna $Vga
    $rx.Write($b,0,$b.Length)
    $count=1
    if($Op -in @(11,12)){$count=32}
    for($i=0;$i -lt $count;$i++){
        [byte[]]$r=New-Object byte[] 48
        $n=0;$t=[Diagnostics.Stopwatch]::StartNew()
        while($n -lt 48 -and $t.ElapsedMilliseconds -lt 10000){
            try{$n+=$rx.Read($r,$n,48-$n)}catch [TimeoutException]{}
        }
        if($n -ne 48){throw 'Receiver response timeout'}
        Read-Reply $r $script:seq $b[8] $Status
    }
}
function Write-NewEvidence($Evidence) {
    $json=$Evidence|ConvertTo-Json -Depth 9
    $bytes=[Text.Encoding]::UTF8.GetBytes($json)
    $stream=[IO.File]::Open($EvidencePath,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try{$stream.Write($bytes,0,$bytes.Length);$stream.Flush($true)}finally{$stream.Dispose()}
    if([IO.File]::ReadAllText($EvidencePath) -cne $json){throw 'Evidence readback mismatch'}
}
function Set-BenchSourceFrequency([int64]$Hz,[string]$Mode='',[switch]$AllowUnresolved) {
    if($Mode){
        if(!$WideGain -or $Hz -lt 100000 -or $Hz -gt 7000000000 -or
           ($Hz -gt 800000000 -and !$ConfirmWideSource) -or
           ($Mode -ne (Get-WideSourceMode ([int]($Hz/100000))) -and
            !($Mode -eq 'MIXER' -and $Hz -gt 900000000 -and $ConfirmWideSource))){
            throw 'Wide source frequency/mode outside admitted plan'
        }
    }elseif($Hz -lt 8000000 -or $Hz -gt 800000000){throw 'Source frequency outside bounded internal grid'}
    $null=Invoke-Generator 'output off'
    if($Mode){$null=Invoke-Generator (Get-WideSourceCommand $Mode)}
    $null=Invoke-Generator ("sweep cw "+$Hz)
    $reply=Invoke-Generator 'sweep'
    if($reply -notmatch ('(?m)^\s*'+$Hz+'\s+'+$Hz+'\s+\d+\s*$')){
        if($AllowUnresolved){return $false}
        throw 'Grid CW readback mismatch'
    }
    if($AllowUnresolved){return $true}
}
function Invoke-BenchSample([string]$Label) {
    if($Label -ne 'OFF'){
        $level=[int]$Label
        if($level -lt $plan.Weak -or $level -gt $plan.Strong -or ($level-$plan.Att) -gt -50){
            throw 'Source level outside bounded bench plan'
        }
        $null=Invoke-Generator 'output off'
        $null=Invoke-Generator ("level "+$Label)
        $null=Invoke-Generator 'output on'
    }
    Start-Sleep -Milliseconds 500
    if($WideGain){$o=Invoke-Receiver (14+$ctx.Amp) 2 $ctx.Code $ctx.Lna $ctx.Vga}
    elseif($Grid){$o=Invoke-Receiver 5 2 $ctx.MHz $ctx.Lna $ctx.Vga}
    else{$o=Invoke-Receiver 2 2}
    if($o.Epoch -le $script:lastEpoch){throw 'Stale RX epoch'}
    $script:lastEpoch=$o.Epoch
    $null=Invoke-Generator 'output off'
    $rxNominal=$null
    if($Label -ne 'OFF'){$rxNominal=[int]$Label-$plan.Att}
    $observation=[pscustomobject]@{
        SourceNominal=$Label;AttDb=$plan.Att;RxNominal=$rxNominal;RawDBFS=$o.DB10/10.0;DB10=$o.DB10
        Epoch=$o.Epoch;Transaction=$o.Transaction;Coverage=$o.Coverage
        Rails=$o.Rails;ADCsum=$o.Sum;ADCpeak=$o.Peak
    }
    Write-Host ("[RAW] Source={0} dBFS={1} epoch={2} rails={3}" -f $Label,$observation.RawDBFS,$o.Epoch,$o.Rails) -ForegroundColor Cyan
    return $observation
}
function Invoke-AdaptiveContext([switch]$AllowIncomplete) {
    $observations=@();$adaptivePair=$null
        $off=Invoke-BenchSample 'OFF'
        $observations+=$off
        Assert-AdaptiveRaw $off
        $anchor=$null;$second=$null
        for($level=$plan.Weak;;$level=[Math]::Min($plan.Strong,$level+5)){
            $on=Invoke-BenchSample ([string]$level)
            $observations+=$on
            $point=Get-AdaptivePoint $off $on
            if($point.Qualified){
                Write-Host ("[INFO] Estimated SNR={0:F2} dB, corrected={1:F2} dBFS" -f $point.SNR,$point.SignalDBFS) -ForegroundColor Yellow
                if($null -eq $anchor){$anchor=$on}
                else{
                    $adaptivePair=Get-AdaptivePair $off $anchor $on
                    $second=$on
                    break
                }
            }else{
                if($null -ne $anchor){throw 'Adaptive SNR fell as source increased'}
                Write-Host '[INFO] Insufficient SNR; next bounded step only if available' -ForegroundColor Yellow
            }
            if($level -ge $plan.Strong){break}
        }
        if($null -eq $adaptivePair -and !$AllowIncomplete){throw 'No qualified adaptive pair within existing level envelope'}
        $offAfter=Invoke-BenchSample 'OFF'
        $observations+=$offAfter
        Assert-AdaptiveRaw $offAfter
        if([Math]::Abs($offAfter.DB10-$off.DB10) -gt 10){throw 'Adaptive OFF background drift exceeds 1 dB'}
        if($null -ne $adaptivePair){
        $null=Get-AdaptivePair $offAfter $anchor $second
        Write-Host ("[INFO] Adaptive pair nominal step={0} dB, corrected={1:F2} dB, SNR={2:F2}/{3:F2} dB; repeat OFF qualified" -f $adaptivePair.NominalStep,$adaptivePair.SignalStep,$adaptivePair.WeakSNR,$adaptivePair.StrongSNR) -ForegroundColor Yellow
        }
        return [pscustomobject]@{Observations=$observations;Pair=$adaptivePair;Qualified=($null -ne $adaptivePair)}

}
$gen=$null;$rx=$null;$sourceIdentified=$false;$offConfirmed=$false;$script:seq=[uint32](Get-Random -Minimum 1000 -Maximum 2000000000)
try{
    if($NoiseOnly){
        # No generator port is opened in this branch. User confirms actual
        # termination; software cannot infer a physical 50 ohm load.
        $rx=Open-Port $ReceiverPort
        if($Wide){$null=Invoke-Receiver 9 1;$contexts=Get-WideContexts -Extended:$ExtendedNoise}
        else{$null=Invoke-Receiver 6 1;$contexts=Get-GridContexts}
        $script:lastEpoch=[uint64]0
        $noiseContexts=New-Object 'System.Collections.Generic.List[object]'
        foreach($ctx in $contexts){
            $rows=@()
            if($Batch){
                $batchRows=@(Invoke-Receiver (11+$ctx.Amp) 2 $ctx.Code $ctx.Lna $ctx.Vga)
                $script:lastEpoch=Assert-BatchIdentity $batchRows $script:lastEpoch
            }
            for($i=0;$i -lt 32;$i++){
                if($Batch){$o=$batchRows[$i]}
                else{
                    if($Wide){$o=Invoke-Receiver (7+$ctx.Amp) 2 $ctx.Code $ctx.Lna $ctx.Vga}
                    else{$o=Invoke-Receiver 5 2 $ctx.MHz $ctx.Lna $ctx.Vga}
                    if($o.Epoch -le $script:lastEpoch){throw 'Stale RX epoch'}
                    $script:lastEpoch=$o.Epoch
                }
                $row=[pscustomobject]@{SourceNominal='OFF';AttDb=0;RxNominal=$null;RawDBFS=$o.DB10/10.0;DB10=$o.DB10;Epoch=$o.Epoch;Transaction=$o.Transaction;Coverage=$o.Coverage;Rails=$o.Rails;ADCsum=$o.Sum;ADCpeak=$o.Peak}
                Assert-AdaptiveRaw $row
                $rows+=$row
            }
            $summary=Get-TerminatedSummary $rows
            if($Wide){
                $noiseContexts.Add([pscustomobject]@{Code=$ctx.Code;Lna=$ctx.Lna;Vga=$ctx.Vga;Amp=$ctx.Amp;Stable=$summary.Stable;Observations=$rows})
                Write-Host ("[NOISE] {0} Hz LNA={1} VGA={2} AMP={3}: stable={4}" -f ([int64]$ctx.Code*100000),$ctx.Lna,$ctx.Vga,$ctx.Amp,$summary.Stable) -ForegroundColor Cyan
            }else{
                $noiseContexts.Add([pscustomobject]@{MHz=$ctx.MHz;Lna=$ctx.Lna;Vga=$ctx.Vga;Stable=$summary.Stable;Observations=$rows})
                Write-Host ("[NOISE] {0} MHz LNA={1} VGA={2}: median={3:F1} dBFS, spread={4:F1} dB, stable={5}" -f $ctx.MHz,$ctx.Lna,$ctx.Vga,($summary.MedianDB10/10.0),($summary.SpreadDB10/10.0),$summary.Stable) -ForegroundColor Cyan
            }
        }
        $null=Invoke-Receiver 3 3
        $evidence=[ordered]@{Schema='NEPTUN_TERMINATED_RAW_1';DeviceId=$DeviceId;Board='PRALINE';SDK='5a2d755e436bfb364c1058334e7387ba322cc96a';RateHz=20000000;WidthHz=1000000;Amp=0;Dc=2;TerminationConfirmed=$true;EndAck=$true;Contexts=$noiseContexts}
        if($Wide){$evidence.Schema='NEPTUN_TERMINATED_WIDE_RAW_1';$evidence.Remove('Amp');$evidence.Remove('WidthHz')}
        if($Batch){$evidence.Schema='NEPTUN_TERMINATED_WIDE_RAW_2'}
        if($ExtendedNoise){$evidence.Schema='NEPTUN_TERMINATED_WIDE_RAW_3'}
        Write-NewEvidence $evidence
        $stable=@($noiseContexts|Where-Object {$_.Stable}).Count
        Write-Host ("[PASS] terminated evidence transport: {0}/{1} stable; no PSD or physical calibration PASS" -f $stable,$noiseContexts.Count) -ForegroundColor Green
        return
    }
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
    if($WideGain -and $ConfirmWideSource){
        Write-Host '[SAFETY] Verify actual source frequency and output levels for SQUARE and MIXER, including any required attenuation, before using the extended plan.' -ForegroundColor Yellow
        Write-Host ("[SAFETY] All commanded levels {0}..{1} dBm; verified input must remain within the conducted envelope, RF OFF while changing connections." -f $plan.Weak,$plan.Strong) -ForegroundColor Yellow
        if((Read-Host 'Type SOURCE VERIFIED only if the physical source envelope is independently confirmed for the requested modes and frequencies') -cne 'SOURCE VERIFIED'){
            throw 'Extended physical source envelope not confirmed'
        }
    }
    if($WideGain -and $ConfirmHighGain){
        Write-Host ("[SAFETY] High gain/AMP requires independently verified actual source levels and nominal external attenuation {0} dB, including all selected frequencies/modes. Never infer actual levels from command ACK." -f $AttDb) -ForegroundColor Yellow
        if((Read-Host 'Type GAIN PATH VERIFIED only if the physical level/attenuation envelope has been verified') -cne 'GAIN PATH VERIFIED'){
            throw 'High gain physical path not confirmed'
        }
    }
    $rx=Open-Port $ReceiverPort
    if($WideGain){$null=Invoke-Receiver 13 1}
    elseif($Grid){$null=Invoke-Receiver 6 1}
    elseif($QuickCheck){$null=Invoke-Receiver 10 1}
    else{$null=Invoke-Receiver 1 1}
    Write-Host '[PASS] Receiver locally armed HELLO' -ForegroundColor Green
    foreach($cmd in @('mode output','output off','pause','output normal',
                       'sweep cw 100000000',('level '+$plan.Weak),'modulation off')){
        $null=Invoke-Generator $cmd
    }
    $r=Invoke-Generator 'sweep'
    if($r -notmatch '(?m)^\s*100000000\s+100000000\s+\d+\s*$'){throw 'CW readback mismatch'}
    $null=Invoke-Generator 'resume'
    $observations=@()
    $script:lastEpoch=[uint64]0
    $adaptivePair=$null
    if($WideGain){
        $gainResults=New-Object 'System.Collections.Generic.List[object]'
        $lastCode=-1
        $sourceMode='UNAVAILABLE'
        $sourceReady=$false
        $admissionCounts=@{}
        foreach($ctx in (Get-WideContexts -Extended)){
            $width=1000000;if($ctx.Code -lt 10){$width=100000}
            $row=[ordered]@{Code=$ctx.Code;Lna=$ctx.Lna;Vga=$ctx.Vga;Amp=$ctx.Amp;
                WidthHz=$width;SourceMode='UNAVAILABLE';ReferenceId=$null;Qualified=$false;Observations=@()}
            $reason=Get-WideGainAdmission $ctx -AllowWideSource:$ConfirmWideSource
            if($ConfirmHighGain -and $reason -ne 'SOURCE_FREQUENCY'){
                $plan=Get-ContextGainPlan $ctx ([int]$AttDb)
                $reason=if($null -eq $plan){'LEVEL_WINDOW'}else{'ADMITTED'}
            }
            if($reason -eq 'ADMITTED'){
                if($lastCode -ne $ctx.Code){
                    $sourceMode=Get-WideSourceMode $ctx.Code
                    $hz=[int64]$ctx.Code*100000
                    $sourceReady=Set-BenchSourceFrequency $hz $sourceMode -AllowUnresolved
                    # Normal high-band source may quantize CW frequency.
                    # Retry the explicitly admitted mixer mode only while RF OFF.
                    if(!$sourceReady -and $sourceMode -eq 'SQUARE' -and $ConfirmWideSource){
                        $sourceMode='MIXER'
                        $sourceReady=Set-BenchSourceFrequency $hz $sourceMode -AllowUnresolved
                    }
                    $lastCode=$ctx.Code
                }
                if(!$sourceReady){$reason='CW_UNRESOLVED'}
                else{
                    $result=Invoke-AdaptiveContext -AllowIncomplete
                    $row.SourceMode=$sourceMode
                    # Nominal source provenance, not a calibrated external standard.
                    $row.ReferenceId=if($ConfirmHighGain){'ZS407_OPERATOR_VERIFIED_GAIN_PATH'}elseif($sourceMode -eq 'SINE'){'ZS407_PINNED_NOMINAL_CW'}else{'ZS407_OPERATOR_VERIFIED_WIDE_NOMINAL'}
                    $row.Qualified=$result.Qualified
                    $row.Observations=$result.Observations
                }
            }
            if(!$admissionCounts.ContainsKey($reason)){$admissionCounts[$reason]=0}
            $admissionCounts[$reason]++
            $gainResults.Add([pscustomobject]$row)
        }
        foreach($reason in @('ADMITTED','SOURCE_FREQUENCY','AMP_UNQUALIFIED','GAIN_UNQUALIFIED','CW_UNRESOLVED','LEVEL_WINDOW')){
            $count=0;if($admissionCounts.ContainsKey($reason)){$count=$admissionCounts[$reason]}
            Write-Host ("[GAIN COVERAGE] {0}: {1}" -f $reason,$count) -ForegroundColor Cyan
        }
    }elseif($Grid){
        $gridResults=@()
        foreach($ctx in (Get-GridContexts)){
            $hz=[int64]$ctx.MHz*1000000
            Set-BenchSourceFrequency $hz
            Write-Host ("[GRID] {0} MHz LNA={1} VGA={2}" -f $ctx.MHz,$ctx.Lna,$ctx.Vga) -ForegroundColor Cyan
            $result=Invoke-AdaptiveContext -AllowIncomplete
            $gridResults+=[pscustomobject]@{MHz=$ctx.MHz;Lna=$ctx.Lna;Vga=$ctx.Vga;Qualified=$result.Qualified;Observations=$result.Observations}
            $observations+=$result.Observations
        }
        $responseResults=@()
        foreach($center in (Get-ResponseCenters)){
            # No change of receiver frequency/gain while sweeping the tone.
            $ctx=[pscustomobject]@{MHz=$center;Lna=16;Vga=16}
            $hz=[int64]$center*1000000
            Set-BenchSourceFrequency $hz
            $before=Invoke-BenchSample 'OFF'
            Assert-AdaptiveRaw $before
            $points=@()
            foreach($offset in (Get-ResponseOffsets)){
                Set-BenchSourceFrequency ($hz+$offset)
                $on=Invoke-BenchSample ([string]$plan.Strong)
                Assert-AdaptiveRaw $on
                $points+=[pscustomobject]@{OffsetHz=$offset;Observation=$on}
            }
            Set-BenchSourceFrequency $hz
            $repeat=Invoke-BenchSample ([string]$plan.Strong)
            $after=Invoke-BenchSample 'OFF'
            Assert-AdaptiveRaw $repeat
            Assert-AdaptiveRaw $after
            if([Math]::Abs($after.DB10-$before.DB10) -gt 10){throw 'Response background drift exceeds 1 dB'}
            $responseResults+=[pscustomobject]@{MHz=$center;Lna=16;Vga=16;OffBefore=$before;Points=$points;CenterRepeat=$repeat;OffAfter=$after}
            Write-Host ("[RESPONSE] {0} MHz: 19 offsets captured, raw only" -f $center) -ForegroundColor Cyan
        }
    }elseif($Adaptive){
        $result=Invoke-AdaptiveContext
        $observations=$result.Observations
    }else{
        foreach($label in @('OFF',[string]$plan.Weak,[string]$plan.Strong)){
            $observations+=Invoke-BenchSample $label
        }
        Write-Host ("[INFO] Nominal {0} dB source step; observed integrated dBFS step {1:F1} dB" -f $plan.Step,(($observations[2].DB10-$observations[1].DB10)/10.0)) -ForegroundColor Yellow
    }
    $null=Invoke-Receiver 3 3
    if(!$WideGain){$observations|Format-Table -AutoSize}
    Write-Host '[INFO] Raw observations only; not an amplitude or noise calibration PASS.' -ForegroundColor Yellow
}
finally{
    if($gen -and $gen.IsOpen -and $sourceIdentified){
        try{$null=Invoke-Generator 'output off';$offConfirmed=$true;Write-Host '[INFO] RF OFF command acknowledged' -ForegroundColor Yellow}
        catch{Write-Host '[ERROR] RF OFF not confirmed; switch output OFF manually' -ForegroundColor Red}
    }
    if($rx){if($rx.IsOpen){$rx.Close()};$rx.Dispose()}
    if($gen){if($gen.IsOpen){$gen.Close()};$gen.Dispose()}
    if($NoiseOnly){Write-Host '[CHECK] Verify USB BENCH OFF; keep generator disconnected.' -ForegroundColor Yellow}
    elseif($LinkOnly){Write-Host '[CHECK] Receiver USB LINK OFF; EXIT manually.' -ForegroundColor Yellow}
    else{Write-Host '[CHECK] Verify source RF OFF and receiver USB BENCH OFF manually.' -ForegroundColor Yellow}
}
if(!$LinkOnly){
    if(!$offConfirmed){throw 'Final source RF OFF acknowledgment missing'}
    if($WideGain){
        $evidence=[ordered]@{Schema='NEPTUN_GAIN_WIDE_RAW_2';DeviceId=$DeviceId;Board='PRALINE';SDK='5a2d755e436bfb364c1058334e7387ba322cc96a';Generator='tinySA4_v1.4-354-gd17726a';AttDb=[int]$AttDb;RateHz=20000000;Dc=2;EndAck=$true;OffAck=$true;Contexts=$gainResults}
        if($ConfirmHighGain){$evidence.Schema='NEPTUN_GAIN_WIDE_RAW_3';$evidence.Add('HighGainConfirmed',$true)}
        Write-NewEvidence $evidence
        $qualified=@($gainResults|Where-Object {$_.Qualified}).Count
        Write-Host ("[PASS] Wide gain transport: {0}/{1} relative pairs; other contexts unqualified or unavailable; NOT full physical CAL." -f $qualified,$gainResults.Count) -ForegroundColor Green
    }elseif($Grid){
        $evidence=[ordered]@{Schema='NEPTUN_GRID_RAW_2';DeviceId=$DeviceId;Board='PRALINE';SDK='5a2d755e436bfb364c1058334e7387ba322cc96a';Generator='tinySA4_v1.4-354-gd17726a';AttDb=[int]$AttDb;RateHz=20000000;WidthHz=1000000;Amp=0;Dc=2;EndAck=$true;OffAck=$true;Contexts=$gridResults;Responses=$responseResults}
        Write-NewEvidence $evidence
        $qualified=@($gridResults|Where-Object {$_.Qualified}).Count
        Write-Host ("[INFO] Grid completed: {0}/{1} relative pairs; others remain unqualified; raw evidence saved; no calibration profile." -f $qualified,$gridResults.Count) -ForegroundColor Yellow
        Write-Host '[PASS] grid capture transport and RF OFF ACK; physical calibration NOT QUALIFIED' -ForegroundColor Green
    }elseif($Adaptive){Write-Host '[PASS] bounded adaptive pair and background checks; RF OFF ACK; physical calibration NOT QUALIFIED' -ForegroundColor Green}
    else{Write-Host '[PASS] coordinated raw observations; RF OFF ACK; physical calibration NOT QUALIFIED' -ForegroundColor Green}
}
