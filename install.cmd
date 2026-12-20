@echo off
setlocal
rem Shadow of the Colossus VR mod: builds the VR game on this PC from the port and your own disc.
rem Nothing of the game is downloaded or shipped: it is all rebuilt here, from what the port made from your disc.
cd /d "%~dp0"
python -c "import sys; sys.exit(0 if sys.version_info >= (3, 8) else 1)" >nul 2>nul
if errorlevel 1 (
  echo Python 3 was not found. Install it from https://www.python.org/downloads/ ^(tick "Add python.exe to PATH"^), then run this again.
  pause
  exit /b 1
)
if exist port-path.txt (
  set /p PORTDIR=<port-path.txt
) else (
  echo Where is the Shadow of the Colossus PC port 1.2.38? Paste the folder that holds ShadowOfTheColossusPC.exe
  set /p PORTDIR=Folder: 
)
set PORTDIR=%PORTDIR:"=%
if not exist "%PORTDIR%\ShadowOfTheColossusPC.exe" (
  echo ShadowOfTheColossusPC.exe is not in "%PORTDIR%". Check the folder and run this again.
  if exist port-path.txt del port-path.txt
  pause
  exit /b 1
)
> port-path.txt echo %PORTDIR%
echo Building the VR game from "%PORTDIR%" (about a minute) ...
python -I -B build\build.py
if errorlevel 1 (
  echo The build stopped. The message above says why.
  pause
  exit /b 1
)
echo.
echo Done. Put on your headset, start your OpenXR runtime (SteamVR, Virtual Desktop or Meta Quest Link), then run play-vr.cmd.
pause
