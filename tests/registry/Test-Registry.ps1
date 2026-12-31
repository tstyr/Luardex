# Checks Build-Registry.ps1, the rules of the page and, given a build, Build-PluginPackages.ps1. It runs the scripts
# in the same PowerShell that runs it, so that both editions can be tried. Nothing goes to the network.
# ASCII only: Windows PowerShell reads a script without a byte order mark in the code page of the system.
param(
    [Parameter(Mandatory)][string]$Work,
    # work/ninja of a finished build and its configuration; without them the packaging is not tried.
    [string]$BuildDirectory,
    [string]$Configuration = 'Release'
)
$ErrorActionPreference = 'Stop'

$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$realBuilder = Join-Path $repo 'registry/Build-Registry.ps1'
$valid = Join-Path $PSScriptRoot 'valid'
$shell = (Get-Process -Id $PID).Path
$utf8 = New-Object Text.UTF8Encoding($false, $true)
. (Join-Path $repo 'registry/Registry.Common.ps1')

$script:failures = 0
function Check([bool]$Ok, [string]$What) {
    if (!$Ok) { $script:failures++; Write-Output "FAILED: $What" }
}
function Invoke-Script([string]$Script, [string[]]$Arguments) {
    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $output = & $shell -NoProfile -ExecutionPolicy Bypass -File $Script @Arguments 2>&1 | Out-String
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $previous }
    return @{ code = $code; output = $output }
}
# The builder in this process, which is much faster than a new one for each spoilt entry. Its exit ends only it.
function Invoke-Builder([hashtable]$Parameters) {
    $global:LASTEXITCODE = -1
    $output = & $builder @Parameters | Out-String
    return @{ code = $LASTEXITCODE; output = $output }
}
function New-Folder([string]$Name) {
    $path = Join-Path $Work $Name
    if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Recurse -Force }
    [IO.Directory]::CreateDirectory($path) | Out-Null
    return $path
}
function Build([string]$Source, [string]$Output, [string[]]$More = @()) {
    return Invoke-Script $builder (@('-Source', $Source, '-Output', $Output, '-Sequence', '100',
        '-GeneratedAt', '2026-04-01T00:00:00Z') + $More)
}
[IO.Directory]::CreateDirectory($Work) | Out-Null
$Work = (Resolve-Path -LiteralPath $Work).Path

# The rule for names and descriptions, on the file the application's test reads (tests/PluginTextScenario.cpp).
$textCases = @((Read-JsonFile (Join-Path $PSScriptRoot 'text-cases.json'))['cases'])
Check ($textCases.Count -gt 150) 'the text cases were not read'
foreach ($case in $textCases) {
    $text = [string]$case['text']
    Check ((Test-Printable $text) -eq $case['printable']) "printable differs: $($case['why'])"
    if ($case['printable']) { Check ((Test-Blank $text) -eq $case['blank']) "blank differs: $($case['why'])" }
}

# The builder reads the revoked keys next to it. The cases run a copy that has a list of its own, so that a key
# revoked for real does not change what the examples build.
$copy = New-Folder 'copy'
Copy-Item -LiteralPath (Join-Path $repo 'registry/Build-Registry.ps1'), (Join-Path $repo 'registry/Registry.Common.ps1') `
    -Destination $copy
Copy-Item -LiteralPath (Join-Path $repo 'registry/schemas') -Destination $copy -Recurse
$builder = Join-Path $copy 'Build-Registry.ps1'
$revokedFile = Join-Path $copy 'revoked-keys.txt'
function Set-Revoked([string[]]$Lines) { [IO.File]::WriteAllLines($revokedFile, $Lines, $utf8) }
Set-Revoked '# none'

# The entries of the repository have to pass at all times.
$run = Invoke-Script $realBuilder @('-CheckOnly')
Check ($run.code -eq 0) "registry/plugins does not pass: $($run.output)"

# The same input gives the same bytes, and they are the ones the application's test reads.
$out = New-Folder 'out'
$run = Build $valid (Join-Path $out 'index.json')
Check ($run.code -eq 0) "the example entries do not build: $($run.output)"
Check ((Get-Sha256 (Join-Path $out 'index.json')) -eq (Get-Sha256 (Join-Path $PSScriptRoot 'expected-index.json'))) `
    'index.json differs from tests/registry/expected-index.json'
