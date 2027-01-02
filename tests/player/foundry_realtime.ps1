# PowerShell 7. Run each condition in a fresh process with the same fixed simulation clock.
param([Parameter(Mandatory)][string]$Player,[Parameter(Mandatory)][string]$Output,
      [ValidateRange(90,10000)][int]$Frames=600,[string]$Adapter='B580',
      [switch]$Window,[switch]$Pictures,[switch]$CombinedOnly)
$ErrorActionPreference='Stop'
$Player=(Resolve-Path -LiteralPath $Player).Path
$Output=(New-Item -ItemType Directory -Force -Path $Output).FullName
$env:DVE_VULKAN_ADAPTER=$Adapter
$env:DVE_GPU_TIMESTAMPS='0'
$env:DVE_RENDER_AUDIT='1'
$env:DVE_HEADLESS_NO_READBACK='1'
$env:DVE_LAB_PHOTON_REFERENCE='0'
$env:DVE_LAB_PAIRED=$null
$warmup=30
function Invoke-Lab([string]$name,[int]$adaptive,[int]$temporal,[int]$pace=1,[int]$palette=1,[switch]$Images) {
    $stem=Join-Path $Output $name
    $env:DVE_LAB_ADAPTIVE="$adaptive"
    $env:DVE_LAB_TEMPORAL="$temporal"
    $env:DVE_LAB_SCENE_WAIT="$pace"
    $env:DVE_LAB_PALETTE="$palette"
    $count=$Frames
    $flags=@('--headless')
    if($Window -and !$Images){$flags=@('--size','1280x720','--no-vsync','--free-camera')}
    if($Images){
        $env:DVE_HEADLESS_NO_READBACK='0'
        $count=248
        $flags+=@('--shots',$stem,'--script',"$Output/frames.lua")
    }
    & $Player @flags --renderer vulkan --no-audio --quality reference --lab-caustics water --coolant-closeup --lab-quality realtime --render-size 1280x720 --frames $count --fixed-dt 0.016666667 --save-dir "$stem-save" --frame-times "$stem.csv" > "$stem.log" 2>&1
    if($LASTEXITCODE){throw "Failed to render $name"}
    $log=Get-Content "$stem.log" -Raw
    if(!$log.Contains($Adapter) -or !$log.Contains('render_size=1280x720') -or !$log.Contains("Foundry adaptive=$adaptive temporal=$temporal") -or !$log.Contains('Foundry resident gas=1 motion=1 liquid=1 simulation_readback_bytes=0')){throw "Unexpected device, size or simulation path. Check $stem.log"}
    if($Images){
        if(@(Get-ChildItem "$stem/t*.png").Count -ne 25){throw "Missing images for $name"}
        return
    }
    if($Window -and !$log.Contains('presenter=vulkan-swapchain')){throw "Swapchain unavailable for $name"}
    $rows=@(Import-Csv "$stem.csv")
    if($rows.Count -ne $count){throw "Truncated $name"}
    # Include simulation tick and presentation. Do not infer FPS from the fixed dt.
    $ms=@($rows|Select-Object -Skip $warmup|ForEach-Object {[double]$_.frame_ms+[double]$_.step_ms}|Sort-Object)
    $n=$ms.Count
    $late=@($ms|Where-Object {$_ -gt (1000/60)}).Count
    [pscustomobject]@{
        Profile=$name;Samples=$n;FPS=[math]::Round(1000*$n/($ms|Measure-Object -Sum).Sum,2)
        MedianMs=[math]::Round(($ms[($n-1) -shr 1]+$ms[$n -shr 1])/2,3)
        P95Ms=[math]::Round($ms[[math]::Ceiling(.95*$n)-1],3)
        P99Ms=[math]::Round($ms[[math]::Ceiling(.99*$n)-1],3)
        WorstMs=[math]::Round($ms[-1],3)
        Late=$late;WithinBudgetPct=[math]::Round(100*($n-$late)/$n,2)
    }
}
$runs=@(
    if(!$CombinedOnly){
        Invoke-Lab original 0 0 0 0
        Invoke-Lab paced 0 0 1 0
        Invoke-Lab baseline 0 0
        Invoke-Lab adaptive 1 0
        Invoke-Lab temporal 0 1
    }
    Invoke-Lab combined 1 1
)
$runs|Export-Csv "$Output/summary.csv"
$runs|Format-Table -AutoSize
if($Pictures){
    @'
local n=0
world.on_tick(function(dt)
    n=n+1
    if n==1 or (n>=108 and n<=123) or (n>=240 and n<=247) then
        world.take_picture("t"..n)
    end
end)
'@ |Set-Content "$Output/frames.lua" -Encoding ascii
    Invoke-Lab old 0 0 1 0 -Images
    Invoke-Lab control 0 0 -Images
    Invoke-Lab spatial 1 0 -Images
    Invoke-Lab history 0 1 -Images
    Invoke-Lab both 1 1 -Images
    $env:DVE_LAB_PHOTON_REFERENCE='1'
    Invoke-Lab reference 0 0 1 0 -Images
}
