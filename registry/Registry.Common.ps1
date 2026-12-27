# Shared by Build-Registry.ps1 and packaging/Build-PluginPackages.ps1: reading and writing the JSON of the plugin
# list. ConvertFrom-Json and ConvertTo-Json differ between Windows PowerShell and PowerShell 7 (spacing,
# escapes, text that looks like a date), and accept what a list must not have, so neither is used.
# ASCII only: Windows PowerShell reads a script without a byte order mark in the code page of the system.

$utf8Strict = New-Object Text.UTF8Encoding($false, $true)
$jsonToken = [regex]('\G[ \t\r\n]*(?:(?<p>[\{\}\[\]:,])|(?<s>"(?:[^"\\\x00-\x1f]|\\["\\/bfnrt]|\\u[0-9a-fA-F]{4})*")' +
    '|(?<n>-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?)|(?<w>true|false|null))')

function Expand-JsonText([string]$Raw) {
    $inner = $Raw.Substring(1, $Raw.Length - 2)
    if ($inner.IndexOf('\') -lt 0) { return $inner }
    return [regex]::Replace($inner, '\\(u[0-9a-fA-F]{4}|.)', {
        param($match)
        $escape = $match.Groups[1].Value
        switch -CaseSensitive ($escape.Substring(0, 1)) {
            'u' { [string][char][Convert]::ToInt32($escape.Substring(1), 16) }
            'b' { [string][char]8 }
            'f' { [string][char]12 }
            'n' { [string][char]10 }
            'r' { [string][char]13 }
            't' { [string][char]9 }
            default { $escape }
        }
    })
}

# One value from the tokens. Objects keep the order and the case of their keys and may not repeat one.
function Read-JsonValue($Tokens, [ref]$At, [int]$Depth) {
    if ($Depth -gt 16) { throw 'nested too deeply' }
    if ($At.Value -ge $Tokens.Count) { throw 'ends too early' }
    $token = $Tokens[$At.Value]
    $At.Value++
    if ($token.Groups['s'].Success) { return (Expand-JsonText $token.Groups['s'].Value) }
    if ($token.Groups['n'].Success) {
        $number = [long]0
        if ([long]::TryParse($token.Groups['n'].Value, [ref]$number)) { return $number }
        return [double]::Parse($token.Groups['n'].Value, [Globalization.CultureInfo]::InvariantCulture)
    }
    if ($token.Groups['w'].Success) {
        if ($token.Groups['w'].Value -ceq 'null') { return $null }
        return ($token.Groups['w'].Value -ceq 'true')
    }
    $mark = $token.Groups['p'].Value
    $next = { if ($At.Value -lt $Tokens.Count) { $Tokens[$At.Value].Groups['p'].Value } }
    if ($mark -eq '[') {
        $items = New-Object Collections.ArrayList
        if ((& $next) -eq ']') { $At.Value++; return , $items }
        while ($true) {
            [void]$items.Add((Read-JsonValue $Tokens $At ($Depth + 1)))
            $separator = & $next
            $At.Value++
            if ($separator -eq ']') { return , $items }
            if ($separator -ne ',') { throw 'a list is not closed' }
        }
    }
    if ($mark -eq '{') {
        $object = New-Object Collections.Specialized.OrderedDictionary([StringComparer]::Ordinal)
        if ((& $next) -eq '}') { $At.Value++; return , $object }
        while ($true) {
            if ($At.Value -ge $Tokens.Count -or !$Tokens[$At.Value].Groups['s'].Success) { throw 'a key is not text' }
            $key = Expand-JsonText $Tokens[$At.Value].Groups['s'].Value
            $At.Value++
            if ((& $next) -ne ':') { throw 'a key has no value' }
            $At.Value++
            if ($object.Contains($key)) { throw "the key $key is written twice" }
            $object.Add($key, (Read-JsonValue $Tokens $At ($Depth + 1)))
            $separator = & $next
            $At.Value++
            if ($separator -eq '}') { return , $object }
            if ($separator -ne ',') { throw 'an object is not closed' }
        }
    }
    throw "unexpected $mark"
}

# Strict JSON from a UTF-8 file. Throws with the reason.
function Read-JsonFile([string]$Path, [int]$Limit = 65536) {
    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -gt $Limit) { throw "the file is larger than $Limit bytes" }
    try { $text = $utf8Strict.GetString($bytes) } catch { throw 'the file is not UTF-8' }
    if ($text.Length -and $text[0] -eq [char]0xfeff) { $text = $text.Substring(1) }
    $tokens = New-Object Collections.ArrayList
    $end = 0
    for ($match = $jsonToken.Match($text); $match.Success; $match = $match.NextMatch()) {
        [void]$tokens.Add($match)
        $end = $match.Index + $match.Length
    }
    if ($text.Substring($end).Trim(" `t`r`n".ToCharArray()).Length) { throw 'the file is not JSON' }
    $at = 0
    $value = Read-JsonValue $tokens ([ref]$at) 0
    if ($at -ne $tokens.Count) { throw 'something follows the JSON' }
    return , $value
}

# Compact JSON with the keys in the order they were added. The text holds no control characters (the callers
# check), so only the quote and the backslash are escaped.
function ConvertTo-CompactJson($Value) {
    if ($Value -is [string]) { return '"' + $Value.Replace('\', '\\').Replace('"', '\"') + '"' }
    if ($Value -is [Collections.IDictionary]) {
        $members = foreach ($key in $Value.Keys) {
            (ConvertTo-CompactJson ([string]$key)) + ':' + (ConvertTo-CompactJson $Value[$key])
        }
        return '{' + (@($members) -join ',') + '}'
    }
    if ($Value -is [Collections.IEnumerable]) {
        $items = foreach ($item in $Value) { ConvertTo-CompactJson $item }
        return '[' + (@($items) -join ',') + ']'
    }
    if ($Value -is [int] -or $Value -is [long]) { return $Value.ToString([Globalization.CultureInfo]::InvariantCulture) }
    throw 'Unexpected value.'
}

# The rule for package addresses. The page and the application hold the same one; tests/registry/urls.txt has examples.
function Test-PackageUrl([string]$Url) {
    return $Url.Length -le 512 -and
        $Url -cmatch '\Ahttps://github\.com/[A-Za-z0-9-]+/[A-Za-z0-9._-]+/releases/download/[A-Za-z0-9._+-]+/[A-Za-z0-9._+-]+\z' -and
        !$Url.Contains('..') -and @($Url.Split('/') | Where-Object { $_ -ceq '.' }).Count -eq 0
}

# Not Get-FileHash: Windows PowerShell that was started from PowerShell 7 inherits its module path and then does
# not find that command.
function Get-Sha256([string]$Path) {
    $stream = [IO.File]::OpenRead((Resolve-Path -LiteralPath $Path).ProviderPath)
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '').ToLowerInvariant() }
    finally { $sha.Dispose(); $stream.Dispose() }
}

# The rule for homepage addresses, the same as that of the page and the application; tests/registry/homepages.txt
# has examples.
function Test-HomepageUrl([string]$Url) {
    return $Url.Length -le 200 -and
        $Url -cmatch '\Ahttps://[A-Za-z0-9](?:[A-Za-z0-9.-]*[A-Za-z0-9])?(?:/[A-Za-z0-9._~!$&''()*+,;=:@%/?#-]*)?\z'
}

# The rule for names and descriptions of src/plugins/plugin_text.h, on UTF-16 units. The application and this file
# are both tested with tests/registry/text-cases.json. The last line: the last two of each further plane are no
# characters.
$unshownText = '[\x00-\x1f\x7f-\x9f\u00ad\u034f\u061c\u115f\u1160\u17b4\u17b5\u180e\u200b\u200e\u200f\u2028-\u202e' +
    '\u2060-\u2064\u2066-\u206f\u3164\ufeff\uffa0\ufff0-\ufffb\ufdd0-\ufdef\ufffe\uffff]' +
    '|\ud82f[\udca0-\udca3]|\ud834[\udd73-\udd7a]' +
    '|\udb40[\udc00-\udc7f]|[\ud800-\udbff](?![\udc00-\udfff])|(?<![\ud800-\udbff])[\udc00-\udfff]' +
    '|[\ud83f\ud87f\ud8bf\ud8ff\ud93f\ud97f\ud9bf\ud9ff\uda3f\uda7f\udabf\udaff\udb3f\udb7f\udbbf\udbff][\udffe\udfff]'
$textSpaces = '\u00a0\u1680\u2000-\u200a\u202f\u205f\u3000'

# Whether the text has nothing that changes the order it is read in, cannot be seen or breaks a line.
function Test-Printable([string]$Text) {
    # Tag characters stand only in a flag: U+1F3F4, the tags of a region, U+E007F. Another picture takes its place.
    $rest = [regex]::Replace($Text, '\ud83c\udff4(?:\udb40[\udc20-\udc7e])+\udb40\udc7f', [string][char]0x2691)
    # U+200C and U+200D shape what is on both sides of them, so each needs more than ASCII and spaces there.
    $joins = "[^\x00-\x7f$textSpaces\u200c\u200d]"
    return $rest -cnotmatch $unshownText -and $rest -cnotmatch "(?<!$joins)[\u200c\u200d]|[\u200c\u200d](?!$joins)"
}
# Whether the text has nothing that can be seen: spaces, variation selectors and the blank braille pattern.
function Test-Blank([string]$Text) {
    return $Text -cmatch ("\A(?:[ $textSpaces\u2800\ufe00-\ufe0f\u180b-\u180d\u180f\u200c\u200d]" +
        '|\udb40[\udd00-\uddef])*\z')
}
