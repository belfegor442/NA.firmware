#!/bin/bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WS_DIR="$(dirname "$SCRIPT_DIR")"
EDK2_DIR="$(dirname "$WS_DIR")/edk2"

export WORKSPACE="$EDK2_DIR"
export PACKAGES_PATH="$WS_DIR/Firmware:$EDK2_DIR"
export EDK_TOOLS_PATH="$EDK2_DIR/BaseTools"
export CONF_PATH="$EDK2_DIR/Conf"
export PYTHON_COMMAND="python"
export PYTHONPATH="$EDK2_DIR/BaseTools/Source/Python"
export BASE_TOOLS_PATH="$EDK2_DIR/BaseTools"
export NASM_PREFIX="/usr/bin/"
export PATH="$EDK2_DIR/BaseTools/BinWrappers/WindowsLike:/usr/bin:/ucrt64/bin:$PATH"

cd "$EDK2_DIR"
python BaseTools/Source/Python/Build/Build.py -p "$WS_DIR/Platform/QEMU/WSFirmwareQemu.dsc" -a X64 -t GCC5 -b DEBUG -n 4
