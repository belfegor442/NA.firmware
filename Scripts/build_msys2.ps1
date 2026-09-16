$env:WORKSPACE="C:\Users\orimu\Desktop\edk2"
$env:PACKAGES_PATH="C:\Users\orimu\Desktop\WS.firmware\Firmware;C:\Users\orimu\Desktop\edk2"
$env:EDK_TOOLS_PATH="C:\Users\orimu\Desktop\edk2\BaseTools"
$env:CONF_PATH="C:\Users\orimu\Desktop\edk2\Conf"
$env:PYTHON_COMMAND="python"
$env:PYTHONPATH="C:\Users\orimu\Desktop\edk2\BaseTools\Source\Python"
$env:BASE_TOOLS_PATH="C:\Users\orimu\Desktop\edk2\BaseTools"
$env:NASM_PREFIX="C:\msys64\usr\bin\"
$env:PATH="C:\msys64\usr\bin;C:\msys64\ucrt64\bin;C:\msys64\mingw64\bin;C:\Users\orimu\Desktop\edk2\BaseTools\BinWrappers\WindowsLike;$env:PATH"

Write-Host "make location: $(Get-Command make -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source)"
Write-Host "gcc location: $(Get-Command gcc -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source)"

cd C:\Users\orimu\Desktop\edk2
python BaseTools\Source\Python\Build\Build.py -p "C:\Users\orimu\Desktop\WS.firmware\Platform\QEMU\WSFirmwareQemu.dsc" -a X64 -t GCC -b DEBUG -n 1 -m "C:\Users\orimu\Desktop\WS.firmware\Firmware\Core\WSFirmwareCore.inf" 2>&1
