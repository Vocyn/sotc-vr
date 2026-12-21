@echo off
rem Runs Python for the mod's scripts: the port's own copy (the port folder in port-path.txt, which install.cmd
rem writes), else python or py from PATH.
setlocal
for /f "tokens=2 delims=:." %%c in ('chcp') do set "OLDCP=%%c"
chcp 65001 >nul
set "PORTDIR="
if exist "%~dp0..\port-path.txt" set /p PORTDIR=<"%~dp0..\port-path.txt"
chcp %OLDCP: =% >nul
set "PY=%PORTDIR%\compiler\toolchain\bin\python.exe"
if defined PORTDIR if exist "%PY%" goto run
set "PY=python"
python -c "" >nul 2>nul
if errorlevel 1 set "PY=py"
:run
"%PY%" %*
exit /b %errorlevel%
