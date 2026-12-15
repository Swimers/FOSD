@echo off
setlocal
cd /d "%~dp0"

if not exist "SerialWavelengthSimulator.exe" (
    echo SerialWavelengthSimulator.exe was not found in this folder.
    pause
    exit /b 1
)

echo Sending continuous wavelength data on COM121 at 115200 baud, 8N1.
echo Press Ctrl+C to stop.
SerialWavelengthSimulator.exe --port COM121 --baud 115200 --channels 1 --sensors 5 --interval 100 --count 0
set "result=%ERRORLEVEL%"

if not "%result%"=="0" echo Simulator exited with code %result%.
pause
exit /b %result%
