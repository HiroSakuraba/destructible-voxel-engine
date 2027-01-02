# PowerShell 7. Use the exporter from a tools build so project settings have a single parser.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Exporter,
    [Parameter(Mandatory)][string]$Project,
    [Parameter(Mandatory)][string]$BuildDirectory,
    [string]$DependencyManifest,
    [string]$InstallDirectory,
    [switch]$CheckOnly,
    [string[]]$ConfigureArgs=@()
)
$ErrorActionPreference='Stop'
$source=Split-Path -Parent $PSScriptRoot
$projectRoot=(Resolve-Path -LiteralPath $Project).Path
$json=& $Exporter --build-profile $projectRoot
if($LASTEXITCODE){throw "Project profile export failed"}
$p=$json | ConvertFrom-Json
$platform=if($IsWindows){'windows'}elseif($IsLinux){'linux'}elseif($IsMacOS){'macos'}else{'unknown'}
if($p.target -notin @('host',$platform)){throw "Run this profile on $($p.target). Current host is $platform"}
if($p.configuration -eq 'distribution' -and !$InstallDirectory){throw "Distribution needs -InstallDirectory"}
if($p.verify){
    if(!$DependencyManifest){$DependencyManifest=Join-Path $projectRoot '.dve/project/dependencies.sha256'}
    $count=0
    foreach($line in (Get-Content -LiteralPath $DependencyManifest)){
        if(!$line.Trim() -or $line.StartsWith('#')){continue}
        if($line -notmatch '^([0-9a-fA-F]{64})  (.+)$'){throw "Expected SHA-256, two spaces and a relative project path"}
        $hash=$Matches[1]
        $name=$Matches[2]
        if([IO.Path]::IsPathRooted($name) -or ($name -split '[/\\]') -contains '..'){throw "Invalid dependency path $name"}
        $asset=Join-Path $projectRoot $name
        if((Get-FileHash -LiteralPath $asset -Algorithm SHA256).Hash -ne $hash){throw "Dependency changed: $name"}
        ++$count
    }
    if(!$count){throw 'Empty asset dependency manifest'}
}
$config=if($p.configuration -eq 'debug'){'Debug'}else{'Release'}
$desktop=!$p.headless
$cache=@("-DCMAKE_BUILD_TYPE=$config","-DDVE_GEOMETRY_MODE=$($p.geometry.ToUpperInvariant())",
    "-DDVE_ENABLE_SANITIZERS=$($p.sanitizers)","-DDVE_ENABLE_SDL3_HOST=$desktop",
    "-DDVE_BUILD_PLAYER=$desktop","-DDVE_BUILD_EDITOR=$desktop",
    "-DDVE_BUILD_TESTS=$($p.oracles)","-DDVE_BUILD_AUDIO_SYNTH=ON")
if($CheckOnly){return $cache}
& cmake -S $source -B $BuildDirectory @ConfigureArgs @cache
if($LASTEXITCODE){throw 'Configure failed'}
if($p.sanitizers){
    $compiler=Get-ChildItem -Path "$BuildDirectory/CMakeFiles/*/CMakeCXXCompiler.cmake" |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if(!$compiler -or (Select-String -LiteralPath $compiler.FullName -Pattern 'set\(CMAKE_CXX_(COMPILER_ID|SIMULATE_ID) "MSVC"')){
        throw 'DVE sanitizers need a non-MSVC toolchain'
    }
}
& cmake --build $BuildDirectory --config $config
if($LASTEXITCODE){throw 'Build failed'}
if($p.oracles){
    foreach($test in 'dve_render_environment_tests','dve_audio_runtime_tests'){
        & ctest --test-dir $BuildDirectory -C $config --no-tests=error -R "^$test$" --output-on-failure
        if($LASTEXITCODE){throw "$test failed"}
    }
}
if($InstallDirectory){
    & cmake --install $BuildDirectory --config $config --prefix $InstallDirectory
    if($LASTEXITCODE){throw 'Install failed'}
}
