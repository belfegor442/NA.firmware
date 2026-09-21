@echo off
setlocal
set "WS_ROOT=%~dp0"
set "EDK2_ROOT=%WS_ROOT%\edk2"

if not exist "%EDK2_ROOT%\edksetup.bat" (
    echo ERROR: EDK II not found at "%EDK2_ROOT%"
    exit /b 1
)

set "WORKSPACE=%EDK2_ROOT%"
set "PACKAGES_PATH=%WS_ROOT%\Firmware;%EDK2_ROOT%"
set "EDK_TOOLS_PATH=%EDK2_ROOT%\BaseTools"
set "PYTHONPATH=%EDK2_ROOT%\BaseTools\Source\Python"
set "CONF_PATH=%EDK2_ROOT%\Conf"
set "PYTHON_COMMAND=python"
set "BASE_TOOLS_PATH=%EDK2_ROOT%\BaseTools"

call "%EDK2_ROOT%\edksetup.bat"
if errorlevel 1 exit /b %ERRORLEVEL%

set "PATH=%WS_ROOT%\tools;%EDK2_ROOT%\BaseTools\Bin\Win32;%PATH%"
set "PATH=C:\Users\belfegor442\.nuget\packages\iasl\20190215.0.0\native\tools;%PATH%"
set "EDK_TOOLS_BIN=%EDK2_ROOT%\BaseTools\Bin\Win32"
set "NASM_PREFIX=%WS_ROOT%\tools\"
set "IASL_PREFIX=%WS_ROOT%\tools\"
set "IASL_BIN=%WS_ROOT%\tools\iasl.exe"

cd /d "%EDK2_ROOT%"
python BaseTools\Source\Python\Build\Build.py -p "%WS_ROOT%\Platform\QEMU\WSFirmwareQemu.dsc" -a X64 -t VS2022 -b DEBUG -n 1
set "EXITCODE=%ERRORLEVEL%"
echo EXITCODE=%EXITCODE%
exit /b %EXITCODE%
