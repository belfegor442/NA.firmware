@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x86

set "WORKSPACE=C:\Users\belfegor442\Desktop\WS.firmware\edk2"
set "EDK_TOOLS_PATH=%WORKSPACE%\BaseTools"
set "BASE_TOOLS_PATH=%WORKSPACE%\BaseTools"
set "HOST_ARCH=IA32"
set "SOURCE_PATH=%BASE_TOOLS_PATH%\Source\C"

echo === Cleaning Common.lib ===
cd /d "%SOURCE_PATH%\Common"
del /q *.obj 2>nul
del /q "%BASE_TOOLS_PATH%\Lib\Win32\Common.lib" 2>nul

echo === Building Common.lib ===
nmake -nologo -f Makefile 2>&1
if errorlevel 1 (echo FAILED: Common.lib & exit /b 1)

echo === Cleaning GenFfs ===
cd /d "%SOURCE_PATH%\GenFfs"
del /q *.obj 2>nul
del /q "%BASE_TOOLS_PATH%\Bin\Win32\GenFfs.exe" 2>nul

echo === Building GenFfs.exe ===
nmake -nologo -f Makefile 2>&1
if errorlevel 1 (echo FAILED: GenFfs.exe & exit /b 1)

copy /Y "%BASE_TOOLS_PATH%\Bin\Win32\GenFfs.exe" "C:\Users\belfegor442\Desktop\WS.firmware\tools\GenFfs.exe"

echo === Testing ===
"C:\Users\belfegor442\Desktop\WS.firmware\tools\GenFfs.exe" --version 2>&1
echo EXITCODE=%ERRORLEVEL%
