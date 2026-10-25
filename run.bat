@echo off
setlocal

rem Convenience wrapper for QEMU launch.
rem Usage:
rem   run.bat [-Headless] [-Timeout 20] [-Disk path]

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Scripts\run.ps1" %*
exit /b %ERRORLEVEL%
