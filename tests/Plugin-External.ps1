param(
    [Parameter(Mandatory)][string]$Sdk,
    [Parameter(Mandatory)][string]$Template,
    [Parameter(Mandatory)][string]$Tool,
    [Parameter(Mandatory)][string]$Report
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$Sdk = (Resolve-Path -LiteralPath $Sdk).Path
$Template = (Resolve-Path -LiteralPath $Template).Path
$Tool = (Resolve-Path -LiteralPath $Tool).Path
$scratch = Join-Path ([IO.Path]::GetTempPath()) ('Luardex 外部 プラグイン ' + [guid]::NewGuid())
$source = Join-Path $scratch 'ソース 例'
$build = Join-Path $scratch 'ビルド 例'
$dist = Join-Path $scratch '配置 例'

function Assert-Exit([int]$Expected, [int]$Actual) {
    if ($Actual -ne $Expected) { throw "Expected exit code $Expected, received $Actual." }
}

function Test-Plugin([int]$Expected, [string[]]$Arguments, [string]$Sample) {
    $output = & $Tool @Arguments --json
    $actual = $LASTEXITCODE
    # Include only the operation and short identifiers. Paths, drawn content and logs stay out of CI.
    $context = "LuardexPluginTool $($Arguments[0])"
    if ($Sample -cmatch '^[a-z0-9-]+$') { $context += " sample=$Sample" }
    try { $document = $output | ConvertFrom-Json -ErrorAction Stop }
    catch { throw "$context returned invalid JSON (exit $actual)." }
    if ($actual -ne $Expected) {
        foreach ($field in 'phase', 'code') {
            if ($document.$field -is [string] -and $document.$field -cmatch '^[a-zA-Z0-9_-]{1,48}$') {
                $context += " $field=$($document.$field)"
            }
        }
        throw "$context expected exit code $Expected, received $actual."
    }
    if ($document.exitCode -ne $Expected -or $document.ok -ne ($Expected -eq 0)) {
        throw "$context structured result disagrees with the process exit code."
    }
    $document
}

try {
    New-Item -ItemType Directory -Path $scratch | Out-Null
    Copy-Item -LiteralPath $Template -Destination $source -Recurse
    & cmake -S $source -B $build -G 'Visual Studio 17 2022' -A x64 "-DLUARDEX_SDK=$Sdk" "-DLUARDEX_TOOL=$Tool"
    Assert-Exit 0 $LASTEXITCODE
    & cmake --build $build --config Release
    Assert-Exit 0 $LASTEXITCODE
    # What an author runs: the smoke run and test.json, both through the CMake helper of the SDK.
    & ctest --test-dir $build -C Release --no-tests=error --output-on-failure
    Assert-Exit 0 $LASTEXITCODE
    & cmake --install $build --config Release --prefix $dist
    Assert-Exit 0 $LASTEXITCODE

    $validate = Test-Plugin 0 @('validate', '--plugin-dir', $dist)
    if ($validate.steps.Count -ne 1 -or $validate.phase -ne 'validate') { throw 'Unexpected validation phases.' }
    $smoke = Test-Plugin 0 @('smoke', '--plugin-dir', $dist, '--action', 'greet', '--expect-change')
    if (($smoke.steps.phase -join ',') -ne 'validate,initialize,settings,theme,render,action,invalidate,render_after_action,shutdown') {
        throw 'The hello smoke did not exercise every required phase.'
    }

    $invalid = Join-Path $scratch 'static only'
    Copy-Item -LiteralPath $dist -Destination $invalid -Recurse
    'not an executable' | Set-Content -LiteralPath (Join-Path $invalid 'LuardexTopbarPlugin.exe')
    $staticOnly = Test-Plugin 0 @('validate', '--plugin-dir', $invalid)
    $invalidExecutable = Test-Plugin 4 @('smoke', '--plugin-dir', $invalid)
    if ($invalidExecutable.code -ne 'launch') { throw 'Invalid executable was not diagnosed at launch.' }

    # A new plugin from each template, with an id, a name and a program of its own. One of them is built and run.
    $created = [ordered]@{}
    foreach ($kind in 'cpp-topbar', 'cpp-panel', 'cpp-widgets', 'cpp-search') {
        $made = Join-Path $scratch "新規 $kind"
        $created[$kind] = Test-Plugin 0 @('new', '--template', $kind, '--out', $made, '--id', 'io.github.example.my-clock',
            '--name', 'わたしの時計', '--sdk', $Sdk)
        $manifest = Get-Content -LiteralPath (Join-Path $made 'plugin.json') -Raw -Encoding utf8 | ConvertFrom-Json
        if ($manifest.id -ne 'io.github.example.my-clock' -or $manifest.entry -ne 'MyClock.exe') {
            throw 'The new plugin kept the names of its template.'
        }
    }
    $taken = Test-Plugin 3 @('new', '--template', 'cpp-topbar', '--out', (Join-Path $scratch '新規 cpp-panel'), '--id', 'a.b', '--sdk', $Sdk)
    $newBuild = Join-Path $scratch '新規のビルド 例'
    & cmake -S (Join-Path $scratch '新規 cpp-widgets') -B $newBuild -G 'Visual Studio 17 2022' -A x64 "-DLUARDEX_SDK=$Sdk" "-DLUARDEX_TOOL=$Tool"
    Assert-Exit 0 $LASTEXITCODE
    & cmake --build $newBuild --config Release
    Assert-Exit 0 $LASTEXITCODE
    & ctest --test-dir $newBuild -C Release --no-tests=error --output-on-failure
    Assert-Exit 0 $LASTEXITCODE

    $newPackage = Test-Plugin 0 @('pack', '--plugin-dir', (Join-Path $newBuild 'MyClock/Release'), '--out', (Join-Path $scratch '新規 例.luardex-plugin'))

    # A script that does not hold ends with 4 and shows what was drawn; one that cannot be read ends with 3.
    $script = Join-Path $scratch 'スクリプト 例.json'
    '{"steps":[{"do":"topbar","contains":"Good bye"}]}' | Set-Content -LiteralPath $script -Encoding utf8
    $mismatch = Test-Plugin 4 @('test', '--plugin-dir', $dist, '--script', $script)
    if ($mismatch.code -ne 'mismatch' -or $mismatch.steps[-1].drawn -notmatch 'Hello') { throw 'The mismatch did not show the drawing.' }
    '{"steps":[{"do":"look"}]}' | Set-Content -LiteralPath $script -Encoding utf8
    $unreadable = Test-Plugin 3 @('test', '--plugin-dir', $dist, '--script', $script)

    # The author's package: made from the installed folder and read back.
    $package = Join-Path $scratch 'パッケージ 例.luardex-plugin'
    $packed = Test-Plugin 0 @('pack', '--plugin-dir', $dist, '--out', $package)
    $inspected = Test-Plugin 0 @('inspect', '--package', $package)
    if (($inspected.steps.phase -join ',') -ne 'inspect,sha256,declaration' -or
        $inspected.steps[1].message -ne (Get-FileHash -LiteralPath $package -Algorithm SHA256).Hash.ToLowerInvariant()) {
        throw 'The package was not read back as it was made.'
    }
    $broken = Join-Path $scratch 'broken.luardex-plugin'
    'not a package, only text that is long enough to have an end record' | Set-Content -LiteralPath $broken
    $refused = Test-Plugin 3 @('inspect', '--package', $broken)

    # The official samples, when the SDK carries them: built the way an author would and each one run.
    $sampleResults = [ordered]@{}
    $samples = Join-Path $Sdk 'samples'
    if (Test-Path -LiteralPath (Join-Path $samples 'CMakeLists.txt')) {
        $sampleBuild = Join-Path $scratch 'サンプルのビルド 例'
        $sampleDist = Join-Path $scratch 'サンプルの配置 例'
        & cmake -S $samples -B $sampleBuild -G 'Visual Studio 17 2022' -A x64
        Assert-Exit 0 $LASTEXITCODE
        & cmake --build $sampleBuild --config Release --parallel
        Assert-Exit 0 $LASTEXITCODE
        & cmake --install $sampleBuild --config Release --prefix $sampleDist
        Assert-Exit 0 $LASTEXITCODE
        $folders = @(Get-ChildItem -LiteralPath $sampleDist -Directory)
        if (!$folders) { throw 'The sample build installed nothing.' }
        foreach ($folder in $folders) {
            $sampleResults[$folder.Name] = Test-Plugin 0 @('smoke', '--plugin-dir', $folder.FullName) -Sample $folder.Name
        }
    }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent ([IO.Path]::GetFullPath($Report))) | Out-Null
    [ordered]@{
        japaneseAndSpacePaths = $true
        validate = $validate
        smoke = $smoke
        staticOnly = $staticOnly
        invalidExecutable = $invalidExecutable
        created = $created
        createdPackage = $newPackage
        scripts = @($taken, $mismatch, $unreadable)
        samples = $sampleResults
        package = @($packed, $inspected, $refused)
    } | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $Report -Encoding utf8
} finally {
    $expectedRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\') + '\'
    $resolved = [IO.Path]::GetFullPath($scratch)
    if ($resolved.StartsWith($expectedRoot, [StringComparison]::OrdinalIgnoreCase) -and
        (Split-Path -Leaf $resolved).StartsWith('Luardex 外部 プラグイン ') -and (Test-Path -LiteralPath $resolved)) {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}

# The last native call was an intentionally failing smoke test.
exit 0
