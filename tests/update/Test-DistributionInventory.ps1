# Synthetic Build-Distribution.ps1 output. No executables are built or run.
$ErrorActionPreference = 'Stop'
$verify = Join-Path $PSScriptRoot '../../packaging/Test-DistributionInventory.ps1'
$root = Join-Path ([IO.Path]::GetTempPath()) ('Luardex inventory ' + [guid]::NewGuid())
$version = '0.1.0-alpha.8'
$required = @("Luardex-$version-setup-x64.exe", "Luardex-$version-updater-x64.exe",
    "Luardex-$version-win-x64.zip", "Luardex-$version-win-x64-update.zip")
$sdk = 'Luardex-plugin-sdk-win-x64.zip'
$report = "Luardex-$version-test-report.xml"

function Get-Hash($path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }

function Test-Case([string]$Name, [string[]]$Files = $required, [scriptblock]$EditBill = {},
        [scriptblock]$EditFiles = {}, [switch]$Accept) {
    $folder = Join-Path $root $Name
    [void][IO.Directory]::CreateDirectory($folder)
    $components = foreach ($file in $Files) {
        $path = Join-Path $folder $file
        [IO.File]::WriteAllText($path, $file)
        @{ type = 'file'; name = $file; version = $version
            hashes = @(@{ alg = 'SHA-256'; content = Get-Hash $path }) }
    }
    $bill = @{ bomFormat = 'CycloneDX'; metadata = @{ component = @{ name = 'Luardex'; version = $version } }
        components = $components }
    # Recompute the SBOM checksum after editing it, to exercise the independent component check.
    & $EditBill $bill
    $sbom = Join-Path $folder "Luardex-$version-sbom.cdx.json"
    [IO.File]::WriteAllText($sbom, ($bill | ConvertTo-Json -Depth 8))
    $sums = Join-Path $folder 'SHA256SUMS'
    $lines = Get-ChildItem -LiteralPath $folder | ForEach-Object { "$(Get-Hash $_.FullName)  $($_.Name)" }
    [IO.File]::WriteAllLines($sums, [string[]]$lines)
    & $EditFiles $sums $folder

    try { $actual = & $verify -Distribution $folder }
    catch {
        if ($Accept) { throw }
        return
    }
    if (!$Accept) { throw "Accepted an invalid distribution: $Name" }
    if (![object]::Equals($actual, $version)) { throw "Wrong version returned for $Name" }
}

# CTest can pass PowerShell 7's module path to Windows PowerShell. Use this shell's own
# Get-FileHash, as in tests/Plugin-Author.ps1, and leave the caller's environment intact.
$originalModules = $env:PSModulePath
try {
    $env:PSModulePath = Join-Path $PSHOME 'Modules'
    Test-Case 'minimum' -Accept
    Test-Case 'sdk' -Files ($required + $sdk) -Accept
    Test-Case 'report' -Files ($required + $report) -Accept
    Test-Case 'both' -Files ($required + $sdk + $report) -Accept
    Test-Case 'missing setup' -Files $required[1..3]
    Test-Case 'unexpected file' -Files ($required + 'extra.txt')
    Test-Case 'wrong case' -Files ($required[1..3] + $required[0].ToLowerInvariant())
    Test-Case 'empty checksums' -EditFiles { [IO.File]::WriteAllText($args[0], '') }
    Test-Case 'missing checksum' -EditFiles { [IO.File]::WriteAllLines($args[0], [string[]]$lines[1..4]) }
    Test-Case 'duplicate checksum' -EditFiles { [IO.File]::AppendAllText($args[0], $lines[0]) }
    Test-Case 'changed payload' -EditFiles { [IO.File]::AppendAllText((Join-Path $args[1] $required[0]), 'changed') }
    Test-Case 'missing component' -EditBill { $args[0].components = $components[1..3] }
    Test-Case 'duplicate component' -EditBill { $args[0].components += $components[0] }
    Test-Case 'wrong name' -EditBill { $args[0].components[0].name = '../setup.exe' }
    Test-Case 'wrong algorithm' -EditBill { $args[0].components[0].hashes[0].alg = 'SHA-1' }
    Test-Case 'array digest' -EditBill { $args[0].components[0].hashes[0].content = @() }
    Test-Case 'wrong digest' -EditBill { $args[0].components[0].hashes[0].content = '0' * 64 }

    # The portable archive of a tree whose program is where the build puts it: no path of it has to be given.
    # Run as a file, which is where Windows PowerShell leaves $PSScriptRoot empty in the defaults.
    $tree = Join-Path $root 'tree'
    $packaging = Join-Path $tree 'packaging'
    $built = Join-Path $tree 'work/ninja/Release'
    [void][IO.Directory]::CreateDirectory($packaging)
    [void][IO.Directory]::CreateDirectory($built)
    foreach ($name in 'Build-Portable.ps1', 'Portable-Start.txt') {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot "../../packaging/$name") -Destination $packaging
    }
    [IO.File]::WriteAllText((Join-Path $built 'Luardex.exe'), 'program')
    $archive = Join-Path $root 'portable.zip'
    & (Get-Process -Id $PID).Path -NoProfile -ExecutionPolicy Bypass -File (Join-Path $packaging 'Build-Portable.ps1') `
        -Output $archive | Out-Null
    if ($LASTEXITCODE -or !(Test-Path -LiteralPath $archive -PathType Leaf)) { throw 'The portable archive was not made.' }
    'Distribution inventory checks passed.'
} finally {
    $env:PSModulePath = $originalModules
    if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force }
}
