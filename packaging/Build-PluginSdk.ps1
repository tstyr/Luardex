param(
    [string]$BuildDirectory = (Join-Path $PSScriptRoot '../work/ninja/Release'),
    [string]$Output = (Join-Path $PSScriptRoot '../outputs/Luardex-plugin-sdk-win-x64.zip')
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$tool = Join-Path $BuildDirectory 'LuardexPluginTool.exe'
if (!(Test-Path -LiteralPath $tool -PathType Leaf)) { throw 'Build the Release plugin tool first.' }
# A source archive has no history, and a machine may have no git: there is no commit to name then. A checkout that
# git cannot read still stops.
$commit = 'unknown'
if ((Test-Path -LiteralPath (Join-Path $repo '.git')) -and (Get-Command git -ErrorAction SilentlyContinue)) {
    $commit = & git -C $repo rev-parse HEAD
    if ($LASTEXITCODE -ne 0) { throw 'Could not identify the source commit.' }
}

$archive = [IO.Path]::GetFullPath($Output)
$archiveDir = Split-Path -Parent $archive
$stage = Join-Path $archiveDir ('luardex-sdk-stage-' + [guid]::NewGuid())
try {
    New-Item -ItemType Directory -Force -Path (Join-Path $stage 'bin'), (Join-Path $stage 'sdk'), (Join-Path $stage 'docs') | Out-Null
    Copy-Item -LiteralPath $tool -Destination (Join-Path $stage 'bin')
    foreach ($part in 'cpp', 'cmake', 'schemas', 'templates') {
        Copy-Item -LiteralPath (Join-Path $repo "sdk/$part") -Destination (Join-Path $stage 'sdk') -Recurse
    }
    # The official samples are the folders samples/plugins/CMakeLists.txt builds; the others there are test subjects.
    $samples = Join-Path $repo 'samples/plugins'
    $target = New-Item -ItemType Directory -Path (Join-Path $stage 'sdk/samples')
    $names = Select-String -LiteralPath (Join-Path $samples 'CMakeLists.txt') -Pattern '^luardex_sample\(([a-z0-9-]+) ' |
        ForEach-Object { $_.Matches[0].Groups[1].Value }
    if (!$names) { throw 'No official samples are listed.' }
    foreach ($part in @('CMakeLists.txt', 'README.md') + @($names)) {
        Copy-Item -LiteralPath (Join-Path $samples $part) -Destination $target.FullName -Recurse
    }
    foreach ($document in 'plugins.md', 'plugin-protocol.md', 'plugin-development.md') {
        Copy-Item -LiteralPath (Join-Path $repo "docs/$document") -Destination (Join-Path $stage 'docs')
    }
    $header = Get-Content -LiteralPath (Join-Path $repo 'sdk/cpp/luardex_plugin.h') -Raw
    if ($header -notmatch 'sdkVersion = L"([^"]+)"') { throw 'The SDK header does not name its version.' }
    [ordered]@{ sdkVersion = $Matches[1]; apiVersion = 0; manifestVersion = 1; commit = $commit } |
        ConvertTo-Json | Set-Content -Encoding utf8 -LiteralPath (Join-Path $stage 'sdk/VERSION.json')
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $archive -Force
    # Not Get-FileHash: Windows PowerShell that was started from PowerShell 7 through another program inherits its
    # module path and then does not find that command.
    $stream = [IO.File]::OpenRead($archive)
    $sha = [Security.Cryptography.SHA256]::Create()
    try { $hash = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '').ToLowerInvariant() }
    finally { $sha.Dispose(); $stream.Dispose() }
    "$hash  $([IO.Path]::GetFileName($archive))" | Set-Content -Encoding ascii -LiteralPath ($archive + '.sha256')
} finally {
    $resolved = [IO.Path]::GetFullPath($stage)
    if ((Split-Path -Parent $resolved) -eq $archiveDir -and
        (Split-Path -Leaf $resolved).StartsWith('luardex-sdk-stage-') -and (Test-Path -LiteralPath $resolved)) {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
