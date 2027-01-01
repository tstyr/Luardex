param(
    [string]$Binary,
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference = 'Stop'
# Windows PowerShell leaves $PSScriptRoot empty in the defaults of a script with mandatory parameters.
if (!$Binary) { $Binary = Join-Path $PSScriptRoot '..\work\ninja\Release\Luardex.exe' }
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$executable = Get-Item -LiteralPath $Binary
$archive = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if ($executable.PSIsContainer -or $executable.Extension -ne '.exe') { throw 'Specify a built executable.' }
if ([IO.Path]::GetExtension($archive) -ne '.zip') { throw 'Specify a .zip output path.' }
# A program can carry the paths of the PC that built it, with the name of the user.
$bytes = [IO.File]::ReadAllBytes($executable.FullName)
$sourceRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
foreach ($text in [Text.Encoding]::UTF8.GetString($bytes), [Text.Encoding]::Unicode.GetString($bytes),
    [Text.Encoding]::Unicode.GetString($bytes, 1, $bytes.Length - 1)) {
    if ($text -match '(?i)[a-z]:[\\/]+users[\\/]' -or $text.IndexOf($sourceRoot, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
        throw 'The program contains a path of the PC that built it.'
    }
}
[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($archive))
if (Test-Path -LiteralPath $archive) { throw 'The output archive already exists. Choose a new path.' }

$zip = [IO.Compression.ZipFile]::Open($archive, [IO.Compression.ZipArchiveMode]::Create)
try {
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $executable.FullName, 'Luardex.exe')
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $PSScriptRoot 'Portable-Start.txt'), 'START-HERE.txt')
} finally {
    $zip.Dispose()
}
$checksums = foreach ($file in $archive, $executable.FullName) {
    $hash = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $([IO.Path]::GetFileName($file))"
}
$checksums | Set-Content -LiteralPath ($archive + '.sha256') -Encoding ascii
Get-Item -LiteralPath $archive, ($archive + '.sha256')
