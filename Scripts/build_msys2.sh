#!/bin/bash
set -e

EDK2_DIR="C:/Users/orimu/Desktop/edk2"
WS_DIR="C:/Users/orimu/Desktop/WS.firmware"

export PATH="/usr/bin:/ucrt64/bin:$PATH"
export MSYS2_PATH_TYPE=inherit

export WORKSPACE="$EDK2_DIR"
export PACKAGES_PATH="$WS_DIR/Firmware;$EDK2_DIR"
export EDK_TOOLS_PATH="$EDK2_DIR/BaseTools"
export CONF_PATH="$EDK2_DIR/Conf"
export PYTHON_COMMAND="python"
export PYTHONPATH="$EDK2_DIR/BaseTools/Source/Python"
export BASE_TOOLS_PATH="$EDK2_DIR/BaseTools"
export NASM_PREFIX="/usr/bin/"

cd "$EDK2_DIR"

python BaseTools/Source/Python/Build/Build.py \
  -p "$WS_DIR/Platform/QEMU/WSFirmwareQemu.dsc" \
  -a X64 -t GCC -b DEBUG -n 1 \
  -m "$WS_DIR/Firmware/Core/WSFirmwareCore.inf" \
  2>&1
