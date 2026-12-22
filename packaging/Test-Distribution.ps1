# Checks a directory made by Build-Distribution.ps1: the checksums, and that an update manifest signed
# with a throwaway key by Sign-UpdateManifest.ps1 is accepted as a client would accept it, while a
# changed manifest, package or key is not. With -Installer it also installs into a temporary folder
# with the development profile, starts the launcher and uninstalls again.
param(
    [Parameter(Mandatory)][string]$Distribution,
    [string]$BuildDirectory,
    [switch]$Installer
)
$ErrorActionPreference = 'Stop'
# Windows PowerShell leaves $PSScriptRoot empty in the defaults of a script with mandatory parameters.
if (!$BuildDirectory) { $BuildDirectory = Join-Path $PSScriptRoot '..\work\ninja' }

$files = (Resolve-Path -LiteralPath $Distribution).Path
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$tool = Join-Path $build 'src\update\Release\LuardexPackageTool.exe'
function Get-Hash($path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }

foreach ($line in Get-Content -LiteralPath (Join-Path $files 'SHA256SUMS')) {
    $hash, $name = $line -split '  ', 2
    if ((Get-Hash (Join-Path $files $name)) -ne $hash) { throw "Checksum of $name does not match." }
}
$package = Get-ChildItem -LiteralPath $files -Filter '*-win-x64-update.zip' | Select-Object -First 1
if ($package.Name -notmatch '^Luardex-(.+)-win-x64-update\.zip$') { throw 'No update package.' }
$version = $Matches[1]

