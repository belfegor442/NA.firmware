@echo off
setlocal

rem WS.firmware launcher for Windows.
rem Usage:
rem   build_all.bat build [DEBUG^|RELEASE^|NOOPT]
rem   build_all.bat run [-Headless] [-Timeout 20] [-Disk path]
rem   build_all.bat setup
rem   build_all.bat clean
rem   build_all.bat help

if "%~1"=="" goto :build
if /I "%~1"=="build" goto :do_build
if /I "%~1"=="run" goto :do_run
if /I "%~1"=="setup" goto :do_setup
if /I "%~1"=="clean" goto :do_clean
if /I "%~1"=="help" goto :show_help
if /I "%~1"=="-h" goto :show_help
if /I "%~1"=="--help" goto :show_help

:build
:do_build
    shift
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Scripts\build.ps1" %*
    exit /b %ERRORLEVEL%

:do_run
    shift
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Scripts\run.ps1" %*
    exit /b %ERRORLEVEL%

:do_setup
    shift
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Scripts\setup.ps1" %*
    exit /b %ERRORLEVEL%

:do_clean
    shift
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Scripts\clean.ps1" %*
    exit /b %ERRORLEVEL%

:show_help
    echo WS.firmware Windows launcher
    echo.
    echo Usage:
    echo   build_all.bat build [DEBUG^|RELEASE^|NOOPT]
    echo   build_all.bat run [-Headless] [-Timeout 20] [-Disk path]
    echo   build_all.bat setup
    echo   build_all.bat clean
    echo   build_all.bat help
    echo.
    echo Examples:
    echo   build_all.bat build
    echo   build_all.bat run -Headless -Timeout 20
    echo   build_all.bat run -Disk C:\disk.img
    exit /b 0
