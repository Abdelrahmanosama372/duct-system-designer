[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BinaryDirectory,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(Mandatory)][ValidatePattern('^20[0-9]{2}$')][string]$AutoCADVersion,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$Revision
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$BinaryDirectory = (Resolve-Path -LiteralPath $BinaryDirectory).Path
$module = Join-Path $BinaryDirectory 'duct_system_designer.arx'
if (!(Test-Path -LiteralPath $module -PathType Leaf) -or (Get-Item -LiteralPath $module).Length -eq 0) {
    throw 'The Release duct_system_designer.arx is missing or empty'
}

# Consume the existing CMake POST_BUILD deployment; do not duplicate its asset list.
$runtimeDirectories = @('fonts', 'icons', 'data\pressure_loss', 'data\reports')
foreach ($relative in $runtimeDirectories) {
    $directory = Join-Path $BinaryDirectory $relative
    if (!(Test-Path -LiteralPath $directory -PathType Container) -or
        @(Get-ChildItem -LiteralPath $directory -File -Recurse).Count -eq 0) {
        throw "Missing or empty CMake-deployed runtime directory: $relative"
    }
}

New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$OutputDirectory = (Resolve-Path -LiteralPath $OutputDirectory).Path
$name = "DuctSystemDesigner-AutoCAD-$AutoCADVersion-x64-Release-$($Revision.Substring(0, 8))"
$stage = Join-Path $OutputDirectory $name
$archive = Join-Path $OutputDirectory "$name.zip"
$checksum = "$archive.sha256"
foreach ($path in @($stage, $archive, $checksum)) {
    if (Test-Path -LiteralPath $path) { throw "Package output already exists: $path" }
}
New-Item -ItemType Directory -Path $stage | Out-Null
Copy-Item -LiteralPath $module -Destination $stage
foreach ($relative in @('fonts', 'icons', 'data')) {
    Copy-Item -LiteralPath (Join-Path $BinaryDirectory $relative) -Destination $stage -Recurse
}
# Default fetched dependencies are static. Include DLLs if CMake deployed shared dependencies.
Get-ChildItem -LiteralPath $BinaryDirectory -Filter '*.dll' -File |
    Copy-Item -Destination $stage

@"
Duct System Designer - AutoCAD $AutoCADVersion / Windows x64 / Release

1. Extract this entire folder to a permanent location. Keep fonts, icons and data beside the ARX.
2. Install the Microsoft Visual C++ v14 Redistributable (x64) if required:
   https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist
3. In AutoCAD $AutoCADVersion, add this folder under OPTIONS > Files > Trusted Locations.
4. Use APPLOAD to load duct_system_designer.arx, then run DUCT_PANEL.

This package targets AutoCAD $AutoCADVersion only. Do not load two copies of the plug-in together.
No Visual Studio, CMake or ObjectARX SDK installation is needed on the recipient's computer.
The SDK and Autodesk host DLLs are not part of this distribution.
Font and icon license notices are included in their respective folders.
Build source revision: $Revision
"@ | Set-Content -LiteralPath (Join-Path $stage 'README.txt') -Encoding UTF8

@{
    autocad = $AutoCADVersion
    architecture = 'x64'
    configuration = 'Release'
    revision = $Revision
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $stage 'build-info.json') -Encoding UTF8

Compress-Archive -LiteralPath $stage -DestinationPath $archive -CompressionLevel Optimal
$hash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $name.zip" | Set-Content -LiteralPath $checksum -Encoding ASCII
if ($env:GITHUB_OUTPUT) {
    "archive=$archive" >> $env:GITHUB_OUTPUT
    "checksum=$checksum" >> $env:GITHUB_OUTPUT
}
Write-Host "Created package: $archive"
