# Install / Uninstall VEGAS Pro 20 NVENC shim (sideload with vegas200.exe).
# Usage:
#   .\install.ps1              # Release (build\release o release\ precompile)
#   .\install.ps1 -DebugBuild  # Debug
#   .\install.ps1 -Uninstall   # Remove shim / Restore backup

param(
    [switch]$DebugBuild,
    [switch]$Uninstall
)

$ErrorActionPreference = "Stop"

#Change your Vegas Pro 20 install directory
$VegasDir = "C:\SteamLibrary\steamapps\common\VEGAS Pro 20.0\VEGAS Pro 20.0"
$Target = Join-Path $VegasDir "nvEncodeAPI64.dll"
$Backup = Join-Path $VegasDir "nvEncodeAPI64.dll.vegas-shim-backup"
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path

function Resolve-ShimDll([switch]$Debug) {
    if ($Debug) {
        $candidates = @(
            (Join-Path $Root "build\debug\nvEncodeAPI64.dll"),
            (Join-Path $Root "debug\nvEncodeAPI64.dll")
        )
    } else {
        $candidates = @(
            (Join-Path $Root "build\release\nvEncodeAPI64.dll"),
            (Join-Path $Root "release\nvEncodeAPI64.dll")
        )
    }
    foreach ($p in $candidates) {
        if (Test-Path $p) { return $p }
    }
    return $null
}

if (-not (Test-Path (Join-Path $VegasDir "vegas200.exe"))) {
    throw "vegas200.exe not found in $VegasDir — edit `$VegasDir` on install.ps1 if VEGAS is on another directory."
}

if ($Uninstall) {
    if (Test-Path $Backup) {
        Copy-Item -Force $Backup $Target
        Remove-Item -Force $Backup
        Write-Host "Backup restored -> $Target"
    } elseif (Test-Path $Target) {
        Remove-Item -Force $Target
        Write-Host "Shim removed: $Target (There was no original Magix DLL)"
    } else {
        Write-Host "Nothing to remove"
    }
    exit 0
}

$SrcDll = Resolve-ShimDll -Debug:$DebugBuild
if (-not $SrcDll) {
    throw "There's no nvEncodeAPI64.dll (release\ o build\release\). Run build.bat first."
}

if (Test-Path $Target) {
    if (-not (Test-Path $Backup)) {
        Copy-Item -Force $Target $Backup
        Write-Host "DLL Backup Found -> $Backup"
    }
}

Copy-Item -Force $SrcDll $Target
Write-Host "Installed: $SrcDll -> $Target"
Write-Host "Log: %TEMP%\nvenc_vegas_shim.log  (VEGAS_NVENC_SHIM_LOG=0 to deactivate)"
Write-Host "Revert: .\install.ps1 -Uninstall"
