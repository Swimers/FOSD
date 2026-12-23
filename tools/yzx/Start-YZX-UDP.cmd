@echo off
setlocal
where py.exe >nul 2>nul
if errorlevel 1 (
    python "%~dp0send_udp.py" %*
) else (
    py -3 "%~dp0send_udp.py" %*
)
exit /b %errorlevel%
