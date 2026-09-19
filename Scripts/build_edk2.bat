@echo off
setlocal
set "WS_ROOT=%~dp0.."
for %%I in ("%WS_ROOT%\..\edk2") do set "EDK2_ROOT=%%~fI"

if not exist "%EDK2_ROOT%\edksetup.bat" (
    echo ERROR: EDK II not found at "%EDK2_ROOT%"
    echo Run Scripts\setup.ps1 or Scripts\setup.sh first.
    exit /b 1
)

set "WORKSPACE=%EDK2_ROOT%"
set "PACKAGES_PATH=%WS_ROOT%\Firmware;%EDK2_ROOT%"
set "EDK_TOOLS_PATH=%EDK2_ROOT%\BaseTools"
set "PYTHONPATH=%EDK2_ROOT%\BaseTools\Source\Python"
set "CONF_PATH=%EDK2_ROOT%\Conf"
set "PYTHON_COMMAND=python"
set "BASE_TOOLS_PATH=%EDK2_ROOT%\BaseTools"

for /f "delims=" %%I in ('where nasm 2^>nul') do if not defined NASM_PREFIX set "NASM_PREFIX=%%~dpI"
if not defined NASM_PREFIX (
    echo ERROR: NASM was not found in PATH.
    exit /b 1
)

call "%EDK2_ROOT%\edksetup.bat"
if errorlevel 1 exit /b %ERRORLEVEL%

cd /d "%EDK2_ROOT%"
python BaseTools\Source\Python\Build\Build.py -p "%WS_ROOT%\Platform\QEMU\WSFirmwareQemu.dsc" -a X64 -t GCC5 -b DEBUG -n 4
set "EXITCODE=%ERRORLEVEL%"
echo EXITCODE=%EXITCODE%
exit /b %EXITCODE%
