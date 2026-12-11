@echo off
rem hwbench portable launcher.
rem Double-click to run every test. hwbench.exe saves each report in the "results" folder.
rem Any arguments are passed on to hwbench.exe, for example:
rem     run-hwbench.cmd --list
rem     run-hwbench.cmd --modules gpu
cd /d "%~dp0"
"%~dp0hwbench.exe" %*
set "HWB_EXIT=%ERRORLEVEL%"
rem Keep the window open when started by double-click (no arguments).
if "%~1"=="" pause
exit /b %HWB_EXIT%