# Line ends and a byte order mark in the sources make no difference.
$crlf = New-Folder 'crlf'
foreach ($file in Get-ChildItem -LiteralPath $valid) {
    $text = [IO.File]::ReadAllText($file.FullName, $utf8).Replace("`r`n", "`n").Replace("`n", "`r`n")
    [IO.File]::WriteAllText((Join-Path $crlf $file.Name), $text, (New-Object Text.UTF8Encoding($true)))
}
$run = Build $crlf (Join-Path $out 'crlf.json')
Check ($run.code -eq 0 -and (Get-Sha256 (Join-Path $out 'crlf.json')) -eq (Get-Sha256 (Join-Path $out 'index.json'))) `
    'line ends of the sources change the index'
# Without -GeneratedAt the time is the sequence; the revoked keys of the file are written without being asked for.
Set-Revoked '# two keys', '', 'registry-2027', '  registry-2028  '
$timedArguments = @('-Source', $valid, '-Output', (Join-Path $out 'timed.json'), '-Sequence', '1798761600')
foreach ($more in @(), @('-RevokedKeyIds', 'registry-2028,registry-2027')) {
    $run = Invoke-Script $builder ($timedArguments + $more)
    $timed = [IO.File]::ReadAllText((Join-Path $out 'timed.json'), $utf8)
    Check ($run.code -eq 0 -and $timed.Contains('"generatedAt":"2027-01-01T00:00:00Z"') -and
        $timed.Contains('"revokedKeyIds":["registry-2027","registry-2028"]')) 'generatedAt or revokedKeyIds is wrong'
}
foreach ($case in @('registry-2027', 'leaves out registry-2028'), @('', 'leaves out registry-2027'),
        @('registry-2027,registry-2028,registry-2029', 'registry-2029 is not in')) {
    $run = Invoke-Builder @{ Source = $valid; CheckOnly = $true; RevokedKeyIds = $case[0] }
    Check ($run.code -eq 1 -and $run.output.Contains($case[1])) "revoked keys given as '$($case[0])' passed"
}
foreach ($case in @(@('registry-2027', 'registry-2027'), 'named twice'), @(@('Bad Key'), 'is not a key id')) {
    Set-Revoked $case[0]
    $run = Invoke-Builder @{ Source = $valid; CheckOnly = $true }
    Check ($run.code -eq 1 -and $run.output.Contains($case[1])) "a wrong list of revoked keys passed: $($case[1])"
}
Remove-Item -LiteralPath $revokedFile
$run = Invoke-Builder @{ Source = $valid; CheckOnly = $true }
Check ($run.code -eq 1 -and $run.output.Contains('revoked-keys.txt: the file is missing')) 'a missing list passed'
Set-Revoked '# none'
$empty = New-Folder 'empty'
$run = Build $empty (Join-Path $out 'empty.json')
Check ($run.code -eq 0 -and [IO.File]::ReadAllText((Join-Path $out 'empty.json'), $utf8) -ceq
    ('{"registryVersion":1,"sequence":100,"generatedAt":"2026-04-01T00:00:00Z","plugins":[]}' + "`n")) `
    'an empty list is not built'
