# Compare steady frame times on one device. The audit path includes diagnostic CPU work.
param([Parameter(Mandatory)][string]$Player,
      [Parameter(Mandatory)][string]$Output,
      [int]$Frames=60,[string]$Size="1280x720",
      [string]$Adapter="B580",[switch]$FullMatrix)
$ErrorActionPreference='Stop'
if($Frames -lt 12){throw 'At least twelve frames required'}
$env:DVE_GPU_TIMESTAMPS='1'
$env:DVE_RENDER_AUDIT='1'
$env:DVE_VULKAN_ADAPTER=$Adapter
New-Item -ItemType Directory -Force -Path $Output | Out-Null
function Get-Quantile($Values,[double]$Fraction) {
    $valuesSorted=@($Values | ForEach-Object {[double]$_} | Sort-Object)
    if(!$valuesSorted.Count){throw 'Missing measurements'}
    return [math]::Round($valuesSorted[[math]::Ceiling($Fraction*$valuesSorted.Count)-1],3)
}
$cases=[ordered]@{}
if($FullMatrix){
    $cases['particles']=@('--particle-sim','gpu')
    $cases['gas']=@('--gas-sim','gpu')
    $cases['liquid']=@('--liquid','gpu')
}
$cases['combined']=@('--particle-sim','gpu','--gas-sim','gpu','--liquid','gpu')
$rows=foreach($item in $cases.GetEnumerator()){
    foreach($mode in 'resident','audit'){
        $stem=Join-Path $Output "$($item.Key)-$mode"
        $flags=$item.Value
        if($mode -eq 'audit'){$flags=$flags+@('--sim-audit')}
        & $Player --renderer vulkan --lab-caustics water --coolant-closeup @flags --quality reference --headless --no-audio --render-size $Size --fixed-dt 0.016666667 --frames $Frames --screenshot "$stem.png" --frame-times "$stem.csv" --save-dir "$stem-save" --hash > "$stem.log" 2>&1
        if($LASTEXITCODE){throw "Failed, see $stem.log"}
        $log=Get-Content -Raw "$stem.log"
        if($mode -eq 'resident' -and ($log -notmatch 'Foundry resident .*simulation_readback_bytes=0' -or $log -match 'Foundry compute adapter')){throw "Unexpected simulation route, see $stem.log"}
        $warm=@(Import-Csv "$stem.csv"|Select-Object -Skip 8)
        if($warm.Count -ne $Frames-8){throw "Truncated run, see $stem.csv"}
        $times=@([regex]::Matches($log,'simulation_gpu_ms=([\d.]+)')|Select-Object -Skip 8|ForEach-Object {$_.Groups[1].Value})
        [pscustomobject]@{
            Case=$item.Key
            Mode=$mode
            Size=$Size
            Samples=$warm.Count
            FrameMedianMs=Get-Quantile $warm.frame_ms .5
            FrameP95Ms=Get-Quantile $warm.frame_ms .95
            RenderGpuMedianMs=Get-Quantile $warm.gpu_ms .5
            ResidentSimMedianMs=if($mode -eq 'resident'){Get-Quantile $times .5}else{$null}
        }
    }
}
$rows|Export-Csv -Path (Join-Path $Output 'summary.csv')
$rows | Format-Table -AutoSize
