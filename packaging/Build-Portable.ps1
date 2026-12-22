param(
    [string]$Binary = (Join-Path $PSScriptRoot '..\work\ninja\Release\Luardex.exe'),
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$executable = Get-Item -LiteralPath $Binary
$archive = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if ($executable.PSIsContainer -or $executable.Extension -ne '.exe') { throw 'Specify a built executable.' }
if ([IO.Path]::GetExtension($archive) -ne '.zip') { throw 'Specify a .zip output path.' }
[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($archive))
if (Test-Path -LiteralPath $archive) { throw 'The output archive already exists. Choose a new path.' }

$zip = [IO.Compression.ZipFile]::Open($archive, [IO.Compression.ZipArchiveMode]::Create)
try {
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $executable.FullName, 'Luardex.exe')
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $PSScriptRoot 'Portable-Start.txt'), 'START-HERE.txt')
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $PSScriptRoot '..\LICENSE'), 'LICENSE.txt')
} finally {
    $zip.Dispose()
}
$checksums = foreach ($file in $archive, $executable.FullName) {
    $hash = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $([IO.Path]::GetFileName($file))"
}
$checksums | Set-Content -LiteralPath ($archive + '.sha256') -Encoding ascii
Get-Item -LiteralPath $archive, ($archive + '.sha256')
