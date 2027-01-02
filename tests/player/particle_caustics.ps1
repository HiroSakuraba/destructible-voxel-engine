param(
    [Parameter(Mandatory)][string]$Player,
    [Parameter(Mandatory)][string]$Output,
    [ValidateRange(6,10000)][int]$Frames=32,
    [ValidatePattern('^\d+x\d+$')][string]$Size='1280x720'
)
$ErrorActionPreference='Stop'
$Player=(Resolve-Path -LiteralPath $Player).Path
$dir=(New-Item -ItemType Directory -Force -Path $Output).FullName
$results=[Collections.Generic.List[object]]::new()
$hashes=@{}
function Get-PhotonTime($samples,[string]$field,[double]$fraction) {
    $times=@($samples | ForEach-Object {[double]$_.$field} | Sort-Object)
    $times[[int][Math]::Ceiling($fraction*$times.Count)-1]
}
function Test-PhotonCase([string]$name,[string]$options) {
    $stem=Join-Path $dir $name
    $arguments=$options.Split(' ',[System.StringSplitOptions]::RemoveEmptyEntries)
    & $Player @arguments --renderer vulkan --quality reference --headless --no-audio --render-size $Size --fixed-dt 0.016666667 --frames $Frames --screenshot "$stem.png" --frame-times "$stem.csv" --save-dir "$stem-save" --hash > "$stem.log" 2>&1
    if($LASTEXITCODE){throw "Render failed. See $stem.log"}
    $log=Get-Content -Raw -LiteralPath "$stem.log"
    if($log -notmatch '(?m)^framebuffer_fnv=(\S+)'){throw "No frame hash in $name"}
    $hashes[$name]=$Matches[1]
    $rows=@(Import-Csv "$stem.csv" | Select-Object -Skip 4)
    if($rows.Count -ne ($Frames-4)){throw "Missing frames in $name"}
    $gpu=Get-PhotonTime $rows 'gpu_ms' .5
    if($gpu -le 0){throw "No GPU timing data for $name"}
    $stamps=@([regex]::Matches($log,'rtp_gpu_ms=([0-9.]+) photon_gpu_ms=([0-9.]+)') | Select-Object -Skip 4 | ForEach-Object {
        [pscustomobject]@{Rtp=$_.Groups[1].Value;Photon=$_.Groups[2].Value}
    })
    if($stamps.Count -ne $rows.Count){throw "Incomplete RTP timestamps for $name"}
    $trace=Get-PhotonTime $stamps 'Photon' .5
    if($options.Contains('--lab-caustics') -and $trace -le 0){throw "Missing photon dispatch for $name"}
    $result=[pscustomobject]@{
        Case=$name; Resolution=$Size; Measured=$rows.Count
        Trace_ms=$trace; RTP_ms=Get-PhotonTime $stamps 'Rtp' .5
        GPU_ms=$gpu; Frame_ms=Get-PhotonTime $rows 'frame_ms' .5
        Frame_p95_ms=Get-PhotonTime $rows 'frame_ms' .95
        Hash=$hashes[$name]; Options=$options
    }
    $results.Add($result)
    $csv=@{Path=(Join-Path $dir 'timings.csv')}
    if($PSVersionTable.PSVersion.Major -lt 6){$csv.NoTypeInformation=$true}
    $results | Export-Csv @csv
    Write-Host "$name $gpu ms GPU, $($result.Frame_ms) ms frame"
}
$oldAudit=$env:DVE_RENDER_AUDIT
$oldTime=$env:DVE_GPU_TIMESTAMPS
try {
    $env:DVE_RENDER_AUDIT='1'
    $env:DVE_GPU_TIMESTAMPS='1'
    $glass='--lab-caustics glass --caustic-freeze'
    Test-PhotonCase direct "$glass --caustic-bounces 0"
    Test-PhotonCase pair "$glass --caustic-bounces 2"
    Test-PhotonCase glass $glass
    Test-PhotonCase clear "$glass --lab-fog 0"
    Test-PhotonCase turn '--lab-caustics glass'
    Test-PhotonCase repeat $glass
    if($hashes.glass -ne $hashes.repeat){throw 'Frozen glass was not repeatable'}
    if(@($hashes.Values | Sort-Object -Unique).Count -ne 5){throw 'Glass controls failed to change the picture'}
    Test-PhotonCase tank '--lab-caustics pool --caustic-freeze'
    Test-PhotonCase flat '--lab-caustics pool --caustic-freeze --caustic-bounces 0'
    if($hashes.tank -eq $hashes.flat){throw 'No tank response'}
    foreach($liquid in 'off','gpu') {
        $argsLab="--particle-lab --coolant-closeup --particle-sim gpu --gas-sim gpu --liquid $liquid"
        Test-PhotonCase "yard-$liquid" $argsLab
        Test-PhotonCase "direct-$liquid" "$argsLab --lab-caustics water --caustic-bounces 0"
        Test-PhotonCase "water-$liquid" "$argsLab --lab-caustics water"
        if($hashes["direct-$liquid"] -eq $hashes["water-$liquid"]){throw "No coolant response for $liquid"}
    }
} finally {
    $env:DVE_RENDER_AUDIT=$oldAudit
    $env:DVE_GPU_TIMESTAMPS=$oldTime
}
