@echo off
rem hwbench portable launcher.
rem Double-click to run every test; a copy of the report is saved in the "results" folder.
rem Any arguments are passed on to hwbench.exe, for example:
rem     run-hwbench.cmd --list
rem     run-hwbench.cmd --modules gpu
cd /d "%~dp0"
"%~dp0hwbench.exe" --report-dir results %*
set "HWB_EXIT=%ERRORLEVEL%"
rem Keep the window open when started by double-click (no arguments).
if "%~1"=="" pause
exit /b %HWB_EXIT%
