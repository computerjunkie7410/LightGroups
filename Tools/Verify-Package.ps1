param(
    [Parameter(Mandatory)][string]$ArchivePath,
    [Parameter(Mandatory)][string]$EnginePath,
    [Parameter(Mandatory)][string]$SharedToolsPath,
    [ValidateSet('Steam', 'WindowsServer')][string]$PackageType = 'Steam'
)
$ErrorActionPreference = 'Stop'
$modRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$source = Get-Content -LiteralPath (Join-Path $modRoot 'LightGroups.uplugin') -Raw | ConvertFrom-Json
if ($source.SemVersion -notmatch '^(0|[1-9][0-9]*)\.[0-9]+\.[0-9]+-dev\.[0-9]+\.[0-9]+\.[0-9]+$' -or
    $source.Version -ne [int]$Matches[1] -or $source.VersionName -cne $source.SemVersion) {
    throw 'Unexpected LightGroups development version'
}
$platform = 'Windows'
$binary = 'FactoryGameSteam'
if ($PackageType -eq 'WindowsServer') {
    $platform = 'WindowsServer'
    $binary = 'FactoryServer'
}
$container = "Content/Paks/$platform/LightGroupsFactoryGame-$platform"
$expected = @('LightGroups.uplugin', 'Resources/Icon128.png',
    "Binaries/Win64/$binary-LightGroups-Win64-Shipping.dll", "Binaries/Win64/$binary-Win64-Shipping.modules",
    "$container.pak", "$container.ucas", "$container.utoc")
$python = Join-Path $EnginePath 'Engine/Binaries/ThirdParty/Python3/Win64/python.exe'
$archive = (Resolve-Path -LiteralPath $ArchivePath).Path
$listing = & $python -B (Join-Path $SharedToolsPath 'release_archive.py') $archive
if ($LASTEXITCODE -ne 0) { throw 'Archive inspection failed' }
$files = @($listing | ConvertFrom-Json)
$difference = Compare-Object $expected $files -CaseSensitive
if ($difference) { throw "Unexpected package contents: $($difference | Out-String)" }

$projectRoot = (Resolve-Path -LiteralPath (Join-Path $modRoot '../..')).Path
$reportRoot = Join-Path $projectRoot '.mod-development/LightGroups/package-audits'
$audit = Join-Path $reportRoot ([guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $audit -Force | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory($archive, $audit)
$packed = Get-Content -LiteralPath (Join-Path $audit 'LightGroups.uplugin') -Raw | ConvertFrom-Json
foreach ($field in @('Version', 'VersionName', 'SemVersion', 'GameVersion', 'CanContainContent', 'Modules', 'Plugins')) {
    if (($packed.$field | ConvertTo-Json -Depth 5 -Compress) -cne ($source.$field | ConvertTo-Json -Depth 5 -Compress)) {
        throw "Packaged descriptor differs in $field"
    }
}
$manifest = Get-Content -LiteralPath (Join-Path $audit "Binaries/Win64/$binary-Win64-Shipping.modules") -Raw | ConvertFrom-Json
if (@($manifest.Modules.PSObject.Properties).Count -ne 1 -or
    $manifest.Modules.LightGroups -cne "$binary-LightGroups-Win64-Shipping.dll") {
    throw 'Unexpected LightGroups module manifest'
}
if ((Get-FileHash -LiteralPath (Join-Path $audit 'Resources/Icon128.png')).Hash -ne
    (Get-FileHash -LiteralPath (Join-Path $modRoot 'Resources/Icon128.png')).Hash) { throw 'Packaged icon differs from source' }
$content = & (Join-Path $SharedToolsPath 'Inspect-CookedContent.ps1') -PakPath (Join-Path $audit "$container.pak") `
    -UtocPath (Join-Path $audit "$container.utoc") -EnginePath $EnginePath -ReportPath (Join-Path $audit 'inspection') -AllowHeaderOnlyIoStore
if ((Compare-Object @('AssetRegistry.bin', 'Config/PluginSettings.ini') $content.PakFiles -CaseSensitive) -or
    (Compare-Object @('<ContainerHeader>') $content.CookedFiles -CaseSensitive)) {
    throw "Unexpected files in cooked containers. See $audit"
}
$packageFiles = @($files | ForEach-Object { Join-Path $audit $_ })
& (Join-Path $SharedToolsPath 'Test-Privacy.ps1') -Files ($packageFiles + $content.ExtractedFiles)
Write-Output "LightGroups $PackageType package verified. Inspection: $audit"
