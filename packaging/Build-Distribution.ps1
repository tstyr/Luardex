# Collects what a release carries from a finished Release build: installer, updater, update package,
# portable ZIP, plugin SDK, an SBOM and SHA256SUMS. Nothing here is signed.
param(
    [string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Output,
    [string]$Sdk,
    [string]$TestReport
)
$ErrorActionPreference = 'Stop'
# Windows PowerShell leaves $PSScriptRoot empty in the defaults of a script with mandatory parameters.
if (!$BuildDirectory) { $BuildDirectory = Join-Path $PSScriptRoot '..\work\ninja' }

$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$target = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (Test-Path -LiteralPath $target) { throw 'The output directory already exists. Choose a new path.' }
$header = Get-Content -LiteralPath (Join-Path $build 'generated\luardex_version.h') -Raw
if ($header -notmatch '#define LUARDEX_VERSION "([^"]+)"') { throw 'The build does not name its version.' }
$version = $Matches[1]

$app = Join-Path $build 'Release\Luardex.exe'
$updater = Join-Path $build 'src\update\Release\LuardexUpdater.exe'
$tool = Join-Path $build 'src\update\Release\LuardexPackageTool.exe'
$setup = Join-Path $build 'src\setup\Release\LuardexSetup.exe'
foreach ($file in $app, $updater, $tool, $setup) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Build Release first; missing $file" }
}
# The SBOM says the programs carry their runtime; check it, as a clean Windows has no runtime DLL for them.
foreach ($file in $app, $updater, $setup, (Join-Path $build 'src\update\Release\LuardexLauncher.exe')) {
    $text = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($file))
    if ($text -match '(?i)(vcruntime|msvcp)[0-9_]+d?\.dll') { throw "$file needs the Visual C++ runtime DLLs." }
}
[void][IO.Directory]::CreateDirectory($target)

Copy-Item -LiteralPath $setup -Destination (Join-Path $target "Luardex-$version-setup-x64.exe")
Copy-Item -LiteralPath $updater -Destination (Join-Path $target "Luardex-$version-updater-x64.exe")
& $tool pack (Join-Path $target "Luardex-$version-win-x64-update.zip") "Luardex.exe=$app" "LuardexUpdater.exe=$updater"
if ($LASTEXITCODE -ne 0) { throw 'Could not build the update package.' }

$portable = Join-Path $target "Luardex-$version-win-x64.zip"
& (Join-Path $PSScriptRoot 'Build-Portable.ps1') -Binary $app -Output $portable | Out-Null
Remove-Item -LiteralPath ($portable + '.sha256') # One list of checksums for everything.
if ($Sdk) { Copy-Item -LiteralPath $Sdk -Destination (Join-Path $target 'Luardex-plugin-sdk-win-x64.zip') }
if ($TestReport) { Copy-Item -LiteralPath $TestReport -Destination (Join-Path $target "Luardex-$version-test-report.xml") }

# CycloneDX. The programs link the MSVC runtime statically and use only what Windows provides; there
# are no third-party packages to list.
function Get-Hash($path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
$cache = Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt')
$compiler = ($cache | Select-String '^CMAKE_CXX_COMPILER:\w+=(.*)$' | Select-Object -First 1).Matches.Groups[1].Value
$msvc = if ($compiler -match 'MSVC[\\/]([0-9.]+)') { $Matches[1] } else { 'unknown' }
$components = @(Get-ChildItem -LiteralPath $target -File | Sort-Object Name | ForEach-Object {
    [ordered]@{ type = 'file'; name = $_.Name; version = $version
        hashes = @([ordered]@{ alg = 'SHA-256'; content = Get-Hash $_.FullName }) }
})
$sbom = [ordered]@{
    bomFormat = 'CycloneDX'; specVersion = '1.5'; version = 1
    metadata = [ordered]@{
        component = [ordered]@{ type = 'application'; name = 'Luardex'; version = $version }
        properties = @(
            [ordered]@{ name = 'build:msvc'; value = $msvc }
            [ordered]@{ name = 'build:runtime'; value = 'MSVC static (/MT)' }
            [ordered]@{ name = 'build:third-party-dependencies'; value = 'none' }
        )
    }
    components = $components
}
$utf8 = New-Object Text.UTF8Encoding($false)
[IO.File]::WriteAllText((Join-Path $target "Luardex-$version-sbom.cdx.json"), ($sbom | ConvertTo-Json -Depth 8), $utf8)

$sums = Get-ChildItem -LiteralPath $target -File | Sort-Object Name |
    ForEach-Object { "$(Get-Hash $_.FullName)  $($_.Name)" }
[IO.File]::WriteAllText((Join-Path $target 'SHA256SUMS'), (($sums -join "`n") + "`n"), [Text.Encoding]::ASCII)
Get-ChildItem -LiteralPath $target | Select-Object Name, Length
