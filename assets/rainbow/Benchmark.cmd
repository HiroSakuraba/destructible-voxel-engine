@echo off
setlocal
title DVE - Rainbow Run
cd /d "%~dp0.."
echo.
echo     R A I N B O W    R U N     /     DVE Benchmark
echo.
echo     1   Raster views      Direct, frustum, auto, Hi-Z and meshlets
echo     2   Ray shadows       Vulkan and RaySynapse
echo     3   Direct paths      Software BVH, hardware one and three bounces
echo     4   Global lighting   GI, tuned reuse, filters and adaptive paths
echo     5   RaySynapse        Ray shadows, DXR and temporal DXR
echo     6   All presets       Includes optional renderers
echo     7   Standard flight   Vulkan raster
echo.
choice /c 1234567 /n /m "    Choose a test [1-7]  "
set "preset=raster"
if errorlevel 1 set "preset=direct,raster,auto,hiz,meshlets"
if errorlevel 2 set "preset=shadows,rs-shadows"
if errorlevel 3 set "preset=software,single,paths"
if errorlevel 4 set "preset=gi,exact,efficient,tuned,filtered,adaptive,steady"
if errorlevel 5 set "preset=rs-shadows,rs-dxr,rs-temporal"
if errorlevel 6 set "preset=all"
if errorlevel 7 set "preset=raster"
choice /c 1234 /n /m "    Resolution [1] 360p  [2] 720p  [3] 1080p  [4] 1440p  "
if errorlevel 1 set "resolution=360p"
if errorlevel 2 set "resolution=720p"
if errorlevel 3 set "resolution=1080p"
if errorlevel 4 set "resolution=1440p"
choice /c FQH /n /m "    [F] Full flight  [Q] Quick flight  [H] Headless quick  "
set "length="
if errorlevel 2 set "length=--quick"
if errorlevel 3 set "length=--quick --headless"
set "out=%CD%\benchmarks"
if not exist "%out%" mkdir "%out%" 2>nul
if not exist "%out%" set "out=%LOCALAPPDATA%\DVE\benchmarks"
set "out=%out%\flight-%RANDOM%-%RANDOM%"
echo.
echo     Press Esc during a flight to cancel. Initial shader compilation may take time.
echo.
dve_player.exe --benchmark rainbow --preset %preset% --resolution %resolution% %length% --output "%out%"
set "result=%errorlevel%"
echo.
for /d %%G in ("%out%\rainbow-*") do if exist "%%~fG\index.html" start "" "%%~fG\index.html"
echo     Open index.html in the result folder printed above.
pause
exit /b %result%
