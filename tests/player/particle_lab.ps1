param(
    [Parameter(Mandatory)][string]$Player,
    [Parameter(Mandatory)][string]$Output,
    [ValidateRange(4,10000)][int]$Frames=12,
    [ValidatePattern('^\d+x\d+$')][string]$Size='960x540'
)
$ErrorActionPreference='Stop'
$Player=(Resolve-Path -LiteralPath $Player).Path
$dir=(New-Item -ItemType Directory -Force -Path $Output).FullName
$results=[Collections.Generic.List[object]]::new()
$hashes=@{}
function Get-MedianTime($rows,[string]$field) {
    $times=@($rows | ForEach-Object {[double]$_.$field} | Sort-Object)
    $m=[int][Math]::Floor($times.Count/2)
    [Math]::Round(($times[$m]+$times[$times.Count-1-$m])/2,3)
}
function Test-ParticleScene([string]$tag,[int]$mask,[int]$lights,[switch]$Overview) {
    $stem=Join-Path $dir $tag
    $extra=@()
    if($Overview){$extra+='--particle-overview'}
    $arguments=@('--particle-lab','--particle-mask',$mask,'--particle-lights',$lights,
        '--headless','--no-audio','--renderer','vulkan','--quality','reference',
        '--render-size',$Size,'--frames',$Frames,'--fixed-dt','0.033333333',
        '--frame-times',"$stem.csv",'--screenshot',"$stem.png",'--hash','--save-dir',"$stem-save")
    & $Player @arguments @extra > "$stem.log" 2>&1
    if($LASTEXITCODE){throw "Render failed. See $stem.log"}
    $log=Get-Content -Raw -LiteralPath "$stem.log"
    if($log -notmatch '(?m)^framebuffer_fnv=(\S+)'){throw "Missing frame hash in $tag"}
    $hashes[$tag]=$Matches[1]
    if($log -notmatch 'rtp lamps=(\d+) particles=(\d+)'){throw "Missing Vulkan particle diagnostics in $tag"}
    $lamps=[int]$Matches[1]
    $particles=[int]$Matches[2]
    $expected=0
    if($lights -band 2){$expected+=2}
    if($lights -band 1){
        if($mask -band 2){$expected+=2}
        if($mask -band 4){$expected++}
        if($mask -band 16){$expected++}
    }
    if($lamps -ne $expected){throw "$tag submitted $lamps lamps, expected $expected"}
    if(($mask -band 60) -and !$particles){throw "No projected particles in $tag"}
    $rows=@(Import-Csv "$stem.csv" | Select-Object -Skip 2)
    if($rows.Count -ne ($Frames-2)){throw "Incomplete timings in $tag"}
    $record=[pscustomobject]@{
        Scene=$tag; Mask=$mask; Lights=$lights; Lamps=$lamps; Projected=$particles
        Traced_ms=Get-MedianTime $rows 'gpu_effects_ms'
        GPU_ms=Get-MedianTime $rows 'gpu_ms'
        Frame_ms=Get-MedianTime $rows 'frame_ms'
        Hash=$hashes[$tag]
    }
    $results.Add($record)
    $results | Export-Csv -Path (Join-Path $dir 'timings.csv')
    Write-Host "$tag $($record.GPU_ms) ms GPU, $($record.Frame_ms) ms frame"
}
$oldAudit=$env:DVE_RENDER_AUDIT
$oldTime=$env:DVE_GPU_TIMESTAMPS
try {
    $env:DVE_RENDER_AUDIT='1'
    $env:DVE_GPU_TIMESTAMPS='1'
    Test-ParticleScene foundry 127 3
    Test-ParticleScene overview 127 3 -Overview
    Test-ParticleScene daylight 127 0
    Test-ParticleScene combustion 127 1
    Test-ParticleScene fixtures 127 2
    Test-ParticleScene yard 0 3
    $names='smoke','fire','embers','coolant','sparks','ash','clouds'
    for($i=0;$i -lt $names.Count;$i++){
        Test-ParticleScene $names[$i] (1 -shl $i) 3
    }
    Test-ParticleScene repeat 127 3
    if($hashes.repeat -ne $hashes.foundry){throw 'Repeated fixed-step frames differ'}
    if(@($hashes.Values | Sort-Object -Unique).Count -ne $hashes.Count-1){throw 'Two different presets gave identical frames'}
    if($results[0].GPU_ms -le 0){throw 'GPU timestamp data unavailable'}
    $driver=Get-Content -Raw -LiteralPath (Join-Path $dir 'foundry.log')
    $device=if($driver -match 'precision device=(.*?) hdr='){$Matches[1]}else{'Vulkan'}
    $spec="$device / $Size / $Frames frames"
    $info=($spec | ConvertTo-Json -Compress).Replace('<','\u003c')
    $template=Get-Content -Raw -Encoding UTF8 -LiteralPath "$PSScriptRoot\particle_lab.html"
    $html=$template.Replace('/*ROWS*/',($results | ConvertTo-Json -Compress)).Replace('/*SPEC*/',$info)
    Set-Content -Encoding UTF8 -Path (Join-Path $dir 'index.html') -Value $html
} finally {
    $env:DVE_RENDER_AUDIT=$oldAudit
    $env:DVE_GPU_TIMESTAMPS=$oldTime
}
