@echo off
rem Legacy wrapper: the canonical Windows build script is Scripts\build.ps1.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Scripts\build.ps1" %*
exit /b %ERRORLEVEL%
