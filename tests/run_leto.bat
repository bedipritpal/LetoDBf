@echo off
rem  run_leto.bat <exe> <instances> [RESET] [FULL]
rem  run_leto.bat B_BIG_Leto.exe 100          adds to what is there
rem  run_leto.bat B_BIG_Leto.exe 100 RESET    closes all open windows of this exe,
rem                                           then empties TestFolder first
rem  FULL    all threads also update one shared counter record and one json file.
rem          Many programs then mostly wait for that record: use it up to 100
rem          Without FULL they only append, as B_BIG on OpenADS
setlocal

if "%~2"=="" (
    echo Usage: %~nx0 exe instances [RESET] [FULL]
    exit /b 1
)

set "B_BIG_SERVER=//127.0.0.1:3812/"
:set "LETO_SHARED_POOL=1"
:set "B_BIG_THREADS=10"
set "B_BIG_APPEND_ONLY=1"
if /i "%~3"=="FULL" set "B_BIG_APPEND_ONLY="
if /i "%~4"=="FULL" set "B_BIG_APPEND_ONLY="
if defined B_BIG_APPEND_ONLY echo Mode: append only.
if not defined B_BIG_APPEND_ONLY echo Mode: FULL, with the shared counter and json file.
:set "USE_RDD=2"

if /i "%~3"=="RESET" goto reset
echo No RESET: adds to what is in TestFolder.
goto launch

:reset
echo Closing open windows of %~nx1 ...
taskkill /F /IM "%~nx1" >nul 2>&1
echo Emptying TestFolder ...
start "" /wait "%~1" RESET
if errorlevel 1 (
    echo Could not empty TestFolder. Is the server running, or an instance still open?
    exit /b 1
)
echo TestFolder is empty now.

:launch
for /L %%i in (1,1,%~2) do (
    start "" "%~1"
)
