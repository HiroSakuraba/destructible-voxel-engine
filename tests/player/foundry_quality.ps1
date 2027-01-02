# Run two profiles against the original resident path at equal resolution.
param([Parameter(Mandatory)][string]$Player,[Parameter(Mandatory)][string]$Output,
      [int]$Frames=120,[string]$Size='1280x720',[string]$Adapter='B580')
$ErrorActionPreference='Stop'
if($Frames -lt 32){throw 'Use at least 32 frames'}
$env:DVE_VULKAN_ADAPTER=$Adapter
$env:DVE_GPU_TIMESTAMPS='1'
$env:DVE_RENDER_AUDIT='1'
New-Item -ItemType Directory -Force -Path $Output|Out-Null
function Get-Percentile($Values,[double]$p) {
    $sorted=@($Values|ForEach-Object {[double]$_}|Sort-Object)
    if(!$sorted.Count){throw 'Missing measurements'}
    [math]::Round($sorted[[math]::Ceiling($sorted.Count*$p)-1],3)
}
function Invoke-FoundryRun([string]$Mode,[int]$Count,[switch]$SwitchMode) {
    $label=if($SwitchMode){"switch-from-$Mode"}else{$Mode}
    $stem=Join-Path $Output $label
    $flags=if($Mode -eq 'previous'){'--gas-sim','gpu','--particle-sim','gpu','--liquid','gpu'}else{'--lab-quality',$Mode}
    if($SwitchMode){$flags+='--lab-switch-frame','12'}
    & $Player @flags --lab-caustics water --coolant-closeup --quality reference --renderer vulkan --headless --no-audio --render-size $Size --fixed-dt 0.016666667 --frames $Count --frame-times "$stem.csv" --screenshot "$stem.png" --save-dir "$stem-save" --hash > "$stem.log" 2>&1
    if($LASTEXITCODE){throw "Render failed, see $stem.log"}
    $log=Get-Content "$stem.log" -Raw
    if($log -notmatch 'Foundry resident gas=1 motion=1 liquid=1 simulation_readback_bytes=0'){throw "Wrong simulation route, see $stem.log"}
    if($Adapter -and !$log.Contains($Adapter)){throw "Unexpected GPU, see $stem.log"}
    $data=@(Import-Csv "$stem.csv")
    if($data.Count -ne $Count){throw "Truncated run, see $stem.csv"}
    $last=if($SwitchMode -and $Mode -eq 'movie'){'realtime'}elseif($SwitchMode){'movie'}else{$Mode}
    if($SwitchMode -and $log -notmatch "lab_quality=$last frame=12\b"){throw "Profile failed to switch in $label"}
    $timed=@($data|Select-Object -Skip 12)
    $effects=Get-Percentile $timed.gpu_effects_ms .5
    if(($last -eq 'realtime') -ne ($effects -eq 0)){throw "Unexpected lighting pass in $label"}
    if($SwitchMode){return}
    $ms=Get-Percentile $timed.frame_ms .5
    $sum=($timed|Measure-Object -Property frame_ms -Sum).Sum
    [pscustomobject]@{Profile=$Mode;Size=$Size;Samples=$timed.Count;FPS=[math]::Round(1000*$timed.Count/$sum,2)
        MedianMs=$ms;P95Ms=Get-Percentile $timed.frame_ms .95;GpuMedianMs=Get-Percentile $timed.gpu_ms .5
        Within60HzPct=[math]::Round(100*@($timed|Where-Object {[double]$_.frame_ms -le (1000/60)}).Count/$timed.Count,1)}
}
Invoke-FoundryRun realtime 24 -SwitchMode
Invoke-FoundryRun movie 24 -SwitchMode
$rows=foreach($profile in 'previous','realtime','movie'){Invoke-FoundryRun $profile $Frames}
$rows|Export-Csv -Path (Join-Path $Output 'summary.csv')
$rows|Format-Table -AutoSize
