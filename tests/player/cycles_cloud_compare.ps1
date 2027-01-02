param(
    [Parameter(Mandatory)][string]$Original,
    [Parameter(Mandatory)][string]$Candidate,
    [Parameter(Mandatory)][string]$Output,
    [string]$Project,
    [ValidateSet('off','intel')][string]$Denoise='off',
    [ValidateRange(1,20)][int]$Trials=3
)
$ErrorActionPreference='Stop'
$Original=(Resolve-Path $Original).Path
$Candidate=(Resolve-Path $Candidate).Path
foreach ($file in 'dve_cycles.dll','cycles_kernel_oneapi_jit.dll') {
    $a=Get-FileHash -LiteralPath (Join-Path (Split-Path $Original) "cycles/$file")
    $b=Get-FileHash -LiteralPath (Join-Path (Split-Path $Candidate) "cycles/$file")
    if ($a.Hash -eq $b.Hash) { throw "Both installations use the same $file" }
}
if (!$Project) { $Project=Join-Path (Split-Path $Original) 'rainbow' }
$dir=(New-Item -ItemType Directory -Path $Output -Force).FullName
$device=$env:DVE_CYCLES_DEVICE
$audit=$env:DVE_RENDER_AUDIT
$clouds=$env:DVE_CYCLES_CLOUDS
$tracking=$env:DVE_CYCLES_VOLUME_TRACKING
$persist=$env:DVE_CYCLES_PERSIST
$generic=$env:DVE_CYCLES_GENERIC_CLOUD
try {
    $env:DVE_CYCLES_DEVICE='oneapi'
    $env:DVE_RENDER_AUDIT='1'
    $env:DVE_CYCLES_CLOUDS='1'
    $env:DVE_CYCLES_VOLUME_TRACKING='0'
    $env:DVE_CYCLES_PERSIST='1'
    $env:DVE_CYCLES_GENERIC_CLOUD=$null
    $ref=Join-Path $dir 'reference.ppm'
    for ($i=1; $i -le $Trials; ++$i) {
        $order=if ($i%2) { 'original','candidate' } else { 'candidate','original' }
        foreach ($kind in $order) {
            $exe=if ($kind -eq 'candidate') { $Candidate } else { $Original }
            $stem=Join-Path $dir "$kind-$i"
            $compare=if ($i -eq 1 -and $kind -eq 'original') {
                '--write-reference',$ref,'--reference-factor','1'
            } else {
                '--reference-image',$ref,'--tolerance-mean','0.05','--tolerance-pixels','0'
            }
            & $exe --project $Project --renderer cycles --quality reference --headless --no-audio `
                --render-size 640x360 --frames 6 --fixed-dt 0.033333 --path-samples 8 --path-bounces 4 `
                --hash --denoise $Denoise --cloud-steps 24 --save-dir "$stem-save" --frame-times "$stem.csv" `
                --screenshot "$stem.png" @compare > "$stem.log" 2>&1
            if ($LASTEXITCODE) { throw "Cycles render or quality check failed. See $stem.log" }
            $text=Get-Content "$stem.log" -Raw
            if (($i -ne 1 -or $kind -ne 'original') -and $text -notmatch 'hash_check=tolerance') {
                throw "Missing reference comparison in $stem.log"
            }
            if (($i -ne 1 -or $kind -ne 'original') -and $text -notmatch '(?m)^compare_max_delta=[01]\r?$') {
                throw "Expected at most one level of channel error. See $stem.log"
            }
            if ($text -notmatch 'device=oneapi samples=8 bounces=4' -or
                [regex]::Matches($text,'cycles-stats reuse=1 .*clouds=1').Count -ne 5) {
                throw "Expected a persistent oneAPI render with clouds. See $stem.log"
            }
            $times=@(Import-Csv "$stem.csv" | Select-Object -Skip 1 |
                ForEach-Object {[double]$_.render_ms} | Sort-Object)
            if ($times.Count -ne 5) { throw 'Expected five warm frames' }
            [pscustomobject]@{Run=$i; Kernel=$kind; MedianRenderMs=$times[2]; Capture="$stem.png"}
        }
    }
} finally {
    $env:DVE_CYCLES_DEVICE=$device
    $env:DVE_RENDER_AUDIT=$audit
    $env:DVE_CYCLES_CLOUDS=$clouds
    $env:DVE_CYCLES_VOLUME_TRACKING=$tracking
    $env:DVE_CYCLES_PERSIST=$persist
    $env:DVE_CYCLES_GENERIC_CLOUD=$generic
}
