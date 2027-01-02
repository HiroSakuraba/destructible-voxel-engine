# Functional image checks only. Uses the player's Vulkan device and the shipped Lua scene.
param(
    [Parameter(Mandatory)][string]$Player,
    [Parameter(Mandatory)][string]$Output,
    [string]$Project=(Join-Path $PSScriptRoot '../../assets/rainbow')
)
$ErrorActionPreference='Stop'
$Player=(Resolve-Path -LiteralPath $Player).Path
$dir=(New-Item -ItemType Directory -Force -Path $Output).FullName
Add-Type -AssemblyName System.Drawing
$hashes=@()
foreach($mode in 'aa','quality','performance') {
    $base=Join-Path $dir "xess-$mode"
    & $Player --render-profile realtime --xess $mode --project $Project --headless --no-audio --frames 6 `
        --fixed-dt 0.01666667 --render-size 576x324 --hash --screenshot "$base.png" `
        --save-dir "$base-save" > "$base.log" 2>&1
    if ($LASTEXITCODE) {Get-Content "$base.log" -Tail 10; throw "XeSS $mode render failed"}
    $log=Get-Content "$base.log" -Raw
    if ($log -notmatch "XeSS-SR mode=$mode input=(\d+)x(\d+) output=576x324") {
        throw 'Missing SDK dimensions'
    }
    $w=[int]$Matches[1]
    $h=[int]$Matches[2]
    if ($mode -eq 'aa') {
        if ($w -ne 576 -or $h -ne 324) {throw 'Native AA changed input size'}
    } elseif ($w -ge 576 -or $h -ge 324 -or $w -le 0 -or $h -le 0) {
        throw "Expected reduced resolution for $mode"
    }
    if ($log -notmatch 'framebuffer_fnv=([a-f0-9]+)') {throw 'Missing frame hash'}
    if ($hashes -contains $Matches[1]) {throw 'Different modes produced the same image'}
    $hashes+=$Matches[1]
    $bitmap=[Drawing.Bitmap]::new("$base.png")
    try {
        if ($bitmap.Width -ne 576 -or $bitmap.Height -ne 324) {throw 'Wrong capture size'}
        $dark=0; $bright=0; $colour=0
        for ($y=4; $y -lt 324; $y+=8) {
            for ($x=4; $x -lt 576; $x+=8) {
                $p=$bitmap.GetPixel($x,$y)
                if ($p.GetBrightness() -lt 0.3) {$dark++}
                if ($p.GetBrightness() -gt 0.7) {$bright++}
                if ($p.GetSaturation() -gt 0.35) {$colour++}
            }
        }
        if ($dark -lt 20 -or $bright -lt 20 -or $colour -lt 100) {
            throw "Missing shadows, highlights or rainbow colours in $mode"
        }
    } finally {$bitmap.Dispose()}
    Write-Output "PASS XeSS $mode input=$($w)x$h output=576x324"
}
