@echo off
rem Builds the monitor firmware with the trained network. Log: build_log.txt (next to this file).
cd /d "%~dp0"
set PIO=%USERPROFILE%\.platformio\penv\Scripts\pio.exe
if not exist "%PIO%" set PIO=pio
echo using %PIO% > build_log.txt
"%PIO%" run -e fall_monitor_nn >> build_log.txt 2>&1
echo build exit code %ERRORLEVEL% >> build_log.txt
type build_log.txt | findstr /i /c:"error" /c:"SUCCESS" /c:"FAILED" /c:"exit code" /c:"RAM:" /c:"Flash:"
