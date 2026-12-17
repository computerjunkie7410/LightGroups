param(
    [string]$EnginePath = $env:SATISFACTORY_ENGINE_PATH,
    [string]$GamePath = $env:SATISFACTORY_GAME_PATH,
    [string]$SharedToolsPath = $env:SATISFACTORY_SHARED_TOOLS,
    [switch]$ServerArchive,
    [switch]$DisableUBA
)
$ErrorActionPreference = 'Stop'
$modRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $modRoot '../..')).Path
if (!$SharedToolsPath) { $SharedToolsPath = Join-Path $projectRoot '.mod-development/Tools' }
$parameters = @{
    ModPath = $modRoot
    PackageVerifier = Join-Path $PSScriptRoot 'Verify-Package.ps1'
    EnginePath = $EnginePath
    GamePath = $GamePath
    PakRulesPath = Join-Path $PSScriptRoot "PackageRules.ini"
    DisableUBA = $DisableUBA
}
if ($ServerArchive) {
    $parameters.Target = 'WindowsServer'
    $parameters.PackageOnly = $true
} else {
    $parameters.VerifyBeforeInstall = $true
}
& (Join-Path $SharedToolsPath 'Build-CleanMod.ps1') @parameters
