[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Archive,
    [Parameter(Mandatory)][string]$Destination,
    [ValidateSet('2025', '2027')][string]$AutoCADVersion = '2027'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (!(Test-Path -LiteralPath $Archive -PathType Leaf) -or (Get-Item -LiteralPath $Archive).Length -eq 0) {
    throw 'ObjectARX SDK archive is missing or empty'
}
$Archive = (Resolve-Path -LiteralPath $Archive).Path
if (Test-Path -LiteralPath $Destination) {
    throw 'SDK extraction requires a new destination directory'
}

$sevenZipCommand = Get-Command 7z.exe -ErrorAction SilentlyContinue
if ($sevenZipCommand) {
    $sevenZip = $sevenZipCommand.Source
} else {
    $sevenZip = Join-Path $env:ProgramFiles '7-Zip\7z.exe'
    if (!(Test-Path -LiteralPath $sevenZip -PathType Leaf)) {
        throw '7-Zip is required; the Windows GitHub-hosted runner includes it'
    }
}

# Never execute the SFX installer: it opens a GUI. 7-Zip reads the archive directly.
& $sevenZip x $Archive "-o$Destination" -y -bd
if ($LASTEXITCODE -ne 0) { throw "7-Zip SDK extraction failed (exit $LASTEXITCODE)" }

# Discover the actual root (normally CDROM1) rather than assuming archive nesting.
$api = if ($AutoCADVersion -eq '2025') { '25' } else { '26' }
$requiredFiles = @(
    'inc\adui.h', 'inc\AcRxDefault.def', 'inc-x64\acadi.h',
    'lib-x64\rxapi.lib', "lib-x64\acdb$api.lib", "lib-x64\acge$api.lib",
    'lib-x64\acgeoment.lib', 'lib-x64\accore.lib', 'lib-x64\acad.lib',
    "lib-x64\adui$api.lib", "lib-x64\acui$api.lib", 'lib-x64\AcPal.lib'
)
$roots = @(Get-ChildItem -LiteralPath $Destination -Filter adui.h -File -Recurse |
    Where-Object { $_.Directory.Name -eq 'inc' } |
    ForEach-Object { $_.Directory.Parent.FullName } |
    Sort-Object -Unique |
    Where-Object {
        $candidate = $_
        $missing = @($requiredFiles | Where-Object {
            !(Test-Path -LiteralPath (Join-Path $candidate $_) -PathType Leaf)
        })
        $missing.Count -eq 0
    })
if ($roots.Count -ne 1) {
    throw "Expected one ObjectARX $AutoCADVersion SDK root with inc, inc-x64 and all required lib-x64 files; found $($roots.Count)"
}
$root = $roots[0]
Write-Host "Verified ObjectARX SDK root: $root"
if ($env:GITHUB_OUTPUT) { "root=$root" >> $env:GITHUB_OUTPUT }
# Return the root for local script callers as well.
Write-Output $root
