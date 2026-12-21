@echo off
rem Starts the modified build in a window, with its own settings and memory card (run\play).
rem   play.cmd              the modified build (build\out\vr\game.exe)
rem   play.cmd --exe stock  the untouched build, same folders
call "%~dp0tools\python.cmd" "%~dp0tools\run.py" play %*
