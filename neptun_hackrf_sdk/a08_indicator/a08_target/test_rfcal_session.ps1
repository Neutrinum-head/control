# SPDX-License-Identifier: GPL-2.0-or-later
# Test actual controller orchestration in memory. Only the transport
# functions and sleep are substituted; production script is unchanged.
# Synthetic evidence is isolated in a temporary CI directory.
[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$path=Join-Path $PSScriptRoot 'rfcal_bench.ps1'
# Dry-run and pre-hardware admission of the actual outer workflow.
& $path -IntegratedCal
foreach($invalid in @(
    @{IntegratedCal=$true;Wide=$true},
    @{IntegratedCal=$true;ConfirmBench=$true},
    @{IntegratedCal=$true;Apply=$true},
    @{OutputDirectory='unused'}
)){
    $rejected=$false
    try{& $path @invalid}catch{$rejected=$true}
    if(!$rejected){throw 'IntegratedCal mixed or incomplete admission accepted'}
}
Write-Host '[PASS] IntegratedCal DryRun and four pre-hardware admission cases' -ForegroundColor Green
$source=[IO.File]::ReadAllText($path)
$tokens=$null;$parseErrors=$null
$ast=[System.Management.Automation.Language.Parser]::ParseInput($source,[ref]$tokens,[ref]$parseErrors)
if($parseErrors.Count){throw 'Controller syntax error'}
$replacements=@{}
$replacements['Open-Port']=@'
function Open-Port([string]$Name){
    if($Name -notin @('COM998','COM999')){throw 'Unexpected simulated port'}
    if($sim.Noise -and $Name -eq 'COM998'){throw 'Generator opened in terminated mode'}
    $sim.Ports.Add($Name)
    $p=[pscustomobject]@{IsOpen=$true}
    $p|Add-Member ScriptMethod Close {$this.IsOpen=$false}
    $p|Add-Member ScriptMethod Dispose {}
    return $p
}
function Start-Sleep {param([int]$Milliseconds)}
'@
$replacements['Invoke-Generator']=@'
function Invoke-Generator([string]$Command){
    if($sim.Noise){throw 'Generator command in terminated mode'}
    $sim.Commands.Add($Command)
    if($Command -eq 'version'){return "tinySA4_v1.4-354-gd17726a HW Version:V0.5.4 max2871"}
    if($Command -eq 'output off'){
        if($sim.End -and $sim.Failure -eq 'final_off'){throw 'Simulated final OFF ACK lost'}
        $sim.On=$false;return 'OK'
    }
    if($Command -eq 'output on'){
        if($sim.On -or $sim.Level -lt -60 -or $sim.Level -gt -50){throw 'Invalid simulated source admission'}
        $sim.On=$true;return 'OK'
    }
    if($sim.On){throw 'Source configuration attempted while RF ON'}
    if($Command -match '^level (-?\d+)$'){$sim.Level=[int]$Matches[1];return 'OK'}
    if($Command -match '^sweep cw (\d+)$'){$sim.Frequency=[int64]$Matches[1];return 'OK'}
    if($Command -eq 'sweep'){return ("{0} {0} 450" -f $sim.Frequency)}
    if($Command -in @('mode output','pause','output normal','modulation off','resume')){return 'OK'}
    throw "Unexpected simulated command: $Command"
}
'@
$replacements['Get-WideContexts']=@'
function Get-WideContexts([switch]$Extended) {
    [pscustomobject]@{Code=1000;Lna=16;Vga=16;Amp=0}
    [pscustomobject]@{Code=1000;Lna=16;Vga=16;Amp=1}
    if($Extended){[pscustomobject]@{Code=70000;Lna=40;Vga=62;Amp=1}}
}
'@
$replacements['Invoke-Receiver']=@'
function Invoke-Receiver([byte]$Op,[byte]$Status,[int]$MHz=0,[int]$Lna=0,[int]$Vga=0){
    $script:seq++
    $request=New-Request $script:seq $Op $MHz $Lna $Vga
    $wireOp=$Op;if($MHz -gt 60000){$wireOp=$Op -bor 128}
    if($request[8] -ne $wireOp -or [BitConverter]::ToUInt32($request,12) -ne (Get-Checksum $request 12)){throw 'Request corruption'}
    if($Op -in @(11,12)){
        if(!$sim.Noise -or !$sim.Hello -or $sim.End -or $Status -ne 2){throw 'Invalid batch simulation state'}
        $sim.Epoch++
        for($i=1;$i -le 32;$i++){
            if($sim.Failure -eq 'batch_short' -and $i -eq 32){break}
            [byte[]]$frame=New-Object byte[] 48
            Put-U32 $frame 0 0x3152434e;Put-U32 $frame 4 $script:seq
            $frame[8]=2;$frame[9]=$wireOp
            [Array]::Copy([BitConverter]::GetBytes([int16]-595),0,$frame,10,2)
            [Array]::Copy([BitConverter]::GetBytes([uint64]$sim.Epoch),0,$frame,12,8)
            $tx=$i;if($sim.Failure -eq 'batch_replay' -and $i -eq 17){$tx=16}
            Put-U32 $frame 20 $tx;Put-U32 $frame 24 20000000
            Put-U32 $frame 28 882;Put-U32 $frame 32 13;Put-U32 $frame 36 2056
            Put-U32 $frame 44 (Get-Checksum $frame 44)
            Read-Reply $frame $script:seq $wireOp $Status
        }
        return
    }
    [byte[]]$b=New-Object byte[] 48
    Put-U32 $b 0 0x3152434e;Put-U32 $b 4 $script:seq
    $b[8]=$Status;$b[9]=$Op
    [int16]$db=-32768
    if($Op -in @(6,9,13)){
        if($sim.Hello -or $Status -ne 1 -or $sim.On){throw 'Invalid grid HELLO'}
        $sim.Hello=$true
    }elseif($Op -in @(5,14,15)){
        if(!$sim.Hello -or $sim.End -or $Status -ne 2){throw 'Invalid grid measurement state'}
        $sim.Epoch++
        if($sim.On -and $sim.Failure -eq 'capture'){throw 'Simulated capture fault'}
        $db=-589
        if($sim.Noise){$db=-595}
        elseif($sim.On -and [Math]::Abs($sim.Frequency-[int64]$MHz*$(if($Op -eq 5){1000000}else{100000})) -le 250000){
            $db=[int16](-472+10*($sim.Level+60))
        }
        [Array]::Copy([BitConverter]::GetBytes([uint64]$sim.Epoch),0,$b,12,8)
        Put-U32 $b 20 1;Put-U32 $b 24 20000000
        Put-U32 $b 28 882;Put-U32 $b 32 13;Put-U32 $b 36 2056
    }elseif($Op -eq 3){
        if(!$sim.Hello -or $sim.End -or $sim.On -or $Status -ne 3){throw 'Invalid END state'}
        $sim.End=$true
    }else{throw 'Unexpected simulated receiver op'}
    [Array]::Copy([BitConverter]::GetBytes($db),0,$b,10,2)
    Put-U32 $b 44 (Get-Checksum $b 44)
    return (Read-Reply $b $script:seq $Op $Status)
}
'@
$edits=@($ast.FindAll({param($n) $n -is [System.Management.Automation.Language.FunctionDefinitionAst]},$true)|Where-Object {$replacements.ContainsKey($_.Name)})
if($edits.Count -ne 4){throw 'Mock seam inventory changed'}
foreach($edit in ($edits|Sort-Object {$_.Extent.StartOffset} -Descending)){
    $source=$source.Substring(0,$edit.Extent.StartOffset)+$replacements[$edit.Name]+$source.Substring($edit.Extent.EndOffset)
}
$controller=[scriptblock]::Create($source)
$root=Join-Path ([IO.Path]::GetTempPath()) ('neptun-rfcal-synthetic-'+[Guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $root
function Run-Scenario([string]$Name,[switch]$Noise,[switch]$Batch,[switch]$ExtendedNoise,[switch]$WideGain,[string]$Failure=''){
    $sim=[pscustomobject]@{Noise=[bool]$Noise;Failure=$Failure;On=$false;Level=-60;Frequency=[int64]100000000;Hello=$false;End=$false;Epoch=0;
        Ports=(New-Object 'System.Collections.Generic.List[string]');Commands=(New-Object 'System.Collections.Generic.List[string]')}
    $out=Join-Path $root ($Name+'.json')
    $params=@{Apply=$true;ReceiverPort='COM999';DeviceId='SYNTHETIC_SELFTEST';EvidencePath=$out}
    if($Noise){$params.NoiseOnly=$true;$params.ConfirmTermination=$true;if($Batch){$params.Wide=$true;$params.Batch=$true};if($ExtendedNoise){$params.ExtendedNoise=$true}}
    else{if($WideGain){$params.WideGain=$true}else{$params.Grid=$true};$params.ConfirmGrid=$true;$params.ConfirmBench=$true;$params.GeneratorPort='COM998'}
    $err=$null
    try{& $controller @params | Out-Null}catch{$err=$_.Exception.Message}
    if($Failure){
        if(!$err -or $err -notmatch 'Simulated|Final source RF OFF acknowledgment missing|Batch' -or (Test-Path -LiteralPath $out) -or $sim.On){
            throw "Unsafe or unexpected failure result: $Name : $err"
        }
        if($Noise){if($sim.Commands.Count -ne 0){throw 'Generator command in failed noise session'}}
        elseif($sim.Commands[$sim.Commands.Count-1] -ne 'output off'){throw 'No final OFF attempt'}
        return
    }
    if($err){throw "Simulated $Name failed: $err"}
    if(!$sim.End -or $sim.On -or !(Test-Path -LiteralPath $out)){throw 'Incomplete simulated session'}
    $d=Get-Content -LiteralPath $out -Raw|ConvertFrom-Json
    $expected=42;if($Batch){$expected=2};if($ExtendedNoise){$expected=3};if($WideGain){$expected=3}
    if($d.DeviceId -ne 'SYNTHETIC_SELFTEST' -or $d.Contexts.Count -ne $expected){throw 'Evidence inventory'}
    if($Batch){
        $schema='NEPTUN_TERMINATED_WIDE_RAW_2';if($ExtendedNoise){$schema='NEPTUN_TERMINATED_WIDE_RAW_3'}
        if($d.Schema -ne $schema -or $sim.Ports.Count -ne 1 -or $sim.Commands.Count -ne 0 -or $sim.Epoch -ne $expected -or
           @($d.Contexts|Where-Object {$_.Observations.Count -ne 32 -or !$_.Stable}).Count){throw 'Batch orchestration'}
    }elseif($Noise){
        if($sim.Ports.Count -ne 1 -or $sim.Commands.Count -ne 0 -or $sim.Epoch -ne 1344 -or
           @($d.Contexts|Where-Object {$_.Observations.Count -ne 32 -or !$_.Stable}).Count){throw 'Terminated orchestration'}
    }elseif($WideGain){
        if($d.Schema -ne 'NEPTUN_GAIN_WIDE_RAW_2' -or !$d.EndAck -or !$d.OffAck -or
           $sim.Ports.Count -ne 2 -or !$d.Contexts[0].Qualified -or
           $d.Contexts[0].SourceMode -ne 'SINE' -or
           @($d.Contexts|Where-Object {$_.SourceMode -eq 'UNAVAILABLE' -and !$_.Qualified -and $_.Observations.Count -eq 0}).Count -ne 2){
            throw 'Wide gain orchestration'
        }
    }else{
        if($sim.Ports.Count -ne 2 -or !$d.OffAck -or $d.Responses.Count -ne 7 -or
           @($d.Contexts|Where-Object {!$_.Qualified}).Count -or
           @($d.Responses|Where-Object {$_.Points.Count -ne 19}).Count){throw 'Grid orchestration'}
    }
}
try{
    Run-Scenario grid
    Run-Scenario wide_gain -WideGain
    Run-Scenario wide_gain_fault -WideGain -Failure capture
    Run-Scenario noise -Noise
    Run-Scenario batch -Noise -Batch
    Run-Scenario extended_noise -Noise -Batch -ExtendedNoise
    Run-Scenario batch_replay -Noise -Batch -Failure batch_replay
    Run-Scenario batch_short -Noise -Batch -Failure batch_short
    Run-Scenario capture_fault -Failure capture
    Run-Scenario final_off_fault -Failure final_off
    # Independent validator processes actual controller-produced JSON.
    # Do not export a synthetic profile; use the in-memory API only.
    $python=Get-Command python -CommandType Application -ErrorAction Stop|Select-Object -First 1
    $validator=Join-Path $root 'validate_synthetic.py'
    @'
import sys,json
sys.path.insert(0,sys.argv[1])
import rfcal_grid_compile as c
import rfcal_matrix_compile as m
from pathlib import Path
p=Path(sys.argv[2])
d=c.attach_terminated(c.compile_evidence(json.loads((p/"grid.json").read_bytes())),json.loads((p/"noise.json").read_bytes()))
assert d["qualified_contexts"]==42 and d["terminated_reference_contexts"]==42 and len(d["selected_band_response_drafts"])==7 and not d["production_installable"]
b=json.loads((p/"batch.json").read_bytes())
previous=0
for context in b["Contexts"]:
    previous=m.noise_samples(context["Observations"],previous,True)
assert previous==2
b=json.loads((p/"extended_noise.json").read_bytes())
assert b['Schema']=='NEPTUN_TERMINATED_WIDE_RAW_3' and b['Contexts'][-1]['Code']==70000
previous=0
for context in b['Contexts']:
    previous=m.noise_samples(context['Observations'],previous,True)
assert previous==3
g=json.loads((p/"wide_gain.json").read_bytes())
r,previous=c.compile_context_observations(g["Contexts"][0],0,0)
assert r["status"]=="RELATIVE_PAIR" and previous>0
assert all(x["SourceMode"]=="UNAVAILABLE" and not x["Observations"] for x in g["Contexts"][1:])
print("RFCAL_CROSS_LANGUAGE_SESSION_PASS")
'@ | Set-Content -LiteralPath $validator -Encoding ASCII
    & $python.Source $validator $PSScriptRoot $root
    if($LASTEXITCODE -ne 0){throw 'Cross-language evidence validation failed'}
    Write-Host '[PASS] simulated full grid + response + terminated session; capture failure and final OFF ACK rejection' -ForegroundColor Green
}finally{
    Remove-Item -LiteralPath $root -Recurse -Force
}
