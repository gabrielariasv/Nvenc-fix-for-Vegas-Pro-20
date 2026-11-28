# Instalar / desinstalar shim NVENC de VEGAS Pro 20 (sideload junto a vegas200.exe).
# Uso:
#   .\install.ps1              # Release (build\release o release\ precompilado)
#   .\install.ps1 -DebugBuild  # Debug
#   .\install.ps1 -Uninstall   # quitar shim / restaurar backup

param(
    [switch]$DebugBuild,
    [switch]$Uninstall
)

$ErrorActionPreference = "Stop"
$VegasDir = "E:\SteamLibrary\steamapps\common\VEGAS Pro 20.0\VEGAS Pro 20.0"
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
    throw "vegas200.exe no encontrado en $VegasDir — edita `$VegasDir` en install.ps1 si VEGAS está en otra ruta."
}

if ($Uninstall) {
    if (Test-Path $Backup) {
        Copy-Item -Force $Backup $Target
        Remove-Item -Force $Backup
        Write-Host "Backup restaurado -> $Target"
    } elseif (Test-Path $Target) {
        Remove-Item -Force $Target
        Write-Host "Shim eliminado: $Target (no habia DLL Magix original)"
    } else {
        Write-Host "Nada que desinstalar"
    }
    exit 0
}

$SrcDll = Resolve-ShimDll -Debug:$DebugBuild
if (-not $SrcDll) {
    throw "No hay nvEncodeAPI64.dll (release\ o build\release\). Ejecuta build.bat o usa el release\ incluido."
}

if (Test-Path $Target) {
    if (-not (Test-Path $Backup)) {
        Copy-Item -Force $Target $Backup
        Write-Host "Backup de DLL existente -> $Backup"
    }
}

Copy-Item -Force $SrcDll $Target
Write-Host "Instalado: $SrcDll -> $Target"
Write-Host "Log: %TEMP%\nvenc_vegas_shim.log  (VEGAS_NVENC_SHIM_LOG=0 para desactivar)"
Write-Host "Revertir: .\install.ps1 -Uninstall"
