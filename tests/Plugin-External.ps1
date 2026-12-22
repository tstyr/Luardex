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

function Test-Plugin([int]$Expected, [string[]]$Arguments) {
    $output = & $Tool @Arguments --json
    Assert-Exit $Expected $LASTEXITCODE
    $document = $output | ConvertFrom-Json
    if ($document.exitCode -ne $Expected -or $document.ok -ne ($Expected -eq 0)) {
        throw 'Structured result disagrees with the process exit code.'
    }
    $document
}

try {
    New-Item -ItemType Directory -Path $scratch | Out-Null
    Copy-Item -LiteralPath $Template -Destination $source -Recurse
    & cmake -S $source -B $build -G 'Visual Studio 17 2022' -A x64 "-DLUARDEX_SDK=$Sdk"
    Assert-Exit 0 $LASTEXITCODE
    & cmake --build $build --config Release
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
            $sampleResults[$folder.Name] = Test-Plugin 0 @('smoke', '--plugin-dir', $folder.FullName)
        }
    }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent ([IO.Path]::GetFullPath($Report))) | Out-Null
    [ordered]@{
        japaneseAndSpacePaths = $true
        validate = $validate
        smoke = $smoke
        staticOnly = $staticOnly
        invalidExecutable = $invalidExecutable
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
