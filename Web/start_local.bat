@echo off
rem Poster Rain web prototype: opens it in the browser on this PC (http://127.0.0.1:8765/).
rem Close this window to stop it.
cd /d "%~dp0"
start "" "http://127.0.0.1:8765/"
python tools\serve.py
