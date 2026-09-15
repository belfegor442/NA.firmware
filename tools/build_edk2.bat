call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" amd64
set PYTHON_COMMAND=python
set "NASM_PREFIX=C:\nasm\"
cd /d "C:\Users\belfegor442\Desktop\WS.firmware\edk2"
call edksetup.bat
build -p ../Platform/QEMU/WSFirmwareQemu.dsc -a X64 -t VS2022 -b DEBUG -n 4
