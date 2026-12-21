@echo off
rem Shadow of the Colossus VR mod: builds the VR game on this PC from the port 1.2.38 and your own disc.
rem It finds the port by itself (or asks for its folder), and uses the port's own tools and Python: nothing to install.
rem Nothing of the game is downloaded or shipped: it is all rebuilt here, from what the port made from your disc.
rem You can also drag the port's folder onto this file.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\install.ps1" %1
