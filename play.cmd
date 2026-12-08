@echo off
rem Starts the game with our renderer. "play.cmd old" uses the recomp's instead.
set QPR2_LIVE_ONLY=1
if /i "%~1"=="old" set QPR2_LIVE_ONLY=
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0recomp\rebuild-and-run.ps1" -Mode Play
if errorlevel 1 pause
