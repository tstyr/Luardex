# Verify the output of Build-Distribution.ps1 before the release manifest and signature are added.
# Return the version for Test-Distribution.ps1. No Windows tools or signing keys are needed here.
param([Parameter(Mandatory)][string]$Distribution)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3.0

# Only read paths enumerated in this directory. Neither inventory supplies a path to open.
$paths = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
foreach ($item in Get-ChildItem -LiteralPath $Distribution -Force) {
    if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Expected only regular files in the distribution.'
    }
    $paths.Add($item.Name, $item.FullName)
}
$packages = @($paths.Keys | Where-Object { $_ -clike '*-win-x64-update.zip' })
if ($packages.Count -ne 1 -or $packages[0] -cnotmatch '\ALuardex-([0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?)-win-x64-update\.zip\z') {
    throw 'Expected one versioned Luardex update package.'
}
$version = $Matches[1]
$sbom = "Luardex-$version-sbom.cdx.json"
$expected = @("Luardex-$version-setup-x64.exe", "Luardex-$version-updater-x64.exe",
    "Luardex-$version-win-x64.zip", $packages[0], $sbom)
foreach ($optional in 'Luardex-plugin-sdk-win-x64.zip', "Luardex-$version-test-report.xml") {
    if ($paths.ContainsKey($optional)) { $expected += $optional }
}

# Consume each expected line once. The SBOM has a checksum but does not list itself.
$lines = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
$hashes = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
foreach ($name in $expected) {
    if (!$paths.ContainsKey($name)) { throw "Missing distribution file: $name" }
    $hash = (Get-FileHash -LiteralPath $paths[$name] -Algorithm SHA256).Hash.ToLowerInvariant()
    [void]$lines.Add("$hash  $name")
    if ($name -cne $sbom) { $hashes.Add($name, $hash) }
}
if (!$paths.ContainsKey('SHA256SUMS') -or $paths.Count -ne $expected.Count + 1) {
    throw 'Missing SHA256SUMS or unexpected files in the distribution.'
}
$number = 0
foreach ($line in Get-Content -LiteralPath $paths['SHA256SUMS']) {
    ++$number
    if (!$lines.Remove($line)) { throw "Incorrect or duplicate entry in SHA256SUMS at line $number." }
}
if ($lines.Count) { throw 'SHA256SUMS does not cover all distribution files.' }

$bill = Get-Content -LiteralPath $paths[$sbom] -Raw -Encoding UTF8 | ConvertFrom-Json
# Use exact equality for JSON fields. PowerShell comparison operators filter arrays, so [] -cne 'x' is falsey.
if (![object]::Equals($bill.bomFormat, 'CycloneDX') -or ![object]::Equals($bill.metadata.component.name, 'Luardex') -or
    ![object]::Equals($bill.metadata.component.version, $version) -or $bill.components -isnot [array]) {
    throw 'Expected a CycloneDX inventory for this version of Luardex.'
}
foreach ($file in $bill.components) {
    if ($file.name -isnot [string] -or !$hashes.ContainsKey($file.name)) {
        throw 'Unexpected or duplicate file in the SBOM.'
    }
    if (![object]::Equals($file.type, 'file') -or ![object]::Equals($file.version, $version) -or
        $file.hashes -isnot [array] -or $file.hashes.Count -ne 1 -or
        ![object]::Equals($file.hashes[0].alg, 'SHA-256') -or
        ![object]::Equals($file.hashes[0].content, $hashes[$file.name])) {
        throw "Incorrect SBOM entry for $($file.name)."
    }
    [void]$hashes.Remove($file.name)
}
if ($hashes.Count) { throw 'The SBOM does not cover all distribution files.' }
$version
