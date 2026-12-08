@echo off
rem Double-click to record the whole KWS training dataset (needs TEST_MODE 8 on the Pico).
rem Quit any time with q; double-click again later to continue where you stopped.
cd /d "%~dp0"
python tools\collect.py %*
echo.
pause
