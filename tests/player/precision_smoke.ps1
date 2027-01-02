param(
    [Parameter(Mandatory)][string]$Player,
    [Parameter(Mandatory)][string]$Output,
    [switch]$NativeHalf
)
$ErrorActionPreference = 'Stop'
$Player = (Resolve-Path -LiteralPath $Player).Path
$project = Join-Path (Split-Path $Player) 'rainbow'
$dir = New-Item -ItemType Directory -Path $Output -Force
$keys = 'hdr','raw','history','taa','clouds','sky'
$old = @{}
foreach ($name in 'DVE_FP32','DVE_FP16_MATH','DVE_RENDER_AUDIT','DVE_GI_DENOISER','DVE_GPU_TIMESTAMPS') {
    $old[$name] = [Environment]::GetEnvironmentVariable($name)
}
try {
    $env:DVE_RENDER_AUDIT = '1'
    $env:DVE_GI_DENOISER = '1'
    $env:DVE_GPU_TIMESTAMPS = '1'
    $modes = @('reference') + $keys + @('mixed','detail','automatic','override')
    if ($NativeHalf) { $modes += 'math' }
    foreach ($mode in $modes) {
        $env:DVE_FP32 = switch ($mode) {
            reference { 'all' }
            mixed { '' }
            math { '' }
            detail { 'taa,clouds' }
            automatic { '' }
            override { 'none' }
            default { ($keys | Where-Object { $_ -ne $mode }) -join ',' }
        }
        $env:DVE_FP16_MATH = if ($mode -eq 'math') { '1' } else { '0' }
        $quality = if ($mode -in 'automatic','override') { 'reference' } else { 'balanced' }
        $path = Join-Path $dir.FullName $mode
        & $Player --project $project --save-dir "$path-save" --renderer vulkan --quality $quality --gi bounce --aa on `
            --weather silver-tower --weather-dials shapes=1,seed=41 --sky physical --cloud-resolution half `
            --cloud-steps 16 --cloud-reuse off --headless --no-audio --render-size 960x540 --frames 32 `
            --fixed-dt 0.033333 --frame-times "$path.csv" --screenshot "$path.png" > "$path.log" 2>&1
        if ($LASTEXITCODE) { throw "Render failed for $mode. See $path.log" }
        $text = Get-Content "$path.log" -Raw
        foreach ($key in $keys) {
            $detail = $mode -eq 'automatic' -and $key -in 'taa','clouds'
            $bits = if ($detail -or $env:DVE_FP32 -eq 'all' -or $key -in ($env:DVE_FP32 -split ',')) {32} else {16}
            if ($text -notmatch "\b$key=$bits\b") { throw "Wrong precision for $key in $mode" }
        }
        $math = if ($mode -eq 'math') {16} else {32}
        $data = @(Import-Csv "$path.csv")
        if ($data.Count -ne 32 -or $text -notmatch "math=$math\b" -or
            $text -notmatch 'precision-pass gi=480x270 hdr=960x540 taa=1 field=128x128x128 physical=1' -or
            $text -notmatch 'precision-cloud cache=480x270' -or !(Test-Path "$path.png")) {
            throw "Missing passes for $mode. See $path.log"
        }
        $times = @($data[5..26] | ForEach-Object {[double]$_.gpu_ms} | Sort-Object)
        [pscustomobject]@{Mode=$mode; MedianGpuMs=($times[10]+$times[11])/2; Capture="$path.png"}
    }
} finally {
    foreach ($name in $old.Keys) { [Environment]::SetEnvironmentVariable($name,$old[$name]) }
}
