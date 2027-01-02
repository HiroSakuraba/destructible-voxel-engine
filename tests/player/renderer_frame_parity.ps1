# Compare the same animated Prism Circuit pose across the Windows
# player builds. Render mode requires all six paths, including the optional SDKs.
param(
    [Parameter(Mandatory,ParameterSetName='Render')][string]$Player,
    [Parameter(Mandatory,ParameterSetName='Inspect')][switch]$CheckOnly,
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$backends='cpu','vulkan','xess','raysynapse','cycles-cpu','cycles-oneapi'
if ($CheckOnly) {
    $dir=(Resolve-Path -LiteralPath $Output).Path
} else {
    $Player=(Resolve-Path -LiteralPath $Player).Path
    $project=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../../assets/rainbow')).Path
    $dir=(New-Item -ItemType Directory -Force -Path $Output).FullName
    $device=$env:DVE_CYCLES_DEVICE
    try {
        foreach ($backend in $backends) {
            $base=Join-Path $dir $backend
            $opts=@('--renderer',$backend)
            if ($backend -like 'cycles-*') {
                $env:DVE_CYCLES_DEVICE=$backend.Substring(7)
                $opts=@('--renderer','cycles','--cycles-samples','4','--cycles-bounces','3',
                        '--cycles-seed','7','--cycles-adaptive','off','--denoise','off')
            } elseif ($backend -eq 'xess') {
                $opts=@('--renderer','vulkan','--xess','quality')
            }
            & $Player --render-profile cinematic --project $project --headless --no-audio --hash @opts `
                --fixed-dt 0.033333 --render-size 256x144 --frames 2 --save-dir "$base-save" `
                --screenshot "$base.png" 2>&1 | Set-Content -LiteralPath "$base.log"
            if ($LASTEXITCODE) {
                Get-Content -LiteralPath "$base.log" -Tail 8
                throw "Failed $backend capture"
            }
        }
    } finally {
        $env:DVE_CYCLES_DEVICE=$device
    }
}

# Average 8x8 regions to reduce the effect of stochastic samples and jitter.
# Use brightness correlation for framing and opponent colour for materials.
function Read-CircuitFrame([string]$base) {
    $im=[Drawing.Bitmap]::new("$base.png")
    try {
        if ($im.Width -ne 256 -or $im.Height -ne 144) {throw "Wrong capture size in $base"}
        $luma=[double[]]::new(32*18)
        $colour=[double[]]::new(32*18*3)
        for ($y=0;$y -lt 144;++$y) {
            for ($x=0;$x -lt 256;++$x) {
                $p=$im.GetPixel($x,$y)
                $tile=32*($y -shr 3)+($x -shr 3)
                $v=([double]$p.R+$p.G+$p.B)/3
                $luma[$tile]+=$v/64
                $colour[3*$tile]+=($p.R-$v)/64
                $colour[3*$tile+1]+=($p.G-$v)/64
                $colour[3*$tile+2]+=($p.B-$v)/64
            }
        }
        # Independent landmarks below the glider catch even a shared camera
        # or channel-order regression in the CPU reference itself.
        foreach ($marker in @(@(3,0),@(14,1),@(23,2))) {
            $offset=3*(32*17+$marker[0])
            if ($colour[$offset+$marker[1]] -lt 24) {throw "Missing track colour at tile $($marker[0]) in $base"}
        }
        $mean=($luma | Measure-Object -Average).Average
        for ($i=0;$i -lt $luma.Length;++$i) {$luma[$i]-=$mean}
        return @{Luma=$luma; Colour=$colour}
    } finally {
        $im.Dispose()
    }
}

function Get-FrameAgreement([double[]]$a,[double[]]$b) {
    $ab=0.; $aa=0.; $bb=0.
    for ($i=0;$i -lt $a.Length;++$i) {
        $ab+=$a[$i]*$b[$i]
        $aa+=$a[$i]*$a[$i]
        $bb+=$b[$i]*$b[$i]
    }
    if ($aa -le 0 -or $bb -le 0) {throw 'Flat comparison frame'}
    return $ab/[Math]::Sqrt($aa*$bb)
}

foreach ($backend in $backends) {
    $base=Join-Path $dir $backend
    $log=Get-Content -LiteralPath "$base.log" -Raw
    $expected=switch -Wildcard ($backend) {
        'cycles-*' {'cycles'}
        'xess' {'vulkan'}
        default {$backend}
    }
    if ($log -notmatch "dve_player: renderer: $expected 256x144" -or
        $log -notmatch 'scene: Prism Circuit' -or $log -notmatch '(?m)^ticks=2\r?$' -or
        $log -notmatch 'dve_player: PASS' -or $log -notmatch '(?m)^object\.Glider=(.+)$') {
        throw "Incorrect scene, pose or backend in $base"
    }
    if ($backend -eq 'cpu') {$pose=$Matches[1].Trim()}
    if ($Matches[1].Trim() -ne $pose) {throw "Simulation time differs for $backend"}
    if ($backend -like 'cycles-*' -and $log -notmatch "device=$($backend.Substring(7)) samples=4 bounces=3 denoise=off") {
        throw "Incorrect Cycles adapter or samples for $backend"
    }
    if ($backend -eq 'xess') {
        if ($log -notmatch 'XeSS-SR mode=quality input=(\d+)x(\d+) output=256x144' -or
            [int]$Matches[1] -notin 1..255 -or [int]$Matches[2] -notin 1..143) {
            throw 'XeSS reconstruction did not run at reduced resolution'
        }
    }
    $frame=Read-CircuitFrame $base
    if ($backend -eq 'cpu') {$reference=$frame}
    $luma=Get-FrameAgreement $reference.Luma $frame.Luma
    $colour=Get-FrameAgreement $reference.Colour $frame.Colour
    Write-Output ('{0} framing {1:F3} colour {2:F3}' -f $backend,$luma,$colour)
    if ($luma -lt .84 -or $colour -lt .90) {throw "Scene mismatch for $backend"}
}
