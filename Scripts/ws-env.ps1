#Requires -Version 5.1
<#
.SYNOPSIS
    Shared environment resolution for WS.firmware build/run/test scripts.
.DESCRIPTION
    Locates EDK II, resolves the toolchain, materializes Conf files and exports
    the EDK II workspace environment. Dot-source this file from other scripts.

    Layout contract: WORKSPACE is the WS.firmware repository root (not edk2).
    EDK II lives either in <repo>\edk2 or next to the repository.
#>

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

function Get-WsRoot {
    Split-Path -Parent $PSScriptRoot
}

function Find-WsEdk2Root {
    param([string]$WsRoot)

    $candidates = @(
        (Join-Path $WsRoot "edk2"),
        (Join-Path (Split-Path -Parent $WsRoot) "edk2")
    )

    if ($env:EDK2_ROOT) {
        $candidates = @($env:EDK2_ROOT) + $candidates
    }

    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path (Join-Path $candidate "edksetup.bat"))) {
            return (Resolve-Path $candidate).Path
        }
    }

    return $null
}

function Find-WsToolchain {
    param([string]$Edk2Root)

    if ($env:WS_TOOLCHAIN) {
        return $env:WS_TOOLCHAIN
    }

    $vswhere = "C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
        if ($vsPath) {
            return "VS2022"
        }
    }

    $gcc = Get-Command gcc -ErrorAction SilentlyContinue
    if ($gcc) {
        return "GCC"
    }

    throw "No supported toolchain found. Install Visual Studio Build Tools 2022 or GCC, or set WS_TOOLCHAIN."
}

function Find-WsQemu {
    $candidates = @(
        "C:\Program Files\qemu\qemu-system-x86_64.exe",
        "C:\Program Files\qemu\qemu-system-x86_64",
        "C:\msys64\mingw64\bin\qemu-system-x86_64.exe",
        "/mingw64/bin/qemu-system-x86_64"
    )

    foreach ($candidate in $candidates) {
        if (Test-Path $candidate) {
            return $candidate
        }
    }

    $fromPath = Get-Command qemu-system-x86_64 -ErrorAction SilentlyContinue
    if ($fromPath) {
        return $fromPath.Source
    }

    return $null
}

function Initialize-WsConf {
    param(
        [string]$WsRoot,
        [string]$Edk2Root,
        [string]$ToolChain
    )

    $confDir = Join-Path $WsRoot "Conf"
    $templateDir = Join-Path $Edk2Root "BaseTools\Conf"

    if (-not (Test-Path $confDir)) {
        New-Item -ItemType Directory -Path $confDir | Out-Null
    }

    foreach ($name in @("tools_def.txt", "build_rule.txt", "target.txt")) {
        $target = Join-Path $confDir $name
        $template = Join-Path $templateDir "$name.template"
        if (-not (Test-Path $target) -and (Test-Path $template)) {
            Copy-Item $template $target -Force
        }
    }

    $targetTxt = Join-Path $confDir "target.txt"
    if (-not (Test-Path $targetTxt)) {
        throw "Conf\target.txt missing and no template available in $templateDir"
    }

    $content = Get-Content $targetTxt -Raw
    $content = $content -replace '(?m)^ACTIVE_PLATFORM\s*=.*$', 'ACTIVE_PLATFORM       = Platform/QEMU/WSFirmwareQemu.dsc'
    $content = $content -replace '(?m)^TARGET\s*=.*$',      'TARGET                = DEBUG'
    $content = $content -replace '(?m)^TARGET_ARCH\s*=.*$', 'TARGET_ARCH           = X64'
    $content = $content -replace '(?m)^TOOL_CHAIN_TAG\s*=.*$', "TOOL_CHAIN_TAG        = $ToolChain"
    Set-Content -Path $targetTxt -Value $content -NoNewline -Encoding UTF8
}

function Set-WsEnvironment {
    param(
        [string]$WsRoot,
        [string]$Edk2Root,
        [string]$ToolChain
    )

    Initialize-WsConf -WsRoot $WsRoot -Edk2Root $Edk2Root -ToolChain $ToolChain

    $env:WORKSPACE      = $WsRoot
    $env:PACKAGES_PATH  = "$WsRoot;$Edk2Root"
    $env:EDK_TOOLS_PATH = Join-Path $Edk2Root "BaseTools"
    $env:CONF_PATH      = Join-Path $WsRoot "Conf"
    $env:PYTHON_COMMAND = "python"
    $env:PYTHONPATH     = Join-Path $Edk2Root "BaseTools\Source\Python"

    $toolsDir = Join-Path $WsRoot "tools"
    $nasmDir  = $toolsDir
    if (Test-Path (Join-Path $toolsDir "nasm.exe")) {
        $env:NASM_PREFIX = "$nasmDir\"
    }
    if (Test-Path (Join-Path $toolsDir "iasl.exe")) {
        $env:IASL_PREFIX = "$toolsDir\"
        $env:IASL_BIN    = Join-Path $toolsDir "iasl.exe"
    }

    $pathParts = @(
        $toolsDir,
        (Join-Path $Edk2Root "BaseTools\BinWrappers\WindowsLike"),
        (Join-Path $Edk2Root "BaseTools\Bin\Win32")
    )
    $env:PATH = ($pathParts -join ";") + ";" + $env:PATH
}

