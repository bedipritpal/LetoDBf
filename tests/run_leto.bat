@echo off
rem  run_leto.bat <exe> <instances> [RESET]
rem  run_leto.bat B_BIG_Leto.exe 100          adds to what is there
rem  run_leto.bat B_BIG_Leto.exe 100 RESET    empties TestFolder first
setlocal

if "%~2"=="" (
    echo Usage: %~nx0 exe instances [RESET]
    exit /b 1
)

:set "B_BIG_SERVER=//127.0.0.1:2812/"
:set "LETO_SHARED_POOL=1"
:set "B_BIG_THREADS=10"
:set "B_BIG_APPEND_ONLY=1"
:set "USE_RDD=2"

if /i not "%~3"=="RESET" goto launch
start "" /wait "%~1" RESET
if errorlevel 1 (
    echo Could not empty TestFolder. Is the server running, or an instance still open?
    exit /b 1
)

:launch
for /L %%i in (1,1,%~2) do (
    start "" "%~1"
)
