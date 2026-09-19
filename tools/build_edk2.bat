@echo off
call "%~dp0..\Scripts\build_edk2.bat" %*
exit /b %ERRORLEVEL%
