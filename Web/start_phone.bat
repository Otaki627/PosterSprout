@echo off
rem Poster Rain: lets a phone on the same Wi-Fi open the site. The address to type on the phone is shown below.
rem While this window is open, other people on the same Wi-Fi can open it too. Close this window to stop.
cd /d "%~dp0"
python tools\serve.py --lan
pause
