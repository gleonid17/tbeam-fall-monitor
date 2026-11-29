@echo off
rem Builds and uploads the monitor firmware (board connected by USB). Log: upload_log.txt
cd /d "%~dp0"
set PIO=%USERPROFILE%\.platformio\penv\Scripts\pio.exe
if not exist "%PIO%" set PIO=pio
echo using %PIO% > upload_log.txt
"%PIO%" run -e fall_monitor_nn -t upload >> upload_log.txt 2>&1
echo upload exit code %ERRORLEVEL% >> upload_log.txt
type upload_log.txt | findstr /i /c:"error" /c:"SUCCESS" /c:"FAILED" /c:"exit code" /c:"Writing" /c:"Hash of data"
