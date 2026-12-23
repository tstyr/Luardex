param(
    [ValidateSet('Release', 'Debug')]
    [string]$Configuration = 'Release',
    [switch]$Fresh,
    # Only Luardex.exe: no tests, samples, plugin tool, updater or installer.
    [switch]$AppOnly
)

$ErrorActionPreference = 'Stop'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if (!(Test-Path -LiteralPath $vswhere)) {
    throw 'Install Visual Studio 2022 or Build Tools 2022 with Desktop development with C++.'
}

$vs = & $vswhere -latest -version '[17.0,18.0)' -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or !$vs) {
    throw 'Visual Studio 2022 with the MSVC x64 tools is required.'
}

$devCmd = Join-Path $vs 'Common7/Tools/VsDevCmd.bat'
$cmake = (Get-Command cmake.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1).Source
if (!$cmake) {
    throw 'Install CMake 4.2 or newer and add it to PATH.'
}

$configure = '"{0}" --preset win-x64' -f $cmake
if ($Fresh) {
    $configure += ' --fresh'
}
$build = '"{0}" --build --preset {1} --parallel' -f $cmake, $Configuration.ToLowerInvariant()
if ($AppOnly) {
    $build += " --target DesktopExtension"
}
# Run configure and build in the same child shell so both inherit the SDK and MSVC environment.
$command = 'call "{0}" -arch=x64 -host_arch=x64 -winsdk=10.0.26100.0 && {1} && {2}' -f $devCmd, $configure, $build

Push-Location -LiteralPath $PSScriptRoot
try {
    & $env:ComSpec /d /c $command
    if ($LASTEXITCODE -ne 0) {
        throw "Ninja build failed with exit code $LASTEXITCODE."
    }
} finally {
    Pop-Location
}
