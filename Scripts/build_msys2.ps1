$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$WsFirmwareRoot = Split-Path -Parent $ScriptDir
$Edk2Root = Join-Path (Split-Path -Parent $WsFirmwareRoot) "edk2"
$env:WORKSPACE=$Edk2Root
$env:PACKAGES_PATH="$WsFirmwareRoot\Firmware;$Edk2Root"
$env:EDK_TOOLS_PATH="$Edk2Root\BaseTools"
$env:CONF_PATH="$Edk2Root\Conf"
$env:PYTHON_COMMAND="python"
$env:PYTHONPATH="$Edk2Root\BaseTools\Source\Python"
$env:BASE_TOOLS_PATH="$Edk2Root\BaseTools"
$env:NASM_PREFIX="C:\msys64\usr\bin\"
$env:PATH="C:\msys64\usr\bin;C:\msys64\ucrt64\bin;C:\msys64\mingw64\bin;$Edk2Root\BaseTools\BinWrappers\WindowsLike;$env:PATH"

Write-Host "make location: $(Get-Command make -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source)"
Write-Host "gcc location: $(Get-Command gcc -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source)"

cd $Edk2Root
python BaseTools\Source\Python\Build\Build.py -p "$WsFirmwareRoot\Platform\QEMU\WSFirmwareQemu.dsc" -a X64 -t GCC5 -b DEBUG -n 1 -m "$WsFirmwareRoot\Firmware\Core\WSFirmwareCore.inf" 2>&1