function Get-WsBuildDir {
    param(
        [string]$WsRoot,
        [string]$BuildTarget = "DEBUG",
        [string]$ToolChain
    )

    Join-Path $WsRoot "Build\WSFirmwareQemu\${BuildTarget}_${ToolChain}"
}

function Find-WsFirmwareImage {
    param(
        [string]$WsRoot,
        [string]$BuildTarget = "DEBUG",
        [string]$ToolChain
    )

    $buildDir = Get-WsBuildDir -WsRoot $WsRoot -BuildTarget $BuildTarget -ToolChain $ToolChain
    if (-not (Test-Path $buildDir)) {
        return $null
    }

    $fvDir = Join-Path $buildDir "FV"
    if (-not (Test-Path $fvDir)) {
        return $null
    }

    # Prefer the split pflash layout so NVRAM writes do not dirty the build tree.
    $code = Join-Path $fvDir "OVMF_CODE.fd"
    $vars = Join-Path $fvDir "OVMF_VARS.fd"
    if ((Test-Path $code) -and (Test-Path $vars)) {
        return [pscustomobject]@{
            Code = $code
            Vars = $vars
            Combined = $null
        }
    }

    $combined = Get-ChildItem -Path $fvDir -Filter "*.fd" -File -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -like "WSFirmwareQemu*" -or $_.Name -eq "OVMF.fd" } |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1

    if ($combined) {
        return [pscustomobject]@{
            Code = $null
            Vars = $null
            Combined = $combined.FullName
        }
    }

    return $null
}

function Invoke-WsEdkBuild {
    param(
        [Parameter(Mandatory)] [string]$WsRoot,
        [Parameter(Mandatory)] [string]$Edk2Root,
        [Parameter(Mandatory)] [string]$ToolChain,
        [string]$BuildTarget = "DEBUG",
        [string[]]$ExtraArgs = @(),
        [switch]$PassThru
    )

    Set-WsEnvironment -WsRoot $WsRoot -Edk2Root $Edk2Root -ToolChain $ToolChain

    $dscPath = Join-Path $WsRoot "Platform\QEMU\WSFirmwareQemu.dsc"
    $buildPy = Join-Path $Edk2Root "BaseTools\Source\Python\build\build.py"
    $jobs    = if ($env:WS_BUILD_JOBS) { $env:WS_BUILD_JOBS } else { "4" }

    $argLine = @(
        "-p `"$dscPath`"",
        "-a X64",
        "-t $ToolChain",
        "-b $BuildTarget",
        "-n $jobs"
    ) + $ExtraArgs

    $tmpBase = [System.IO.Path]::GetTempPath()
    $batPath = Join-Path $tmpBase ("wsfirmware-build-{0}.bat" -f ([guid]::NewGuid().ToString("N")))
    $outLog  = Join-Path $tmpBase ("wsfirmware-build-{0}.log" -f ([guid]::NewGuid().ToString("N")))
    $lines = @(
        "@echo off",
        "setlocal",
        "set `"WORKSPACE=$WsRoot`"",
        "set `"PACKAGES_PATH=$WsRoot;$Edk2Root`"",
        "set `"EDK_TOOLS_PATH=$($Edk2Root)\BaseTools`"",
        "set `"CONF_PATH=$WsRoot\Conf`"",
        "set PYTHON_COMMAND=python",
        "set `"PYTHONPATH=$($Edk2Root)\BaseTools\Source\Python`"",
        "set `"PATH=$WsRoot\tools;$($Edk2Root)\BaseTools\BinWrappers\WindowsLike;%PATH%`"",
        "call `"$($Edk2Root)\edksetup.bat`" >nul 2>&1",
        "python `"$buildPy`" $($argLine -join ' ')"
    )

    $previousEap = $ErrorActionPreference
    try {
        Set-Content -Path $batPath -Value $lines -Encoding ASCII
        # Redirect cmd's stderr into the log file. A bare "2>&1" on the native
        # command makes Windows PowerShell 5.1 raise NativeCommandError for
        # every non-empty stderr line and aborts the wrapper.
        $ErrorActionPreference = 'Continue'
        $null = & cmd.exe /c "`"$batPath`" > `"$outLog`" 2>&1"
        $exitCode = $LASTEXITCODE

        $output = @()
        if (Test-Path -LiteralPath $outLog) {
            $output = @(Get-Content -LiteralPath $outLog -ErrorAction SilentlyContinue)
        }

        if ($PassThru) {
            return [pscustomobject]@{
                ExitCode = $exitCode
                Output   = $output
            }
        }

        $output | ForEach-Object { Write-Host $_ }
        return ($exitCode -eq 0)
    }
    finally {
        $ErrorActionPreference = $previousEap
        Remove-Item -LiteralPath $batPath -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath $outLog  -ErrorAction SilentlyContinue
    }
}
