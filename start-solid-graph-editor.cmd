@echo off
rem Starts the solid graph editor and opens it in the browser. Close this window to stop it.
cd /d "%~dp0"
set "DVE_BIN=out\build\windows-msvc-player-release"
if not exist "%DVE_BIN%\dve_solid_graph_editor.exe" echo Build the target dve_solid_graph_editor first. & pause & exit /b 1
start "" /b cmd /c "ping -n 2 127.0.0.1 >nul & start http://127.0.0.1:8765/"
"%DVE_BIN%\dve_solid_graph_editor.exe" assets\solid_graphs --port 8765
pause
