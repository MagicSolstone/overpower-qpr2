@echo off
rem Installs the free tools that setup needs to build the game on this PC, with
rem Windows' own installer (winget). Ones you already have are left alone.
echo This installs, from their makers:
echo   Git, Python 3.12, CMake, Microsoft's C++ build tools (several GB),
echo   the Vulkan SDK (about 300 MB to download)
echo and the Python package Capstone. Windows may ask for permission.
echo.
pause
where winget >nul 2>nul
if errorlevel 1 (
    echo winget is missing. Install "App Installer" from the Microsoft Store.
    pause
    exit /b 1
)
winget install -e --no-upgrade --id Git.Git
winget install -e --no-upgrade --id Python.Python.3.12
winget install -e --no-upgrade --id Kitware.CMake --custom "ADD_CMAKE_TO_PATH=System"
winget install -e --no-upgrade --id Microsoft.VisualStudio.2022.BuildTools --override "--passive --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
rem without it the game is still built, drawing with Direct3D only
winget install -e --no-upgrade --id KhronosGroup.VulkanSDK
rem a Python installed just now is not on this window's PATH yet
set PY=py -3
where py >nul 2>nul || set PY="%LOCALAPPDATA%\Programs\Python\Python312\python.exe"
%PY% -m pip install capstone
if errorlevel 1 echo Capstone did not install. Restart the PC and run this again.
echo.
echo Done. Now go back to the QPR2 launcher and press Set up (or open it with start.cmd).
pause
