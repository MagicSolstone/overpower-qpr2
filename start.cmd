@echo off
rem Opens the launcher: set up from your disc, play, and edit maps.
where pyw >nul 2>nul
if errorlevel 1 (
    echo Python is not installed yet. Double-click install-tools.cmd first,
    echo then start.cmd again.
    pause
    exit /b 1
)
start "" pyw -3 "%~dp0launcher.pyw"
