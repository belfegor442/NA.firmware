#!/bin/bash
export WORKSPACE=/c/Users/orimu/Desktop/edk2
export PACKAGES_PATH="/c/Users/orimu/Desktop/WS.firmware/Firmware:/c/Users/orimu/Desktop/edk2"
export EDK_TOOLS_PATH=/c/Users/orimu/Desktop/edk2/BaseTools
export PYTHONPATH=/c/Users/orimu/Desktop/edk2/BaseTools/Source/Python
export CONF_PATH=/c/Users/orimu/Desktop/edk2/Conf
export PYTHON_COMMAND=python
export BASE_TOOLS_PATH=/c/Users/orimu/Desktop/edk2/BaseTools
export NASM_PREFIX=/c/msys64/usr/bin/
export PATH="/c/Users/orimu/Desktop/edk2/BaseTools/BinWrappers/WindowsLike:/c/msys64/usr/bin:/c/msys64/ucrt64/bin:"

cd /c/Users/orimu/Desktop/edk2
python BaseTools/Source/Python/Build/Build.py -p /c/Users/orimu/Desktop/WS.firmware/Platform/QEMU/WSFirmwareQemu.dsc -a X64 -t GCC -b DEBUG -n 4 > /c/Users/orimu/Desktop/WS.firmware/build_msys.log 2>&1
echo "EXITCODE=True" >> /c/Users/orimu/Desktop/WS.firmware/build_msys.log