$work = Join-Path ([IO.Path]::GetTempPath()) ('luardex-release-test-' + [guid]::NewGuid())
[void][IO.Directory]::CreateDirectory($work)
try {
    # A real null name keeps a key in memory only. $null would be passed as an empty name, which is stored.
    function New-TestKey {
        $options = New-Object Security.Cryptography.CngKeyCreationParameters
        $options.ExportPolicy = [Security.Cryptography.CngExportPolicies]::AllowPlaintextExport
        $key = [Security.Cryptography.CngKey]::Create([Security.Cryptography.CngAlgorithm]::ECDsaP256, [NullString]::Value, $options)
        $public = $key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
        if (!$key.IsEphemeral) { $key.Delete(); throw 'The test key was stored instead of kept in memory.' }
        $point = New-Object byte[] 64
        [Array]::Copy($public, 8, $point, 0, 64)
        @{ Private = [Convert]::ToBase64String($key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob))
           Public = [Convert]::ToBase64String($point) }
        $key.Dispose()
    }
    $key = New-TestKey
    $other = New-TestKey
    $publicFile = Join-Path $work 'public.b64'
    $otherFile = Join-Path $work 'other.b64'
    [IO.File]::WriteAllText($publicFile, $key.Public)
    [IO.File]::WriteAllText($otherFile, $other.Public)

    # The package holds these two files; the manifest lists them from the same build.
    $app = Join-Path $build 'Release\Luardex.exe'
    $updater = Join-Path $build 'src\update\Release\LuardexUpdater.exe'
    $manifest = Join-Path $work 'luardex-update-win-x64.json'
    $signature = $manifest + '.sig'
    $prefix = 'https://github.com/tstyr/Luardex/releases/download/'
    $channel = if ($version.Contains('-')) { 'preview' } else { 'stable' }
    $now = [DateTimeOffset]::UtcNow
    & $tool manifest $manifest $package.FullName "${prefix}v$version/$($package.Name)" $version $channel 'ci-test' `
        $now.ToUnixTimeSeconds() $now.ToString("yyyy-MM-ddTHH:mm:ssZ") $now.AddDays(30).ToString("yyyy-MM-ddTHH:mm:ssZ") `
        "Luardex.exe=$app" "LuardexUpdater.exe=$updater"
    if ($LASTEXITCODE -ne 0) { throw 'Could not write the manifest.' }

    $env:LUARDEX_TEST_SIGNING_KEY = $key.Private
    try {
        & (Join-Path $PSScriptRoot 'Sign-UpdateManifest.ps1') -Manifest $manifest -KeyId 'ci-test' -Output $signature `
            -KeyVariable 'LUARDEX_TEST_SIGNING_KEY'
    } finally {
        Remove-Item Env:\LUARDEX_TEST_SIGNING_KEY
    }

    function Test-Accepted($manifestPath, $packagePath, $publicPath) {
        # The tool reports refusals on stderr, which must not stop this script.
        $ErrorActionPreference = 'Continue'
        & $tool verify $manifestPath $signature $packagePath $publicPath 'ci-test' $prefix 2>&1 | Out-Null
        return $LASTEXITCODE -eq 0
    }
    if (!(Test-Accepted $manifest $package.FullName $publicFile)) { throw 'A correctly signed release was refused.' }
    if (Test-Accepted $manifest $package.FullName $otherFile) { throw 'Accepted with the wrong key.' }
    $changed = Join-Path $work 'changed.json'
    [IO.File]::WriteAllBytes($changed, [IO.File]::ReadAllBytes($manifest) + [byte]32)
    if (Test-Accepted $changed $package.FullName $publicFile) { throw 'Accepted a changed manifest.' }
    $damaged = Join-Path $work 'damaged.zip'
    $bytes = [IO.File]::ReadAllBytes($package.FullName)
    $bytes[[int]($bytes.Length / 2)] = $bytes[[int]($bytes.Length / 2)] -bxor 1
    [IO.File]::WriteAllBytes($damaged, $bytes)
    if (Test-Accepted $manifest $damaged $publicFile) { throw 'Accepted a damaged package.' }
    "Signed update of $version verified; wrong key, changed manifest and damaged package refused."

    if ($Installer) {
        # The launcher asks a running development instance to exit, and a second development install would
        # take over the registration of an existing one. Refuse instead of touching either.
        if (Get-Process -Name Luardex -ErrorAction SilentlyContinue) { throw 'Close Luardex before the installer check.' }
        $uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Luardex Dev'
        $runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
        $links = 'Programs', 'Desktop' | ForEach-Object { Join-Path ([Environment]::GetFolderPath($_)) 'Luardex Dev.lnk' }
        function Get-Autostart { (Get-ItemProperty -LiteralPath $runKey -ErrorAction SilentlyContinue).'Luardex Dev' }
        if ((Test-Path -LiteralPath $uninstallKey) -or (Get-Autostart) -or ($links | Where-Object { Test-Path -LiteralPath $_ })) {
            throw 'A development install is already registered. Uninstall it before the installer check.'
        }
        $setup = Join-Path $files "Luardex-$version-setup-x64.exe"
        $root = Join-Path $work 'installed'
        function Invoke-Program($program, $arguments) {
            $process = Start-Process -FilePath $program -ArgumentList $arguments -PassThru
            if (!$process.WaitForExit(60000)) { $process.Kill(); throw "$program $arguments did not finish." }
            return $process.ExitCode
        }
        $code = Invoke-Program $setup "--dev-profile --silent --start-menu --desktop-shortcut --autostart --dir `"$root`""
        if ($code -ne 0) { throw "Install failed with $code." }
        foreach ($name in 'Luardex.exe', 'LuardexSetup.exe', 'install.state', "versions\$version\Luardex.exe",
                "versions\$version\LuardexUpdater.exe") {
            if (!(Test-Path -LiteralPath (Join-Path $root $name))) { throw "Not installed: $name" }
        }
        try {
            # What Windows is told: the entry among the apps, the automatic start and the two shortcuts. The
            # installer records long names, while the temporary folder may be given by its 8.3 form.
            $entry = Get-ItemProperty -LiteralPath $uninstallKey
            $folders = New-Object -ComObject Scripting.FileSystemObject
            $installed = $entry.InstallLocation
            if ($folders.GetFolder($installed).ShortPath -ne $folders.GetFolder($root).ShortPath) {
                throw "Registered another directory: $installed"
            }
            if ($entry.DisplayVersion -ne $version -or
                    $entry.UninstallString -ne "`"$installed\LuardexSetup.exe`" --dev-profile --uninstall") {
                throw 'The entry among the apps is wrong.'
            }
            if ((Get-Autostart) -ne "`"$installed\Luardex.exe`" --dev-profile") { throw 'The automatic start is wrong.' }
            $shell = New-Object -ComObject WScript.Shell
            foreach ($link in $links) {
                if (!(Test-Path -LiteralPath $link)) { throw "Missing shortcut: $link" }
                $shortcut = $shell.CreateShortcut($link)
                if ($shortcut.TargetPath -ne "$installed\Luardex.exe" -or $shortcut.Arguments -ne '--dev-profile') {
                    throw "Wrong shortcut: $link"
                }
            }
            # No instance runs, so the started application has nothing to close and reports success.
            $code = Invoke-Program (Join-Path $root 'Luardex.exe') '--dev-profile --exit'
            if ($code -ne 0) { throw "The installed launcher returned $code." }
        } finally {
            $code = Invoke-Program (Join-Path $root 'LuardexSetup.exe') '--dev-profile --uninstall --silent'
        }
        if ($code -ne 0) { throw "Uninstall failed with $code." }
        if (Test-Path -LiteralPath $root) { throw 'The installation directory is still there.' }
        if ((Test-Path -LiteralPath $uninstallKey) -or (Get-Autostart) -or ($links | Where-Object { Test-Path -LiteralPath $_ })) {
            throw 'Registry entries or shortcuts were left behind.'
        }
        "Installed, registered, started and uninstalled $version."
    }
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
exit 0 # The refused checks above leave a nonzero $LASTEXITCODE behind.
