# Signs the bytes of an update manifest as they are and writes the signature file. The private key is
# read from the environment (base64 of a CNG EccPrivateBlob), never from the command line, so that it
# does not appear in process lists or logs.
param(
    [Parameter(Mandatory)][string]$Manifest,
    [Parameter(Mandatory)][ValidatePattern('^[a-z0-9][a-z0-9.-]{0,31}$')][string]$KeyId,
    [Parameter(Mandatory)][string]$Output,
    [string]$KeyVariable = 'LUARDEX_UPDATE_SIGNING_KEY'
)
$ErrorActionPreference = 'Stop'

$encoded = [Environment]::GetEnvironmentVariable($KeyVariable)
if ([string]::IsNullOrWhiteSpace($encoded)) { throw "No signing key in the environment variable $KeyVariable." }
$bytes = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Manifest).Path)
$target = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)

$private = [Convert]::FromBase64String($encoded.Trim())
$key = [Security.Cryptography.CngKey]::Import($private, [Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob)
[Array]::Clear($private, 0, $private.Length)
try {
    $signer = New-Object Security.Cryptography.ECDsaCng($key)
    try {
        # CNG writes r and s side by side, 32 bytes each, which is what the updater reads.
        $signature = $signer.SignData($bytes, [Security.Cryptography.HashAlgorithmName]::SHA256)
    } finally {
        $signer.Dispose()
    }
} finally {
    $key.Dispose()
}
if ($signature.Length -ne 64) { throw 'Unexpected signature length.' }
$json = '{"signatures":[{"keyId":"' + $KeyId + '","algorithm":"ecdsa-p256-sha256","signature":"' +
    [Convert]::ToBase64String($signature) + '"}]}'
[IO.File]::WriteAllText($target, $json, [Text.Encoding]::ASCII)
