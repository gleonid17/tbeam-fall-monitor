@echo off
cd /d "%~dp0"
set PY=%USERPROFILE%\.platformio\penv\Scripts\python.exe
"%PY%" capture_serial.py
