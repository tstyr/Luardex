# Makes an ECDSA P-256 key pair for signing update manifests. The private half goes into the file
# you name, which must be outside this repository; only the public half is printed.
# docs/distribution.md says where each half belongs.
param(
    [Parameter(Mandatory)][string]$PrivateKeyPath,
    [Parameter(Mandatory)][ValidatePattern('^[a-z0-9][a-z0-9.-]{0,31}$')][string]$KeyId
)
$ErrorActionPreference = 'Stop'

$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($PrivateKeyPath)
$repository = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..')).TrimEnd('\') + '\'
if ($path.StartsWith($repository, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Keep the private key outside the repository.'
}
if (Test-Path -LiteralPath $path) { throw 'The private key file already exists. Choose a new path.' }

$options = New-Object Security.Cryptography.CngKeyCreationParameters
$options.ExportPolicy = [Security.Cryptography.CngExportPolicies]::AllowPlaintextExport
# A real null name keeps the key in memory only. $null would be passed as an empty name, which is stored.
$key = [Security.Cryptography.CngKey]::Create([Security.Cryptography.CngAlgorithm]::ECDsaP256, [NullString]::Value, $options)
try {
    $private = $key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob)
    [IO.File]::WriteAllText($path, [Convert]::ToBase64String($private), [Text.Encoding]::ASCII)
    [Array]::Clear($private, 0, $private.Length)
    # The public blob is an 8 byte header, then X and Y.
    $public = $key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
    $point = New-Object byte[] 64
    [Array]::Copy($public, 8, $point, 0, 64)
} finally {
    $key.Dispose()
}
$bytes = { param($from) ($point[$from..($from + 31)] | ForEach-Object { '0x{0:x2}' -f $_ }) -join ', ' }
"Private key written to the file you named. Do not commit, log or attach it."
"Key id:     $KeyId"
"Public key: $([Convert]::ToBase64String($point))"
"For src/update/trusted_keys.h (set the generation one above the newest existing key):"
"    {L`"$KeyId`", 1, {$(& $bytes 0)}, {$(& $bytes 32)}},"