Check ((Invoke-Script $builder @('-Source', $valid, '-Output', (Join-Path $out 'x.json'))).code -ne 0) `
    'an index without a sequence was written'

# Each spoilt entry is refused with its file and the reason, and nothing is written.
$notes = [IO.File]::ReadAllText((Join-Path $valid 'io.github.example.notes.json'), $utf8)
$name = 'io.github.example.notes.json'
$digest = '3' * 64
$cases = @(
    @('"id": "io.github.example.notes"', '"id": "Notes"', 'id is not'),
    @('"id": "io.github.example.notes"', '"id": "io.github.example.other"', 'has to be named'),
    @('"name": "Synthetic Notes"', '"name": ""', 'name is empty'),
    @('"name": "Synthetic Notes"', '"name": "a\nb"', 'name has a control character'),
    @('"name": "Synthetic Notes"', '"name": "a\u202eb"', 'name has a control character'),
    @('"name": "Synthetic Notes"', '"name": "a\ud800b"', 'name has a control character'),
    @('"name": "Synthetic Notes"', ('"name": "' + ('x' * 65) + '"'), 'name is longer than 64'),
    @('"author": "Example Author",', '', 'author is missing'),
    @('"summary": "Synthetic data for tests. Not a real plugin."', ('"summary": "' + ('x' * 161) + '"'),
        'summary is longer than 160'),
    @('"description": "', ('"description": "' + ('x' * 1000)), 'description is longer than 1000'),
    @('"category": "productivity"', '"category": "games"', 'category is not one of'),
    @('"license": "Apache-2.0"', '"license": "Apache-2.0", "rating": 5', 'rating is not a known key'),
    @('"license": "Apache-2.0"', '"license": "Apache-2.0", "license": "MIT"', 'is written twice'),
    @('"license": "Apache-2.0"', '"license": "Apache-2.0", "tags": ["1","2","3","4","5","6","7","8","9"]',
        'tags has more than 8'),
    @('"license": "Apache-2.0"', '"license": "Apache-2.0", "tags": ["a", "a"]', 'tags repeats a'),
    @('"license": "Apache-2.0"', '"license": "Apache-2.0", "homepage": "http://example.com"', 'homepage is not'),
    @('"license": "Apache-2.0"', '"license": "Apache-2.0", "homepage": "https://a@example.com"', 'homepage is not'),
    @('"version": "0.1.0"', '"version": "0.1"', 'version is not three numbers'),
    @('["launcher:query"]', '["events:everything"]', 'unknown value events:everything'),
    @('["launcher:query"]', '"launcher:query"', 'permissions is not a list'),
    @('["search"]', '["desktop"]', 'unknown value desktop'),
    @('https://github.com/example/synthetic-notes', 'https://example.com/synthetic-notes', 'packageUrl is not'),
    @('"size": 1,', '"size": 0,', 'size is not'),
    @('"size": 1,', '"size": 67108865,', 'size is not'),
    @('"size": 1,', '"size": 1.5,', 'size is not'),
    @($digest, ('A' * 64), 'sha256 is not'),
    @($digest, ('3' * 63), 'sha256 is not'),
    @('2026-01-15T12:30:00Z', '2026-02-30T00:00:00Z', 'publishedAt is not'),
    @('2026-01-15T12:30:00Z', '2026-01-15 12:30', 'publishedAt is not'),
    @('"publishedAt": "2026-01-15T12:30:00Z"', ('"publishedAt": "2026-01-15T12:30:00Z"}, {"version": "0.2.0", ' +
        '"permissions": [], "contributes": [], "packageUrl": ' +
        '"https://github.com/a/b/releases/download/v1/c.luardex-plugin", "size": 1, "sha256": "' + $digest +
        '", "publishedAt": "2026-01-15T12:30:00Z"'), 'newest comes first'),
    @('"versions": [', '"versions": [], "other": [', 'versions is not a list'),
    @('{', '{,', 'io.github.example.notes.json:'),
    @('"category": "productivity",', '"category": "productivity", // no comments', 'the file is not JSON')
)
foreach ($case in $cases) {
    $folder = New-Folder 'case'
    $from = [string]$case[0]
    Check ($notes.Contains($from)) "the case '$from' does not apply"
    $at = $notes.IndexOf($from, [StringComparison]::Ordinal)
    $spoilt = $notes.Substring(0, $at) + $case[1] + $notes.Substring($at + $from.Length)
    [IO.File]::WriteAllText((Join-Path $folder $name), $spoilt, $utf8)
    $target = Join-Path $folder 'out/index.json'
    $run = Invoke-Builder @{ Source = $folder; Output = $target; Sequence = 100; GeneratedAt = '2026-04-01T00:00:00Z' }
    Check ($run.code -eq 1 -and $run.output.Contains($name) -and $run.output.Contains([string]$case[2]) -and
        !(Test-Path -LiteralPath $target)) "expected '$($case[2])', got exit $($run.code): $($run.output)"
}
# A key with a line end cannot forge a line of the output.
$folder = New-Folder 'forged'
[IO.File]::WriteAllText((Join-Path $folder $name), $notes.Replace('"license": "Apache-2.0"',
    '"license": "Apache-2.0", "x\r\n::warning::forged\u202e": 1'), $utf8)
$run = Invoke-Builder @{ Source = $folder; CheckOnly = $true }
Check ($run.code -eq 1 -and $run.output.Contains('x\u000d\u000a::warning::forged\u202e is not a known key') -and
    $run.output -cnotmatch '(?m)^::') "a key forged a line: $($run.output)"
# Characters that hide or reorder text, and half of a surrogate pair.
foreach ($escape in '\u061c', '\u200b', '\u200d', '\u200f', '\u2060', '\ufeff', '\ud800', '\udc00') {
    $folder = New-Folder 'case'
    [IO.File]::WriteAllText((Join-Path $folder $name), $notes.Replace('"license": "Apache-2.0"',
        '"license": "Apache' + $escape + '"'), $utf8)
    $run = Invoke-Builder @{ Source = $folder; CheckOnly = $true }
    Check ($run.code -eq 1 -and $run.output.Contains('license has a control character')) "$escape was taken"
}
# A joined emoji is part of a name; spaces alone are no name.
foreach ($case in @(@('Notes \ud83d\udc68\u200d\ud83d\udcbb', 0), @('  ', 1))) {
    $folder = New-Folder 'case'
    [IO.File]::WriteAllText((Join-Path $folder $name), $notes.Replace('"name": "Synthetic Notes"',
        '"name": "' + $case[0] + '"'), $utf8)
    $run = Invoke-Builder @{ Source = $folder; CheckOnly = $true }
    Check ($run.code -eq $case[1]) "the name $($case[0]) gave exit $($run.code): $($run.output)"
}
# Every problem of every file is listed at once; so is a file that does not belong there.
$folder = New-Folder 'several'
[IO.File]::WriteAllText((Join-Path $folder 'io.github.example.a.json'), '{}', $utf8)
[IO.File]::WriteAllText((Join-Path $folder 'io.github.example.b.json'), $notes, $utf8)
[IO.File]::WriteAllText((Join-Path $folder 'io.github.example.notes.json'), $notes, $utf8)
[IO.File]::WriteAllBytes((Join-Path $folder 'io.github.example.c.json'), [byte[]](0x7b, 0xff, 0x7d))
[IO.File]::WriteAllText((Join-Path $folder 'draft.txt'), 'x', $utf8)
$run = Invoke-Script $builder @('-Source', $folder, '-CheckOnly')
foreach ($expected in 'io.github.example.a.json: id is missing', 'io.github.example.a.json: versions',
    'io.github.example.b.json: the file of io.github.example.notes has to be named',
    'is also in another file', 'io.github.example.c.json: the file is not UTF-8', 'draft.txt: only') {
    Check ($run.code -eq 1 -and $run.output.Contains($expected)) "not listed: $expected in $($run.output)"
}

# The rule for package addresses, which the application checks with the same list.
$checked = 0
foreach ($line in [IO.File]::ReadAllLines((Join-Path $PSScriptRoot 'urls.txt'), $utf8)) {
    if (!$line -or $line.StartsWith('#')) { continue }
    Check ((Test-PackageUrl $line.Substring(3)) -eq $line.StartsWith('ok ')) "URL rule: $line"
    $checked++
}
Check ($checked -gt 20) 'the URL examples were not read'
# The schema holds the rule too, without the limit of length.
$form = (Read-JsonFile (Join-Path $repo 'registry/schemas/plugin.schema.json'))['$defs']['version']['properties']['packageUrl']['pattern']
Check ([bool]$form) 'the rule of the schema was not found'
foreach ($line in [IO.File]::ReadAllLines((Join-Path $PSScriptRoot 'urls.txt'), $utf8)) {
    if (!$line -or $line.StartsWith('#') -or $line.Length -gt 515) { continue }
    Check (($line.Substring(3) -cmatch $form) -eq $line.StartsWith('ok ')) "URL rule of the schema: $line"
}
# The addresses of homepages, which the application and the page check with the same list.
$checked = 0
foreach ($line in [IO.File]::ReadAllLines((Join-Path $PSScriptRoot 'homepages.txt'), $utf8)) {
    if (!$line -or $line.StartsWith('#')) { continue }
    Check ((Test-HomepageUrl $line.Substring(3)) -eq $line.StartsWith('ok ')) "homepage rule: $line"
    $checked++
}
Check ($checked -gt 20) 'the homepage examples were not read'

# The page. Text of the list goes in as text only, nothing is loaded from elsewhere, a link is made only for an
# address that passed, and it says what a listing is not. Comments are taken out first, so that a check that was
# commented out does not count.
$site = Join-Path $repo 'registry/site'
$page = [regex]::Replace([IO.File]::ReadAllText((Join-Path $site 'index.html'), $utf8), '(?s)<!--.*?-->', '')
$code = [regex]::Replace([IO.File]::ReadAllText((Join-Path $site 'app.js'), $utf8), '(?m)^\s*//.*$|(?s)/\*.*?\*/', '')
$style = [IO.File]::ReadAllText((Join-Path $site 'style.css'), $utf8)
$policy = [regex]::Matches($page, '<meta http-equiv="Content-Security-Policy" content="([^"]*)">')
Check ($policy.Count -eq 1 -and $policy[0].Groups[1].Value -ceq ("default-src 'none'; script-src 'self'; " +
    "style-src 'self'; connect-src 'self'; base-uri 'none'; form-action 'none'")) 'the CSP is not the expected one'
Check ($page.Contains('<meta name="referrer" content="no-referrer">')) 'the page sends a referrer'
Check ($page -cnotmatch "unsafe-inline|unsafe-eval| style=|<style|\son[a-z]+=") 'the page has inline code or style'
Check ($page -cnotmatch '(src|href)="(https?:)?//' -and $style -cnotmatch 'url\(|@import') `
    'the page loads from elsewhere'
