param(
    [Parameter(Mandatory)][string]$TestExe,
    [Parameter(Mandatory)][string]$Output,
    [ValidateRange(1,20)][int]$Trials=3,
    [ValidateRange(16,65536)][int]$CacheKiB=256,
    [string]$Adapter='B580'
)
$ErrorActionPreference='Stop'
$TestExe=(Resolve-Path -LiteralPath $TestExe).Path
$Output=(New-Item -ItemType Directory -Path $Output -Force).FullName
$keys='DVE_GPU_TIMESTAMPS','DVE_TRANSPORT','DVE_RENDER_AUDIT','DVE_VIRTUAL_KIB','DVE_VIRTUAL','DVE_VIRTUAL_BENCH_DIR','DVE_TRANSPORT_BENCH_DIR','DVE_VIRTUAL_LOD_LEVELS','DVE_PATH_BENCH_DIR'
$saved=@{}
foreach($key in $keys){$saved[$key]=[Environment]::GetEnvironmentVariable($key)}
function Invoke-VirtualTrial([int]$Mode,[string]$Name) {
    $dir=Join-Path $Output $Name
    $env:DVE_VIRTUAL="$Mode"
    $env:DVE_VIRTUAL_BENCH_DIR=$dir
    & $TestExe > "$dir.log" 2>&1
    if ($LASTEXITCODE -or !(Test-Path "$dir/voxels17.ppm")) {throw "Failed $Name. See $dir.log"}
    $log=Get-Content "$dir.log" -Raw
    if (!$log.Contains($Adapter) -or $log -notmatch 'backend=RayQuery') {throw "Check GPU in $dir.log"}
    if ((Import-Csv "$dir/frames.csv").Count -ne 46) {throw "Incomplete run $Name"}
    Write-Output "$Name complete"
}
try {
    $env:DVE_GPU_TIMESTAMPS='1'
    $env:DVE_TRANSPORT='8'
    $env:DVE_RENDER_AUDIT='1'
    $env:DVE_VIRTUAL_KIB="$CacheKiB"
    $env:DVE_TRANSPORT_BENCH_DIR=$null
    $env:DVE_VIRTUAL_LOD_LEVELS=$null
    $env:DVE_PATH_BENCH_DIR=$null
    # Compile both variants and gather cache counts outside timed trials.
    Invoke-VirtualTrial 0 ref
    Invoke-VirtualTrial 188 audit
    $order=1,2,4,8,16,32,60,64,127
    for($i=1;$i -le $Trials;++$i) {
        Invoke-VirtualTrial 0 "r$i-0"
        foreach($mode in $order){Invoke-VirtualTrial $mode "r$i-$mode"}
        Invoke-VirtualTrial 0 "r$i-end"
        [array]::Reverse($order)
    }
} finally {
    foreach($key in $keys){[Environment]::SetEnvironmentVariable($key,$saved[$key])}
}
