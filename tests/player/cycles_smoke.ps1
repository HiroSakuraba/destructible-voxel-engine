param(
    [Parameter(Mandatory)][string]$Player,
    [Parameter(Mandatory)][string]$Output,
    [ValidateSet('cpu','oneapi')][string]$Device='oneapi'
)
$ErrorActionPreference='Stop'
$Player=(Resolve-Path -LiteralPath $Player).Path
$project=Join-Path (Split-Path -Parent $Player) 'rainbow'
$dir=New-Item -Path $Output -ItemType Directory -Force
$previous=$env:DVE_CYCLES_DEVICE
$audit=$env:DVE_RENDER_AUDIT
$persist=$env:DVE_CYCLES_PERSIST
$clouds=$env:DVE_CYCLES_CLOUDS
try {
    $env:DVE_CYCLES_DEVICE=$Device
    $env:DVE_RENDER_AUDIT='1'
    $env:DVE_CYCLES_PERSIST='1'
    $env:DVE_CYCLES_CLOUDS='1'
    foreach ($mode in 'off','intel') {
        $base=Join-Path $dir.FullName "cycles-$Device-$mode"
        & $Player --renderer cycles --project $project --headless --no-audio --quality reference `
            --render-size 320x180 --frames 2 --cloud-steps 8 --fixed-dt 0.033333 --path-bounces 3 --path-samples 4 `
            --denoise $mode --save-dir "$base-save" --frame-times "$base.csv" --hash --screenshot "$base.png" > "$base.log" 2>&1
        if ($LASTEXITCODE) {Get-Content "$base.log" -Tail 12; throw "Cycles failed ($mode)"}
        $text=Get-Content "$base.log" -Raw
        $frames=@(Select-String -Path "$base.log" -Pattern 'cycles-stats' | Select-Object -ExpandProperty Line)
        if ($frames.Count -ne 2 -or $frames[0] -notmatch 'reuse=0 .*clouds=1' -or
            $frames[1] -notmatch 'reuse=1 moved=[1-9]\d* .*clouds=1') {
            throw "Expected a new session followed by an updated pose and active clouds ($frames)"
        }
        $requested=if ($mode -eq 'intel') {'oidn'} else {'off'}
        if ($text -notmatch "Cycles 5\.3 adapter=.+ device=$Device samples=4 bounces=3 denoise=$requested polygons=[1-9]\d* voxels=[1-9]\d*") {
            throw 'Unexpected adapter, quality settings or scene counts'
        }
        if ((Import-Csv "$base.csv").Count -ne 2 -or (Get-Item "$base.png").Length -lt 256) {
            throw 'Missing frame timings or readback'
        }
        Select-String -Path "$base.log" -Pattern 'Cycles 5.3 adapter|framebuffer_fnv|dve_player: PASS' |
            Select-Object -ExpandProperty Line
    }
    if ((Get-FileHash "$Output\cycles-$Device-off.png").Hash -eq (Get-FileHash "$Output\cycles-$Device-intel.png").Hash) {
        throw 'Raw and denoised frames are identical'
    }
} finally {
    $env:DVE_CYCLES_DEVICE=$previous
    $env:DVE_RENDER_AUDIT=$audit
    $env:DVE_CYCLES_PERSIST=$persist
    $env:DVE_CYCLES_CLOUDS=$clouds
}
