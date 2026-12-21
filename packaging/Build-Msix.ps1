param(
    [string]$Publisher,
    [string]$Binary = (Join-Path $PSScriptRoot '..\work\ninja\Release\DesktopExtension.exe'),
    [string]$Output = (Join-Path $PSScriptRoot '..\work\DesktopExtension-0.1.0-alpha.6-test-x64.msix')
)
$ErrorActionPreference = 'Stop'
$stage = Join-Path $PSScriptRoot '..\work\msix-stage'
$assets = Join-Path $stage 'Assets'
New-Item -ItemType Directory -Path $assets -Force | Out-Null
Copy-Item -LiteralPath $Binary -Destination (Join-Path $stage 'DesktopExtension.exe') -Force
$manifestPath = Join-Path $stage 'AppxManifest.xml'
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'AppxManifest.xml') -Destination $manifestPath -Force
if ($Publisher) {
    $manifest = [xml](Get-Content -LiteralPath $manifestPath -Raw -Encoding utf8)
    $manifest.DocumentElement.Identity.SetAttribute('Publisher', $Publisher)
    $manifest.Save($manifestPath)
}
foreach ($asset in @('StoreLogo.png','Square44.png','Square150.png')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('Assets\' + $asset)) -Destination $assets -Force
}
$kit = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin\10.0.26100.0\x64\makeappx.exe'
& $kit pack /d $stage /p $Output /o
if ($LASTEXITCODE -ne 0) { throw "MakeAppx failed with $LASTEXITCODE" }

