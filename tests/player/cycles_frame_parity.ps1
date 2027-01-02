# Compare a moving scene at a fixed simulation time, without collecting frame timings.
param(
    [Parameter(Mandatory)][string]$Player,
    [Parameter(Mandatory)][string]$Output,
    [string]$Project=(Join-Path $PSScriptRoot '../../assets/rainbow')
)
$ErrorActionPreference='Stop'
$Player=(Resolve-Path -LiteralPath $Player).Path
$Project=(Resolve-Path -LiteralPath $Project).Path
$dir=(New-Item -ItemType Directory -Force -Path $Output).FullName
$reference=Join-Path $dir 'cycles-cpu.ppm'
$settings=@{
    DVE_CYCLES_DEVICE='cpu'
    DVE_CYCLES_PERSIST='1'
    DVE_CYCLES_CLOUDS='1'
    DVE_RENDER_AUDIT='1'
}
$previous=@{}
try {
    foreach($key in $settings.Keys) {
        $previous[$key]=[Environment]::GetEnvironmentVariable($key,'Process')
        [Environment]::SetEnvironmentVariable($key,$settings[$key],'Process')
    }
    foreach($device in 'cpu','oneapi') {
        $env:DVE_CYCLES_DEVICE=$device
        $base=Join-Path $dir "cycles-$device"
        $compare=if ($device -eq 'cpu') {
            @('--write-reference',$reference,'--reference-factor','1')
        } else {
            @('--reference-image',$reference,'--tolerance-mean','1.5','--tolerance-pixels','0.01')
        }
        & $Player --render-profile reference --project $Project --headless --no-audio --frames 2 --hash `
            --render-size 256x144 --fixed-dt 0.033333 --path-samples 1 --cycles-samples 4 `
            --cycles-bounces 3 --cycles-adaptive off --cycles-seed 7 --cycles-fstop 2.8 `
            --cycles-blades 6 --cycles-focus 5 --save-dir "$base-save" --screenshot "$base.png" `
            @compare > "$base.log" 2>&1
        if ($LASTEXITCODE) { Get-Content "$base.log" -Tail 12; throw "Failed $device scene comparison" }
        $log=Get-Content "$base.log" -Raw
        if ($log -notmatch "device=$device samples=4 bounces=3 denoise=off polygons=[1-9]\d* voxels=[1-9]\d*" -or
            $log -notmatch 'cycles-stats reuse=0' -or $log -notmatch 'cycles-stats reuse=1 moved=[1-9]\d*') {
            throw "Unexpected adapter, scene or session reuse for $device"
        }
        if ($device -eq 'oneapi' -and $log -notmatch 'compare_mean_delta=') {
            throw 'The player skipped its image comparison'
        }
        if ($device -eq 'cpu' -and (Get-Item $reference).Length -lt (256*144*3)) {
            throw 'Missing full-resolution CPU reference'
        }
        Select-String -Path "$base.log" -Pattern 'Cycles 5.3 adapter|compare_mean_delta|dve_player: PASS' |
            Select-Object -ExpandProperty Line
    }
} finally {
    foreach($key in $previous.Keys) {
        [Environment]::SetEnvironmentVariable($key,$previous[$key],'Process')
    }
}
