@echo off
cd /d "%~dp0"
py -3 tools\pull_logs.py > pull_logs_report.txt 2>&1
type pull_logs_report.txt
pause
