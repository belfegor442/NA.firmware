@echo off
set WORKSPACE=C:\Users\orimu\Desktop\edk2
set PACKAGES_PATH=C:\Users\orimu\Desktop\WS.firmware\Firmware;C:\Users\orimu\Desktop\edk2
set EDK_TOOLS_PATH=C:\Users\orimu\Desktop\edk2\BaseTools
set PYTHONPATH=C:\Users\orimu\Desktop\edk2\BaseTools\Source\Python
set CONF_PATH=C:\Users\orimu\Desktop\edk2\Conf
set PYTHON_COMMAND=python
set BASE_TOOLS_PATH=C:\Users\orimu\Desktop\edk2\BaseTools
set NASM_PREFIX=C:\msys64\usr\bin\
set PATH=C:\Users\orimu\Desktop\edk2\BaseTools\BinWrappers\WindowsLike;C:\msys64\usr\bin;C:\msys64\ucrt64\bin;%PATH%
cd /d C:\Users\orimu\Desktop\edk2
python BaseTools\Source\Python\Build\Build.py -p C:\Users\orimu\Desktop\WS.firmware\Platform\QEMU\WSFirmwareQemu.dsc -a X64 -t GCC -b DEBUG > C:\Users\orimu\Desktop\WS.firmware\build_log4.txt 2>&1
echo EXITCODE=%ERRORLEVEL% >> C:\Users\orimu\Desktop\WS.firmware\build_log4.txt
