@echo off
setlocal
for %%I in ("%~dp0..\..") do set "FOSD_MODEL_ROOT=%%~fI"
set "BIN=%FOSD_MODEL_ROOT%\build\fosd-widgets\deploy\Release"
set "FOSD_CONFIG_FILE=%BIN%\config\yzx-demo.ini"
if not exist "%BIN%\FOSD-Classic-QWidgets.exe" (
    echo Build fosd-widgets-release first.
    pause
    exit /b 1
)
if not exist "%FOSD_MODEL_ROOT%\data\Model\YZX5.stl" (
    echo Run tools\yzx\prepare.py first.
    pause
    exit /b 1
)
if not exist "%BIN%\config" mkdir "%BIN%\config"
if not exist "%FOSD_CONFIG_FILE%" (
    >"%FOSD_CONFIG_FILE%" (
        echo [visualization.runtime]
        echo deformationScale=20
        echo refreshIntervalMs=33
        echo [visualization.scalar]
        echo enabled=true
        echo field=3
        echo rangeMode=0
        echo mappingMode=0
        echo minimum=0
        echo maximum=50
        echo hueStart=0.6
        echo hueEnd=0.1
        echo valueMode=0
    )
)
start "" /D "%BIN%" "%BIN%\FOSD-Classic-QWidgets.exe"
endlocal
