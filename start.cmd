@echo off
rem Opens the launcher: set up from your disc, play, and edit maps.
rem the ready-built download brings its own Python
if not exist "%~dp0python\pythonw.exe" goto find
start "" "%~dp0python\pythonw.exe" -E -s "%~dp0launcher.pyw"
exit /b 0
:find
set "PYW=pyw"
where pyw >nul 2>nul && goto open
rem a Python installed a moment ago is not on this window's PATH yet
set "PYW=%LOCALAPPDATA%\Programs\Python\Launcher\pyw.exe"
if exist "%PYW%" goto open
rem its own window, which explains itself and waits for a key before installing
start "QPR2: install the tools" "%~dp0install-tools.cmd"
exit /b 1
:open
start "" "%PYW%" -3 "%~dp0launcher.pyw"