Check ($code -cnotmatch 'innerHTML|outerHTML|insertAdjacentHTML|document\.write|eval\(|new Function|localStorage|cookie') `
    'the script writes markup, runs text or keeps data'
Check ($code -cnotmatch 'setAttribute|\.src\b|\blocation\b|window\.open|createContextualFragment|DOMParser|setHTML') `
    'the script has another way to an address or to markup'
Check ($page.Contains('id="no-guarantee"')) 'the warning is missing'

# Each address of the list passes its rule before it can become a link. The patterns are read the same way by
# .NET, so the examples run against what the page holds.
$rules = @(
    @{ name = 'packageUrl'; file = 'urls.txt'
        rest = 'return typeof value === "string" && value.length <= 512 && form.test(value) && !value.includes("..") && !value.split("/").includes(".") ? value : null;' },
    @{ name = 'homepageUrl'; file = 'homepages.txt'
        rest = 'return typeof value === "string" && value.length <= 200 && form.test(value) ? value : null;' })
foreach ($rule in $rules) {
    $found = [regex]::Match($code, '(?s)function ' + $rule.name + '\(value\) \{\s*const form = /(.*?)/;\s*(.*?)\s*\n\}')
    Check ($found.Success -and ($found.Groups[2].Value -replace '\s+', ' ') -ceq $rule.rest) `
        "the page does not apply the rule of $($rule.name)"
    if (!$found.Success) { continue }
    $pattern = $found.Groups[1].Value.Replace('\/', '/')
    $most = if ($rule.name -ceq 'packageUrl') { 512 } else { 200 }
    foreach ($line in [IO.File]::ReadAllLines((Join-Path $PSScriptRoot $rule.file), $utf8)) {
        if (!$line -or $line.StartsWith('#')) { continue }
        $url = $line.Substring(3)
        $taken = $url.Length -le $most -and $url -cmatch $pattern
        if ($rule.name -ceq 'packageUrl') { $taken = $taken -and !$url.Contains('..') -and $url.Split('/') -cnotcontains '.' }
        Check ($taken -eq $line.StartsWith('ok ')) "page, $($rule.name): $line"
    }
}
Check ($code.Contains('const address = packageUrl(version.packageUrl);') -and
    $code.Contains('const address = homepageUrl(plugin.homepage);') -and
    [regex]::Matches($code, '\baddress\s*=[^=]').Count -eq 2) 'an address reaches a link without its rule'
$links = [regex]::Matches($code, '(?<!function )\blink\(').Count
Check ($links -eq 2 -and [regex]::Matches($code, '(?<!function )\blink\([^()]*, address\)').Count -eq $links) `
    'a link is made with something else than a checked address'
Check ([regex]::Matches($code, '\.href\b').Count -eq 1 -and $code.Contains('made.href = address;')) `
    'a link address is set in another place'

# src/update is a folder of its own in a build, so the package tool is under it. A workflow that looks elsewhere
# fails only when it is started by hand, which no check of a pull request does.
$toolPaths = @(foreach ($workflow in 'registry.yml', 'draft-release.yml') {
    [regex]::Matches([IO.File]::ReadAllText((Join-Path $repo ".github/workflows/$workflow"), $utf8),
        'work[/\\]ninja[/\\][A-Za-z0-9/\\_-]*LuardexPackageTool\.exe') | ForEach-Object { $_.Value }
})
Check ($toolPaths.Count -ge 2 -and
    @($toolPaths | Where-Object { $_ -cne 'work/ninja/src/update/Release/LuardexPackageTool.exe' }).Count -eq 0) `
    'a workflow looks for LuardexPackageTool where the build does not put it'

# A pull request that changes only what a check reads has to start that check. Otherwise it fails on main first.
function Get-WorkflowPaths([string]$Workflow, [string]$Trigger) {
    $text = [IO.File]::ReadAllText((Join-Path $repo ".github/workflows/$Workflow"), $utf8) -replace "`r`n", "`n"
    $block = [regex]::Match($text, "(?m)^  ${Trigger}:\n((?:    .*\n)+)").Groups[1].Value
    $list = [regex]::Match($block, '(?m)^    paths:\n((?:      .*\n)+)').Groups[1].Value
    return @([regex]::Matches($list, "(?m)^      - '([^']+)'") | ForEach-Object { $_.Groups[1].Value })
}
foreach ($trigger in 'pull_request', 'push') {
    $paths = @(Get-WorkflowPaths 'portable-tests.yml' $trigger)
    foreach ($path in 'registry/**', 'samples/plugins/**') {
        Check ($paths -ccontains $path) "the portable tests do not start for $path ($trigger)"
    }
}
$paths = @(Get-WorkflowPaths 'windows-release.yml' 'pull_request')
$packager = [IO.File]::ReadAllText((Join-Path $repo 'packaging/Build-PluginSdk.ps1'), $utf8)
$shipped = [regex]::Match($packager, 'foreach \(\$document in ([^)]+)\)').Groups[1].Value
$documents = @([regex]::Matches($shipped, "'([^']+)'") | ForEach-Object { 'docs/' + $_.Groups[1].Value })
Check ($documents.Count -ge 3 -and $documents -ccontains 'docs/plugin-protocol.md') 'the documents of the SDK are not found'
Check ($paths.Count -gt 0 -and $paths[0] -ceq '**' -and $paths -ccontains '!**.md' -and $paths -ccontains '!docs/**') `
    'the Windows build is not limited to what is more than documents'
foreach ($path in $documents + 'samples/plugins/**', 'sdk/**') {
    Check ($paths.IndexOf($path) -gt $paths.IndexOf('!**.md') -and $paths.IndexOf($path) -gt $paths.IndexOf('!docs/**')) `
        "the Windows build does not start for $path"
}

