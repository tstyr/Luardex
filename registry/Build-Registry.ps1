# Checks the entries of the plugin list (plugins/<id>.json, one plugin a file) and writes index.json, the file
# that is signed and published. The same input gives the same bytes. docs/plugin-registry.md describes both.
# Every problem is listed with its file, and the exit code is 1 when there is one.
# The ids in revoked-keys.txt go into every list: a PC that missed one list still learns of them.
#   .\registry\Build-Registry.ps1 -CheckOnly
#   .\registry\Build-Registry.ps1 -Sequence 1798761600 -Output registry\published\index.json
# ASCII only: Windows PowerShell reads a script without a byte order mark in the code page of the system.
[CmdletBinding()]
param(
    [string]$Source,
    [string]$Output,
    # Must rise with every list that is published; the time of publishing in seconds since 1970 does.
    [long]$Sequence,
    # YYYY-MM-DDTHH:MM:SSZ. Without it, the sequence read as seconds since 1970.
    [string]$GeneratedAt,
    # Not needed: the revoked keys come from revoked-keys.txt. When given, it has to name the same ids.
    [string[]]$RevokedKeyIds,
    [switch]$CheckOnly
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Registry.Common.ps1')
if (!$Source) { $Source = Join-Path $PSScriptRoot 'plugins' }

# The limits are those of src/plugins/plugin_registry.h; a change is made in both.
$maximumIndexBytes = 2 * 1024 * 1024
$maximumPlugins = 500
$maximumVersions = 32
$maximumPackageBytes = 64 * 1024 * 1024
$maximumSequence = 9007199254740991

$problems = New-Object Collections.ArrayList
# A key or a file name can hold line ends and other characters that would forge lines of the output, such as an
# annotation of a CI log; they are shown as escapes.
function Add-Problem([string]$File, [string]$Reason) {
    $hidden = '[\x00-\x1f\x7f-\x9f\u061c\u200b-\u200f\u2028-\u202e\u2060\u2066-\u2069\ud800-\udfff\ufeff]'
    [void]$problems.Add([regex]::Replace("${File}: $Reason", $hidden, {
        param($match) '\u{0:x4}' -f [int][char]$match.Value
    }))
}

# The names a plugin may be listed with come from the schema, which a test compares with the application.
$schema = Read-JsonFile (Join-Path $PSScriptRoot 'schemas/plugin.schema.json')
$versionSchema = $schema['$defs']['version']['properties']
$categories = @($schema['properties']['category']['enum'])
$permissionNames = @($versionSchema['permissions']['items']['enum'])
$contributionNames = @($versionSchema['contributes']['items']['enum'])

function Test-Printable([string]$Text) {
    # Control characters, marks that reorder text or take no room, and halves of a surrogate pair.
    return $Text -cnotmatch '[\x00-\x1f\x7f-\x9f\u061c\u200b-\u200f\u2028-\u202e\u2060\u2066-\u2069\ufeff]' -and
        $Text -cnotmatch '[\ud800-\udbff](?![\udc00-\udfff])|(?<![\ud800-\udbff])[\udc00-\udfff]'
}
# The text of a key, or $null after saying what is wrong with it.
function Get-Text($Object, [string]$Key, [int]$Most, [string]$File, [string]$Where, [switch]$Optional) {
    if (!$Object.Contains($Key)) {
        if (!$Optional) { Add-Problem $File "$Where$Key is missing" }
        return $null
    }
    $value = $Object[$Key]
    if ($value -isnot [string]) { Add-Problem $File "$Where$Key is not text"; return $null }
    if (!$value.Length) { Add-Problem $File "$Where$Key is empty"; return $null }
    if ($value.Length -gt $Most) { Add-Problem $File "$Where$Key is longer than $Most characters"; return $null }
    if (!(Test-Printable $value)) { Add-Problem $File "$Where$Key has a control character"; return $null }
    return $value
}
function Get-Names($Object, [string]$Key, [int]$Most, [string]$Pattern, [string]$File, [string]$Where,
    [string[]]$Allowed, [switch]$Optional) {
    if (!$Object.Contains($Key)) {
        if (!$Optional) { Add-Problem $File "$Where$Key is missing" }
        return , @()
    }
    $value = $Object[$Key]
    if ($value -isnot [Collections.ArrayList]) { Add-Problem $File "$Where$Key is not a list"; return , @() }
    if ($value.Count -gt $Most) { Add-Problem $File "$Where$Key has more than $Most values" }
    $seen = New-Object Collections.Generic.HashSet[string]([StringComparer]::Ordinal)
    foreach ($item in $value) {
        if ($item -isnot [string] -or $item -cnotmatch $Pattern -or !(Test-Printable $item)) {
            Add-Problem $File "$Where$Key has a value that is not allowed"
        } elseif (!$seen.Add($item)) {
            Add-Problem $File "$Where$Key repeats $item"
        } elseif ($Allowed -and $Allowed -cnotcontains $item) {
            Add-Problem $File "$Where$Key has the unknown value $item"
        }
    }
    return , @($value)
}
function Test-Keys($Object, [string[]]$Known, [string]$File, [string]$Where) {
    foreach ($key in $Object.Keys) {
        if ($Known -cnotcontains $key) { Add-Problem $File "$Where$key is not a known key" }
    }
}
function Test-UtcTime([string]$Text) {
    $time = [DateTime]::MinValue
    return $Text -cmatch '\A[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z\z' -and
        [DateTime]::TryParseExact($Text, "yyyy-MM-dd'T'HH:mm:ss'Z'", [Globalization.CultureInfo]::InvariantCulture,
            [Globalization.DateTimeStyles]::None, [ref]$time) -and $time.Year -ge 1970 -and $time.Year -le 2999
}
function Compare-Version([string]$Left, [string]$Right) {
    $a = $Left.Split('.')
    $b = $Right.Split('.')
    for ($at = 0; $at -lt 3; $at++) {
        $order = ([int]$a[$at]).CompareTo([int]$b[$at])
        if ($order) { return $order }
    }
    return 0
}

# One version of a plugin, with its keys in the order they are published.
function Read-Version($Entry, [string]$File, [string]$Where) {
    $result = New-Object Collections.Specialized.OrderedDictionary([StringComparer]::Ordinal)
    if ($Entry -isnot [Collections.IDictionary]) { Add-Problem $File "$Where is not an object"; return $result }
    $at = "$Where."
    Test-Keys $Entry @('version', 'minHostVersion', 'requires', 'permissions', 'contributes', 'packageUrl', 'size',
        'sha256', 'publishedAt') $File $at
    $version = Get-Text $Entry 'version' 20 $File $at
    if ($null -ne $version -and $version -cnotmatch '\A[0-9]{1,6}(\.[0-9]{1,6}){2}\z') {
        Add-Problem $File "${at}version is not three numbers, such as 1.0.0"
        $version = $null
    }
    $result.Add('version', $version)
    $minHost = Get-Text $Entry 'minHostVersion' 27 $File $at -Optional
    if ($null -ne $minHost) {
        if ($minHost -cnotmatch '\A[0-9]{1,6}(\.[0-9]{1,6}){2,3}\z') {
            Add-Problem $File "${at}minHostVersion is not three or four numbers"
        }
        $result.Add('minHostVersion', $minHost)
    }
    $needs = Get-Names $Entry 'requires' 16 '\A[a-z0-9-]{1,32}\z' $File $at -Optional
    if ($needs.Count) { $result.Add('requires', $needs) }
    $result.Add('permissions', (Get-Names $Entry 'permissions' 16 '\A[a-z0-9:-]{1,32}\z' $File $at $permissionNames))
    $result.Add('contributes', (Get-Names $Entry 'contributes' 8 '\A[a-z0-9-]{1,32}\z' $File $at $contributionNames))
    $url = Get-Text $Entry 'packageUrl' 512 $File $at
    if ($null -ne $url -and !(Test-PackageUrl $url)) {
        Add-Problem $File "${at}packageUrl is not https://github.com/<owner>/<repo>/releases/download/<tag>/<file>"
    }
    $result.Add('packageUrl', $url)
    $size = $Entry['size']
    if ($size -isnot [long] -or $size -lt 1 -or $size -gt $maximumPackageBytes) {
        Add-Problem $File "${at}size is not a number of bytes from 1 to $maximumPackageBytes"
    }
    $result.Add('size', $size)
    $digest = Get-Text $Entry 'sha256' 64 $File $at
    if ($null -ne $digest -and $digest -cnotmatch '\A[0-9a-f]{64}\z') {
        Add-Problem $File "${at}sha256 is not 64 lower case hexadecimal digits"
    }
    $result.Add('sha256', $digest)
    $published = Get-Text $Entry 'publishedAt' 20 $File $at
    if ($null -ne $published -and !(Test-UtcTime $published)) {
        Add-Problem $File "${at}publishedAt is not YYYY-MM-DDTHH:MM:SSZ"
    }
    $result.Add('publishedAt', $published)
    return $result
}

function Read-Plugin($Entry, [string]$File, [string]$FileName) {
    $result = New-Object Collections.Specialized.OrderedDictionary([StringComparer]::Ordinal)
    Test-Keys $Entry @('id', 'name', 'author', 'summary', 'description', 'category', 'tags', 'homepage', 'license',
        'versions') $File ''
    $id = Get-Text $Entry 'id' 64 $File ''
    if ($null -ne $id) {
        if ($id.Length -lt 3 -or
            $id -cnotmatch '\A[a-z0-9](?:[a-z0-9-]*[a-z0-9])?(?:\.[a-z0-9](?:[a-z0-9-]*[a-z0-9])?)+\z') {
            Add-Problem $File 'id is not two or more dot separated parts of a-z, 0-9 and inner hyphens'
        }
        if ($FileName -cne "$id.json") { Add-Problem $File "the file of $id has to be named $id.json" }
    }
    $result.Add('id', $id)
    foreach ($field in @(@('name', 64), @('author', 64), @('summary', 160), @('description', 1000))) {
        $result.Add($field[0], (Get-Text $Entry $field[0] $field[1] $File ''))
    }
    $category = Get-Text $Entry 'category' 32 $File ''
    if ($null -ne $category -and $categories -cnotcontains $category) {
        Add-Problem $File ("category is not one of " + ($categories -join ', '))
    }
    $result.Add('category', $category)
    $result.Add('tags', (Get-Names $Entry 'tags' 8 '\A.{1,32}\z' $File '' -Optional))
    $homepage = Get-Text $Entry 'homepage' 200 $File '' -Optional
    if ($null -ne $homepage) {
        if (!(Test-HomepageUrl $homepage)) { Add-Problem $File 'homepage is not a plain https URL' }
        $result.Add('homepage', $homepage)
    }
    $result.Add('license', (Get-Text $Entry 'license' 64 $File ''))
    $versions = New-Object Collections.ArrayList
    $listed = $Entry['versions']
    if ($listed -isnot [Collections.ArrayList] -or !$listed.Count -or $listed.Count -gt $maximumVersions) {
        Add-Problem $File "versions is not a list of 1 to $maximumVersions versions"
    } else {
        $previous = $null
        for ($at = 0; $at -lt $listed.Count; $at++) {
            $version = Read-Version $listed[$at] $File "versions[$at]"
            [void]$versions.Add($version)
            if ($null -eq $version['version']) { continue }
            if ($null -ne $previous -and (Compare-Version $version['version'] $previous) -ge 0) {
                Add-Problem $File "versions[$at] $($version['version']) is not older than $previous; newest comes first"
            }
            $previous = $version['version']
        }
    }
    $result.Add('versions', $versions)
    return $result
}

if (!(Test-Path -LiteralPath $Source -PathType Container)) { throw "No folder of entries: $Source" }
$entries = New-Object Collections.Specialized.OrderedDictionary([StringComparer]::Ordinal)
$files = @(Get-ChildItem -LiteralPath $Source -Force)
foreach ($file in $files) {
    if (!$file.PSIsContainer -and $file.Name -ceq 'README.md') { continue }
    if ($file.PSIsContainer -or !$file.Name.EndsWith('.json', [StringComparison]::Ordinal)) {
        Add-Problem $file.Name 'only <id>.json and README.md belong here'
        continue
    }
    try {
        $entry = Read-JsonFile $file.FullName
        if ($entry -isnot [Collections.IDictionary]) { throw 'the file is not a JSON object' }
    } catch {
        Add-Problem $file.Name $_.Exception.Message
        continue
    }
    $plugin = Read-Plugin $entry $file.Name $file.Name
    $id = $plugin['id']
    if ($null -eq $id) { continue }
    if ($entries.Contains($id)) { Add-Problem $file.Name "the id $id is also in another file" }
    else { $entries.Add($id, $plugin) }
}
if ($entries.Count -gt $maximumPlugins) { Add-Problem 'plugins' "more than $maximumPlugins plugins" }

$revoked = @()
$revokedFile = Join-Path $PSScriptRoot 'revoked-keys.txt'
if (!(Test-Path -LiteralPath $revokedFile -PathType Leaf)) {
    Add-Problem 'revoked-keys.txt' 'the file is missing'
} else {
    $revoked = @([IO.File]::ReadAllLines($revokedFile, $utf8Strict) | ForEach-Object { $_.Trim() } |
        Where-Object { $_ -and !$_.StartsWith('#') })
}
foreach ($key in $revoked) {
    if ($key -cnotmatch '\A[a-z0-9][a-z0-9.-]{0,31}\z') { Add-Problem 'revoked-keys.txt' "$key is not a key id" }
}
if ($revoked.Count -gt 16) { Add-Problem 'revoked-keys.txt' 'more than 16 keys' }
if (@($revoked | Select-Object -Unique).Count -ne $revoked.Count) {
    Add-Problem 'revoked-keys.txt' 'a key is named twice'
}
if ($PSBoundParameters.ContainsKey('RevokedKeyIds')) {
    # -File passes a list as one argument with commas.
    $given = @($RevokedKeyIds | ForEach-Object { $_.Split(',') } | Where-Object { $_ })
    foreach ($key in $revoked) {
        if ($given -cnotcontains $key) { Add-Problem 'RevokedKeyIds' "leaves out $key of revoked-keys.txt" }
    }
    foreach ($key in $given) {
        if ($revoked -cnotcontains $key) { Add-Problem 'RevokedKeyIds' "$key is not in revoked-keys.txt; write it there" }
    }
}

$index = ''
if (!$problems.Count) {
    if (!$CheckOnly) {
        if (!$Output) { throw 'Name the index file with -Output, or use -CheckOnly.' }
        if ($Sequence -lt 1 -or $Sequence -gt $maximumSequence) { throw 'Give -Sequence, a number from 1.' }
    }
    $number = $Sequence
    if ($number -lt 1) { $number = 1 }
    if (!$GeneratedAt) {
        if ($number -gt 32503679999) { throw 'This sequence is not a time; give -GeneratedAt.' }
        $GeneratedAt = [DateTimeOffset]::FromUnixTimeSeconds($number).UtcDateTime.ToString(
            "yyyy-MM-dd'T'HH:mm:ss'Z'", [Globalization.CultureInfo]::InvariantCulture)
    }
    if (!(Test-UtcTime $GeneratedAt)) { throw '-GeneratedAt is not YYYY-MM-DDTHH:MM:SSZ.' }
    # By the bytes of the ids, not by the rules of a language.
    $ids = [string[]]@($entries.Keys)
    [Array]::Sort($ids, [StringComparer]::Ordinal)
    $index = '{"registryVersion":1,"sequence":' + (ConvertTo-CompactJson $number) +
        ',"generatedAt":' + (ConvertTo-CompactJson $GeneratedAt)
    if ($revoked.Count) { $index += ',"revokedKeyIds":' + (ConvertTo-CompactJson $revoked) }
    # A line a plugin, so that two published lists can be compared.
    $lines = @($ids | ForEach-Object { ConvertTo-CompactJson $entries[$_] })
    $index += ',"plugins":['
    if ($lines.Count) { $index += "`n" + ($lines -join ",`n") + "`n" }
    $index += "]}`n"
    if ($utf8Strict.GetByteCount($index) -gt $maximumIndexBytes) {
        Add-Problem 'plugins' "index.json would be larger than $maximumIndexBytes bytes"
    }
}

if ($problems.Count) {
    $problems | ForEach-Object { Write-Output $_ }
    Write-Output "$($problems.Count) problem(s)."
    exit 1
}
if ($CheckOnly) {
    Write-Output "$($entries.Count) plugin(s) checked."
} else {
    $path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
    [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path)) | Out-Null
    [IO.File]::WriteAllBytes($path, $utf8Strict.GetBytes($index))
    Write-Output "$($entries.Count) plugin(s) written to $path"
}
exit 0
