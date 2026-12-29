param(
    [ValidateSet('Release', 'Debug')]
    [string]$Configuration = 'Release',
    [switch]$Fresh,
    # Only Luardex.exe: no tests, samples, plugin tool, updater or installer.
    [switch]$AppOnly,
    # With AddressSanitizer, in work/asan. For the tests only.
    [switch]$Sanitize,
    [switch]$PackageToolOnly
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

$folder = if ($Sanitize) { "work/asan" } else { "work/ninja" }
$configure = '"{0}" --preset win-x64 -B {1}' -f $cmake, $folder
if ($Sanitize) {
    $configure += ' -DLUARDEX_SANITIZE=ON'
}
if ($Fresh) {
    $configure += ' --fresh'
}
$build = '"{0}" --build {1} --config {2} --parallel' -f $cmake, $folder, $Configuration
if ($AppOnly) {
    $build += " --target DesktopExtension"
} elseif ($PackageToolOnly) {
    $build += " --target LuardexPackageTool"
}
# Run configure and build in the same child shell so both inherit the SDK and MSVC environment. It joins the two
# output streams itself: with this script redirected to a file, Windows PowerShell takes a mere warning for an error.
$command = '(call "{0}" -arch=x64 -host_arch=x64 -winsdk=10.0.26100.0 && {1} && {2}) 2>&1' -f $devCmd, $configure, $build

# CMake detects the localized /showIncludes prefix using the input code page, while cl writes it
# using the output code page. A mismatch can leave Ninja with no header dependencies at all.
$oldInput = [Console]::InputEncoding
$alignEncoding = $oldInput.CodePage -ne [Console]::OutputEncoding.CodePage
Push-Location -LiteralPath $PSScriptRoot
try {
    if ($alignEncoding) { [Console]::InputEncoding = [Console]::OutputEncoding }
    & $env:ComSpec /d /c $command
    if ($LASTEXITCODE -ne 0) {
        throw "Ninja build failed with exit code $LASTEXITCODE."
    }
} finally {
    Pop-Location
    if ($alignEncoding) { [Console]::InputEncoding = $oldInput }
}
