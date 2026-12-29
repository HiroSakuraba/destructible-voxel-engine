param(
    [Parameter(Mandatory=$true)][string]$AndroidSdk,
    [Parameter(Mandatory=$true)][string]$Ndk,
    [Parameter(Mandatory=$true)][string]$OpenXR,
    [Parameter(Mandatory=$true)][string]$Output,
    [string]$BuildTools = "36.1.0",
    [string]$Platform = "android-36"
)
$ErrorActionPreference = 'Stop'
function Invoke-BuildTool([string]$exe, [string[]]$parameters) {
    & $exe @parameters
    if ($LASTEXITCODE -ne 0) { throw "$exe failed with exit code $LASTEXITCODE" }
}
$Output = [IO.Path]::GetFullPath($Output)
$tools = Join-Path $AndroidSdk "build-tools/$BuildTools"
$loader = "$Output/loader/src/loader/libopenxr_loader.so"
$common = @('-G','Ninja',"-DCMAKE_TOOLCHAIN_FILE=$Ndk/build/cmake/android.toolchain.cmake",
    '-DANDROID_ABI=arm64-v8a','-DANDROID_PLATFORM=android-29','-DANDROID_STL=c++_shared',
    '-DCMAKE_BUILD_TYPE=Release')
Invoke-BuildTool cmake (@('-S',$OpenXR,'-B',"$Output/loader",'-DDYNAMIC_LOADER=ON','-DBUILD_LOADER=ON') + $common)
Invoke-BuildTool cmake @('--build',"$Output/loader",'--target','openxr_loader','-j','2')
Invoke-BuildTool cmake (@('-S',$PSScriptRoot,'-B',"$Output/smoke","-DOPENXR_SDK=$OpenXR","-DOPENXR_LOADER=$loader") + $common)
Invoke-BuildTool cmake @('--build',"$Output/smoke",'-j','2')
$unsigned = "$Output/unsigned.apk"
Invoke-BuildTool "$tools/aapt2.exe" @('link','-I',"$AndroidSdk/platforms/$Platform/android.jar",
    '--manifest',"$PSScriptRoot/AndroidManifest.xml",'-o',$unsigned)
$runtime = "$Ndk/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
$archive = [IO.Compression.ZipFile]::Open($unsigned, [IO.Compression.ZipArchiveMode]::Update)
try {
    foreach ($library in @($loader,"$Output/smoke/libdve_xr_smoke.so",$runtime)) {
        $entry = "lib/arm64-v8a/" + [IO.Path]::GetFileName($library)
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive,$library,$entry)
    }
} finally { $archive.Dispose() }
Invoke-BuildTool "$tools/zipalign.exe" @('-f','4',$unsigned,"$Output/aligned.apk")
# Dedicated local debug identity for sideloading the smoke test only.
$key = "$Output/smoke-debug.p12"
if (!(Test-Path -LiteralPath $key)) {
    Invoke-BuildTool keytool @('-genkeypair','-keystore',$key,'-storetype','PKCS12','-storepass','android',
        '-alias','dve-smoke','-keyalg','RSA','-keysize','2048','-validity','3650','-dname','CN=DVE local smoke test')
}
$apk = "$Output/DVE-Stereo-Test.apk"
Invoke-BuildTool "$tools/apksigner.bat" @('sign','--ks',$key,'--ks-pass','pass:android',
    '--ks-key-alias','dve-smoke','--out',$apk,"$Output/aligned.apk")
Invoke-BuildTool "$tools/apksigner.bat" @('verify','--verbose',$apk)
Invoke-BuildTool "$tools/zipalign.exe" @('-c','4',$apk)
