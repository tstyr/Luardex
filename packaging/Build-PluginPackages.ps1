# Packs the official sample plugins of a finished build into .luardex-plugin files, and drafts their entries for
# the plugin list. Nothing is uploaded and registry/ is not touched: a person puts the packages in a release,
# completes each draft and adds it with a pull request (docs/plugin-registry.md).
#   .\packaging\Build-PluginPackages.ps1 -BaseUrl https://github.com/<owner>/<repo>/releases/download/<tag>/
# ASCII only: Windows PowerShell reads a script without a byte order mark in the code page of the system.
param(
    # Where the files are going to be: the download address of a release, ending in "/".
    [Parameter(Mandatory)][string]$BaseUrl,
    [string]$BuildDirectory, # work/ninja of this repository.
    [ValidateSet('Release', 'Debug')][string]$Configuration = 'Release',
    [string]$Output # outputs/plugin-packages of this repository.
)
$ErrorActionPreference = 'Stop'

$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
. (Join-Path $repo 'registry/Registry.Common.ps1')
# Not defaults of the parameters: Windows PowerShell has no script folder there when started with -File.
if (!$BuildDirectory) { $BuildDirectory = Join-Path $repo 'work/ninja' }
if (!$Output) { $Output = Join-Path $repo 'outputs/plugin-packages' }
if ($BaseUrl -cnotmatch '\Ahttps://github\.com/[A-Za-z0-9-]+/[A-Za-z0-9._-]+/releases/download/[A-Za-z0-9._+-]+/\z' -or
    $BaseUrl.Contains('..')) {
    throw '-BaseUrl has to be https://github.com/<owner>/<repo>/releases/download/<tag>/'
}
$target = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
$target = [IO.Path]::GetFullPath($target).TrimEnd('\')
$registry = [IO.Path]::GetFullPath((Join-Path $repo 'registry')).TrimEnd('\') + '\'
if (($target + '\').StartsWith($registry, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Drafts are not written into registry/: they are added there by hand, once the packages are published.'
}
$build = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BuildDirectory)
$tool = Join-Path $build "$Configuration/LuardexPluginTool.exe"
if (!(Test-Path -LiteralPath $tool -PathType Leaf)) { throw "Build first: $tool is not there." }
# The official samples are the folders samples/plugins/CMakeLists.txt builds.
$names = @(Select-String -LiteralPath (Join-Path $repo 'samples/plugins/CMakeLists.txt') `
    -Pattern '^luardex_sample\(([a-z0-9-]+) ' | ForEach-Object { $_.Matches[0].Groups[1].Value })
if (!$names) { throw 'No official samples are listed.' }

[IO.Directory]::CreateDirectory($target) | Out-Null
$published = [DateTime]::UtcNow.ToString("yyyy-MM-dd'T'HH:mm:ss'Z'", [Globalization.CultureInfo]::InvariantCulture)
foreach ($name in $names) {
    $built = Join-Path $build "samples/$name/$Configuration"
    if (!(Test-Path -LiteralPath (Join-Path $built 'plugin.json'))) { throw "The sample $name is not built." }
    $manifest = Read-JsonFile (Join-Path $built 'plugin.json')
    $id = [string]$manifest['id']
    $version = [string]$manifest['version']
    $entry = [string]$manifest['entry']
    if ($id -cnotmatch '\A[a-z0-9.-]{3,64}\z' -or $version -cnotmatch '\A[0-9.]{5,20}\z' -or !$entry) {
        throw "The plugin.json of $name is not usable."
    }
    # Only what the plugin is: the folder of a build can also hold symbols and other leftovers.
    $stage = Join-Path $target ('stage-' + [guid]::NewGuid())
    $file = "$id-$version.luardex-plugin"
    $package = Join-Path $target $file
    try {
        [IO.Directory]::CreateDirectory($stage) | Out-Null
        Copy-Item -LiteralPath (Join-Path $built 'plugin.json'), (Join-Path $built $entry) -Destination $stage
        & $tool pack --plugin-dir $stage --out $package | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "The sample $name could not be packed." }
    } finally {
        if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
    }

    # The keys are in the order the list publishes them. What plugin.json does not say is left empty, so that
    # Build-Registry.ps1 refuses the draft until a person has written it.
    $listed = New-Object Collections.Specialized.OrderedDictionary([StringComparer]::Ordinal)
    $listed.Add('version', $version)
    if ($manifest.Contains('minHostVersion')) { $listed.Add('minHostVersion', $manifest['minHostVersion']) }
    if ($manifest.Contains('requires')) { $listed.Add('requires', $manifest['requires']) }
    $permissions = @()
    if ($manifest.Contains('permissions')) { $permissions = @($manifest['permissions']) }
    $contributes = @()
    if ($manifest.Contains('contributes')) { $contributes = @($manifest['contributes']) }
    $listed.Add('permissions', $permissions)
    $listed.Add('contributes', $contributes)
    $listed.Add('packageUrl', $BaseUrl + $file)
    $listed.Add('size', (Get-Item -LiteralPath $package).Length)
    $listed.Add('sha256', (Get-FileHash -Algorithm SHA256 -LiteralPath $package).Hash.ToLowerInvariant())
    $listed.Add('publishedAt', $published)
    $draft = New-Object Collections.Specialized.OrderedDictionary([StringComparer]::Ordinal)
    $draft.Add('id', $id)
    $draft.Add('name', [string]$manifest['name'])
    foreach ($key in 'author', 'summary', 'description', 'category') { $draft.Add($key, '') }
    $draft.Add('tags', @())
    $draft.Add('license', '')
    $draft.Add('versions', @($listed))
    [IO.File]::WriteAllBytes((Join-Path $target "$id.json"),
        $utf8Strict.GetBytes((ConvertTo-CompactJson $draft) + "`n"))
    "$file and $id.json"
}
"Drafts are in $target. Upload the packages to the release, complete the drafts, then add them to registry/plugins."
