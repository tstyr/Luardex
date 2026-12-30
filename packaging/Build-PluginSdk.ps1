param(
    [string]$BuildDirectory = (Join-Path $PSScriptRoot '../work/ninja/Release'),
    [string]$Output = (Join-Path $PSScriptRoot '../outputs/Luardex-plugin-sdk-win-x64.zip')
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$tool = Join-Path $BuildDirectory 'LuardexPluginTool.exe'
if (!(Test-Path -LiteralPath $tool -PathType Leaf)) { throw 'Build the Release plugin tool first.' }
# A source archive has no history: there is no commit to name then. A checkout has one, so it is not packaged without.
$commit = 'unknown'
$tracked = $null
if (Test-Path -LiteralPath (Join-Path $repo '.git')) {
    $git = Get-Command git -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if (!$git) { throw 'git was not found, so this checkout has no commit to name.' }
    $commit = & git -C $repo rev-parse HEAD
    if ($LASTEXITCODE -ne 0) { throw 'Could not identify the source commit.' }

    # Read Git's NUL-delimited UTF-8 paths without interpreting quotes or splitting filenames on newlines.
    $info = New-Object Diagnostics.ProcessStartInfo
    $info.FileName = $git.Source
    $info.WorkingDirectory = $repo
    $info.Arguments = 'ls-files -z -- sdk/ samples/plugins/'
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.StandardOutputEncoding = [Text.Encoding]::UTF8
    $process = [Diagnostics.Process]::Start($info)
    try {
        $list = $process.StandardOutput.ReadToEnd()
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) { throw 'Could not list the SDK source files tracked by git.' }
        $tracked = $list.Split([char[]]@([char]0), [StringSplitOptions]::RemoveEmptyEntries)
    } finally { $process.Dispose() }
}

function Copy-SdkPart([string]$Part, [string]$Destination) {
    if ($null -eq $tracked) {
        Copy-Item -LiteralPath (Join-Path $repo $Part) -Destination (Join-Path $stage $Destination) -Recurse
        return
    }
    $files = @($tracked | Where-Object { $_ -ceq $Part -or $_.StartsWith("$Part/", [StringComparison]::Ordinal) })
    if (!$files.Count) { throw "No tracked SDK source files under $Part." }
    foreach ($file in $files) {
        $name = $Destination + $file.Substring($Part.Length)
        $targetFile = Join-Path $stage $name
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent $targetFile))
        Copy-Item -LiteralPath (Join-Path $repo $file) -Destination $targetFile
    }
}

$archive = [IO.Path]::GetFullPath($Output)
$archiveDir = Split-Path -Parent $archive
$stage = Join-Path $archiveDir ('luardex-sdk-stage-' + [guid]::NewGuid())
try {
    New-Item -ItemType Directory -Force -Path (Join-Path $stage 'bin'), (Join-Path $stage 'sdk'), (Join-Path $stage 'docs') | Out-Null
    Copy-Item -LiteralPath $tool -Destination (Join-Path $stage 'bin')
    foreach ($part in 'cpp', 'cmake', 'schemas', 'templates') {
        Copy-SdkPart "sdk/$part" "sdk/$part"
    }
    # The official samples are the folders samples/plugins/CMakeLists.txt builds; the others there are test subjects.
    $samples = Join-Path $repo 'samples/plugins'
    [void][IO.Directory]::CreateDirectory((Join-Path $stage 'sdk/samples'))
    $names = Select-String -LiteralPath (Join-Path $samples 'CMakeLists.txt') -Pattern '^luardex_sample\(([a-z0-9-]+) ' |
        ForEach-Object { $_.Matches[0].Groups[1].Value }
    if (!$names) { throw 'No official samples are listed.' }
    # ai-usage-common has the headers the three AI usage samples share, and no plugin of its own.
    foreach ($part in @('CMakeLists.txt', 'README.md', 'ai-usage-common') + @($names)) {
        Copy-SdkPart "samples/plugins/$part" "sdk/samples/$part"
    }
    foreach ($document in 'plugins.md', 'plugin-protocol.md', 'plugin-development.md') {
        Copy-Item -LiteralPath (Join-Path $repo "docs/$document") -Destination (Join-Path $stage 'docs')
    }
    $header = Get-Content -LiteralPath (Join-Path $repo 'sdk/cpp/luardex_plugin.h') -Raw
    if ($header -notmatch 'sdkVersion = L"([^"]+)"') { throw 'The SDK header does not name its version.' }
    [ordered]@{ sdkVersion = $Matches[1]; apiVersion = 0; manifestVersion = 1; commit = $commit } |
        ConvertTo-Json | Set-Content -Encoding utf8 -LiteralPath (Join-Path $stage 'sdk/VERSION.json')
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $archive -Force
    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $archive).Hash.ToLowerInvariant()
    "$hash  $([IO.Path]::GetFileName($archive))" | Set-Content -Encoding ascii -LiteralPath ($archive + '.sha256')
} finally {
    $resolved = [IO.Path]::GetFullPath($stage)
    if ((Split-Path -Parent $resolved) -eq $archiveDir -and
        (Split-Path -Leaf $resolved).StartsWith('luardex-sdk-stage-') -and (Test-Path -LiteralPath $resolved)) {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
