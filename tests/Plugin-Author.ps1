# What a first-time plugin author meets when the SDK is the folder of the repository or of a source archive: there is
# no tool beside it, so nothing is checked and ctest has to say so, and the SDK archive is packaged without git.
# Run by CTest (plugin-author). Nothing here starts the application or touches a profile.
param(
    [Parameter(Mandatory)][string]$CMake,
    [Parameter(Mandatory)][string]$CTest,
    [Parameter(Mandatory)][string]$Tool,
    [Parameter(Mandatory)][string]$Work
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
# ctest may be started from PowerShell 7, as on CI. Windows PowerShell then inherits the modules of that one, some of
# which do not work here, so this run and the ones it starts use the modules that come with Windows PowerShell.
$env:PSModulePath = "$PSHOME\Modules"

# Runs a program and returns its exit code and everything it wrote. ctest writes to stderr where there are no tests.
function Invoke-Program([string]$Program, [string[]]$Arguments) {
    $before = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { $text = & $Program @Arguments 2>&1 | ForEach-Object { "$_" } | Out-String }
    finally { $ErrorActionPreference = $before }
    [pscustomobject]@{ Code = $LASTEXITCODE; Text = $text }
}
function Assert-That($Condition, [string]$What, [string]$Output) {
    if (!$Condition) { throw "$What`n$Output" }
}

if (Test-Path -LiteralPath $Work) { Remove-Item -LiteralPath $Work -Recurse -Force }
New-Item -ItemType Directory -Force -Path $Work | Out-Null

# A template built against the repository's sdk folder: the plugin builds, and ctest fails instead of passing with
# nothing checked. LUARDEX_TOOL=OFF is the way to ask for no tests.
$template = Join-Path $repo 'sdk/templates/cpp-widgets'
$build = Join-Path $Work 'build'
$configure = @('-S', $template, '-B', $build, '-G', 'Visual Studio 17 2022', '-A', 'x64', "-DLUARDEX_SDK=$repo/sdk")
$run = Invoke-Program $CMake $configure
Assert-That ($run.Code -eq 0) 'Configuring without the tool failed.' $run.Text
$run = Invoke-Program $CMake @('--build', $build, '--config', 'Release')
Assert-That ($run.Code -eq 0) 'Building without the tool failed.' $run.Text
$run = Invoke-Program $CTest @('--test-dir', $build, '-C', 'Release', '--output-on-failure')
Assert-That ($run.Code -ne 0) 'ctest passed although nothing was checked.' $run.Text
Assert-That ($run.Text -match 'LUARDEX_TOOL') 'ctest does not say how to name the tool.' $run.Text
$run = Invoke-Program $CMake @($configure + '-DLUARDEX_TOOL=OFF')
Assert-That ($run.Code -eq 0) 'Configuring with LUARDEX_TOOL=OFF failed.' $run.Text
$run = Invoke-Program $CTest @('--test-dir', $build, '-C', 'Release', '--output-on-failure')
Assert-That ($run.Code -eq 0 -and $run.Text -match 'No tests were found') 'LUARDEX_TOOL=OFF has to add no tests.' $run.Text

# What the tool adds to the reader's words for the author.
$folder = Join-Path $Work 'wrong'
New-Item -ItemType Directory -Force -Path $folder | Out-Null
$run = Invoke-Program $Tool @('validate', '--plugin-dir', $folder)
Assert-That ($run.Code -eq 3 -and $run.Text -match 'plugin\.json not found: looked for .*wrong\\plugin\.json') `
    'validate does not say where it looked for plugin.json.' $run.Text
$manifest = Join-Path $folder 'plugin.json'
foreach ($case in @(@('{"manifestVersion":2}', 'unsupported manifestVersion: this version reads manifestVersion 1'),
        @('{"manifestVersion":1,"apiVersion":9}', 'unsupported apiVersion: this version reads apiVersion 0'))) {
    Set-Content -LiteralPath $manifest -Value $case[0] -Encoding ascii
    $run = Invoke-Program $Tool @('validate', '--plugin-dir', $folder)
    Assert-That ($run.Code -eq 3 -and $run.Text.Contains($case[1])) "validate does not say: $($case[1])" $run.Text
}

# The application shows the reader's reason: only the tool names the program that was looked for.
$head = '{"manifestVersion":1,"apiVersion":0,"id":"test.wrong","name":"n","version":"1.0.0","entry":'
foreach ($case in @(@('"gone.exe"', 'entry not found: the plugin folder has no file "gone.exe"'),
        @('"a\u202eb.exe"', 'entry not found: the plugin folder has no such file'))) {
    Set-Content -LiteralPath $manifest -Value ($head + $case[0] + '}') -Encoding ascii
    foreach ($command in @('validate'), @('pack', '--out', (Join-Path $Work 'wrong.luardex-plugin'))) {
        $run = Invoke-Program $Tool ($command + @('--plugin-dir', $folder))
        Assert-That ($run.Code -eq 3 -and $run.Text.Contains($case[1])) "$($command[0]) does not say: $($case[1])" $run.Text
    }
}

# What the packaging script reads, without the history: a source archive.
$source = Join-Path $Work 'source'
foreach ($part in 'packaging/Build-PluginSdk.ps1', 'sdk', 'samples/plugins', 'docs/plugins.md',
        'docs/plugin-protocol.md', 'docs/plugin-development.md') {
    $to = Join-Path $source $part
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $to) | Out-Null
    Copy-Item -LiteralPath (Join-Path $repo $part) -Destination $to -Recurse
}
$package = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $source 'packaging/Build-PluginSdk.ps1'),
    '-BuildDirectory', (Split-Path -Parent $Tool), '-Output', (Join-Path $Work 'out/sdk.zip'))
$run = Invoke-Program 'powershell' $package
Assert-That ($run.Code -eq 0) 'The SDK cannot be packaged from a source archive.' $run.Text
Expand-Archive -LiteralPath (Join-Path $Work 'out/sdk.zip') -DestinationPath (Join-Path $Work 'unpacked')
$version = Get-Content -Raw -LiteralPath (Join-Path $Work 'unpacked/sdk/VERSION.json') | ConvertFrom-Json
Assert-That ($version.commit -eq 'unknown') "A source archive has no commit to name, not '$($version.commit)'." $run.Text

# A relative output is meant from the folder that PowerShell is in, not from the one that it was started in.
$elsewhere = Join-Path $Work 'elsewhere'
New-Item -ItemType Directory -Force -Path $elsewhere | Out-Null
$quote = { "'" + $args[0].Replace("'", "''") + "'" }
$run = Invoke-Program 'powershell' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command',
    ("Set-Location -LiteralPath $(& $quote $elsewhere); & $(& $quote (Join-Path $source 'packaging/Build-PluginSdk.ps1'))" +
        " -BuildDirectory $(& $quote (Split-Path -Parent $Tool)) -Output '.\relative\sdk.zip'"))
Assert-That ($run.Code -eq 0 -and (Test-Path -LiteralPath (Join-Path $elsewhere 'relative/sdk.zip'))) `
    'A relative output was not written below the current folder.' $run.Text

# A checkout is not packaged without its commit: neither where git is not found, nor where git cannot read it.
Set-Content -LiteralPath (Join-Path $source '.git') -Value 'gitdir: missing' -Encoding ascii
$path = $env:PATH
$env:PATH = "$env:SystemRoot\System32;$PSHOME"
try { $run = Invoke-Program 'powershell' $package }
finally { $env:PATH = $path }
Assert-That ($run.Code -ne 0 -and $run.Text -match 'git was not found') 'A checkout was packaged without git.' $run.Text
if (Get-Command git -ErrorAction SilentlyContinue) {
    $run = Invoke-Program 'powershell' $package
    Assert-That ($run.Code -ne 0 -and $run.Text -match 'Could not identify the source commit') `
        'A checkout that git cannot read was packaged.' $run.Text

    Remove-Item -LiteralPath (Join-Path $source '.git')
    $run = Invoke-Program 'git' @('-C', $source, 'init', '--quiet')
    Assert-That ($run.Code -eq 0) 'Cannot initialize the SDK test checkout.' $run.Text
    $run = Invoke-Program 'git' @('-C', $source, 'add', '.')
    Assert-That ($run.Code -eq 0) 'Cannot stage the SDK test checkout.' $run.Text
    $run = Invoke-Program 'git' @('-C', $source, '-c', 'user.name=Luardex Test',
        '-c', 'user.email=test@example.invalid', '-c', 'commit.gpgSign=false', 'commit', '--quiet', '-m', 'SDK fixture')
    Assert-That ($run.Code -eq 0) 'Cannot commit the SDK test checkout.' $run.Text
    Set-Content -LiteralPath (Join-Path $source 'sdk/templates/cpp-widgets/local-sentinel.txt') -Value 'local SDK file'
    Set-Content -LiteralPath (Join-Path $source 'samples/plugins/clock/local-sentinel.txt') -Value 'local sample file'
    $package[-1] = Join-Path $Work 'out/sdk-checkout.zip'
    $run = Invoke-Program 'powershell' $package
    Assert-That ($run.Code -eq 0) 'The SDK cannot be packaged from a checkout.' $run.Text
    $checkout = Join-Path $Work 'unpacked-checkout'
    Expand-Archive -LiteralPath $package[-1] -DestinationPath $checkout
    $sentinels = @(Get-ChildItem -LiteralPath $checkout -Filter 'local-sentinel.txt' -File -Recurse)
    Assert-That (!$sentinels.Count) 'A local file was bundled into the SDK or samples.' $run.Text
    $clockManifest = Join-Path $checkout 'sdk/samples/clock/plugin.json'
    Assert-That (Test-Path -LiteralPath $clockManifest) 'The tracked clock sample was missing from the SDK.' $run.Text
}
Write-Output 'Plugin authors: nothing checked is not a pass, and a source archive can be packaged.'