# The official samples become packages, and drafts that have to be completed by hand.
if ($BuildDirectory) {
    $packager = Join-Path $repo 'packaging/Build-PluginPackages.ps1'
    $drafts = New-Folder 'drafts'
    $base = 'https://github.com/example/synthetic/releases/download/v1/'
    $arguments = @('-BuildDirectory', $BuildDirectory, '-Configuration', $Configuration)
    $run = Invoke-Script $packager (@('-BaseUrl', $base, '-Output', $drafts) + $arguments)
    Check ($run.code -eq 0) "packaging failed: $($run.output)"
    $packages = @(Get-ChildItem -LiteralPath $drafts -Filter '*.luardex-plugin')
    Check ($packages.Count -ge 7 -and @(Get-ChildItem -LiteralPath $drafts -Filter '*.json').Count -eq $packages.Count) `
        'a sample has no package or no draft'
    Check (@(Get-ChildItem -LiteralPath $drafts -Directory).Count -eq 0) 'a staging folder was left'
    $complete = New-Folder 'complete'
    foreach ($file in Get-ChildItem -LiteralPath $drafts -Filter '*.json') {
        $draft = Read-JsonFile $file.FullName
        $version = $draft['versions'][0]
        $package = Join-Path $drafts $version['packageUrl'].Substring($base.Length)
        Check ((Get-Item -LiteralPath $package).Length -eq $version['size'] -and
            (Get-Sha256 $package) -ceq $version['sha256']) "size or sha256 of $($file.Name)"
        foreach ($key in 'author', 'summary', 'description', 'license') { $draft[$key] = 'Filled by the test' }
        $draft['category'] = 'developer'
        [IO.File]::WriteAllText((Join-Path $complete $file.Name), (ConvertTo-CompactJson $draft), $utf8)
    }
    $unfinished = New-Folder 'unfinished'
    Get-ChildItem -LiteralPath $drafts -Filter '*.json' | Copy-Item -Destination $unfinished
    $run = Invoke-Script $builder @('-Source', $unfinished, '-CheckOnly')
    Check ($run.code -eq 1 -and $run.output.Contains('summary is empty')) 'an unfinished draft passes'
    $run = Invoke-Script $builder @('-Source', $complete, '-CheckOnly')
    Check ($run.code -eq 0) "a completed draft does not pass: $($run.output)"
    $inside = Join-Path $repo 'registry/plugins'
    $run = Invoke-Script $packager (@('-BaseUrl', $base, '-Output', $inside) + $arguments)
    Check ($run.code -ne 0 -and @(Get-ChildItem -LiteralPath $inside).Count -ge 1 -and
        @(Get-ChildItem -LiteralPath $inside -Filter '*.luardex-plugin').Count -eq 0) 'drafts were written into registry/'
    $run = Invoke-Script $packager (@('-BaseUrl', 'https://example.com/', '-Output', $drafts) + $arguments)
    Check ($run.code -ne 0) 'an address outside GitHub releases was taken'
}

Write-Output "$($script:failures) failure(s)"
if ($script:failures) { exit 1 }
exit 0
